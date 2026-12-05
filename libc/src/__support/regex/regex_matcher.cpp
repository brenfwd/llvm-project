//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Brzozowski derivative evaluation and regular expression matching
/// implementation.
///
//===----------------------------------------------------------------------===//

#include "src/__support/regex/regex_matcher.h"

#include "hdr/regex_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/types/size_t.h"
#include "src/__support/CPP/algorithm.h"
#include "src/__support/CPP/span.h"
#include "src/__support/CPP/string_view.h"
#include "src/__support/CPP/type_traits.h"
#include "src/__support/CPP/unique_ptr.h"
#include "src/__support/checked_ptr.h"
#include "src/__support/error_or.h"
#include "src/__support/libc_assert.h"
#include "src/__support/macros/config.h"
#include "src/__support/macros/optimization.h"
#include "src/__support/regex/regex_ast.h"
#include "src/__support/regex/regex_expr_pool.h"

namespace LIBC_NAMESPACE_DECL {
namespace regex {

// Computes the active AnchorKind bitmask at fencepost position pos in input.
static uint8_t ctx_at(cpp::string_view input, size_t pos, int cflags,
                      int eflags) {
  LIBC_ASSERT(pos <= input.size());
  uint8_t ctx = 0;
  if ((pos == 0 && !(eflags & REG_NOTBOL)) ||
      (pos > 0 && (cflags & REG_NEWLINE) && input[pos - 1] == '\n'))
    ctx |= ANCHOR_BOL;
  if ((pos == input.size() && !(eflags & REG_NOTEOL)) ||
      (pos < input.size() && (cflags & REG_NEWLINE) && input[pos] == '\n'))
    ctx |= ANCHOR_EOL;
  return ctx;
}

namespace {

// One parent node whose derivative is still being computed.
// d_left is INVALID_EXPR_ID while the node's first child (left or body) is
// being walked.  When a Concat or Alt finishes its left child and must walk its
// right child next, d_left saves the left-hand term until the right child's
// result arrives and the two are joined with make_alt.
// The default constructor is trivial so make_unique_for_overwrite does not zero
// the heap array.
struct DerivFrame {
  ExprId id;
  ExprId d_left;

  DerivFrame() = default;
  constexpr explicit DerivFrame(ExprId expr_id)
      : id(expr_id), d_left(INVALID_EXPR_ID) {
    LIBC_ASSERT(expr_id != INVALID_EXPR_ID);
  }
};
static_assert(sizeof(DerivFrame) == 8);
static_assert(cpp::is_trivially_constructible<DerivFrame>::value);

// Stack of DerivFrames for derivative_impl().  The first INLINE_CAP frames live
// inside the object; deeper walks move to a heap array that doubles in size.
// BlockStore is not used because its pop_back() frees a block each time depth
// drops back across a block boundary, and a tree walk crosses that boundary
// repeatedly.  match() uses one DerivStack for every input byte, so a heap
// array allocated for one byte is reused for the rest.
class DerivStack {
  // 8 frames (64 bytes) keep match()'s own stack frame under 256 bytes.
  static constexpr size_t INLINE_CAP = 8;
  static constexpr size_t GROWTH_FACTOR = 2;
  static_assert(ExprPool::MAX_NODE_LIMIT <= (~size_t(0)) / GROWTH_FACTOR);

  DerivFrame inline_buf[INLINE_CAP];
  cpp::unique_ptr<DerivFrame[]> heap;
  size_t len = 0;
  size_t cap = INLINE_CAP;

  DerivFrame *data() { return heap ? heap.get() : inline_buf; }

  // Moves the frames to a heap array twice the size.  Because every pushed
  // frame has a smaller ExprId than its parent, the stack never needs more than
  // ExprPool::MAX_NODE_LIMIT frames.
  [[nodiscard]] bool grow() {
    LIBC_ASSERT(len == cap && cap < ExprPool::MAX_NODE_LIMIT);
    const size_t new_cap =
        cpp::min(cap * GROWTH_FACTOR, ExprPool::MAX_NODE_LIMIT);
    auto next = make_unique_for_overwrite<DerivFrame[]>(new_cap);
    if (!next)
      return false;
    const DerivFrame *src = data();
    for (size_t i = 0; i < len; ++i)
      next[i] = src[i];
    heap = next.take_unique();
    cap = new_cap;
    return true;
  }

public:
  DerivStack() = default;
  // The implicit move operations would move heap while copying len and cap,
  // leaving the source stack in an inconsistent state.
  DerivStack(DerivStack &&) = delete;
  DerivStack &operator=(DerivStack &&) = delete;

  bool empty() const { return len == 0; }
  void clear() { len = 0; }

  DerivFrame &top() {
    LIBC_ASSERT(len > 0);
    return data()[len - 1];
  }

  void pop() {
    LIBC_ASSERT(len > 0);
    --len;
  }

