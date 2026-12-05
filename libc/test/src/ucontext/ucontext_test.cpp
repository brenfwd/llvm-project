//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for ucontext routines.
///
//===----------------------------------------------------------------------===//

#include "hdr/signal_macros.h"
#include "hdr/types/sigset_t.h"
#include "include/llvm-libc-types/ucontext_t.h"
#include "src/__support/macros/config.h"
#include "src/signal/sigaddset.h"
#include "src/signal/sigemptyset.h"
#include "src/signal/sigismember.h"
#include "src/signal/sigprocmask.h"
#include "src/ucontext/getcontext.h"
#include "src/ucontext/setcontext.h"
#include "test/UnitTest/Test.h"

namespace LIBC_NAMESPACE {

TEST(LlvmLibcUcontextTest, BasicStubTest) {
  static volatile int jumped = 0;
  ucontext_t ctx;
  ASSERT_EQ(getcontext(&ctx), 0);
  if (!jumped) {
    jumped = 1;
    setcontext(&ctx);
    ASSERT_TRUE(false && "setcontext should not return on success");
  }
}

TEST(LlvmLibcUcontextTest, SignalMaskTest) {
  sigset_t set, old_set;
  sigemptyset(&set);
  sigaddset(&set, SIGUSR1);

  // Set mask to [SIGUSR1] using sigprocmask
  sigprocmask(SIG_SETMASK, &set, &old_set);

  ucontext_t ctx;
  getcontext(&ctx);

  // Verify that getcontext captured the mask
  ASSERT_EQ(sigismember(&ctx.uc_sigmask, SIGUSR1), 1);
  ASSERT_EQ(sigismember(&ctx.uc_sigmask, SIGUSR2), 0);

  sigset_t new_set;
  static volatile int mask_jumped = 0;
  if (mask_jumped == 0) {
    mask_jumped = 1;
    sigemptyset(&new_set);
    sigaddset(&new_set, SIGUSR2);
    sigprocmask(SIG_SETMASK, &new_set, nullptr);

    setcontext(&ctx);
  }

  // Check current mask
  sigset_t current;
  sigprocmask(SIG_BLOCK, nullptr, &current);

  // Restore original mask for clean state
  sigprocmask(SIG_SETMASK, &old_set, nullptr);

  ASSERT_EQ(sigismember(&current, SIGUSR1), 1);
  ASSERT_EQ(sigismember(&current, SIGUSR2), 0);
}

} // namespace LIBC_NAMESPACE

#ifdef __x86_64__
TEST(LlvmLibcUcontextTest, NullFpregsPointer) {
  constexpr unsigned int MXCSR_RC_MASK = 0x6000U;
  constexpr unsigned int MXCSR_RC_TOWARD_ZERO = 0x6000U;
  static volatile int jumped = 0;
  static volatile unsigned int saved_mxcsr = 0;
  static volatile unsigned int expected_rc = 0;
  jumped = 0;

  ucontext_t ctx;
  ASSERT_EQ(LIBC_NAMESPACE::getcontext(&ctx), 0);
  if (!jumped) {
    jumped = 1;
    ASSERT_NE(ctx.uc_mcontext.fpregs, nullptr);
    saved_mxcsr = ctx.uc_mcontext.fpregs->mxcsr;
    expected_rc = ((saved_mxcsr & MXCSR_RC_MASK) == MXCSR_RC_TOWARD_ZERO)
                      ? 0U
                      : MXCSR_RC_TOWARD_ZERO;
    unsigned int live_mxcsr = (saved_mxcsr & ~MXCSR_RC_MASK) | expected_rc;
    asm volatile("ldmxcsr %0" : : "m"(live_mxcsr));
    // Set reserved MXCSR bits in __fpregs_mem so reading it faults.
    ctx.uc_mcontext.fpregs->mxcsr = 0xFFFF0000U;
    ctx.uc_mcontext.fpregs = nullptr;
    LIBC_NAMESPACE::setcontext(&ctx);
    ASSERT_FALSE(true);
  }

  unsigned int actual_mxcsr = 0;
  asm volatile("stmxcsr %0" : "=m"(actual_mxcsr));
  unsigned int restore_mxcsr = saved_mxcsr;
  asm volatile("ldmxcsr %0" : : "m"(restore_mxcsr));
  EXPECT_EQ(jumped, 1);
  EXPECT_EQ(actual_mxcsr & MXCSR_RC_MASK, expected_rc);
}

TEST(LlvmLibcUcontextTest, ExternalFpregsPointer) {
  constexpr unsigned int MXCSR_RC_MASK = 0x6000U;
  constexpr unsigned int MXCSR_RC_TOWARD_ZERO = 0x6000U;
  static volatile int jumped = 0;
  static volatile unsigned int saved_mxcsr = 0;
  static volatile unsigned int expected_rc = 0;
  alignas(16) static _libc_fpstate external_fp;
  jumped = 0;

  ucontext_t ctx;
  ASSERT_EQ(LIBC_NAMESPACE::getcontext(&ctx), 0);
  if (!jumped) {
    jumped = 1;
    ASSERT_NE(ctx.uc_mcontext.fpregs, nullptr);
    saved_mxcsr = ctx.uc_mcontext.fpregs->mxcsr;
    expected_rc = ((saved_mxcsr & MXCSR_RC_MASK) == MXCSR_RC_TOWARD_ZERO)
                      ? 0U
                      : MXCSR_RC_TOWARD_ZERO;
    external_fp = *ctx.uc_mcontext.fpregs;
    external_fp.mxcsr = (saved_mxcsr & ~MXCSR_RC_MASK) | expected_rc;
    // Set reserved MXCSR bits in __fpregs_mem so reading it faults.
    ctx.uc_mcontext.fpregs->mxcsr = 0xFFFF0000U;
    ctx.uc_mcontext.fpregs = &external_fp;
    LIBC_NAMESPACE::setcontext(&ctx);
    ASSERT_FALSE(true);
  }

  unsigned int actual_mxcsr = 0;
  asm volatile("stmxcsr %0" : "=m"(actual_mxcsr));
  unsigned int restore_mxcsr = saved_mxcsr;
  asm volatile("ldmxcsr %0" : : "m"(restore_mxcsr));
  EXPECT_EQ(jumped, 1);
  EXPECT_EQ(actual_mxcsr & MXCSR_RC_MASK, expected_rc);
}
#endif
