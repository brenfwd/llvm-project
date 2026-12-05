//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for Linux fcntl-macros.h record-locking constants.
///
//===----------------------------------------------------------------------===//

#ifndef _LARGEFILE64_SOURCE
#define _LARGEFILE64_SOURCE 1
#endif

#include "include/llvm-libc-macros/fcntl-macros.h"
#include "test/UnitTest/Test.h"

static_assert(F_GETLK == 5, "F_GETLK must be 5");
static_assert(F_SETLK == 6, "F_SETLK must be 6");
static_assert(F_SETLKW == 7, "F_SETLKW must be 7");
#if defined(__LP64__) || defined(__x86_64__)
static_assert(F_GETLK64 == 5, "F_GETLK64 must be 5 on 64-bit/x32 Linux");
static_assert(F_SETLK64 == 6, "F_SETLK64 must be 6 on 64-bit/x32 Linux");
static_assert(F_SETLKW64 == 7, "F_SETLKW64 must be 7 on 64-bit/x32 Linux");
#else
static_assert(F_GETLK64 == 12, "F_GETLK64 must be 12 on 32-bit Linux");
static_assert(F_SETLK64 == 13, "F_SETLK64 must be 13 on 32-bit Linux");
static_assert(F_SETLKW64 == 14, "F_SETLKW64 must be 14 on 32-bit Linux");
#endif

TEST(LlvmLibcFcntlMacrosTest, Largefile64RecordLockConstants) {
  EXPECT_EQ(F_GETLK, 5);
  EXPECT_EQ(F_SETLK, 6);
  EXPECT_EQ(F_SETLKW, 7);
#if defined(__LP64__) || defined(__x86_64__)
  EXPECT_EQ(F_GETLK64, 5);
  EXPECT_EQ(F_SETLK64, 6);
  EXPECT_EQ(F_SETLKW64, 7);
#else
  EXPECT_EQ(F_GETLK64, 12);
  EXPECT_EQ(F_SETLK64, 13);
  EXPECT_EQ(F_SETLKW64, 14);
#endif
}
