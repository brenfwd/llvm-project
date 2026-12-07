//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Baremetal implementation header of vfscanf.
///
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIBC_SRC_STDIO_BAREMETAL_VFSCANF_INTERNAL_H
#define LLVM_LIBC_SRC_STDIO_BAREMETAL_VFSCANF_INTERNAL_H

#include "hdr/stdio_macros.h"
#include "hdr/types/FILE.h"
#include "src/__support/arg_list.h"
#include "src/__support/macros/attributes.h"
#include "src/__support/macros/config.h"
#include "src/stdio/baremetal/file_internal.h"
#include "src/stdio/scanf_core/reader.h"
#include "src/stdio/scanf_core/scanf_main.h"

namespace LIBC_NAMESPACE_DECL {

namespace internal {

class StreamReader : public scanf_core::Reader<StreamReader> {
  ::FILE *stream;
  bool eof = false;

public:
  LIBC_INLINE StreamReader(::FILE *stream) : stream(stream) {}

  LIBC_INLINE char getc() {
    char c;
    auto result = read_internal(&c, 1, stream);
    if (result != 1) {
      eof = true;
      return '\0';
    }
    return c;
  }
  LIBC_INLINE void ungetc(int c) {
    if (!eof)
      (void)ungetc_internal(c, stream);
  }
  LIBC_INLINE bool reached_eof() const { return eof; }
};

} // namespace internal

LIBC_INLINE int vfscanf_internal(::FILE *__restrict stream,
                                 const char *__restrict format,
                                 internal::ArgList &args) {
  internal::StreamReader reader(stream);
  // Return EOF only when an input failure occurs before any conversion
  // completes.
  bool input_failure = false;
  int retval = scanf_core::scanf_main(&reader, format, args, &input_failure);
  return (retval == 0 && input_failure) ? EOF : retval;
}

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_STDIO_BAREMETAL_VFSCANF_INTERNAL_H
