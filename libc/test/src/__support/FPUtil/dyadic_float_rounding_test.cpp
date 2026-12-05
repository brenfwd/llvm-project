//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for DyadicFloat rounding_direction without MPFR dependencies.
///
//===----------------------------------------------------------------------===//

#include "src/__support/FPUtil/dyadic_float.h"
#include "src/__support/big_int.h"
#include "src/__support/macros/attributes.h"
#include "src/__support/macros/config.h"
#include "src/__support/sign.h"
#include "test/UnitTest/FEnvSafeTest.h"
#include "test/UnitTest/FPMatcher.h"
#include "test/UnitTest/RoundingModeUtils.h"
#include "test/UnitTest/Test.h"

#if LIBC_HAS_CONSTANT_EVALUATION
static_assert(LIBC_NAMESPACE::fputil::rounding_direction(
                  LIBC_NAMESPACE::UInt<64>(1), 1, LIBC_NAMESPACE::Sign::POS) ==
              -1);
static_assert(LIBC_NAMESPACE::fputil::rounding_direction(
                  LIBC_NAMESPACE::UInt<64>(3), 1, LIBC_NAMESPACE::Sign::POS) ==
              1);
static_assert(LIBC_NAMESPACE::fputil::rounding_direction(
                  LIBC_NAMESPACE::UInt<128>(1), 1, LIBC_NAMESPACE::Sign::POS) ==
              -1);
static_assert(LIBC_NAMESPACE::fputil::rounding_direction(
                  LIBC_NAMESPACE::UInt<128>(3), 1, LIBC_NAMESPACE::Sign::POS) ==
              1);
static_assert(LIBC_NAMESPACE::fputil::rounding_direction(
                  LIBC_NAMESPACE::UInt<192>(1), 1, LIBC_NAMESPACE::Sign::POS) ==
              -1);
static_assert(LIBC_NAMESPACE::fputil::rounding_direction(
                  LIBC_NAMESPACE::UInt<192>(3), 1, LIBC_NAMESPACE::Sign::POS) ==
              1);
#endif

using LlvmLibcDyadicFloatRoundingTest = LIBC_NAMESPACE::testing::FEnvSafeTest;

