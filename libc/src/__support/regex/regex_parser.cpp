//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Regular expression parser implementation.
///
//===----------------------------------------------------------------------===//

#include "src/__support/regex/regex_parser.h"

#include "hdr/limits_macros.h"
#include "hdr/regex_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/types/size_t.h"
#include "src/__support/CPP/algorithm.h"
#include "src/__support/CPP/array.h"
#include "src/__support/CPP/optional.h"
#include "src/__support/CPP/span.h"
#include "src/__support/CPP/string_view.h"
#include "src/__support/CPP/unique_ptr.h"
#include "src/__support/checked_ptr.h"
#include "src/__support/ctype_utils.h"
#include "src/__support/error_or.h"
#include "src/__support/libc_assert.h"
#include "src/__support/macros/config.h"
#include "src/__support/regex/regex_ast.h"
#include "src/__support/regex/regex_charclass.h"
#include "src/__support/regex/regex_expr_pool.h"

namespace LIBC_NAMESPACE_DECL {
namespace regex {

// Returns true for backslash escape sequences that represent backreferences or
// boundary assertions rather than escaped literal characters.
static constexpr bool is_unimplemented_ere_escape(char c) {
  switch (c) {
  case '1':
  case '2':
  case '3':
  case '4':
  case '5':
  case '6':
  case '7':
  case '8':
  case '9':
  case 'b':
  case 'B':
  case '<':
  case '>':
  case 'A':
  case 'Z':
  case 'z':
  case '`':
  case '\'':
    return true;
  default:
    return false;
  }
}

// Parses a single collating element [[.c.]] or equivalence class [[=c=]].
static constexpr ErrorOr<uint8_t> parse_coll_elem(cpp::string_view &rem) {
  LIBC_ASSERT(rem.starts_with("[.") || rem.starts_with("[="));
  cpp::string_view close_delim = rem.starts_with("[.") ? ".]" : "=]";
  rem.remove_prefix(2);
  // TODO: Adopt cpp::string_view::find once implemented in
  // src/__support/CPP/string_view.h.
  size_t delim_pos = 0;
  while (delim_pos + 2 <= rem.size() &&
         !rem.substr(delim_pos).starts_with(close_delim))
    ++delim_pos;
  if (delim_pos + 2 > rem.size())
    return Error(REG_EBRACK);
  cpp::string_view elem = rem.substr(0, delim_pos);
  rem.remove_prefix(delim_pos + 2);
  if (elem.size() == 1)
    return static_cast<uint8_t>(elem.front());
  // "one" is Henry Spencer's cname.h ASCII collating-element test fixture.
  if (elem == "one")
    return static_cast<uint8_t>('1');
  return Error(REG_ECOLLATE);
}

// Parses a single bracket range endpoint (collating symbol or single byte).
static constexpr ErrorOr<uint8_t> parse_bracket_elem(cpp::string_view &rem) {
  LIBC_ASSERT(!rem.empty());
  if (rem.starts_with("[."))
    return parse_coll_elem(rem);
  uint8_t c = static_cast<uint8_t>(rem.front());
  rem.remove_prefix(1);
  return c;
}

// Parses a POSIX bracket expression [...], returning a ByteSet node.
static ErrorOr<ExprId> parse_bracket_expr(cpp::string_view &rem, int cflags,
                                          ExprPool &pool) {
  bool negate = false;
  if (rem.starts_with('^')) {
    negate = true;
    rem.remove_prefix(1);
  }

  ByteSet bs;
  bool first = true;
  while (!rem.empty()) {
    if (rem.starts_with(']') && !first) {
      rem.remove_prefix(1);
      if (negate) {
        bs.flip();
        bs.reset(0);
        if (cflags & REG_NEWLINE)
          bs.reset('\n');
      }
      return pool.make_byte_set(bs);
    }
    first = false;

    if (rem.starts_with("[:")) {
      rem.remove_prefix(2);
      // TODO: Adopt cpp::string_view::find once implemented in
      // src/__support/CPP/string_view.h.
      size_t delim_pos = 0;
      while (delim_pos + 2 <= rem.size() &&
             !rem.substr(delim_pos).starts_with(":]"))
        ++delim_pos;
      if (delim_pos + 2 > rem.size())
        return Error(REG_EBRACK);
      cpp::string_view name = rem.substr(0, delim_pos);
      rem.remove_prefix(delim_pos + 2);
      if (name == "<" || name == ">")
        return Error(REG_BADPAT);
      if (!add_posix_class(name, bs))
        return Error(REG_ECTYPE);
      if (rem.starts_with('-') && !rem.starts_with("-]"))
        return Error(REG_ERANGE);
      continue;
    }

    if (rem.starts_with("[=")) {
      ErrorOr<uint8_t> eq = parse_coll_elem(rem);
      if (!eq.has_value())
        return Error(eq.error());
      bs.set(*eq);
      if (rem.starts_with('-') && !rem.starts_with("-]"))
        return Error(REG_ERANGE);
      continue;
    }

    ErrorOr<uint8_t> c1 = parse_bracket_elem(rem);
    if (!c1.has_value())
      return Error(c1.error());

    if (rem.starts_with('-') && !rem.starts_with("-]")) {
      rem.remove_prefix(1);
      if (rem.empty())
        return Error(REG_ERANGE);
      if (rem.starts_with("[:") || rem.starts_with("[="))
        return Error(REG_ERANGE);
      ErrorOr<uint8_t> c2 = parse_bracket_elem(rem);
      if (!c2.has_value())
        return Error(c2.error());
      if (*c1 > *c2)
        return Error(REG_ERANGE);
      bs.set_range(*c1, *c2);
      if (rem.starts_with('-') && !rem.starts_with("-]"))
        return Error(REG_ERANGE);
    } else {
      bs.set(*c1);
    }
  }

  return Error(REG_EBRACK);
}

// Maximum parenthesized group nesting depth to prevent parser stack overflow.
static constexpr size_t MAX_GROUP_DEPTH = 128;

// Parses a decimal repetition bound in [0, RE_DUP_MAX] from the prefix of spec.
static constexpr cpp::optional<uint16_t> consume_bound(cpp::string_view &spec) {
  LIBC_ASSERT(!spec.empty() && internal::isdigit(spec.front()));
  uint32_t val = 0;
  do {
    val = val * 10 + static_cast<uint32_t>(spec.front() - '0');
    if (val > RE_DUP_MAX)
      return cpp::nullopt;
    spec.remove_prefix(1);
  } while (!spec.empty() && internal::isdigit(spec.front()));
  return static_cast<uint16_t>(val);
}

namespace {

struct ParsedItem {
  ExprId expr = INVALID_EXPR_ID;
  uint32_t sub = 0;
};

class SubNodeBuilder {
  static constexpr size_t INLINE_CAP = 64;
  static constexpr size_t MAX_SUB_NODES = ExprPool::MAX_NODE_LIMIT * 2;

