//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Integration test verifying TLS is initialized before IRELATIVE resolvers.
///
//===----------------------------------------------------------------------===//

#include "test/IntegrationTest/test.h"

#ifndef __has_attribute
#define __has_attribute(x) 0
#endif

#if __has_attribute(ifunc)

[[gnu::tls_model("initial-exec")]] static __thread int tls_selector = 7;

static int selected_impl() { return 42; }
static int fallback_impl() { return 84; }

using DispatchedFn = int (*)();

extern "C" DispatchedFn tls_ifunc_resolver() {
  return tls_selector == 7 ? selected_impl : fallback_impl;
}

extern "C" int tls_dispatched() __attribute__((ifunc("tls_ifunc_resolver")));

TEST_MAIN() {
  ASSERT_EQ(tls_dispatched(), 42);
  return 0;
}

#else

TEST_MAIN() { return 0; }

#endif
