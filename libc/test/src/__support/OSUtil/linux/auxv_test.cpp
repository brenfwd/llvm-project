//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for Linux auxv::Vector.
///
//===----------------------------------------------------------------------===//

#include "hdr/sys_auxv_macros.h"
#include "src/__support/CPP/optional.h"
#include "src/__support/OSUtil/linux/auxv.h"
#include "test/UnitTest/Test.h"

namespace LIBC_NAMESPACE_DECL {

TEST(LlvmLibcOSUtilAuxvTest, FallbackAndOverride) {
  cpp::optional<unsigned long> page_size = auxv::get(AT_PAGESZ);
  ASSERT_TRUE(page_size.has_value());
  EXPECT_GT(*page_size, 0UL);

  const auxv::Entry *saved_entries = &*auxv::Vector::begin();
  ASSERT_NE(saved_entries->type, static_cast<unsigned long>(AT_NULL));

  constexpr auxv::Entry CUSTOM_AUXV[] = {
      {AT_PAGESZ, 65536UL},
      {AT_HWCAP, 0x1234UL},
      {AT_NULL, 0UL},
  };
  auxv::Vector::initialize_unsafe(CUSTOM_AUXV);
  EXPECT_EQ(auxv::get(AT_PAGESZ).value_or(0UL), 65536UL);
  EXPECT_EQ(auxv::get(AT_HWCAP).value_or(0UL), 0x1234UL);
  EXPECT_FALSE(auxv::get(AT_BASE).has_value());

  // Restore original pointer captured before the override.
  auxv::Vector::initialize_unsafe(saved_entries);
  EXPECT_EQ(auxv::get(AT_PAGESZ).value_or(0UL), *page_size);
}

} // namespace LIBC_NAMESPACE_DECL
