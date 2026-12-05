//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for wcrtomb.
///
//===----------------------------------------------------------------------===//

#include "hdr/errno_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/types/mbstate_t.h"
#include "hdr/types/size_t.h"
#include "hdr/types/wchar_t.h"
#include "src/__support/wchar/mbstate.h"
#include "src/string/memset.h"
#include "src/wchar/wcrtomb.h"
#include "test/UnitTest/ErrnoCheckingTest.h"
#include "test/UnitTest/ErrnoSetterMatcher.h"
#include "test/UnitTest/Test.h"

using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::Fails;
using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::Succeeds;
using LlvmLibcWCRToMBTest = LIBC_NAMESPACE::testing::ErrnoCheckingTest;

TEST_F(LlvmLibcWCRToMBTest, OneByte) {
  mbstate_t state;
  LIBC_NAMESPACE::memset(&state, 0, sizeof(mbstate_t));
  wchar_t wc = L'U';
  char mb[4];
  size_t cnt = LIBC_NAMESPACE::wcrtomb(mb, wc, &state);
  ASSERT_EQ(cnt, static_cast<size_t>(1));
  ASSERT_EQ(mb[0], 'U');
  ASSERT_ERRNO_SUCCESS();
}

TEST_F(LlvmLibcWCRToMBTest, TwoByte) {
  mbstate_t state;
  LIBC_NAMESPACE::memset(&state, 0, sizeof(mbstate_t));
  // testing utf32: 0xff -> utf8: 0xc3 0xbf
  wchar_t wc = 0xff;
  char mb[4];
  size_t cnt = LIBC_NAMESPACE::wcrtomb(mb, wc, &state);
  ASSERT_EQ(cnt, static_cast<size_t>(2));
  ASSERT_EQ(mb[0], static_cast<char>(0xc3));
  ASSERT_EQ(mb[1], static_cast<char>(0xbf));
  ASSERT_ERRNO_SUCCESS();
}

TEST_F(LlvmLibcWCRToMBTest, ThreeByte) {
  mbstate_t state;
  LIBC_NAMESPACE::memset(&state, 0, sizeof(mbstate_t));
  // testing utf32: 0xac15 -> utf8: 0xea 0xb0 0x95
  wchar_t wc = 0xac15;
  char mb[4];
  size_t cnt = LIBC_NAMESPACE::wcrtomb(mb, wc, &state);
  ASSERT_EQ(cnt, static_cast<size_t>(3));
  ASSERT_EQ(mb[0], static_cast<char>(0xea));
  ASSERT_EQ(mb[1], static_cast<char>(0xb0));
  ASSERT_EQ(mb[2], static_cast<char>(0x95));
  ASSERT_ERRNO_SUCCESS();
}

TEST_F(LlvmLibcWCRToMBTest, FourByte) {
  mbstate_t state;
  LIBC_NAMESPACE::memset(&state, 0, sizeof(mbstate_t));
  // testing utf32: 0x1f921 -> utf8: 0xf0 0x9f 0xa4 0xa1
  wchar_t wc = 0x1f921;
  char mb[4];
  size_t cnt = LIBC_NAMESPACE::wcrtomb(mb, wc, &state);
  ASSERT_EQ(cnt, static_cast<size_t>(4));
  ASSERT_EQ(mb[0], static_cast<char>(0xf0));
  ASSERT_EQ(mb[1], static_cast<char>(0x9f));
  ASSERT_EQ(mb[2], static_cast<char>(0xa4));
  ASSERT_EQ(mb[3], static_cast<char>(0xa1));
  ASSERT_ERRNO_SUCCESS();
}

TEST_F(LlvmLibcWCRToMBTest, NullString) {
  mbstate_t state;
  LIBC_NAMESPACE::memset(&state, 0, sizeof(mbstate_t));
  wchar_t wc = L'A';
  char mb[4];

  // should be equivalent to the call wcrtomb(buf, L'\0', state)
  size_t cnt1 = LIBC_NAMESPACE::wcrtomb(nullptr, wc, &state);
  ASSERT_ERRNO_SUCCESS();
  size_t cnt2 = LIBC_NAMESPACE::wcrtomb(mb, L'\0', &state);
  ASSERT_ERRNO_SUCCESS();

  ASSERT_EQ(cnt1, cnt2);
}

TEST_F(LlvmLibcWCRToMBTest, NullState) {
  wchar_t wc = L'A';
  char mb[4];
  size_t cnt = LIBC_NAMESPACE::wcrtomb(mb, wc, nullptr);
  ASSERT_ERRNO_SUCCESS();
  ASSERT_EQ(cnt, static_cast<size_t>(1));
}

TEST_F(LlvmLibcWCRToMBTest, InvalidWchar) {
  mbstate_t state;
  LIBC_NAMESPACE::memset(&state, 0, sizeof(mbstate_t));
  wchar_t wc = 0x12ffff;
  char mb[4];
  size_t cnt = LIBC_NAMESPACE::wcrtomb(mb, wc, &state);
  ASSERT_EQ(cnt, static_cast<size_t>(-1));
  ASSERT_ERRNO_EQ(EILSEQ);
}

TEST_F(LlvmLibcWCRToMBTest, InvalidMBState) {
  mbstate_t *state;
  LIBC_NAMESPACE::internal::mbstate inv;
  inv.total_bytes = 6;
  state = reinterpret_cast<mbstate_t *>(&inv);
  wchar_t wc = L'A';
  char mb[4];
  size_t cnt = LIBC_NAMESPACE::wcrtomb(mb, wc, state);
  ASSERT_EQ(cnt, static_cast<size_t>(-1));
  ASSERT_ERRNO_EQ(EINVAL);
}

TEST_F(LlvmLibcWCRToMBTest, NonInitialMBState) {
  char mb[4] = {'Z', 'Z', 'Z', 'Z'};

  // UTF-8 is stateless, so a non-empty mbstate from an incomplete
  // multibyte-to-wide call is an invalid conversion state in this direction.
  LIBC_NAMESPACE::internal::mbstate partial_state{0x02, 1, 2};
  auto *state = reinterpret_cast<mbstate_t *>(&partial_state);
  EXPECT_THAT(LIBC_NAMESPACE::wcrtomb(mb, L'A', state),
              Fails<size_t>(EINVAL, static_cast<size_t>(-1)));
  EXPECT_EQ(mb[0], 'Z');

  partial_state = {0x02, 1, 2};
  EXPECT_THAT(LIBC_NAMESPACE::wcrtomb(nullptr, L'X', state),
              Fails<size_t>(EINVAL, static_cast<size_t>(-1)));

  partial_state = {0x02, 1, 2};
  EXPECT_THAT(LIBC_NAMESPACE::wcrtomb(mb, L'\0', state),
              Fails<size_t>(EINVAL, static_cast<size_t>(-1)));
  EXPECT_EQ(mb[0], 'Z');

  // A zero-initialized initial state still stores NUL and stays empty.
  LIBC_NAMESPACE::internal::mbstate init_state{};
  auto *valid_state = reinterpret_cast<mbstate_t *>(&init_state);
  ASSERT_THAT(LIBC_NAMESPACE::wcrtomb(mb, L'\0', valid_state),
              Succeeds<size_t>(1));
  EXPECT_EQ(mb[0], '\0');
  EXPECT_EQ(init_state.bytes_stored, static_cast<uint8_t>(0));
  EXPECT_EQ(init_state.total_bytes, static_cast<uint8_t>(0));
}
