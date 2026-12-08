/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/hw_thread_turns.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <exception>
#include <mutex>
#include <string>
#include <vector>

#include "xenia/base/cvar.h"
#include "xenia/base/logging.h"
#include "xenia/base/platform.h"
#include "xenia/base/threading.h"
#include "xenia/cpu/ppc/ppc_context.h"
#include "xenia/kernel/xthread.h"

#if !XE_PLATFORM_WIN32
#include <pthread.h>
#endif

DEFINE_int32(
    hw_thread_turns_priority, 17,
    "Guest threads at this priority or higher run one at a time on each "
    "hardware thread, by priority, as on the console: 17 is the highest a "
    "title thread gets (time critical and audio threads), 1 is every thread "
    "(experimental), 0 is off (all threads run in parallel).",
    "Kernel");
DEFINE_bool(hw_thread_turns_log, false,
            "Log the threads that take turns on a hardware thread, and every "
            "5 s for each hardware thread and priority how often and how long "
            "threads ran and waited in their turn, how many kernel calls guest "
            "code made and how many of them put a thread back in line.",
            "Kernel");

namespace xe {
namespace kernel {

namespace {

constexpr uint32_t kHwThreadCount = 6;
constexpr uint32_t kPriorityCount = 32;
// A title thread's quantum: 60, less 3 at each 1 ms clock tick it runs.
constexpr std::chrono::milliseconds kQuantum(20);
// What waking from a wait costs a thread below priority 18 whose base priority
// is under its cap: 10 of the 60 (KiUnwaitThread).
constexpr std::chrono::microseconds kWakeQuantumCost(20000 / 6);
// From this priority the console gives a thread no quantum when its process
// has the quantum flag (+0x1B) set, which every process here has.
constexpr uint32_t kNoQuantumPriority = 18;
// Emulator only: a thread inside one kernel call for this long is held up on
// the host where the console would have blocked.
constexpr std::chrono::milliseconds kHeldUp(10);
// How often the first in line looks at an owner running guest code, to see
// whether it is in a kernel call.
constexpr std::chrono::milliseconds kHeldUpPoll(5);
constexpr std::chrono::seconds kStatsPeriod(5);
// The guest IRQL from which the console does not switch threads (spinlocks).
constexpr uint8_t kDispatchLevel = 2;
// --hw_thread_turns_log: kernel calls a thread counts before adding them up.
constexpr uint32_t kKernelCallBatch = 1024;

using SteadyClock = std::chrono::steady_clock;

// A thread waiting in line, on its own stack. Whoever gives it the hardware
// thread, moves it or takes it out of the line says so here: a thread taken
// out of the line may find its XThread destroyed when it wakes, and must not
// touch it.
struct Waiter {
  Waiter(XThread* thread, uint32_t priority)
      : thread(thread), priority(priority) {}
  XThread* const thread;
  uint32_t priority;
  bool granted = false;
  bool evicted = false;
  // Since when it has been first in line with a priority that can take the
  // hardware thread at the end of the owner's quantum.
  std::chrono::steady_clock::time_point eligible_since =
      std::chrono::steady_clock::time_point::max();
};

// --hw_thread_turns_log, since the last summary.
struct PriorityStats {
  uint64_t turns = 0;
  SteadyClock::duration turn_total{};
  SteadyClock::duration turn_max{};
  uint64_t waits = 0;
  SteadyClock::duration wait_total{};
  SteadyClock::duration wait_max{};
  uint64_t round_robins = 0;
  uint64_t preemptions = 0;
  uint64_t held_up = 0;
};

// --hw_thread_turns_log: a kernel call a thread was passed in while held up.
struct HeldUpCall {
  const char* name = nullptr;
  uint32_t thread_handle = 0;
  uint64_t count = 0;
  SteadyClock::duration longest{};
};
constexpr size_t kHeldUpCallsLogged = 4;

struct HwThread {
  // A live XThread: a thread gives its hardware thread up before its XThread
  // goes.
  XThread* owner = nullptr;
  uint32_t owner_priority = 0;
  SteadyClock::time_point owner_since;
  // When the owner's quantum ends if it keeps running.
  SteadyClock::time_point quantum_end;
  // The ready threads waiting for it, one list per priority in the order they
  // became ready (one that was preempted first), as the console's ready
  // lists. All empty while owner is null: a hardware thread given up goes
  // straight to the first of the highest priority.
  std::deque<Waiter*> ready[kPriorityCount];
  uint32_t ready_mask = 0;
  // The owner inside a kernel call, as the first in line last saw it.
  XThread* watched = nullptr;
  uint32_t watched_progress = 0;
  SteadyClock::time_point watched_since;
  PriorityStats stats[kPriorityCount];
  HeldUpCall held_up_calls[kHeldUpCallsLogged];
};

struct State {
  std::mutex mutex;
  std::condition_variable changed[kHwThreadCount];
  HwThread hw_threads[kHwThreadCount];
  // --hw_thread_turns_log, since the last summary.
  SteadyClock::time_point stats_start = SteadyClock::now();
  std::atomic<uint64_t> kernel_calls{0};
  std::atomic<uint64_t> checkpoint_turns{0};
  std::atomic<uint64_t> checkpoint_waits{0};
  std::atomic<uint64_t> checkpoint_deferrals{0};
};

State& GetState() {
  static State state;
  return state;
}

// Wraps every use of the turns' mutex. A thread terminated from another one
// (cancelled, at once on macOS) must not end holding the mutex or end while
// in line, and a thread suspended from another one (parked in a signal
// handler) must not park holding the mutex: both are held off until the scope
// ends, when the mutex is released.
class LockGuardScope {
 public:
  LockGuardScope() {
#if !XE_PLATFORM_WIN32
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &cancel_state_);
#endif
  }
  ~LockGuardScope() {
#if !XE_PLATFORM_WIN32
    pthread_setcancelstate(cancel_state_, nullptr);
#endif
  }
  LockGuardScope(const LockGuardScope&) = delete;
  LockGuardScope& operator=(const LockGuardScope&) = delete;

