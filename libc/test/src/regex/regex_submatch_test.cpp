//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Submatch and pmatch contract tests for POSIX regexec.
///
//===----------------------------------------------------------------------===//

#include "hdr/regex_macros.h"
#include "hdr/types/regex_t.h"
#include "hdr/types/regmatch_t.h"
#include "hdr/types/regoff_t.h"
#include "hdr/types/size_t.h"
#include "src/__support/CPP/scope.h"
#include "src/regex/regcomp.h"
#include "src/regex/regexec.h"
#include "src/regex/regfree.h"
#include "test/UnitTest/Test.h"

using LIBC_NAMESPACE::cpp::scope_exit;

TEST(LlvmLibcRegexSubmatchTest, PmatchInitialisedOnMatchAndPreservedOnNoMatch) {
  regex_t preg{};
  ASSERT_EQ(LIBC_NAMESPACE::regcomp(&preg, "hello", REG_EXTENDED), 0);
  scope_exit free_guard([&preg] { LIBC_NAMESPACE::regfree(&preg); });

  regmatch_t pm[2] = {{42, 99}, {77, 88}};
  EXPECT_EQ(LIBC_NAMESPACE::regexec(&preg, "goodbye", 2, pm, 0), REG_NOMATCH);
  EXPECT_EQ(pm[0].rm_so, regoff_t(42));
  EXPECT_EQ(pm[0].rm_eo, regoff_t(99));
  EXPECT_EQ(pm[1].rm_so, regoff_t(77));
  EXPECT_EQ(pm[1].rm_eo, regoff_t(88));

  EXPECT_EQ(LIBC_NAMESPACE::regexec(&preg, "say hello", 2, pm, 0), 0);
  EXPECT_EQ(pm[0].rm_so, regoff_t(4));
  EXPECT_EQ(pm[0].rm_eo, regoff_t(9));
  EXPECT_EQ(pm[1].rm_so, regoff_t(-1));
  EXPECT_EQ(pm[1].rm_eo, regoff_t(-1));

  // nmatch == 0 allows pmatch == nullptr even without REG_NOSUB.
  EXPECT_EQ(LIBC_NAMESPACE::regexec(&preg, "say hello", 0, nullptr, 0), 0);

  // REG_NOSUB ignores nmatch and pmatch: nullptr succeeds and non-null pmatch
  // is left untouched on match.
  regex_t nosub{};
  ASSERT_EQ(LIBC_NAMESPACE::regcomp(&nosub, "hello", REG_EXTENDED | REG_NOSUB),
            0);
  scope_exit free_nosub([&nosub] { LIBC_NAMESPACE::regfree(&nosub); });
  EXPECT_EQ(LIBC_NAMESPACE::regexec(&nosub, "say hello", 2, nullptr, 0), 0);
  regmatch_t untouched[1] = {{11, 22}};
  EXPECT_EQ(LIBC_NAMESPACE::regexec(&nosub, "say hello", 1, untouched, 0), 0);
  EXPECT_EQ(untouched[0].rm_so, regoff_t(11));
  EXPECT_EQ(untouched[0].rm_eo, regoff_t(22));
}

#if defined(LIBC_ADD_NULL_CHECKS)
TEST(LlvmLibcRegexSubmatchTest, PmatchNullPointerCrash) {
  regex_t preg{};
  ASSERT_EQ(LIBC_NAMESPACE::regcomp(&preg, "a", REG_EXTENDED), 0);
  scope_exit free_guard([&preg] { LIBC_NAMESPACE::regfree(&preg); });
  ASSERT_DEATH([&preg] { LIBC_NAMESPACE::regexec(&preg, "a", 1, nullptr, 0); },
               WITH_SIGNAL(-1));
  // Null check must trigger before matching even on a non-matching input.
  ASSERT_DEATH([&preg] { LIBC_NAMESPACE::regexec(&preg, "b", 1, nullptr, 0); },
               WITH_SIGNAL(-1));
}
#endif // defined(LIBC_ADD_NULL_CHECKS)

