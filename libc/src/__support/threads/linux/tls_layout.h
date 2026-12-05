//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Helper functions for Linux Variant I TLS allocation and pointer layout.
///
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIBC_SRC___SUPPORT_THREADS_LINUX_TLS_LAYOUT_H
#define LLVM_LIBC_SRC___SUPPORT_THREADS_LINUX_TLS_LAYOUT_H

#include "hdr/stdint_proxy.h"
#include "src/__support/macros/attributes.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

struct Variant1TlsLayout {
  uintptr_t addr;
  uintptr_t size;
  uintptr_t tp;
  uintptr_t tls_addr;
};

LIBC_INLINE constexpr uintptr_t
aarch64_tls_alloc_size(uintptr_t tcb_size, uintptr_t tls_size,
                       uintptr_t tls_align, uintptr_t page_size) {
  const uintptr_t mask = tls_align - 1;
  const uintptr_t aligned_tcb = (tcb_size + mask) & ~mask;
  uintptr_t alloc_size = aligned_tcb + tls_size;
  if (tls_align > page_size)
    alloc_size += mask;
  return alloc_size;
}

LIBC_INLINE constexpr Variant1TlsLayout
aarch64_init_tls_layout(uintptr_t map_addr, uintptr_t tcb_size,
                        uintptr_t tls_size, uintptr_t tls_align,
                        uintptr_t page_size) {
  const uintptr_t mask = tls_align - 1;
  const uintptr_t aligned_tcb = (tcb_size + mask) & ~mask;
  const uintptr_t alloc_size =
      aarch64_tls_alloc_size(tcb_size, tls_size, tls_align, page_size);
  const uintptr_t tp = (map_addr + mask) & ~mask;
  return {map_addr, alloc_size, tp, tp + aligned_tcb};
}

LIBC_INLINE constexpr uintptr_t riscv_tls_alloc_size(uintptr_t tcb_size,
                                                     uintptr_t tls_size,
                                                     uintptr_t tls_align) {
  const uintptr_t mask = tls_align - 1;
  const uintptr_t aligned_tcb = (tcb_size + mask) & ~mask;
  return aligned_tcb + tls_size;
}

LIBC_INLINE constexpr Variant1TlsLayout
riscv_init_tls_layout(uintptr_t map_addr, uintptr_t tcb_size,
                      uintptr_t tls_size, uintptr_t tls_align) {
  const uintptr_t mask = tls_align - 1;
  const uintptr_t alloc_size =
      riscv_tls_alloc_size(tcb_size, tls_size, tls_align);
  const uintptr_t tls_addr = (map_addr + tcb_size + mask) & ~mask;
  return {map_addr, alloc_size, tls_addr, tls_addr};
}

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC___SUPPORT_THREADS_LINUX_TLS_LAYOUT_H