 private:
  // Destroyed after the destructor body: a deferred suspend parks the thread
  // once cancellation is back as it was.
  xe::threading::SuspendDeferralScope suspend_deferral_;
#if !XE_PLATFORM_WIN32
  int cancel_state_ = PTHREAD_CANCEL_ENABLE;
#endif
};

// The hardware thread and priority the thread should run at in its turn now,
// or false if it does not take turns.
bool TurnFor(XThread* thread, uint32_t* hw_thread_out, uint32_t* priority_out) {
  const int32_t from = cvars::hw_thread_turns_priority;
  if (!thread || from <= 0 || !thread->is_guest_thread()) {
    return false;
  }
  const int32_t priority = thread->priority();
  if (priority < from || priority >= int32_t(kPriorityCount)) {
    return false;
  }
  const uint32_t hw_thread = thread->active_cpu();
  if (hw_thread >= kHwThreadCount) {
    return false;
  }
  *hw_thread_out = hw_thread;
  *priority_out = uint32_t(priority);
  return true;
}

int32_t HighestReady(const HwThread& hw) {
  return hw.ready_mask ? int32_t(31 - std::countl_zero(hw.ready_mask)) : -1;
}

Waiter* NextInLine(const HwThread& hw) {
  const int32_t priority = HighestReady(hw);
  return priority < 0 ? nullptr : hw.ready[priority].front();
}

void Enqueue(HwThread& hw, Waiter* waiter, bool first) {
  std::deque<Waiter*>& list = hw.ready[waiter->priority];
  if (first) {
    list.push_front(waiter);
  } else {
    list.push_back(waiter);
  }
  hw.ready_mask |= 1u << waiter->priority;
}

void Dequeue(HwThread& hw, Waiter* waiter) {
  std::deque<Waiter*>& list = hw.ready[waiter->priority];
  auto it = std::find(list.begin(), list.end(), waiter);
  if (it != list.end()) {
    list.erase(it);
  }
  if (list.empty()) {
    hw.ready_mask &= ~(1u << waiter->priority);
  }
}

SteadyClock::duration QuantumLeft(const XThread::HwTurn& record) {
  return record.quantum_left_us < 0
             ? SteadyClock::duration(kQuantum)
             : SteadyClock::duration(
                   std::chrono::microseconds(record.quantum_left_us));
}

void SetQuantumLeft(XThread::HwTurn& record, SteadyClock::duration left) {
  record.quantum_left_us =
      left >= kQuantum
          ? -1
          : int32_t(std::max<int64_t>(
                1, std::chrono::duration_cast<std::chrono::microseconds>(left)
                       .count()));
}

// The owner's turn is over: keeps what is left of its quantum (whole again at
// each end of one it ran through) and counts how long it ran.
void EndTurnLocked(HwThread& hw, SteadyClock::time_point now) {
  if (!hw.owner) {
    return;
  }
  SetQuantumLeft(hw.owner->hw_turn(),
                 now < hw.quantum_end
                     ? hw.quantum_end - now
                     : kQuantum - (now - hw.quantum_end) % kQuantum);
  PriorityStats& stats = hw.stats[hw.owner_priority];
  const SteadyClock::duration ran = now - hw.owner_since;
  stats.turn_total += ran;
  if (ran > stats.turn_max) {
    stats.turn_max = ran;
  }
}

void SetOwnerLocked(HwThread& hw, uint32_t hw_thread, XThread* thread,
                    uint32_t priority, SteadyClock::time_point now) {
  XThread::HwTurn& record = thread->hw_turn();
  hw.owner = thread;
  hw.owner_priority = priority;
  hw.owner_since = now;
  hw.quantum_end = now + QuantumLeft(record);
  hw.watched = nullptr;
  ++hw.stats[priority].turns;
  record.queued_hw_thread = -1;
  record.priority = uint8_t(priority);
  record.hw_thread.store(int8_t(hw_thread), std::memory_order_relaxed);
}

// The hardware thread goes to the first thread in line of the highest
// priority, or to nobody.
void GiveToNextLocked(State& state, uint32_t hw_thread) {
  HwThread& hw = state.hw_threads[hw_thread];
  const SteadyClock::time_point now = SteadyClock::now();
  EndTurnLocked(hw, now);
  Waiter* next = NextInLine(hw);
  if (!next) {
    hw.owner = nullptr;
    hw.watched = nullptr;
    return;
  }
  Dequeue(hw, next);
  SetOwnerLocked(hw, hw_thread, next->thread, next->priority, now);
  next->granted = true;
  state.changed[hw_thread].notify_all();
}

// The running thread is passed for another one: a higher priority that became
// ready (preempted), the next at the end of its quantum, or the next while it
// is held up in a kernel call. It runs on until its next kernel call puts it
// back in line, first of its priority if preempted.
void PassLocked(State& state, uint32_t hw_thread, Waiter* next, bool preempted,
                XThread* thread, uint32_t priority) {
  HwThread& hw = state.hw_threads[hw_thread];
  XThread::HwTurn& passed = hw.owner->hw_turn();
  passed.preempted = preempted;
  passed.attention.store(1, std::memory_order_release);
  const SteadyClock::time_point now = SteadyClock::now();
  EndTurnLocked(hw, now);
  if (next) {
    Dequeue(hw, next);
    next->granted = true;
  }
  SetOwnerLocked(hw, hw_thread, thread, priority, now);
  state.changed[hw_thread].notify_all();
}

// The thread gives up the hardware thread it has a record of: if it still
// runs there, the next thread in line does.
void ReleaseLocked(State& state, XThread* thread) {
  XThread::HwTurn& record = thread->hw_turn();
  const int8_t hw_thread = record.hw_thread.load(std::memory_order_relaxed);
  if (hw_thread < 0) {
    return;
  }
  // Not the owner any more if another thread was given its hardware thread.
  if (state.hw_threads[hw_thread].owner == thread) {
    GiveToNextLocked(state, uint32_t(hw_thread));
  }
  record.hw_thread.store(-1, std::memory_order_relaxed);
}

Waiter* FindQueuedLocked(State& state, XThread* thread) {
  const XThread::HwTurn& record = thread->hw_turn();
  if (record.queued_hw_thread < 0) {
    return nullptr;
  }
  const std::deque<Waiter*>& list =
      state.hw_threads[record.queued_hw_thread].ready[record.queued_priority];
  auto it = std::find_if(list.begin(), list.end(),
                         [thread](Waiter* w) { return w->thread == thread; });
  return it != list.end() ? *it : nullptr;
}

// Takes the thread out of the line it waits in, if any.
void EvictLocked(State& state, XThread* thread) {
  XThread::HwTurn& record = thread->hw_turn();
  const int8_t hw_thread = record.queued_hw_thread;
  if (hw_thread < 0) {
    return;
  }
  if (Waiter* waiter = FindQueuedLocked(state, thread)) {
    Dequeue(state.hw_threads[hw_thread], waiter);
    waiter->evicted = true;
  }
  record.queued_hw_thread = -1;
  state.changed[hw_thread].notify_all();
}

// --hw_thread_turns_log: the kernel call the owner is passed in while held up.
void LogHeldUpLocked(HwThread& hw, SteadyClock::time_point now) {
  if (!cvars::hw_thread_turns_log) {
    return;
  }
  const char* name =
      hw.owner->hw_turn().kernel_call.load(std::memory_order_acquire);
  HeldUpCall* entry = &hw.held_up_calls[kHeldUpCallsLogged - 1];
  for (HeldUpCall& call : hw.held_up_calls) {
    if (!call.count || call.name == name) {
      entry = &call;
      break;
    }
  }
  if (entry->count && entry->name != name) {
    // Out of entries: the last one counts the rest.
    entry->name = nullptr;
  } else {
    entry->name = name;
  }
  entry->thread_handle = hw.owner->handle();
  ++entry->count;
  entry->longest = std::max(entry->longest, now - hw.watched_since);
}

enum class Took {
  // It does not take turns, or runs in its turn already.
  kNothing,
  // At once.
  kAtOnce,
  // After waiting in line.
  kWaited,
  // Taken out of the line by another thread: no turn, and its XThread may be
  // gone.
  kEvicted,
};

// The thread runs at the given priority on the given hardware thread: it
// becomes ready (preempting a lower priority), or, if it yielded, waits in
// line without preempting.
Took TakeLocked(State& state, std::unique_lock<std::mutex>& lock,
                XThread* thread, uint32_t hw_thread, uint32_t priority,
                bool yielded) {
  XThread::HwTurn& record = thread->hw_turn();
  HwThread& hw = state.hw_threads[hw_thread];
  const int8_t held_hw_thread =
      record.hw_thread.load(std::memory_order_relaxed);
  if (held_hw_thread >= 0) {
    if (uint32_t(held_hw_thread) == hw_thread && hw.owner == thread) {
      // Running there already; its priority may have changed meanwhile. It
      // gives way only if it went down below a thread in line, as a thread
      // whose priority goes down does on the console.
      const bool lowered = priority < hw.owner_priority;
      hw.owner_priority = priority;
      record.priority = uint8_t(priority);
      if (!lowered || HighestReady(hw) < int32_t(priority)) {
        return Took::kNothing;
      }
      ReleaseLocked(state, thread);
      yielded = true;
    } else {
      // Moved, or passed for another thread meanwhile.
      ReleaseLocked(state, thread);
    }
  }
  if (!yielded) {
    if (!hw.owner) {
      SetOwnerLocked(hw, hw_thread, thread, priority, SteadyClock::now());
      record.preempted = false;
      return Took::kAtOnce;
    }
    if (priority > hw.owner_priority) {
      ++hw.stats[hw.owner_priority].preemptions;
      PassLocked(state, hw_thread, nullptr, true, thread, priority);
      record.preempted = false;
      return Took::kAtOnce;
    }
  }
  // Waits in line: until the hardware thread is given to it, or until it is
  // first in line and the owner has had its quantum or is held up in a kernel
  // call.
  const SteadyClock::time_point wait_start = SteadyClock::now();
  Waiter waiter(thread, priority);
  Enqueue(hw, &waiter, record.preempted);
  record.preempted = false;
  record.queued_hw_thread = int8_t(hw_thread);
  record.queued_priority = uint8_t(priority);
  while (!waiter.granted && !waiter.evicted) {
    if (!hw.owner) {
      // Not left waiting for a hardware thread nobody runs on.
      Dequeue(hw, &waiter);
      SetOwnerLocked(hw, hw_thread, thread, waiter.priority,
                     SteadyClock::now());
      waiter.granted = true;
      break;
    }
    SteadyClock::time_point deadline = SteadyClock::time_point::max();
    const bool first = NextInLine(hw) == &waiter;
    // The end of the owner's quantum: the console runs the next ready thread
    // of the owner's priority or higher there, below priority 18. An end
    // passed before this thread was ready gave the owner a whole quantum.
    const bool eligible = first && hw.owner_priority < kNoQuantumPriority &&
                          waiter.priority >= hw.owner_priority;
    if (!eligible) {
      waiter.eligible_since = SteadyClock::time_point::max();
    }
    if (first) {
      const SteadyClock::time_point now = SteadyClock::now();
      if (eligible) {
        if (waiter.eligible_since == SteadyClock::time_point::max()) {
          waiter.eligible_since = now;
        }
        while (hw.quantum_end < waiter.eligible_since) {
          hw.quantum_end += kQuantum;
        }
        if (now >= hw.quantum_end) {
          ++hw.stats[hw.owner_priority].round_robins;
          XThread* passed = hw.owner;
          PassLocked(state, hw_thread, &waiter, false, thread, waiter.priority);
          // Whole again at the end of its quantum (KiQuantumEnd).
          SetQuantumLeft(passed->hw_turn(), kQuantum);
          break;
        }
        deadline = hw.quantum_end;
      }
      // The owner held up in a kernel call, which has not returned or made
      // another call since the first in line last looked: any priority runs.
      const uint64_t kernel_calls =
          hw.owner->hw_turn().kernel_calls.load(std::memory_order_acquire);
      const uint32_t depth = uint32_t(kernel_calls);
      const uint32_t progress = uint32_t(kernel_calls >> 32);
      if (depth && hw.watched == hw.owner && hw.watched_progress == progress) {
        if (now - hw.watched_since >= kHeldUp) {
          ++hw.stats[hw.owner_priority].held_up;
          LogHeldUpLocked(hw, now);
          PassLocked(state, hw_thread, &waiter, false, thread, waiter.priority);
          break;
        }
      } else {
        hw.watched = depth ? hw.owner : nullptr;
        hw.watched_progress = progress;
        hw.watched_since = now;
      }
      deadline = std::min(deadline, hw.watched ? hw.watched_since + kHeldUp
                                               : now + kHeldUpPoll);
    }
    if (deadline == SteadyClock::time_point::max()) {
      state.changed[hw_thread].wait(lock);
    } else {
      state.changed[hw_thread].wait_until(lock, deadline);
    }
  }
  if (waiter.evicted) {
    return Took::kEvicted;
  }
  PriorityStats& stats = hw.stats[waiter.priority];
  const SteadyClock::duration waited = SteadyClock::now() - wait_start;
  ++stats.waits;
  stats.wait_total += waited;
  if (waited > stats.wait_max) {
    stats.wait_max = waited;
  }
  return Took::kWaited;
}

// Another thread changed the thread's priority or hardware thread, as the
// console's KiSetPriorityThread handles it.
void RetargetLocked(State& state, XThread* thread) {
  XThread::HwTurn& record = thread->hw_turn();
  uint32_t hw_thread = 0;
  uint32_t priority = 0;
  const bool takes_turns = TurnFor(thread, &hw_thread, &priority);
  const int8_t held_hw_thread =
      record.hw_thread.load(std::memory_order_relaxed);
  if (held_hw_thread >= 0 && state.hw_threads[held_hw_thread].owner == thread) {
    HwThread& hw = state.hw_threads[held_hw_thread];
    if (takes_turns && hw_thread == uint32_t(held_hw_thread)) {
      // Up: it keeps running. Down: it gives way to a thread in line of the
      // new priority or higher.
      const bool lowered = priority < hw.owner_priority;
      hw.owner_priority = priority;
      record.priority = uint8_t(priority);
      if (!lowered || HighestReady(hw) < int32_t(priority)) {
        return;
      }
    }
    ReleaseLocked(state, thread);
    record.attention.store(1, std::memory_order_release);
    return;
  }
  if (Waiter* waiter = FindQueuedLocked(state, thread)) {
    const uint32_t queued_hw_thread = uint32_t(record.queued_hw_thread);
    if (!takes_turns || hw_thread != queued_hw_thread) {
      EvictLocked(state, thread);
      record.attention.store(1, std::memory_order_release);
      return;
    }
    // Ready with its new priority, at the end of its line, preempting the
    // running thread if it now has a higher priority.
    HwThread& hw = state.hw_threads[queued_hw_thread];
    Dequeue(hw, waiter);
    waiter->priority = priority;
    waiter->eligible_since = SteadyClock::time_point::max();
    record.queued_priority = uint8_t(priority);
    Enqueue(hw, waiter, false);
    if (hw.owner && priority > hw.owner_priority) {
      ++hw.stats[hw.owner_priority].preemptions;
      PassLocked(state, queued_hw_thread, waiter, true, thread, priority);
    } else {
      state.changed[queued_hw_thread].notify_all();
    }
    return;
  }
  // Waiting, or running without its turn: it takes the turn it should have
  // when it next runs or calls the kernel.
  record.attention.store(1, std::memory_order_release);
}

// What --hw_thread_turns_log writes once the mutex is released.
class Log {
 public:
  void FirstTurnLocked(XThread* thread, uint32_t hw_thread, uint32_t priority) {
    if (!cvars::hw_thread_turns_log || thread->hw_turn().logged) {
      return;
    }
    thread->hw_turn().logged = true;
    first_turn_thread_ = thread;
    first_turn_hw_thread_ = hw_thread;
    first_turn_priority_ = priority;
  }