TEST(LlvmLibcRegexSubmatchTest, LeftmostLongestAndCaptureGroups) {
  {
    regex_t re{};
    ASSERT_EQ(LIBC_NAMESPACE::regcomp(&re, "b|abc", REG_EXTENDED), 0);
    scope_exit guard([&re] { LIBC_NAMESPACE::regfree(&re); });
    regmatch_t pm[1]{};
    ASSERT_EQ(LIBC_NAMESPACE::regexec(&re, "abc", 1, pm, 0), 0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(0));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(3));
  }
  {
    regex_t re{};
    ASSERT_EQ(
        LIBC_NAMESPACE::regcomp(&re, "(wee|week)(knights|night)", REG_EXTENDED),
        0);
    scope_exit guard([&re] { LIBC_NAMESPACE::regfree(&re); });
    regmatch_t pm[3]{};
    ASSERT_EQ(LIBC_NAMESPACE::regexec(&re, "weeknights", 3, pm, 0), 0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(0));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(10));
    EXPECT_EQ(pm[1].rm_so, regoff_t(0));
    EXPECT_EQ(pm[1].rm_eo, regoff_t(3));
    EXPECT_EQ(pm[2].rm_so, regoff_t(3));
    EXPECT_EQ(pm[2].rm_eo, regoff_t(10));
  }
  {
    regex_t re{};
    ASSERT_EQ(
        LIBC_NAMESPACE::regcomp(&re, "(wee|week)(knight|night)", REG_EXTENDED),
        0);
    scope_exit guard([&re] { LIBC_NAMESPACE::regfree(&re); });
    regmatch_t pm[3]{};
    ASSERT_EQ(LIBC_NAMESPACE::regexec(&re, "weeknight", 3, pm, 0), 0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(0));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(9));
    EXPECT_EQ(pm[1].rm_so, regoff_t(0));
    EXPECT_EQ(pm[1].rm_eo, regoff_t(4));
    EXPECT_EQ(pm[2].rm_so, regoff_t(4));
    EXPECT_EQ(pm[2].rm_eo, regoff_t(9));
  }
  {
    regex_t re{};
    ASSERT_EQ(LIBC_NAMESPACE::regcomp(&re, "(a*)*", REG_EXTENDED), 0);
    scope_exit guard([&re] { LIBC_NAMESPACE::regfree(&re); });
    regmatch_t pm[2]{};
    ASSERT_EQ(LIBC_NAMESPACE::regexec(&re, "aaa", 2, pm, 0), 0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(0));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(3));
    EXPECT_EQ(pm[1].rm_so, regoff_t(0));
    EXPECT_EQ(pm[1].rm_eo, regoff_t(3));
  }
  {
    regex_t re{};
    ASSERT_EQ(LIBC_NAMESPACE::regcomp(&re, "((a)|(b))+", REG_EXTENDED), 0);
    scope_exit guard([&re] { LIBC_NAMESPACE::regfree(&re); });
    regmatch_t pm[4]{};
    ASSERT_EQ(LIBC_NAMESPACE::regexec(&re, "ab", 4, pm, 0), 0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(0));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(2));
    EXPECT_EQ(pm[1].rm_so, regoff_t(1));
    EXPECT_EQ(pm[1].rm_eo, regoff_t(2));
    EXPECT_EQ(pm[2].rm_so, regoff_t(-1));
    EXPECT_EQ(pm[2].rm_eo, regoff_t(-1));
    EXPECT_EQ(pm[3].rm_so, regoff_t(1));
    EXPECT_EQ(pm[3].rm_eo, regoff_t(2));
  }
  {
    regex_t re{};
    ASSERT_EQ(LIBC_NAMESPACE::regcomp(&re, "a|(a)", REG_EXTENDED), 0);
    scope_exit guard([&re] { LIBC_NAMESPACE::regfree(&re); });
    regmatch_t pm[2] = {{9, 9}, {9, 9}};
    ASSERT_EQ(LIBC_NAMESPACE::regexec(&re, "a", 2, pm, 0), 0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(0));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(1));
    EXPECT_EQ(pm[1].rm_so, regoff_t(-1));
    EXPECT_EQ(pm[1].rm_eo, regoff_t(-1));
  }
  {
    regex_t re{};
    ASSERT_EQ(LIBC_NAMESPACE::regcomp(&re, "(a)?b|(b)", REG_EXTENDED), 0);
    scope_exit guard([&re] { LIBC_NAMESPACE::regfree(&re); });
    regmatch_t pm[3] = {{9, 9}, {9, 9}, {9, 9}};
    ASSERT_EQ(LIBC_NAMESPACE::regexec(&re, "b", 3, pm, 0), 0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(0));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(1));
    EXPECT_EQ(pm[1].rm_so, regoff_t(-1));
    EXPECT_EQ(pm[1].rm_eo, regoff_t(-1));
    EXPECT_EQ(pm[2].rm_so, regoff_t(-1));
    EXPECT_EQ(pm[2].rm_eo, regoff_t(-1));
  }
  {
    regex_t re{};
    ASSERT_EQ(LIBC_NAMESPACE::regcomp(&re, "((a?){2}){2,3}", REG_EXTENDED), 0);
    scope_exit guard([&re] { LIBC_NAMESPACE::regfree(&re); });
    regmatch_t pm[3]{};
    ASSERT_EQ(LIBC_NAMESPACE::regexec(&re, "aa", 3, pm, 0), 0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(0));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(2));
    EXPECT_EQ(pm[1].rm_so, regoff_t(1));
    EXPECT_EQ(pm[1].rm_eo, regoff_t(2));
    EXPECT_EQ(pm[2].rm_so, regoff_t(2));
    EXPECT_EQ(pm[2].rm_eo, regoff_t(2));

    ASSERT_EQ(LIBC_NAMESPACE::regexec(&re, "aaaa", 3, pm, 0), 0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(0));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(4));
    EXPECT_EQ(pm[1].rm_so, regoff_t(2));
    EXPECT_EQ(pm[1].rm_eo, regoff_t(4));
    EXPECT_EQ(pm[2].rm_so, regoff_t(3));
    EXPECT_EQ(pm[2].rm_eo, regoff_t(4));
  }
}

