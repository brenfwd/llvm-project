//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for NetlinkSocket.
///
//===----------------------------------------------------------------------===//

#include "hdr/errno_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/sys_socket_macros.h"
#include "hdr/types/sa_family_t.h"
#include "hdr/types/size_t.h"
#include "hdr/types/socklen_t.h"
#include "hdr/types/ssize_t.h"
#include "src/__support/CPP/span.h"
#include "src/__support/CPP/string_view.h"
#include "src/__support/CPP/tuple.h"
#include "src/__support/error_or.h"
#include "src/__support/fixedvector.h"
#include "src/__support/macros/config.h"
#include "src/__support/net/linux/netlink.h"
#include "test/UnitTest/Test.h"
#include "test/src/__support/net/linux/netlink_test_support.h"

#include <linux/if_link.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>

using LIBC_NAMESPACE::Error;
using LIBC_NAMESPACE::ErrorOr;
using LIBC_NAMESPACE::FixedVector;
using LIBC_NAMESPACE::cpp::get;
using LIBC_NAMESPACE::cpp::span;
using LIBC_NAMESPACE::cpp::string_view;
using LIBC_NAMESPACE::net::DumpResult;
using LIBC_NAMESPACE::net::for_each_rtattr;
using LIBC_NAMESPACE::net::get_nlmsg_header;
using LIBC_NAMESPACE::net::NetlinkSocket;
using LIBC_NAMESPACE::net::parse_ifname;
using LIBC_NAMESPACE::testing::AttrString;
using LIBC_NAMESPACE::testing::build_nlmsg_done_packet;
using LIBC_NAMESPACE::testing::build_nlmsg_packet;
using LIBC_NAMESPACE::testing::FakeNetworkSyscallPolicy;
using LIBC_NAMESPACE::testing::FakeNetworkSyscallPolicyData;

namespace {

using AttrName = AttrString<IFLA_IFNAME>;

struct SeenLink {
  int index = 0;
  char name[16] = {};
};

struct LlvmLibcNetlinkSocketTest : public LIBC_NAMESPACE::testing::Test {
  static constexpr int FAKE_SOCKET = 47;
  static FakeNetworkSyscallPolicyData policy_data;
  using Policy = FakeNetworkSyscallPolicy<&policy_data>;
  using Socket = NetlinkSocket<Policy>;

  void SetUp() override {
    Test::SetUp();
    policy_data = {};
  }
};

} // namespace

FakeNetworkSyscallPolicyData LlvmLibcNetlinkSocketTest::policy_data;

template <typename... Attrs>
static size_t build_link_packet(uint8_t *buf, int index,
                                const Attrs &...attrs) {
  struct ifinfomsg ifm = {};
  ifm.ifi_family = AF_UNSPEC;
  ifm.ifi_index = index;
  return build_nlmsg_packet(buf, RTM_NEWLINK, ifm, attrs...);
}

static ErrorOr<DumpResult>
run_link_dump(NetlinkSocket<LlvmLibcNetlinkSocketTest::Policy> &sock,
              FixedVector<SeenLink, 8> &seen) {
  struct ifinfomsg req = {};
  req.ifi_family = AF_UNSPEC;
  return sock.dump(RTM_GETLINK, req, RTM_NEWLINK,
                   [&seen](struct nlmsghdr &nh) -> ErrorOr<void> {
                     auto *ifm = get_nlmsg_header<struct ifinfomsg>(nh);
                     if (ifm == nullptr)
                       return Error(EIO);
                     SeenLink entry = {};
                     entry.index = ifm->ifi_index;
                     for_each_rtattr(
                         IFLA_RTA(ifm), IFLA_PAYLOAD(&nh),
                         [&entry](uint16_t type, span<const uint8_t> payload) {
                           if (type != IFLA_IFNAME)
                             return;
                           string_view name = parse_ifname(payload);
                           for (size_t i = 0; i < name.size(); ++i)
                             entry.name[i] = name[i];
                           entry.name[name.size()] = '\0';
                         });
                     seen.push_back(entry);
                     return {};
                   });
}

