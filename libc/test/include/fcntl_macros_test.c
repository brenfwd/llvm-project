//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// C unit tests for Linux fcntl-macros.h under _LARGEFILE64_SOURCE.
///
//===----------------------------------------------------------------------===//

#define _LARGEFILE64_SOURCE 1

#include "include/llvm-libc-macros/fcntl-macros.h"
#include "test/UnitTest/LibcCTest.h"

TEST(fcntl_lk64_macros) {
  _Static_assert(F_GETLK == 5, "F_GETLK must be 5");
  _Static_assert(F_SETLK == 6, "F_SETLK must be 6");
  _Static_assert(F_SETLKW == 7, "F_SETLKW must be 7");
#if defined(__LP64__) || defined(__x86_64__)
  _Static_assert(F_GETLK64 == 5, "F_GETLK64 must be 5");
  _Static_assert(F_SETLK64 == 6, "F_SETLK64 must be 6");
  _Static_assert(F_SETLKW64 == 7, "F_SETLKW64 must be 7");
#else
  _Static_assert(F_GETLK64 == 12, "F_GETLK64 must be 12");
  _Static_assert(F_SETLK64 == 13, "F_SETLK64 must be 13");
  _Static_assert(F_SETLKW64 == 14, "F_SETLKW64 must be 14");
#endif
}
