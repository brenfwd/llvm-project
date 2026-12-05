//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for CharacterConverter UTF-8 to UTF-32 conversion.
///
//===----------------------------------------------------------------------===//

#include "hdr/errno_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/types/char32_t.h"
#include "hdr/types/char8_t.h"
#include "hdr/types/size_t.h"
#include "hdr/types/wchar_t.h"
#include "src/__support/common.h"
#include "src/__support/error_or.h"
#include "src/__support/macros/properties/types.h"
#include "src/__support/wchar/character_converter.h"
#include "src/__support/wchar/mbstate.h"
#include "test/UnitTest/Test.h"

#if defined(LIBC_TYPES_WCHAR_T_IS_UTF32)
using TestCharTypesUTF32 = LIBC_NAMESPACE::testing::Types<char32_t, wchar_t>;
#else
using TestCharTypesUTF32 = LIBC_NAMESPACE::testing::Types<char32_t>;
#endif

template <typename T>
class LlvmLibcTypedCharacterConverterUTF8To32Test
    : public LIBC_NAMESPACE::testing::Test {};
TYPED_TEST_SUITE(LlvmLibcTypedCharacterConverterUTF8To32Test,
                 TestCharTypesUTF32);

TYPED_TEST(LlvmLibcTypedCharacterConverterUTF8To32Test, OneByte) {
  using CharType32 = TypeParam;

  LIBC_NAMESPACE::internal::mbstate state;
  state.bytes_stored = 0;
  state.total_bytes = 0;
  char ch = 'A';

  LIBC_NAMESPACE::internal::CharacterConverter char_conv(&state);
  int err = char_conv.push(static_cast<char8_t>(ch));
  auto wch = char_conv.pop<CharType32>();

  ASSERT_EQ(err, 0);
  ASSERT_TRUE(wch.has_value());
  ASSERT_EQ(static_cast<int>(wch.value()), 65);
}

TYPED_TEST(LlvmLibcTypedCharacterConverterUTF8To32Test, TwoBytes) {
  using CharType32 = TypeParam;

  LIBC_NAMESPACE::internal::mbstate state;
  state.bytes_stored = 0;
  state.total_bytes = 0;
  const char ch[2] = {static_cast<char>(0xC2),
                      static_cast<char>(0x8E)}; //  car symbol

  LIBC_NAMESPACE::internal::CharacterConverter char_conv(&state);
  char_conv.push(static_cast<char8_t>(ch[0]));
  char_conv.push(static_cast<char8_t>(ch[1]));
  auto wch = char_conv.pop<CharType32>();

  ASSERT_TRUE(wch.has_value());
  ASSERT_EQ(static_cast<int>(wch.value()), 142);
}

TYPED_TEST(LlvmLibcTypedCharacterConverterUTF8To32Test, ThreeBytes) {
  using CharType32 = TypeParam;

  LIBC_NAMESPACE::internal::mbstate state;
  state.bytes_stored = 0;
  state.total_bytes = 0;
  const char ch[3] = {static_cast<char>(0xE2), static_cast<char>(0x88),
                      static_cast<char>(0x91)}; // ∑ sigma symbol

  LIBC_NAMESPACE::internal::CharacterConverter char_conv(&state);
  char_conv.push(static_cast<char8_t>(ch[0]));
  char_conv.push(static_cast<char8_t>(ch[1]));
  char_conv.push(static_cast<char8_t>(ch[2]));
  auto wch = char_conv.pop<CharType32>();

  ASSERT_TRUE(wch.has_value());
  ASSERT_EQ(static_cast<int>(wch.value()), 8721);
}

TYPED_TEST(LlvmLibcTypedCharacterConverterUTF8To32Test, FourBytes) {
  using CharType32 = TypeParam;

  LIBC_NAMESPACE::internal::mbstate state;
  state.bytes_stored = 0;
  state.total_bytes = 0;
  const char ch[4] = {static_cast<char>(0xF0), static_cast<char>(0x9F),
                      static_cast<char>(0xA4),
                      static_cast<char>(0xA1)}; // 🤡 clown emoji

  LIBC_NAMESPACE::internal::CharacterConverter char_conv(&state);
  char_conv.push(static_cast<char8_t>(ch[0]));
  char_conv.push(static_cast<char8_t>(ch[1]));
  char_conv.push(static_cast<char8_t>(ch[2]));
  char_conv.push(static_cast<char8_t>(ch[3]));
  auto wch = char_conv.pop<CharType32>();

  ASSERT_TRUE(wch.has_value());
  ASSERT_EQ(static_cast<int>(wch.value()), 129313);
}