TEST(LlvmLibcRegexSubmatchTest, PartialNmatchHeapSpansAndAnchorEflags) {
  {
    // Partial nmatch < re_nsub + 1 disambiguates the full match and leaves
    // pmatch[nmatch] untouched.
    regex_t re{};
    ASSERT_EQ(
        LIBC_NAMESPACE::regcomp(&re, "(wee|week)(knights|night)", REG_EXTENDED),
        0);
    scope_exit guard([&re] { LIBC_NAMESPACE::regfree(&re); });
    regmatch_t pm[3] = {{-1, -1}, {-1, -1}, {77, 88}};
    ASSERT_EQ(LIBC_NAMESPACE::regexec(&re, "weeknights", 2, pm, 0), 0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(0));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(10));
    EXPECT_EQ(pm[1].rm_so, regoff_t(0));
    EXPECT_EQ(pm[1].rm_eo, regoff_t(3));
    EXPECT_EQ(pm[2].rm_so, regoff_t(77));
    EXPECT_EQ(pm[2].rm_eo, regoff_t(88));
  }
  {
    // 18 capture groups (tracked_count == 19 > INLINE_SPANS == 16) exercises
    // the heap_spans allocation path and trailing -1 fill.
    const char *pat = "(a)(b)(c)(d)(e)(f)(g)(h)(i)(j)(k)(l)(m)(n)(o)(p)(q)(r)";
    regex_t re{};
    ASSERT_EQ(LIBC_NAMESPACE::regcomp(&re, pat, REG_EXTENDED), 0);
    scope_exit guard([&re] { LIBC_NAMESPACE::regfree(&re); });
    ASSERT_EQ(re.re_nsub, size_t(18));
    regmatch_t pm[21]{};
    ASSERT_EQ(LIBC_NAMESPACE::regexec(&re, "xxabcdefghijklmnopqryy", 21, pm, 0),
              0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(2));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(20));
    for (size_t i = 1; i <= 18; ++i) {
      EXPECT_EQ(pm[i].rm_so, static_cast<regoff_t>(1 + i));
      EXPECT_EQ(pm[i].rm_eo, static_cast<regoff_t>(2 + i));
    }
    for (size_t i = 19; i < 21; ++i) {
      EXPECT_EQ(pm[i].rm_so, regoff_t(-1));
      EXPECT_EQ(pm[i].rm_eo, regoff_t(-1));
    }
  }
  {
    // REG_NOTBOL and REG_NOTEOL affect ^ and $ subexpression participation and
    // reported byte offsets.
    regex_t bol_re{};
    ASSERT_EQ(LIBC_NAMESPACE::regcomp(&bol_re, "(^a)|a", REG_EXTENDED), 0);
    scope_exit free_bol([&bol_re] { LIBC_NAMESPACE::regfree(&bol_re); });
    regmatch_t pm[2]{};
    ASSERT_EQ(LIBC_NAMESPACE::regexec(&bol_re, "aa", 2, pm, 0), 0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(0));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(1));
    EXPECT_EQ(pm[1].rm_so, regoff_t(0));
    EXPECT_EQ(pm[1].rm_eo, regoff_t(1));

    ASSERT_EQ(LIBC_NAMESPACE::regexec(&bol_re, "aa", 2, pm, REG_NOTBOL), 0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(0));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(1));
    EXPECT_EQ(pm[1].rm_so, regoff_t(-1));
    EXPECT_EQ(pm[1].rm_eo, regoff_t(-1));

    regex_t eol_re{};
    ASSERT_EQ(LIBC_NAMESPACE::regcomp(&eol_re, "(a$)|a", REG_EXTENDED), 0);
    scope_exit free_eol([&eol_re] { LIBC_NAMESPACE::regfree(&eol_re); });
    ASSERT_EQ(LIBC_NAMESPACE::regexec(&eol_re, "a", 2, pm, 0), 0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(0));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(1));
    EXPECT_EQ(pm[1].rm_so, regoff_t(0));
    EXPECT_EQ(pm[1].rm_eo, regoff_t(1));

    ASSERT_EQ(LIBC_NAMESPACE::regexec(&eol_re, "a", 2, pm, REG_NOTEOL), 0);
    EXPECT_EQ(pm[0].rm_so, regoff_t(0));
    EXPECT_EQ(pm[0].rm_eo, regoff_t(1));
    EXPECT_EQ(pm[1].rm_so, regoff_t(-1));
    EXPECT_EQ(pm[1].rm_eo, regoff_t(-1));
  }
}
