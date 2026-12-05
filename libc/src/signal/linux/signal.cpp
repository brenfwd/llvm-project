//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Linux implementation of signal.
///
//===----------------------------------------------------------------------===//

#include "src/signal/signal.h"

#include "hdr/signal_macros.h"
#include "hdr/types/struct_sigaction.h"
#include "src/__support/common.h"
#include "src/__support/error_or.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"
#include "src/signal/linux/signal_utils.h"

namespace LIBC_NAMESPACE_DECL {

// Our LLVM_LIBC_FUNCTION macro doesn't handle function pointer return types.
using signal_handler = void (*)(int);

LLVM_LIBC_FUNCTION(signal_handler, signal,
                   (int signum, signal_handler handler)) {
  struct sigaction action{}, old{};
  action.sa_handler = handler;
  action.sa_flags = SA_RESTART;
  ErrorOr<int> ret = checked_sigaction(signum, &action, &old);
  if (!ret.has_value()) {
    libc_errno = ret.error();
    return SIG_ERR;
  }
  return old.sa_handler;
}

} // namespace LIBC_NAMESPACE_DECL
