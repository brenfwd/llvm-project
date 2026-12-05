//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Regression test for multi-waiter CndVar requeue handoff on broadcast.
///
//===----------------------------------------------------------------------===//

#include "hdr/types/struct_timespec.h"
#include "src/__support/CPP/atomic.h"
#include "src/__support/CPP/optional.h"
#include "src/__support/CPP/scope.h"
#include "src/__support/error_or.h"
#include "src/__support/threads/CndVar.h"
#include "src/__support/threads/futex_utils.h"
#include "src/__support/threads/mutex.h"
#include "src/__support/threads/mutex_common.h"
#include "src/__support/threads/thread.h"
#include "src/time/nanosleep.h"
#include "test/UnitTest/ErrnoCheckingTest.h"
#include "test/UnitTest/ErrnoSetterMatcher.h"
#include "test/UnitTest/Test.h"

static constexpr int NUM_WAITERS = 3;
static constexpr timespec SETUP_DELAY = {0, 5'000'000};
static constexpr timespec POLL_DELAY = {0, 2'000'000};
static constexpr int MAX_POLLS = 250;

namespace {

struct ZeroReturnRequeuePolicy {
  static LIBC_NAMESPACE::cpp::Atomic<int> calls;

  static LIBC_NAMESPACE::ErrorOr<int>
  requeue_to(LIBC_NAMESPACE::Futex &from, LIBC_NAMESPACE::Futex &to,
             LIBC_NAMESPACE::cpp::optional<LIBC_NAMESPACE::FutexWordType> val,
             int wake_limit, int requeue_limit, bool is_shared) {
    calls.fetch_add(1, LIBC_NAMESPACE::cpp::MemoryOrder::RELAXED);
    LIBC_NAMESPACE::ErrorOr<int> res =
        from.requeue_to(to, val, wake_limit, requeue_limit, is_shared);
    if (!res.has_value())
      return res;
    return 0;
  }
};

LIBC_NAMESPACE::cpp::Atomic<int> ZeroReturnRequeuePolicy::calls{0};

struct RequeueState {
  LIBC_NAMESPACE::Mutex mu{/*is_priority_inherit=*/false,
                           /*is_recursive=*/false,
                           /*is_robust=*/false,
                           /*is_pshared=*/false};
  LIBC_NAMESPACE::CndVar ready_cv{/*is_shared=*/false};
  LIBC_NAMESPACE::CndVar go_cv{/*is_shared=*/false};
  LIBC_NAMESPACE::cpp::Atomic<int> completed{0};
  int waiting = 0;
  bool go = false;
};

} // namespace

template <typename RequeuePolicy> static int waiter_func(void *arg) {
  auto *state = static_cast<RequeueState *>(arg);
  if (state->mu.lock() != LIBC_NAMESPACE::MutexError::NONE)
    return 1;
  if (++state->waiting == NUM_WAITERS)
    state->ready_cv.notify_one();
  while (!state->go) {
    LIBC_NAMESPACE::CndVarResult res =
        state->go_cv.wait<RequeuePolicy>(&state->mu);
    if (res != LIBC_NAMESPACE::CndVarResult::Success) {
      if (res != LIBC_NAMESPACE::CndVarResult::MutexError)
        state->mu.unlock();
      return 2;
    }
  }
  if (state->mu.unlock() != LIBC_NAMESPACE::MutexError::NONE)
    return 3;
  state->completed.fetch_add(1, LIBC_NAMESPACE::cpp::MemoryOrder::RELEASE);
  return 0;
}

static int mark_contended_func(void *arg) {
  auto *mu = static_cast<LIBC_NAMESPACE::Mutex *>(arg);
  auto expired = LIBC_NAMESPACE::CndVar::Timeout::from_timespec(
      timespec{0, 0}, /*realtime=*/false);
  if (expired.has_value()) {
    if (mu->timed_lock(*expired) == LIBC_NAMESPACE::MutexError::NONE)
      mu->unlock();
  }
  return 0;
}

