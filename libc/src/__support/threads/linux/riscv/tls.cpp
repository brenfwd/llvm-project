//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Implementation of TLS initialization and cleanup for Linux RISC-V.
///
//===----------------------------------------------------------------------===//

#include "config/app.h"
#include "hdr/stdint_proxy.h"
#include "hdr/sys_mman_macros.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/exit.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/mmap.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/munmap.h"
#include "src/__support/error_or.h"
#include "src/__support/macros/attributes.h"
#include "src/__support/macros/config.h"
#include "src/__support/threads/linux/tcb.h"
#include "src/__support/threads/linux/tls_layout.h"
#include "src/string/memory_utils/inline_memcpy.h"

namespace LIBC_NAMESPACE_DECL {

[[gnu::flatten]] void init_tls(TLSDescriptor &tls_descriptor) {
  // riscv follows the variant 1 TLS layout:
  const uintptr_t alloc_size = riscv_tls_alloc_size(
      sizeof(ThreadControlBlock), app.tls.size, app.tls.align);

  ErrorOr<void *> mmap_ret =
      linux_syscalls::mmap(nullptr, alloc_size, PROT_READ | PROT_WRITE,
                           MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
  if (!mmap_ret.has_value())
    linux_syscalls::exit(1);

  // Align tls_addr within TCB_SIZE + padding + app.tls.size while keeping the
  // raw mmap base address in tls_descriptor.addr for cleanup_tls.
  const Variant1TlsLayout layout = riscv_init_tls_layout(
      reinterpret_cast<uintptr_t>(*mmap_ret), sizeof(ThreadControlBlock),
      app.tls.size, app.tls.align);
  inline_memcpy(reinterpret_cast<char *>(layout.tls_addr),
                reinterpret_cast<const char *>(app.tls.address),
                app.tls.init_size);
  tls_descriptor.size = layout.size;
  tls_descriptor.addr = layout.addr;
  tls_descriptor.tp = layout.tp;
}

void cleanup_tls(uintptr_t addr, uintptr_t size) {
  if (size == 0)
    return;
  linux_syscalls::munmap(reinterpret_cast<void *>(addr), size);
}

bool set_thread_ptr(uintptr_t val) {
  LIBC_INLINE_ASM("mv tp, %0\n\t" : : "r"(val));
  return true;
}
} // namespace LIBC_NAMESPACE_DECL