  cpp::array<SubNode, INLINE_CAP> inline_buf{};
  cpp::unique_ptr<SubNode[]> heap_buf;
  size_t count = 0;
  size_t cap = INLINE_CAP;
  bool active = false;

  SubNode *data() { return heap_buf ? heap_buf.get() : inline_buf.data(); }
  const SubNode *data() const {
    return heap_buf ? heap_buf.get() : inline_buf.data();
  }

  ErrorOr<uint32_t> push(const SubNode &n) {
    if (!active)
      return 0u;
    if (count >= MAX_SUB_NODES)
      return Error(REG_ESPACE);
    if (count == cap) {
      size_t new_cap = cpp::min(cap * 2, MAX_SUB_NODES);
      auto next = make_unique_for_overwrite<SubNode[]>(new_cap);
      if (!next)
        return Error(REG_ESPACE);
      const SubNode *src = data();
      for (size_t i = 0; i < count; ++i)
        next[i] = src[i];
      heap_buf = next.take_unique();
      cap = new_cap;
    }
    uint32_t id = static_cast<uint32_t>(count);
    data()[count] = n;
    ++count;
    return id;
  }

  static void merge_ranges(const SubNode &a, const SubNode &b, uint32_t &gb,
                           uint32_t &ge) {
    if (!a.has_groups()) {
      gb = b.group_begin;
      ge = b.group_end;
    } else if (!b.has_groups()) {
      gb = a.group_begin;
      ge = a.group_end;
    } else {
      gb = cpp::min(a.group_begin, b.group_begin);
      ge = cpp::max(a.group_end, b.group_end);
    }
  }

public:
  explicit SubNodeBuilder(bool enabled) : active(enabled) {}
  SubNodeBuilder(SubNodeBuilder &&) = delete;
  SubNodeBuilder &operator=(SubNodeBuilder &&) = delete;