TEST(LlvmLibcCharacterConverterUTF8To32Test, InvalidByte) {
  LIBC_NAMESPACE::internal::mbstate state;
  state.bytes_stored = 0;
  state.total_bytes = 0;
  const char ch = static_cast<char>(0x80); // invalid starting bit sequence

  LIBC_NAMESPACE::internal::CharacterConverter char_conv(&state);
  int err = char_conv.push(static_cast<char8_t>(ch));

  ASSERT_EQ(err, EILSEQ);
}

TEST(LlvmLibcCharacterConverterUTF8To32Test, InvalidMultiByte) {
  LIBC_NAMESPACE::internal::mbstate state;
  state.bytes_stored = 0;
  state.total_bytes = 0;
  const char ch[4] = {
      static_cast<char>(0x80), static_cast<char>(0x00), static_cast<char>(0x80),
      static_cast<char>(0x00)}; // first and third bytes are invalid

  LIBC_NAMESPACE::internal::CharacterConverter char_conv(&state);
  int err = char_conv.push(static_cast<char8_t>(ch[0]));
  ASSERT_EQ(err, EILSEQ);
  err = char_conv.push(static_cast<char8_t>(ch[1]));
  ASSERT_EQ(err, 0);
  // Prev byte was single byte so trying to push another should error.
  err = char_conv.push(static_cast<char8_t>(ch[2]));
  ASSERT_EQ(err, EILSEQ);
  err = char_conv.push(static_cast<char8_t>(ch[3]));
  ASSERT_EQ(err, 0);
}

TEST(LlvmLibcCharacterConverterUTF8To32Test, InvalidLastByte) {
  LIBC_NAMESPACE::internal::mbstate state;
  state.bytes_stored = 0;
  state.total_bytes = 0;
  // Last byte is invalid since it does not have correct starting sequence.
  // 0xC0 --> 11000000 starting sequence should be 10xxxxxx
  const char ch[4] = {static_cast<char>(0xF1), static_cast<char>(0x80),
                      static_cast<char>(0x80), static_cast<char>(0xC0)};

  LIBC_NAMESPACE::internal::CharacterConverter char_conv(&state);
  int err = char_conv.push(static_cast<char8_t>(ch[0]));
  ASSERT_EQ(err, 0);
  err = char_conv.push(static_cast<char8_t>(ch[1]));
  ASSERT_EQ(err, 0);
  err = char_conv.push(static_cast<char8_t>(ch[2]));
  ASSERT_EQ(err, 0);
  err = char_conv.push(static_cast<char8_t>(ch[3]));
  ASSERT_EQ(err, EILSEQ);
}

TYPED_TEST(LlvmLibcTypedCharacterConverterUTF8To32Test,
           ValidTwoByteWithExtraRead) {
  using CharType32 = TypeParam;

  LIBC_NAMESPACE::internal::mbstate state;
  state.bytes_stored = 0;
  state.total_bytes = 0;
  const char ch[3] = {static_cast<char>(0xC2), static_cast<char>(0x8E),
                      static_cast<char>(0x80)};

  LIBC_NAMESPACE::internal::CharacterConverter char_conv(&state);
  int err = char_conv.push(static_cast<char8_t>(ch[0]));
  ASSERT_EQ(err, 0);
  err = char_conv.push(static_cast<char8_t>(ch[1]));
  ASSERT_EQ(err, 0);
  // Should produce an error on 3rd byte
  err = char_conv.push(static_cast<char8_t>(ch[2]));
  ASSERT_EQ(err, EILSEQ);

  // Should produce an error since mbstate was reset
  auto wch = char_conv.pop<CharType32>();
  ASSERT_FALSE(wch.has_value());
}

