//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Linux implementation of POSIX semaphores.
///
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIBC_SRC_SEMAPHORE_LINUX_SEMAPHORE_H
#define LLVM_LIBC_SRC_SEMAPHORE_LINUX_SEMAPHORE_H

#include "hdr/errno_macros.h"
#include "hdr/limits_macros.h"
#include "hdr/offsetof_macros.h"
#include "hdr/sys_stat_macros.h"
#include "hdr/time_macros.h"
#include "hdr/types/clockid_t.h"
#include "hdr/types/mode_t.h"
#include "hdr/types/sem_t.h"
#include "hdr/types/size_t.h"
#include "hdr/types/struct_timespec.h"
#include "hdr/types/uid_t.h"
#include "src/__support/CPP/atomic.h"
#include "src/__support/common.h"
#include "src/__support/error_or.h"
#include "src/__support/libc_assert.h"
#include "src/__support/macros/attributes.h"
#include "src/__support/macros/null_check.h"
#include "src/__support/threads/futex_utils.h"
#include "src/__support/time/abs_timeout.h"

namespace LIBC_NAMESPACE_DECL {

class Semaphore {
  Futex value;
  unsigned int canary;

  // Whether the semaphore is shared between processes.
  LIBC_PREFERED_TYPE(bool) unsigned int is_shared : 1;

  // A private constant canary used to detect use of uninitialized or
  // destroyed semaphores. Chose "SEM1" in ASCII (0x53='S', 0x45='E',
  // 0x4D='M', 0x31='1').
  static constexpr unsigned int SEM_CANARY = 0x53454D31U;

  // Helper function for timed blocking wait, wait for a required
  // absolute timeout.
  LIBC_INLINE int wait_until(internal::AbsTimeout timeout) {
    while (trywait() != 0) {
      // POSIX has a signal handler end the wait with EINTR.
      auto wait_or =
          value.wait(/*expected=*/0, timeout, is_shared, FutexSigAction::Exit);

      // returned error is not a benign race EAGAIN
      if (!wait_or.has_value() && wait_or.error() != EAGAIN) {

        // ETIMEDOUT still needs a final trywait() in case a post() raced with
        // the deadline
        if (wait_or.error() == ETIMEDOUT && trywait() == 0)
          return 0;

        // Any other error (e.g. EINVAL/EFAULT)
        return wait_or.error();
      }
    }
    return 0;
  }

public:
  LIBC_INLINE constexpr Semaphore(unsigned int value, bool shared)
      : value(value), canary(SEM_CANARY), is_shared(shared) {
    // The public sem_t mirrors the layout of the internal Semaphore class.
    // At entrypoints sem_t object operate through a reinterpret_cast,
    // so they must be the same layout.
    static_assert(sizeof(Semaphore) == sizeof(sem_t) &&
                      alignof(Semaphore) == alignof(sem_t),
                  "The public sem_t type must be of the same size and "
                  "alignment as the internal semaphore type.");
    static_assert(offsetof(Semaphore, value) == offsetof(sem_t, __value),
                  "The semaphore count must be at the offset of "
                  "sem_t::__value.");
    static_assert(offsetof(Semaphore, canary) == offsetof(sem_t, __canary),
                  "The canary must be at the offset of sem_t::__canary.");
  }

  // Sanity check to detect use of uninitialized or destroyed semaphores.
  LIBC_INLINE constexpr bool is_valid() const { return canary == SEM_CANARY; }

  // Sanity check for named semaphores backed by shared memory.
  LIBC_INLINE constexpr bool is_valid_shared() const {
    return is_valid() && is_shared;
  }

  LIBC_INLINE void destroy() {
    // Destroying a semaphore while threads are blocked on it is undefined
    // behavior. Similarly, using a destroyed semaphore is undefined.
    // Therefore no concurrency safe destruction is required here,
    // RELAXED memory ordering is sufficient.
    value.store(0, cpp::MemoryOrder::RELAXED);
    canary = 0;
  }

  LIBC_INLINE int getvalue() const {
    // get value is informational, not a synchronization op.
    // RELAXED ordering is enough.
    // TODO: handle the case where the semaphore is locked.
    return static_cast<int>(
        const_cast<Futex &>(value).load(cpp::MemoryOrder::RELAXED));
  }

