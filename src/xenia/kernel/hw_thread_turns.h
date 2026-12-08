/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_KERNEL_HW_THREAD_TURNS_H_
#define XENIA_KERNEL_HW_THREAD_TURNS_H_

#include <cstdint>

namespace xe {
namespace cpu {
namespace ppc {
struct PPCContext_s;
typedef PPCContext_s PPCContext;
}  // namespace ppc
}  // namespace cpu
namespace kernel {

class XThread;

// The console runs each thread on the one hardware thread it is bound to, and
// a thread that becomes ready only interrupts the running one if its priority
// is strictly higher. Threads of the same priority on a hardware thread take
// turns: the running one keeps the hardware thread until it blocks, yields or
// has used up its quantum (20 ms for a title), and the next one is the first
// that became ready. Guest threads run on host threads in parallel here, so
// two threads that never run at the same time on the console could. This
// makes the guest threads at or above --hw_thread_turns_priority that share a
// hardware thread and a priority take turns the same way. Lower priorities and
// host threads are left alone.
//
// A thread takes its turn when it starts and whenever it runs again after a
// wait that blocked, a sleep or a yield, and gives it up when it blocks,
// sleeps, yields, is suspended or ends. A wait on an object that is signaled
// already does not block and keeps the turn. A released turn goes straight to
// the first thread waiting for it, so the thread that released it cannot take
// it back first. When the thread with the turn has had it for a quantum, the
// first one waiting takes it over, as the console's round robin does below
// priority 18. The console does not time-slice priority 18 and above; the
// takeover still applies there, as the way out for a thread held up on the
// host (file I/O, a dialog) where the console would have blocked in a wait.
//
// The console switches threads at any instruction; here a running thread can
// only be stopped where it calls the kernel. A thread whose turn changed while
// it ran (taken over, given up by a suspend or a priority change from another
// thread, its priority decayed) takes the turn it should have when its next
// kernel call returns to guest code, waiting in line if another thread has
// it, unless it is at raised IRQL (holding a spinlock), where the console
// does not switch either. Guest code that never calls the kernel is only
// stopped by the quantum takeover.
class HwThreadTurns {
 public:
  // The current thread runs guest code from here: takes the turn it should
  // have now, waiting in line for it if another thread has it, and gives up
  // one it should not have (its priority or hardware thread changed).
  static void Begin(XThread* thread);
  // The thread stops running guest code (a blocking wait, a sleep, a suspend,
  // the end): its turn goes to the first thread waiting for it. From another
  // thread, also takes the thread out of the line it waits in, and has it take
  // the turn it should have at its next kernel call.
  static void End(XThread* thread);
  // Sleep(0) and NtYieldExecution: the first thread waiting for the turn runs
  // before this one, which waits in line behind it, as on the console.
  static void Yield(XThread* thread);
  // Whether the thread has its turn.
  static bool Holds(XThread* thread);
  // The thread's priority or hardware thread was changed. The current thread
  // takes the turn it should have now (Begin); another thread loses its turn
  // (End) and takes the new one at its next kernel call.
  static void Update(XThread* thread);
  // The thread's priority changed without the turns being updated (the
  // quantum decay, from the clock): it takes the turn it should have at its
  // next kernel call. Lock free.
  static void PriorityChanged(XThread* thread, int32_t old_priority,
                              int32_t new_priority);
  // Every kernel call, when it returns to guest code: the current thread
  // takes the turn it should have if its turn changed while it ran.
  static void Checkpoint(cpu::ppc::PPCContext* context);

  // Gives the turn up for a wait that can block and takes it again when the
  // wait is over (Begin), after any priority boost from it. Not when the wait
  // ends by an exception unwinding the stack.
  class WaitScope {
   public:
    WaitScope(XThread* thread, bool may_block);
    ~WaitScope();
    WaitScope(const WaitScope&) = delete;
    WaitScope& operator=(const WaitScope&) = delete;

   private:
    XThread* thread_;
    int uncaught_exceptions_;
  };
};

}  // namespace kernel
}  // namespace xe

#endif  // XENIA_KERNEL_HW_THREAD_TURNS_H_