  void StatsLocked(State& state) {
    if (!cvars::hw_thread_turns_log) {
      return;
    }
    const SteadyClock::time_point now = SteadyClock::now();
    if (now - state.stats_start < kStatsPeriod) {
      return;
    }
    using Milliseconds = std::chrono::duration<double, std::milli>;
    const double seconds =
        std::chrono::duration<double>(now - state.stats_start).count();
    state.stats_start = now;
    for (uint32_t hw_thread = 0; hw_thread < kHwThreadCount; ++hw_thread) {
      for (uint32_t priority = 0; priority < kPriorityCount; ++priority) {
        PriorityStats& stats = state.hw_threads[hw_thread].stats[priority];
        if (!stats.turns && !stats.waits) {
          continue;
        }
        stats_.push_back(fmt::format(
            "HwThreadTurns: in {:.1f} s, hardware thread {} priority {}: {} "
            "turns (avg {:.3f} ms, max {:.3f} ms), {} waits in line (avg "
            "{:.3f} ms, max {:.3f} ms), {} round robin, {} preempted, {} "
            "passed while held up in a kernel call",
            seconds, hw_thread, priority, stats.turns,
            stats.turns
                ? Milliseconds(stats.turn_total).count() / double(stats.turns)
                : 0.0,
            Milliseconds(stats.turn_max).count(), stats.waits,
            stats.waits
                ? Milliseconds(stats.wait_total).count() / double(stats.waits)
                : 0.0,
            Milliseconds(stats.wait_max).count(), stats.round_robins,
            stats.preemptions, stats.held_up));
        stats = PriorityStats();
      }
    }
    for (uint32_t hw_thread = 0; hw_thread < kHwThreadCount; ++hw_thread) {
      HwThread& hw = state.hw_threads[hw_thread];
      std::string calls;
      for (HeldUpCall& call : hw.held_up_calls) {
        if (!call.count) {
          continue;
        }
        calls += fmt::format(
            "{}{} x {} (thread {:08X}, seen inside for up "
            "to {:.3f} ms)",
            calls.empty() ? "" : ", ", call.count,
            call.name ? call.name : "others", call.thread_handle,
            Milliseconds(call.longest).count());
        call = HeldUpCall();
      }
      if (!calls.empty()) {
        stats_.push_back(fmt::format(
            "HwThreadTurns: in {:.1f} s, hardware thread {}: passed while "
            "held up in {}",
            seconds, hw_thread, calls));
      }
    }
    const uint64_t kernel_calls = state.kernel_calls.exchange(0);
    stats_.push_back(fmt::format(
        "HwThreadTurns: in {:.1f} s, about {} kernel calls ({:.0f}/s); at "
        "their return {} threads took the turn they should have ({} waited "
        "in line), {} waited for a lower IRQL or the end of a wait",
        seconds, kernel_calls, double(kernel_calls) / seconds,
        state.checkpoint_turns.exchange(0), state.checkpoint_waits.exchange(0),
        state.checkpoint_deferrals.exchange(0)));
  }

