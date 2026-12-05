//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for Linux Variant I TLS allocation and pointer layout helpers.
///
//===----------------------------------------------------------------------===//

#include "hdr/stdint_proxy.h"
#include "src/__support/macros/config.h"
#include "src/__support/threads/linux/tls_layout.h"
#include "test/UnitTest/Test.h"

constexpr uintptr_t TCB_SIZE = 16;
constexpr uintptr_t TLS_SIZE = 64;
constexpr uintptr_t PAGE_SIZE = 4096;
constexpr uintptr_t OVERPAGE_ALIGN = 262144;

constexpr uintptr_t MAP_ALIGNED = 0x40000000U;
constexpr uintptr_t MAP_ONE_PAGE = 0x40001000U;
constexpr uintptr_t MAP_HALF_ALIGN = 0x40020000U;
constexpr uintptr_t MAP_MAX_PAGE_OFFSET = 0x4003f000U;

static_assert(LIBC_NAMESPACE::aarch64_init_tls_layout(
                  MAP_MAX_PAGE_OFFSET, TCB_SIZE, TLS_SIZE, OVERPAGE_ALIGN,
                  PAGE_SIZE)
                      .tp %
                  OVERPAGE_ALIGN ==
              0);
static_assert(LIBC_NAMESPACE::riscv_init_tls_layout(
                  MAP_MAX_PAGE_OFFSET, TCB_SIZE, TLS_SIZE, OVERPAGE_ALIGN)
                      .tls_addr %
                  OVERPAGE_ALIGN ==
              0);

TEST(LlvmLibcSupportThreadsTlsLayoutTest, AArch64OverPageAlignedOffsets) {
  const uintptr_t expected_size = LIBC_NAMESPACE::aarch64_tls_alloc_size(
      TCB_SIZE, TLS_SIZE, OVERPAGE_ALIGN, PAGE_SIZE);
  EXPECT_EQ(expected_size, OVERPAGE_ALIGN + TLS_SIZE + (OVERPAGE_ALIGN - 1));

  const auto l0 = LIBC_NAMESPACE::aarch64_init_tls_layout(
      MAP_ALIGNED, TCB_SIZE, TLS_SIZE, OVERPAGE_ALIGN, PAGE_SIZE);
  EXPECT_EQ(l0.addr, MAP_ALIGNED);
  EXPECT_EQ(l0.size, expected_size);
  EXPECT_EQ(l0.tp, MAP_ALIGNED);
  EXPECT_EQ(l0.tls_addr, MAP_ALIGNED + OVERPAGE_ALIGN);
  EXPECT_LE(l0.tls_addr + TLS_SIZE, l0.addr + l0.size);

  const auto l1 = LIBC_NAMESPACE::aarch64_init_tls_layout(
      MAP_ONE_PAGE, TCB_SIZE, TLS_SIZE, OVERPAGE_ALIGN, PAGE_SIZE);
  EXPECT_EQ(l1.addr, MAP_ONE_PAGE);
  EXPECT_EQ(l1.tp % OVERPAGE_ALIGN, static_cast<uintptr_t>(0));
  EXPECT_EQ(l1.tls_addr % OVERPAGE_ALIGN, static_cast<uintptr_t>(0));
  EXPECT_GE(l1.tp, MAP_ONE_PAGE);
  EXPECT_GE(l1.tls_addr - l1.tp, TCB_SIZE);
  EXPECT_LE(l1.tls_addr + TLS_SIZE, l1.addr + l1.size);

  const auto l2 = LIBC_NAMESPACE::aarch64_init_tls_layout(
      MAP_HALF_ALIGN, TCB_SIZE, TLS_SIZE, OVERPAGE_ALIGN, PAGE_SIZE);
  EXPECT_EQ(l2.addr, MAP_HALF_ALIGN);
  EXPECT_EQ(l2.tp % OVERPAGE_ALIGN, static_cast<uintptr_t>(0));
  EXPECT_EQ(l2.tls_addr % OVERPAGE_ALIGN, static_cast<uintptr_t>(0));
  EXPECT_GE(l2.tp, MAP_HALF_ALIGN);
  EXPECT_LE(l2.tls_addr + TLS_SIZE, l2.addr + l2.size);

  const auto l3 = LIBC_NAMESPACE::aarch64_init_tls_layout(
      MAP_MAX_PAGE_OFFSET, TCB_SIZE, TLS_SIZE, OVERPAGE_ALIGN, PAGE_SIZE);
  EXPECT_EQ(l3.addr, MAP_MAX_PAGE_OFFSET);
  EXPECT_EQ(l3.tp % OVERPAGE_ALIGN, static_cast<uintptr_t>(0));
  EXPECT_EQ(l3.tls_addr % OVERPAGE_ALIGN, static_cast<uintptr_t>(0));
  EXPECT_GE(l3.tp, MAP_MAX_PAGE_OFFSET);
  EXPECT_GE(l3.tls_addr - l3.tp, TCB_SIZE);
  EXPECT_LE(l3.tls_addr + TLS_SIZE, l3.addr + l3.size);
}

