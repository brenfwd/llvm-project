//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// C unit tests for CMSG_* macros in sys-socket-macros.h.
///
//===----------------------------------------------------------------------===//

// Include sys-socket-macros.h before size_t is declared.
#include "include/llvm-libc-macros/sys-socket-macros.h"
#include "include/llvm-libc-types/struct_cmsghdr.h"
#include "include/llvm-libc-types/struct_msghdr.h"
#include "test/UnitTest/LibcCTest.h"

TEST(cmsg_macros) {
  int len = 1;
  int msg = 2;
  int cmsg = 3;
  (void)len;
  (void)msg;
  (void)cmsg;

  union {
    struct cmsghdr align;
    unsigned char bytes[2 * sizeof(struct cmsghdr)];
  } storage = {{0, 0, 0}};
  struct msghdr hdr;
  hdr.msg_name = (void *)0;
  hdr.msg_namelen = 0;
  hdr.msg_iov = (struct iovec *)0;
  hdr.msg_iovlen = 0;
  hdr.msg_control = storage.bytes;
  hdr.msg_controllen = sizeof(storage.bytes);
  hdr.msg_flags = 0;

  struct cmsghdr *first = CMSG_FIRSTHDR(&hdr);
  ASSERT_TRUE(first == (struct cmsghdr *)storage.bytes);
  EXPECT_TRUE(CMSG_NXTHDR(&hdr, (void *)0) == first);
  EXPECT_TRUE(CMSG_NXTHDR(&hdr, 0) == first);
  EXPECT_TRUE(CMSG_NXTHDR(&hdr, first) == (struct cmsghdr *)0);

  first->cmsg_len = ~(size_t)0;
  EXPECT_TRUE(CMSG_NXTHDR(&hdr, first) == (struct cmsghdr *)0);

  first->cmsg_len = sizeof(struct cmsghdr);
  EXPECT_TRUE(CMSG_NXTHDR(&hdr, first) == first + 1);
}