  // The name is read here, without the mutex: it takes the thread's own lock.
  void Write() const {
    if (first_turn_thread_) {
      XELOGI(
          "HwThreadTurns: thread {:08X} '{}' takes turns on hardware thread "
          "{} at priority {}",
          first_turn_thread_->handle(),
          first_turn_thread_->thread_name_snapshot(), first_turn_hw_thread_,
          first_turn_priority_);
    }
    for (const std::string& line : stats_) {
      XELOGI("{}", line);
    }
  }

 private:
  // The current thread, which outlives the Log.
  XThread* first_turn_thread_ = nullptr;
  uint32_t first_turn_hw_thread_ = 0;
  uint32_t first_turn_priority_ = 0;
  std::vector<std::string> stats_;
};

// A thread taken out of the line by a termination ends here, before it
// touches its XThread, which may be gone: its cancellation was held off while
// it waited. On macOS, where cancelling does not unwind the stack; nothing
// happens without a pending cancellation (a suspend, a priority change).
void AfterEviction() {
#if XE_PLATFORM_MAC
  pthread_testcancel();
#endif
}

// Waking from a wait (KiUnwaitThread): a whole quantum from priority 18; below,
// a sixth less unless the thread's base priority is at its cap, whole again
// once used up.
void WakeQuantumLocked(XThread* thread, uint32_t priority) {
  XThread::HwTurn& record = thread->hw_turn();
  if (priority >= kNoQuantumPriority) {
    SetQuantumLeft(record, kQuantum);
    return;
  }
  const X_KTHREAD* kthread = thread->guest_object<X_KTHREAD>();
  if (kthread->base_priority >= kthread->max_dynamic_priority) {
    return;
  }
  const SteadyClock::duration left = QuantumLeft(record) - kWakeQuantumCost;
  SetQuantumLeft(record, left > SteadyClock::duration::zero()
                             ? left
                             : SteadyClock::duration(kQuantum));
}

// The thread's priority was set (KeSetPriorityThread, KeSetBasePriorityThread):
// a whole quantum.
void WholeQuantumLocked(State& state, XThread* thread) {
  XThread::HwTurn& record = thread->hw_turn();
  SetQuantumLeft(record, kQuantum);
  const int8_t hw_thread = record.hw_thread.load(std::memory_order_relaxed);
  if (hw_thread >= 0 && state.hw_threads[hw_thread].owner == thread) {
    state.hw_threads[hw_thread].quantum_end = SteadyClock::now() + kQuantum;
  }
}

// woke: after a wait that blocked.
Took BeginTurn(XThread* thread, bool woke) {
  if (!thread) {
    return Took::kNothing;
  }
  // Before the priority is read: a change after it sets attention again.
  thread->hw_turn().attention.exchange(0, std::memory_order_acquire);
  uint32_t hw_thread = 0;
  uint32_t priority = 0;
  if (!TurnFor(thread, &hw_thread, &priority)) {
    HwThreadTurns::End(thread);
    return Took::kNothing;
  }
  State& state = GetState();
  Log log;
  Took took;
  {
    LockGuardScope guard;
    std::unique_lock<std::mutex> lock(state.mutex);
    if (woke) {
      WakeQuantumLocked(thread, priority);
    }
    took = TakeLocked(state, lock, thread, hw_thread, priority, false);
    if (took != Took::kEvicted) {
      log.FirstTurnLocked(thread, hw_thread, priority);
    }
    log.StatsLocked(state);
  }
  log.Write();
  if (took == Took::kEvicted) {
    AfterEviction();
  }
  return took;
}

bool AtRaisedIrql(cpu::ppc::PPCContext* context) {
  if (!context || !context->r[13]) {
    return false;
  }
  return context->TranslateVirtualGPR<const X_KPCR*>(context->r[13])
             ->current_irql >= kDispatchLevel;
}

// When a kernel call returns to guest code: the thread takes the turn it
// should have if it changed while it ran.
void Checkpoint(XThread* thread, cpu::ppc::PPCContext* context) {
  thread_local uint32_t kernel_calls = 0;
  if (cvars::hw_thread_turns_log && ++kernel_calls >= kKernelCallBatch) {
    GetState().kernel_calls.fetch_add(kernel_calls, std::memory_order_relaxed);
    kernel_calls = 0;
  }
  XThread::HwTurn& record = thread->hw_turn();
  if (!record.attention.load(std::memory_order_relaxed)) {
    return;
  }
  // Not inside a wait that gave the turn up (guest code a wait runs), and
  // not at raised IRQL, where the console does not switch threads either:
  // the next kernel call takes the turn.
  if (record.wait_depth || AtRaisedIrql(context)) {
    if (cvars::hw_thread_turns_log) {
      GetState().checkpoint_deferrals.fetch_add(1, std::memory_order_relaxed);
    }
    return;
  }
  const Took took = BeginTurn(thread, false);
  if (cvars::hw_thread_turns_log &&
      (took == Took::kAtOnce || took == Took::kWaited)) {
    State& state = GetState();
    state.checkpoint_turns.fetch_add(1, std::memory_order_relaxed);
    if (took == Took::kWaited) {
      state.checkpoint_waits.fetch_add(1, std::memory_order_relaxed);
    }
  }
}

// One more kernel call entered (+1) or returned from (-1). Only the thread
// writes its count, so a load and a store are enough.
void CountKernelCall(XThread* thread, int64_t depth_change) {
  std::atomic<uint64_t>& calls = thread->hw_turn().kernel_calls;
  calls.store(calls.load(std::memory_order_relaxed) + (uint64_t(1) << 32) +
                  uint64_t(depth_change),
              std::memory_order_release);
}

}  // namespace

void HwThreadTurns::Begin(XThread* thread) { BeginTurn(thread, false); }

void HwThreadTurns::End(XThread* thread) {
  if (!thread) {
    return;
  }
  XThread::HwTurn& record = thread->hw_turn();
  // Only the thread itself takes a turn, so it skips the mutex when it has
  // none. Another thread (a suspend, a termination) reads the record under it.
  const bool self = XThread::IsInThread(thread);
  if (self && record.hw_thread.load(std::memory_order_relaxed) < 0) {
    return;
  }
  State& state = GetState();
  LockGuardScope guard;
  std::lock_guard<std::mutex> lock(state.mutex);
  ReleaseLocked(state, thread);
  if (self) {
    // Blocks: a preemption it ran on through is over.
    record.preempted = false;
  } else {
    // Not left waiting in line while suspended, or for good once terminated.
    EvictLocked(state, thread);
    if (cvars::hw_thread_turns_priority > 0) {
      record.attention.store(1, std::memory_order_release);
    }
  }
}

void HwThreadTurns::Yield(XThread* thread) {
  if (!thread ||
      thread->hw_turn().hw_thread.load(std::memory_order_relaxed) < 0) {
    return;
  }
  State& state = GetState();
  Log log;
  Took took = Took::kNothing;
  {
    LockGuardScope guard;
    std::unique_lock<std::mutex> lock(state.mutex);
    XThread::HwTurn& record = thread->hw_turn();
    const int8_t held_hw_thread =
        record.hw_thread.load(std::memory_order_relaxed);
    if (held_hw_thread < 0) {
      return;
    }
    const HwThread& held = state.hw_threads[held_hw_thread];
    const bool running = held.owner == thread;
    if (running && !held.ready_mask) {
      // No thread is ready there: it carries on.
      return;
    }
    // The first in line of the highest priority runs, and this thread waits
    // in line behind its priority without preempting it, with a whole quantum
    // (NtYieldExecution).
    ReleaseLocked(state, thread);
    SetQuantumLeft(record, kQuantum);
    record.attention.exchange(0, std::memory_order_acquire);
    uint32_t hw_thread = 0;
    uint32_t priority = 0;
    if (TurnFor(thread, &hw_thread, &priority)) {
      took = TakeLocked(state, lock, thread, hw_thread, priority,
                        running && hw_thread == uint32_t(held_hw_thread));
    }
    log.StatsLocked(state);
  }
  log.Write();
  if (took == Took::kEvicted) {
    AfterEviction();
  }
}

bool HwThreadTurns::Holds(XThread* thread) {
  if (!thread ||
      thread->hw_turn().hw_thread.load(std::memory_order_relaxed) < 0) {
    return false;
  }
  State& state = GetState();
  LockGuardScope guard;
  std::lock_guard<std::mutex> lock(state.mutex);
  const XThread::HwTurn& record = thread->hw_turn();
  const int8_t hw_thread = record.hw_thread.load(std::memory_order_relaxed);
  return hw_thread >= 0 && state.hw_threads[hw_thread].owner == thread;
}

void HwThreadTurns::Update(XThread* thread, cpu::ppc::PPCContext* context,
                           bool priority_set) {
  if (!thread || cvars::hw_thread_turns_priority <= 0) {
    return;
  }
  State& state = GetState();
  if (priority_set) {
    LockGuardScope guard;
    std::lock_guard<std::mutex> lock(state.mutex);
    WholeQuantumLocked(state, thread);
  }
  if (XThread::IsInThread(thread)) {
    if (AtRaisedIrql(context)) {
      // The switch waits for the IRQL to drop, as on the console.
      thread->hw_turn().attention.store(1, std::memory_order_release);
      return;
    }
    Begin(thread);
    return;
  }
  LockGuardScope guard;
  std::lock_guard<std::mutex> lock(state.mutex);
  RetargetLocked(state, thread);
}

void HwThreadTurns::PriorityChanged(XThread* thread, int32_t old_priority,
                                    int32_t new_priority) {
  const int32_t from = cvars::hw_thread_turns_priority;
  if (!thread || from <= 0 || old_priority == new_priority ||
      (old_priority < from && new_priority < from)) {
    return;
  }
  thread->hw_turn().attention.store(1, std::memory_order_release);
}

HwThreadTurns::KernelCall::KernelCall(const char* name)
    : thread_(XThread::GetCurrentThread()), outer_name_(nullptr) {
  if (thread_) {
    std::atomic<const char*>& call = thread_->hw_turn().kernel_call;
    outer_name_ = call.load(std::memory_order_relaxed);
    call.store(name, std::memory_order_relaxed);
    CountKernelCall(thread_, 1);
  }
}

HwThreadTurns::KernelCall::~KernelCall() {
  if (thread_) {
    thread_->hw_turn().kernel_call.store(outer_name_,
                                         std::memory_order_relaxed);
    CountKernelCall(thread_, -1);
  }
}

void HwThreadTurns::KernelCall::Return(cpu::ppc::PPCContext* context) {
  XThread* thread = thread_;
  if (!thread) {
    return;
  }
  thread_ = nullptr;
  thread->hw_turn().kernel_call.store(outer_name_, std::memory_order_relaxed);
  CountKernelCall(thread, -1);
  Checkpoint(thread, context);
}

HwThreadTurns::WaitScope::WaitScope(XThread* thread, bool may_block)
    : thread_(may_block ? thread : nullptr),
      uncaught_exceptions_(std::uncaught_exceptions()) {
  if (thread_) {
    ++thread_->hw_turn().wait_depth;
    End(thread_);
  }
}

HwThreadTurns::WaitScope::~WaitScope() {
  if (!thread_) {
    return;
  }
  --thread_->hw_turn().wait_depth;
  if (std::uncaught_exceptions() <= uncaught_exceptions_) {
    BeginTurn(thread_, true);
  }
}

}  // namespace kernel
}  // namespace xe
