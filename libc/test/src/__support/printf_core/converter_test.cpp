//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for the printf converter.
///
//===----------------------------------------------------------------------===//

#include "src/__support/macros/properties/os.h"
#include "src/__support/printf_core/converter.h"
#include "src/__support/printf_core/core_structs.h"
#include "src/__support/printf_core/writer.h"

#include "test/UnitTest/CharLiteralUtils.h"
#include "test/UnitTest/Test.h"

#ifdef LIBC_TARGET_OS_IS_LINUX
#include "hdr/fcntl_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/sys_mman_macros.h"
#include "hdr/types/size_t.h"
#include "hdr/types/ssize_t.h"
#include "src/__support/CPP/scope.h"
#include "src/__support/CPP/string_view.h"
#include "src/__support/libc_errno.h"
#include "src/fcntl/open.h"
#include "src/sys/mman/mmap.h"
#include "src/sys/mman/munmap.h"
#include "src/unistd/close.h"
#include "src/unistd/unlink.h"
#include "src/unistd/write.h"
#include "test/UnitTest/ErrnoCheckingTest.h"
#include "test/UnitTest/ErrnoSetterMatcher.h"
#endif // LIBC_TARGET_OS_IS_LINUX

namespace {

using LIBC_NAMESPACE::printf_core::FormatSection;
using LIBC_NAMESPACE::printf_core::make_drop_overflow_writer;
using LIBC_NAMESPACE::printf_core::Mode;
using LIBC_NAMESPACE::printf_core::OverflowMode;
using LIBC_NAMESPACE::printf_core::WriteBuffer;
using LIBC_NAMESPACE::printf_core::Writer;

#if defined(LIBC_TYPES_WCHAR_T_IS_UTF32) &&                                    \
    !defined(LIBC_COPT_PRINTF_DISABLE_WIDE)
using TestCharTypes = LIBC_NAMESPACE::testing::Types<char, wchar_t>;
#else
using TestCharTypes = LIBC_NAMESPACE::testing::Types<char>;
#endif

template <typename T>
class LlvmLibcTypedPrintfConverterTest : public LIBC_NAMESPACE::testing::Test {
};
TYPED_TEST_SUITE(LlvmLibcTypedPrintfConverterTest, TestCharTypes);

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, SimpleRawConversion) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();

  FormatSection<CharT> raw_section;
  raw_section.has_conv = false;
  raw_section.raw_string = ENCODED(CharT, "abc");

  LIBC_NAMESPACE::printf_core::convert(&writer, raw_section);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "abc"));
  ASSERT_EQ(writer.get_chars_written(), size_t{3});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, PercentConversion) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();

  FormatSection<CharT> simple_conv;
  simple_conv.has_conv = true;
  simple_conv.raw_string = ENCODED(CharT, "%%");
  simple_conv.conv_name = ENCODED(CharT, '%');

  LIBC_NAMESPACE::printf_core::convert(&writer, simple_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "%"));
  ASSERT_EQ(writer.get_chars_written(), size_t{1});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, CharConversionSimple) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> simple_conv;
  simple_conv.has_conv = true;
  // If has_conv is true, the raw string is ignored. They are not being parsed
  // and match the actual conversion taking place so that you can compare these
  // tests with other implmentations. The raw strings are completely optional.
  simple_conv.raw_string = ENCODED(CharT, "%c");
  simple_conv.conv_name = ENCODED(CharT, 'c');
  simple_conv.conv_val_raw = 'D';

  LIBC_NAMESPACE::printf_core::convert(&writer, simple_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "D"));
  ASSERT_EQ(writer.get_chars_written(), size_t{1});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, CharConversionRightJustified) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> right_justified_conv;
  right_justified_conv.has_conv = true;
  right_justified_conv.raw_string = ENCODED(CharT, "%4c");
  right_justified_conv.conv_name = ENCODED(CharT, 'c');
  right_justified_conv.min_width = 4;
  right_justified_conv.conv_val_raw = 'E';
  LIBC_NAMESPACE::printf_core::convert(&writer, right_justified_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "   E"));
  ASSERT_EQ(writer.get_chars_written(), size_t{4});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, CharConversionLeftJustified) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> left_justified_conv;
  left_justified_conv.has_conv = true;
  left_justified_conv.raw_string = ENCODED(CharT, "%-4c");
  left_justified_conv.conv_name = ENCODED(CharT, 'c');
  left_justified_conv.flags =
      LIBC_NAMESPACE::printf_core::FormatFlags::LEFT_JUSTIFIED;
  left_justified_conv.min_width = 4;
  left_justified_conv.conv_val_raw = 'F';
  LIBC_NAMESPACE::printf_core::convert(&writer, left_justified_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "F   "));
  ASSERT_EQ(writer.get_chars_written(), size_t{4});
}

