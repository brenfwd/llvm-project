//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for functions in termios.h.
///
//===----------------------------------------------------------------------===//

#include "hdr/errno_macros.h"
#include "hdr/fcntl_macros.h"
#include "hdr/termios_macros.h"
#include "hdr/types/speed_t.h"
#include "hdr/types/struct_termios.h"
#include "hdr/types/tcflag_t.h"
#include "src/__support/CPP/scope.h"
#include "src/__support/libc_errno.h"
#include "src/fcntl/open.h"
#include "src/termios/cfgetispeed.h"
#include "src/termios/cfgetospeed.h"
#include "src/termios/cfsetispeed.h"
#include "src/termios/cfsetospeed.h"
#include "src/termios/tcgetattr.h"
#include "src/termios/tcgetsid.h"
#include "src/termios/tcsetattr.h"
#include "src/unistd/close.h"
#include "test/UnitTest/ErrnoCheckingTest.h"
#include "test/UnitTest/ErrnoSetterMatcher.h"
#include "test/UnitTest/Test.h"

using LlvmLibcTermiosTest = LIBC_NAMESPACE::testing::ErrnoCheckingTest;
using namespace LIBC_NAMESPACE::testing::ErrnoSetterMatcher;

// Linux asm-generic CBAUDEX / BOTHER bit (0x1000); full-build
// linux/termios-macros.h spells this macro CBAUDX whereas host overlay headers
// define CBAUDEX.
constexpr speed_t KERNEL_BOTHER = 0010000;

// We just list a bunch of smoke tests here as it is not possible to
// test functionality at the least because we want to run the tests
// from ninja/make which change the terminal behavior.

TEST_F(LlvmLibcTermiosTest, SpeedSmokeTest) {
  termios t;
  ASSERT_THAT(LIBC_NAMESPACE::cfsetispeed(&t, B50), Succeeds(0));
  ASSERT_EQ(LIBC_NAMESPACE::cfgetispeed(&t), speed_t(B50));
  ASSERT_THAT(LIBC_NAMESPACE::cfsetospeed(&t, B75), Succeeds(0));
  ASSERT_EQ(LIBC_NAMESPACE::cfgetospeed(&t), speed_t(B75));

  ASSERT_THAT(LIBC_NAMESPACE::cfsetispeed(&t, ~CBAUD), Fails(EINVAL));
  ASSERT_THAT(LIBC_NAMESPACE::cfsetospeed(&t, ~CBAUD), Fails(EINVAL));
  ASSERT_THAT(LIBC_NAMESPACE::cfsetispeed(&t, 12345), Fails(EINVAL));
  ASSERT_THAT(LIBC_NAMESPACE::cfsetospeed(&t, 12345), Fails(EINVAL));
  ASSERT_THAT(LIBC_NAMESPACE::cfsetispeed(&t, KERNEL_BOTHER), Fails(EINVAL));
  ASSERT_THAT(LIBC_NAMESPACE::cfsetospeed(&t, KERNEL_BOTHER), Fails(EINVAL));
#if B50 != 1
  ASSERT_THAT(LIBC_NAMESPACE::cfsetispeed(&t, 1), Fails(EINVAL));
  ASSERT_THAT(LIBC_NAMESPACE::cfsetospeed(&t, 1), Fails(EINVAL));
#endif
}

TEST_F(LlvmLibcTermiosTest, GetAttrSmokeTest) {
  termios t;
  int fd = LIBC_NAMESPACE::open("/dev/tty", O_RDONLY);
  if (fd < 0) {
    // When /dev/tty is not available, no point continuing
    libc_errno = 0;
    return;
  }
  ASSERT_ERRNO_SUCCESS();
  ASSERT_THAT(LIBC_NAMESPACE::tcgetattr(fd, &t), Succeeds(0));
  ASSERT_THAT(LIBC_NAMESPACE::close(fd), Succeeds(0));
}

TEST_F(LlvmLibcTermiosTest, TcGetSidSmokeTest) {
  int fd = LIBC_NAMESPACE::open("/dev/tty", O_RDONLY);
  if (fd < 0) {
    // When /dev/tty is not available, no point continuing
    libc_errno = 0;
    return;
  }
  ASSERT_ERRNO_SUCCESS();
  ASSERT_THAT(LIBC_NAMESPACE::tcgetsid(fd),
              returns(GT(pid_t(0))).with_errno(EQ(0)));
  ASSERT_THAT(LIBC_NAMESPACE::close(fd), Succeeds(0));
}

