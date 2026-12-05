//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for isatty.
///
//===----------------------------------------------------------------------===//

#include "hdr/sys_stat_macros.h"
#include "src/fcntl/open.h"
#include "src/unistd/close.h"
#include "src/unistd/isatty.h"
#include "test/UnitTest/ErrnoCheckingTest.h"
#include "test/UnitTest/ErrnoSetterMatcher.h"
#include "test/UnitTest/Test.h"

#ifdef __linux__
#include "hdr/fcntl_macros.h"
#include "hdr/sys_ioctl_macros.h"
#include "src/__support/CPP/scope.h"
#include "src/__support/CPP/stringstream.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/ioctl.h"
#include "src/__support/error_or.h"
#endif // __linux__

using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::Fails;
using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::Succeeds;
using LlvmLibcIsATTYTest = LIBC_NAMESPACE::testing::ErrnoCheckingTest;

TEST_F(LlvmLibcIsATTYTest, StdInOutTests) {
  // If stdin is connected to a terminal, assume that all of the standard i/o
  // fds are.
  if (LIBC_NAMESPACE::isatty(0)) {
    EXPECT_THAT(LIBC_NAMESPACE::isatty(0), Succeeds(1)); // stdin
    EXPECT_THAT(LIBC_NAMESPACE::isatty(1), Succeeds(1)); // stdout
    EXPECT_THAT(LIBC_NAMESPACE::isatty(2), Succeeds(1)); // stderr
  } else {
    EXPECT_THAT(LIBC_NAMESPACE::isatty(0), Fails(ENOTTY, 0)); // stdin
    EXPECT_THAT(LIBC_NAMESPACE::isatty(1), Fails(ENOTTY, 0)); // stdout
    EXPECT_THAT(LIBC_NAMESPACE::isatty(2), Fails(ENOTTY, 0)); // stderr
  }
}

TEST_F(LlvmLibcIsATTYTest, BadFdTest) {
  EXPECT_THAT(LIBC_NAMESPACE::isatty(-1), Fails(EBADF, 0)); // invalid fd
}

TEST_F(LlvmLibcIsATTYTest, DevTTYTest) {
  constexpr const char *FILENAME = "/dev/tty";
  auto TTY_FILE = libc_make_test_file_path(FILENAME);
  int fd = LIBC_NAMESPACE::open(TTY_FILE, O_RDONLY);
  if (fd > 0) {
    ASSERT_ERRNO_SUCCESS();
    EXPECT_THAT(LIBC_NAMESPACE::isatty(fd), Succeeds(1));
    ASSERT_THAT(LIBC_NAMESPACE::close(fd), Succeeds(0));
  } else {
    ASSERT_ERRNO_FAILURE();
  }
}

TEST_F(LlvmLibcIsATTYTest, FileTest) {
  constexpr const char *FILENAME = "isatty.test";
  auto TEST_FILE = libc_make_test_file_path(FILENAME);
  int fd = LIBC_NAMESPACE::open(TEST_FILE, O_WRONLY | O_CREAT, S_IRWXU);
  ASSERT_ERRNO_SUCCESS();
  ASSERT_GT(fd, 0);
  EXPECT_THAT(LIBC_NAMESPACE::isatty(fd), Fails(ENOTTY, 0));
  ASSERT_THAT(LIBC_NAMESPACE::close(fd), Succeeds(0));
}

#ifdef __linux__
TEST_F(LlvmLibcIsATTYTest, PseudoTerminalTest) {
  int master_fd = LIBC_NAMESPACE::open("/dev/ptmx", O_RDWR | O_NOCTTY);
  if (master_fd < 0) {
    // LibcTest has no skip status; return cleanly if /dev/ptmx is unavailable.
    ASSERT_ERRNO_FAILURE();
    return;
  }
  ASSERT_ERRNO_SUCCESS();
  LIBC_NAMESPACE::cpp::scope_exit close_master(
      [&] { EXPECT_THAT(LIBC_NAMESPACE::close(master_fd), Succeeds(0)); });

  EXPECT_THAT(LIBC_NAMESPACE::isatty(master_fd), Succeeds(1));

  int unlock = 0;
  auto unlock_res =
      LIBC_NAMESPACE::linux_syscalls::ioctl(master_fd, TIOCSPTLCK, &unlock);
  ASSERT_TRUE(unlock_res.has_value());

  unsigned int pty_num = 0;
  auto ptn_res =
      LIBC_NAMESPACE::linux_syscalls::ioctl(master_fd, TIOCGPTN, &pty_num);
  ASSERT_TRUE(ptn_res.has_value());

  char pts_path[32] = {};
  LIBC_NAMESPACE::cpp::StringStream path_stream(pts_path);
  path_stream << "/dev/pts/" << pty_num
              << LIBC_NAMESPACE::cpp::StringStream::ENDS;
  ASSERT_FALSE(path_stream.overflow());

  int slave_fd = LIBC_NAMESPACE::open(pts_path, O_RDWR | O_NOCTTY);
  if (slave_fd < 0) {
    // Return cleanly if /dev/pts/<n> is inaccessible in this environment.
    ASSERT_ERRNO_FAILURE();
    return;
  }
  ASSERT_ERRNO_SUCCESS();
  LIBC_NAMESPACE::cpp::scope_exit close_slave(
      [&] { EXPECT_THAT(LIBC_NAMESPACE::close(slave_fd), Succeeds(0)); });

  EXPECT_THAT(LIBC_NAMESPACE::isatty(slave_fd), Succeeds(1));
}
#endif // __linux__
