//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for the printf String Writer.
///
//===----------------------------------------------------------------------===//

#include "src/__support/printf_core/writer.h"

#include "hdr/types/size_t.h"
#include "hdr/types/wchar_t.h"
#include "src/__support/CPP/limits.h"
#include "src/__support/CPP/string_view.h"
#include "src/__support/printf_core/core_structs.h"
#include "src/string/memory_utils/inline_memcpy.h"
#include "test/UnitTest/CharLiteralUtils.h"
#include "test/UnitTest/Test.h"

namespace {

using LIBC_NAMESPACE::cpp::basic_string_view;
using LIBC_NAMESPACE::printf_core::make_drop_overflow_writer;
using LIBC_NAMESPACE::printf_core::make_writer;
using LIBC_NAMESPACE::printf_core::overflow_write_drop_overflow;
using LIBC_NAMESPACE::printf_core::overflow_write_flush_to_sink;
using LIBC_NAMESPACE::printf_core::Mode;
using LIBC_NAMESPACE::printf_core::OverflowMode;
using LIBC_NAMESPACE::printf_core::WRITE_OK;
using LIBC_NAMESPACE::printf_core::WriteBuffer;
using LIBC_NAMESPACE::printf_core::Writer;

#ifdef LIBC_COPT_PRINTF_RUNTIME_DISPATCH
static_assert(Mode<OverflowMode::DROP_OVERFLOW>::value ==
              OverflowMode::CALLBACK);
#else
static_assert(Mode<OverflowMode::DROP_OVERFLOW>::value ==
              OverflowMode::DROP_OVERFLOW);
#endif

using TestCharTypes = LIBC_NAMESPACE::testing::Types<char, wchar_t>;

template <typename T>
class LlvmLibcPrintfWriterTest : public LIBC_NAMESPACE::testing::Test {};
TYPED_TEST_SUITE(LlvmLibcPrintfWriterTest, TestCharTypes);

TYPED_TEST(LlvmLibcPrintfWriterTest, Constructor) {
  using CharT = TypeParam;
  constexpr size_t BUFFER_SIZE = 10;
  CharT str[BUFFER_SIZE];
  Writer writer = make_drop_overflow_writer(str, BUFFER_SIZE - 1);
  EXPECT_EQ(writer.get_write_buffer().buff, str);
}

TYPED_TEST(LlvmLibcPrintfWriterTest, Write) {
  using CharT = TypeParam;
  constexpr size_t BUFFER_SIZE = 4;
  CharT str[BUFFER_SIZE] = {ENCODED(CharT, 'D'), ENCODED(CharT, 'E'),
                            ENCODED(CharT, 'F'), ENCODED(CharT, 'G')};
  Writer writer = make_drop_overflow_writer(str, BUFFER_SIZE - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  writer.write(ENCODED(CharT, "abc"));

  EXPECT_EQ(str[3], ENCODED(CharT, 'G'));

  // The string must be null terminated manually since the writer cannot tell
  // when it's done.
  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(ENCODED(CharT, "abc"), str);
  ASSERT_EQ(writer.get_chars_written(), size_t{3});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, WriteMultipleTimes) {
  using CharT = TypeParam;
  constexpr size_t BUFFER_SIZE = 10;
  CharT str[BUFFER_SIZE];
  Writer writer = make_drop_overflow_writer(str, BUFFER_SIZE - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  writer.write(ENCODED(CharT, "abc"));
  writer.write(ENCODED(CharT, "DEF"));
  writer.write(ENCODED(CharT, "123"));

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(ENCODED(CharT, "abcDEF123"), str);
  ASSERT_EQ(writer.get_chars_written(), size_t{9});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, WriteChars) {
  using CharT = TypeParam;
  constexpr size_t BUFFER_SIZE = 4;
  CharT str[BUFFER_SIZE] = {ENCODED(CharT, 'D'), ENCODED(CharT, 'E'),
                            ENCODED(CharT, 'F'), ENCODED(CharT, 'G')};
  Writer writer = make_drop_overflow_writer(str, BUFFER_SIZE - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  writer.write(ENCODED(CharT, 'a'), 3);

  EXPECT_EQ(str[3], ENCODED(CharT, 'G'));
  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(ENCODED(CharT, "aaa"), str);
  ASSERT_EQ(writer.get_chars_written(), size_t{3});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, WriteCharsMultipleTimes) {
  using CharT = TypeParam;
  constexpr size_t BUFFER_SIZE = 10;
  CharT str[BUFFER_SIZE];
  Writer writer = make_drop_overflow_writer(str, BUFFER_SIZE - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  writer.write(ENCODED(CharT, 'a'), 3);
  writer.write(ENCODED(CharT, 'D'), 3);
  writer.write(ENCODED(CharT, '1'), 3);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(ENCODED(CharT, "aaaDDD111"), str);
  ASSERT_EQ(writer.get_chars_written(), size_t{9});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, WriteManyChars) {
  using CharT = TypeParam;
  constexpr size_t BUFFER_SIZE = 100;
  CharT str[BUFFER_SIZE];
  Writer writer = make_drop_overflow_writer(str, BUFFER_SIZE - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  writer.write(ENCODED(CharT, 'Z'), 99);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(ENCODED(CharT, "ZZZZZZZZZZ"
                              "ZZZZZZZZZZ"
                              "ZZZZZZZZZZ"
                              "ZZZZZZZZZZ"
                              "ZZZZZZZZZZ"
                              "ZZZZZZZZZZ"
                              "ZZZZZZZZZZ"
                              "ZZZZZZZZZZ"
                              "ZZZZZZZZZZ"
                              "ZZZZZZZZZ"),
               str);
  ASSERT_EQ(writer.get_chars_written(), size_t{99});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, MixedWrites) {
  using CharT = TypeParam;
  constexpr size_t BUFFER_SIZE = 13;
  CharT str[BUFFER_SIZE];
  Writer writer = make_drop_overflow_writer(str, BUFFER_SIZE - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  writer.write(ENCODED(CharT, 'a'), 3);
  writer.write(ENCODED(CharT, "DEF"));
  writer.write(ENCODED(CharT, '1'), 3);
  writer.write(ENCODED(CharT, "456"));

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(ENCODED(CharT, "aaaDEF111456"), str);
  ASSERT_EQ(writer.get_chars_written(), size_t{12});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, WriteWithMaxLength) {
  using CharT = TypeParam;
  constexpr size_t BUFFER_SIZE = 11;
  CharT str[BUFFER_SIZE];
  Writer writer = make_drop_overflow_writer(str, BUFFER_SIZE - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  writer.write(ENCODED(CharT, "abcDEF123456"));

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(ENCODED(CharT, "abcDEF1234"), str);
  ASSERT_EQ(writer.get_chars_written(), size_t{12});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, WriteCharsWithMaxLength) {
  using CharT = TypeParam;
  constexpr size_t BUFFER_SIZE = 11;
  CharT str[BUFFER_SIZE];
  Writer writer = make_drop_overflow_writer(str, BUFFER_SIZE - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  writer.write(ENCODED(CharT, '1'), 15);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(ENCODED(CharT, "1111111111"), str);
  ASSERT_EQ(writer.get_chars_written(), size_t{15});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, MixedWriteWithMaxLength) {
  using CharT = TypeParam;
  constexpr size_t BUFFER_SIZE = 11;
  CharT str[BUFFER_SIZE];
  Writer writer = make_drop_overflow_writer(str, BUFFER_SIZE - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  writer.write(ENCODED(CharT, 'a'), 3);
  writer.write(ENCODED(CharT, "DEF"));
  writer.write(ENCODED(CharT, '1'), 3);
  writer.write(ENCODED(CharT, "456"));

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(ENCODED(CharT, "aaaDEF1114"), str);
  ASSERT_EQ(writer.get_chars_written(), size_t{12});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, StringWithMaxLengthOne) {
  using CharT = TypeParam;
  CharT str[1];
  // This is because the max length should be at most 1 less than the size of
  // the buffer it's writing to.
  Writer writer = make_drop_overflow_writer(str, 0);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  writer.write(ENCODED(CharT, 'a'), 3);
  writer.write(ENCODED(CharT, "DEF"));
  writer.write(ENCODED(CharT, '1'), 3);
  writer.write(ENCODED(CharT, "456"));

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(ENCODED(CharT, ""), str);
  ASSERT_EQ(writer.get_chars_written(), size_t{12});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, NullStringWithZeroMaxLength) {
  using CharT = TypeParam;
  Writer writer = make_drop_overflow_writer<CharT>(nullptr, 0);
  writer.write(ENCODED(CharT, 'a'), 3);
  writer.write(ENCODED(CharT, "DEF"));
  writer.write(ENCODED(CharT, '1'), 3);
  writer.write(ENCODED(CharT, "456"));

  ASSERT_EQ(writer.get_chars_written(), size_t{12});
}

template <typename CharT> struct OutBuff {
  CharT *out_str;
  size_t cur_pos = 0;
  size_t call_count = 0;
};

template <typename CharT>
int copy_to_out(basic_string_view<CharT> new_str, void *raw_out_buff) {
  auto *out_buff = static_cast<OutBuff<CharT> *>(raw_out_buff);

  LIBC_NAMESPACE::inline_memcpy(out_buff->out_str + out_buff->cur_pos,
                                new_str.data(), new_str.size() * sizeof(CharT));

  out_buff->cur_pos += new_str.size();
  ++out_buff->call_count;
  return WRITE_OK;
}

template <typename CharT>
int stop_after_two_calls(basic_string_view<CharT>, void *raw_count) {
  auto *calls = static_cast<size_t *>(raw_count);
  ++(*calls);
  return (*calls >= 2) ? -1 : WRITE_OK;
}

constexpr size_t large_pad_width() {
  // Shift by 40 (2^40) on 64-bit targets while keeping the shift count < 32
  // when type-checked on 32-bit targets.
  if constexpr (sizeof(size_t) >= 8)
    return size_t{1} << (sizeof(size_t) * 5);
  return static_cast<size_t>(LIBC_NAMESPACE::cpp::numeric_limits<int>::max());
}

TYPED_TEST(LlvmLibcPrintfWriterTest, WriteWithMaxLengthWithCallback) {
  using CharT = TypeParam;
  CharT str[16];

  OutBuff<CharT> out_buff = {str, 0};

  constexpr size_t WB_BUFFER_SIZE = 8;
  CharT wb_buff[WB_BUFFER_SIZE];
  Writer writer =
      make_writer(wb_buff, WB_BUFFER_SIZE - 1,
                  &overflow_write_flush_to_sink<CharT, copy_to_out>, &out_buff);
  writer.write(ENCODED(CharT, "abcDEF123456"));

  writer.get_write_buffer().template flush_to_sink<copy_to_out>(&out_buff);
  str[out_buff.cur_pos] = ENCODED(CharT, '\0');

  ASSERT_STREQ(ENCODED(CharT, "abcDEF123456"), str);
  ASSERT_EQ(writer.get_chars_written(), size_t{12});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, WriteCharsWithMaxLengthWithCallback) {
  using CharT = TypeParam;
  CharT str[16];

  OutBuff<CharT> out_buff = {str, 0};

  constexpr size_t WB_BUFFER_SIZE = 8;
  CharT wb_buff[WB_BUFFER_SIZE];
  Writer writer =
      make_writer(wb_buff, WB_BUFFER_SIZE - 1,
                  &overflow_write_flush_to_sink<CharT, copy_to_out>, &out_buff);
  writer.write(ENCODED(CharT, '1'), 15);

  writer.get_write_buffer().template flush_to_sink<copy_to_out>(&out_buff);
  str[out_buff.cur_pos] = ENCODED(CharT, '\0');

  ASSERT_STREQ(ENCODED(CharT, "111111111111111"), str);
  ASSERT_EQ(writer.get_chars_written(), size_t{15});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, MixedWriteWithMaxLengthWithCallback) {
  using CharT = TypeParam;
  CharT str[16];

  OutBuff<CharT> out_buff = {str, 0};

  constexpr size_t WB_BUFFER_SIZE = 8;
  CharT wb_buff[WB_BUFFER_SIZE];
  Writer writer =
      make_writer(wb_buff, WB_BUFFER_SIZE - 1,
                  &overflow_write_flush_to_sink<CharT, copy_to_out>, &out_buff);
  writer.write(ENCODED(CharT, 'a'), 3);
  writer.write(ENCODED(CharT, "DEF"));
  writer.write(ENCODED(CharT, '1'), 3);
  writer.write(ENCODED(CharT, "456"));

  writer.get_write_buffer().template flush_to_sink<copy_to_out>(&out_buff);
  str[out_buff.cur_pos] = ENCODED(CharT, '\0');

  ASSERT_STREQ(ENCODED(CharT, "aaaDEF111456"), str);
  ASSERT_EQ(writer.get_chars_written(), size_t{12});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, ZeroLengthBufferWithCallback) {
  using CharT = TypeParam;
  CharT str[16];

  OutBuff<CharT> out_buff = {str, 0};

  constexpr size_t WB_BUFFER_SIZE = 1;
  CharT wb_buff[WB_BUFFER_SIZE];
  Writer writer =
      make_writer(wb_buff, WB_BUFFER_SIZE - 1,
                  &overflow_write_flush_to_sink<CharT, copy_to_out>, &out_buff);
  writer.write(ENCODED(CharT, 'a'), 3);
  writer.write(ENCODED(CharT, "DEF"));
  writer.write(ENCODED(CharT, '1'), 3);
  writer.write(ENCODED(CharT, "456"));

  writer.get_write_buffer().template flush_to_sink<copy_to_out>(&out_buff);
  str[out_buff.cur_pos] = ENCODED(CharT, '\0');

  ASSERT_STREQ(ENCODED(CharT, "aaaDEF111456"), str);
  ASSERT_EQ(writer.get_chars_written(), size_t{12});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, NullStringWithZeroMaxLengthWithCallback) {
  using CharT = TypeParam;
  CharT str[16];

  OutBuff<CharT> out_buff = {str, 0};

  Writer writer =
      make_writer(static_cast<CharT *>(nullptr), 0,
                  &overflow_write_flush_to_sink<CharT, copy_to_out>, &out_buff);
  writer.write(ENCODED(CharT, 'a'), 3);
  writer.write(ENCODED(CharT, "DEF"));
  writer.write(ENCODED(CharT, '1'), 3);
  writer.write(ENCODED(CharT, "456"));

  writer.get_write_buffer().template flush_to_sink<copy_to_out>(&out_buff);
  str[out_buff.cur_pos] = '\0';

  ASSERT_EQ(writer.get_chars_written(), size_t{12});
  ASSERT_STREQ(ENCODED(CharT, "aaaDEF111456"), str);
}

TYPED_TEST(LlvmLibcPrintfWriterTest, LargePadChunkedCallback) {
  using CharT = TypeParam;
  constexpr size_t PAD_LEN = 200;
  CharT str[PAD_LEN + 1];
  OutBuff<CharT> out_buff = {str, 0, 0};

  constexpr size_t WB_BUFFER_SIZE = 8;
  CharT wb_buff[WB_BUFFER_SIZE];
  Writer writer =
      make_writer(wb_buff, WB_BUFFER_SIZE,
                  &overflow_write_flush_to_sink<CharT, copy_to_out>, &out_buff);
  ASSERT_EQ(writer.write(ENCODED(CharT, 'p'), PAD_LEN), WRITE_OK);
  EXPECT_EQ(writer.get_write_buffer().buff_cur, size_t{0});
  ASSERT_EQ(out_buff.cur_pos, PAD_LEN);
  // 8 buffered characters flushed + three 64-character chunks = 4 sink calls.
  EXPECT_EQ(out_buff.call_count, size_t{4});
  EXPECT_EQ(writer.get_chars_written(), PAD_LEN);
  str[out_buff.cur_pos] = ENCODED(CharT, '\0');
  CharT expected[PAD_LEN + 1];
  for (size_t i = 0; i < PAD_LEN; ++i)
    expected[i] = ENCODED(CharT, 'p');
  expected[PAD_LEN] = ENCODED(CharT, '\0');
  EXPECT_STREQ(str, expected);

  // Near-SIZE_MAX padding (> SIZE_MAX - MINI_BUFF_SIZE) must not wrap
  // written + MINI_BUFF_SIZE.
  size_t sink_calls = 0;
  Writer max_writer = make_writer(
      wb_buff, WB_BUFFER_SIZE,
      &overflow_write_flush_to_sink<CharT, stop_after_two_calls>, &sink_calls);
  EXPECT_EQ(
      max_writer.write(ENCODED(CharT, 'q'),
                       LIBC_NAMESPACE::cpp::numeric_limits<size_t>::max() - 10),
      -1);
  EXPECT_EQ(sink_calls, size_t{2});
}

TYPED_TEST(LlvmLibcPrintfWriterTest, LargePadDropOverflow) {
  using CharT = TypeParam;
  constexpr size_t BUFFER_SIZE = 6;
  constexpr size_t LARGE_WIDTH = large_pad_width();
  constexpr size_t EXTRA_WIDTH = 100;
  CharT str[BUFFER_SIZE];
  str[BUFFER_SIZE - 1] = ENCODED(CharT, 'S');

  Writer writer = make_drop_overflow_writer(str, BUFFER_SIZE - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  ASSERT_EQ(writer.write(ENCODED(CharT, "ab")), WRITE_OK);
  EXPECT_EQ(writer.write(ENCODED(CharT, 'x'), LARGE_WIDTH), WRITE_OK);
  EXPECT_EQ(writer.write(ENCODED(CharT, 'y'), EXTRA_WIDTH), WRITE_OK);

  EXPECT_EQ(str[BUFFER_SIZE - 1], ENCODED(CharT, 'S'));
  ASSERT_EQ(wb.buff_cur, BUFFER_SIZE - 1);
  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');
  EXPECT_STREQ(ENCODED(CharT, "abxxx"), str);
  EXPECT_EQ(writer.get_chars_written(), size_t{2} + LARGE_WIDTH + EXTRA_WIDTH);

  Writer empty_writer = make_drop_overflow_writer<CharT>(nullptr, 0);
  EXPECT_EQ(empty_writer.write(ENCODED(CharT, 'z'), LARGE_WIDTH), WRITE_OK);
  EXPECT_EQ(empty_writer.get_write_buffer().buff_cur, size_t{0});
  EXPECT_EQ(empty_writer.get_chars_written(), LARGE_WIDTH);
}

TYPED_TEST(LlvmLibcPrintfWriterTest, LargePadDropOverflowCallback) {
  using CharT = TypeParam;
  constexpr size_t BUFFER_SIZE = 6;
  constexpr size_t LARGE_WIDTH = large_pad_width();
  constexpr size_t EXTRA_WIDTH = 100;
  CharT str[BUFFER_SIZE];
  str[BUFFER_SIZE - 1] = ENCODED(CharT, 'S');

  Writer writer =
      make_writer(str, BUFFER_SIZE - 1, &overflow_write_drop_overflow<CharT>);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  ASSERT_EQ(writer.write(ENCODED(CharT, "ab")), WRITE_OK);
  EXPECT_EQ(writer.write(ENCODED(CharT, 'x'), LARGE_WIDTH), WRITE_OK);
  EXPECT_EQ(writer.write(ENCODED(CharT, 'y'), EXTRA_WIDTH), WRITE_OK);

  EXPECT_EQ(str[BUFFER_SIZE - 1], ENCODED(CharT, 'S'));
  ASSERT_EQ(wb.buff_cur, BUFFER_SIZE - 1);
  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');
  EXPECT_STREQ(ENCODED(CharT, "abxxx"), str);
  EXPECT_EQ(writer.get_chars_written(), size_t{2} + LARGE_WIDTH + EXTRA_WIDTH);

  Writer empty_writer = make_writer(static_cast<CharT *>(nullptr), 0,
                                    &overflow_write_drop_overflow<CharT>);
  EXPECT_EQ(empty_writer.write(ENCODED(CharT, 'z'), LARGE_WIDTH), WRITE_OK);
  EXPECT_EQ(empty_writer.get_write_buffer().buff_cur, size_t{0});
  EXPECT_EQ(empty_writer.get_chars_written(), LARGE_WIDTH);
}

} // namespace
