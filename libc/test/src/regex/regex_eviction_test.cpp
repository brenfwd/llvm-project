//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Cross-call transient derivative eviction tests for POSIX regexec.
///
//===----------------------------------------------------------------------===//

#include "hdr/regex_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/types/regex_t.h"
#include "hdr/types/size_t.h"
#include "src/__support/CPP/scope.h"
#include "src/regex/regcomp.h"
#include "src/regex/regexec.h"
#include "src/regex/regfree.h"
#include "test/UnitTest/Test.h"

using LIBC_NAMESPACE::cpp::scope_exit;

TEST(LlvmLibcRegexEvictionTest, RepeatedQueriesDoNotSaturatePool) {
  const char *pattern =
      "^[a-z0-9-]*-("
      "a..................0|b..................1|c..................2|"
      "d..................3|e..................4|f..................5|"
      "g..................6|h..................7|i..................8|"
      "j..................9|k..................a|l..................b|"
      "m..................c|n..................d|o..................e|"
      "p..................f|q..................q"
      ")-ok$";

  regex_t re{};
  ASSERT_EQ(LIBC_NAMESPACE::regcomp(&re, pattern, REG_EXTENDED | REG_NOSUB), 0);
  scope_exit guard([&re] { LIBC_NAMESPACE::regfree(&re); });

  const char branches[] = "abcdefghijklmnop";
  char query[64];
  for (uint32_t i = 0; i < 600u; ++i) {
    uint32_t h = (i + 1u) * 2654435761u;
    uint32_t mask = (h >> 16) ^ (h & 0xffffu);
    if (mask == 0)
      mask = 1u;
    size_t p = 0;
    query[p++] = 'x';
    for (int b = 0; b < 16 && p + 3 < sizeof(query); ++b) {
      if ((mask >> b) & 1u) {
        query[p++] = '-';
        query[p++] = branches[b];
      }
    }
    query[p] = '\0';
    EXPECT_EQ(LIBC_NAMESPACE::regexec(&re, query, 0, nullptr, 0), REG_NOMATCH);
  }

  EXPECT_EQ(LIBC_NAMESPACE::regexec(&re, "svc-q0-nomatch", 0, nullptr, 0),
            REG_NOMATCH);
  EXPECT_EQ(LIBC_NAMESPACE::regexec(&re, "svc-q0123456789abcdefghq-ok", 0,
                                    nullptr, 0),
            0);
}
