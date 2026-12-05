//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Implementation of sigsetjmp for AArch64.
///
//===----------------------------------------------------------------------===//

#include "src/setjmp/sigsetjmp.h"
#include "hdr/offsetof_macros.h"
#include "hdr/types/jmp_buf.h"
#include "hdr/types/sigjmp_buf.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"
#include "src/setjmp/setjmp_impl.h"
#include "src/setjmp/sigsetjmp_epilogue.h"

namespace LIBC_NAMESPACE_DECL {
[[gnu::naked]]
LLVM_LIBC_FUNCTION(int, sigsetjmp, (sigjmp_buf, int)) {
  // If BTI branch protection is in use, the compiler will automatically insert
  // a BTI here, so we don't need to make any extra effort to do so.

  asm(
      R"(
        cbnz w1, 1f
        b %c[setjmp]
      1:
      )"
#if __ARM_FEATURE_PAC_DEFAULT & 1
      // Sign the return address using the PAC A key.
      R"(
        paciasp
      )"
#elif __ARM_FEATURE_PAC_DEFAULT & 2
      // Sign the return address using the PAC B key.
      R"(
        pacibsp
      )"
#endif
      R"(
        str x30, [x0, %c[retaddr]]
        str x19, [x0, %c[extra]]
        mov x19, x0
        bl %c[setjmp]

        mov w1, w0
        mov x0, x19
        ldr x30, [x0, %c[retaddr]]
        ldr x19, [x0, %c[extra]]
      )"
#if __ARM_FEATURE_PAC_DEFAULT & 1
      // Authenticate the return address using the PAC A key.
      R"(
        autiasp
      )"
#elif __ARM_FEATURE_PAC_DEFAULT & 2
      // Authenticate the return address using the PAC B key.
      R"(
        autibsp
      )"
#endif
      R"(
        b %c[epilogue]
      )" ::[retaddr] "i"(offsetof(__jmp_buf, sig_retaddr)),
      [extra] "i"(offsetof(__jmp_buf, sig_extra)), [setjmp] "i"(setjmp),
      [epilogue] "i"(sigsetjmp_epilogue)
      : "x0", "x1", "x19", "x30");
}
} // namespace LIBC_NAMESPACE_DECL