TYPED_TEST(LlvmLibcTypedCharacterConverterUTF8To32Test, TwoValidTwoBytes) {
  using CharType32 = TypeParam;

  LIBC_NAMESPACE::internal::mbstate state;
  state.bytes_stored = 0;
  state.total_bytes = 0;
  const char ch[4] = {static_cast<char>(0xC2), static_cast<char>(0x8E),
                      static_cast<char>(0xC7), static_cast<char>(0x8C)};

  LIBC_NAMESPACE::internal::CharacterConverter char_conv(&state);
  int err = char_conv.push(static_cast<char8_t>(ch[0]));
  ASSERT_EQ(err, 0);
  err = char_conv.push(static_cast<char8_t>(ch[1]));
  ASSERT_EQ(err, 0);
  auto wch = char_conv.pop<CharType32>();
  ASSERT_TRUE(wch.has_value());
  ASSERT_EQ(static_cast<int>(wch.value()), 142);

  // Second two byte character
  err = char_conv.push(static_cast<char8_t>(ch[2]));
  ASSERT_EQ(err, 0);
  err = char_conv.push(static_cast<char8_t>(ch[3]));
  ASSERT_EQ(err, 0);
  wch = char_conv.pop<CharType32>();
  ASSERT_TRUE(wch.has_value());
  ASSERT_EQ(static_cast<int>(wch.value()), 460);
}

TYPED_TEST(LlvmLibcTypedCharacterConverterUTF8To32Test, InvalidPop) {
  using CharType32 = TypeParam;

  LIBC_NAMESPACE::internal::mbstate state;
  state.bytes_stored = 0;
  state.total_bytes = 0;
  LIBC_NAMESPACE::internal::CharacterConverter char_conv(&state);
  const char ch[2] = {static_cast<char>(0xC2), static_cast<char>(0x8E)};
  int err = char_conv.push(static_cast<char8_t>(ch[0]));
  ASSERT_EQ(err, 0);
  auto wch = char_conv.pop<CharType32>();
  ASSERT_FALSE(
      wch.has_value()); // Should fail since we have not read enough bytes
  err = char_conv.push(static_cast<char8_t>(ch[1]));
  ASSERT_EQ(err, 0);
  wch = char_conv.pop<CharType32>();
  ASSERT_TRUE(wch.has_value());
  ASSERT_EQ(static_cast<int>(wch.value()), 142);
}

namespace {

constexpr bool constexpr_roundtrip_ok() {
  LIBC_NAMESPACE::internal::mbstate state{};
  LIBC_NAMESPACE::internal::CharacterConverter conv(&state);
  if (conv.push(static_cast<char8_t>(0xC0)) != EILSEQ || !conv.isEmpty())
    return false;
  if (conv.push(static_cast<char8_t>(0xF4)) != 0 ||
      conv.push(static_cast<char8_t>(0x8F)) != 0 ||
      conv.push(static_cast<char8_t>(0xBF)) != 0 ||
      conv.push(static_cast<char8_t>(0xBF)) != 0)
    return false;
  auto cp = conv.pop_utf32();
  if (!cp.has_value() || *cp != 0x10FFFF || !conv.isEmpty())
    return false;
  if (conv.push(static_cast<char32_t>(0x80)) != 0)
    return false;
  auto b0 = conv.pop_utf8();
  auto b1 = conv.pop_utf8();
  return b0.has_value() && *b0 == static_cast<char8_t>(0xC2) &&
         b1.has_value() && *b1 == static_cast<char8_t>(0x80) && conv.isEmpty();
}

static_assert(constexpr_roundtrip_ok());

} // namespace

TEST(LlvmLibcCharacterConverterUTF8To32Test, RejectInvalidLeadBytes) {
  auto push_lead = [](uint8_t lead, bool &empty) -> int {
    LIBC_NAMESPACE::internal::mbstate state{};
    LIBC_NAMESPACE::internal::CharacterConverter char_conv(&state);
    int err = char_conv.push(static_cast<char8_t>(lead));
    empty = char_conv.isEmpty();
    return err;
  };

  bool empty = false;
  EXPECT_EQ(push_lead(0xC0, empty), EILSEQ);
  EXPECT_TRUE(empty);
  EXPECT_EQ(push_lead(0xC1, empty), EILSEQ);
  EXPECT_TRUE(empty);
  EXPECT_EQ(push_lead(0xF5, empty), EILSEQ);
  EXPECT_TRUE(empty);
  EXPECT_EQ(push_lead(0xF6, empty), EILSEQ);
  EXPECT_TRUE(empty);
  EXPECT_EQ(push_lead(0xF7, empty), EILSEQ);
  EXPECT_TRUE(empty);
  EXPECT_EQ(push_lead(0xF8, empty), EILSEQ);
  EXPECT_TRUE(empty);
  EXPECT_EQ(push_lead(0xFF, empty), EILSEQ);
  EXPECT_TRUE(empty);
}

