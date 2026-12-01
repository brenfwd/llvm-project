//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for DyadicFloat and rounding_direction.
///
//===----------------------------------------------------------------------===//

#include "src/__support/FPUtil/dyadic_float.h"
#include "src/__support/big_int.h"
#include "src/__support/macros/properties/types.h"
#include "test/UnitTest/FEnvSafeTest.h"
#include "test/UnitTest/FPMatcher.h"
#include "test/UnitTest/RoundingModeUtils.h"
#include "test/UnitTest/Test.h"
#include "utils/MPFRWrapper/MPFRUtils.h"

using DFloat128 = LIBC_NAMESPACE::fputil::DyadicFloat<128>;
using Float192 = LIBC_NAMESPACE::fputil::DyadicFloat<192>;
using Float256 = LIBC_NAMESPACE::fputil::DyadicFloat<256>;
using LIBC_NAMESPACE::Sign;

TEST(LlvmLibcDyadicFloatTest, BasicConversions) {
  DFloat128 x(Sign::POS, /*exponent*/ 0,
              /*mantissa*/ DFloat128::MantissaType(1));
  ASSERT_FP_EQ(1.0f, float(x));
  ASSERT_FP_EQ(1.0, double(x));

  DFloat128 y(0x1.0p-53);
  ASSERT_FP_EQ(0x1.0p-53f, float(y));
  ASSERT_FP_EQ(0x1.0p-53, double(y));

  DFloat128 z = quick_add(x, y);

  EXPECT_FP_EQ_ALL_ROUNDING(float(x) + float(y), float(z));
  EXPECT_FP_EQ_ALL_ROUNDING(double(x) + double(y), double(z));
}

TEST(LlvmLibcDyadicFloatTest, QuickAdd) {
  Float192 x(Sign::POS, /*exponent*/ 0,
             /*mantissa*/ Float192::MantissaType(0x123456));
  ASSERT_FP_EQ(0x1.23456p20, double(x));

  Float192 y(0x1.abcdefp-20);
  ASSERT_FP_EQ(0x1.abcdefp-20, double(y));

  Float192 z = quick_add(x, y);
  EXPECT_FP_EQ_ALL_ROUNDING(double(x) + double(y), double(z));

  DFloat128 a(0x1.0p0);
  ASSERT_FP_EQ(0x1.0p0, double(a));

  DFloat128 b(0x1.0p128);
  ASSERT_FP_EQ(0x1.0p128, double(b));

  DFloat128 c1 = quick_add(a, b);
  EXPECT_FP_EQ(double(a) + double(b), double(c1));

  DFloat128 c2 = quick_add(b, a);
  EXPECT_FP_EQ(double(b) + double(a), double(c2));
}

TEST(LlvmLibcDyadicFloatTest, QuickMul) {
  Float256 x(Sign::POS, /*exponent*/ 0,
             /*mantissa*/ Float256::MantissaType(0x123456));
  ASSERT_FP_EQ(0x1.23456p20, double(x));

  Float256 y(0x1.abcdefp-25);
  ASSERT_FP_EQ(0x1.abcdefp-25, double(y));

  Float256 z = quick_mul(x, y);
  EXPECT_FP_EQ_ALL_ROUNDING(double(x) * double(y), double(z));
}

