//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Implementation header for getcontext.
///
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIBC_SRC_UCONTEXT_GETCONTEXT_H
#define LLVM_LIBC_SRC_UCONTEXT_GETCONTEXT_H

#include "include/llvm-libc-types/ucontext_t.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

[[gnu::returns_twice]] int getcontext(ucontext_t *ucp) noexcept;

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_UCONTEXT_GETCONTEXT_H
