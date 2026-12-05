//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Named semaphore implementation for Linux.
///
//===----------------------------------------------------------------------===//

#include "src/semaphore/linux/semaphore.h"

#include "hdr/errno_macros.h"
#include "hdr/fcntl_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/sys_mman_macros.h"
#include "hdr/sys_stat_macros.h"
#include "hdr/types/mode_t.h"
#include "hdr/types/off_t.h"
#include "hdr/types/size_t.h"
#include "hdr/types/ssize_t.h"
#include "hdr/types/struct_stat.h"
#include "hdr/types/uid_t.h"
#include "src/__support/CPP/array.h"
#include "src/__support/CPP/mutex.h"
#include "src/__support/CPP/new.h"
#include "src/__support/CPP/string_view.h"
#include "src/__support/OSUtil/linux/stat/stat_via_statx.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/close.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/ftruncate.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/geteuid.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/getrandom.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/link.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/mmap.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/munmap.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/open.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/read.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/unlink.h"
#include "src/__support/ctype_utils.h"
#include "src/__support/error_or.h"
#include "src/__support/macros/attributes.h"
#include "src/__support/macros/config.h"
#include "src/__support/threads/raw_mutex.h"
#include "src/string/memory_utils/inline_memcpy.h"
#include "src/sys/mman/linux/shm_common.h"

namespace LIBC_NAMESPACE_DECL {

// Named semaphores are backed by files in /dev/shm/.
// A "sem." prefix avoids name collisions with shm_open objects.
static constexpr cpp::string_view SEM_PREFIX = "/dev/shm/sem.";
static constexpr char SHM_DIR[] = "/dev/shm";
static constexpr char PROTECTED_REGULAR_PATH[] =
    "/proc/sys/fs/protected_regular";

// Temporary files use a distinct prefix so initialization can complete before
// atomic link() publication.
static constexpr cpp::string_view SEM_TMP_PREFIX = "/dev/shm/sem.tmp_";

// 8 random bytes from getrandom() produce a 16-character hex suffix, giving
// 2^64 possible temporary names.
static constexpr size_t RANDOM_SUFFIX_BYTES = 8;
static constexpr size_t RANDOM_SUFFIX_HEX_LEN = RANDOM_SUFFIX_BYTES * 2;

// Upper bound on retries for temp-file name collisions and concurrent unlink
// races on the O_CREAT fallback path.
static constexpr int MAX_OPEN_RETRIES = 64;

// O_NOFOLLOW rejects symlinks in /dev/shm/. O_CLOEXEC avoids leaking the fd to
// child processes across exec. O_NONBLOCK avoids blocking on special files
// before S_ISREG verification.
static constexpr int DEFAULT_OFLAGS = O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK;

namespace {

using TmpPath =
    cpp::array<char, SEM_TMP_PREFIX.size() + RANDOM_SUFFIX_HEX_LEN + 1>;

// Process-local registry of active MAP_SHARED mappings returned by
// Semaphore::open. Uses inline .bss storage with anonymous MAP_PRIVATE extra
// pages so freestanding libc.a needs no heap allocator and inherited mappings
// remain tracked in a child process after fork().
class MappingRegistry {
  static constexpr size_t INLINE_CAPACITY = 64;
  static constexpr size_t CHUNK_BYTES = 4096;

  struct Chunk {
    Chunk *next;
    size_t used;
    Semaphore *entries[(CHUNK_BYTES - sizeof(Chunk *) - sizeof(size_t)) /
                       sizeof(Semaphore *)];
  };
  static_assert(sizeof(Chunk) <= CHUNK_BYTES,
                "MappingRegistry::Chunk must fit within one 4 KiB page.");

  RawMutex lock{};
  Semaphore *inline_entries[INLINE_CAPACITY]{};
  Chunk *head = nullptr;

  bool try_insert_locked(Semaphore *sem) {
    Semaphore **free_slot = nullptr;
    Chunk *free_chunk = nullptr;
    for (Semaphore *&slot : inline_entries) {
      if (slot == sem)
        return true;
      if (slot == nullptr && free_slot == nullptr)
        free_slot = &slot;
    }
    for (Chunk *c = head; c != nullptr; c = c->next) {
      for (Semaphore *&slot : c->entries) {
        if (slot == sem)
          return true;
        if (slot == nullptr && free_slot == nullptr) {
          free_slot = &slot;
          free_chunk = c;
        }
      }
    }
    if (free_slot == nullptr)
      return false;
    *free_slot = sem;
    if (free_chunk != nullptr)
      ++free_chunk->used;
    return true;
  }

public:
  constexpr MappingRegistry() : lock(), inline_entries{}, head(nullptr) {}

