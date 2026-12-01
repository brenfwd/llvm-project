//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Macros defined in sys/select.h.
///
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIBC_MACROS_SYS_SELECT_MACROS_H
#define LLVM_LIBC_MACROS_SYS_SELECT_MACROS_H

#define FD_SETSIZE 1024
#define __FD_SET_WORD_TYPE unsigned long
#define __FD_SET_WORD_SIZE (sizeof(__FD_SET_WORD_TYPE) * 8)
#define __FD_SET_ARRAYSIZE (FD_SETSIZE / __FD_SET_WORD_SIZE)

#define FD_ZERO(__s)                                                           \
  do {                                                                         \
    unsigned __i;                                                              \
    for (__i = 0; __i < __FD_SET_ARRAYSIZE; ++__i)                             \
      (__s)->__set[__i] = 0;                                                   \
  } while (0)

#define __FD_WORD(__fd) ((__fd) / __FD_SET_WORD_SIZE)
#define __FD_MASK(__fd)                                                        \
  ((__FD_SET_WORD_TYPE)1) << ((__FD_SET_WORD_TYPE)((__fd) % __FD_SET_WORD_SIZE))

#define FD_CLR(__fd, __s)                                                      \
  (void)((__s)->__set[__FD_WORD(__fd)] &= ~__FD_MASK(__fd))

#define FD_SET(__fd, __s)                                                      \
  (void)((__s)->__set[__FD_WORD(__fd)] |= __FD_MASK(__fd))

#define FD_ISSET(__fd, __s)                                                    \
  (int)(((__s)->__set[__FD_WORD(__fd)] & __FD_MASK(__fd)) != 0)

#endif // LLVM_LIBC_MACROS_SYS_SELECT_MACROS_H
