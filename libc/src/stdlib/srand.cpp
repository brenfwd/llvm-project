//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Implementation of srand.
///
//===----------------------------------------------------------------------===//

#include "src/stdlib/srand.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"
#include "src/stdlib/rand_util.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(void, srand, (unsigned int seed)) {
  // Zero is an absorbing state for the xorshift generators in rand(), so map
  // seed 0 to the default seed 1.
  rand_next.store(seed == 0 ? 1 : seed, cpp::MemoryOrder::RELAXED);
}

} // namespace LIBC_NAMESPACE_DECL
