//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for ExprPool transient derivative eviction in regex matching.
///
/// Kept in its own test binary because the hermetic test allocator uses a fixed
/// 1 MiB bump heap where free() is a no-op.
///
//===----------------------------------------------------------------------===//

#include "hdr/regex_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/types/size_t.h"
#include "src/__support/CPP/string_view.h"
#include "src/__support/error_or.h"
#include "src/__support/regex/regex_ast.h"
#include "src/__support/regex/regex_expr_pool.h"
#include "src/__support/regex/regex_internal.h"
#include "src/__support/regex/regex_matcher.h"
#include "src/__support/regex/regex_parser.h"
#include "test/UnitTest/Test.h"

using LIBC_NAMESPACE::cpp::string_view;
using LIBC_NAMESPACE::regex::ANCHOR_BOL;
using LIBC_NAMESPACE::regex::EMPTY_STR_ID;
using LIBC_NAMESPACE::regex::ExprId;
using LIBC_NAMESPACE::regex::ExprPool;
using LIBC_NAMESPACE::regex::match;
using LIBC_NAMESPACE::regex::MatchResult;
using LIBC_NAMESPACE::regex::parse_ere;
using LIBC_NAMESPACE::regex::RegexInternal;

TEST(LlvmLibcRegexEvictionTest, ResetTransientNodesContract) {
  ExprPool pool;
  auto a = pool.make_lit('a');
  ASSERT_TRUE(a.has_value());
  auto b = pool.make_lit('b');
  ASSERT_TRUE(b.has_value());
  const ExprId keep = static_cast<ExprId>(pool.size());

  // No-op when keep_count is below EMPTY_STR_ID or >= node_count.
  pool.reset_transient_nodes(0);
  EXPECT_EQ(pool.size(), static_cast<size_t>(keep));
  pool.reset_transient_nodes(EMPTY_STR_ID - 1);
  EXPECT_EQ(pool.size(), static_cast<size_t>(keep));
  pool.reset_transient_nodes(keep);
  EXPECT_EQ(pool.size(), static_cast<size_t>(keep));

  // Add transient nodes across multiple 32-node blocks and discard them.
  ExprId chain = *a;
  for (int i = 0; i < 80; ++i) {
    auto next = pool.make_concat(*b, chain);
    ASSERT_TRUE(next.has_value());
    chain = *next;
  }
  EXPECT_GT(pool.size(), static_cast<size_t>(keep));

  pool.reset_transient_nodes(keep);
  EXPECT_EQ(pool.size(), static_cast<size_t>(keep));

  // Compiled nodes remain deduplicated under their original ExprIds.
  auto a_again = pool.make_lit('a');
  ASSERT_TRUE(a_again.has_value());
  EXPECT_EQ(*a_again, *a);
  auto b_again = pool.make_lit('b');
  ASSERT_TRUE(b_again.has_value());
  EXPECT_EQ(*b_again, *b);
  EXPECT_EQ(pool.size(), static_cast<size_t>(keep));

  // New transient nodes can be interned cleanly after eviction.
  auto c = pool.make_lit('c');
  ASSERT_TRUE(c.has_value());
  EXPECT_EQ(pool.size(), static_cast<size_t>(keep) + 1);
}

TEST(LlvmLibcRegexEvictionTest, WatermarkAndRetryOnPoolLimit) {
  RegexInternal internal;
  internal.cflags = REG_EXTENDED | REG_NOSUB;
  auto root = parse_ere("^[a-z-]*-(a...0|b...b|q...q)-ok$", internal.cflags,
                        internal.pool);
  ASSERT_TRUE(root.has_value());
  internal.root = *root;
  const ExprId base_keep = static_cast<ExprId>(internal.pool.size());
  internal.compiled_node_count = base_keep;

  // Populate transient nodes up to MAX_NODE_LIMIT; match() must evict before
  // stepping so previously unvisited branch 'q' does not return OutOfMemory.
  auto bol = internal.pool.make_anchor(ANCHOR_BOL);
  ASSERT_TRUE(bol.has_value());
  ExprId filler = *bol;
  while (internal.pool.size() < ExprPool::MAX_NODE_LIMIT) {
    auto next = internal.pool.make_concat(*bol, filler);
    ASSERT_TRUE(next.has_value());
    filler = *next;
  }
  EXPECT_EQ(internal.pool.size(), ExprPool::MAX_NODE_LIMIT);

  EXPECT_EQ(match(internal, "svc-q123q-ok"), MatchResult::Match);
  EXPECT_EQ(match(internal, "svc-q1-bad"), MatchResult::NoMatch);
  EXPECT_LT(internal.pool.size(), ExprPool::MAX_NODE_LIMIT / 2);

  // When compiled_node_count exceeds MAX_NODE_LIMIT / 2, keep at least 1024
  // transient nodes of headroom before proactive eviction triggers.
  filler = *bol;
  while (internal.pool.size() < 5500) {
    auto next = internal.pool.make_concat(*bol, filler);
    ASSERT_TRUE(next.has_value());
    filler = *next;
  }
  const ExprId high_keep = static_cast<ExprId>(internal.pool.size());
  internal.compiled_node_count = high_keep;
  for (int i = 0; i < 16; ++i) {
    auto next = internal.pool.make_concat(*bol, filler);
    ASSERT_TRUE(next.has_value());
    filler = *next;
  }
  const size_t warm_size = internal.pool.size();
  EXPECT_GT(warm_size, ExprPool::MAX_NODE_LIMIT / 2);
  EXPECT_EQ(match(internal, "x"), MatchResult::NoMatch);
  EXPECT_GE(internal.pool.size(), warm_size);

  // When keep + 1024 > MAX_NODE_LIMIT, proactive eviction does not run before
  // the attempt; hitting MAX_NODE_LIMIT with transient nodes evicts and retries
  // once.
  while (internal.pool.size() < 9500) {
    auto next = internal.pool.make_concat(*bol, filler);
    ASSERT_TRUE(next.has_value());
    filler = *next;
  }
  internal.compiled_node_count = static_cast<ExprId>(internal.pool.size());
  const ExprId filler_at_keep = filler;
  while (internal.pool.size() < ExprPool::MAX_NODE_LIMIT) {
    auto next = internal.pool.make_concat(*bol, filler);
    ASSERT_TRUE(next.has_value());
    filler = *next;
  }
  EXPECT_EQ(match(internal, "svc-a1230-ok"), MatchResult::Match);
  EXPECT_LT(internal.pool.size(), ExprPool::MAX_NODE_LIMIT);

  // When all MAX_NODE_LIMIT slots are persistent compiled nodes, OutOfMemory is
  // preserved.
  filler = filler_at_keep;
  while (internal.pool.size() < ExprPool::MAX_NODE_LIMIT) {
    auto next = internal.pool.make_concat(*bol, filler);
    ASSERT_TRUE(next.has_value());
    filler = *next;
  }
  internal.compiled_node_count = static_cast<ExprId>(internal.pool.size());
  EXPECT_EQ(match(internal, "x-a-b-q-a1230-ok"), MatchResult::OutOfMemory);
}
