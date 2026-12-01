//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for fegetenv and fesetenv.
///
//===----------------------------------------------------------------------===//

#undef LIBC_MATH_USE_SYSTEM_FENV

#include "hdr/stdint_proxy.h"
#include "hdr/types/fenv_t.h"
#include "src/fenv/fegetenv.h"
#include "src/fenv/fegetround.h"
#include "src/fenv/fesetenv.h"
#include "src/fenv/fesetround.h"

#include "src/__support/FPUtil/FEnvImpl.h"
#include "src/__support/macros/properties/os.h"
#include "test/UnitTest/FEnvSafeTest.h"
#include "test/UnitTest/Test.h"

#include "excepts.h"

#if defined(LIBC_TARGET_ARCH_IS_X86) && !defined(__APPLE__) &&                 \
    !defined(LIBC_COMPILER_IS_MSVC)
#include "src/__support/FPUtil/x86_64/fenv_x87_utils.h"
#endif

using LlvmLibcFEnvTest = LIBC_NAMESPACE::testing::FEnvSafeTest;

TEST_F(LlvmLibcFEnvTest, GetEnvAndSetEnv) {
#if defined(LIBC_TARGET_ARCH_IS_ANY_ARM) && !defined(__ARM_FP)
  // Unsupported: no fenv
#else
  // We will disable all exceptions to prevent invocation of the exception
  // handler.
  LIBC_NAMESPACE::fputil::disable_except(FE_ALL_EXCEPT);

  for (int e : EXCEPTS) {
    LIBC_NAMESPACE::fputil::clear_except(FE_ALL_EXCEPT);

    // Save the cleared environment.
    fenv_t env;
    ASSERT_EQ(LIBC_NAMESPACE::fegetenv(&env), 0);

    LIBC_NAMESPACE::fputil::raise_except(e);
    // Make sure that the exception is raised.
    ASSERT_NE(LIBC_NAMESPACE::fputil::test_except(FE_ALL_EXCEPT) & e, 0);

    ASSERT_EQ(LIBC_NAMESPACE::fesetenv(&env), 0);
    ASSERT_EQ(LIBC_NAMESPACE::fputil::test_except(FE_ALL_EXCEPT) & e, 0);
  }
#endif // defined(LIBC_TARGET_ARCH_IS_ANY_ARM) && !defined(__ARM_FP)
}

TEST_F(LlvmLibcFEnvTest, Set_FE_DFL_ENV) {
#if defined(LIBC_TARGET_ARCH_IS_ANY_ARM) && !defined(__ARM_FP)
  // Unsupported: no fenv
#else
  // We will disable all exceptions to prevent invocation of the exception
  // handler.
  LIBC_NAMESPACE::fputil::disable_except(FE_ALL_EXCEPT);

  int excepts[] = {FE_DIVBYZERO, FE_INVALID, FE_INEXACT, FE_OVERFLOW,
                   FE_UNDERFLOW};

  for (int e : excepts) {
    LIBC_NAMESPACE::fputil::clear_except(FE_ALL_EXCEPT);

    // Save the cleared environment.
    fenv_t env;
    ASSERT_EQ(LIBC_NAMESPACE::fegetenv(&env), 0);

    LIBC_NAMESPACE::fputil::raise_except(e);
    // Make sure that the exception is raised.
    ASSERT_NE(LIBC_NAMESPACE::fputil::test_except(FE_ALL_EXCEPT) & e, 0);

    ASSERT_EQ(LIBC_NAMESPACE::fesetenv(FE_DFL_ENV), 0);
    // Setting the default env should clear all exceptions.
    ASSERT_EQ(LIBC_NAMESPACE::fputil::test_except(FE_ALL_EXCEPT) & e, 0);
  }

  ASSERT_EQ(LIBC_NAMESPACE::fesetround(FE_DOWNWARD), 0);
  ASSERT_EQ(LIBC_NAMESPACE::fesetenv(FE_DFL_ENV), 0);
  // Setting the default env should set rounding mode to FE_TONEAREST.
  int rm = LIBC_NAMESPACE::fegetround();
  EXPECT_EQ(rm, FE_TONEAREST);
#endif // defined(LIBC_TARGET_ARCH_IS_ANY_ARM) && !defined(__ARM_FP)
}

TEST_F(LlvmLibcFEnvTest, GetEnvPreservesEnabledExceptions) {
#if defined(LIBC_TARGET_ARCH_IS_ANY_ARM) && !defined(__ARM_FP)
  // Unsupported: no fenv
#else
  LIBC_NAMESPACE::fputil::disable_except(FE_ALL_EXCEPT);
  LIBC_NAMESPACE::fputil::clear_except(FE_ALL_EXCEPT);

  for (int e : EXCEPTS) {
    LIBC_NAMESPACE::fputil::enable_except(e);
#if defined(LIBC_TARGET_ARCH_IS_X86) && !defined(__APPLE__) &&                 \
    !defined(LIBC_COMPILER_IS_MSVC)
    uint16_t cw_before = LIBC_NAMESPACE::fputil::x87::get_x87_control_word();
#endif

    fenv_t env;
    ASSERT_EQ(LIBC_NAMESPACE::fegetenv(&env), 0);

#if defined(LIBC_TARGET_ARCH_IS_X86) && !defined(__APPLE__) &&                 \
    !defined(LIBC_COMPILER_IS_MSVC)
    EXPECT_EQ(LIBC_NAMESPACE::fputil::x87::get_x87_control_word(), cw_before);
#endif
    check_fenv_preserved([&] { ASSERT_EQ(LIBC_NAMESPACE::fesetenv(&env), 0); });

    // With an enabled exception's status flag also set, fegetenv followed by
    // clearing that flag or FE_ALL_EXCEPT must not trap and must preserve CW.
    ASSERT_EQ(LIBC_NAMESPACE::fputil::set_except(e), 0);
    ASSERT_EQ(LIBC_NAMESPACE::fegetenv(&env), 0);
    ASSERT_EQ(LIBC_NAMESPACE::fputil::clear_except(e), 0);
    ASSERT_EQ(LIBC_NAMESPACE::fputil::set_except(e), 0);
    ASSERT_EQ(LIBC_NAMESPACE::fegetenv(&env), 0);
    ASSERT_EQ(LIBC_NAMESPACE::fputil::clear_except(FE_ALL_EXCEPT), 0);
#if defined(LIBC_TARGET_ARCH_IS_X86) && !defined(__APPLE__) &&                 \
    !defined(LIBC_COMPILER_IS_MSVC)
    asm volatile("fwait");
    EXPECT_EQ(LIBC_NAMESPACE::fputil::x87::get_x87_control_word(), cw_before);
#endif
    EXPECT_EQ(LIBC_NAMESPACE::fputil::test_except(FE_ALL_EXCEPT), 0);
    LIBC_NAMESPACE::fputil::disable_except(FE_ALL_EXCEPT);
  }
#endif
}