#define TEST_EDGE_RANGES(Name, Type)                                           \
  TEST(LlvmLibcDyadicFloatTest, EdgeRanges##Name) {                            \
    using Bits = LIBC_NAMESPACE::fputil::FPBits<Type>;                         \
    using DFType = LIBC_NAMESPACE::fputil::DyadicFloat<Bits::STORAGE_LEN>;     \
    Type max_normal = Bits::max_normal().get_val();                            \
    Type min_normal = Bits::min_normal().get_val();                            \
    Type min_subnormal = Bits::min_subnormal().get_val();                      \
    Type two(2);                                                               \
                                                                               \
    DFType x(min_normal);                                                      \
    EXPECT_FP_EQ_ALL_ROUNDING(min_normal, static_cast<Type>(x));               \
    --x.exponent;                                                              \
    EXPECT_FP_EQ(min_normal / two, static_cast<Type>(x));                      \
                                                                               \
    DFType y(two *min_normal - min_subnormal);                                 \
    --y.exponent;                                                              \
    EXPECT_FP_EQ(min_normal, static_cast<Type>(y));                            \
                                                                               \
    DFType z(min_subnormal);                                                   \
    EXPECT_FP_EQ_ALL_ROUNDING(min_subnormal, static_cast<Type>(z));            \
    --z.exponent;                                                              \
    EXPECT_FP_EQ(Bits::zero().get_val(), static_cast<Type>(z));                \
                                                                               \
    DFType t(max_normal);                                                      \
    EXPECT_FP_EQ_ALL_ROUNDING(max_normal, static_cast<Type>(t));               \
    ++t.exponent;                                                              \
    EXPECT_FP_EQ(Bits::inf().get_val(), static_cast<Type>(t));                 \
  }                                                                            \
  static_assert(true, "Require semicolon.")

TEST_EDGE_RANGES(Float, float);
TEST_EDGE_RANGES(Double, double);
TEST_EDGE_RANGES(LongDouble, long double);
#ifdef LIBC_TYPES_HAS_FLOAT16
TEST_EDGE_RANGES(Float16, float16);
#endif

using LlvmLibcDyadicFloatRoundingTest = LIBC_NAMESPACE::testing::FEnvSafeTest;

TEST_F(LlvmLibcDyadicFloatRoundingTest, RoundingDirectionRShiftOne) {
  using DFloat64 = LIBC_NAMESPACE::fputil::DyadicFloat<64>;
  using LIBC_NAMESPACE::UInt;
  using LIBC_NAMESPACE::fputil::rounding_direction;
  using LIBC_NAMESPACE::fputil::testing::ForceRoundingMode;
  using LIBC_NAMESPACE::fputil::testing::RoundingMode;

  ForceRoundingMode r(RoundingMode::Nearest);
  if (!r.success)
    return;

  int round_dir = 0;
  DFloat128 even_tie_128(Sign::POS, -1, (UInt<128>(1) << 127) | UInt<128>(1));
  EXPECT_EQ(even_tie_128.as_mantissa_type_rounded(&round_dir),
            (UInt<128>(1) << 126));
  EXPECT_EQ(round_dir, -1);

  DFloat128 odd_tie_128(Sign::POS, -1, (UInt<128>(1) << 127) | UInt<128>(3));
  EXPECT_EQ(odd_tie_128.as_mantissa_type_rounded(&round_dir),
            (UInt<128>(1) << 126) + UInt<128>(2));
  EXPECT_EQ(round_dir, 1);

  Float192 even_tie_192(Sign::POS, -1, (UInt<192>(1) << 191) | UInt<192>(1));
  EXPECT_EQ(even_tie_192.as_mantissa_type_rounded(&round_dir),
            (UInt<192>(1) << 190));
  EXPECT_EQ(round_dir, -1);

  DFloat64 even_64 =
      DFloat64::round(Sign::POS, -51, (UInt<64>(1) << 52) | UInt<64>(1), 1);
  EXPECT_FP_EQ(0x1.0p0, static_cast<double>(even_64));

  DFloat64 odd_64 =
      DFloat64::round(Sign::POS, -51, (UInt<64>(1) << 52) | UInt<64>(3), 1);
  EXPECT_FP_EQ(0x1.0000000000004p0, static_cast<double>(odd_64));

  EXPECT_EQ(rounding_direction(UInt<128>(1), 1, Sign::POS), -1);
  EXPECT_EQ(rounding_direction(UInt<128>(3), 1, Sign::POS), 1);
  EXPECT_EQ(rounding_direction(UInt<128>(2), 2, Sign::POS), -1);
  EXPECT_EQ(rounding_direction(UInt<128>(3), 2, Sign::POS), 1);
}
