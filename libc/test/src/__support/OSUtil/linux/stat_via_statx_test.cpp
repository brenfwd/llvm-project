//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for Linux stat_via_statx support.
///
//===----------------------------------------------------------------------===//

#include "hdr/fcntl_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/sys_stat_macros.h"
#include "hdr/types/dev_t.h"
#include "hdr/types/mode_t.h"
#include "hdr/types/struct_stat.h"
#include "src/__support/CPP/scope.h"
#include "src/__support/OSUtil/linux/stat/kernel_statx_types.h"
#include "src/__support/OSUtil/linux/stat/stat_via_statx.h"
#include "src/__support/error_or.h"
#include "src/fcntl/open.h"
#include "src/sys/stat/stat.h"
#include "src/sys/sysmacros/major.h"
#include "src/sys/sysmacros/makedev.h"
#include "src/sys/sysmacros/minor.h"
#include "src/unistd/close.h"
#include "src/unistd/unlink.h"
#include "test/UnitTest/ErrnoCheckingTest.h"
#include "test/UnitTest/ErrnoSetterMatcher.h"
#include "test/UnitTest/Test.h"

using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::EQ;
using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::GE;
using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::returns;
using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::Succeeds;
using LlvmLibcStatViaStatxTest = LIBC_NAMESPACE::testing::ErrnoCheckingTest;

static_assert(LIBC_NAMESPACE::internal::encode_dev(0U, 259U) !=
              LIBC_NAMESPACE::internal::encode_dev(1U, 3U));
constexpr dev_t SDA1_DEV = LIBC_NAMESPACE::internal::encode_dev(8U, 1U);
static_assert(LIBC_NAMESPACE::internal::encode_dev(0U, 2049U) != SDA1_DEV);

static constexpr struct stat make_stat_with_devs(uint32_t dev_maj,
                                                 uint32_t dev_min,
                                                 uint32_t rdev_maj,
                                                 uint32_t rdev_min) {
  LIBC_NAMESPACE::internal::kernel_statx_buf xbuf = {};
  xbuf.stx_dev_major = dev_maj;
  xbuf.stx_dev_minor = dev_min;
  xbuf.stx_rdev_major = rdev_maj;
  xbuf.stx_rdev_minor = rdev_min;

  struct stat st = {};
  LIBC_NAMESPACE::internal::statx_to_stat(xbuf, &st);
  return st;
}

TEST_F(LlvmLibcStatViaStatxTest, LiveDeviceParity) {
  const auto FILE_PATH = libc_make_test_file_path("stat_via_statx_dev.test");

  int fd = LIBC_NAMESPACE::open(FILE_PATH, O_CREAT | O_RDWR | O_TRUNC, S_IRWXU);
  ASSERT_THAT(fd, returns(GE(0)).with_errno(EQ(0)));
  LIBC_NAMESPACE::cpp::scope_exit cleanup_file(
      [&] { EXPECT_THAT(LIBC_NAMESPACE::unlink(FILE_PATH), Succeeds(0)); });
  ASSERT_THAT(LIBC_NAMESPACE::close(fd), Succeeds(0));

  struct stat st = {};
  ASSERT_THAT(LIBC_NAMESPACE::stat(FILE_PATH, &st), Succeeds(0));

  struct stat stx_st = {};
  LIBC_NAMESPACE::ErrorOr<void> stx_res =
      LIBC_NAMESPACE::internal::stat_via_statx(AT_FDCWD, FILE_PATH, 0, &stx_st);
  ASSERT_TRUE(stx_res.has_value());
  EXPECT_EQ(stx_st.st_dev, st.st_dev);
  EXPECT_EQ(stx_st.st_ino, st.st_ino);
  EXPECT_EQ(stx_st.st_mode, st.st_mode);
  EXPECT_EQ(stx_st.st_size, st.st_size);

  struct stat null_st = {};
  LIBC_NAMESPACE::ErrorOr<void> null_res =
      LIBC_NAMESPACE::internal::stat_via_statx(AT_FDCWD, "/dev/null", 0,
                                               &null_st);
  ASSERT_TRUE(null_res.has_value());
  EXPECT_EQ(static_cast<mode_t>(null_st.st_mode & S_IFMT),
            static_cast<mode_t>(S_IFCHR));
  EXPECT_EQ(null_st.st_rdev, LIBC_NAMESPACE::makedev(1U, 3U));
  EXPECT_EQ(LIBC_NAMESPACE::major(null_st.st_rdev), 1U);
  EXPECT_EQ(LIBC_NAMESPACE::minor(null_st.st_rdev), 3U);
}

