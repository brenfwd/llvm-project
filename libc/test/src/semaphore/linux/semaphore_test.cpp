//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for the internal Linux Semaphore class.
///
//===----------------------------------------------------------------------===//

#include "hdr/errno_macros.h"
#include "hdr/fcntl_macros.h"
#include "hdr/limits_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/sys_stat_macros.h"
#include "hdr/time_macros.h"
#include "hdr/types/mode_t.h"
#include "hdr/types/off_t.h"
#include "hdr/types/size_t.h"
#include "hdr/types/ssize_t.h"
#include "hdr/types/struct_timespec.h"
#include "src/__support/CPP/new.h"
#include "src/__support/CPP/scope.h"
#include "src/__support/CPP/span.h"
#include "src/__support/CPP/string_view.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/close.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/ftruncate.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/getpid.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/mknodat.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/open.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/read.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/unlink.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/write.h"
#include "src/__support/ctype_utils.h"
#include "src/__support/time/clock_gettime.h"
#include "src/semaphore/linux/semaphore.h"
#include "test/UnitTest/Test.h"

using LIBC_NAMESPACE::Semaphore;

static bool append_str(LIBC_NAMESPACE::cpp::span<char> dst, size_t &pos,
                       const char *s) {
  while (*s != '\0') {
    if (pos + 1 >= dst.size())
      return false;
    dst[pos++] = *s++;
  }
  return true;
}

static bool append_u64(LIBC_NAMESPACE::cpp::span<char> dst, size_t &pos,
                       uint64_t v) {
  char digits[24];
  size_t n = 0;
  do {
    digits[n++] =
        LIBC_NAMESPACE::internal::int_to_b36_char(static_cast<int>(v % 10));
    v /= 10;
  } while (v != 0);
  while (n > 0) {
    if (pos + 1 >= dst.size())
      return false;
    dst[pos++] = digits[--n];
  }
  return true;
}

static bool format_unique_name(const char *tag, char *sem_name, size_t sem_cap,
                               char *shm_path, size_t path_cap) {
  uint64_t pid =
      static_cast<uint64_t>(LIBC_NAMESPACE::linux_syscalls::getpid());
  LIBC_NAMESPACE::cpp::span<char> sem_buf(sem_name, sem_cap);
  LIBC_NAMESPACE::cpp::span<char> path_buf(shm_path, path_cap);
  size_t s_pos = 0;
  size_t p_pos = 0;
  if (!append_str(sem_buf, s_pos, "/") || !append_str(sem_buf, s_pos, tag) ||
      !append_str(sem_buf, s_pos, "_") || !append_u64(sem_buf, s_pos, pid))
    return false;
  sem_buf[s_pos] = '\0';

  if (!append_str(path_buf, p_pos, "/dev/shm/sem.") ||
      !append_str(path_buf, p_pos, tag) || !append_str(path_buf, p_pos, "_") ||
      !append_u64(path_buf, p_pos, pid))
    return false;
  path_buf[p_pos] = '\0';
  return true;
}

