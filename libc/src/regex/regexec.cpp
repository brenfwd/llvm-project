//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Implementation of regexec.
///
//===----------------------------------------------------------------------===//

#include "src/regex/regexec.h"

#include "hdr/regex_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/types/regex_t.h"
#include "hdr/types/regmatch_t.h"
#include "hdr/types/regoff_t.h"
#include "hdr/types/size_t.h"
#include "src/__support/CPP/algorithm.h"
#include "src/__support/CPP/array.h"
#include "src/__support/CPP/limits.h"
#include "src/__support/CPP/mutex.h"
#include "src/__support/CPP/span.h"
#include "src/__support/CPP/string_view.h"
#include "src/__support/CPP/unique_ptr.h"
#include "src/__support/checked_ptr.h"
#include "src/__support/common.h"
#include "src/__support/libc_assert.h"
#include "src/__support/macros/config.h"
#include "src/__support/macros/null_check.h"
#include "src/__support/regex/regex_expr_pool.h"
#include "src/__support/regex/regex_internal.h"
#include "src/__support/regex/regex_matcher.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, regexec,
                   (const regex_t *__restrict preg,
                    const char *__restrict string, size_t nmatch,
                    regmatch_t *__restrict pmatch, int eflags)) {
  LIBC_CRASH_ON_NULLPTR(preg);
  LIBC_CRASH_ON_NULLPTR(string);

  if ((eflags & ~(REG_NOTBOL | REG_NOTEOL)) != 0)
    return REG_BADPAT;

  // Guard against a null internal pointer (e.g. called after regfree).
  auto *internal = static_cast<regex::RegexInternal *>(preg->__internal);
  if (!internal)
    return REG_NOMATCH;

  const bool want_pmatch = nmatch > 0 && !(internal->cflags & REG_NOSUB);
  if (want_pmatch)
    LIBC_CRASH_ON_NULLPTR(pmatch);

  const cpp::string_view input(string);
  if (want_pmatch &&
      input.size() > static_cast<size_t>(cpp::numeric_limits<regoff_t>::max()))
    return REG_ESPACE;

  static constexpr size_t INLINE_SPANS = 16;
  cpp::array<regex::MatchSpan, INLINE_SPANS> inline_spans{};
  cpp::unique_ptr<regex::MatchSpan[]> heap_spans;
  cpp::span<regex::MatchSpan> tracked_spans{};
  cpp::unique_ptr<uint16_t[]> slot_map_storage;
  cpp::span<uint16_t> slot_map_buf{};
  if (want_pmatch) {
    const size_t max_tracked =
        (internal->re_nsub < ~size_t(0)) ? (internal->re_nsub + 1) : nmatch;
    const size_t tracked_count = cpp::min(nmatch, max_tracked);
    if (tracked_count <= INLINE_SPANS) {
      tracked_spans =
          cpp::span<regex::MatchSpan>(inline_spans.data(), tracked_count);
    } else {
      auto alloc = make_unique<regex::MatchSpan[]>(tracked_count);
      if (!alloc)
        return REG_ESPACE;
      heap_spans = alloc.take_unique();
      tracked_spans =
          cpp::span<regex::MatchSpan>(heap_spans.get(), tracked_count);
    }

    // Allocate and zero the deduplication table before taking internal->lock.
    constexpr size_t SLOT_MAP_SIZE = regex::ExprPool::MAX_NODE_LIMIT + 1;
    auto slot_alloc = make_unique<uint16_t[]>(SLOT_MAP_SIZE);
    if (!slot_alloc)
      return REG_ESPACE;
    slot_map_storage = slot_alloc.take_unique();
    slot_map_buf = cpp::span<uint16_t>(slot_map_storage.get(), SLOT_MAP_SIZE);
  }

  // POSIX requires regexec to be thread-safe across concurrent calls sharing a
  // const regex_t*. Serialise access to internal->pool during lazy derivative
  // evaluation, then release the lock before writing caller-owned pmatch.
  regex::MatchResult res = regex::MatchResult::NoMatch;
  {
    cpp::lock_guard guard(internal->lock);
    res = regex::match(*internal, input, eflags, tracked_spans, slot_map_buf);
  }
  switch (res) {
  case regex::MatchResult::Match:
    if (want_pmatch) {
      for (size_t i = 0; i < tracked_spans.size(); ++i) {
        if (tracked_spans[i].matched) {
          pmatch[i].rm_so = static_cast<regoff_t>(tracked_spans[i].so);
          pmatch[i].rm_eo = static_cast<regoff_t>(tracked_spans[i].eo);
        } else {
          pmatch[i].rm_so = -1;
          pmatch[i].rm_eo = -1;
        }
      }
      for (size_t i = tracked_spans.size(); i < nmatch; ++i) {
        pmatch[i].rm_so = -1;
        pmatch[i].rm_eo = -1;
      }
    }
    return 0;
  case regex::MatchResult::NoMatch:
    return REG_NOMATCH;
  case regex::MatchResult::OutOfMemory:
    return REG_ESPACE;
  }
  LIBC_ASSERT(false);
  __builtin_unreachable();
}

} // namespace LIBC_NAMESPACE_DECL
