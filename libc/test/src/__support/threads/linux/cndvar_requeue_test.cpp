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
#include "src/__support/CPP/scope.h"
#include "src/__support/threads/CndVar.h"
#include "src/__support/threads/mutex.h"
#include "src/__support/threads/mutex_common.h"
#include "src/__support/threads/thread.h"
#include "src/time/nanosleep.h"
#include "test/UnitTest/ErrnoCheckingTest.h"
#include "test/UnitTest/ErrnoSetterMatcher.h"
#include "test/UnitTest/Test.h"

static constexpr int NUM_WAITERS = 3;

namespace {

struct RequeueState {
  LIBC_NAMESPACE::Mutex mu{/*is_priority_inherit=*/false,
                           /*is_recursive=*/false,
                           /*is_robust=*/false,
                           /*is_pshared=*/false};
  LIBC_NAMESPACE::CndVar ready_cv{/*is_shared=*/false};
  LIBC_NAMESPACE::CndVar go_cv{/*is_shared=*/false};
  int waiting = 0;
  bool go = false;
};

} // namespace

static int waiter_func(void *arg) {
  auto *state = static_cast<RequeueState *>(arg);
  if (state->mu.lock() != LIBC_NAMESPACE::MutexError::NONE)
    return 1;
  if (++state->waiting == NUM_WAITERS)
    state->ready_cv.notify_one();
  while (!state->go) {
    LIBC_NAMESPACE::CndVarResult res = state->go_cv.wait(&state->mu);
    if (res != LIBC_NAMESPACE::CndVarResult::Success) {
      if (res != LIBC_NAMESPACE::CndVarResult::MutexError)
        state->mu.unlock();
      return 2;
    }
  }
  if (state->mu.unlock() != LIBC_NAMESPACE::MutexError::NONE)
    return 3;
  return 0;
}

using LlvmLibcSupportThreadsCndVarRequeueTest =
    LIBC_NAMESPACE::testing::ErrnoCheckingTest;

TEST_F(LlvmLibcSupportThreadsCndVarRequeueTest, MultiWaiterBroadcastRequeue) {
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
    for (int i = 0; i < started; ++i) {
      int retval = 0;
      threads[i].join(&retval);
    }
  });

  for (int i = 0; i < NUM_WAITERS; ++i) {
    ASSERT_EQ(threads[i].run(waiter_func, &state), 0);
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
  constexpr timespec DELAY = {0, 1'000'000};
  EXPECT_THAT(LIBC_NAMESPACE::nanosleep(&DELAY, nullptr), Succeeds(0));

  state.go = true;
  state.go_cv.broadcast();
  LIBC_NAMESPACE::MutexError unlock_err = state.mu.unlock();
  mu_locked = false;
  ASSERT_EQ(unlock_err, LIBC_NAMESPACE::MutexError::NONE);

  cleanup.release();
  for (int i = 0; i < NUM_WAITERS; ++i) {
    int retval = -1;
    EXPECT_EQ(threads[i].join(&retval), 0);
    EXPECT_EQ(retval, 0);
  }
}