#if !defined(LIBC_COPT_PRINTF_DISABLE_WIDE)

TEST(LlvmLibcPrintfConverterTest, CharConversionInvalidAscii) {
  // For *wprintf functions, a "%c" conversion should convert the argument to
  // wchar_t as if by calling btowc(), which is an error for an invalid
  // multibyte sequence of length 1 (i.e. not a valid ASCII value).

  wchar_t str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  FormatSection<wchar_t> invalid_conv;
  invalid_conv.has_conv = true;
  invalid_conv.raw_string = L"%c";
  invalid_conv.conv_name = L'c';
  invalid_conv.conv_val_raw = 128;
  ASSERT_LT(LIBC_NAMESPACE::printf_core::convert(&writer, invalid_conv), 0);
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, WideCharConversionSimple) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> simple_conv;
  simple_conv.has_conv = true;
  // If has_conv is true, the raw string is ignored. They are not being parsed
  // and match the actual conversion taking place so that you can compare these
  // tests with other implmentations. The raw strings are completely optional.
  simple_conv.raw_string = ENCODED(CharT, "%lc");
  simple_conv.length_modifier = LIBC_NAMESPACE::printf_core::LengthModifier::l;
  simple_conv.conv_name = ENCODED(CharT, 'c');
  simple_conv.conv_val_raw = L'D';

  LIBC_NAMESPACE::printf_core::convert(&writer, simple_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "D"));
  ASSERT_EQ(writer.get_chars_written(), size_t{1});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, WideCharConversionRightJustified) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> right_justified_conv;
  right_justified_conv.has_conv = true;
  right_justified_conv.raw_string = ENCODED(CharT, "%4lc");
  right_justified_conv.length_modifier =
      LIBC_NAMESPACE::printf_core::LengthModifier::l;
  right_justified_conv.conv_name = ENCODED(CharT, 'c');
  right_justified_conv.min_width = 4;
  right_justified_conv.conv_val_raw = L'E';
  LIBC_NAMESPACE::printf_core::convert(&writer, right_justified_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "   E"));
  ASSERT_EQ(writer.get_chars_written(), size_t{4});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, WideCharConversionLeftJustified) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> left_justified_conv;
  left_justified_conv.has_conv = true;
  left_justified_conv.raw_string = ENCODED(CharT, "%-4lc");
  left_justified_conv.length_modifier =
      LIBC_NAMESPACE::printf_core::LengthModifier::l;
  left_justified_conv.conv_name = ENCODED(CharT, 'c');
  left_justified_conv.flags =
      LIBC_NAMESPACE::printf_core::FormatFlags::LEFT_JUSTIFIED;
  left_justified_conv.min_width = 4;
  left_justified_conv.conv_val_raw = L'F';
  LIBC_NAMESPACE::printf_core::convert(&writer, left_justified_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "F   "));
  ASSERT_EQ(writer.get_chars_written(), size_t{4});
}

