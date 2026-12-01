//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Definition of struct sigevent type.
/// https://man7.org/linux/man-pages/man3/sigevent.3type.html
///
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIBC_TYPES_STRUCT_SIGEVENT_H
#define LLVM_LIBC_TYPES_STRUCT_SIGEVENT_H

#include "pid_t.h"
#include "pthread_attr_t.h"
#include "union_sigval.h"

#ifdef __linux__
struct sigevent {
  union sigval sigev_value;
  int sigev_signo;
  int sigev_notify;
  union {
    int __sigev_pad[(64 - sizeof(int) * 2 - sizeof(union sigval)) /
                    sizeof(int)];
    pid_t __sigev_tid;
    struct {
      void (*__sigev_function)(union sigval);
      pthread_attr_t *__sigev_attribute;
    } __sigev_thread;
  } __sigev_un;
};

#define sigev_notify_function __sigev_un.__sigev_thread.__sigev_function
#define sigev_notify_attributes __sigev_un.__sigev_thread.__sigev_attribute
#define sigev_notify_thread_id __sigev_un.__sigev_tid
#else
struct sigevent {
  int sigev_notify;
  int sigev_signo;
  union sigval sigev_value;
  void (*sigev_notify_function)(union sigval);
  pthread_attr_t *sigev_notify_attributes;
};
#endif

#endif // LLVM_LIBC_TYPES_STRUCT_SIGEVENT_H