TEST_F(LlvmLibcStatViaStatxTest, ExtendedDeviceEncoding) {
  // Verify minor >= 256 does not clobber major: (0, 259) tmpfs/overlayfs mount
  // must not collide with (1, 3) (/dev/null).
  struct stat tmpfs_st = make_stat_with_devs(0U, 259U, 0U, 259U);
  EXPECT_EQ(tmpfs_st.st_dev, LIBC_NAMESPACE::makedev(0U, 259U));
  EXPECT_EQ(LIBC_NAMESPACE::major(tmpfs_st.st_dev), 0U);
  EXPECT_EQ(LIBC_NAMESPACE::minor(tmpfs_st.st_dev), 259U);
  EXPECT_NE(tmpfs_st.st_dev, LIBC_NAMESPACE::makedev(1U, 3U));
  EXPECT_EQ(tmpfs_st.st_rdev, LIBC_NAMESPACE::makedev(0U, 259U));
  EXPECT_NE(tmpfs_st.st_rdev, LIBC_NAMESPACE::makedev(1U, 3U));

  // Verify (259, 256) NVMe partition does not collide with (259, 0)
  // (/dev/nvme0n1).
  struct stat nvme_st = make_stat_with_devs(259U, 256U, 259U, 256U);
  EXPECT_EQ(nvme_st.st_dev, LIBC_NAMESPACE::makedev(259U, 256U));
  EXPECT_EQ(LIBC_NAMESPACE::major(nvme_st.st_dev), 259U);
  EXPECT_EQ(LIBC_NAMESPACE::minor(nvme_st.st_dev), 256U);
  EXPECT_NE(nvme_st.st_dev, LIBC_NAMESPACE::makedev(259U, 0U));
  EXPECT_EQ(nvme_st.st_rdev, LIBC_NAMESPACE::makedev(259U, 256U));
  EXPECT_NE(nvme_st.st_rdev, LIBC_NAMESPACE::makedev(259U, 0U));

  // Verify extended major >= 4096 and full 32-bit major/minor round-trip
  // independently for st_dev and st_rdev.
  struct stat zero_st = make_stat_with_devs(0U, 0U, 1U, 3U);
  EXPECT_EQ(zero_st.st_dev, LIBC_NAMESPACE::makedev(0U, 0U));
  EXPECT_EQ(LIBC_NAMESPACE::major(zero_st.st_dev), 0U);
  EXPECT_EQ(LIBC_NAMESPACE::minor(zero_st.st_dev), 0U);
  EXPECT_EQ(zero_st.st_rdev, LIBC_NAMESPACE::makedev(1U, 3U));
  EXPECT_EQ(LIBC_NAMESPACE::major(zero_st.st_rdev), 1U);
  EXPECT_EQ(LIBC_NAMESPACE::minor(zero_st.st_rdev), 3U);

  struct stat boundary_st = make_stat_with_devs(0U, 256U, 4096U, 0U);
  EXPECT_EQ(boundary_st.st_dev, LIBC_NAMESPACE::makedev(0U, 256U));
  EXPECT_EQ(LIBC_NAMESPACE::major(boundary_st.st_dev), 0U);
  EXPECT_EQ(LIBC_NAMESPACE::minor(boundary_st.st_dev), 256U);
  EXPECT_EQ(boundary_st.st_rdev, LIBC_NAMESPACE::makedev(4096U, 0U));
  EXPECT_EQ(LIBC_NAMESPACE::major(boundary_st.st_rdev), 4096U);
  EXPECT_EQ(LIBC_NAMESPACE::minor(boundary_st.st_rdev), 0U);

  struct stat mixed_st =
      make_stat_with_devs(0x12345U, 0x6789aU, 0xabcdeU, 0xf0123U);
  EXPECT_EQ(mixed_st.st_dev, LIBC_NAMESPACE::makedev(0x12345U, 0x6789aU));
  EXPECT_EQ(LIBC_NAMESPACE::major(mixed_st.st_dev), 0x12345U);
  EXPECT_EQ(LIBC_NAMESPACE::minor(mixed_st.st_dev), 0x6789aU);
  EXPECT_EQ(mixed_st.st_rdev, LIBC_NAMESPACE::makedev(0xabcdeU, 0xf0123U));
  EXPECT_EQ(LIBC_NAMESPACE::major(mixed_st.st_rdev), 0xabcdeU);
  EXPECT_EQ(LIBC_NAMESPACE::minor(mixed_st.st_rdev), 0xf0123U);

  struct stat max_st =
      make_stat_with_devs(0xffffffffU, 0xffffffffU, 0x80000000U, 0x00000100U);
  EXPECT_EQ(max_st.st_dev, LIBC_NAMESPACE::makedev(0xffffffffU, 0xffffffffU));
  EXPECT_EQ(LIBC_NAMESPACE::major(max_st.st_dev), 0xffffffffU);
  EXPECT_EQ(LIBC_NAMESPACE::minor(max_st.st_dev), 0xffffffffU);
  EXPECT_EQ(max_st.st_rdev, LIBC_NAMESPACE::makedev(0x80000000U, 0x00000100U));
  EXPECT_EQ(LIBC_NAMESPACE::major(max_st.st_rdev), 0x80000000U);
  EXPECT_EQ(LIBC_NAMESPACE::minor(max_st.st_rdev), 0x00000100U);
}