#endif // !LIBC_COPT_PRINTF_DISABLE_WIDE

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, StringConversionSimple) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();

  FormatSection<CharT> simple_conv;
  simple_conv.has_conv = true;
  simple_conv.raw_string = ENCODED(CharT, "%s");
  simple_conv.conv_name = ENCODED(CharT, 's');
  simple_conv.conv_val_ptr = const_cast<char *>("DEF");

  LIBC_NAMESPACE::printf_core::convert(&writer, simple_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "DEF"));
  ASSERT_EQ(writer.get_chars_written(), size_t{3});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, StringConversionPrecisionHigh) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> high_precision_conv;
  high_precision_conv.has_conv = true;
  high_precision_conv.raw_string = ENCODED(CharT, "%.4s");
  high_precision_conv.conv_name = ENCODED(CharT, 's');
  high_precision_conv.precision = 4;
  high_precision_conv.conv_val_ptr = const_cast<char *>("456");
  LIBC_NAMESPACE::printf_core::convert(&writer, high_precision_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "456"));
  ASSERT_EQ(writer.get_chars_written(), size_t{3});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, StringConversionPrecisionLow) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> low_precision_conv;
  low_precision_conv.has_conv = true;
  low_precision_conv.raw_string = ENCODED(CharT, "%.2s");
  low_precision_conv.conv_name = ENCODED(CharT, 's');
  low_precision_conv.precision = 2;
  low_precision_conv.conv_val_ptr = const_cast<char *>("xyz");
  LIBC_NAMESPACE::printf_core::convert(&writer, low_precision_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "xy"));
  ASSERT_EQ(writer.get_chars_written(), size_t{2});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, StringConversionNoNullTerminator) {
  // When a precision is specified for a %s conversion, the input string does
  // not need to be null-terminated, provided it contains at least as many
  // characters as the specified precision.

  using CharT = TypeParam;
  CharT str[60];
  Writer writer =
      make_drop_overflow_writer(str, sizeof(str) / sizeof(CharT) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();

  const CharT input[] = {ENCODED(CharT, 'j'), ENCODED(CharT, 'k'),
                         ENCODED(CharT, 'l')};

  FormatSection<CharT> no_null_terminator_conv;
  no_null_terminator_conv.has_conv = true;
  no_null_terminator_conv.raw_string = ENCODED(CharT, "%.3s");
  no_null_terminator_conv.conv_name = ENCODED(CharT, 's');
  no_null_terminator_conv.precision = 3;
  if constexpr (LIBC_NAMESPACE::cpp::is_same_v<CharT, wchar_t>) {
    no_null_terminator_conv.length_modifier =
        LIBC_NAMESPACE::printf_core::LengthModifier::l;
  }
  no_null_terminator_conv.conv_val_ptr = const_cast<CharT *>(input);

  LIBC_NAMESPACE::printf_core::convert(&writer, no_null_terminator_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "jkl"));
  ASSERT_EQ(writer.get_chars_written(), size_t{3});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, StringConversionRightJustified) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> right_justified_conv;
  right_justified_conv.has_conv = true;
  right_justified_conv.raw_string = ENCODED(CharT, "%4s");
  right_justified_conv.conv_name = ENCODED(CharT, 's');
  right_justified_conv.min_width = 4;
  right_justified_conv.conv_val_ptr = const_cast<char *>("789");
  LIBC_NAMESPACE::printf_core::convert(&writer, right_justified_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, " 789"));
  ASSERT_EQ(writer.get_chars_written(), size_t{4});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, StringConversionLeftJustified) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> left_justified_conv;
  left_justified_conv.has_conv = true;
  left_justified_conv.raw_string = ENCODED(CharT, "%-4s");
  left_justified_conv.conv_name = ENCODED(CharT, 's');
  left_justified_conv.flags =
      LIBC_NAMESPACE::printf_core::FormatFlags::LEFT_JUSTIFIED;
  left_justified_conv.min_width = 4;
  left_justified_conv.conv_val_ptr = const_cast<char *>("ghi");
  LIBC_NAMESPACE::printf_core::convert(&writer, left_justified_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "ghi "));
  ASSERT_EQ(writer.get_chars_written(), size_t{4});
}