TEST_F(LlvmLibcNetlinkSocketTest, SkipsNonKernelDatagrams) {
  policy_data.socket_results.push_back(FAKE_SOCKET);
  Socket sock;
  ASSERT_TRUE(sock.open().has_value());

  alignas(struct nlmsghdr) uint8_t peer_buf[512];
  size_t peer_len = build_link_packet(peer_buf, 9, AttrName{"peer0"});
  peer_len += build_nlmsg_done_packet(peer_buf + peer_len);

  alignas(struct nlmsghdr) uint8_t kernel_buf[512];
  size_t kernel_len = build_link_packet(kernel_buf, 1, AttrName{"lo"});
  kernel_len += build_nlmsg_done_packet(kernel_buf + kernel_len);

  // Non-zero nl_pid, truncated sockaddr_nl length, and non-AF_NETLINK family
  // are skipped before reading the kernel response.
  policy_data.recv_sender_pids.push_back(1234u);
  policy_data.recv_addr_lengths.push_back(
      static_cast<socklen_t>(sizeof(struct sockaddr_nl)));
  policy_data.recv_addr_families.push_back(AF_NETLINK);
  policy_data.recv_results.push_back(span<const uint8_t>(peer_buf, peer_len));

  policy_data.recv_sender_pids.push_back(0u);
  policy_data.recv_addr_lengths.push_back(
      static_cast<socklen_t>(sizeof(struct sockaddr_nl) - 1));
  policy_data.recv_addr_families.push_back(AF_NETLINK);
  policy_data.recv_results.push_back(span<const uint8_t>(peer_buf, peer_len));

  policy_data.recv_sender_pids.push_back(0u);
  policy_data.recv_addr_lengths.push_back(
      static_cast<socklen_t>(sizeof(struct sockaddr_nl)));
  policy_data.recv_addr_families.push_back(AF_UNIX);
  policy_data.recv_results.push_back(span<const uint8_t>(peer_buf, peer_len));

  policy_data.recv_sender_pids.push_back(0u);
  policy_data.recv_results.push_back(
      span<const uint8_t>(kernel_buf, kernel_len));

  FixedVector<SeenLink, 8> seen;
  ErrorOr<DumpResult> res = run_link_dump(sock, seen);
  ASSERT_TRUE(res.has_value());
  ASSERT_EQ(*res, DumpResult::Complete);
  ASSERT_EQ(seen.size(), size_t(1));
  ASSERT_EQ(seen[0].index, 1);
  ASSERT_STREQ(seen[0].name, "lo");

  ASSERT_EQ(policy_data.recv_calls.size(), size_t(4));
  for (size_t i = 0; i < policy_data.recv_calls.size(); ++i) {
    ASSERT_EQ(get<0>(policy_data.recv_calls[i]), FAKE_SOCKET);
    ASSERT_EQ(get<2>(policy_data.recv_calls[i]), static_cast<int>(MSG_TRUNC));
  }
  ASSERT_TRUE(sock.close().has_value());
}

TEST_F(LlvmLibcNetlinkSocketTest, SkippedDatagramLimitReturnsEagain) {
  policy_data.socket_results.push_back(FAKE_SOCKET);
  Socket sock;
  ASSERT_TRUE(sock.open().has_value());

  alignas(struct nlmsghdr) uint8_t peer_buf[256];
  size_t peer_len = build_link_packet(peer_buf, 9, AttrName{"peer0"});
  peer_len += build_nlmsg_done_packet(peer_buf + peer_len);

  constexpr size_t SKIPPED_COUNT = 65;
  for (size_t i = 0; i < SKIPPED_COUNT; ++i) {
    policy_data.recv_sender_pids.push_back(777u);
    policy_data.recv_results.push_back(span<const uint8_t>(peer_buf, peer_len));
  }

  FixedVector<SeenLink, 8> seen;
  ErrorOr<DumpResult> res = run_link_dump(sock, seen);
  ASSERT_FALSE(res.has_value());
  ASSERT_EQ(res.error(), EAGAIN);
  ASSERT_TRUE(seen.empty());
  ASSERT_EQ(policy_data.recv_calls.size(), SKIPPED_COUNT);
  ASSERT_EQ(policy_data.close_calls.size(), size_t(1));
  ASSERT_EQ(policy_data.close_calls[0], FAKE_SOCKET);

  ErrorOr<DumpResult> retry = run_link_dump(sock, seen);
  ASSERT_FALSE(retry.has_value());
  ASSERT_EQ(retry.error(), EBADF);
}