TEST_F(LlvmLibcDyadicFloatRoundingTest, RoundingDirectionRShiftOne) {
  using DFloat64 = LIBC_NAMESPACE::fputil::DyadicFloat<64>;
  using DFloat128 = LIBC_NAMESPACE::fputil::DyadicFloat<128>;
  using Float192 = LIBC_NAMESPACE::fputil::DyadicFloat<192>;
  using LIBC_NAMESPACE::Sign;
  using LIBC_NAMESPACE::UInt;
  using LIBC_NAMESPACE::fputil::rounding_direction;
  using LIBC_NAMESPACE::fputil::testing::ForceRoundingMode;
  using LIBC_NAMESPACE::fputil::testing::RoundingMode;

  {
    ForceRoundingMode r(RoundingMode::Nearest);
    if (r.success) {
      int round_dir = 0;
      DFloat128 even_pos_128(Sign::POS, -1,
                             (UInt<128>(1) << 127) | UInt<128>(1));
      EXPECT_EQ(even_pos_128.as_mantissa_type_rounded(&round_dir),
                (UInt<128>(1) << 126));
      EXPECT_EQ(round_dir, -1);

      DFloat128 odd_pos_128(Sign::POS, -1,
                            (UInt<128>(1) << 127) | UInt<128>(3));
      EXPECT_EQ(odd_pos_128.as_mantissa_type_rounded(&round_dir),
                (UInt<128>(1) << 126) + UInt<128>(2));
      EXPECT_EQ(round_dir, 1);

      DFloat128 even_neg_128(Sign::NEG, -1,
                             (UInt<128>(1) << 127) | UInt<128>(1));
      EXPECT_EQ(even_neg_128.as_mantissa_type_rounded(&round_dir),
                -(UInt<128>(1) << 126));
      EXPECT_EQ(round_dir, -1);

      DFloat128 odd_neg_128(Sign::NEG, -1,
                            (UInt<128>(1) << 127) | UInt<128>(3));
      EXPECT_EQ(odd_neg_128.as_mantissa_type_rounded(&round_dir),
                -((UInt<128>(1) << 126) + UInt<128>(2)));
      EXPECT_EQ(round_dir, 1);

      Float192 even_pos_192(Sign::POS, -1,
                            (UInt<192>(1) << 191) | UInt<192>(1));
      EXPECT_EQ(even_pos_192.as_mantissa_type_rounded(&round_dir),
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
      EXPECT_EQ(rounding_direction(UInt<128>(1), 1, Sign::NEG), -1);
      EXPECT_EQ(rounding_direction(UInt<128>(3), 1, Sign::NEG), 1);
      EXPECT_EQ(rounding_direction(UInt<128>(2), 2, Sign::POS), -1);
      EXPECT_EQ(rounding_direction(UInt<128>(3), 2, Sign::POS), 1);
    }
  }

#ifndef LIBC_MATH_HAS_ASSUME_ROUND_NEAREST_ONLY
  {
    ForceRoundingMode r(RoundingMode::TowardZero);
    if (r.success) {
      int round_dir = 0;
      DFloat128 odd_pos_128(Sign::POS, -1,
                            (UInt<128>(1) << 127) | UInt<128>(3));
      EXPECT_EQ(odd_pos_128.as_mantissa_type_rounded(&round_dir),
                (UInt<128>(1) << 126) + UInt<128>(1));
      EXPECT_EQ(round_dir, -1);
      EXPECT_EQ(rounding_direction(UInt<128>(1), 1, Sign::POS), -1);
      EXPECT_EQ(rounding_direction(UInt<128>(3), 1, Sign::POS), -1);
      EXPECT_EQ(rounding_direction(UInt<128>(1), 1, Sign::NEG), -1);
      EXPECT_EQ(rounding_direction(UInt<128>(3), 1, Sign::NEG), -1);
    }
  }
  {
    ForceRoundingMode r(RoundingMode::Downward);
    if (r.success) {
      int round_dir = 0;
      DFloat128 even_neg_128(Sign::NEG, -1,
                             (UInt<128>(1) << 127) | UInt<128>(1));
      EXPECT_EQ(even_neg_128.as_mantissa_type_rounded(&round_dir),
                -((UInt<128>(1) << 126) + UInt<128>(1)));
      EXPECT_EQ(round_dir, 1);
      EXPECT_EQ(rounding_direction(UInt<128>(1), 1, Sign::POS), -1);
      EXPECT_EQ(rounding_direction(UInt<128>(3), 1, Sign::POS), -1);
      EXPECT_EQ(rounding_direction(UInt<128>(1), 1, Sign::NEG), 1);
      EXPECT_EQ(rounding_direction(UInt<128>(3), 1, Sign::NEG), 1);
    }
  }
  {
    ForceRoundingMode r(RoundingMode::Upward);
    if (r.success) {
      int round_dir = 0;
      DFloat128 even_pos_128(Sign::POS, -1,
                             (UInt<128>(1) << 127) | UInt<128>(1));
      EXPECT_EQ(even_pos_128.as_mantissa_type_rounded(&round_dir),
                (UInt<128>(1) << 126) + UInt<128>(1));
      EXPECT_EQ(round_dir, 1);
      EXPECT_EQ(rounding_direction(UInt<128>(1), 1, Sign::POS), 1);
      EXPECT_EQ(rounding_direction(UInt<128>(3), 1, Sign::POS), 1);
      EXPECT_EQ(rounding_direction(UInt<128>(1), 1, Sign::NEG), -1);
      EXPECT_EQ(rounding_direction(UInt<128>(3), 1, Sign::NEG), -1);
    }
  }
#endif
}