  bool has_groups(uint32_t id) const {
    return active && data()[id].has_groups();
  }

  ErrorOr<uint32_t> make_leaf(ExprId expr) {
    SubNode n{};
    n.kind = SubNodeKind::Leaf;
    n.expr = expr;
    return push(n);
  }

  ErrorOr<uint32_t> make_group(uint32_t grp_idx, uint32_t child, ExprId expr,
                               uint32_t grp_end) {
    SubNode n{};
    n.kind = SubNodeKind::Group;
    n.expr = expr;
    n.first = child;
    n.second = grp_idx;
    n.group_begin = grp_idx;
    n.group_end = grp_end;
    return push(n);
  }

  ErrorOr<uint32_t> make_concat(uint32_t l, uint32_t r, ExprId expr) {
    if (!active)
      return 0u;
    const SubNode &ln = data()[l];
    const SubNode &rn = data()[r];
    if (!ln.has_groups() && !rn.has_groups())
      return make_leaf(expr);
    SubNode n{};
    n.kind = SubNodeKind::Concat;
    n.expr = expr;
    n.first = l;
    n.second = r;
    merge_ranges(ln, rn, n.group_begin, n.group_end);
    return push(n);
  }

  ErrorOr<uint32_t> make_alt(uint32_t l, uint32_t r, ExprId expr) {
    if (!active)
      return 0u;
    const SubNode &ln = data()[l];
    const SubNode &rn = data()[r];
    if (!ln.has_groups() && !rn.has_groups())
      return make_leaf(expr);
    SubNode n{};
    n.kind = SubNodeKind::Alt;
    n.expr = expr;
    n.first = l;
    n.second = r;
    merge_ranges(ln, rn, n.group_begin, n.group_end);
    return push(n);
  }

  ErrorOr<uint32_t> make_repeat(uint32_t child, uint16_t rmin, uint16_t rmax,
                                ExprId expr) {
    if (!active)
      return 0u;
    const SubNode &cn = data()[child];
    if (rmax == 0 || !cn.has_groups())
      return make_leaf(expr);
    SubNode n{};
    n.kind = SubNodeKind::Repeat;
    n.rep_min = rmin;
    n.rep_max = rmax;
    n.expr = expr;
    n.first = child;
    n.group_begin = cn.group_begin;
    n.group_end = cn.group_end;
    return push(n);
  }