TEST(LlvmLibcSupportThreadsTlsLayoutTest, AArch64SubPageAlignment) {
  const auto sub_page = LIBC_NAMESPACE::aarch64_init_tls_layout(
      MAP_ONE_PAGE, TCB_SIZE, TLS_SIZE, 64, PAGE_SIZE);
  EXPECT_EQ(sub_page.addr, MAP_ONE_PAGE);
  EXPECT_EQ(sub_page.size, static_cast<uintptr_t>(64 + TLS_SIZE));
  EXPECT_EQ(sub_page.tp, MAP_ONE_PAGE);
  EXPECT_EQ(sub_page.tls_addr, MAP_ONE_PAGE + 64);

  const auto sub_tcb = LIBC_NAMESPACE::aarch64_init_tls_layout(
      MAP_ONE_PAGE, TCB_SIZE, TLS_SIZE, 8, PAGE_SIZE);
  EXPECT_EQ(sub_tcb.addr, MAP_ONE_PAGE);
  EXPECT_EQ(sub_tcb.size, TCB_SIZE + TLS_SIZE);
  EXPECT_EQ(sub_tcb.tp, MAP_ONE_PAGE);
  EXPECT_EQ(sub_tcb.tls_addr, MAP_ONE_PAGE + TCB_SIZE);
}

TEST(LlvmLibcSupportThreadsTlsLayoutTest, RiscvOverPageAlignedOffsets) {
  const uintptr_t expected_size =
      LIBC_NAMESPACE::riscv_tls_alloc_size(TCB_SIZE, TLS_SIZE, OVERPAGE_ALIGN);
  EXPECT_EQ(expected_size, OVERPAGE_ALIGN + TLS_SIZE);

  const auto l0 = LIBC_NAMESPACE::riscv_init_tls_layout(
      MAP_ALIGNED, TCB_SIZE, TLS_SIZE, OVERPAGE_ALIGN);
  EXPECT_EQ(l0.addr, MAP_ALIGNED);
  EXPECT_EQ(l0.size, expected_size);
  EXPECT_EQ(l0.tp, l0.tls_addr);
  EXPECT_EQ(l0.tls_addr, MAP_ALIGNED + OVERPAGE_ALIGN);
  EXPECT_GE(l0.tls_addr - l0.addr, TCB_SIZE);
  EXPECT_LE(l0.tls_addr + TLS_SIZE, l0.addr + l0.size);

  const auto l1 = LIBC_NAMESPACE::riscv_init_tls_layout(
      MAP_ONE_PAGE, TCB_SIZE, TLS_SIZE, OVERPAGE_ALIGN);
  EXPECT_EQ(l1.addr, MAP_ONE_PAGE);
  EXPECT_EQ(l1.tp, l1.tls_addr);
  EXPECT_EQ(l1.tls_addr % OVERPAGE_ALIGN, static_cast<uintptr_t>(0));
  EXPECT_GE(l1.tls_addr - l1.addr, TCB_SIZE);
  EXPECT_LE(l1.tls_addr + TLS_SIZE, l1.addr + l1.size);

  const auto l2 = LIBC_NAMESPACE::riscv_init_tls_layout(
      MAP_HALF_ALIGN, TCB_SIZE, TLS_SIZE, OVERPAGE_ALIGN);
  EXPECT_EQ(l2.addr, MAP_HALF_ALIGN);
  EXPECT_EQ(l2.tls_addr % OVERPAGE_ALIGN, static_cast<uintptr_t>(0));
  EXPECT_GE(l2.tls_addr - l2.addr, TCB_SIZE);
  EXPECT_LE(l2.tls_addr + TLS_SIZE, l2.addr + l2.size);

  const auto l3 = LIBC_NAMESPACE::riscv_init_tls_layout(
      MAP_MAX_PAGE_OFFSET, TCB_SIZE, TLS_SIZE, OVERPAGE_ALIGN);
  EXPECT_EQ(l3.addr, MAP_MAX_PAGE_OFFSET);
  EXPECT_EQ(l3.tp, l3.tls_addr);
  EXPECT_EQ(l3.tls_addr % OVERPAGE_ALIGN, static_cast<uintptr_t>(0));
  EXPECT_GE(l3.tls_addr - l3.addr, TCB_SIZE);
  EXPECT_LE(l3.tls_addr + TLS_SIZE, l3.addr + l3.size);
}

TEST(LlvmLibcSupportThreadsTlsLayoutTest, RiscvSubPageAlignment) {
  const auto sub_page = LIBC_NAMESPACE::riscv_init_tls_layout(
      MAP_ONE_PAGE, TCB_SIZE, TLS_SIZE, 64);
  EXPECT_EQ(sub_page.addr, MAP_ONE_PAGE);
  EXPECT_EQ(sub_page.size, static_cast<uintptr_t>(64 + TLS_SIZE));
  EXPECT_EQ(sub_page.tls_addr, MAP_ONE_PAGE + 64);

  const auto sub_tcb = LIBC_NAMESPACE::riscv_init_tls_layout(
      MAP_ONE_PAGE, TCB_SIZE, TLS_SIZE, 8);
  EXPECT_EQ(sub_tcb.addr, MAP_ONE_PAGE);
  EXPECT_EQ(sub_tcb.size, TCB_SIZE + TLS_SIZE);
  EXPECT_EQ(sub_tcb.tls_addr, MAP_ONE_PAGE + TCB_SIZE);
}
