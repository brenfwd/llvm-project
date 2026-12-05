//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for CharVector.
///
//===----------------------------------------------------------------------===//

#include "hdr/types/size_t.h"
#include "src/__support/char_vector.h"
#include "src/__support/macros/config.h"
#include "test/UnitTest/Test.h"

using LIBC_NAMESPACE::CharVector;

TEST(LlvmLibcCharVectorTest, InitializeCheck) {
  CharVector v;
  ASSERT_EQ(v.length(), size_t(0));
}

TEST(LlvmLibcCharVectorTest, AppendShort) {
  CharVector v;
  ASSERT_EQ(v.length(), size_t(0));

  static constexpr char test_str[] = "1234567890";
  for (size_t i = 0; test_str[i] != '\0'; ++i) {
    v.append(test_str[i]);
  }
  ASSERT_STREQ(v.c_str(), test_str);
}

TEST(LlvmLibcCharVectorTest, AppendMedium) {
  CharVector v;
  ASSERT_EQ(v.length(), size_t(0));

  // 100 characters (each row is 50)
  static constexpr char test_str[] =
      "12345678901234567890123456789012345678901234567890"
      "ABCDEFGHIJKLMNOPQRSTUVWXYabcdefghijklmnopqrstuvwxy";
  for (size_t i = 0; test_str[i] != '\0'; ++i) {
    ASSERT_EQ(v.length(), i);
    v.append(test_str[i]);
  }
  ASSERT_STREQ(v.c_str(), test_str);
  ASSERT_EQ(v.length(), size_t(100));
}

TEST(LlvmLibcCharVectorTest, AppendLong) {
  CharVector v;
  ASSERT_EQ(v.length(), size_t(0));

  // 1000 characters
  static constexpr char test_str[] =
      "12345678901234567890123456789012345678901234567890"
      "ABCDEFGHIJKLMNOPQRSTUVWXYabcdefghijklmnopqrstuvwxy"
      "12345678901234567890123456789012345678901234567890"
      "ABCDEFGHIJKLMNOPQRSTUVWXYabcdefghijklmnopqrstuvwxy"
      "12345678901234567890123456789012345678901234567890"
      "ABCDEFGHIJKLMNOPQRSTUVWXYabcdefghijklmnopqrstuvwxy"
      "12345678901234567890123456789012345678901234567890"
      "ABCDEFGHIJKLMNOPQRSTUVWXYabcdefghijklmnopqrstuvwxy"
      "12345678901234567890123456789012345678901234567890"
      "ABCDEFGHIJKLMNOPQRSTUVWXYabcdefghijklmnopqrstuvwxy"
      "12345678901234567890123456789012345678901234567890"
      "ABCDEFGHIJKLMNOPQRSTUVWXYabcdefghijklmnopqrstuvwxy"
      "12345678901234567890123456789012345678901234567890"
      "ABCDEFGHIJKLMNOPQRSTUVWXYabcdefghijklmnopqrstuvwxy"
      "12345678901234567890123456789012345678901234567890"
      "ABCDEFGHIJKLMNOPQRSTUVWXYabcdefghijklmnopqrstuvwxy"
      "12345678901234567890123456789012345678901234567890"
      "ABCDEFGHIJKLMNOPQRSTUVWXYabcdefghijklmnopqrstuvwxy"
      "12345678901234567890123456789012345678901234567890"
      "ABCDEFGHIJKLMNOPQRSTUVWXYabcdefghijklmnopqrstuvwxy";
  for (size_t i = 0; test_str[i] != '\0'; ++i) {
    ASSERT_EQ(v.length(), i);
    ASSERT_TRUE(v.append(test_str[i]));
  }
  ASSERT_EQ(v.length(), size_t(1000));
  ASSERT_STREQ(v.c_str(), test_str);
}

TEST(LlvmLibcCharVectorTest, AppendAcrossGrowthBoundaries) {
  // Growth triggers at cur_buff_size - 2 (INIT_BUFF_SIZE - 2 == 62, and
  // 2 * INIT_BUFF_SIZE - 2 == 126 after the first doubling).
  constexpr size_t LOCAL_CAPACITY = 62;
  constexpr size_t FIRST_HEAP_CAPACITY = 126;
  char expected[FIRST_HEAP_CAPACITY + 2];
  CharVector v;

  for (size_t i = 0; i <= FIRST_HEAP_CAPACITY; ++i) {
    char ch = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"[i % 26];
    expected[i] = ch;
    expected[i + 1] = '\0';
    ASSERT_TRUE(v.append(ch));
    if (i == LOCAL_CAPACITY - 1 || i == LOCAL_CAPACITY ||
        i == FIRST_HEAP_CAPACITY - 1 || i == FIRST_HEAP_CAPACITY) {
      EXPECT_EQ(v.length(), i + 1);
      EXPECT_STREQ(v.c_str(), expected);
    }
  }
}

#ifdef LIBC_FULL_BUILD
// Full-build unit tests link HermeticTestUtils's fixed 1 MiB bump buffer;
// EXPECT_EXITS isolates exhaustion of that buffer to a forked child process.
TEST(LlvmLibcCharVectorTest, MallocFailurePreservesLocalBuffer) {
  EXPECT_EXITS(
      [] {
        // INIT_BUFF_SIZE - 2 fits in local_buffer; the next append calls
        // malloc.
        constexpr size_t LOCAL_CAPACITY = 62;
        CharVector exhaust;
        while (exhaust.append('x')) {
        }
        CharVector v;
        for (size_t i = 0; i < LOCAL_CAPACITY; ++i) {
          if (!v.append('a'))
            __builtin_trap();
        }
        for (size_t i = 0; i < 8; ++i) {
          if (v.append('b'))
            __builtin_trap();
        }
        if (v.length() != LOCAL_CAPACITY)
          __builtin_trap();
        const char *str = v.c_str();
        for (size_t i = 0; i < LOCAL_CAPACITY; ++i) {
          if (str[i] != 'a')
            __builtin_trap();
        }
        if (str[LOCAL_CAPACITY] != '\0')
          __builtin_trap();
      },
      0);
}

TEST(LlvmLibcCharVectorTest, ReallocFailurePreservesBuffer) {
  EXPECT_EXITS(
      [] {
        // Reaching 2 * INIT_BUFF_SIZE - 2 confirms v moved onto the heap.
        constexpr size_t FIRST_HEAP_CAPACITY = 126;
        CharVector v;
        size_t count = 0;
        while (v.append('a'))
          ++count;
        if (count < FIRST_HEAP_CAPACITY || v.length() != count)
          __builtin_trap();
        if (v.append('b') || v.length() != count)
          __builtin_trap();
        const char *str = v.c_str();
        if (str == nullptr || str[0] != 'a' || str[count - 1] != 'a' ||
            str[count] != '\0')
          __builtin_trap();
      },
      0);
}
#endif // LIBC_FULL_BUILD
