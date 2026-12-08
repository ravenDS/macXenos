/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/hw_thread_turns.h"

#include <atomic>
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
#include "xenia/kernel/xthread.h"

#if !XE_PLATFORM_WIN32
#include <pthread.h>
#endif

DEFINE_int32(
    hw_thread_turns_priority, 17,
    "Guest threads at this priority or higher that share a hardware thread "
    "and a priority take turns, as on the console, where a thread only "
    "interrupts one of strictly lower priority: 17 is the highest a title "
    "thread gets (time critical and audio threads), 1 is every thread "
    "(experimental), 0 is off (all threads run in parallel).",
    "Kernel");
DEFINE_bool(hw_thread_turns_log, false,
            "Log the threads that take turns on a hardware thread, and every "
            "5 s how often and how long they waited for their turn.",
            "Kernel");

namespace xe {
namespace kernel {

namespace {

constexpr uint32_t kHwThreadCount = 6;
constexpr uint32_t kPriorityCount = 32;
// A title thread's quantum: 60, less 3 at each 1 ms clock tick.
constexpr std::chrono::milliseconds kQuantum(20);
constexpr std::chrono::seconds kStatsPeriod(5);

using SteadyClock = std::chrono::steady_clock;

struct Turn {
  // Never dereferenced, only compared: a thread that ended with the turn
  // leaves it here until its XThread is destroyed or the turn is taken over.
  XThread* owner = nullptr;
  SteadyClock::time_point owner_since;
  // The threads waiting for the turn, in the order they wanted it, as the
  // console's ready list. Empty while owner is null: a released turn goes
  // straight to the first of them.
  std::deque<XThread*> waiting;
  // --hw_thread_turns_log, since the last summary.
  uint64_t waits = 0;
  uint64_t takeovers = 0;
  SteadyClock::duration wait_total{};
  SteadyClock::duration wait_max{};
};

struct State {
  std::mutex mutex;
  std::condition_variable turn_changed[kHwThreadCount];
  Turn turns[kHwThreadCount][kPriorityCount];
  SteadyClock::time_point stats_start = SteadyClock::now();
};

State& GetState() {
  static State state;
  return state;
}

// Wraps every use of the turns' mutex. A thread terminated from another one
// (cancelled, at once on macOS) must not end holding the mutex or end while
// in line, which would leave it in the line for good, and a thread suspended
// from another one (parked in a signal handler) must not park holding the
// mutex: both are held off until the scope ends, when the mutex is released.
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

// The turn the thread should have now, from its current priority and hardware
// thread, or false if it does not take turns.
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

// The thread gives up the turn it has a record of: if it still has it, the
// first thread waiting for it gets it.
void ReleaseLocked(State& state, XThread* thread) {
  XThread::HwTurn& record = thread->hw_turn();
  const int8_t hw_thread = record.hw_thread.load(std::memory_order_relaxed);
  if (hw_thread < 0) {
    return;
  }
  Turn& turn = state.turns[hw_thread][record.priority];
  // Not the owner any more if another thread took the turn over.
  if (turn.owner == thread) {
    if (turn.waiting.empty()) {
      turn.owner = nullptr;
    } else {
      turn.owner = turn.waiting.front();
      turn.waiting.pop_front();
      turn.owner_since = SteadyClock::now();
      state.turn_changed[hw_thread].notify_all();
    }
  }
  record.hw_thread.store(-1, std::memory_order_relaxed);
}

// The thread takes the given turn, waiting in line for it if another thread
// has it.
void TakeLocked(State& state, std::unique_lock<std::mutex>& lock,
                XThread* thread, uint32_t hw_thread, uint32_t priority) {
  XThread::HwTurn& record = thread->hw_turn();
  Turn& turn = state.turns[hw_thread][priority];
  const int8_t held_hw_thread =
      record.hw_thread.load(std::memory_order_relaxed);
  if (held_hw_thread >= 0) {
    if (uint32_t(held_hw_thread) == hw_thread && record.priority == priority &&
        turn.owner == thread) {
      return;
    }
    // Another turn, or this one taken over by another thread.
    ReleaseLocked(state, thread);
  }
  if (!turn.owner) {
    turn.owner = thread;
    turn.owner_since = SteadyClock::now();
  } else {
    // Another thread has the turn: wait in line until it is handed over, or
    // until this thread is first in line and the owner has had a quantum,
    // when the console would switch to this one.
    const SteadyClock::time_point wait_start = SteadyClock::now();
    bool took_over = false;
    turn.waiting.push_back(thread);
    while (turn.owner != thread) {
      if (turn.waiting.front() != thread) {
        state.turn_changed[hw_thread].wait(lock);
        continue;
      }
      const SteadyClock::time_point quantum_end = turn.owner_since + kQuantum;
      if (SteadyClock::now() >= quantum_end) {
        turn.waiting.pop_front();
        turn.owner = thread;
        turn.owner_since = SteadyClock::now();
        took_over = true;
        // The next in line counts the quantum from here.
        state.turn_changed[hw_thread].notify_all();
        break;
      }
      state.turn_changed[hw_thread].wait_until(lock, quantum_end);
    }
    const SteadyClock::duration waited = SteadyClock::now() - wait_start;
    ++turn.waits;
    turn.wait_total += waited;
    if (waited > turn.wait_max) {
      turn.wait_max = waited;
    }
    if (took_over) {
      ++turn.takeovers;
    }
  }
  record.priority = uint8_t(priority);
  record.hw_thread.store(int8_t(hw_thread), std::memory_order_relaxed);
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
        Turn& turn = state.turns[hw_thread][priority];
        if (!turn.waits) {
          continue;
        }
        stats_.push_back(fmt::format(
            "HwThreadTurns: in {:.1f} s, hardware thread {} priority {}: {} "
            "waits for the turn (avg {:.3f} ms, max {:.3f} ms), {} taken "
            "over after a quantum",
            seconds, hw_thread, priority, turn.waits,
            Milliseconds(turn.wait_total).count() / double(turn.waits),
            Milliseconds(turn.wait_max).count(), turn.takeovers));
        turn.waits = 0;
        turn.takeovers = 0;
        turn.wait_total = {};
        turn.wait_max = {};
      }
    }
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

}  // namespace

void HwThreadTurns::Begin(XThread* thread) {
  uint32_t hw_thread = 0;
  uint32_t priority = 0;
  if (!TurnFor(thread, &hw_thread, &priority)) {
    End(thread);
    return;
  }
  State& state = GetState();
  Log log;
  {
    LockGuardScope guard;
    std::unique_lock<std::mutex> lock(state.mutex);
    TakeLocked(state, lock, thread, hw_thread, priority);
    log.FirstTurnLocked(thread, hw_thread, priority);
    log.StatsLocked(state);
  }
  log.Write();
}

void HwThreadTurns::End(XThread* thread) {
  if (!thread) {
    return;
  }
  // Only the thread itself takes a turn, so it skips the mutex when it has
  // none. Another thread (a suspend, a termination) reads the record under it.
  if (thread->hw_turn().hw_thread.load(std::memory_order_relaxed) < 0 &&
      thread == XThread::GetCurrentThread()) {
    return;
  }
  State& state = GetState();
  LockGuardScope guard;
  std::lock_guard<std::mutex> lock(state.mutex);
  ReleaseLocked(state, thread);
}

void HwThreadTurns::Yield(XThread* thread) {
  if (!thread ||
      thread->hw_turn().hw_thread.load(std::memory_order_relaxed) < 0) {
    return;
  }
  State& state = GetState();
  Log log;
  {
    LockGuardScope guard;
    std::unique_lock<std::mutex> lock(state.mutex);
    const XThread::HwTurn& record = thread->hw_turn();
    const int8_t held_hw_thread =
        record.hw_thread.load(std::memory_order_relaxed);
    if (held_hw_thread < 0) {
      return;
    }
    const Turn& held = state.turns[held_hw_thread][record.priority];
    if (held.owner == thread && held.waiting.empty()) {
      // No other thread of its priority is ready there: it carries on.
      return;
    }
    // The first in line runs, and this thread waits in line behind it.
    ReleaseLocked(state, thread);
    uint32_t hw_thread = 0;
    uint32_t priority = 0;
    if (TurnFor(thread, &hw_thread, &priority)) {
      TakeLocked(state, lock, thread, hw_thread, priority);
    }
    log.StatsLocked(state);
  }
  log.Write();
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
  return hw_thread >= 0 &&
         state.turns[hw_thread][record.priority].owner == thread;
}

void HwThreadTurns::Update(XThread* thread) {
  if (!thread) {
    return;
  }
  if (thread == XThread::GetCurrentThread()) {
    Begin(thread);
  } else {
    End(thread);
  }
}

HwThreadTurns::WaitScope::WaitScope(XThread* thread, bool may_block)
    : thread_(may_block ? thread : nullptr),
      uncaught_exceptions_(std::uncaught_exceptions()) {
  if (thread_) {
    End(thread_);
  }
}

HwThreadTurns::WaitScope::~WaitScope() {
  if (thread_ && std::uncaught_exceptions() <= uncaught_exceptions_) {
    Begin(thread_);
  }
}

}  // namespace kernel
}  // namespace xe
