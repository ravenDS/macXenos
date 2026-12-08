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

// The console runs each thread on the one hardware thread it is bound to, one
// thread at a time: the highest priority ready thread. A thread that becomes
// ready only interrupts the running one if its priority is strictly higher,
// and the interrupted thread goes back in line first of its priority. Threads
// of the same priority take turns: the running one keeps the hardware thread
// until it blocks, yields or has used up its quantum, and the next one is the
// first that became ready. A thread's quantum (20 ms for a title; none from
// priority 18) is used up only while it runs and lasts across its turns: an
// interrupted thread goes on with what is left, waking from a wait costs a
// sixth of it below priority 18 unless the thread's base priority is at its
// cap, and it is whole again at its end, after a yield and when the priority
// is set. Guest threads run on host threads in parallel here,
// so two threads that never run at the same time on the console could. This
// runs the guest threads at or above --hw_thread_turns_priority the console's
// way on each hardware thread. Lower priorities and host threads are left
// alone.
//
// A thread wants its hardware thread when it starts and whenever it runs again
// after a wait that blocked, a sleep or a yield, and gives it up when it
// blocks, sleeps, yields, is suspended or ends. A wait on an object that is
// signaled already does not block and keeps it. A hardware thread that is
// given up goes straight to the first thread in line of the highest priority,
// so the thread that gave it up cannot take it back first. Sleep(0) and
// NtYieldExecution let any thread in line run, lower priorities included.
//
// The console switches threads at any instruction; here a running thread can
// only be stopped where it calls the kernel. A thread that lost its hardware
// thread while it ran (preempted by a higher priority, taken over at the end of
// its quantum, given up by a suspend or a priority change from another thread,
// its priority decayed) takes the turn it should have when its next kernel
// call returns to guest code, waiting in line if needed, unless it is at
// raised IRQL (holding a spinlock), where the console does not switch either.
// Guest code that never calls the kernel runs on until it does.
//
// A thread can be held up on the host inside a kernel call (file I/O, a
// dialog) where the console would have blocked: once it has been inside one
// kernel call for 10 ms, the next thread in line runs, whatever its priority.
// This is also what keeps a hardware thread from being held for good by a
// thread that waits on the host for one in line.
class HwThreadTurns {
 public:
  // The current thread runs guest code from here: takes the hardware thread
  // it should have now, waiting in line for it if another thread has it, and
  // gives up one it should not have (its priority or hardware thread changed).
  static void Begin(XThread* thread);
  // The thread stops running guest code (a blocking wait, a sleep, a suspend,
  // the end): its hardware thread goes to the first thread in line. From
  // another thread, also takes the thread out of the line it waits in, and
  // has it take the turn it should have at its next kernel call.
  static void End(XThread* thread);
  // Sleep(0) and NtYieldExecution: the first thread in line, of any priority,
  // runs before this one, which waits in line behind its priority.
  static void Yield(XThread* thread);
  // Whether the thread runs in its turn.
  static bool Holds(XThread* thread);
  // The thread's priority (priority_set) or hardware thread was changed, from
  // a guest context. Setting a priority gives the thread a whole quantum, as
  // on the console. The current thread takes the turn it should have now, or
  // at its next kernel call at raised IRQL. Another thread keeps running if
  // its priority went up, gives way if it went down below a thread in line,
  // moves in line if it waits in one (and preempts the running thread if it
  // now has a higher priority), and otherwise takes the turn it should have
  // at its next kernel call.
  static void Update(XThread* thread, cpu::ppc::PPCContext* context,
                     bool priority_set);
  // The thread's priority changed without the turns being updated (the
  // quantum decay, from the clock): it takes the turn it should have at its
  // next kernel call. Lock free.
  static void PriorityChanged(XThread* thread, int32_t old_priority,
                              int32_t new_priority);

  // A kernel call (the export trampoline, with the export's name). Counts
  // it, so a thread held up in one can be passed (and the log can say in
  // which), and when it returns to guest code (Return), has the current
  // thread take the turn it should have if it changed while it ran.
  class KernelCall {
   public:
    explicit KernelCall(const char* name);
    // Left without Return: an exception unwinding the stack.
    ~KernelCall();
    void Return(cpu::ppc::PPCContext* context);
    KernelCall(const KernelCall&) = delete;
    KernelCall& operator=(const KernelCall&) = delete;

   private:
    XThread* thread_;
    const char* outer_name_;
  };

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
