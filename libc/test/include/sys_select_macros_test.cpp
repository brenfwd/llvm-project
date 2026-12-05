//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for the FD_* macros in sys-select-macros.h.
///
//===----------------------------------------------------------------------===//

#include "include/llvm-libc-macros/sys-select-macros.h"
#include "include/llvm-libc-types/fd_set.h"
#include "test/UnitTest/Test.h"

TEST(LlvmLibcSysSelectMacrosTest, SetClrZeroIsset) {
  fd_set set;
  const fd_set *const_set = &set;
  FD_ZERO(&set);
  for (int fd = 0; fd < FD_SETSIZE; ++fd)
    EXPECT_EQ(FD_ISSET(fd, const_set), 0);

  FD_SET(0, &set);
  FD_SET(1, &set);
  FD_SET(5, &set);
  FD_SET(63, &set);
  FD_SET(64, &set);
  FD_SET(65, &set);
  FD_SET(127, &set);
  FD_SET(FD_SETSIZE / 2, &set);
  FD_SET(FD_SETSIZE - 1, &set);

  EXPECT_NE(FD_ISSET(0, const_set), 0);
  EXPECT_NE(FD_ISSET(1, const_set), 0);
  EXPECT_NE(FD_ISSET(5, const_set), 0);
  EXPECT_NE(FD_ISSET(63, const_set), 0);
  EXPECT_NE(FD_ISSET(64, const_set), 0);
  EXPECT_NE(FD_ISSET(65, const_set), 0);
  EXPECT_NE(FD_ISSET(127, const_set), 0);
  EXPECT_NE(FD_ISSET(FD_SETSIZE / 2, const_set), 0);
  EXPECT_NE(FD_ISSET(FD_SETSIZE - 1, const_set), 0);
  EXPECT_EQ(FD_ISSET(2, const_set), 0);
  EXPECT_EQ(FD_ISSET(62, const_set), 0);
  EXPECT_EQ(FD_ISSET(66, const_set), 0);

  // Clear higher bits in a word first so ~__FD_MASK precedence bugs cannot
  // silently clobber lower bits that remain set in the same word.
  FD_CLR(63, &set);
  EXPECT_EQ(FD_ISSET(63, const_set), 0);
  EXPECT_NE(FD_ISSET(0, const_set), 0);
  EXPECT_NE(FD_ISSET(1, const_set), 0);
  EXPECT_NE(FD_ISSET(5, const_set), 0);

  FD_CLR(5, &set);
  EXPECT_EQ(FD_ISSET(5, const_set), 0);
  EXPECT_NE(FD_ISSET(0, const_set), 0);
  EXPECT_NE(FD_ISSET(1, const_set), 0);

  FD_CLR(127, &set);
  EXPECT_EQ(FD_ISSET(127, const_set), 0);
  EXPECT_NE(FD_ISSET(64, const_set), 0);
  EXPECT_NE(FD_ISSET(65, const_set), 0);

  FD_CLR(0, &set);
  FD_CLR(1, &set);
  FD_CLR(64, &set);
  FD_CLR(65, &set);
  FD_CLR(FD_SETSIZE / 2, &set);
  FD_CLR(FD_SETSIZE - 1, &set);

  for (int fd = 0; fd < FD_SETSIZE; ++fd)
    EXPECT_EQ(FD_ISSET(fd, const_set), 0);
}

TEST(LlvmLibcSysSelectMacrosTest, CallerIdentifierShadowing) {
  fd_set sets[2];
  FD_ZERO(&sets[0]);
  FD_ZERO(&sets[1]);
  FD_SET(0, &sets[0]);
  FD_SET(FD_SETSIZE - 1, &sets[0]);
  FD_SET(1, &sets[1]);
  FD_SET(FD_SETSIZE - 2, &sets[1]);

  for (int i = 0; i < 2; ++i)
    FD_ZERO(&sets[i]);

  for (int i = 0; i < 2; ++i)
    for (int fd = 0; fd < FD_SETSIZE; ++fd)
      EXPECT_EQ(FD_ISSET(fd, &sets[i]), 0);

  fd_set s;
  FD_ZERO(&s);
  for (int fd = 0; fd < 8; ++fd) {
    FD_SET(fd, &s);
    EXPECT_NE(FD_ISSET(fd, &s), 0);
    FD_CLR(fd, &s);
    EXPECT_EQ(FD_ISSET(fd, &s), 0);
  }
}

TEST(LlvmLibcSysSelectMacrosTest, UsableAsOneStatement) {
  fd_set s;
  int taken = 0;

  if (taken)
    taken = 1;
  else
    FD_ZERO(&s);
  EXPECT_EQ(taken, 0);

  if (!taken)
    FD_SET(3, &s);
  else
    taken = 1;
  EXPECT_NE(FD_ISSET(3, &s), 0);
  EXPECT_EQ(taken, 0);

  if (taken)
    taken = 1;
  else
    FD_CLR(3, &s);
  EXPECT_EQ(FD_ISSET(3, &s), 0);
}