#if !defined(LIBC_COPT_PRINTF_DISABLE_WIDE)

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, WideStringConversionSimple) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();

  FormatSection<CharT> simple_conv;
  simple_conv.has_conv = true;
  simple_conv.raw_string = ENCODED(CharT, "%ls");
  simple_conv.length_modifier = LIBC_NAMESPACE::printf_core::LengthModifier::l;
  simple_conv.conv_name = ENCODED(CharT, 's');
  simple_conv.conv_val_ptr = const_cast<wchar_t *>(L"DEF");

  LIBC_NAMESPACE::printf_core::convert(&writer, simple_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "DEF"));
  ASSERT_EQ(writer.get_chars_written(), size_t{3});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest,
           WideStringConversionPrecisionHigh) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> high_precision_conv;
  high_precision_conv.has_conv = true;
  high_precision_conv.raw_string = ENCODED(CharT, "%.4ls");
  high_precision_conv.length_modifier =
      LIBC_NAMESPACE::printf_core::LengthModifier::l;
  high_precision_conv.conv_name = ENCODED(CharT, 's');
  high_precision_conv.precision = 4;
  high_precision_conv.conv_val_ptr = const_cast<wchar_t *>(L"456");
  LIBC_NAMESPACE::printf_core::convert(&writer, high_precision_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "456"));
  ASSERT_EQ(writer.get_chars_written(), size_t{3});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, WideStringConversionPrecisionLow) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> low_precision_conv;
  low_precision_conv.has_conv = true;
  low_precision_conv.raw_string = ENCODED(CharT, "%.2ls");
  low_precision_conv.length_modifier =
      LIBC_NAMESPACE::printf_core::LengthModifier::l;
  low_precision_conv.conv_name = ENCODED(CharT, 's');
  low_precision_conv.precision = 2;
  low_precision_conv.conv_val_ptr = const_cast<wchar_t *>(L"xyz");
  LIBC_NAMESPACE::printf_core::convert(&writer, low_precision_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "xy"));
  ASSERT_EQ(writer.get_chars_written(), size_t{2});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest,
           WideStringConversionRightJustified) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> right_justified_conv;
  right_justified_conv.has_conv = true;
  right_justified_conv.raw_string = ENCODED(CharT, "%4ls");
  right_justified_conv.length_modifier =
      LIBC_NAMESPACE::printf_core::LengthModifier::l;
  right_justified_conv.conv_name = ENCODED(CharT, 's');
  right_justified_conv.min_width = 4;
  right_justified_conv.conv_val_ptr = const_cast<wchar_t *>(L"789");
  LIBC_NAMESPACE::printf_core::convert(&writer, right_justified_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, " 789"));
  ASSERT_EQ(writer.get_chars_written(), size_t{4});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest,
           WideStringConversionLeftJustified) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> left_justified_conv;
  left_justified_conv.has_conv = true;
  left_justified_conv.raw_string = ENCODED(CharT, "%-4ls");
  left_justified_conv.length_modifier =
      LIBC_NAMESPACE::printf_core::LengthModifier::l;
  left_justified_conv.conv_name = ENCODED(CharT, 's');
  left_justified_conv.flags =
      LIBC_NAMESPACE::printf_core::FormatFlags::LEFT_JUSTIFIED;
  left_justified_conv.min_width = 4;
  left_justified_conv.conv_val_ptr = const_cast<wchar_t *>(L"ghi");
  LIBC_NAMESPACE::printf_core::convert(&writer, left_justified_conv);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "ghi "));
  ASSERT_EQ(writer.get_chars_written(), size_t{4});
}

#endif // !LIBC_COPT_PRINTF_DISABLE_WIDE

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, IntConversionSimple) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> section;
  section.has_conv = true;
  section.raw_string = ENCODED(CharT, "%d");
  section.conv_name = ENCODED(CharT, 'd');
  section.conv_val_raw = 12345;
  LIBC_NAMESPACE::printf_core::convert(&writer, section);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "12345"));
  ASSERT_EQ(writer.get_chars_written(), size_t{5});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, HexConversion) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> section;
  section.has_conv = true;
  section.raw_string = ENCODED(CharT, "%#018x");
  section.conv_name = ENCODED(CharT, 'x');
  section.flags = static_cast<LIBC_NAMESPACE::printf_core::FormatFlags>(
      LIBC_NAMESPACE::printf_core::FormatFlags::ALTERNATE_FORM |
      LIBC_NAMESPACE::printf_core::FormatFlags::LEADING_ZEROES);
  section.min_width = 18;
  section.conv_val_raw = 0x123456ab;
  LIBC_NAMESPACE::printf_core::convert(&writer, section);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');
  ASSERT_STREQ(str, ENCODED(CharT, "0x00000000123456ab"));
  ASSERT_EQ(writer.get_chars_written(), size_t{18});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, BinaryConversion) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();
  FormatSection<CharT> section;
  section.has_conv = true;
  section.raw_string = ENCODED(CharT, "%b");
  section.conv_name = ENCODED(CharT, 'b');
  section.conv_val_raw = 42;
  LIBC_NAMESPACE::printf_core::convert(&writer, section);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');

  ASSERT_STREQ(str, ENCODED(CharT, "101010"));
  ASSERT_EQ(writer.get_chars_written(), size_t{6});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, PointerConversion) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();

  FormatSection<CharT> section;
  section.has_conv = true;
  section.raw_string = ENCODED(CharT, "%p");
  section.conv_name = ENCODED(CharT, 'p');
  section.conv_val_ptr = (void *)(0x123456ab);
  LIBC_NAMESPACE::printf_core::convert(&writer, section);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');
  ASSERT_STREQ(str, ENCODED(CharT, "0x123456ab"));
  ASSERT_EQ(writer.get_chars_written(), size_t{10});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, OctConversion) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, sizeof(str) - 1);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();

  FormatSection<CharT> section;
  section.has_conv = true;
  section.raw_string = ENCODED(CharT, "%o");
  section.conv_name = ENCODED(CharT, 'o');
  section.conv_val_raw = 01234;
  LIBC_NAMESPACE::printf_core::convert(&writer, section);

  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');
  ASSERT_STREQ(str, ENCODED(CharT, "1234"));
  ASSERT_EQ(writer.get_chars_written(), size_t{4});
}

