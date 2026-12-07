//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for limits-macros.h.
///
//===----------------------------------------------------------------------===//

#include "include/llvm-libc-macros/limits-macros.h"
#include "include/llvm-libc-types/size_t.h"
#include "test/UnitTest/Test.h"

#if CHAR_BIT <= 0
#error "CHAR_BIT must be a positive integer constant expression"
#endif

#ifdef __linux__
#if !defined(TTY_NAME_MAX) || (TTY_NAME_MAX <= 0)
#error "TTY_NAME_MAX must be a positive integer constant expression"
#endif

#if !defined(NGROUPS_MAX) || (NGROUPS_MAX <= 0)
#error "NGROUPS_MAX must be a positive integer constant expression"
#endif
#endif // __linux__

TEST(LlvmLibcLimitsTest, PositiveConstantExpressions) {
  static_assert(CHAR_BIT > 0, "CHAR_BIT must be positive");
  EXPECT_GT(CHAR_BIT, 0);

#ifdef __linux__
  static_assert(TTY_NAME_MAX > 0, "TTY_NAME_MAX must be positive");
  static_assert(NGROUPS_MAX > 0, "NGROUPS_MAX must be positive");

  constexpr char TTY_BUF[TTY_NAME_MAX] = {};
  EXPECT_EQ(sizeof(TTY_BUF), static_cast<size_t>(TTY_NAME_MAX));
  EXPECT_EQ(TTY_NAME_MAX, 32);
  EXPECT_EQ(NGROUPS_MAX, 65536);
#endif // __linux__
}