static bool create_raw_file(const char *path, const void *data, size_t size) {
  LIBC_NAMESPACE::linux_syscalls::unlink(path);
  auto fd_or = LIBC_NAMESPACE::linux_syscalls::open(
      path, O_CREAT | O_EXCL | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
  if (!fd_or.has_value())
    return false;
  int fd = *fd_or;
  size_t written = 0;
  const auto *bytes = static_cast<const char *>(data);
  while (written < size) {
    auto w = LIBC_NAMESPACE::linux_syscalls::write(fd, bytes + written,
                                                   size - written);
    if (!w.has_value() || *w <= 0) {
      LIBC_NAMESPACE::linux_syscalls::close(fd);
      LIBC_NAMESPACE::linux_syscalls::unlink(path);
      return false;
    }
    written += static_cast<size_t>(*w);
  }
  LIBC_NAMESPACE::linux_syscalls::close(fd);
  return true;
}

// Scans /proc/self/maps with an overlap window so long maps files do not
// truncate matches. Returns -1 if /proc/self/maps cannot be opened.
static int count_proc_maps_matches(LIBC_NAMESPACE::cpp::string_view needle) {
  auto fd_or = LIBC_NAMESPACE::linux_syscalls::open("/proc/self/maps",
                                                    O_RDONLY | O_CLOEXEC, 0);
  if (!fd_or.has_value())
    return -1;
  int fd = *fd_or;
  constexpr size_t CHUNK = 4096;
  char buf[CHUNK + 256];
  size_t carry = 0;
  int hits = 0;
  for (;;) {
    auto r = LIBC_NAMESPACE::linux_syscalls::read(fd, buf + carry, CHUNK);
    if (!r.has_value() || *r <= 0)
      break;
    size_t total = carry + static_cast<size_t>(*r);
    size_t pos = 0;
    while (needle.size() > 0 && pos + needle.size() <= total) {
      bool match = true;
      for (size_t j = 0; j < needle.size(); ++j) {
        if (buf[pos + j] != needle[j]) {
          match = false;
          break;
        }
      }
      if (match) {
        ++hits;
        pos += needle.size();
      } else {
        ++pos;
      }
    }
    size_t keep = needle.size() > 1 ? needle.size() - 1 : 0;
    if (keep > total)
      keep = total;
    if (keep > total - pos)
      keep = total - pos;
    if (keep > 256)
      keep = 256;
    for (size_t i = 0; i < keep; ++i)
      buf[i] = buf[total - keep + i];
    carry = keep;
  }
  LIBC_NAMESPACE::linux_syscalls::close(fd);
  return hits;
}

TEST(LlvmLibcSemaphoreTest, InitAndGetValue) {
  Semaphore sem(3, /*is_shared=*/false);
  ASSERT_TRUE(sem.is_valid());
  ASSERT_EQ(sem.getvalue(), 3);
}

TEST(LlvmLibcSemaphoreTest, Destroy) {
  Semaphore sem(5, /*is_shared=*/false);
  ASSERT_TRUE(sem.is_valid());
  sem.destroy();
  ASSERT_FALSE(sem.is_valid());
}

TEST(LlvmLibcSemaphoreTest, TryWait) {
  Semaphore sem(2, /*is_shared=*/false);

  // two successful non-blocking decrements.
  ASSERT_EQ(sem.trywait(), 0);
  ASSERT_EQ(sem.trywait(), 0);
  ASSERT_EQ(sem.getvalue(), 0);

  // value is now zero, trywait must fail with EAGAIN.
  ASSERT_EQ(sem.trywait(), EAGAIN);
  ASSERT_EQ(sem.getvalue(), 0);
}

TEST(LlvmLibcSemaphoreTest, Post) {
  Semaphore sem(0, /*is_shared=*/false);
  ASSERT_EQ(sem.getvalue(), 0);

  ASSERT_EQ(sem.post(), 0);
  ASSERT_EQ(sem.getvalue(), 1);

  // the posted value can be consumed by trywait.
  ASSERT_EQ(sem.trywait(), 0);
  ASSERT_EQ(sem.getvalue(), 0);
}

TEST(LlvmLibcSemaphoreTest, WaitNonBlocking) {
  Semaphore sem(2, /*is_shared=*/false);

  // value is positive: wait() should decrement without blocking.
  ASSERT_EQ(sem.wait(), 0);
  ASSERT_EQ(sem.getvalue(), 1);
  ASSERT_EQ(sem.wait(), 0);
  ASSERT_EQ(sem.getvalue(), 0);
}

TEST(LlvmLibcSemaphoreTest, TimedWaitNonBlocking) {
  Semaphore sem(2, /*is_shared=*/false);
  timespec ts{};
  LIBC_NAMESPACE::internal::clock_gettime(CLOCK_REALTIME, &ts);
  ts.tv_sec += 60;

  // value is positive: timedwait should decrement without consulting the
  // clock.
  ASSERT_EQ(sem.timedwait(&ts), 0);
  ASSERT_EQ(sem.getvalue(), 1);
}

TEST(LlvmLibcSemaphoreTest, TimedWaitNullTime) {
  // When the semaphore can be locked immediately, abstime must not be
  // dereferenced.
  Semaphore sem(1, /*is_shared=*/false);
  ASSERT_EQ(sem.timedwait(nullptr), 0);
  ASSERT_EQ(sem.getvalue(), 0);

  Semaphore sem2(1, /*is_shared=*/false);
  ASSERT_EQ(sem2.clockwait(CLOCK_MONOTONIC, nullptr), 0);
  ASSERT_EQ(sem2.getvalue(), 0);
}

TEST(LlvmLibcSemaphoreTest, PostOverflow) {
  // The value exceeds maximum, post() must fail with EOVERFLOW
  Semaphore sem(SEM_VALUE_MAX, /*is_shared=*/false);
  ASSERT_EQ(sem.post(), EOVERFLOW);
  ASSERT_EQ(sem.getvalue(), SEM_VALUE_MAX);
}

TEST(LlvmLibcSemaphoreTest, TimedWaitTimeout) {
  Semaphore sem(0, /*is_shared=*/false);
  timespec ts{};
  LIBC_NAMESPACE::internal::clock_gettime(CLOCK_REALTIME, &ts);
  // a few milliseconds in the future.
  ts.tv_nsec += 10'000'000;
  if (ts.tv_nsec >= 1'000'000'000) {
    ts.tv_sec += 1;
    ts.tv_nsec -= 1'000'000'000;
  }

  // value is zero and no post() arrives: must time out.
  ASSERT_EQ(sem.timedwait(&ts), ETIMEDOUT);
}

TEST(LlvmLibcSemaphoreTest, TimedWaitBeforeEpoch) {
  Semaphore sem(0, /*is_shared=*/false);
  // tv_sec < 0 is treated as an already expired deadline.
  timespec ts{};
  ts.tv_sec = -1;
  ts.tv_nsec = 0;
  ASSERT_EQ(sem.timedwait(&ts), ETIMEDOUT);
}

TEST(LlvmLibcSemaphoreTest, TimedWaitInvalidTimespec) {
  Semaphore sem(0, /*is_shared=*/false);
  // tv_nsec out of [0, 1e9) is malformed.
  timespec ts{};
  ts.tv_sec = 1;
  ts.tv_nsec = 1'000'000'001;
  ASSERT_EQ(sem.timedwait(&ts), EINVAL);
}

TEST(LlvmLibcSemaphoreTest, ClockWaitMonotonicTimeout) {
  Semaphore sem(0, /*is_shared=*/false);
  timespec ts{};
  LIBC_NAMESPACE::internal::clock_gettime(CLOCK_MONOTONIC, &ts);
  ts.tv_nsec += 10'000'000;
  if (ts.tv_nsec >= 1'000'000'000) {
    ts.tv_sec += 1;
    ts.tv_nsec -= 1'000'000'000;
  }

  ASSERT_EQ(sem.clockwait(CLOCK_MONOTONIC, &ts), ETIMEDOUT);
}

TEST(LlvmLibcSemaphoreTest, ClockWaitUnsupportedClock) {
  Semaphore sem(0, /*is_shared=*/false);
  timespec ts{};
  ts.tv_sec = 1;
  ts.tv_nsec = 0;
  // any clock other than CLOCK_MONOTONIC / CLOCK_REALTIME is rejected.
  ASSERT_EQ(sem.clockwait(static_cast<clockid_t>(99), &ts), EINVAL);
}

// Named semaphore tests.

TEST(LlvmLibcSemaphoreTest, NamedOpenCloseUnlink) {
  const char *name = "/llvmlibc_test_sem";

  // clean up any leftover from previous test runs.
  Semaphore::unlink(name);

  // create a new named semaphore.
  auto result = Semaphore::open(name, O_CREAT | O_EXCL, 0644, 7);
  ASSERT_TRUE(result.has_value());

  Semaphore *sem = result.value();
  ASSERT_TRUE(sem->is_valid());
  ASSERT_EQ(sem->getvalue(), 7);

  // close and unlink.
  ASSERT_EQ(Semaphore::close(sem), 0);
  ASSERT_EQ(Semaphore::unlink(name), 0);
}

TEST(LlvmLibcSemaphoreTest, NamedOpenExisting) {
  const char *name = "/llvmlibc_test_sem_exist";

  Semaphore::unlink(name);

  // create a named semaphore.
  auto r1 = Semaphore::open(name, O_CREAT | O_EXCL, 0644, 10);
  ASSERT_TRUE(r1.has_value());

  Semaphore *sem1 = r1.value();
  ASSERT_EQ(sem1->getvalue(), 10);

  // open the same semaphore again without O_EXCL.
  auto r2 = Semaphore::open(name, O_CREAT, 0644, 99);
  ASSERT_TRUE(r2.has_value());

  Semaphore *sem2 = r2.value();
  ASSERT_EQ(sem2->getvalue(), 10);

  ASSERT_EQ(Semaphore::close(sem2), 0);
  ASSERT_EQ(Semaphore::close(sem1), 0);
  ASSERT_EQ(Semaphore::unlink(name), 0);
}

TEST(LlvmLibcSemaphoreTest, NamedOpenExclFails) {
  const char *name = "/llvmlibc_test_sem_excl";

  Semaphore::unlink(name);

  // create a named semaphore.
  auto r1 = Semaphore::open(name, O_CREAT | O_EXCL, 0644, 1);
  ASSERT_TRUE(r1.has_value());

  // trying O_CREAT | O_EXCL again should fail with EEXIST.
  auto r2 = Semaphore::open(name, O_CREAT | O_EXCL, 0644, 1);
  ASSERT_FALSE(r2.has_value());
  ASSERT_EQ(r2.error(), EEXIST);

  ASSERT_EQ(Semaphore::close(r1.value()), 0);
  ASSERT_EQ(Semaphore::unlink(name), 0);
}

TEST(LlvmLibcSemaphoreTest, NamedOpenNonExistent) {
  // opening a non-existent semaphore without O_CREAT should fail.
  auto result = Semaphore::open("/llvmlibc_nonexistent", 0, 0, 0);
  ASSERT_FALSE(result.has_value());
  ASSERT_EQ(result.error(), ENOENT);
}

TEST(LlvmLibcSemaphoreTest, NamedOpenInvalidName) {
  // empty name.
  auto r1 = Semaphore::open("", O_CREAT, 0644, 0);
  ASSERT_FALSE(r1.has_value());
  ASSERT_EQ(r1.error(), EINVAL);

  // name with embedded slash.
  auto r2 = Semaphore::open("/has/slash", O_CREAT, 0644, 0);
  ASSERT_FALSE(r2.has_value());
  ASSERT_EQ(r2.error(), EINVAL);

  // just a slash.
  auto r3 = Semaphore::open("/", O_CREAT, 0644, 0);
  ASSERT_FALSE(r3.has_value());
  ASSERT_EQ(r3.error(), EINVAL);
}

TEST(LlvmLibcSemaphoreTest, IsValidShared) {
  Semaphore priv(1, /*shared=*/false);
  ASSERT_TRUE(priv.is_valid());
  ASSERT_FALSE(priv.is_valid_shared());

  Semaphore shared(2, /*shared=*/true);
  ASSERT_TRUE(shared.is_valid());
  ASSERT_TRUE(shared.is_valid_shared());

  shared.destroy();
  ASSERT_FALSE(shared.is_valid());
  ASSERT_FALSE(shared.is_valid_shared());
}

TEST(LlvmLibcSemaphoreTest, ParseProtectedRegular) {
  using LIBC_NAMESPACE::internal::parse_protected_regular;
  ASSERT_EQ(parse_protected_regular(nullptr, 0), 2);
  ASSERT_EQ(parse_protected_regular("", 0), 2);
  ASSERT_EQ(parse_protected_regular("0", 1), 0);
  ASSERT_EQ(parse_protected_regular("0\n", 2), 0);
  ASSERT_EQ(parse_protected_regular("1", 1), 1);
  ASSERT_EQ(parse_protected_regular("1\n", 2), 1);
  ASSERT_EQ(parse_protected_regular("2", 1), 2);
  ASSERT_EQ(parse_protected_regular("2\n", 2), 2);
  ASSERT_EQ(parse_protected_regular("3\n", 2), 2);
  ASSERT_EQ(parse_protected_regular("01\n", 3), 2);
  ASSERT_EQ(parse_protected_regular("x\n", 2), 2);
  ASSERT_EQ(parse_protected_regular("\n", 1), 2);
}

TEST(LlvmLibcSemaphoreTest, MayOpenInStickyDir) {
  using LIBC_NAMESPACE::internal::may_open_in_sticky_dir;
  constexpr mode_t NON_STICKY_WORLD = 00777;
  constexpr mode_t STICKY_WORLD = S_ISVTX | 00777;
  constexpr mode_t STICKY_GROUP = S_ISVTX | 00770;
  constexpr mode_t STICKY_OWNER_ONLY = S_ISVTX | 00755;

  // Non-sticky directories are always allowed.
  ASSERT_TRUE(may_open_in_sticky_dir(NON_STICKY_WORLD, 2000, 0, 1000, 2));

  // protected_regular == 0 disables the restriction.
  ASSERT_TRUE(may_open_in_sticky_dir(STICKY_WORLD, 2000, 0, 1000, 0));

  // protected_regular == 1 blocks only world-writable sticky directories when
  // the file is owned by neither the directory owner nor the caller UID.
  ASSERT_FALSE(may_open_in_sticky_dir(STICKY_WORLD, 2000, 0, 1000, 1));
  ASSERT_TRUE(may_open_in_sticky_dir(STICKY_WORLD, 0, 0, 1000, 1));
  ASSERT_TRUE(may_open_in_sticky_dir(STICKY_WORLD, 1000, 0, 1000, 1));
  ASSERT_TRUE(may_open_in_sticky_dir(STICKY_GROUP, 2000, 0, 1000, 1));

  // protected_regular == 2 also blocks group-writable sticky directories.
  ASSERT_FALSE(may_open_in_sticky_dir(STICKY_WORLD, 2000, 0, 1000, 2));
  ASSERT_FALSE(may_open_in_sticky_dir(STICKY_GROUP, 2000, 0, 1000, 2));
  ASSERT_TRUE(may_open_in_sticky_dir(STICKY_GROUP, 0, 0, 1000, 2));
  ASSERT_TRUE(may_open_in_sticky_dir(STICKY_GROUP, 1000, 0, 1000, 2));

  // Sticky directory writable only by its owner is always allowed.
  ASSERT_TRUE(may_open_in_sticky_dir(STICKY_OWNER_ONLY, 2000, 0, 1000, 2));
}

TEST(LlvmLibcSemaphoreTest, NamedOpenRejectsEmptyAndShortFile) {
  char name[128];
  char path[160];
  ASSERT_TRUE(format_unique_name("llvmlibc_sem_short", name, sizeof(name), path,
                                 sizeof(path)));
  LIBC_NAMESPACE::cpp::scope_exit cleanup_path(
      [&] { LIBC_NAMESPACE::linux_syscalls::unlink(path); });

  ASSERT_TRUE(create_raw_file(path, nullptr, 0));
  auto r0 = Semaphore::open(name, 0, 0, 0);
  ASSERT_FALSE(r0.has_value());
  ASSERT_EQ(r0.error(), EINVAL);
  auto r1 = Semaphore::open(name, O_CREAT, 0600, 1);
  ASSERT_FALSE(r1.has_value());
  ASSERT_EQ(r1.error(), EINVAL);

  char short_buf[sizeof(Semaphore) - 1]{};
  ASSERT_TRUE(create_raw_file(path, short_buf, sizeof(short_buf)));
  auto r2 = Semaphore::open(name, 0, 0, 0);
  ASSERT_FALSE(r2.has_value());
  ASSERT_EQ(r2.error(), EINVAL);
  auto r3 = Semaphore::open(name, O_CREAT, 0600, 1);
  ASSERT_FALSE(r3.has_value());
  ASSERT_EQ(r3.error(), EINVAL);

  ASSERT_EQ(Semaphore::unlink(name), 0);
}

TEST(LlvmLibcSemaphoreTest, NamedOpenRejectsInvalidAndPrivateHeaders) {
  char name[128];
  char path[160];
  ASSERT_TRUE(format_unique_name("llvmlibc_sem_hdr", name, sizeof(name), path,
                                 sizeof(path)));
  LIBC_NAMESPACE::cpp::scope_exit cleanup_path(
      [&] { LIBC_NAMESPACE::linux_syscalls::unlink(path); });

  Semaphore invalid_hdr(1, /*shared=*/true);
  invalid_hdr.destroy();
  ASSERT_TRUE(create_raw_file(path, &invalid_hdr, sizeof(invalid_hdr)));
  auto r0 = Semaphore::open(name, 0, 0, 0);
  ASSERT_FALSE(r0.has_value());
  ASSERT_EQ(r0.error(), EINVAL);
  auto r1 = Semaphore::open(name, O_CREAT, 0600, 1);
  ASSERT_FALSE(r1.has_value());
  ASSERT_EQ(r1.error(), EINVAL);

  Semaphore private_hdr(1, /*shared=*/false);
  ASSERT_TRUE(create_raw_file(path, &private_hdr, sizeof(private_hdr)));
  auto r2 = Semaphore::open(name, 0, 0, 0);
  ASSERT_FALSE(r2.has_value());
  ASSERT_EQ(r2.error(), EINVAL);
  auto r3 = Semaphore::open(name, O_CREAT, 0600, 1);
  ASSERT_FALSE(r3.has_value());
  ASSERT_EQ(r3.error(), EINVAL);

  int maps_count = count_proc_maps_matches(path);
  if (maps_count >= 0)
    ASSERT_EQ(maps_count, 0);

  ASSERT_EQ(Semaphore::unlink(name), 0);
}

TEST(LlvmLibcSemaphoreTest, NamedOpenRejectsFifo) {
  char name[128];
  char path[160];
  ASSERT_TRUE(format_unique_name("llvmlibc_sem_fifo", name, sizeof(name), path,
                                 sizeof(path)));
  LIBC_NAMESPACE::linux_syscalls::unlink(path);
  LIBC_NAMESPACE::cpp::scope_exit cleanup_path(
      [&] { LIBC_NAMESPACE::linux_syscalls::unlink(path); });

  auto mk = LIBC_NAMESPACE::linux_syscalls::mknodat(
      AT_FDCWD, path, static_cast<mode_t>(S_IFIFO | 0600), 0);
  ASSERT_TRUE(mk.has_value());

  auto r0 = Semaphore::open(name, 0, 0, 0);
  ASSERT_FALSE(r0.has_value());
  ASSERT_EQ(r0.error(), EINVAL);

  auto r1 = Semaphore::open(name, O_CREAT, 0600, 1);
  ASSERT_FALSE(r1.has_value());
  ASSERT_EQ(r1.error(), EINVAL);

  ASSERT_EQ(Semaphore::unlink(name), 0);
}

TEST(LlvmLibcSemaphoreTest, NamedOpenAcceptsOversizedValidSharedFile) {
  char name[128];
  char path[160];
  ASSERT_TRUE(format_unique_name("llvmlibc_sem_big", name, sizeof(name), path,
                                 sizeof(path)));
  LIBC_NAMESPACE::cpp::scope_exit cleanup_path(
      [&] { LIBC_NAMESPACE::linux_syscalls::unlink(path); });

  alignas(Semaphore) char big_buf[sizeof(Semaphore) + 8]{};
  new (big_buf) Semaphore(5, /*shared=*/true);
  ASSERT_TRUE(create_raw_file(path, big_buf, sizeof(big_buf)));

  auto r = Semaphore::open(name, 0, 0, 0);
  ASSERT_TRUE(r.has_value());
  Semaphore *sem = r.value();
  LIBC_NAMESPACE::cpp::scope_exit cleanup_sem([&] {
    if (sem != nullptr)
      Semaphore::close(sem);
  });

  ASSERT_TRUE(sem->is_valid_shared());
  ASSERT_EQ(sem->getvalue(), 5);
  Semaphore *to_close = sem;
  sem = nullptr;
  ASSERT_EQ(Semaphore::close(to_close), 0);
  ASSERT_EQ(Semaphore::unlink(name), 0);
}

TEST(LlvmLibcSemaphoreTest, NamedCloseRejectsUntrackedPointers) {
  ASSERT_EQ(Semaphore::close(nullptr), EINVAL);

  Semaphore unnamed(1, /*shared=*/true);
  ASSERT_EQ(Semaphore::close(&unnamed), EINVAL);
  ASSERT_TRUE(unnamed.is_valid_shared());
  ASSERT_EQ(unnamed.getvalue(), 1);

  auto *unmapped = reinterpret_cast<Semaphore *>(uintptr_t{0x1000});
  ASSERT_EQ(Semaphore::close(unmapped), EINVAL);
}

TEST(LlvmLibcSemaphoreTest, NamedCloseUnmapsAfterHeaderClearedOrTruncated) {
  char name[128];
  char path[160];
  ASSERT_TRUE(format_unique_name("llvmlibc_sem_clear", name, sizeof(name), path,
                                 sizeof(path)));
  Semaphore::unlink(name);
  LIBC_NAMESPACE::cpp::scope_exit cleanup_path(
      [&] { LIBC_NAMESPACE::linux_syscalls::unlink(path); });

  auto r1 = Semaphore::open(name, O_CREAT | O_EXCL, 0600, 3);
  ASSERT_TRUE(r1.has_value());
  Semaphore *sem1 = r1.value();
  LIBC_NAMESPACE::cpp::scope_exit cleanup_sem1([&] {
    if (sem1 != nullptr)
      Semaphore::close(sem1);
  });

  sem1->destroy();
  ASSERT_FALSE(sem1->is_valid());
  Semaphore *closed1 = sem1;
  sem1 = nullptr;
  ASSERT_EQ(Semaphore::close(closed1), 0);
  ASSERT_EQ(Semaphore::close(closed1), EINVAL);
  int after_clear = count_proc_maps_matches(path);
  if (after_clear >= 0)
    ASSERT_EQ(after_clear, 0);
  ASSERT_EQ(Semaphore::unlink(name), 0);

  auto r2 = Semaphore::open(name, O_CREAT | O_EXCL, 0600, 4);
  ASSERT_TRUE(r2.has_value());
  Semaphore *sem2 = r2.value();
  LIBC_NAMESPACE::cpp::scope_exit cleanup_sem2([&] {
    if (sem2 != nullptr)
      Semaphore::close(sem2);
  });

  auto fd_or = LIBC_NAMESPACE::linux_syscalls::open(
      path, O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0);
  ASSERT_TRUE(fd_or.has_value());
  int fd = *fd_or;
  LIBC_NAMESPACE::cpp::scope_exit cleanup_fd([&] {
    if (fd >= 0)
      LIBC_NAMESPACE::linux_syscalls::close(fd);
  });

  ASSERT_TRUE(LIBC_NAMESPACE::linux_syscalls::ftruncate(fd, 0).has_value());
  LIBC_NAMESPACE::linux_syscalls::close(fd);
  fd = -1;

  Semaphore *closed2 = sem2;
  sem2 = nullptr;
  ASSERT_EQ(Semaphore::close(closed2), 0);
  int after_trunc = count_proc_maps_matches(path);
  if (after_trunc >= 0)
    ASSERT_EQ(after_trunc, 0);
  ASSERT_EQ(Semaphore::unlink(name), 0);
}

TEST(LlvmLibcSemaphoreTest, NamedOpenCloseExtraChunkRegistry) {
  char name[128];
  char path[160];
  ASSERT_TRUE(format_unique_name("llvmlibc_sem_many", name, sizeof(name), path,
                                 sizeof(path)));
  Semaphore::unlink(name);
  LIBC_NAMESPACE::cpp::scope_exit cleanup_path(
      [&] { LIBC_NAMESPACE::linux_syscalls::unlink(path); });

  constexpr size_t COUNT = 80; // Exceeds MappingRegistry inline capacity (64).
  Semaphore *handles[COUNT]{};
  LIBC_NAMESPACE::cpp::scope_exit cleanup_handles([&] {
    for (Semaphore *&h : handles) {
      if (h != nullptr)
        Semaphore::close(h);
    }
  });

  auto first = Semaphore::open(name, O_CREAT | O_EXCL, 0600, 1);
  ASSERT_TRUE(first.has_value());
  handles[0] = first.value();

  for (size_t i = 1; i < COUNT; ++i) {
    auto r = Semaphore::open(name, 0, 0, 0);
    ASSERT_TRUE(r.has_value());
    handles[i] = r.value();
  }

  Semaphore *last_handle = handles[COUNT - 1];
  for (size_t i = 0; i < COUNT; ++i) {
    Semaphore *h = handles[i];
    handles[i] = nullptr;
    ASSERT_EQ(Semaphore::close(h), 0);
  }
  ASSERT_EQ(Semaphore::close(last_handle), EINVAL);

  int maps_count = count_proc_maps_matches(path);
  if (maps_count >= 0)
    ASSERT_EQ(maps_count, 0);

  // Verify the registry remains reusable after extra chunk reclamation.
  auto again = Semaphore::open(name, 0, 0, 0);
  ASSERT_TRUE(again.has_value());
  Semaphore *sem_again = again.value();
  LIBC_NAMESPACE::cpp::scope_exit cleanup_again([&] {
    if (sem_again != nullptr)
      Semaphore::close(sem_again);
  });
  Semaphore *closed_again = sem_again;
  sem_again = nullptr;
  ASSERT_EQ(Semaphore::close(closed_again), 0);
  ASSERT_EQ(Semaphore::unlink(name), 0);
}
