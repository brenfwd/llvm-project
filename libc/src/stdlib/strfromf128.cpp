//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Implementation of strfromf128.
///
//===----------------------------------------------------------------------===//

#include "src/stdlib/strfromf128.h"

#include "hdr/types/size_t.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"
#include "src/__support/macros/null_check.h"
#include "src/stdlib/str_from_util.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, strfromf128,
                   (char *__restrict s, size_t n, const char *__restrict format,
                    float128 fp)) {
  if (n > 0)
    LIBC_CRASH_ON_NULLPTR(s);
  LIBC_CRASH_ON_NULLPTR(format);
  return internal::strfromfloat_impl(s, n, format, fp);
}

} // namespace LIBC_NAMESPACE_DECL