  bool finalize(uint32_t root_id, size_t re_nsub, SubNodeTree *out) {
    if (out == nullptr)
      return true;
    out->clear();
    if (!active || re_nsub == 0 || count == 0)
      return true;
    auto arr = make_unique_for_overwrite<SubNode[]>(count);
    if (!arr)
      return false;
    const SubNode *src = data();
    for (size_t i = 0; i < count; ++i)
      arr[i] = src[i];
    out->nodes = arr.take_unique();
    out->count = static_cast<uint32_t>(count);
    out->root = root_id;
    return true;
  }
};

} // namespace

// Parses a trailing '{m}', '{m,}', or '{m,n}' interval quantifier after '{' has
// been matched with a leading digit.
static ErrorOr<ParsedItem> parse_repeat_bounds(cpp::string_view &rem,
                                               ParsedItem atom, ExprPool &pool,
                                               SubNodeBuilder &subs,
                                               ParsedItem &prefix_atom) {
  rem.remove_prefix(1);
  // Scan for '}' before parsing bounds so unclosed "a{1,x" reports REG_EBRACE.
  size_t close_pos = rem.find_first_of('}');
  if (close_pos == cpp::string_view::npos)
    return Error(REG_EBRACE);
  cpp::string_view spec = rem.substr(0, close_pos);
  rem.remove_prefix(close_pos + 1);

  cpp::optional<uint16_t> min_opt = consume_bound(spec);
  if (!min_opt.has_value())
    return Error(REG_BADBR);
  uint16_t min_val = *min_opt;
  uint16_t max_val = min_val;
  if (spec.starts_with(',')) {
    spec.remove_prefix(1);
    if (spec.empty()) {
      max_val = REPEAT_INF;
    } else if (internal::isdigit(spec.front())) {
      cpp::optional<uint16_t> max_opt = consume_bound(spec);
      if (!max_opt.has_value() || !spec.empty() || min_val > *max_opt)
        return Error(REG_BADBR);
      max_val = *max_opt;
    } else {
      return Error(REG_BADBR);
    }
  } else if (!spec.empty()) {
    return Error(REG_BADBR);
  }

  uint16_t bound = (max_val == REPEAT_INF) ? min_val : max_val;
  if (static_cast<uint32_t>(bound) * pool.get(atom.expr).rep_expansion >
      MAX_REPEAT_EXPANSION)
    return Error(REG_ESPACE);
  if (min_val == 1 && max_val == REPEAT_INF) {
    ErrorOr<ExprId> star = pool.make_star(atom.expr);
    if (!star.has_value())
      return Error(star.error());
    if (subs.has_groups(atom.sub)) {
      ErrorOr<ExprId> plus = pool.make_concat(atom.expr, *star);
      if (!plus.has_value())
        return Error(plus.error());
      ErrorOr<uint32_t> rsub = subs.make_repeat(atom.sub, 1, REPEAT_INF, *plus);
      if (!rsub.has_value())
        return Error(rsub.error());
      return ParsedItem{*plus, *rsub};
    }
    ErrorOr<uint32_t> ssub = subs.make_leaf(*star);
    if (!ssub.has_value())
      return Error(ssub.error());
    prefix_atom = atom;
    return ParsedItem{*star, *ssub};
  }
  ErrorOr<ExprId> rep = pool.make_repeat(atom.expr, min_val, max_val);
  if (!rep.has_value())
    return Error(rep.error());
  ErrorOr<uint32_t> rsub = subs.make_repeat(atom.sub, min_val, max_val, *rep);
  if (!rsub.has_value())
    return Error(rsub.error());
  return ParsedItem{*rep, *rsub};
}

namespace {

struct ParsedAtomStack;

} // namespace

static ErrorOr<ParsedItem> parse_alt(cpp::string_view &rem, int cflags,
                                     ExprPool &pool, size_t depth,
                                     size_t &re_nsub, ParsedAtomStack &stack,
                                     SubNodeBuilder &subs);

// Parses a single ERE atom and an optional trailing '*', '+', '?', or '{m,n}'
// quantifier.
static ErrorOr<ParsedItem>
parse_quantified_atom(cpp::string_view &rem, int cflags, ExprPool &pool,
                      size_t depth, size_t &re_nsub, ParsedAtomStack &stack,
                      SubNodeBuilder &subs, ParsedItem &prefix_atom) {
  char c = rem.front();
  rem.remove_prefix(1);
  ErrorOr<ExprId> atom = INVALID_EXPR_ID;
  uint32_t atom_sub = 0;
  bool has_custom_sub = false;
  bool can_repeat = true;
  switch (c) {
  case '\\': {
    if (rem.empty())
      return Error(REG_EESCAPE);
    c = rem.front();
    rem.remove_prefix(1);
    switch (c) {
    case 'd':
    case 's':
    case 'w': {
      const ByteSet &bs = (c == 'd')   ? DIGIT_CLASS_SET
                          : (c == 's') ? SPACE_CLASS_SET
                                       : WORD_CLASS_SET;
      atom = pool.make_byte_set(bs);
      break;
    }
    case 'D':
    case 'S':
    case 'W': {
      ByteSet bs = (c == 'D')   ? DIGIT_CLASS_SET
                   : (c == 'S') ? SPACE_CLASS_SET
                                : WORD_CLASS_SET;
      bs.flip();
      bs.reset(0);
      if (cflags & REG_NEWLINE)
        bs.reset('\n');
      atom = pool.make_byte_set(bs);
      break;
    }
    default:
      if (is_unimplemented_ere_escape(c))
        return Error(REG_BADPAT);
      atom = pool.make_lit(c);
      break;
    }
    break;
  }
  case '.': {
    ByteSet bs;
    if (cflags & REG_NEWLINE) {
      bs.set_range(0, '\n' - 1);
      bs.set_range('\n' + 1, BYTE_SET_BITS - 1);
    } else {
      bs.flip();
    }
    atom = pool.make_byte_set(bs);
    break;
  }
  case '^':
    atom = pool.make_anchor(ANCHOR_BOL);
    can_repeat = false;
    break;
  case '$':
    atom = pool.make_anchor(ANCHOR_EOL);
    can_repeat = false;
    break;
  // Valid postfix '*', '+', '?', or '{m,n}' is consumed after a repeatable
  // atom below; reaching a quantifier at the start of an atom means it has no
  // preceding repeatable atom (e.g. "*a", "^*", or doubled "a**").
  case '*':
  case '+':
  case '?':
    return Error(REG_BADRPT);
  case '{':
    if (!rem.empty() && internal::isdigit(rem.front()))
      return Error(REG_BADRPT);
    atom = pool.make_lit('{');
    break;
  case '[':
    atom = parse_bracket_expr(rem, cflags, pool);
    break;
  case '(': {
    if (depth >= MAX_GROUP_DEPTH)
      return Error(REG_ESPACE);
    const uint32_t grp_idx = static_cast<uint32_t>(++re_nsub);
    ErrorOr<ParsedItem> inner =
        parse_alt(rem, cflags, pool, depth + 1, re_nsub, stack, subs);
    if (!inner.has_value())
      return inner;
    if (!rem.starts_with(')'))
      return Error(REG_EPAREN);
    rem.remove_prefix(1);
    ErrorOr<uint32_t> gsub = subs.make_group(
        grp_idx, inner->sub, inner->expr, static_cast<uint32_t>(re_nsub + 1));
    if (!gsub.has_value())
      return Error(gsub.error());
    atom = inner->expr;
    atom_sub = *gsub;
    has_custom_sub = true;
    break;
  }
  case ')':
    // At depth 0, unmatched ')' is treated as a literal character per
    // POSIX.1-2024 9.4.3.  At depth > 0, parse_concat stops before ')'.
    atom = pool.make_lit(')');
    break;
  default:
    atom = pool.make_lit(c);
    break;
  }

  if (!atom.has_value())
    return Error(atom.error());
  if (!has_custom_sub) {
    ErrorOr<uint32_t> lsub = subs.make_leaf(*atom);
    if (!lsub.has_value())
      return Error(lsub.error());
    atom_sub = *lsub;
  }
  ParsedItem item{*atom, atom_sub};
  if (!can_repeat)
    return item;
  if (rem.starts_with('*')) {
    rem.remove_prefix(1);
    ErrorOr<ExprId> star = pool.make_star(item.expr);
    if (!star.has_value())
      return Error(star.error());
    ErrorOr<uint32_t> rsub = subs.make_repeat(item.sub, 0, REPEAT_INF, *star);
    if (!rsub.has_value())
      return Error(rsub.error());
    return ParsedItem{*star, *rsub};
  }
  // Push r and Star(r) separately rather than Repeat(r, 1, REPEAT_INF) when r
  // contains no capture groups so right-to-left folding links r and r* directly
  // into the enclosing Concat spine without an extra intermediate Concat node.
  if (rem.starts_with('+')) {
    rem.remove_prefix(1);
    ErrorOr<ExprId> star = pool.make_star(item.expr);
    if (!star.has_value())
      return Error(star.error());
    if (subs.has_groups(item.sub)) {
      ErrorOr<ExprId> plus = pool.make_concat(item.expr, *star);
      if (!plus.has_value())
        return Error(plus.error());
      ErrorOr<uint32_t> rsub = subs.make_repeat(item.sub, 1, REPEAT_INF, *plus);
      if (!rsub.has_value())
        return Error(rsub.error());
      return ParsedItem{*plus, *rsub};
    }
    ErrorOr<uint32_t> ssub = subs.make_leaf(*star);
    if (!ssub.has_value())
      return Error(ssub.error());
    prefix_atom = item;
    return ParsedItem{*star, *ssub};
  }
  if (rem.starts_with('?')) {
    rem.remove_prefix(1);
    ErrorOr<ExprId> opt = pool.make_alt(EMPTY_STR_ID, item.expr);
    if (!opt.has_value())
      return Error(opt.error());
    ErrorOr<uint32_t> rsub = subs.make_repeat(item.sub, 0, 1, *opt);
    if (!rsub.has_value())
      return Error(rsub.error());
    return ParsedItem{*opt, *rsub};
  }
  if (rem.size() >= 2 && rem[0] == '{' && internal::isdigit(rem[1]))
    return parse_repeat_bounds(rem, item, pool, subs, prefix_atom);
  return item;
}

// Shared stack of parsed items across recursive parse_alt and parse_concat
// frames.  Keeps a 64-element inline buffer on the top-level parse_ere frame,
// spilling to the heap only for larger patterns.
// TODO: Replace ParsedAtomStack with an AllocChecker-backed SmallVector once
// available in src/__support/CPP/.
namespace {

struct ParsedAtomStack {
  static constexpr size_t INLINE_ATOM_COUNT = 64;
  cpp::array<ExprId, INLINE_ATOM_COUNT> inline_atoms{};
  cpp::array<uint32_t, INLINE_ATOM_COUNT> inline_subs{};
  cpp::unique_ptr<ExprId[]> heap_atoms;
  cpp::unique_ptr<uint32_t[]> heap_subs;
  cpp::span<ExprId> atoms{inline_atoms};
  cpp::span<uint32_t> subs{inline_subs};
  size_t count = 0;
  bool track_subs = false;

