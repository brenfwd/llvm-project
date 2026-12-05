//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Implementation of duplocale.
///
//===----------------------------------------------------------------------===//

#include "src/locale/duplocale.h"

#include "hdr/locale_macros.h"
#include "hdr/types/locale_t.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"
#include "src/locale/locale.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(locale_t, duplocale, (locale_t loc)) {
  // Locale instances are static and immutable, and freelocale is a no-op.
  if (loc == LC_GLOBAL_LOCALE)
    return get_global_locale();
  return loc;
}

} // namespace LIBC_NAMESPACE_DECL