static void unstick_requeued_waiters(RequeueState *state) {
  for (int attempt = 0; attempt < NUM_WAITERS * 8; ++attempt) {
    if (state->completed.load(LIBC_NAMESPACE::cpp::MemoryOrder::ACQUIRE) ==
        NUM_WAITERS)
      return;
    if (state->mu.try_lock() == LIBC_NAMESPACE::MutexError::NONE) {
      LIBC_NAMESPACE::Thread contender;
      if (contender.run(mark_contended_func, &state->mu) == 0) {
        int rc = 0;
        contender.join(&rc);
      }
      state->mu.unlock();
    }
    LIBC_NAMESPACE::nanosleep(&POLL_DELAY, nullptr);
  }
}

using LlvmLibcSupportThreadsCndVarRequeueTest =
    LIBC_NAMESPACE::testing::ErrnoCheckingTest;

template <typename RequeuePolicy> static void run_broadcast_requeue_test() {
  using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::Succeeds;

  RequeueState state{};
  LIBC_NAMESPACE::Thread threads[NUM_WAITERS];
  int started = 0;
  bool mu_locked = false;
  LIBC_NAMESPACE::cpp::scope_exit cleanup([&] {
    if (!mu_locked)
      state.mu.lock();
    state.go = true;
    state.go_cv.broadcast();
    state.mu.unlock();
    unstick_requeued_waiters(&state);
    for (int i = 0; i < started; ++i) {
      int retval = 0;
      threads[i].join(&retval);
    }
  });

  for (int i = 0; i < NUM_WAITERS; ++i) {
    ASSERT_EQ(threads[i].run(waiter_func<RequeuePolicy>, &state), 0);
    ++started;
  }

  LIBC_NAMESPACE::MutexError lock_err = state.mu.lock();
  mu_locked = (lock_err == LIBC_NAMESPACE::MutexError::NONE);
  ASSERT_EQ(lock_err, LIBC_NAMESPACE::MutexError::NONE);
  while (state.waiting < NUM_WAITERS) {
    LIBC_NAMESPACE::CndVarResult wait_res = state.ready_cv.wait(&state.mu);
    mu_locked = (wait_res != LIBC_NAMESPACE::CndVarResult::MutexError);
    ASSERT_EQ(wait_res, LIBC_NAMESPACE::CndVarResult::Success);
  }

  // Give queued waiters time to finish spinning and sleep in FUTEX_WAIT on
  // their per-waiter barriers so broadcast wakes the head and exercises the
  // FUTEX_REQUEUE handoff chain.
  EXPECT_THAT(LIBC_NAMESPACE::nanosleep(&SETUP_DELAY, nullptr), Succeeds(0));

  state.go = true;
  state.go_cv.broadcast();
  LIBC_NAMESPACE::MutexError unlock_err = state.mu.unlock();
  mu_locked = false;
  ASSERT_EQ(unlock_err, LIBC_NAMESPACE::MutexError::NONE);

  for (int poll = 0; poll < MAX_POLLS; ++poll) {
    if (state.completed.load(LIBC_NAMESPACE::cpp::MemoryOrder::ACQUIRE) ==
        NUM_WAITERS)
      break;
    EXPECT_THAT(LIBC_NAMESPACE::nanosleep(&POLL_DELAY, nullptr), Succeeds(0));
  }

  const int done =
      state.completed.load(LIBC_NAMESPACE::cpp::MemoryOrder::ACQUIRE);
  EXPECT_EQ(done, NUM_WAITERS);
  if (done < NUM_WAITERS)
    unstick_requeued_waiters(&state);

  cleanup.release();
  for (int i = 0; i < NUM_WAITERS; ++i) {
    int retval = -1;
    EXPECT_EQ(threads[i].join(&retval), 0);
    EXPECT_EQ(retval, 0);
  }
}

TEST_F(LlvmLibcSupportThreadsCndVarRequeueTest, MultiWaiterBroadcastRequeue) {
  run_broadcast_requeue_test<LIBC_NAMESPACE::DefaultCndVarRequeuePolicy>();
}

TEST_F(LlvmLibcSupportThreadsCndVarRequeueTest,
       MultiWaiterBroadcastZeroReturnRequeue) {
  ZeroReturnRequeuePolicy::calls.store(
      0, LIBC_NAMESPACE::cpp::MemoryOrder::RELAXED);
  run_broadcast_requeue_test<ZeroReturnRequeuePolicy>();
  EXPECT_GT(ZeroReturnRequeuePolicy::calls.load(
                LIBC_NAMESPACE::cpp::MemoryOrder::RELAXED),
            0);
}
