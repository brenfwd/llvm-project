//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for sigsetjmp and siglongjmp.
///
//===----------------------------------------------------------------------===//

#include "hdr/signal_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/types/jmp_buf.h"
#include "hdr/types/sigjmp_buf.h"
#include "hdr/types/sigset_t.h"
#include "src/__support/macros/attributes.h"
#include "src/setjmp/siglongjmp.h"
#include "src/setjmp/sigsetjmp.h"
#include "src/signal/sigprocmask.h"
#include "src/string/memcmp.h"
#include "src/string/memset.h"
#include "test/UnitTest/Test.h"

constexpr int MAX_LOOP = 123;
int longjmp_called = 0;

void jump_back(jmp_buf buf, int n) {
  longjmp_called++;
  LIBC_NAMESPACE::siglongjmp(buf, n); // Will return |n| out of setjmp
}

TEST(LlvmLibcSetJmpTest, SigSetAndJumpBackSaveSigs) {
  jmp_buf buf;
  longjmp_called = 0;
  volatile int n = 0;
  sigset_t old;
  sigset_t mask_all;
  sigset_t recovered;
  LIBC_NAMESPACE::memset(&mask_all, 0xFF, sizeof(mask_all));
  LIBC_NAMESPACE::memset(&old, 0, sizeof(old));
  LIBC_NAMESPACE::memset(&recovered, 0, sizeof(recovered));
  LIBC_NAMESPACE::sigprocmask(0, nullptr, &old);
  if (LIBC_NAMESPACE::sigsetjmp(buf, 1) <= MAX_LOOP) {
    LIBC_NAMESPACE::sigprocmask(0, nullptr, &recovered);
    ASSERT_EQ(0, LIBC_NAMESPACE::memcmp(&old, &recovered, sizeof(old)));
    n = n + 1;
    LIBC_NAMESPACE::sigprocmask(SIG_BLOCK, &mask_all, nullptr);
    jump_back(buf, n);
  }
  ASSERT_EQ(longjmp_called, n);
  ASSERT_EQ(n, MAX_LOOP + 1);
}

TEST(LlvmLibcSetJmpTest, SigSetAndJumpBackValOneSaveSigs) {
  jmp_buf buf;
  longjmp_called = 0;
  sigset_t old;
  sigset_t mask_all;
  sigset_t recovered;
  LIBC_NAMESPACE::memset(&mask_all, 0xFF, sizeof(mask_all));
  LIBC_NAMESPACE::memset(&old, 0, sizeof(old));
  LIBC_NAMESPACE::memset(&recovered, 0, sizeof(recovered));
  LIBC_NAMESPACE::sigprocmask(0, nullptr, &old);
  int val = LIBC_NAMESPACE::sigsetjmp(buf, 1);
  if (val == 0) {
    LIBC_NAMESPACE::sigprocmask(SIG_BLOCK, &mask_all, nullptr);
    jump_back(buf, val);
  }
  LIBC_NAMESPACE::sigprocmask(0, nullptr, &recovered);
  ASSERT_EQ(0, LIBC_NAMESPACE::memcmp(&old, &recovered, sizeof(old)));
  ASSERT_EQ(longjmp_called, 1);
  ASSERT_EQ(val, 1);
}

TEST(LlvmLibcSetJmpTest, SigSetAndJumpBackNoSaveSigs) {
  jmp_buf buf;
  longjmp_called = 0;
  volatile int n = 0;
  if (LIBC_NAMESPACE::sigsetjmp(buf, 0) <= MAX_LOOP) {
    n = n + 1;
    jump_back(buf, n);
  }
  ASSERT_EQ(longjmp_called, n);
  ASSERT_EQ(n, MAX_LOOP + 1);
}

TEST(LlvmLibcSetJmpTest, SigSetAndJumpBackValOneNoSaveSigs) {
  jmp_buf buf;
  longjmp_called = 0;
  int val = LIBC_NAMESPACE::sigsetjmp(buf, 0);
  if (val == 0) {
    jump_back(buf, val);
  }
  ASSERT_EQ(longjmp_called, 1);
  ASSERT_EQ(val, 1);
}