TYPED_TEST(LlvmLibcTypedPrintfConverterTest, StringConversionNegativeMinWidth) {
  using CharT = TypeParam;
  CharT str[60];
  Writer writer = make_drop_overflow_writer(str, 59);
  WriteBuffer<CharT> &wb = writer.get_write_buffer();

  FormatSection<CharT> conv;
  conv.has_conv = true;
  conv.raw_string = ENCODED(CharT, "%s");
  conv.conv_name = ENCODED(CharT, 's');
  conv.min_width = -5;
  conv.conv_val_ptr = const_cast<char *>("DEF");

  ASSERT_EQ(LIBC_NAMESPACE::printf_core::convert(&writer, conv),
            LIBC_NAMESPACE::printf_core::WRITE_OK);
  wb.buff[wb.buff_cur] = ENCODED(CharT, '\0');
  ASSERT_STREQ(str, ENCODED(CharT, "DEF"));
  ASSERT_EQ(writer.get_chars_written(), size_t{3});

#if defined(LIBC_TYPES_WCHAR_T_IS_UTF32) &&                                    \
    !defined(LIBC_COPT_PRINTF_DISABLE_WIDE)
  Writer wide_writer = make_drop_overflow_writer(str, 59);
  WriteBuffer<CharT> &wide_wb = wide_writer.get_write_buffer();
  FormatSection<CharT> wide_conv;
  wide_conv.has_conv = true;
  wide_conv.raw_string = ENCODED(CharT, "%ls");
  wide_conv.length_modifier = LIBC_NAMESPACE::printf_core::LengthModifier::l;
  wide_conv.conv_name = ENCODED(CharT, 's');
  wide_conv.min_width = -5;
  wide_conv.conv_val_ptr = const_cast<wchar_t *>(L"DEF");

  ASSERT_EQ(LIBC_NAMESPACE::printf_core::convert(&wide_writer, wide_conv),
            LIBC_NAMESPACE::printf_core::WRITE_OK);
  wide_wb.buff[wide_wb.buff_cur] = ENCODED(CharT, '\0');
  ASSERT_STREQ(str, ENCODED(CharT, "DEF"));
  ASSERT_EQ(wide_writer.get_chars_written(), size_t{3});
#endif
}

#if defined(LIBC_TARGET_OS_IS_LINUX) && SIZE_MAX > 0xFFFFFFFFULL
using LlvmLibcPrintfConverterErrnoTest =
    LIBC_NAMESPACE::testing::ErrnoCheckingTest;