TEST(LlvmLibcCharacterConverterUTF8To32Test, RejectInvalidSecondBytes) {
  auto push_pair = [](uint8_t b0, uint8_t b1, int &err0, bool &empty) -> int {
    LIBC_NAMESPACE::internal::mbstate state{};
    LIBC_NAMESPACE::internal::CharacterConverter char_conv(&state);
    err0 = char_conv.push(static_cast<char8_t>(b0));
    int err1 = char_conv.push(static_cast<char8_t>(b1));
    empty = char_conv.isEmpty();
    return err1;
  };

  int err0 = -1;
  bool empty = false;

  // Overlong 3-byte (0xE0 followed by 0x80..0x9F).
  EXPECT_EQ(push_pair(0xE0, 0x80, err0, empty), EILSEQ);
  EXPECT_EQ(err0, 0);
  EXPECT_TRUE(empty);
  EXPECT_EQ(push_pair(0xE0, 0x9F, err0, empty), EILSEQ);
  EXPECT_EQ(err0, 0);
  EXPECT_TRUE(empty);

  // UTF-16 surrogates U+D800..U+DFFF (0xED followed by 0xA0..0xBF).
  EXPECT_EQ(push_pair(0xED, 0xA0, err0, empty), EILSEQ);
  EXPECT_EQ(err0, 0);
  EXPECT_TRUE(empty);
  EXPECT_EQ(push_pair(0xED, 0xBF, err0, empty), EILSEQ);
  EXPECT_EQ(err0, 0);
  EXPECT_TRUE(empty);

  // Overlong 4-byte (0xF0 followed by 0x80..0x8F).
  EXPECT_EQ(push_pair(0xF0, 0x80, err0, empty), EILSEQ);
  EXPECT_EQ(err0, 0);
  EXPECT_TRUE(empty);
  EXPECT_EQ(push_pair(0xF0, 0x8F, err0, empty), EILSEQ);
  EXPECT_EQ(err0, 0);
  EXPECT_TRUE(empty);

  // Above U+10FFFF (0xF4 followed by 0x90..0xBF).
  EXPECT_EQ(push_pair(0xF4, 0x90, err0, empty), EILSEQ);
  EXPECT_EQ(err0, 0);
  EXPECT_TRUE(empty);
  EXPECT_EQ(push_pair(0xF4, 0xBF, err0, empty), EILSEQ);
  EXPECT_EQ(err0, 0);
  EXPECT_TRUE(empty);
}

