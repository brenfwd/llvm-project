//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for getcontext returns_twice behavior.
///
//===----------------------------------------------------------------------===//

#include "hdr/stdint_proxy.h"
#include "src/ucontext/getcontext.h"
#include "test/UnitTest/Test.h"

#ifdef LIBC_FULL_BUILD
#include <ucontext.h>
static_assert(__is_same(decltype(&::getcontext),
                        int (*)(ucontext_t *) noexcept));
#endif

namespace {

[[gnu::noinline]] int capture_internal_wrapper(ucontext_t *ctx) noexcept {
  return LIBC_NAMESPACE::getcontext(ctx);
}

} // namespace

TEST(LlvmLibcGetcontextReturnsTwiceTest, InhibitsTailCallAndEmitsLandingPad) {
  ucontext_t ctx;
  ASSERT_EQ(capture_internal_wrapper(&ctx), 0);

#ifdef __x86_64__
  const uintptr_t saved_rip =
      static_cast<uintptr_t>(ctx.uc_mcontext.gregs[REG_RIP]);
  const uintptr_t wrapper_addr =
      reinterpret_cast<uintptr_t>(&capture_internal_wrapper);
  // With returns_twice, the compiler calls rather than sibling-tail-calls
  // getcontext, keeping the saved return address inside the wrapper.
  EXPECT_GT(saved_rip, wrapper_addr);
  EXPECT_LT(saved_rip, wrapper_addr + 128U);
#if defined(__CET__) && (__CET__ & 1)
  constexpr uint32_t ENDBR64_INSN = 0xfa1e0ff3U;
  uint32_t insn = 0;
  __builtin_memcpy(&insn, reinterpret_cast<const void *>(saved_rip),
                   sizeof(insn));
  EXPECT_EQ(insn, ENDBR64_INSN);
#endif
#endif
}
