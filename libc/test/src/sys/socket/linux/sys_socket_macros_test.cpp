//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for CMSG_* macros in sys-socket-macros.h.
///
//===----------------------------------------------------------------------===//

#include "include/llvm-libc-macros/sys-socket-macros.h"
#include "include/llvm-libc-types/size_t.h"
#include "include/llvm-libc-types/struct_cmsghdr.h"
#include "include/llvm-libc-types/struct_msghdr.h"
#include "src/__support/CPP/limits.h"
#include "test/UnitTest/Test.h"

TEST(LlvmLibcSysSocketMacrosTest, CmsgNxthdrBoundsAndNull) {
  // Shadow former unreserved macro parameter names.
  const int len = -1;
  const int msg = -2;
  const int cmsg = -3;
  (void)len;
  (void)msg;
  (void)cmsg;

  alignas(struct cmsghdr) unsigned char buf[2 * sizeof(struct cmsghdr)] = {};
  struct msghdr hdr = {};
  hdr.msg_control = buf;
  hdr.msg_controllen = sizeof(buf);

  struct cmsghdr *first = CMSG_FIRSTHDR(&hdr);
  ASSERT_EQ(first, reinterpret_cast<struct cmsghdr *>(buf));
  EXPECT_EQ(CMSG_NXTHDR(&hdr, nullptr), first);
  EXPECT_EQ(CMSG_NXTHDR(&hdr, 0), first);

  first->cmsg_len = 0;
  EXPECT_EQ(CMSG_NXTHDR(&hdr, first), nullptr);

  first->cmsg_len = sizeof(struct cmsghdr) - 1;
  EXPECT_EQ(CMSG_NXTHDR(&hdr, first), nullptr);

  first->cmsg_len = 0x1000;
  EXPECT_EQ(CMSG_NXTHDR(&hdr, first), nullptr);

  constexpr size_t MAX_SIZE =
      LIBC_NAMESPACE::cpp::numeric_limits<size_t>::max();
  first->cmsg_len = MAX_SIZE;
  EXPECT_EQ(CMSG_NXTHDR(&hdr, first), nullptr);
  first->cmsg_len = MAX_SIZE - sizeof(size_t) + 1;
  EXPECT_EQ(CMSG_NXTHDR(&hdr, first), nullptr);
  first->cmsg_len = MAX_SIZE - sizeof(struct cmsghdr) + 1;
  EXPECT_EQ(CMSG_NXTHDR(&hdr, first), nullptr);

  first->cmsg_len = sizeof(struct cmsghdr);
  struct cmsghdr *second = CMSG_NXTHDR(&hdr, first);
  ASSERT_EQ(second, first + 1);
  second->cmsg_len = sizeof(struct cmsghdr);
  EXPECT_EQ(CMSG_NXTHDR(&hdr, second), nullptr);

  struct msghdr empty_hdr = {};
  EXPECT_EQ(CMSG_FIRSTHDR(&empty_hdr), nullptr);
  EXPECT_EQ(CMSG_NXTHDR(&empty_hdr, nullptr), nullptr);
  EXPECT_EQ(CMSG_NXTHDR(&empty_hdr, first), nullptr);
}