TEST_F(LlvmLibcNetlinkSocketTest, TruncatedDatagramReopensWithLargerBuffer) {
  policy_data.socket_results.push_back(FAKE_SOCKET);
  policy_data.socket_results.push_back(FAKE_SOCKET + 1);
  policy_data.socket_results.push_back(FAKE_SOCKET + 2);

  Socket sock;
  ASSERT_TRUE(sock.open().has_value());

  alignas(struct nlmsghdr) uint8_t pkt_buf[512];
  size_t pkt_len = build_link_packet(pkt_buf, 2, AttrName{"eth0"});
  pkt_len += build_nlmsg_done_packet(pkt_buf + pkt_len);

  // Attempt 1: datagram exceeds the initial 8 KiB stack buffer, growing to
  // NLMSG_LARGE_BUFFER_SIZE and reopening onto FAKE_SOCKET + 1.
  policy_data.recv_results.push_back(span<const uint8_t>(pkt_buf, pkt_len));
  policy_data.recv_reported_lengths.push_back(
      static_cast<ssize_t>(Socket::NLMSG_BUFFER_SIZE + 64));

  FixedVector<SeenLink, 8> seen;
  ErrorOr<DumpResult> res1 = run_link_dump(sock, seen);
  ASSERT_TRUE(res1.has_value());
  ASSERT_EQ(*res1, DumpResult::Interrupted);
  ASSERT_TRUE(seen.empty());
  ASSERT_EQ(policy_data.close_calls.size(), size_t(1));
  ASSERT_EQ(policy_data.close_calls[0], FAKE_SOCKET);

  // Attempt 2: datagram exceeds NLMSG_LARGE_BUFFER_SIZE with an unaligned
  // reported length, growing to NLMSG_ALIGN(reported_len) and reopening onto
  // FAKE_SOCKET + 2.
  constexpr size_t UNALIGNED_LARGE_LEN = Socket::NLMSG_LARGE_BUFFER_SIZE + 125;
  policy_data.recv_results.push_back(span<const uint8_t>(pkt_buf, pkt_len));
  policy_data.recv_reported_lengths.push_back(
      static_cast<ssize_t>(UNALIGNED_LARGE_LEN));

  ErrorOr<DumpResult> res2 = run_link_dump(sock, seen);
  ASSERT_TRUE(res2.has_value());
  ASSERT_EQ(*res2, DumpResult::Interrupted);
  ASSERT_TRUE(seen.empty());
  ASSERT_EQ(policy_data.close_calls.size(), size_t(2));
  ASSERT_EQ(policy_data.close_calls[1], FAKE_SOCKET + 1);

  // Attempt 3: succeeds on FAKE_SOCKET + 2 using the grown aligned buffer.
  policy_data.recv_results.push_back(span<const uint8_t>(pkt_buf, pkt_len));
  ErrorOr<DumpResult> res3 = run_link_dump(sock, seen);
  ASSERT_TRUE(res3.has_value());
  ASSERT_EQ(*res3, DumpResult::Complete);
  ASSERT_EQ(seen.size(), size_t(1));
  ASSERT_EQ(seen[0].index, 2);
  ASSERT_STREQ(seen[0].name, "eth0");

  ASSERT_EQ(policy_data.recv_calls.size(), size_t(3));
  ASSERT_EQ(get<0>(policy_data.recv_calls[0]), FAKE_SOCKET);
  ASSERT_EQ(get<1>(policy_data.recv_calls[0]), Socket::NLMSG_BUFFER_SIZE);
  ASSERT_EQ(get<2>(policy_data.recv_calls[0]), static_cast<int>(MSG_TRUNC));

  ASSERT_EQ(get<0>(policy_data.recv_calls[1]), FAKE_SOCKET + 1);
  ASSERT_EQ(get<1>(policy_data.recv_calls[1]), Socket::NLMSG_LARGE_BUFFER_SIZE);
  ASSERT_EQ(get<2>(policy_data.recv_calls[1]), static_cast<int>(MSG_TRUNC));

  ASSERT_EQ(get<0>(policy_data.recv_calls[2]), FAKE_SOCKET + 2);
  ASSERT_EQ(get<1>(policy_data.recv_calls[2]),
            static_cast<size_t>(NLMSG_ALIGN(UNALIGNED_LARGE_LEN)));
  ASSERT_EQ(get<2>(policy_data.recv_calls[2]), static_cast<int>(MSG_TRUNC));

  ASSERT_TRUE(sock.close().has_value());
  ASSERT_EQ(policy_data.close_calls.size(), size_t(3));
  ASSERT_EQ(policy_data.close_calls[2], FAKE_SOCKET + 2);
}

