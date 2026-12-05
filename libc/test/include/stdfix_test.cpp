//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for generated stdfix.h declarations.
///
//===----------------------------------------------------------------------===//

#include "src/__support/CPP/type_traits.h"
#include "src/__support/macros/config.h"
#include "src/stdfix/lkbits.h"
#include "test/UnitTest/Test.h"

#include <stdfix.h>

namespace {

template <typename> struct UnaryFunctionTraits;

template <typename Ret, typename Arg> struct UnaryFunctionTraits<Ret(Arg)> {
  using ReturnType = Ret;
  using ArgType = Arg;
};

template <typename Ret, typename Arg>
struct UnaryFunctionTraits<Ret(Arg) noexcept> {
  using ReturnType = Ret;
  using ArgType = Arg;
};

} // namespace

TEST(LlvmLibcStdFixTest, LkbitsDeclarationMatchesSpecAndImpl) {
  // Verify the generated <stdfix.h> prototype in unevaluated contexts, as unit
  // tests link internal namespaced entrypoint objects rather than public C
  // symbols.
  using PublicTraits = UnaryFunctionTraits<decltype(::lkbits)>;
  using ImplTraits = UnaryFunctionTraits<decltype(LIBC_NAMESPACE::lkbits)>;

  constexpr bool MATCHES_SPEC =
      LIBC_NAMESPACE::cpp::is_same_v<decltype(::lkbits),
                                     long accum(int_lk_t) noexcept>;
  constexpr bool MATCHES_IMPL_RETURN =
      LIBC_NAMESPACE::cpp::is_same_v<typename PublicTraits::ReturnType,
                                     typename ImplTraits::ReturnType>;
  constexpr bool MATCHES_IMPL_ARG =
      LIBC_NAMESPACE::cpp::is_same_v<typename PublicTraits::ArgType,
                                     typename ImplTraits::ArgType>;

  EXPECT_TRUE(MATCHES_SPEC);
  EXPECT_TRUE(MATCHES_IMPL_RETURN);
  EXPECT_TRUE(MATCHES_IMPL_ARG);
}
