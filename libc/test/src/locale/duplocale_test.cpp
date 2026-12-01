//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for duplocale.
///
//===----------------------------------------------------------------------===//

#include "hdr/locale_macros.h"
#include "hdr/types/locale_t.h"
#include "src/__support/CPP/scope.h"
#include "src/locale/duplocale.h"
#include "src/locale/freelocale.h"
#include "src/locale/newlocale.h"
#include "src/locale/uselocale.h"
#include "test/UnitTest/ErrnoCheckingTest.h"
#include "test/UnitTest/Test.h"

using LlvmLibcDupLocaleTest = LIBC_NAMESPACE::testing::ErrnoCheckingTest;

TEST_F(LlvmLibcDupLocaleTest, GlobalLocale) {
  locale_t dup = LIBC_NAMESPACE::duplocale(LC_GLOBAL_LOCALE);
  ASSERT_ERRNO_SUCCESS();
  ASSERT_NE(dup, nullptr);
  LIBC_NAMESPACE::cpp::scope_exit free_dup(
      [&] { LIBC_NAMESPACE::freelocale(dup); });
  EXPECT_NE(dup, LC_GLOBAL_LOCALE);

  locale_t prev = LIBC_NAMESPACE::uselocale(dup);
  ASSERT_NE(prev, nullptr);
  LIBC_NAMESPACE::cpp::scope_exit restore_prev(
      [&] { LIBC_NAMESPACE::uselocale(prev); });
  EXPECT_NE(LIBC_NAMESPACE::uselocale(nullptr), nullptr);
}

TEST_F(LlvmLibcDupLocaleTest, ExplicitLocale) {
  locale_t loc = LIBC_NAMESPACE::newlocale(LC_ALL_MASK, "C", nullptr);
  ASSERT_ERRNO_SUCCESS();
  ASSERT_NE(loc, nullptr);
  LIBC_NAMESPACE::cpp::scope_exit free_loc(
      [&] { LIBC_NAMESPACE::freelocale(loc); });

  locale_t dup = LIBC_NAMESPACE::duplocale(loc);
  ASSERT_ERRNO_SUCCESS();
  ASSERT_NE(dup, nullptr);
  LIBC_NAMESPACE::cpp::scope_exit free_dup(
      [&] { LIBC_NAMESPACE::freelocale(dup); });
  EXPECT_NE(dup, LC_GLOBAL_LOCALE);
}
