//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for snprintf.
///
//===----------------------------------------------------------------------===//

#include "src/stdio/snprintf.h"

#include "hdr/errno_macros.h"
#include "src/__support/CPP/limits.h"
#include "src/__support/macros/properties/architectures.h"
#include "test/UnitTest/ErrnoCheckingTest.h"
#include "test/UnitTest/ErrnoSetterMatcher.h"
#include "test/UnitTest/Test.h"

using LlvmLibcSNPrintfTest = LIBC_NAMESPACE::testing::ErrnoCheckingTest;

// The sprintf test cases cover testing the shared printf functionality, so
// these tests will focus on snprintf exclusive features.

TEST(LlvmLibcSNPrintfTest, CutOff) {
  char buff[100];
  int written;

  written = LIBC_NAMESPACE::snprintf(buff, 16,
                                     "A simple string with no conversions.");
  EXPECT_EQ(written, 36);
  ASSERT_STREQ(buff, "A simple string");

  written = LIBC_NAMESPACE::snprintf(buff, 5, "%s", "1234567890");
  EXPECT_EQ(written, 10);
  ASSERT_STREQ(buff, "1234");

  written = LIBC_NAMESPACE::snprintf(buff, 67, "%-101c", 'a');
  EXPECT_EQ(written, 101);
  ASSERT_STREQ(buff, "a "
                     "        " // Each of these is 8 spaces, and there are 8.
                     "        " // In total there are 65 spaces
                     "        " // 'a' + 65 spaces + '\0' = 67
                     "        "
                     "        "
                     "        "
                     "        "
                     "        ");

  // passing null as the output pointer is allowed as long as buffsz is 0.
  written = LIBC_NAMESPACE::snprintf(nullptr, 0, "%s and more", "1234567890");
  EXPECT_EQ(written, 19);

  written = LIBC_NAMESPACE::snprintf(nullptr, 0, "%*s", INT_MIN, "nothing");
  EXPECT_EQ(written, INT_MAX);
}

TEST(LlvmLibcSNPrintfTest, NoCutOff) {
  char buff[64];
  int written;

  written = LIBC_NAMESPACE::snprintf(buff, 37,
                                     "A simple string with no conversions.");
  EXPECT_EQ(written, 36);
  ASSERT_STREQ(buff, "A simple string with no conversions.");

  written = LIBC_NAMESPACE::snprintf(buff, 20, "%s", "1234567890");
  EXPECT_EQ(written, 10);
  ASSERT_STREQ(buff, "1234567890");
}

TEST(LlvmLibcSNPrintfTest, CharsWrittenOverflow) {
  char buff[0];

  // Trigger an overflow in the return value of snprintf by writing more than
  // INT_MAX bytes.
  int int_max = LIBC_NAMESPACE::cpp::numeric_limits<int>::max();
  int written = LIBC_NAMESPACE::snprintf(buff, 0, "%*stest", int_max, "");
  EXPECT_LT(written, 0);
  ASSERT_ERRNO_FAILURE();
}

#if !defined(LIBC_COPT_PRINTF_DISABLE_FLOAT) &&                                \
    !defined(LIBC_COPT_FLOAT_TO_STR_REDUCED_PRECISION)
#if !defined(LIBC_COPT_FLOAT_TO_STR_USE_INT_CALC) &&                           \
    !defined(LIBC_TARGET_ARCH_IS_RISCV32) &&                                   \
    !defined(LIBC_TEST_UNDER_EMULATOR)
TEST_F(LlvmLibcSNPrintfTest, LargeFloatPrecision) {
  using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::Fails;
  using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::Succeeds;

#ifdef __linux__
  constexpr int EXPECTED_OVERFLOW_ERRNO = EOVERFLOW;
#else
  constexpr int EXPECTED_OVERFLOW_ERRNO = ERANGE;
#endif
  constexpr int INT_MAX_VAL = LIBC_NAMESPACE::cpp::numeric_limits<int>::max();
  char buff[32];

  // For P = INT_MAX and -4 <= X <= -2, P - (X + 1) exceeds INT_MAX; verify %g
  // does not wrap negative to default precision 6 (and exercises 64-bit
  // exp_precision - base_10_exp in zero_after_digits).
  EXPECT_THAT(LIBC_NAMESPACE::snprintf(buff, sizeof(buff), "%.*g", INT_MAX_VAL,
                                       0x1.0p-4),
              Succeeds(6));
  ASSERT_STREQ(buff, "0.0625");

  EXPECT_THAT(LIBC_NAMESPACE::snprintf(buff, sizeof(buff), "%.*g", INT_MAX_VAL,
                                       0x1.0p-10),
              Succeeds(12));
  ASSERT_STREQ(buff, "0.0009765625");

  // With '#', trailing zeroes are kept so %g forwards precision 2^31 to %f via
  // override_precision, and PaddingWriter must not wrap min_width -
  // total_digits to a positive padding count.
  EXPECT_THAT(LIBC_NAMESPACE::snprintf(buff, sizeof(buff), "%#.*g", INT_MAX_VAL,
                                       0x1.0p-4),
              Fails(EXPECTED_OVERFLOW_ERRNO));
  ASSERT_STREQ(buff, "0.06250000000000000000000000000");

  EXPECT_THAT(LIBC_NAMESPACE::snprintf(buff, sizeof(buff), "%.*f", INT_MAX_VAL,
                                       0x1.0p-4),
              Fails(EXPECTED_OVERFLOW_ERRNO));
  ASSERT_STREQ(buff, "0.06250000000000000000000000000");

  EXPECT_THAT(LIBC_NAMESPACE::snprintf(buff, sizeof(buff), "%.*e", INT_MAX_VAL,
                                       0x1.0p-4),
              Fails(EXPECTED_OVERFLOW_ERRNO));
  ASSERT_STREQ(buff, "6.25000000000000000000000000000");
}
#endif
#endif
