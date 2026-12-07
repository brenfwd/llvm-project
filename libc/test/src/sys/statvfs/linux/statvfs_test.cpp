//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for statvfs.
///
//===----------------------------------------------------------------------===//

#include "hdr/errno_macros.h"
#include "hdr/fcntl_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/sys_stat_macros.h"
#include "hdr/types/struct_statfs.h"
#include "include/llvm-libc-types/struct_statvfs.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"
#include "src/sys/stat/mkdirat.h"
#include "src/sys/statvfs/linux/statfs_utils.h"
#include "src/sys/statvfs/statvfs.h"
#include "src/unistd/rmdir.h"
#include "test/UnitTest/ErrnoCheckingTest.h"
#include "test/UnitTest/ErrnoSetterMatcher.h"
#include "test/UnitTest/Test.h"

using namespace LIBC_NAMESPACE::testing::ErrnoSetterMatcher;
using LlvmLibcSysStatvfsTest = LIBC_NAMESPACE::testing::ErrnoCheckingTest;

TEST_F(LlvmLibcSysStatvfsTest, StatvfsBasic) {
  struct statvfs buf;
  // The root of the file directory must always exist
  ASSERT_THAT(LIBC_NAMESPACE::statvfs("/", &buf), Succeeds());
}

TEST_F(LlvmLibcSysStatvfsTest, StatvfsInvalidPath) {
  struct statvfs buf;

  ASSERT_THAT(LIBC_NAMESPACE::statvfs("", &buf), Fails(ENOENT));

  // create the file, assert it exists, then delete it and assert it doesn't
  // exist anymore.
  constexpr const char *FILENAME = "statvfs.testdir";
  auto TEST_DIR = libc_make_test_file_path(FILENAME);

  // Always delete the folder so that we start in a consistent state.
  LIBC_NAMESPACE::rmdir(TEST_DIR);
  libc_errno = 0; // Reset errno

  ASSERT_THAT(LIBC_NAMESPACE::mkdirat(AT_FDCWD, TEST_DIR, S_IRWXU),
              Succeeds(0));

  ASSERT_THAT(LIBC_NAMESPACE::statvfs(TEST_DIR, &buf), Succeeds());

  ASSERT_THAT(LIBC_NAMESPACE::rmdir(TEST_DIR), Succeeds(0));

  ASSERT_THAT(LIBC_NAMESPACE::statvfs(TEST_DIR, &buf), Fails(ENOENT));
}

TEST_F(LlvmLibcSysStatvfsTest, StatfsToStatvfsFsidNoSignExtension) {
  struct statfs in = {};
  in.f_bsize = 4096;
  in.f_frsize = 4096;
  in.f_blocks = 1000;
  in.f_bfree = 500;
  in.f_bavail = 400;
  in.f_files = 200;
  in.f_ffree = 100;
  in.f_fsid.__val[0] = static_cast<int>(0x80001234U);
  in.f_fsid.__val[1] = static_cast<int>(0x9abcdef0U);
  in.f_namelen = 255;
  // ST_RDONLY (1) | ST_VALID (0x0020).
  in.f_flags = 0x0021;

  struct statvfs out = LIBC_NAMESPACE::statfs_utils::statfs_to_statvfs(in);
  if constexpr (sizeof(out.f_fsid) == sizeof(uint64_t)) {
    EXPECT_EQ(out.f_fsid,
              static_cast<decltype(out.f_fsid)>(0x9abcdef080001234ULL));
  } else {
    EXPECT_EQ(out.f_fsid, static_cast<decltype(out.f_fsid)>(0x80001234UL));
  }
  EXPECT_EQ(out.f_bsize, 4096UL);
  EXPECT_EQ(out.f_frsize, 4096UL);
  EXPECT_EQ(out.f_flag, 1UL);
  EXPECT_EQ(out.f_namemax, 255UL);

  struct statfs in_a = {};
  in_a.f_fsid.__val[0] = static_cast<int>(0x80001234U);
  in_a.f_fsid.__val[1] = 0x11223344;

  struct statfs in_b = {};
  in_b.f_fsid.__val[0] = static_cast<int>(0x80001234U);
  in_b.f_fsid.__val[1] = 0x55667788;

  struct statvfs out_a = LIBC_NAMESPACE::statfs_utils::statfs_to_statvfs(in_a);
  struct statvfs out_b = LIBC_NAMESPACE::statfs_utils::statfs_to_statvfs(in_b);
  if constexpr (sizeof(out_a.f_fsid) == sizeof(uint64_t)) {
    EXPECT_EQ(out_a.f_fsid,
              static_cast<decltype(out_a.f_fsid)>(0x1122334480001234ULL));
    EXPECT_EQ(out_b.f_fsid,
              static_cast<decltype(out_b.f_fsid)>(0x5566778880001234ULL));
    EXPECT_NE(out_a.f_fsid, out_b.f_fsid);
  }
}