  [[nodiscard]] bool push(DerivFrame frame) {
    if (LIBC_UNLIKELY(len == cap) && !grow())
      return false;
    LIBC_ASSERT(len < cap);
    data()[len] = frame;
    ++len;
    return true;
  }
};

} // namespace

// Computes D_c(root) iteratively in post-order.  stack is passed in so callers
// looping over input bytes can reuse one heap buffer across steps instead of
// reallocating on every byte.
static ErrorOr<ExprId> derivative_impl(ExprId root, char c, ExprPool &pool,
                                       uint8_t ctx_before, DerivStack &stack) {
  if (!pool.is_valid_input(root))
    return Error(REG_BADPAT);

  // Reset len without freeing stack's heap buffer, discarding any frames left
  // by an earlier failed call.
  stack.clear();
  ExprId cur = root;
  ExprId res = INVALID_EXPR_ID;
  do {
    // Walk down first children until we reach a leaf.
    while (res == INVALID_EXPR_ID) {
      const Expr e = pool.get(cur);
      ExprId next_child = INVALID_EXPR_ID;
      // ExprPool interns children before their parent, so ids shrink on the way
      // down: the walk always reaches a leaf, and the stack never holds more
      // frames than the pool has nodes.
      switch (e.kind) {
      case ExprKind::EmptySet:
      case ExprKind::EmptyStr:
      case ExprKind::Anchor:
        res = EMPTY_SET_ID;
        break;
      case ExprKind::Literal:
        res = (c == e.ch) ? EMPTY_STR_ID : EMPTY_SET_ID;
        break;
      case ExprKind::ByteSet:
        res = pool.get_byte_set(e.byte_set_id).test(static_cast<uint8_t>(c))
                  ? EMPTY_STR_ID
                  : EMPTY_SET_ID;
        break;
      case ExprKind::Concat:
      case ExprKind::Alt:
        LIBC_ASSERT(e.bin.left < cur && e.bin.right < cur);
        next_child = e.bin.left;
        break;
      case ExprKind::Star:
        LIBC_ASSERT(e.body < cur);
        next_child = e.body;
        break;
      case ExprKind::Repeat:
        LIBC_ASSERT(e.rep.body < cur);
        next_child = e.rep.body;
        break;
      }
      if (next_child != INVALID_EXPR_ID) {
        if (!stack.push(DerivFrame(cur)))
          return Error(REG_ESPACE);
        cur = next_child;
      }
    }

    // Combine child results back up the stack until a parent needs its right
    // child walked (res is reset to INVALID_EXPR_ID) or the stack empties.
    while (!stack.empty() && res != INVALID_EXPR_ID) {
      DerivFrame &frame = stack.top();
      if (frame.d_left != INVALID_EXPR_ID) {
        // Both children of a binary Concat or Alt finished; union their terms.
        LIBC_ASSERT(pool.get(frame.id).kind == ExprKind::Concat ||
                    pool.get(frame.id).kind == ExprKind::Alt);
        ErrorOr<ExprId> combined = pool.make_alt(frame.d_left, res);
        if (!combined.has_value())
          return combined;
        res = *combined;
      } else {
        // First child finished; either combine now or save the left term and
        // walk the right child.
        const Expr pe = pool.get(frame.id);
        switch (pe.kind) {
        case ExprKind::Concat: {
          // Product Rule:
          // D_c(L . R) = (D_c(L) . R) | (nullable(L, ctx_before) ? D_c(R) : Ø)
          ErrorOr<ExprId> lhs = pool.make_concat(res, pe.bin.right);
          if (!lhs.has_value())
            return lhs;
          if (nullable(pe.bin.left, ctx_before, pool)) {
            LIBC_ASSERT(*lhs != INVALID_EXPR_ID);
            frame.d_left = *lhs;
            cur = pe.bin.right;
            res = INVALID_EXPR_ID;
            continue;
          }
          res = *lhs;
          break;
        }
        case ExprKind::Alt:
          // Sum Rule: D_c(L | R) = D_c(L) | D_c(R)
          frame.d_left = res;
          cur = pe.bin.right;
          res = INVALID_EXPR_ID;
          continue;
        case ExprKind::Star: {
          // Kleene Rule: D_c(R*) = D_c(R) . R*
          ErrorOr<ExprId> combined = pool.make_concat(res, frame.id);
          if (!combined.has_value())
            return combined;
          res = *combined;
          break;
        }
        case ExprKind::Repeat: {
          // Bounded Repetition Rule:
          // D_c(R{m,n}) = D_c(R) . R{nullable(R, ctx_before) ? 0 : max(0,m-1),
          //                          n-1}.
          // When R is nullable at ctx_before (e.g. via '^'), up to m - 1
          // leading copies may match empty before the copy consuming c.
          LIBC_ASSERT(pe.rep.max >= 1 && pe.rep.min <= pe.rep.max);
          if (res != EMPTY_SET_ID) {
            uint16_t next_min =
                (pe.rep.min > 1 && !nullable(pe.rep.body, ctx_before, pool))
                    ? static_cast<uint16_t>(pe.rep.min - 1)
                    : static_cast<uint16_t>(0);
            uint16_t next_max = (pe.rep.max == REPEAT_INF)
                                    ? REPEAT_INF
                                    : static_cast<uint16_t>(pe.rep.max - 1);
            ErrorOr<ExprId> tail =
                pool.make_repeat(pe.rep.body, next_min, next_max);
            if (!tail.has_value())
              return tail;
            ErrorOr<ExprId> combined = pool.make_concat(res, *tail);
            if (!combined.has_value())
              return combined;
            res = *combined;
          }
          break;
        }
        case ExprKind::EmptySet:
        case ExprKind::EmptyStr:
        case ExprKind::Literal:
        case ExprKind::Anchor:
        case ExprKind::ByteSet:
          LIBC_ASSERT(false);
          __builtin_unreachable();
        }
      }
      stack.pop();
    }
  } while (res == INVALID_EXPR_ID);
  LIBC_ASSERT(stack.empty() && res != INVALID_EXPR_ID);
  return res;
}

ErrorOr<ExprId> derivative(ExprId id, char c, ExprPool &pool,
                           uint8_t ctx_before) {
  DerivStack stack;
  return derivative_impl(id, c, pool, ctx_before, stack);
}

MatchResult match(ExprPool &pool, const ExprId pattern, cpp::string_view input,
                  int cflags, int eflags) {
  if (!pool.is_valid_input(pattern) || pattern == EMPTY_SET_ID)
    return MatchResult::NoMatch;
  uint8_t ctx = ctx_at(input, 0, cflags, eflags);
  if (nullable(pattern, ctx, pool))
    return MatchResult::Match;

  // Unanchored substring search: at each byte, step active partial matches via
  // derivative_impl() and union with pattern so a new match can begin at the
  // next fencepost (equivalent to matching .* . pattern without constructing a
  // prefix wildcard node).
  // One stack serves every byte, so a heap array allocated for one byte is
  // reused for the rest.
  DerivStack stack;
  ExprId state = pattern;
  for (size_t pos = 0; pos < input.size(); ++pos) {
    ErrorOr<ExprId> d = derivative_impl(state, input[pos], pool, ctx, stack);
    if (!d.has_value()) {
      LIBC_ASSERT(d.error() == REG_ESPACE);
      return MatchResult::OutOfMemory;
    }
    ctx = ctx_at(input, pos + 1, cflags, eflags);
    if (nullable(*d, ctx, pool) || nullable(pattern, ctx, pool))
      return MatchResult::Match;
    ErrorOr<ExprId> next = pool.make_alt(pattern, *d);
    if (!next.has_value()) {
      LIBC_ASSERT(next.error() == REG_ESPACE);
      return MatchResult::OutOfMemory;
    }
    state = *next;
  }

  return MatchResult::NoMatch;
}

static_assert(ExprPool::MAX_NODE_LIMIT < UINT16_MAX,
              "slot_map indices must fit in uint16_t");

namespace {

struct TrackedState {
  ExprId expr;
  size_t pos;
};
static_assert(cpp::is_trivially_constructible<TrackedState>::value);

class TrackedStateList {
  static constexpr size_t INLINE_CAP = 16;
  static constexpr size_t MAX_CAP = ExprPool::MAX_NODE_LIMIT + 1;