TEST_F(LlvmLibcTermiosTest, SplitSpeedTest) {
  int fd = LIBC_NAMESPACE::open("/dev/ptmx", O_RDWR);
  if (fd < 0) {
    // Gracefully skip if /dev/ptmx is not available
    libc_errno = 0;
    return;
  }
  ASSERT_ERRNO_SUCCESS();
  LIBC_NAMESPACE::cpp::scope_exit close_fd(
      [&] { EXPECT_THAT(LIBC_NAMESPACE::close(fd), Succeeds(0)); });

  termios t;
  ASSERT_THAT(LIBC_NAMESPACE::tcgetattr(fd, &t), Succeeds(0));

  // 1. Test setting split speeds.
  ASSERT_THAT(LIBC_NAMESPACE::cfsetispeed(&t, B50), Succeeds(0));
  ASSERT_THAT(LIBC_NAMESPACE::cfsetospeed(&t, B75), Succeeds(0));
  ASSERT_THAT(LIBC_NAMESPACE::tcsetattr(fd, TCSANOW, &t), Succeeds(0));

  termios t2;
  ASSERT_THAT(LIBC_NAMESPACE::tcgetattr(fd, &t2), Succeeds(0));
  ASSERT_EQ(LIBC_NAMESPACE::cfgetispeed(&t2), speed_t(B50));
  ASSERT_EQ(LIBC_NAMESPACE::cfgetospeed(&t2), speed_t(B75));
  EXPECT_NE(t2.c_cflag & static_cast<tcflag_t>(CIBAUD), tcflag_t(0));

  // 2. Test input speed 0 fallback.
  ASSERT_THAT(LIBC_NAMESPACE::cfsetispeed(&t2, 0), Succeeds(0));
  ASSERT_THAT(LIBC_NAMESPACE::tcsetattr(fd, TCSANOW, &t2), Succeeds(0));

  termios t3;
  ASSERT_THAT(LIBC_NAMESPACE::tcgetattr(fd, &t3), Succeeds(0));
  ASSERT_EQ(LIBC_NAMESPACE::cfgetospeed(&t3), speed_t(B75));
  // Under POSIX, if input speed was set to 0, it must be the same as output
  // speed.
  ASSERT_EQ(LIBC_NAMESPACE::cfgetispeed(&t3), speed_t(B75));
  EXPECT_EQ(t3.c_cflag & static_cast<tcflag_t>(CIBAUD), tcflag_t(0));

  // Verify equal non-zero speeds leave CIBAUD zero and preserve c_cflag.
  ASSERT_THAT(LIBC_NAMESPACE::cfsetispeed(&t3, B9600), Succeeds(0));
  ASSERT_THAT(LIBC_NAMESPACE::cfsetospeed(&t3, B9600), Succeeds(0));
  ASSERT_THAT(LIBC_NAMESPACE::tcsetattr(fd, TCSANOW, &t3), Succeeds(0));

  termios t_eq;
  ASSERT_THAT(LIBC_NAMESPACE::tcgetattr(fd, &t_eq), Succeeds(0));
  EXPECT_EQ(t_eq.c_cflag, t3.c_cflag);
  EXPECT_EQ(LIBC_NAMESPACE::cfgetispeed(&t_eq), speed_t(B9600));
  EXPECT_EQ(LIBC_NAMESPACE::cfgetospeed(&t_eq), speed_t(B9600));

  // Verify invalid speed fields fail with EINVAL without corrupting c_cflag.
  termios bad = t_eq;
  bad.c_ospeed = KERNEL_BOTHER;
  ASSERT_THAT(LIBC_NAMESPACE::tcsetattr(fd, TCSANOW, &bad), Fails(EINVAL));
  bad = t_eq;
  bad.c_ispeed = KERNEL_BOTHER;
  ASSERT_THAT(LIBC_NAMESPACE::tcsetattr(fd, TCSANOW, &bad), Fails(EINVAL));
  bad = t_eq;
  bad.c_ospeed = ~speed_t(0);
  ASSERT_THAT(LIBC_NAMESPACE::tcsetattr(fd, TCSANOW, &bad), Fails(EINVAL));
  bad = t_eq;
  bad.c_ispeed = ~speed_t(0);
  ASSERT_THAT(LIBC_NAMESPACE::tcsetattr(fd, TCSANOW, &bad), Fails(EINVAL));

  termios t4;
  ASSERT_THAT(LIBC_NAMESPACE::tcgetattr(fd, &t4), Succeeds(0));
  EXPECT_EQ(t4.c_cflag, t_eq.c_cflag);
}