TEST_F(LlvmLibcPrintfConverterErrnoTest, StringConversionLengthExceedsIntMax) {
  using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::EQ;
  using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::GE;
  using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::GT;
  using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::returns;
  using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::Succeeds;

  constexpr size_t CHUNK_SIZE = size_t{16} * 1024 * 1024;
  constexpr size_t NUM_CHUNKS = 128;
  constexpr size_t STR_LEN = CHUNK_SIZE * NUM_CHUNKS; // 2 GiB (0x80000000)
  constexpr size_t TAIL_SIZE = 65536;
  constexpr size_t TOTAL_SIZE = STR_LEN + TAIL_SIZE;

  const auto FILE_PATH = libc_make_test_file_path("printf_string_2gib.test");
  int fd = LIBC_NAMESPACE::open(FILE_PATH, O_RDWR | O_CREAT | O_TRUNC, 0600);
  ASSERT_THAT(fd, returns(GE(0)).with_errno(EQ(0)));
  LIBC_NAMESPACE::cpp::scope_exit close_fd([&] {
    if (fd >= 0)
      EXPECT_THAT(LIBC_NAMESPACE::close(fd), Succeeds(0));
  });
  ASSERT_THAT(LIBC_NAMESPACE::unlink(FILE_PATH), Succeeds(0));

  char fill_buf[4096];
  for (size_t i = 0; i < sizeof(fill_buf); ++i)
    fill_buf[i] = 'A';
  size_t written = 0;
  while (written < CHUNK_SIZE) {
    ssize_t n = LIBC_NAMESPACE::write(fd, fill_buf, sizeof(fill_buf));
    ASSERT_THAT(n, returns(GT(ssize_t{0})).with_errno(EQ(0)));
    written += static_cast<size_t>(n);
  }

  void *base = LIBC_NAMESPACE::mmap(nullptr, TOTAL_SIZE, PROT_NONE,
                                    MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (base == MAP_FAILED) {
    libc_errno = 0;
    return;
  }
  LIBC_NAMESPACE::cpp::scope_exit unmap_base([&] {
    EXPECT_THAT(LIBC_NAMESPACE::munmap(base, TOTAL_SIZE), Succeeds(0));
  });

  char *str = static_cast<char *>(base);
  for (size_t i = 0; i < NUM_CHUNKS; ++i) {
    void *mapped =
        LIBC_NAMESPACE::mmap(str + i * CHUNK_SIZE, CHUNK_SIZE, PROT_READ,
                             MAP_SHARED | MAP_FIXED, fd, 0);
    if (mapped == MAP_FAILED) {
      libc_errno = 0;
      return;
    }
  }
  ASSERT_THAT(LIBC_NAMESPACE::close(fd), Succeeds(0));
  fd = -1;

  void *tail =
      LIBC_NAMESPACE::mmap(str + STR_LEN, TAIL_SIZE, PROT_READ,
                           MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
  if (tail == MAP_FAILED) {
    libc_errno = 0;
    return;
  }

  struct RecordState {
    size_t payload_bytes = 0;
    bool saw_space_padding = false;
  };
  auto callback = [](WriteBuffer<char> &,
                     LIBC_NAMESPACE::cpp::basic_string_view<char> new_str,
                     void *raw_state) -> int {
    auto *state = static_cast<RecordState *>(raw_state);
    if (!new_str.empty() && new_str[0] == ' ') {
      state->saw_space_padding = true;
      // Abort right away so an unpatched padding loop does not spin.
      return -1;
    }
    state->payload_bytes += new_str.size();
    return LIBC_NAMESPACE::printf_core::WRITE_OK;
  };

  {
    RecordState state;
    Writer writer = LIBC_NAMESPACE::printf_core::make_writer<char>(
        nullptr, 0, callback, &state);
    FormatSection<char> conv;
    conv.has_conv = true;
    conv.raw_string = "%s";
    conv.conv_name = 's';
    conv.min_width = 0;
    conv.conv_val_ptr = str;

    int rc = LIBC_NAMESPACE::printf_core::convert(&writer, conv);
    EXPECT_EQ(rc, LIBC_NAMESPACE::printf_core::WRITE_OK);
    EXPECT_FALSE(state.saw_space_padding);
    EXPECT_EQ(state.payload_bytes, STR_LEN);
    EXPECT_EQ(writer.get_chars_written(), STR_LEN);
  }

  {
    RecordState state;
    Writer writer = LIBC_NAMESPACE::printf_core::make_writer<char>(
        nullptr, 0, callback, &state);
    FormatSection<char> conv;
    conv.has_conv = true;
    conv.raw_string = "%s";
    conv.conv_name = 's';
    conv.min_width = 10;
    conv.conv_val_ptr = str;

    int rc = LIBC_NAMESPACE::printf_core::convert(&writer, conv);
    EXPECT_EQ(rc, LIBC_NAMESPACE::printf_core::WRITE_OK);
    EXPECT_FALSE(state.saw_space_padding);
    EXPECT_EQ(state.payload_bytes, STR_LEN);
    EXPECT_EQ(writer.get_chars_written(), STR_LEN);
  }
}
#endif // defined(LIBC_TARGET_OS_IS_LINUX) && SIZE_MAX > 0xFFFFFFFFULL

} // namespace
