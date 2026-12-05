//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for generated public stdlib.h declarations.
///
//===----------------------------------------------------------------------===//

#include "src/__support/CPP/type_traits.h"
#include "src/__support/macros/config.h"
#include "test/UnitTest/Test.h"
#include <stdlib.h>

TEST(LlvmLibcStdlibTest, L64aDeclaration) {
  static_assert(
      LIBC_NAMESPACE::cpp::is_same_v<decltype(::l64a), char *(long) noexcept>);
  static_assert(LIBC_NAMESPACE::cpp::is_same_v<decltype(::a64l),
                                               long(const char *) noexcept>);
}
