//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Failure unittests for select.
///
//===----------------------------------------------------------------------===//

#include "hdr/errno_macros.h"
#include "hdr/signal_macros.h"
#include "hdr/sys_select_macros.h"
#include "hdr/sys_time_macros.h"
#include "hdr/types/fd_set.h"
#include "hdr/types/struct_itimerval.h"
#include "hdr/types/struct_sigaction.h"
#include "hdr/types/struct_timeval.h"
#include "hdr/types/time_t.h"
#include "src/__support/CPP/limits.h"
#include "src/__support/CPP/scope.h"
#include "src/signal/sigaction.h"
#include "src/signal/sigemptyset.h"
#include "src/sys/select/select.h"
#include "src/sys/time/setitimer.h"
#include "test/UnitTest/ErrnoCheckingTest.h"
#include "test/UnitTest/ErrnoSetterMatcher.h"
#include "test/UnitTest/Test.h"

using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::Fails;
using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::Succeeds;
using LlvmLibcSelectTest = LIBC_NAMESPACE::testing::ErrnoCheckingTest;

extern "C" void handle_select_test_sigalrm(int) {}

TEST_F(LlvmLibcSelectTest, SelectInvalidFD) {
  fd_set set;
  FD_ZERO(&set);
  struct timeval timeout {
    0, 0
  };
  ASSERT_THAT(LIBC_NAMESPACE::select(-1, &set, nullptr, nullptr, &timeout),
              Fails(EINVAL));
}

TEST_F(LlvmLibcSelectTest, ZeroTimeoutPollsImmediately) {
  struct timeval zero{0, 0};
  ASSERT_THAT(LIBC_NAMESPACE::select(0, nullptr, nullptr, nullptr, &zero),
              Succeeds(0));
}

TEST_F(LlvmLibcSelectTest, NegativeTimevalFailsWithEinval) {
  struct sigaction sa{};
  sa.sa_handler = handle_select_test_sigalrm;
  ASSERT_THAT(LIBC_NAMESPACE::sigemptyset(&sa.sa_mask), Succeeds(0));
  sa.sa_flags = 0;
  struct sigaction old_sa{};
  ASSERT_THAT(LIBC_NAMESPACE::sigaction(SIGALRM, &sa, &old_sa), Succeeds(0));

  LIBC_NAMESPACE::cpp::scope_exit restore_timer([&] {
    struct itimerval disable_timer{};
    LIBC_NAMESPACE::setitimer(ITIMER_REAL, &disable_timer, nullptr);
    LIBC_NAMESPACE::sigaction(SIGALRM, &old_sa, nullptr);
  });

  struct itimerval timer{};
  timer.it_value.tv_sec = 0;
  timer.it_value.tv_usec = 20000;
  timer.it_interval.tv_sec = 0;
  timer.it_interval.tv_usec = 20000;
  ASSERT_THAT(LIBC_NAMESPACE::setitimer(ITIMER_REAL, &timer, nullptr),
              Succeeds(0));

  constexpr time_t TIME_MIN =
      LIBC_NAMESPACE::cpp::numeric_limits<time_t>::min();
  constexpr struct timeval INVALID_TIMEOUTS[] = {
      {-1, 0}, {TIME_MIN, 0}, {-1, -500}, {-1, 1000000}, {0, -1}, {1, -1000000},
  };

  for (struct timeval tv : INVALID_TIMEOUTS)
    EXPECT_THAT(LIBC_NAMESPACE::select(0, nullptr, nullptr, nullptr, &tv),
                Fails(EINVAL));
}
