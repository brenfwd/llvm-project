//===-- Implementation of apply_irelative_relocs test ---------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "test/IntegrationTest/test.h"

#ifndef __has_attribute
#define __has_attribute(x) 0
#endif

#if __has_attribute(ifunc)

// Two trivial implementations that return different constants.
static int impl_a() { return 42; }
static int impl_b() { return 84; }

#if defined(__aarch64__)
struct IfuncArg {
  unsigned long size;
  unsigned long hwcap;
  unsigned long hwcap2;
};
constexpr unsigned long IFUNC_ARG_HWCAP = 1UL << 62;
constexpr unsigned long HWCAP_RESERVED_MASK = 3UL << 62;
static unsigned long resolver_hwcap = 0;
static unsigned long resolver_hwcap2 = 0;

extern "C" void *my_ifunc_resolver(unsigned long hwcap, const IfuncArg *arg) {
  if ((hwcap & IFUNC_ARG_HWCAP) == 0 || arg == nullptr ||
      arg->size < sizeof(IfuncArg) || arg->hwcap != (hwcap & ~IFUNC_ARG_HWCAP))
    return reinterpret_cast<void *>(impl_b);
  resolver_hwcap = arg->hwcap;
  resolver_hwcap2 = arg->hwcap2;
  return reinterpret_cast<void *>(impl_a);
}
#elif defined(__riscv)
static unsigned long long resolver_hwcap = 0;

extern "C" void *my_ifunc_resolver(unsigned long long hwcap, void *hwprobe_fn,
                                   void *reserved) {
  if (hwprobe_fn != nullptr || reserved != nullptr)
    return reinterpret_cast<void *>(impl_b);
  resolver_hwcap = hwcap;
  return reinterpret_cast<void *>(impl_a);
}
#else
extern "C" void *my_ifunc_resolver() {
  (void)impl_b;
  return reinterpret_cast<void *>(impl_a);
}
#endif

// Declare the ifunc. The compiler and linker will generate an IRELATIVE
// relocation that calls my_ifunc_resolver at startup.
extern "C" int my_ifunc() __attribute__((ifunc("my_ifunc_resolver")));

TEST_MAIN([[maybe_unused]] int argc, [[maybe_unused]] char **argv,
          [[maybe_unused]] char **envp) {
  ASSERT_EQ(my_ifunc(), 42);
#if defined(__aarch64__) || defined(__riscv)
  constexpr unsigned long AUXV_AT_HWCAP = 16;
  constexpr unsigned long AUXV_AT_HWCAP2 = 26;
  while (*envp != nullptr)
    ++envp;
  unsigned long auxv_hwcap = 0;
  [[maybe_unused]] unsigned long auxv_hwcap2 = 0;
  for (const auto *auxv = reinterpret_cast<const unsigned long *>(envp + 1);
       auxv[0] != 0; auxv += 2) {
    if (auxv[0] == AUXV_AT_HWCAP)
      auxv_hwcap = auxv[1];
    else if (auxv[0] == AUXV_AT_HWCAP2)
      auxv_hwcap2 = auxv[1];
  }
#if defined(__aarch64__)
  ASSERT_EQ(resolver_hwcap, auxv_hwcap & ~HWCAP_RESERVED_MASK);
  ASSERT_EQ(resolver_hwcap2, auxv_hwcap2);
#else
  ASSERT_EQ(resolver_hwcap, static_cast<unsigned long long>(auxv_hwcap));
#endif
#endif
  return 0;
}

#else

TEST_MAIN() { return 0; }

#endif
