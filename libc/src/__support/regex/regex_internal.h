//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Internal compiled regular expression representation owned by regex_t.
///
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIBC_SRC___SUPPORT_REGEX_REGEX_INTERNAL_H
#define LLVM_LIBC_SRC___SUPPORT_REGEX_REGEX_INTERNAL_H

#include "hdr/stdint_proxy.h"
#include "hdr/types/size_t.h"
#include "src/__support/CPP/unique_ptr.h"
#include "src/__support/macros/config.h"
#include "src/__support/regex/regex_ast.h"
#include "src/__support/regex/regex_expr_pool.h"
#include "src/__support/threads/spin_lock.h"

namespace LIBC_NAMESPACE_DECL {
namespace regex {

/// Parse-tree node kind used to disambiguate parenthesized subexpressions
/// once the whole-match span [rm_so, rm_eo) has been located.
enum class SubNodeKind : uint8_t {
  Leaf,
  Group,
  Concat,
  Alt,
  Repeat,
};

/// Compact flat parse-tree node preserving syntactic subexpression structure.
/// Subtrees without capture groups collapse into a single Leaf(ExprId).
struct SubNode {
  SubNodeKind kind = SubNodeKind::Leaf;
  uint16_t rep_min = 0;
  uint16_t rep_max = 0;
  ExprId expr = INVALID_EXPR_ID;
  uint32_t first = 0;
  uint32_t second = 0;
  uint32_t group_begin = 0;
  uint32_t group_end = 0;

  constexpr bool has_groups() const { return group_begin < group_end; }
};

/// Flat array of SubNodes allocated only when !(cflags & REG_NOSUB) and
/// re_nsub > 0.
struct SubNodeTree {
  cpp::unique_ptr<SubNode[]> nodes;
  uint32_t count = 0;
  uint32_t root = 0;

  void clear() {
    nodes.reset();
    count = 0;
    root = 0;
  }
};

/// Internal state stored in regex_t::__internal after a successful regcomp.
struct RegexInternal {
  /// Arena and hash-consing table for the pattern AST and derivative states.
  ExprPool pool;
  /// Root ExprId of the compiled regular expression.
  ExprId root = INVALID_EXPR_ID;
  /// Number of persistent AST nodes interned by regcomp; nodes above this
  /// count are transient derivative states eligible for eviction.
  ExprId compiled_node_count = 0;
  /// Compilation flags passed to regcomp.
  int cflags = 0;
  /// Number of parenthesized capture groups in the pattern.
  size_t re_nsub = 0;
  /// Optional compact parse tree for subexpression offset extraction.
  SubNodeTree sub_tree{};
  /// Spinlock serialising lazy derivative interning across concurrent regexec
  /// calls sharing the same const regex_t*.
  SpinLock lock{};
};

} // namespace regex
} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC___SUPPORT_REGEX_REGEX_INTERNAL_H
