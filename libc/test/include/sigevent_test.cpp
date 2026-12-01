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
#include "include/llvm-libc-types/struct_sigevent.h"
#include "test/UnitTest/Test.h"

static void dummy_notify(union sigval) {}

TEST(LlvmLibcSigeventTest, FieldsAndLinuxUapiLayout) {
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
  using SigevUn = decltype(se.__sigev_un);
  using SigevThread = decltype(se.__sigev_un.__sigev_thread);

  static_assert(sizeof(struct sigevent) == 64,
                "Linux struct sigevent must match 64-byte UAPI layout");
  static_assert(offsetof(struct sigevent, sigev_value) == 0,
                "sigev_value must be at offset 0");
  static_assert(offsetof(struct sigevent, sigev_signo) == sizeof(union sigval),
                "sigev_signo must follow sigev_value");
  static_assert(offsetof(struct sigevent, sigev_notify) ==
                    sizeof(union sigval) + sizeof(int),
                "sigev_notify must follow sigev_signo");
  static_assert(offsetof(struct sigevent, __sigev_un) ==
                    sizeof(union sigval) + 2 * sizeof(int),
                "__sigev_un must follow sigev_notify");
  static_assert(offsetof(SigevUn, __sigev_tid) == 0,
                "__sigev_tid must start at offset 0 of __sigev_un");
  static_assert(offsetof(SigevUn, __sigev_thread) == 0,
                "__sigev_thread must start at offset 0 of __sigev_un");
  static_assert(offsetof(SigevThread, __sigev_function) == 0,
                "__sigev_function must be at offset 0 of __sigev_thread");
  static_assert(offsetof(SigevThread, __sigev_attribute) ==
                    sizeof(void (*)(union sigval)),
                "__sigev_attribute must follow __sigev_function");

  EXPECT_EQ(&se.sigev_notify_function,
            &se.__sigev_un.__sigev_thread.__sigev_function);
  EXPECT_EQ(&se.sigev_notify_attributes,
            &se.__sigev_un.__sigev_thread.__sigev_attribute);

  struct sigevent tid_se = {};
  tid_se.sigev_notify_thread_id = static_cast<pid_t>(1234);
  EXPECT_EQ(&tid_se.sigev_notify_thread_id, &tid_se.__sigev_un.__sigev_tid);
  EXPECT_EQ(tid_se.sigev_notify_thread_id, static_cast<pid_t>(1234));
#endif // __linux__
}
