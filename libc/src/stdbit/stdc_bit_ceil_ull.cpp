//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Implementation of stdc_bit_ceil_ull.
///
//===----------------------------------------------------------------------===//

#include "src/stdbit/stdc_bit_ceil_ull.h"

#include "src/__support/CPP/bit.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(unsigned long long, stdc_bit_ceil_ull,
                   (unsigned long long value)) {
  constexpr unsigned long long MAX_REPRESENTABLE_POW2 = (~0ULL >> 1) + 1ULL;
  if (value > MAX_REPRESENTABLE_POW2)
    return 0;
  return cpp::bit_ceil(value);
}

} // namespace LIBC_NAMESPACE_DECL
