/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/kernel/xiocompletion.h"

#include "xenia/kernel/hw_thread_turns.h"
#include "xenia/kernel/xthread.h"

namespace xe {
namespace kernel {

XIOCompletion::XIOCompletion(KernelState* kernel_state)
    : XObject(kernel_state, kObjectType) {
  notification_semaphore_ = threading::Semaphore::Create(0, kMaxNotifications);
  assert_not_null(notification_semaphore_);
}

XIOCompletion::~XIOCompletion() = default;

void XIOCompletion::QueueNotification(IONotification& notification) {
  std::unique_lock<std::mutex> lock(notification_lock_);

  notifications_.push(notification);
  notification_semaphore_->Release(1, nullptr);
}

bool XIOCompletion::WaitForNotification(uint64_t wait_ticks,
                                        IONotification* notify) {
  auto ms = std::chrono::milliseconds(TimeoutTicksToMs(wait_ticks));
  // A thread with its turn on its hardware thread (HwThreadTurns) keeps it
  // when a packet is queued already, as in XObject::Wait().
  XThread* waiting_thread = XThread::GetCurrentThread();
  const bool may_block = ms.count() != 0;
  auto res = threading::WaitResult::kTimeout;
  if (may_block && HwThreadTurns::Holds(waiting_thread)) {
    res = threading::Wait(notification_semaphore_.get(), false,
                          std::chrono::milliseconds(0));
  }
  const bool done = res != threading::WaitResult::kTimeout;
  HwThreadTurns::WaitScope turn(waiting_thread, may_block && !done);
  if (!done) {
    res = threading::Wait(notification_semaphore_.get(), false, ms);
  }
  if (res == threading::WaitResult::kSuccess) {
    std::unique_lock<std::mutex> lock(notification_lock_);
    assert_false(notifications_.empty());

    std::memcpy(notify, &notifications_.front(), sizeof(IONotification));
    notifications_.pop();

    return true;
  }

  return false;
}

}  // namespace kernel
}  // namespace xe
