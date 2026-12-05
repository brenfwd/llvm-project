//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for signal.
///
//===----------------------------------------------------------------------===//

#include "hdr/errno_macros.h"
#include "hdr/signal_macros.h"
#include "hdr/types/size_t.h"
#include "hdr/types/struct_sigaction.h"
#include "src/__support/CPP/scope.h"
#include "src/__support/macros/attributes.h"
#include "src/__support/macros/config.h"
#include "src/signal/raise.h"
#include "src/signal/sigaction.h"
#include "src/signal/sigismember.h"
#include "src/signal/signal.h"
#include "test/UnitTest/ErrnoCheckingTest.h"
#include "test/UnitTest/ErrnoSetterMatcher.h"
#include "test/UnitTest/Test.h"

using LlvmLibcSignalTest = LIBC_NAMESPACE::testing::ErrnoCheckingTest;
using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::Fails;
using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::Succeeds;

TEST_F(LlvmLibcSignalTest, Invalid) {
  auto *valid = +[](int) {};
  EXPECT_THAT(reinterpret_cast<void *>(LIBC_NAMESPACE::signal(0, valid)),
              Fails(EINVAL, reinterpret_cast<void *>(SIG_ERR)));
  EXPECT_THAT(reinterpret_cast<void *>(LIBC_NAMESPACE::signal(65, valid)),
              Fails(EINVAL, reinterpret_cast<void *>(SIG_ERR)));
}

static int sum;
TEST_F(LlvmLibcSignalTest, Basic) {
  struct sigaction saved{};
  ASSERT_THAT(LIBC_NAMESPACE::sigaction(SIGUSR1, nullptr, &saved), Succeeds(0));
  LIBC_NAMESPACE::cpp::scope_exit restore_handler(
      [&] { LIBC_NAMESPACE::sigaction(SIGUSR1, &saved, nullptr); });

  // In case test gets run multiple times.
  sum = 0;
  ASSERT_NE(LIBC_NAMESPACE::signal(SIGUSR1, +[](int) { sum++; }), SIG_ERR);
  ASSERT_THAT(LIBC_NAMESPACE::raise(SIGUSR1), Succeeds());
  EXPECT_EQ(sum, 1);
  for (int i = 0; i < 10; i++)
    ASSERT_THAT(LIBC_NAMESPACE::raise(SIGUSR1), Succeeds());
  EXPECT_EQ(sum, 11);
}

LIBC_NOINLINE static void fill_stack_bytes() {
  constexpr size_t STACK_FILL_SIZE = 1024;
  volatile unsigned char buf[STACK_FILL_SIZE];
  for (size_t i = 0; i < STACK_FILL_SIZE; ++i)
    buf[i] = 0xff;
}

LIBC_NOINLINE static void (*install_handler(int signum,
                                            void (*handler)(int)))(int) {
  return LIBC_NAMESPACE::signal(signum, handler);
}

TEST_F(LlvmLibcSignalTest, EmptySignalMask) {
  struct sigaction saved{};
  ASSERT_THAT(LIBC_NAMESPACE::sigaction(SIGUSR1, nullptr, &saved), Succeeds(0));
  LIBC_NAMESPACE::cpp::scope_exit restore_handler(
      [&] { LIBC_NAMESPACE::sigaction(SIGUSR1, &saved, nullptr); });

  struct sigaction reset{};
  reset.sa_handler = SIG_DFL;
  ASSERT_THAT(LIBC_NAMESPACE::sigaction(SIGUSR1, &reset, nullptr), Succeeds(0));

  // Populate the stack frame area reused by signal() with non-zero bytes.
  fill_stack_bytes();
  ASSERT_THAT(
      reinterpret_cast<void *>(install_handler(SIGUSR1, +[](int) {})),
      Succeeds(reinterpret_cast<void *>(SIG_DFL)));

  struct sigaction observed{};
  ASSERT_THAT(LIBC_NAMESPACE::sigaction(SIGUSR1, nullptr, &observed),
              Succeeds(0));
  EXPECT_NE(observed.sa_flags & SA_RESTART, 0);
  for (int sig = 1; sig < NSIG; ++sig)
    ASSERT_THAT(LIBC_NAMESPACE::sigismember(&observed.sa_mask, sig),
                Succeeds(0));
}
