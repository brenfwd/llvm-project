//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Public C symbol shim forwarding ::getcontext to LIBC_NAMESPACE::getcontext
/// for full-build unit testing without intra-TU attribute propagation.
///
//===----------------------------------------------------------------------===//

#include "include/llvm-libc-types/ucontext_t.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {
int getcontext(ucontext_t *ucp) noexcept;
} // namespace LIBC_NAMESPACE_DECL

extern "C" int getcontext(ucontext_t *ucp) noexcept;

extern "C" int getcontext(ucontext_t *ucp) noexcept {
  return LIBC_NAMESPACE::getcontext(ucp);
}
