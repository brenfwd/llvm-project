//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Linux implementation for `stat` functionality via the `statx` syscall.
///
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIBC_SRC___SUPPORT_OSUTIL_LINUX_STAT_STAT_VIA_STATX_H
#define LLVM_LIBC_SRC___SUPPORT_OSUTIL_LINUX_STAT_STAT_VIA_STATX_H

#include "hdr/stdint_proxy.h"
#include "hdr/types/dev_t.h"
#include "hdr/types/struct_stat.h"
#include "src/__support/OSUtil/linux/stat/kernel_statx_types.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/statx.h"
#include "src/__support/common.h"
#include "src/__support/error_or.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {
namespace internal {

/// Encodes `(major, minor)` into 64-bit Linux `dev_t`, extending the kernel's
/// 32-bit `new_encode_dev()` and matching LLVM-libc `makedev()`.
LIBC_INLINE constexpr dev_t encode_dev(uint32_t major, uint32_t minor) {
  static_assert(sizeof(dev_t) == 8, "dev_t must be 64-bit");
  return (static_cast<dev_t>(major & 0x00000fffU) << 8) |
         (static_cast<dev_t>(major & 0xfffff000U) << 32) |
         (static_cast<dev_t>(minor & 0x000000ffU) << 0) |
         (static_cast<dev_t>(minor & 0xffffff00U) << 12);
}

/// Populates `statbuf` from `xbuf`.
LIBC_INLINE constexpr void statx_to_stat(const kernel_statx_buf &xbuf,
                                         struct stat *__restrict statbuf) {
  statbuf->st_dev = encode_dev(xbuf.stx_dev_major, xbuf.stx_dev_minor);
  statbuf->st_ino = static_cast<decltype(statbuf->st_ino)>(xbuf.stx_ino);
  statbuf->st_mode = xbuf.stx_mode;
  statbuf->st_nlink = xbuf.stx_nlink;
  statbuf->st_uid = xbuf.stx_uid;
  statbuf->st_gid = xbuf.stx_gid;
  statbuf->st_rdev = encode_dev(xbuf.stx_rdev_major, xbuf.stx_rdev_minor);
  statbuf->st_size = xbuf.stx_size;
  statbuf->st_atim.tv_sec = xbuf.stx_atime.tv_sec;
  statbuf->st_atim.tv_nsec = xbuf.stx_atime.tv_nsec;
  statbuf->st_mtim.tv_sec = xbuf.stx_mtime.tv_sec;
  statbuf->st_mtim.tv_nsec = xbuf.stx_mtime.tv_nsec;
  statbuf->st_ctim.tv_sec = xbuf.stx_ctime.tv_sec;
  statbuf->st_ctim.tv_nsec = xbuf.stx_ctime.tv_nsec;
  statbuf->st_blksize = xbuf.stx_blksize;
  statbuf->st_blocks =
      static_cast<decltype(statbuf->st_blocks)>(xbuf.stx_blocks);
}

/// Populates `statbuf` via a call to the `statx` syscall.
LIBC_INLINE ErrorOr<void> stat_via_statx(int dirfd, const char *__restrict path,
                                         int flags,
                                         struct stat *__restrict statbuf) {
  kernel_statx_buf xbuf;
  ErrorOr<int> result = linux_syscalls::statx(
      dirfd, path, flags, KERNEL_STATX_BASIC_STATS_MASK, &xbuf);
  if (!result.has_value())
    return Error(result.error());

  statx_to_stat(xbuf, statbuf);
  return {};
}

} // namespace internal
} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC___SUPPORT_OSUTIL_LINUX_STAT_STAT_VIA_STATX_H