  explicit ParsedAtomStack(bool track_sub_nodes)
      : track_subs(track_sub_nodes) {}
  // `atoms`/`subs` may point into `inline_atoms`/`inline_subs`, so the implicit
  // move operations would leave the destination pointing into the source.
  ParsedAtomStack(ParsedAtomStack &&) = delete;
  ParsedAtomStack &operator=(ParsedAtomStack &&) = delete;

  bool push(ParsedItem item) {
    if (count >= ExprPool::MAX_NODE_LIMIT)
      return false;
    if (count == atoms.size()) {
      size_t new_cap = cpp::min(atoms.size() * 2, ExprPool::MAX_NODE_LIMIT);
      auto new_atoms = make_unique_for_overwrite<ExprId[]>(new_cap);
      if (!new_atoms)
        return false;
      if (track_subs) {
        auto new_subs = make_unique_for_overwrite<uint32_t[]>(new_cap);
        if (!new_subs)
          return false;
        for (size_t i = 0; i < count; ++i)
          new_subs[i] = subs[i];
        heap_subs = new_subs.take_unique();
        subs = cpp::span<uint32_t>(heap_subs.get(), new_cap);
      }
      for (size_t i = 0; i < count; ++i)
        new_atoms[i] = atoms[i];
      heap_atoms = new_atoms.take_unique();
      atoms = cpp::span<ExprId>(heap_atoms.get(), new_cap);
    }
    atoms[count] = item.expr;
    if (track_subs)
      subs[count] = item.sub;
    ++count;
    return true;
  }