  TrackedState inline_buf[INLINE_CAP];
  cpp::unique_ptr<TrackedState[]> heap_buf;
  size_t len = 0;
  size_t cap = INLINE_CAP;

public:
  TrackedStateList() = default;
  TrackedStateList(TrackedStateList &&) = delete;
  TrackedStateList &operator=(TrackedStateList &&) = delete;

  TrackedState *data() { return heap_buf ? heap_buf.get() : inline_buf; }
  const TrackedState *data() const {
    return heap_buf ? heap_buf.get() : inline_buf;
  }
  size_t size() const { return len; }
  bool empty() const { return len == 0; }
  void clear() { len = 0; }

  TrackedState &operator[](size_t i) { return data()[i]; }
  const TrackedState &operator[](size_t i) const { return data()[i]; }

  [[nodiscard]] bool push(TrackedState st) {
    if (LIBC_UNLIKELY(len == cap)) {
      if (cap >= MAX_CAP)
        return false;
      size_t new_cap = cpp::min(cap * 2, MAX_CAP);
      auto next = make_unique_for_overwrite<TrackedState[]>(new_cap);
      if (!next)
        return false;
      const TrackedState *src = data();
      for (size_t i = 0; i < len; ++i)
        next[i] = src[i];
      heap_buf = next.take_unique();
      cap = new_cap;
    }
    data()[len] = st;
    ++len;
    return true;
  }

  void truncate(size_t new_len) {
    LIBC_ASSERT(new_len <= len);
    len = new_len;
  }
};

struct SplitResult {
  bool found = false;
  size_t mid = 0;
};

enum class SubTaskKind : uint8_t {
  Eval,
  RepeatStep,
};

struct SubTask {
  SubTaskKind kind;
  uint32_t node_id;
  size_t p;
  size_t q;
  uint32_t iter;
};
static_assert(cpp::is_trivially_constructible<SubTask>::value);

class SubTaskStack {
  static constexpr size_t INLINE_CAP = 32;
  static constexpr size_t MAX_CAP = 65536;

  SubTask inline_buf[INLINE_CAP];
  cpp::unique_ptr<SubTask[]> heap_buf;
  size_t len = 0;
  size_t cap = INLINE_CAP;

public:
  SubTaskStack() = default;
  SubTaskStack(SubTaskStack &&) = delete;
  SubTaskStack &operator=(SubTaskStack &&) = delete;

  bool empty() const { return len == 0; }

  [[nodiscard]] bool push(SubTask t) {
    if (LIBC_UNLIKELY(len == cap)) {
      if (cap >= MAX_CAP)
        return false;
      size_t new_cap = cpp::min(cap * 2, MAX_CAP);
      auto next = make_unique_for_overwrite<SubTask[]>(new_cap);
      if (!next)
        return false;
      const SubTask *src = heap_buf ? heap_buf.get() : inline_buf;
      for (size_t i = 0; i < len; ++i)
        next[i] = src[i];
      heap_buf = next.take_unique();
      cap = new_cap;
    }
    SubTask *dst = heap_buf ? heap_buf.get() : inline_buf;
    dst[len] = t;
    ++len;
    return true;
  }