  // Atomically increments the semaphore value and
  // wakes one blocked waiter if any.
  LIBC_INLINE int post() {
    FutexWordType v = value.load(cpp::MemoryOrder::RELAXED);

    do {
      if (v >= SEM_VALUE_MAX)
        return EOVERFLOW;
      // RELEASE on success, since post should publish prior writes
      // RELAXED on failure, since no synchronization event occurs
    } while (!value.compare_exchange_weak(v, v + 1, cpp::MemoryOrder::RELEASE,
                                          cpp::MemoryOrder::RELAXED));

    // Wake one waiter if any,
    // waiter selection is left to linux futex implementation.
    value.notify_one(is_shared);
    return 0;
  }

  // Attempts to decrement the semaphore value without blocking.
  LIBC_INLINE int trywait() {
    FutexWordType v = value.load(cpp::MemoryOrder::RELAXED);

    while (v > 0) {
      // ACQUIRE on success to synchronize with the matching post().
      if (value.compare_exchange_weak(v, v - 1, cpp::MemoryOrder::ACQUIRE,
                                      cpp::MemoryOrder::RELAXED))
        return 0;
    }

    return EAGAIN;
  }

  // Blocking wait, decrements the value when positive, or blocks until a
  // post() makes it positive again.
  LIBC_INLINE int wait() {
    while (trywait() != 0) {
      // Blocks when value was zero.
      // Futex wait re-checks the value atomically,
      // so a racing post() before sleep is not lost.
      // Spurious wakeups just send back to trywait().
      auto wait_or = value.wait(/*expected=*/0, /*timeout=*/cpp::nullopt,
                                is_shared, FutexSigAction::Exit);

      // A successful wake or EAGAIN both just send it back to trywait().
      // Any other error is unexpected.
      if (!wait_or.has_value() && wait_or.error() != EAGAIN)
        return wait_or.error();
    }
    return 0;
  }

  // Blocking wait against an absolute CLOCK_REALTIME deadline.
  LIBC_INLINE int timedwait(const timespec *abstime) {
    return clockwait(CLOCK_REALTIME, abstime);
  }

  // Blocking wait against a deadline on the given clock:
  // CLOCK_REALTIME or CLOCK_MONOTONIC
  LIBC_INLINE int clockwait(clockid_t clock_id, const timespec *abstime) {
    if (clock_id != CLOCK_MONOTONIC && clock_id != CLOCK_REALTIME)
      return EINVAL;

    // If the semaphore can be locked immediately, succeed without consulting
    // the clock or dereferencing abstime.
    if (trywait() == 0)
      return 0;

    LIBC_CRASH_ON_NULLPTR(abstime);

    bool is_realtime = (clock_id == CLOCK_REALTIME);
    auto timeout =
        internal::AbsTimeout::from_timespec(*abstime, /*realtime=*/is_realtime);
    if (LIBC_LIKELY(timeout.has_value()))
      return wait_until(timeout.value());

    internal::AbsTimeout::Error err = timeout.error();
    LIBC_ASSERT(err == internal::AbsTimeout::Error::Invalid ||
                err == internal::AbsTimeout::Error::BeforeEpoch);
    switch (err) {
    case internal::AbsTimeout::Error::Invalid:
      return EINVAL;
    case internal::AbsTimeout::Error::BeforeEpoch:
      return ETIMEDOUT;
    }

    __builtin_trap();
  }

  // Named semaphore operations.
  // creates or opens a named semaphore backed by a file in /dev/shm/.
  // When O_CREAT is specified in oflag, mode and value are used for
  // initialization.
  static ErrorOr<Semaphore *> open(const char *name, int oflag, mode_t mode,
                                   unsigned int value);

  // unmaps a named semaphore.
  static int close(Semaphore *sem);

  // removes a named semaphore from the filesystem.
  static int unlink(const char *name);
};

namespace internal {

LIBC_INLINE constexpr int parse_protected_regular(const char *buf, size_t len) {
  if (buf == nullptr || len == 0)
    return 2;
  bool valid_len = (len == 1) || (len == 2 && buf[1] == '\n');
  if (!valid_len)
    return 2;
  if (buf[0] == '0')
    return 0;
  if (buf[0] == '1')
    return 1;
  return 2;
}

LIBC_INLINE constexpr bool may_open_in_sticky_dir(mode_t dir_mode,
                                                  uid_t file_uid, uid_t dir_uid,
                                                  uid_t caller_uid,
                                                  int protected_regular) {
  if (!(dir_mode & S_ISVTX))
    return true;
  if (protected_regular <= 0)
    return true;
  if (file_uid == dir_uid || file_uid == caller_uid)
    return true;
  if (dir_mode & S_IWOTH)
    return false;
  if ((dir_mode & S_IWGRP) && protected_regular >= 2)
    return false;
  return true;
}

} // namespace internal

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_SEMAPHORE_LINUX_SEMAPHORE_H