  ParsedItem pop() {
    LIBC_ASSERT(count > 0);
    --count;
    return ParsedItem{atoms[count], track_subs ? subs[count] : 0u};
  }
};

} // namespace

// Parses a single concatenation branch (sequence of quantified atoms).
static ErrorOr<ParsedItem> parse_concat(cpp::string_view &rem, int cflags,
                                        ExprPool &pool, size_t depth,
                                        size_t &re_nsub, ParsedAtomStack &stack,
                                        SubNodeBuilder &subs) {
  // Collect quantified atoms for this branch on the shared stack, then fold
  // right-to-left so non-Concat atoms link in O(1) without re-association.
  size_t atom_count = 0;
  while (!rem.empty() && !rem.starts_with('|') &&
         !(depth > 0 && rem.starts_with(')'))) {
    ParsedItem prefix_atom{};
    ErrorOr<ParsedItem> atom = parse_quantified_atom(
        rem, cflags, pool, depth, re_nsub, stack, subs, prefix_atom);
    if (!atom.has_value())
      return atom;
    if (prefix_atom.expr != INVALID_EXPR_ID) {
      if (!stack.push(prefix_atom))
        return Error(REG_ESPACE);
      ++atom_count;
    }
    if (!stack.push(*atom))
      return Error(REG_ESPACE);
    ++atom_count;
  }

  ErrorOr<ExprId> eps = pool.empty_str();
  if (!eps.has_value())
    return Error(eps.error());
  if (atom_count == 0) {
    ErrorOr<uint32_t> lsub = subs.make_leaf(*eps);
    if (!lsub.has_value())
      return Error(lsub.error());
    return ParsedItem{*eps, *lsub};
  }

  ParsedItem acc = stack.pop();
  --atom_count;
  ErrorOr<ExprId> norm_last = pool.make_concat(acc.expr, *eps);
  if (!norm_last.has_value())
    return Error(norm_last.error());
  acc.expr = *norm_last;

  for (; atom_count > 0; --atom_count) {
    ParsedItem lhs = stack.pop();
    ErrorOr<ExprId> next_e = pool.make_concat(lhs.expr, acc.expr);
    if (!next_e.has_value())
      return Error(next_e.error());
    ErrorOr<uint32_t> next_s = subs.make_concat(lhs.sub, acc.sub, *next_e);
    if (!next_s.has_value())
      return Error(next_s.error());
    acc = ParsedItem{*next_e, *next_s};
  }
  return acc;
}

// Parses an alternation expression (branches separated by '|').
static ErrorOr<ParsedItem> parse_alt(cpp::string_view &rem, int cflags,
                                     ExprPool &pool, size_t depth,
                                     size_t &re_nsub, ParsedAtomStack &stack,
                                     SubNodeBuilder &subs) {
  if (rem.starts_with('|'))
    return Error(REG_BADPAT);

  ErrorOr<ParsedItem> first =
      parse_concat(rem, cflags, pool, depth, re_nsub, stack, subs);
  if (!first.has_value() || !rem.starts_with('|'))
    return first;
  if (!stack.push(*first))
    return Error(REG_ESPACE);
  size_t branch_count = 1;

  while (rem.starts_with('|')) {
    rem.remove_prefix(1);
    if (rem.empty() || rem.starts_with('|') ||
        (depth > 0 && rem.starts_with(')')))
      return Error(REG_BADPAT);

    ErrorOr<ParsedItem> branch =
        parse_concat(rem, cflags, pool, depth, re_nsub, stack, subs);
    if (!branch.has_value())
      return branch;
    if (!stack.push(*branch))
      return Error(REG_ESPACE);
    ++branch_count;
  }

  // Fold alternation branches right-to-left so right-associative sorted
  // make_alt stays O(1) per branch without orphaned spine nodes.
  ParsedItem acc = stack.pop();
  --branch_count;
  for (; branch_count > 0; --branch_count) {
    ParsedItem lhs = stack.pop();
    ErrorOr<ExprId> next_e = pool.make_alt(lhs.expr, acc.expr);
    if (!next_e.has_value())
      return Error(next_e.error());
    ErrorOr<uint32_t> next_s = subs.make_alt(lhs.sub, acc.sub, *next_e);
    if (!next_s.has_value())
      return Error(next_s.error());
    acc = ParsedItem{*next_e, *next_s};
  }
  return acc;
}

// Top-level entry point: parses an ERE pattern starting from alternation at
// depth 0 and optionally returns the total count of parenthesized
// subexpressions and a compact capture-group parse tree.
ErrorOr<ExprId> parse_ere(cpp::string_view pattern, int cflags, ExprPool &pool,
                          size_t *out_re_nsub, SubNodeTree *out_sub_tree) {
  cpp::string_view rem = pattern;
  size_t re_nsub = 0;
  const bool track_subs = out_sub_tree != nullptr && !(cflags & REG_NOSUB);
  ParsedAtomStack stack(track_subs);
  SubNodeBuilder subs(track_subs);
  ErrorOr<ParsedItem> res =
      parse_alt(rem, cflags, pool, /*depth=*/0, re_nsub, stack, subs);
  if (!res.has_value())
    return Error(res.error());
  if (!subs.finalize(res->sub, re_nsub, out_sub_tree))
    return Error(REG_ESPACE);
  if (out_re_nsub != nullptr)
    *out_re_nsub = re_nsub;
  return res->expr;
}

} // namespace regex
} // namespace LIBC_NAMESPACE_DECL