LIBC_NOINLINE static int sigset_and_jump_through_pointers(int savesigs,
                                                          int val) {
  int (*volatile set_ptr)(sigjmp_buf, int) = LIBC_NAMESPACE::sigsetjmp;
  void (*volatile jump_ptr)(jmp_buf, int) = LIBC_NAMESPACE::siglongjmp;
  jmp_buf buf;
  volatile int save_flag = savesigs;
  volatile int jump_val = val;
  volatile int result = set_ptr(buf, save_flag);
  if (result == 0)
    jump_ptr(buf, jump_val);
  return result;
}

TEST(LlvmLibcSetJmpTest, SigCallThroughFunctionPointers) {
  EXPECT_EQ(sigset_and_jump_through_pointers(1, 42), 42);
  EXPECT_EQ(sigset_and_jump_through_pointers(0, 42), 42);
  EXPECT_EQ(sigset_and_jump_through_pointers(1, 0), 1);
  EXPECT_EQ(sigset_and_jump_through_pointers(0, 0), 1);
}

#if defined(LIBC_FULL_BUILD) && defined(__aarch64__) &&                        \
    (__ARM_FEATURE_PAC_DEFAULT & 3)
static uintptr_t strip_pac(uintptr_t ptr) {
  uintptr_t stripped;
  asm volatile("mov x30, %1\n\t"
               "xpaclri\n\t"
               "mov %0, x30\n\t"
               : "=&r"(stripped)
               : "r"(ptr)
               : "x30");
  return stripped;
}

static uintptr_t sign_pac(uintptr_t ptr) {
  uintptr_t signed_ptr;
  asm volatile("mov x30, %1\n\t"
#if __ARM_FEATURE_PAC_DEFAULT & 1
               "paciasp\n\t"
#elif __ARM_FEATURE_PAC_DEFAULT & 2
               "pacibsp\n\t"
#endif
               "mov %0, x30\n\t"
               : "=&r"(signed_ptr)
               : "r"(ptr)
               : "x30");
  return signed_ptr;
}

static bool is_pac_active() {
  const uintptr_t base = reinterpret_cast<uintptr_t>(&is_pac_active);
  for (uintptr_t offset = 0; offset < 32; offset += 4) {
    const uintptr_t candidate = base + offset;
    const uintptr_t signed_candidate = sign_pac(candidate);
    if (signed_candidate != candidate &&
        strip_pac(signed_candidate) == candidate)
      return true;
  }
  return false;
}

LIBC_NOINLINE static bool check_sigsetjmp_pac_leaf(bool tamper) {
  sigjmp_buf buf;
  if (LIBC_NAMESPACE::sigsetjmp(buf, 1) == 0) {
    const uintptr_t saved = reinterpret_cast<uintptr_t>(buf[0].sig_retaddr);
    const uintptr_t stripped = strip_pac(saved);
    if (saved == stripped)
      return false;
    if (tamper)
      buf[0].sig_retaddr = reinterpret_cast<void *>(stripped);
    LIBC_NAMESPACE::siglongjmp(buf, 1);
  }
  return true;
}

LIBC_NOINLINE static bool check_sigsetjmp_pac_depth(int depth, bool tamper) {
  if (depth <= 0)
    return check_sigsetjmp_pac_leaf(tamper);
  volatile int stack_anchor = depth;
  bool ok = check_sigsetjmp_pac_depth(depth - 1, tamper);
  stack_anchor = 0;
  (void)stack_anchor;
  return ok;
}

TEST(LlvmLibcSetJmpTest, SigSetJmpPacAuthenticatesReturnAddress) {
  if (!is_pac_active())
    return;

  bool found_signed = false;
  for (int depth = 0; depth < 8; ++depth) {
    if (check_sigsetjmp_pac_depth(depth, false)) {
      found_signed = true;
      break;
    }
  }
  ASSERT_TRUE(found_signed);
  ASSERT_DEATH(
      [] {
        for (int depth = 0; depth < 8; ++depth)
          check_sigsetjmp_pac_depth(depth, true);
      },
      WITH_SIGNAL(-1));
}
#endif