  int add(Semaphore *sem) {
    if (sem == nullptr)
      return EINVAL;
    {
      cpp::lock_guard guard(lock);
      if (try_insert_locked(sem))
        return 0;
    }

    auto mem_or =
        linux_syscalls::mmap(nullptr, CHUNK_BYTES, PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (!mem_or.has_value())
      return mem_or.error();

    auto *chunk = static_cast<Chunk *>(mem_or.value());
    bool linked = false;
    {
      cpp::lock_guard guard(lock);
      if (!try_insert_locked(sem)) {
        chunk->entries[0] = sem;
        chunk->used = 1;
        chunk->next = head;
        head = chunk;
        linked = true;
      }
    }
    if (!linked)
      (void)linux_syscalls::munmap(chunk, CHUNK_BYTES);
    return 0;
  }

  bool remove(Semaphore *sem) {
    if (sem == nullptr)
      return false;
    Chunk *to_unmap = nullptr;
    bool found = false;
    {
      cpp::lock_guard guard(lock);
      for (Semaphore *&slot : inline_entries) {
        if (slot == sem) {
          slot = nullptr;
          found = true;
          break;
        }
      }
      if (!found) {
        for (Chunk **prev = &head; *prev != nullptr;) {
          Chunk *c = *prev;
          for (Semaphore *&slot : c->entries) {
            if (slot == sem) {
              slot = nullptr;
              --c->used;
              if (c->used == 0) {
                *prev = c->next;
                to_unmap = c;
              }
              found = true;
              break;
            }
          }
          if (found)
            break;
          prev = &c->next;
        }
      }
    }
    if (to_unmap != nullptr)
      (void)linux_syscalls::munmap(to_unmap, CHUNK_BYTES);
    return found;
  }
};

} // namespace

static LIBC_CONSTINIT MappingRegistry active_mappings{};

static int read_protected_regular() {
  auto fd_or = linux_syscalls::open(PROTECTED_REGULAR_PATH,
                                    O_RDONLY | DEFAULT_OFLAGS, 0);
  if (!fd_or.has_value())
    return 2;
  int pfd = *fd_or;
  char buf[8]{};
  ErrorOr<ssize_t> n_or = Error(EINTR);
  for (int tries = 0; tries < 4; ++tries) {
    n_or = linux_syscalls::read(pfd, buf, sizeof(buf));
    if (n_or.has_value() || n_or.error() != EINTR)
      break;
  }
  linux_syscalls::close(pfd);
  if (!n_or.has_value())
    return 2;
  const ssize_t n = *n_or;
  if (n <= 0)
    return 2;
  return internal::parse_protected_regular(buf, static_cast<size_t>(n));
}

static ErrorOr<TmpPath> generate_tmp_path() {
  // fill out 8 random bytes.
  cpp::array<uint8_t, RANDOM_SUFFIX_BYTES> rand_bytes{};
  auto ret = linux_syscalls::getrandom(rand_bytes.data(), rand_bytes.size(), 0);
  if (!ret.has_value())
    return Error(ret.error());

  TmpPath path;
  inline_memcpy(path.data(), SEM_TMP_PREFIX.data(), SEM_TMP_PREFIX.size());

  // Encode each random byte as two hex digits, and fill out tmp path.
  char *dst = path.data() + SEM_TMP_PREFIX.size();
  for (size_t i = 0; i < RANDOM_SUFFIX_BYTES; ++i) {
    *dst++ = internal::int_to_b36_char(rand_bytes[i] >> 4);
    *dst++ = internal::int_to_b36_char(rand_bytes[i] & 0xf);
  }
  *dst = '\0';
  return path;
}

// map an open semaphore fd into memory.
static ErrorOr<Semaphore *> map_semaphore(int fd) {
  auto mmap_or = linux_syscalls::mmap(
      nullptr, sizeof(Semaphore), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  linux_syscalls::close(fd);

  if (!mmap_or.has_value())
    return Error(mmap_or.error());

  return reinterpret_cast<Semaphore *>(mmap_or.value());
}

// open an existing named semaphore file, validate it, and map it.
static ErrorOr<Semaphore *> open_existing(const char *path,
                                          bool check_sticky_owner) {
  auto fd_or = linux_syscalls::open(path, O_RDWR | DEFAULT_OFLAGS, 0);
  if (!fd_or.has_value())
    return Error(fd_or.error());
  int fd = *fd_or;

  struct stat st;
  if (auto st_or = internal::stat_via_statx(fd, "", AT_EMPTY_PATH, &st);
      !st_or.has_value()) {
    linux_syscalls::close(fd);
    return Error(st_or.error());
  }
  if (!S_ISREG(st.st_mode)) {
    linux_syscalls::close(fd);
    return Error(EINVAL);
  }

  // Match Linux may_create_in_sticky (fs.protected_regular) on the O_CREAT
  // fallback without O_EXCL, where link() returned EEXIST and open() omits
  // O_CREAT.
  if (check_sticky_owner) {
    struct stat dir_st;
    if (auto dir_or = internal::stat_via_statx(AT_FDCWD, SHM_DIR, 0, &dir_st);
        !dir_or.has_value()) {
      linux_syscalls::close(fd);
      return Error(dir_or.error());
    }
    if ((dir_st.st_mode & S_ISVTX) && (dir_st.st_mode & (S_IWOTH | S_IWGRP)) &&
        st.st_uid != dir_st.st_uid) {
      uid_t euid = linux_syscalls::geteuid();
      if (st.st_uid != euid && !internal::may_open_in_sticky_dir(
                                   dir_st.st_mode, st.st_uid, dir_st.st_uid,
                                   euid, read_protected_regular())) {
        linux_syscalls::close(fd);
        return Error(EACCES);
      }
    }
  }

  if (st.st_size < static_cast<off_t>(sizeof(Semaphore))) {
    linux_syscalls::close(fd);
    return Error(EINVAL);
  }

  auto sem_or = map_semaphore(fd);
  if (!sem_or.has_value())
    return sem_or;

  Semaphore *sem = sem_or.value();
  if (!sem->is_valid_shared()) {
    linux_syscalls::munmap(sem, sizeof(Semaphore));
    return Error(EINVAL);
  }
  if (int err = active_mappings.add(sem)) {
    linux_syscalls::munmap(sem, sizeof(Semaphore));
    return Error(err);
  }
  return sem;
}

ErrorOr<Semaphore *> Semaphore::open(const char *name, int oflag, mode_t mode,
                                     unsigned int value) {
  auto path_or = shm_common::translate_name<SEM_PREFIX>(name);
  if (!path_or.has_value())
    return Error(path_or.error());

  // open an existing semaphore.
  if (!(oflag & O_CREAT))
    return open_existing(path_or->data(), /*check_sticky_owner=*/false);

  // check semaphore value.
  if (value > SEM_VALUE_MAX)
    return Error(EINVAL);

  // Create and initialize a temporary file first, then publish it atomically
  // via link() so no other process can observe a partially-initialized
  // semaphore through the final path. If link() fails with EEXIST and O_EXCL
  // is not set, fall back to opening the existing semaphore.

  int tmp_collisions = 0;
  int unlink_retries = 0;
  for (;;) {
    auto tmp_or = generate_tmp_path();
    if (!tmp_or.has_value())
      return Error(tmp_or.error());

    auto fd_or = linux_syscalls::open(
        tmp_or->data(), O_RDWR | O_CREAT | O_EXCL | DEFAULT_OFLAGS, mode);
    if (!fd_or.has_value()) {
      if (fd_or.error() == EEXIST && ++tmp_collisions < MAX_OPEN_RETRIES)
        continue;
      return Error(fd_or.error());
    }

    int fd = *fd_or;

    // resizing temporary semaphore backing file.
    auto trunc_or =
        linux_syscalls::ftruncate(fd, static_cast<off_t>(sizeof(Semaphore)));
    if (!trunc_or.has_value()) {
      linux_syscalls::close(fd);
      linux_syscalls::unlink(tmp_or->data());
      return Error(trunc_or.error());
    }

    // map_semaphore closes the fd.
    auto sem_or = map_semaphore(fd);
    if (!sem_or.has_value()) {
      linux_syscalls::unlink(tmp_or->data());
      return Error(sem_or.error());
    }

    Semaphore *sem = sem_or.value();

    // Named semaphores are backed by MAP_SHARED memory and used across
    // processes, so they use shared futex addressing mode.
    new (sem) Semaphore(value, /*shared=*/true);

    if (int err = active_mappings.add(sem)) {
      linux_syscalls::munmap(sem, sizeof(Semaphore));
      linux_syscalls::unlink(tmp_or->data());
      return Error(err);
    }

    // atomically publish the fully initialized semaphore.
    auto link_or = linux_syscalls::link(tmp_or->data(), path_or->data());

    // temp file is no longer needed.
    linux_syscalls::unlink(tmp_or->data());

    if (link_or.has_value())
      return sem;

    // link() failed, clean up the mapping.
    active_mappings.remove(sem);
    linux_syscalls::munmap(sem, sizeof(Semaphore));

    // If the name already exists and O_EXCL was not set, open existing; if a
    // concurrent sem_unlink removed it before open_existing, retry creation.
    if (link_or.error() == EEXIST && !(oflag & O_EXCL)) {
      auto existing_or =
          open_existing(path_or->data(), /*check_sticky_owner=*/true);
      if (existing_or.has_value() || existing_or.error() != ENOENT)
        return existing_or;
      if (++unlink_retries < MAX_OPEN_RETRIES)
        continue;
      return Error(EAGAIN);
    }

    return Error(link_or.error());
  }
}

int Semaphore::close(Semaphore *sem) {
  if (!active_mappings.remove(sem))
    return EINVAL;
  auto result = linux_syscalls::munmap(sem, sizeof(Semaphore));
  if (!result.has_value())
    return result.error();
  return 0;
}

int Semaphore::unlink(const char *name) {
  auto path_or = shm_common::translate_name<SEM_PREFIX>(name);
  if (!path_or.has_value())
    return path_or.error();

  auto result = linux_syscalls::unlink(path_or->data());
  if (!result.has_value())
    return result.error();
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL
