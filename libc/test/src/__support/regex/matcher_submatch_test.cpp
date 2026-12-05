//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for POSIX leftmost-longest submatch extraction in regex::match.
///
/// Kept in its own test binary because the hermetic test allocator uses a fixed
/// 1 MiB bump heap where free() is a no-op.
///
//===----------------------------------------------------------------------===//

#include "hdr/regex_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/types/size_t.h"
#include "src/__support/CPP/array.h"
#include "src/__support/CPP/span.h"
#include "src/__support/CPP/string_view.h"
#include "src/__support/error_or.h"
#include "src/__support/regex/regex_ast.h"
#include "src/__support/regex/regex_expr_pool.h"
#include "src/__support/regex/regex_internal.h"
#include "src/__support/regex/regex_matcher.h"
#include "src/__support/regex/regex_parser.h"
#include "test/UnitTest/Test.h"

using LIBC_NAMESPACE::cpp::array;
using LIBC_NAMESPACE::cpp::span;
using LIBC_NAMESPACE::cpp::string_view;
using LIBC_NAMESPACE::regex::ANCHOR_BOL;
using LIBC_NAMESPACE::regex::ExprId;
using LIBC_NAMESPACE::regex::ExprPool;
using LIBC_NAMESPACE::regex::match;
using LIBC_NAMESPACE::regex::MatchResult;
using LIBC_NAMESPACE::regex::MatchSpan;
using LIBC_NAMESPACE::regex::parse_ere;
using LIBC_NAMESPACE::regex::RegexInternal;

// Reused across test cases so the 1 MiB hermetic bump heap is not exhausted by
// repeated slot_map allocations.
static uint16_t shared_slot_map[ExprPool::MAX_NODE_LIMIT + 1]{};

static bool compile_pattern(RegexInternal &internal, string_view pattern,
                            int cflags = REG_EXTENDED) {
  internal.cflags = cflags;
  internal.re_nsub = 0;
  internal.sub_tree.clear();
  auto root = parse_ere(pattern, cflags, internal.pool, &internal.re_nsub,
                        &internal.sub_tree);
  if (!root.has_value())
    return false;
  internal.root = *root;
  internal.compiled_node_count = static_cast<ExprId>(internal.pool.size());
  return true;
}

static bool slot_map_all_zero() {
  for (uint16_t v : shared_slot_map) {
    if (v != 0)
      return false;
  }
  return true;
}

TEST(LlvmLibcRegexSubmatchSupportTest, WholeMatchAndLeftmostLongest) {
  span<uint16_t> slots(shared_slot_map, ExprPool::MAX_NODE_LIMIT + 1);
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "hello"));
    array<MatchSpan, 2> spans{MatchSpan{42, 99, true}, MatchSpan{77, 88, true}};
    EXPECT_EQ(match(re, "goodbye", 0, spans, slots), MatchResult::NoMatch);
    EXPECT_TRUE(spans[0].matched);
    EXPECT_EQ(spans[0].so, size_t(42));
    EXPECT_EQ(spans[0].eo, size_t(99));

    EXPECT_EQ(match(re, "say hello", 0, spans, slots), MatchResult::Match);
    EXPECT_TRUE(spans[0].matched);
    EXPECT_EQ(spans[0].so, size_t(4));
    EXPECT_EQ(spans[0].eo, size_t(9));
    EXPECT_FALSE(spans[1].matched);
  }
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "b|abc"));
    array<MatchSpan, 1> spans{};
    EXPECT_EQ(match(re, "abc", 0, spans, slots), MatchResult::Match);
    EXPECT_TRUE(spans[0].matched);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, size_t(3));
  }
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "hello", REG_EXTENDED | REG_NOSUB));
    EXPECT_EQ(re.sub_tree.count, 0u);
    array<MatchSpan, 1> spans{MatchSpan{11, 22, true}};
    EXPECT_EQ(match(re, "say hello", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(11));
    EXPECT_EQ(spans[0].eo, size_t(22));
  }
  EXPECT_TRUE(slot_map_all_zero());
}

TEST(LlvmLibcRegexSubmatchSupportTest, CaptureGroupDisambiguation) {
  span<uint16_t> slots(shared_slot_map, ExprPool::MAX_NODE_LIMIT + 1);
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "(wee|week)(knights|night)"));
    array<MatchSpan, 3> spans{};
    EXPECT_EQ(match(re, "weeknights", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, size_t(10));
    EXPECT_EQ(spans[1].so, size_t(0));
    EXPECT_EQ(spans[1].eo, size_t(3));
    EXPECT_EQ(spans[2].so, size_t(3));
    EXPECT_EQ(spans[2].eo, size_t(10));
  }
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "(wee|week)(knight|night)"));
    array<MatchSpan, 3> spans{};
    EXPECT_EQ(match(re, "weeknight", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, size_t(9));
    EXPECT_EQ(spans[1].so, size_t(0));
    EXPECT_EQ(spans[1].eo, size_t(4));
    EXPECT_EQ(spans[2].so, size_t(4));
    EXPECT_EQ(spans[2].eo, size_t(9));
  }
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "(a*)*"));
    array<MatchSpan, 2> spans{};
    EXPECT_EQ(match(re, "aaa", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, size_t(3));
    EXPECT_TRUE(spans[1].matched);
    EXPECT_EQ(spans[1].so, size_t(0));
    EXPECT_EQ(spans[1].eo, size_t(3));

    EXPECT_EQ(match(re, "", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, size_t(0));
    EXPECT_TRUE(spans[1].matched);
    EXPECT_EQ(spans[1].so, size_t(0));
    EXPECT_EQ(spans[1].eo, size_t(0));
  }
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "(a)*"));
    array<MatchSpan, 2> spans{};
    EXPECT_EQ(match(re, "", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, size_t(0));
    EXPECT_FALSE(spans[1].matched);
  }
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "()*"));
    array<MatchSpan, 2> spans{};
    EXPECT_EQ(match(re, "", 0, spans, slots), MatchResult::Match);
    EXPECT_TRUE(spans[1].matched);
    EXPECT_EQ(spans[1].so, size_t(0));
    EXPECT_EQ(spans[1].eo, size_t(0));
  }
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "((a)|(b))+"));
    array<MatchSpan, 4> spans{};
    EXPECT_EQ(match(re, "ab", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, size_t(2));
    EXPECT_TRUE(spans[1].matched);
    EXPECT_EQ(spans[1].so, size_t(1));
    EXPECT_EQ(spans[1].eo, size_t(2));
    EXPECT_FALSE(spans[2].matched);
    EXPECT_TRUE(spans[3].matched);
    EXPECT_EQ(spans[3].so, size_t(1));
    EXPECT_EQ(spans[3].eo, size_t(2));
  }
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "a|(a)"));
    array<MatchSpan, 2> spans{};
    EXPECT_EQ(match(re, "a", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, size_t(1));
    EXPECT_FALSE(spans[1].matched);
  }
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "(a)?b|(b)"));
    array<MatchSpan, 3> spans{};
    EXPECT_EQ(match(re, "b", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, size_t(1));
    EXPECT_FALSE(spans[1].matched);
    EXPECT_FALSE(spans[2].matched);
  }
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "((a?){2}){2,3}"));
    array<MatchSpan, 3> spans{};
    EXPECT_EQ(match(re, "aa", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, size_t(2));
    EXPECT_TRUE(spans[1].matched);
    EXPECT_EQ(spans[1].so, size_t(1));
    EXPECT_EQ(spans[1].eo, size_t(2));
    EXPECT_TRUE(spans[2].matched);
    EXPECT_EQ(spans[2].so, size_t(2));
    EXPECT_EQ(spans[2].eo, size_t(2));

    EXPECT_EQ(match(re, "aaaa", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, size_t(4));
    EXPECT_TRUE(spans[1].matched);
    EXPECT_EQ(spans[1].so, size_t(2));
    EXPECT_EQ(spans[1].eo, size_t(4));
    EXPECT_TRUE(spans[2].matched);
    EXPECT_EQ(spans[2].so, size_t(3));
    EXPECT_EQ(spans[2].eo, size_t(4));
  }
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "($|(aa?)){2,3}"));
    array<MatchSpan, 3> spans{};
    EXPECT_EQ(match(re, "aa", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, size_t(2));
    EXPECT_TRUE(spans[1].matched);
    EXPECT_EQ(spans[1].so, size_t(1));
    EXPECT_EQ(spans[1].eo, size_t(2));
    EXPECT_TRUE(spans[2].matched);
    EXPECT_EQ(spans[2].so, size_t(1));
    EXPECT_EQ(spans[2].eo, size_t(2));
  }
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "(ab){2,3}"));
    array<MatchSpan, 2> spans{};
    EXPECT_EQ(match(re, "xabababy", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(1));
    EXPECT_EQ(spans[0].eo, size_t(7));
    EXPECT_EQ(spans[1].so, size_t(5));
    EXPECT_EQ(spans[1].eo, size_t(7));
  }
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "(^|a){2}"));
    array<MatchSpan, 2> spans{};
    EXPECT_EQ(match(re, "a", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, size_t(1));
    EXPECT_TRUE(spans[1].matched);
    EXPECT_EQ(spans[1].so, size_t(0));
    EXPECT_EQ(spans[1].eo, size_t(1));
  }
  {
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "^([a-z]+)$", REG_EXTENDED | REG_NEWLINE));
    array<MatchSpan, 2> spans{};
    EXPECT_EQ(match(re, "123\nabc\n456", 0, spans, slots), MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(4));
    EXPECT_EQ(spans[0].eo, size_t(7));
    EXPECT_EQ(spans[1].so, size_t(4));
    EXPECT_EQ(spans[1].eo, size_t(7));
  }
  EXPECT_TRUE(slot_map_all_zero());
}

TEST(LlvmLibcRegexSubmatchSupportTest, LongRepetitionAndEvictionRetry) {
  span<uint16_t> slots(shared_slot_map, ExprPool::MAX_NODE_LIMIT + 1);
  {
    // Unambiguous single-character repetition resolves in linear time and
    // constant task-stack space.
    static constexpr size_t LEN = 2048;
    char buf[LEN];
    for (size_t i = 0; i < LEN; ++i)
      buf[i] = 'a';
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "(a)+"));
    array<MatchSpan, 2> spans{};
    EXPECT_EQ(match(re, string_view(buf, LEN), 0, spans, slots),
              MatchResult::Match);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, LEN);
    EXPECT_TRUE(spans[1].matched);
    EXPECT_EQ(spans[1].so, LEN - 1);
    EXPECT_EQ(spans[1].eo, LEN);
  }
  {
    // Transient-node eviction and retry preserves submatch extraction and
    // leaves caller-supplied slot_map zeroed even when OutOfMemory occurs.
    RegexInternal re;
    ASSERT_TRUE(compile_pattern(re, "^[a-z-]*-(a...0|b...b|q...q)-ok$"));
    auto bol = re.pool.make_anchor(ANCHOR_BOL);
    ASSERT_TRUE(bol.has_value());
    ExprId filler = *bol;
    while (re.pool.size() < 9500) {
      auto next = re.pool.make_concat(*bol, filler);
      ASSERT_TRUE(next.has_value());
      filler = *next;
    }
    re.compiled_node_count = static_cast<ExprId>(re.pool.size());
    const ExprId filler_at_keep = filler;
    while (re.pool.size() < ExprPool::MAX_NODE_LIMIT) {
      auto next = re.pool.make_concat(*bol, filler);
      ASSERT_TRUE(next.has_value());
      filler = *next;
    }
    array<MatchSpan, 2> spans{};
    EXPECT_EQ(match(re, "svc-q123q-ok", 0, spans, slots), MatchResult::Match);
    EXPECT_LT(re.pool.size(), ExprPool::MAX_NODE_LIMIT);
    EXPECT_EQ(spans[0].so, size_t(0));
    EXPECT_EQ(spans[0].eo, size_t(12));
    EXPECT_TRUE(spans[1].matched);
    EXPECT_EQ(spans[1].so, size_t(4));
    EXPECT_EQ(spans[1].eo, size_t(9));
    EXPECT_TRUE(slot_map_all_zero());

    filler = filler_at_keep;
    while (re.pool.size() < ExprPool::MAX_NODE_LIMIT) {
      auto next = re.pool.make_concat(*bol, filler);
      ASSERT_TRUE(next.has_value());
      filler = *next;
    }
    re.compiled_node_count = static_cast<ExprId>(re.pool.size());
    EXPECT_EQ(match(re, "x-a-b-q-a1230-ok", 0, spans, slots),
              MatchResult::OutOfMemory);
    EXPECT_TRUE(slot_map_all_zero());
  }
}
