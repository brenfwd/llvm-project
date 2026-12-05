//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Implementation of stdc_bit_ceil_uc.
///
//===----------------------------------------------------------------------===//

#include "src/stdbit/stdc_bit_ceil_uc.h"

#include "src/__support/CPP/bit.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(unsigned char, stdc_bit_ceil_uc, (unsigned char value)) {
  constexpr unsigned char MAX_VAL = static_cast<unsigned char>(~0U);
  constexpr unsigned char MAX_REPRESENTABLE_POW2 =
      static_cast<unsigned char>((MAX_VAL >> 1) + 1U);
  if (value > MAX_REPRESENTABLE_POW2)
    return 0;
  return cpp::bit_ceil(value);
}

} // namespace LIBC_NAMESPACE_DECL
