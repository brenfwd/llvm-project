//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for struct sigevent.
///
//===----------------------------------------------------------------------===//

#include "include/llvm-libc-macros/offsetof-macro.h"
#include "include/llvm-libc-types/pid_t.h"
#include "include/llvm-libc-types/pthread_attr_t.h"
#include "include/llvm-libc-types/struct_sigevent.h"
#include "include/llvm-libc-types/union_sigval.h"
#include "test/UnitTest/Test.h"

static void dummy_notify(union sigval) {}

TEST(LlvmLibcSigeventTest, FieldsAndLinuxUapiLayout) {
  // Standard POSIX member names must not be macro-expanded over local names.
  int sigev_notify_function = 42;
  int sigev_notify_attributes = 84;
  EXPECT_EQ(sigev_notify_function, 42);
  EXPECT_EQ(sigev_notify_attributes, 84);

  pthread_attr_t attr = {};
  struct sigevent se = {};
  se.sigev_notify = 1;
  se.sigev_signo = 14;
  se.sigev_value.sival_int = 777;
  se.sigev_notify_function = &dummy_notify;
  se.sigev_notify_attributes = &attr;

  EXPECT_EQ(se.sigev_notify, 1);
  EXPECT_EQ(se.sigev_signo, 14);
  EXPECT_EQ(se.sigev_value.sival_int, 777);
  EXPECT_EQ(se.sigev_notify_function, &dummy_notify);
  EXPECT_EQ(se.sigev_notify_attributes, &attr);

#ifdef __linux__
  static_assert(sizeof(struct sigevent) == 64,
                "Linux struct sigevent must match 64-byte UAPI layout");
  static_assert(offsetof(struct sigevent, sigev_value) == 0,
                "sigev_value must be at offset 0");
  static_assert(offsetof(struct sigevent, sigev_signo) == sizeof(union sigval),
                "sigev_signo must follow sigev_value");
  static_assert(offsetof(struct sigevent, sigev_notify) ==
                    sizeof(union sigval) + sizeof(int),
                "sigev_notify must follow sigev_signo");
  static_assert(offsetof(struct sigevent, __sigev_pad) ==
                    sizeof(union sigval) + 2 * sizeof(int),
                "__sigev_pad must follow sigev_notify");
  static_assert(offsetof(struct sigevent, sigev_notify_thread_id) ==
                    offsetof(struct sigevent, __sigev_pad),
                "sigev_notify_thread_id must start at the union offset");
  static_assert(offsetof(struct sigevent, sigev_notify_function) ==
                    offsetof(struct sigevent, __sigev_pad),
                "sigev_notify_function must start at the union offset");
  static_assert(offsetof(struct sigevent, sigev_notify_attributes) ==
                    offsetof(struct sigevent, __sigev_pad) +
                        sizeof(void (*)(union sigval)),
                "sigev_notify_attributes must follow sigev_notify_function");

  struct sigevent tid_se = {};
  tid_se.sigev_notify_thread_id = static_cast<pid_t>(1234);
  EXPECT_EQ(tid_se.sigev_notify_thread_id, static_cast<pid_t>(1234));
#else
#ifdef sigev_notify_thread_id
#error "sigev_notify_thread_id must not be defined on non-Linux targets"
#endif
#endif // __linux__
}