  SubTask pop() {
    LIBC_ASSERT(len > 0);
    --len;
    SubTask *src = heap_buf ? heap_buf.get() : inline_buf;
    return src[len];
  }
};

} // namespace

static void clear_slots(uint16_t *slot_map, const TrackedStateList &list) {
  for (size_t i = 0; i < list.size(); ++i)
    slot_map[list[i].expr] = 0;
}

// Stage 1: Finds the POSIX leftmost-longest whole-match span [out_so, out_eo).
// Active derivative states are maintained in strictly increasing start-offset
// order and deduplicated by ExprId in O(1) via slot_map (keeping the earliest
// start offset for each distinct ExprId). Restores every touched slot_map entry
// to 0 on all return paths.
static MatchResult find_leftmost_longest(ExprPool &pool, ExprId pattern,
                                         cpp::string_view input, int cflags,
                                         int eflags, DerivStack &stack,
                                         uint16_t *slot_map, size_t &out_so,
                                         size_t &out_eo) {
  if (!pool.is_valid_input(pattern) || pattern == EMPTY_SET_ID)
    return MatchResult::NoMatch;

  TrackedStateList active;
  TrackedStateList next_active;
  bool has_best = false;
  size_t best_so = 0;
  size_t best_eo = 0;

  for (size_t pos = 0; pos <= input.size(); ++pos) {
    const uint8_t ctx = ctx_at(input, pos, cflags, eflags);

    if (!has_best && slot_map[pattern] == 0) {
      if (!active.push({pattern, pos})) {
        clear_slots(slot_map, active);
        return MatchResult::OutOfMemory;
      }
      slot_map[pattern] = static_cast<uint16_t>(active.size());
    }
    clear_slots(slot_map, active);

    for (size_t i = 0; i < active.size(); ++i) {
      const TrackedState st = active[i];
      if (has_best && st.pos > best_so) {
        active.truncate(i);
        break;
      }
      if (nullable(st.expr, ctx, pool)) {
        if (!has_best || st.pos < best_so ||
            (st.pos == best_so && pos > best_eo)) {
          has_best = true;
          best_so = st.pos;
          best_eo = pos;
        }
        // States in active are sorted by st.pos, so later entries have larger
        // st.pos and cannot beat best_so at or after this fencepost.
        active.truncate(i + 1);
        break;
      }
    }

    if (pos == input.size() || (has_best && active.empty()))
      break;

    next_active.clear();
    const char c = input[pos];
    for (size_t i = 0; i < active.size(); ++i) {
      const TrackedState st = active[i];
      if (has_best && st.pos > best_so)
        break;
      ErrorOr<ExprId> d = derivative_impl(st.expr, c, pool, ctx, stack);
      if (!d.has_value()) {
        clear_slots(slot_map, next_active);
        return MatchResult::OutOfMemory;
      }
      if (*d == EMPTY_SET_ID || slot_map[*d] != 0)
        continue;
      if (!next_active.push({*d, st.pos})) {
        clear_slots(slot_map, next_active);
        return MatchResult::OutOfMemory;
      }
      slot_map[*d] = static_cast<uint16_t>(next_active.size());
    }

    // Copy deduplicated next_active back to active while leaving slot_map set
    // for the pattern-spawn deduplication check at the top of the next step.
    active.clear();
    for (size_t i = 0; i < next_active.size(); ++i) {
      const TrackedState st = next_active[i];
      slot_map[st.expr] = 0;
      if (!active.push(st)) {
        clear_slots(slot_map, active);
        clear_slots(slot_map, next_active);
        return MatchResult::OutOfMemory;
      }
      slot_map[st.expr] = static_cast<uint16_t>(active.size());
    }
  }

  clear_slots(slot_map, active);

  if (!has_best)
    return MatchResult::NoMatch;
  out_so = best_so;
  out_eo = best_eo;
  return MatchResult::Match;
}

static ErrorOr<bool> matches_exact(ExprPool &pool, ExprId expr,
                                   cpp::string_view input, size_t p, size_t q,
                                   int cflags, int eflags, DerivStack &stack) {
  ExprId state = expr;
  for (size_t pos = p; pos < q && state != EMPTY_SET_ID; ++pos) {
    uint8_t ctx = ctx_at(input, pos, cflags, eflags);
    ErrorOr<ExprId> d = derivative_impl(state, input[pos], pool, ctx, stack);
    if (!d.has_value())
      return Error(d.error());
    state = *d;
  }
  if (state == EMPTY_SET_ID)
    return false;
  return nullable(state, ctx_at(input, q, cflags, eflags), pool);
}

static bool insert_or_maximize(uint16_t *slot_map, TrackedStateList &list,
                               ExprId id, size_t mid) {
  uint16_t slot = slot_map[id];
  if (slot == 0) {
    if (!list.push({id, mid}))
      return false;
    slot_map[id] = static_cast<uint16_t>(list.size());
  } else if (mid > list[slot - 1].pos) {
    list[slot - 1].pos = mid;
  }
  return true;
}

// Finds the largest split point mid in [p, q] (or (p, q] when
// !allow_empty_left) such that left_expr matches [p, mid] and right_expr
// matches [mid, q]. Restores every touched slot_map entry to 0 on all return
// paths.
static ErrorOr<SplitResult>
find_max_split(ExprPool &pool, ExprId left_expr, ExprId right_expr,
               cpp::string_view input, size_t p, size_t q, int cflags,
               int eflags, bool allow_empty_left, DerivStack &stack,
               uint16_t *slot_map) {
  TrackedStateList right_active;
  TrackedStateList next_right;
  ExprId left_state = left_expr;

  for (size_t pos = p; pos <= q; ++pos) {
    const uint8_t ctx = ctx_at(input, pos, cflags, eflags);
    if (left_state != EMPTY_SET_ID && (allow_empty_left || pos > p) &&
        nullable(left_state, ctx, pool) && right_expr != EMPTY_SET_ID) {
      if (!insert_or_maximize(slot_map, right_active, right_expr, pos)) {
        clear_slots(slot_map, right_active);
        return Error(REG_ESPACE);
      }
    }
    if (pos == q || (left_state == EMPTY_SET_ID && right_active.empty()))
      break;

    clear_slots(slot_map, right_active);

    const char c = input[pos];
    if (left_state != EMPTY_SET_ID) {
      ErrorOr<ExprId> dl = derivative_impl(left_state, c, pool, ctx, stack);
      if (!dl.has_value())
        return Error(dl.error());
      left_state = *dl;
    }

    next_right.clear();
    for (size_t i = 0; i < right_active.size(); ++i) {
      const TrackedState st = right_active[i];
      ErrorOr<ExprId> dr = derivative_impl(st.expr, c, pool, ctx, stack);
      if (!dr.has_value()) {
        clear_slots(slot_map, next_right);
        return Error(dr.error());
      }
      if (*dr == EMPTY_SET_ID)
        continue;
      if (!insert_or_maximize(slot_map, next_right, *dr, st.pos)) {
        clear_slots(slot_map, next_right);
        return Error(REG_ESPACE);
      }
    }

    right_active.clear();
    for (size_t i = 0; i < next_right.size(); ++i) {
      const TrackedState st = next_right[i];
      slot_map[st.expr] = 0;
      if (!right_active.push(st)) {
        clear_slots(slot_map, right_active);
        clear_slots(slot_map, next_right);
        return Error(REG_ESPACE);
      }
      slot_map[st.expr] = static_cast<uint16_t>(right_active.size());
    }
  }

  const uint8_t ctx_q = ctx_at(input, q, cflags, eflags);
  SplitResult best{};
  for (size_t i = 0; i < right_active.size(); ++i) {
    const TrackedState st = right_active[i];
    slot_map[st.expr] = 0;
    if (nullable(st.expr, ctx_q, pool) && (!best.found || st.pos > best.mid)) {
      best.found = true;
      best.mid = st.pos;
    }
  }
  return best;
}

// Constructs a zero-width expression matching the empty string under the exact
// 4-bit anchor truth table nmask (one of the 6 monotone functions on BOL/EOL).
static ErrorOr<ExprId> make_eps(uint8_t nmask, ExprPool &pool) {
  constexpr uint8_t NULLABLE_BOL = Expr::make_anchor(ANCHOR_BOL).nullable_mask;
  constexpr uint8_t NULLABLE_EOL = Expr::make_anchor(ANCHOR_EOL).nullable_mask;
  constexpr uint8_t NULLABLE_BOTH =
      Expr::make_anchor(ANCHOR_BOL | ANCHOR_EOL).nullable_mask;
  constexpr uint8_t NULLABLE_EITHER = NULLABLE_BOL | NULLABLE_EOL;
  switch (nmask & NULLABLE_ALWAYS) {
  case NULLABLE_NEVER:
    return pool.empty_set();
  case NULLABLE_ALWAYS:
    return pool.empty_str();
  case NULLABLE_BOL:
    return pool.make_anchor(ANCHOR_BOL);
  case NULLABLE_EOL:
    return pool.make_anchor(ANCHOR_EOL);
  case NULLABLE_BOTH:
    return pool.make_anchor(ANCHOR_BOL | ANCHOR_EOL);
  case NULLABLE_EITHER: {
    ErrorOr<ExprId> bol = pool.make_anchor(ANCHOR_BOL);
    if (!bol.has_value())
      return bol;
    ErrorOr<ExprId> eol = pool.make_anchor(ANCHOR_EOL);
    if (!eol.has_value())
      return eol;
    return pool.make_alt(*bol, *eol);
  }
  default:
    LIBC_ASSERT(false);
    return pool.empty_set();
  }
}

// Iteratively constructs an expression matching non-empty strings in L(root)
// while preserving anchor assertions, memoizing shared DAG nodes in slot_map.
static ErrorOr<ExprId> make_nonempty_impl(ExprId root, ExprPool &pool,
                                          DerivStack &stack, uint16_t *slot_map,
                                          TrackedStateList &memo_list) {
  stack.clear();
  ExprId cur = root;
  ExprId res = INVALID_EXPR_ID;
  do {
    while (res == INVALID_EXPR_ID) {
      if (slot_map[cur] != 0) {
        res = slot_map[cur];
        break;
      }
      const Expr e = pool.get(cur);
      if (e.nullable_mask == NULLABLE_NEVER) {
        res = cur;
        break;
      }
      ExprId next_child = INVALID_EXPR_ID;
      switch (e.kind) {
      case ExprKind::EmptySet:
      case ExprKind::EmptyStr:
      case ExprKind::Anchor:
        res = EMPTY_SET_ID;
        break;
      case ExprKind::Literal:
      case ExprKind::ByteSet:
        res = cur;
        break;
      case ExprKind::Concat:
      case ExprKind::Alt:
        LIBC_ASSERT(e.bin.left < cur && e.bin.right < cur);
        next_child = e.bin.left;
        break;
      case ExprKind::Star:
        LIBC_ASSERT(e.body < cur);
        next_child = e.body;
        break;
      case ExprKind::Repeat:
        if (e.rep.max == 0) {
          res = EMPTY_SET_ID;
          break;
        }
        LIBC_ASSERT(e.rep.body < cur);
        next_child = e.rep.body;
        break;
      }
      if (next_child != INVALID_EXPR_ID) {
        if (!stack.push(DerivFrame(cur)))
          return Error(REG_ESPACE);
        cur = next_child;
      }
    }

    while (!stack.empty() && res != INVALID_EXPR_ID) {
      DerivFrame &frame = stack.top();
      const Expr pe = pool.get(frame.id);
      if (frame.d_left != INVALID_EXPR_ID) {
        if (pe.kind == ExprKind::Alt) {
          ErrorOr<ExprId> combined = pool.make_alt(frame.d_left, res);
          if (!combined.has_value())
            return combined;
          res = *combined;
        } else {
          LIBC_ASSERT(pe.kind == ExprKind::Concat);
          ErrorOr<ExprId> t1 = pool.make_concat(frame.d_left, pe.bin.right);
          if (!t1.has_value())
            return t1;
          ErrorOr<ExprId> eps_l =
              make_eps(pool.get(pe.bin.left).nullable_mask, pool);
          if (!eps_l.has_value())
            return eps_l;
          ErrorOr<ExprId> t2 = pool.make_concat(*eps_l, res);
          if (!t2.has_value())
            return t2;
          ErrorOr<ExprId> combined = pool.make_alt(*t1, *t2);
          if (!combined.has_value())
            return combined;
          res = *combined;
        }
      } else {
        switch (pe.kind) {
        case ExprKind::Concat:
        case ExprKind::Alt:
          frame.d_left = res;
          cur = pe.bin.right;
          res = INVALID_EXPR_ID;
          continue;
        case ExprKind::Star: {
          ErrorOr<ExprId> combined = pool.make_concat(res, frame.id);
          if (!combined.has_value())
            return combined;
          res = *combined;
          break;
        }
        case ExprKind::Repeat: {
          if (pe.rep.max > 1) {
            uint16_t t_min =
                (pe.rep.min > 1) ? static_cast<uint16_t>(pe.rep.min - 1) : 0;
            uint16_t t_max = (pe.rep.max == REPEAT_INF)
                                 ? REPEAT_INF
                                 : static_cast<uint16_t>(pe.rep.max - 1);
            ErrorOr<ExprId> tail1 = pool.make_repeat(pe.rep.body, t_min, t_max);
            if (!tail1.has_value())
              return tail1;
            ErrorOr<ExprId> combined = pool.make_concat(res, *tail1);
            if (!combined.has_value())
              return combined;
            if (pe.rep.min >= 2) {
              ErrorOr<ExprId> eps_b =
                  make_eps(pool.get(pe.rep.body).nullable_mask, pool);
              if (!eps_b.has_value())
                return eps_b;
              uint16_t t2_max = (pe.rep.max == REPEAT_INF)
                                    ? REPEAT_INF
                                    : static_cast<uint16_t>(pe.rep.max - 2);
              ErrorOr<ExprId> tail2 = pool.make_repeat(pe.rep.body, 0, t2_max);
              if (!tail2.has_value())
                return tail2;
              ErrorOr<ExprId> nb_tail2 = pool.make_concat(res, *tail2);
              if (!nb_tail2.has_value())
                return nb_tail2;
              ErrorOr<ExprId> t2 = pool.make_concat(*eps_b, *nb_tail2);
              if (!t2.has_value())
                return t2;
              combined = pool.make_alt(*combined, *t2);
              if (!combined.has_value())
                return combined;
            }
            res = *combined;
          }
          break;
        }
        case ExprKind::EmptySet:
        case ExprKind::EmptyStr:
        case ExprKind::Literal:
        case ExprKind::Anchor:
        case ExprKind::ByteSet:
          LIBC_ASSERT(false);
          __builtin_unreachable();
        }
      }
      if (slot_map[frame.id] == 0) {
        if (!memo_list.push({frame.id, 0}))
          return Error(REG_ESPACE);
        slot_map[frame.id] = static_cast<uint16_t>(res);
      }
      stack.pop();
    }
  } while (res == INVALID_EXPR_ID);
  return res;
}

static ErrorOr<ExprId> make_nonempty(ExprId root, ExprPool &pool,
                                     DerivStack &stack, uint16_t *slot_map) {
  if (pool.get(root).nullable_mask == NULLABLE_NEVER)
    return root;
  TrackedStateList memo_list;
  ErrorOr<ExprId> res =
      make_nonempty_impl(root, pool, stack, slot_map, memo_list);
  clear_slots(slot_map, memo_list);
  return res;
}

// Stage 2: Iteratively resolves POSIX leftmost-longest parenthesized
// subexpression spans within the known whole-match interval [best_so, best_eo).
static MatchResult solve_submatches(RegexInternal &internal,
                                    cpp::string_view input, size_t best_so,
                                    size_t best_eo, int eflags,
                                    DerivStack &stack, uint16_t *slot_map,
                                    cpp::span<MatchSpan> out_spans) {
  const SubNodeTree &tree = internal.sub_tree;
  if (tree.count == 0 || out_spans.size() <= 1)
    return MatchResult::Match;

  const SubNode *nodes = tree.nodes.get();
  SubTaskStack tasks;
  if (!tasks.push({SubTaskKind::Eval, tree.root, best_so, best_eo, 0}))
    return MatchResult::OutOfMemory;

  while (!tasks.empty()) {
    const SubTask t = tasks.pop();
    const SubNode &n = nodes[t.node_id];
    if (!n.has_groups() || n.group_begin >= out_spans.size())
      continue;

    if (t.kind == SubTaskKind::RepeatStep) {
      const SubNode &child = nodes[n.first];
      if (t.p == t.q) {
        const uint8_t ctx_p = ctx_at(input, t.p, internal.cflags, eflags);
        if (n.rep_max > 0 && nullable(child.expr, ctx_p, internal.pool)) {
          if (!tasks.push({SubTaskKind::Eval, n.first, t.p, t.q, 0}))
            return MatchResult::OutOfMemory;
        }
        continue;
      }

      ExprId ne_body = child.expr;
      if (n.rep_min >= 2 &&
          internal.pool.get(child.expr).nullable_mask != NULLABLE_NEVER) {
        ErrorOr<ExprId> ne =
            make_nonempty(child.expr, internal.pool, stack, slot_map);
        if (!ne.has_value())
          return MatchResult::OutOfMemory;
        ne_body = *ne;
      }

      const uint8_t ctx_q = ctx_at(input, t.q, internal.cflags, eflags);
      const bool child_nullable_at_q =
          nullable(child.expr, ctx_q, internal.pool);
      size_t cur_p = t.p;
      uint32_t iter = t.iter;
      bool has_last = false;
      size_t last_p = 0;
      size_t last_mid = 0;

      while (n.rep_max == REPEAT_INF || iter < n.rep_max) {
        if (cur_p == t.q) {
          if (iter < n.rep_min) {
            if (child.kind == SubNodeKind::Group) {
              has_last = true;
              last_p = t.q;
              last_mid = t.q;
            } else if (!tasks.push({SubTaskKind::Eval, n.first, t.q, t.q, 0})) {
              return MatchResult::OutOfMemory;
            }
          }
          break;
        }

        const uint16_t rem_min =
            (n.rep_min > iter + 1) ? static_cast<uint16_t>(n.rep_min - iter - 1)
                                   : 0;
        const uint16_t rem_max =
            (n.rep_max == REPEAT_INF)
                ? REPEAT_INF
                : static_cast<uint16_t>(n.rep_max - iter - 1);

        // Collect non-empty candidate endpoints for one iteration of child.expr
        // so unambiguous repetitions (such as (a)+) and full-span matches
        // (such as (a*)*) resolve in O(n) without rescanning [cur_p, q].
        const uint8_t ctx_cur = ctx_at(input, cur_p, internal.cflags, eflags);
        const bool null_at_cur = nullable(child.expr, ctx_cur, internal.pool);
        ExprId probe = child.expr;
        size_t cand_count = 0;
        size_t last_cand = cur_p;
        for (size_t pos = cur_p; pos <= t.q && probe != EMPTY_SET_ID; ++pos) {
          const uint8_t ctx = ctx_at(input, pos, internal.cflags, eflags);
          if (pos > cur_p && nullable(probe, ctx, internal.pool)) {
            ++cand_count;
            last_cand = pos;
          }
          if (pos == t.q)
            break;
          ErrorOr<ExprId> d =
              derivative_impl(probe, input[pos], internal.pool, ctx, stack);
          if (!d.has_value())
            return MatchResult::OutOfMemory;
          probe = *d;
        }

        bool found = false;
        size_t mid = cur_p;
        if (rem_min == 0) {
          if (cand_count == 0)
            break;
          if (last_cand == t.q) {
            found = true;
            mid = t.q;
          } else if (cand_count == 1 && rem_max > 0) {
            found = true;
            mid = last_cand;
          } else {
            ErrorOr<ExprId> rem_expr =
                internal.pool.make_repeat(child.expr, 0, rem_max);
            if (!rem_expr.has_value())
              return MatchResult::OutOfMemory;
            ErrorOr<SplitResult> sp =
                find_max_split(internal.pool, child.expr, *rem_expr, input,
                               cur_p, t.q, internal.cflags, eflags,
                               /*allow_empty_left=*/false, stack, slot_map);
            if (!sp.has_value())
              return MatchResult::OutOfMemory;
            found = sp->found;
            mid = sp->mid;
          }
        } else if (!null_at_cur && cand_count == 1) {
          found = true;
          mid = last_cand;
        } else {
          // Per POSIX XBD 9.4.6, prefer splits that satisfy the remaining
          // mandatory occurrences without null matches, minimizing null
          // iterations only when fewer than rem_min + 1 non-empty matches fit.
          if (cand_count > 0 && ne_body != EMPTY_SET_ID &&
              t.q - cur_p >= static_cast<size_t>(rem_min) + 1) {
            ErrorOr<ExprId> ne_rem =
                internal.pool.make_repeat(ne_body, rem_min, rem_max);
            if (!ne_rem.has_value())
              return MatchResult::OutOfMemory;
            ErrorOr<SplitResult> sp =
                find_max_split(internal.pool, child.expr, *ne_rem, input, cur_p,
                               t.q, internal.cflags, eflags,
                               /*allow_empty_left=*/false, stack, slot_map);
            if (!sp.has_value())
              return MatchResult::OutOfMemory;
            found = sp->found;
            mid = sp->mid;
          }
          if (!found && cand_count > 0 && ne_body != EMPTY_SET_ID &&
              child_nullable_at_q && t.q - cur_p > 1) {
            const uint16_t max_k = static_cast<uint16_t>(
                cpp::min<size_t>(rem_min - 1, t.q - cur_p - 1));
            for (uint16_t k_ne = max_k; k_ne >= 1 && !found; --k_ne) {
              const uint16_t rmax_k =
                  (rem_max == REPEAT_INF)
                      ? REPEAT_INF
                      : static_cast<uint16_t>(rem_max - (rem_min - k_ne));
              ErrorOr<ExprId> ne_rem =
                  internal.pool.make_repeat(ne_body, k_ne, rmax_k);
              if (!ne_rem.has_value())
                return MatchResult::OutOfMemory;
              ErrorOr<SplitResult> sp =
                  find_max_split(internal.pool, child.expr, *ne_rem, input,
                                 cur_p, t.q, internal.cflags, eflags,
                                 /*allow_empty_left=*/false, stack, slot_map);
              if (!sp.has_value())
                return MatchResult::OutOfMemory;
              found = sp->found;
              mid = sp->mid;
            }
          }
          if (!found) {
            ErrorOr<ExprId> rem_expr =
                internal.pool.make_repeat(child.expr, rem_min, rem_max);
            if (!rem_expr.has_value())
              return MatchResult::OutOfMemory;
            ErrorOr<SplitResult> sp =
                find_max_split(internal.pool, child.expr, *rem_expr, input,
                               cur_p, t.q, internal.cflags, eflags,
                               /*allow_empty_left=*/true, stack, slot_map);
            if (!sp.has_value())
              return MatchResult::OutOfMemory;
            found = sp->found;
            mid = sp->mid;
          }
        }
        if (!found)
          break;

        if (child.kind == SubNodeKind::Group) {
          // Evaluating a Group clears [group_begin, group_end), so only the
          // final matched iteration is observable in out_spans.
          has_last = true;
          last_p = cur_p;
          last_mid = mid;
          cur_p = mid;
          ++iter;
          continue;
        }

        if (!tasks.push(
                {SubTaskKind::RepeatStep, t.node_id, mid, t.q, iter + 1}))
          return MatchResult::OutOfMemory;
        if (!tasks.push({SubTaskKind::Eval, n.first, cur_p, mid, 0}))
          return MatchResult::OutOfMemory;
        break;
      }

      if (has_last) {
        if (!tasks.push({SubTaskKind::Eval, n.first, last_p, last_mid, 0}))
          return MatchResult::OutOfMemory;
      }
      continue;
    }

    switch (n.kind) {
    case SubNodeKind::Leaf:
      break;
    case SubNodeKind::Group: {
      const size_t clear_lim = cpp::min<size_t>(n.group_end, out_spans.size());
      for (size_t g = n.group_begin; g < clear_lim; ++g)
        out_spans[g] = MatchSpan{};
      if (n.second < out_spans.size())
        out_spans[n.second] = MatchSpan{t.p, t.q, true};
      if (!tasks.push({SubTaskKind::Eval, n.first, t.p, t.q, 0}))
        return MatchResult::OutOfMemory;
      break;
    }
    case SubNodeKind::Concat: {
      const SubNode &ln = nodes[n.first];
      const SubNode &rn = nodes[n.second];
      ErrorOr<SplitResult> sp = find_max_split(
          internal.pool, ln.expr, rn.expr, input, t.p, t.q, internal.cflags,
          eflags, /*allow_empty_left=*/true, stack, slot_map);
      if (!sp.has_value())
        return MatchResult::OutOfMemory;
      LIBC_ASSERT(sp->found);
      if (!sp->found)
        break;
      if (!tasks.push({SubTaskKind::Eval, n.second, sp->mid, t.q, 0}))
        return MatchResult::OutOfMemory;
      if (!tasks.push({SubTaskKind::Eval, n.first, t.p, sp->mid, 0}))
        return MatchResult::OutOfMemory;
      break;
    }
    case SubNodeKind::Alt: {
      const SubNode &ln = nodes[n.first];
      ErrorOr<bool> l_ok = matches_exact(internal.pool, ln.expr, input, t.p,
                                         t.q, internal.cflags, eflags, stack);
      if (!l_ok.has_value())
        return MatchResult::OutOfMemory;
      const uint32_t chosen = *l_ok ? n.first : n.second;
      if (!tasks.push({SubTaskKind::Eval, chosen, t.p, t.q, 0}))
        return MatchResult::OutOfMemory;
      break;
    }
    case SubNodeKind::Repeat:
      if (!tasks.push({SubTaskKind::RepeatStep, t.node_id, t.p, t.q, 0}))
        return MatchResult::OutOfMemory;
      break;
    }
  }

  return MatchResult::Match;
}

static void init_spans(cpp::span<MatchSpan> out_spans, size_t best_so,
                       size_t best_eo) {
  for (MatchSpan &sp : out_spans)
    sp = MatchSpan{};
  out_spans[0] = MatchSpan{best_so, best_eo, true};
}

MatchResult match(RegexInternal &internal, cpp::string_view input, int eflags,
                  cpp::span<MatchSpan> out_spans,
                  cpp::span<uint16_t> slot_map_buf) {
  constexpr size_t MIN_EVICT_WATERMARK = ExprPool::MAX_NODE_LIMIT / 2;
  constexpr size_t TRANSIENT_HEADROOM = 1024;
  const ExprId keep = internal.compiled_node_count;
  const size_t watermark = cpp::max<size_t>(
      MIN_EVICT_WATERMARK, static_cast<size_t>(keep) + TRANSIENT_HEADROOM);
  bool had_transient = keep >= EMPTY_STR_ID && internal.pool.size() > keep;
  if (had_transient && internal.pool.size() > watermark) {
    internal.pool.reset_transient_nodes(keep);
    had_transient = false;
  }

  if (out_spans.empty() || (internal.cflags & REG_NOSUB)) {
    MatchResult res =
        match(internal.pool, internal.root, input, internal.cflags, eflags);
    if (res == MatchResult::OutOfMemory && had_transient) {
      internal.pool.reset_transient_nodes(keep);
      res = match(internal.pool, internal.root, input, internal.cflags, eflags);
    }
    return res;
  }

  cpp::unique_ptr<uint16_t[]> owned_slot_map;
  uint16_t *slot_map = nullptr;
  if (slot_map_buf.size() > ExprPool::MAX_NODE_LIMIT) {
    slot_map = slot_map_buf.data();
  } else {
    auto alloc = make_unique<uint16_t[]>(ExprPool::MAX_NODE_LIMIT + 1);
    if (!alloc)
      return MatchResult::OutOfMemory;
    owned_slot_map = alloc.take_unique();
    slot_map = owned_slot_map.get();
  }

  DerivStack stack;
  size_t best_so = 0;
  size_t best_eo = 0;
  MatchResult res = find_leftmost_longest(internal.pool, internal.root, input,
                                          internal.cflags, eflags, stack,
                                          slot_map, best_so, best_eo);
  if (res == MatchResult::OutOfMemory && had_transient) {
    internal.pool.reset_transient_nodes(keep);
    res = find_leftmost_longest(internal.pool, internal.root, input,
                                internal.cflags, eflags, stack, slot_map,
                                best_so, best_eo);
  }
  if (res != MatchResult::Match)
    return res;

  init_spans(out_spans, best_so, best_eo);

  if (out_spans.size() > 1 && internal.re_nsub > 0) {
    const bool had_transient_before_sub =
        keep >= EMPTY_STR_ID && internal.pool.size() > keep;
    res = solve_submatches(internal, input, best_so, best_eo, eflags, stack,
                           slot_map, out_spans);
    if (res == MatchResult::OutOfMemory && had_transient_before_sub) {
      internal.pool.reset_transient_nodes(keep);
      init_spans(out_spans, best_so, best_eo);
      res = solve_submatches(internal, input, best_so, best_eo, eflags, stack,
                             slot_map, out_spans);
    }
    return res;
  }
  return MatchResult::Match;
}

} // namespace regex
} // namespace LIBC_NAMESPACE_DECL
