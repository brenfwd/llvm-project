//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for HashTable randomness seed generation.
///
//===----------------------------------------------------------------------===//

#include "hdr/stdint_proxy.h"
#include "src/__support/HashTable/randomness.h"
#include "src/__support/macros/config.h"
#include "test/UnitTest/Test.h"

#if defined(__linux__) && defined(LIBC_HASHTABLE_USE_GETRANDOM) &&             \
    !defined(LIBC_TEST_UNDER_EMULATOR)
#include "hdr/errno_macros.h"
#include "hdr/offsetof_macros.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/prctl.h"
#include <linux/filter.h>
#include <linux/prctl.h>
#include <linux/seccomp.h>
#include <linux/unistd.h>
#endif

TEST(LlvmLibcRandomnessTest, DistinctConsecutiveSeeds) {
  uint64_t s1 = LIBC_NAMESPACE::internal::randomness::next_random_seed();
  uint64_t s2 = LIBC_NAMESPACE::internal::randomness::next_random_seed();
  EXPECT_NE(s1, s2);
}

#if defined(__linux__) && defined(LIBC_HASHTABLE_USE_GETRANDOM) &&             \
    !defined(LIBC_TEST_UNDER_EMULATOR) && defined(__NR_getrandom)
static void check_getrandom_fallback() {
  auto no_new_privs =
      LIBC_NAMESPACE::linux_syscalls::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
  if (no_new_privs.has_value() && *no_new_privs == 0) {
    struct sock_filter filter[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_getrandom, 0, 1),
        BPF_STMT(BPF_RET | BPF_K,
                 SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA)),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    struct sock_fprog prog = {
        static_cast<unsigned short>(sizeof(filter) / sizeof(filter[0])),
        filter,
    };
    (void)LIBC_NAMESPACE::linux_syscalls::prctl(
        PR_SET_SECCOMP, SECCOMP_MODE_FILTER,
        reinterpret_cast<unsigned long>(&prog), 0, 0);
  }

  LIBC_NAMESPACE::internal::randomness::counter = 0;
  uint64_t s1 = LIBC_NAMESPACE::internal::randomness::next_random_seed();
  uint64_t s2 = LIBC_NAMESPACE::internal::randomness::next_random_seed();
  if (s1 == s2)
    __builtin_trap();
}

TEST(LlvmLibcRandomnessTest, GetrandomErrorFallsBack) {
  ASSERT_EXITS(&check_getrandom_fallback, 0);
}
#endif
