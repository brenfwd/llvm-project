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
#include "src/__support/macros/config.h"
#include "src/locale/duplocale.h"
#include "src/locale/freelocale.h"
#include "src/locale/locale.h"
#include "src/locale/newlocale.h"
#include "src/locale/uselocale.h"
#include "test/UnitTest/ErrnoCheckingTest.h"
#include "test/UnitTest/Test.h"

#ifdef LIBC_TEST_HAS_NL_LANGINFO_L
#include "hdr/langinfo_macros.h"
#include "src/langinfo/nl_langinfo.h"
#include "src/langinfo/nl_langinfo_l.h"
#endif

using LlvmLibcDupLocaleTest = LIBC_NAMESPACE::testing::ErrnoCheckingTest;

TEST_F(LlvmLibcDupLocaleTest, GlobalLocale) {
  locale_t dup = LIBC_NAMESPACE::duplocale(LC_GLOBAL_LOCALE);
  ASSERT_ERRNO_SUCCESS();
  ASSERT_NE(dup, nullptr);
  LIBC_NAMESPACE::cpp::scope_exit free_dup(
      [&] { LIBC_NAMESPACE::freelocale(dup); });
  EXPECT_NE(dup, LC_GLOBAL_LOCALE);
  EXPECT_EQ(dup, LIBC_NAMESPACE::get_global_locale());

#ifdef LIBC_TEST_HAS_NL_LANGINFO_L
  EXPECT_STREQ(LIBC_NAMESPACE::nl_langinfo_l(CODESET, dup),
               LIBC_NAMESPACE::nl_langinfo(CODESET));
#endif

  locale_t prev = LIBC_NAMESPACE::uselocale(dup);
  ASSERT_NE(prev, nullptr);
  LIBC_NAMESPACE::cpp::scope_exit restore_prev(
      [&] { LIBC_NAMESPACE::uselocale(prev); });
  if constexpr (LIBC_NAMESPACE::ENABLE_RUNTIME_LOCALE)
    EXPECT_EQ(LIBC_NAMESPACE::uselocale(nullptr), dup);
  else
    EXPECT_EQ(LIBC_NAMESPACE::uselocale(nullptr), LC_GLOBAL_LOCALE);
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
  EXPECT_EQ(dup, loc);

#ifdef LIBC_TEST_HAS_NL_LANGINFO_L
  EXPECT_STREQ(LIBC_NAMESPACE::nl_langinfo_l(CODESET, dup),
               LIBC_NAMESPACE::nl_langinfo_l(CODESET, loc));
#endif
}