TEST_F(LlvmLibcNetlinkSocketTest, TruncatedDatagramReopenFailureClosesSocket) {
  policy_data.socket_results.push_back(FAKE_SOCKET);
  policy_data.socket_results.push_back(Error(EMFILE));

  Socket sock;
  ASSERT_TRUE(sock.open().has_value());

  alignas(struct nlmsghdr) uint8_t pkt_buf[256];
  size_t pkt_len = build_nlmsg_done_packet(pkt_buf);
  policy_data.recv_results.push_back(span<const uint8_t>(pkt_buf, pkt_len));
  policy_data.recv_reported_lengths.push_back(
      static_cast<ssize_t>(Socket::NLMSG_BUFFER_SIZE + 64));

  FixedVector<SeenLink, 8> seen;
  ErrorOr<DumpResult> res = run_link_dump(sock, seen);
  ASSERT_FALSE(res.has_value());
  ASSERT_EQ(res.error(), EMFILE);
  ASSERT_EQ(policy_data.close_calls.size(), size_t(1));
  ASSERT_EQ(policy_data.close_calls[0], FAKE_SOCKET);

  ErrorOr<DumpResult> retry = run_link_dump(sock, seen);
  ASSERT_FALSE(retry.has_value());
  ASSERT_EQ(retry.error(), EBADF);
}

TEST_F(LlvmLibcNetlinkSocketTest, OversizedDatagramReturnsEmsgsize) {
  policy_data.socket_results.push_back(FAKE_SOCKET);
  Socket sock;
  ASSERT_TRUE(sock.open().has_value());

  alignas(struct nlmsghdr) uint8_t pkt_buf[256];
  size_t pkt_len = build_nlmsg_done_packet(pkt_buf);
  policy_data.recv_results.push_back(span<const uint8_t>(pkt_buf, pkt_len));
  policy_data.recv_reported_lengths.push_back(ssize_t(1024 * 1024 + 64));

  FixedVector<SeenLink, 8> seen;
  ErrorOr<DumpResult> res = run_link_dump(sock, seen);
  ASSERT_FALSE(res.has_value());
  ASSERT_EQ(res.error(), EMSGSIZE);
  ASSERT_EQ(policy_data.socket_calls.size(), size_t(1));
  ASSERT_EQ(policy_data.close_calls.size(), size_t(1));
  ASSERT_EQ(policy_data.close_calls[0], FAKE_SOCKET);

  ErrorOr<DumpResult> retry = run_link_dump(sock, seen);
  ASSERT_FALSE(retry.has_value());
  ASSERT_EQ(retry.error(), EBADF);
}
