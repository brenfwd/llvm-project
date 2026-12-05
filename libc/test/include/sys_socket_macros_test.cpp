//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for Linux socket timeout and timestamp macros.
///
//===----------------------------------------------------------------------===//

#include "test/UnitTest/Test.h"

#if defined(__linux__) && !defined(__parisc__) && !defined(__alpha__) &&       \
    !defined(__sparc__) && !defined(__powerpc__) && !defined(__mips__)
#include "include/llvm-libc-macros/sys-socket-macros.h"
TEST(LlvmLibcSysSocketMacrosTest, TimeoutAndTimestampOptions) {
  EXPECT_EQ(SO_RCVTIMEO_OLD, 20);
  EXPECT_EQ(SO_SNDTIMEO_OLD, 21);
  EXPECT_EQ(SO_TIMESTAMP_OLD, 29);
  EXPECT_EQ(SO_TIMESTAMPNS_OLD, 35);
  EXPECT_EQ(SO_TIMESTAMPING_OLD, 37);

  EXPECT_EQ(SO_TIMESTAMP_NEW, 63);
  EXPECT_EQ(SO_TIMESTAMPNS_NEW, 64);
  EXPECT_EQ(SO_TIMESTAMPING_NEW, 65);
  EXPECT_EQ(SO_RCVTIMEO_NEW, 66);
  EXPECT_EQ(SO_SNDTIMEO_NEW, 67);

#if (defined(__SIZEOF_LONG__) && __SIZEOF_LONG__ == 8) ||                      \
    (defined(__x86_64__) && defined(__ILP32__))
  EXPECT_EQ(SO_RCVTIMEO, SO_RCVTIMEO_OLD);
  EXPECT_EQ(SO_SNDTIMEO, SO_SNDTIMEO_OLD);
  EXPECT_EQ(SO_TIMESTAMP, SO_TIMESTAMP_OLD);
  EXPECT_EQ(SO_TIMESTAMPNS, SO_TIMESTAMPNS_OLD);
  EXPECT_EQ(SO_TIMESTAMPING, SO_TIMESTAMPING_OLD);
#else
  EXPECT_EQ(SO_RCVTIMEO, SO_RCVTIMEO_NEW);
  EXPECT_EQ(SO_SNDTIMEO, SO_SNDTIMEO_NEW);
  EXPECT_EQ(SO_TIMESTAMP, SO_TIMESTAMP_NEW);
  EXPECT_EQ(SO_TIMESTAMPNS, SO_TIMESTAMPNS_NEW);
  EXPECT_EQ(SO_TIMESTAMPING, SO_TIMESTAMPING_NEW);
#endif

  EXPECT_EQ(SCM_TIMESTAMP, SO_TIMESTAMP);
  EXPECT_EQ(SCM_TIMESTAMPNS, SO_TIMESTAMPNS);
  EXPECT_EQ(SCM_TIMESTAMPING, SO_TIMESTAMPING);
}
#endif