TYPED_TEST(LlvmLibcTypedCharacterConverterUTF8To32Test,
           ValidBoundarySequences) {
  using CharType32 = TypeParam;
  auto decode = [](const uint8_t *bytes,
                   size_t len) -> LIBC_NAMESPACE::ErrorOr<CharType32> {
    LIBC_NAMESPACE::internal::mbstate state{};
    LIBC_NAMESPACE::internal::CharacterConverter char_conv(&state);
    for (size_t i = 0; i < len; ++i) {
      int err = char_conv.push(static_cast<char8_t>(bytes[i]));
      if (err != 0)
        return LIBC_NAMESPACE::Error(err);
    }
    return char_conv.pop<CharType32>();
  };

  const uint8_t b_0080[] = {0xC2, 0x80};
  auto r_0080 = decode(b_0080, sizeof(b_0080));
  ASSERT_TRUE(r_0080.has_value());
  EXPECT_EQ(static_cast<uint32_t>(*r_0080), 0x0080U);

  const uint8_t b_07ff[] = {0xDF, 0xBF};
  auto r_07ff = decode(b_07ff, sizeof(b_07ff));
  ASSERT_TRUE(r_07ff.has_value());
  EXPECT_EQ(static_cast<uint32_t>(*r_07ff), 0x07FFU);

  const uint8_t b_0800[] = {0xE0, 0xA0, 0x80};
  auto r_0800 = decode(b_0800, sizeof(b_0800));
  ASSERT_TRUE(r_0800.has_value());
  EXPECT_EQ(static_cast<uint32_t>(*r_0800), 0x0800U);

  const uint8_t b_d7ff[] = {0xED, 0x9F, 0xBF};
  auto r_d7ff = decode(b_d7ff, sizeof(b_d7ff));
  ASSERT_TRUE(r_d7ff.has_value());
  EXPECT_EQ(static_cast<uint32_t>(*r_d7ff), 0xD7FFU);

  const uint8_t b_e000[] = {0xEE, 0x80, 0x80};
  auto r_e000 = decode(b_e000, sizeof(b_e000));
  ASSERT_TRUE(r_e000.has_value());
  EXPECT_EQ(static_cast<uint32_t>(*r_e000), 0xE000U);

  const uint8_t b_ffff[] = {0xEF, 0xBF, 0xBF};
  auto r_ffff = decode(b_ffff, sizeof(b_ffff));
  ASSERT_TRUE(r_ffff.has_value());
  EXPECT_EQ(static_cast<uint32_t>(*r_ffff), 0xFFFFU);

  const uint8_t b_10000[] = {0xF0, 0x90, 0x80, 0x80};
  auto r_10000 = decode(b_10000, sizeof(b_10000));
  ASSERT_TRUE(r_10000.has_value());
  EXPECT_EQ(static_cast<uint32_t>(*r_10000), 0x10000U);

  const uint8_t b_10ffff[] = {0xF4, 0x8F, 0xBF, 0xBF};
  auto r_10ffff = decode(b_10ffff, sizeof(b_10ffff));
  ASSERT_TRUE(r_10ffff.has_value());
  EXPECT_EQ(static_cast<uint32_t>(*r_10ffff), 0x10FFFFU);
}

TEST(LlvmLibcCharacterConverterUTF8To32Test, PopRejectsNonScalarState) {
  auto pop_state = [](char32_t partial, uint8_t stored, uint8_t total,
                      bool &empty) -> LIBC_NAMESPACE::ErrorOr<char32_t> {
    LIBC_NAMESPACE::internal::mbstate state{partial, stored, total};
    LIBC_NAMESPACE::internal::CharacterConverter char_conv(&state);
    auto res = char_conv.pop_utf32();
    empty = char_conv.isEmpty();
    return res;
  };

  bool empty = false;

  // Overlong 2-byte NUL.
  auto r0 = pop_state(0x00, 2, 2, empty);
  ASSERT_FALSE(r0.has_value());
  EXPECT_EQ(r0.error(), EILSEQ);
  EXPECT_TRUE(empty);

  // Overlong 2-byte ASCII.
  auto r1 = pop_state(0x7F, 2, 2, empty);
  ASSERT_FALSE(r1.has_value());
  EXPECT_EQ(r1.error(), EILSEQ);
  EXPECT_TRUE(empty);

  // Overlong 3-byte.
  auto r2 = pop_state(0x7FF, 3, 3, empty);
  ASSERT_FALSE(r2.has_value());
  EXPECT_EQ(r2.error(), EILSEQ);
  EXPECT_TRUE(empty);

  // High surrogate.
  auto r3 = pop_state(0xD800, 3, 3, empty);
  ASSERT_FALSE(r3.has_value());
  EXPECT_EQ(r3.error(), EILSEQ);
  EXPECT_TRUE(empty);

  // Low surrogate.
  auto r4 = pop_state(0xDFFF, 3, 3, empty);
  ASSERT_FALSE(r4.has_value());
  EXPECT_EQ(r4.error(), EILSEQ);
  EXPECT_TRUE(empty);

  // Overlong 4-byte.
  auto r5 = pop_state(0xFFFF, 4, 4, empty);
  ASSERT_FALSE(r5.has_value());
  EXPECT_EQ(r5.error(), EILSEQ);
  EXPECT_TRUE(empty);

  // Above U+10FFFF.
  auto r6 = pop_state(0x110000, 4, 4, empty);
  ASSERT_FALSE(r6.has_value());
  EXPECT_EQ(r6.error(), EILSEQ);
  EXPECT_TRUE(empty);

  // Exceeds 1-byte maximum.
  auto r7 = pop_state(0x80, 1, 1, empty);
  ASSERT_FALSE(r7.has_value());
  EXPECT_EQ(r7.error(), EILSEQ);
  EXPECT_TRUE(empty);
}
