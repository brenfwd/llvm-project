//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for Linux auxv::Vector.
///
//===----------------------------------------------------------------------===//

#include "hdr/sys_auxv_macros.h"
#include "src/__support/CPP/atomic.h"
#include "src/__support/CPP/optional.h"
#include "src/__support/CPP/scope.h"
#include "src/__support/OSUtil/linux/auxv.h"
#include "src/__support/macros/config.h"
#include "src/__support/threads/sleep.h"
#include "test/UnitTest/Test.h"

#if defined(LIBC_AUXV_TEST_HAS_PTHREAD) && !defined(LIBC_TEST_UNDER_EMULATOR)
#ifdef LIBC_FULL_BUILD
#include "hdr/types/pthread_t.h"
#include "src/pthread/pthread_create.h"
#include "src/pthread/pthread_join.h"
#else
#include <pthread.h>
#endif

namespace {

constexpr int NUM_WORKERS = 4;

struct BarrierState {
  LIBC_NAMESPACE::cpp::Atomic<int> ready{0};
  LIBC_NAMESPACE::cpp::Atomic<int> go{0};
};

struct WorkerArg {
  BarrierState *barrier = nullptr;
  unsigned long page_size = 0;
};

} // namespace

static void *concurrent_auxv_worker(void *raw_arg) {
  auto *arg = static_cast<WorkerArg *>(raw_arg);
  arg->barrier->ready.fetch_add(1, LIBC_NAMESPACE::cpp::MemoryOrder::ACQ_REL);
  while (arg->barrier->go.load(LIBC_NAMESPACE::cpp::MemoryOrder::ACQUIRE) == 0)
    LIBC_NAMESPACE::sleep_briefly();

  LIBC_NAMESPACE::cpp::optional<unsigned long> val =
      LIBC_NAMESPACE::auxv::get(AT_PAGESZ);
  if (val.has_value())
    arg->page_size = *val;
  return nullptr;
}

// Run concurrent first-use lookups first so overlay builds exercise
// fallback_initialize_unsync() racing against get_entries().
TEST(LlvmLibcOSUtilAuxvTest, ConcurrentFirstLookup) {
  BarrierState barrier{};
  WorkerArg args[NUM_WORKERS]{};
  pthread_t threads[NUM_WORKERS]{};
  int started = 0;

  LIBC_NAMESPACE::cpp::scope_exit join_all([&] {
    barrier.go.store(1, LIBC_NAMESPACE::cpp::MemoryOrder::RELEASE);
    for (int i = 0; i < started; ++i) {
#ifdef LIBC_FULL_BUILD
      LIBC_NAMESPACE::pthread_join(threads[i], nullptr);
#else
      ::pthread_join(threads[i], nullptr);
#endif
    }
  });

  for (int i = 0; i < NUM_WORKERS; ++i) {
    args[i].barrier = &barrier;
#ifdef LIBC_FULL_BUILD
    ASSERT_EQ(LIBC_NAMESPACE::pthread_create(&threads[i], nullptr,
                                             &concurrent_auxv_worker, &args[i]),
              0);
#else
    ASSERT_EQ(::pthread_create(&threads[i], nullptr, &concurrent_auxv_worker,
                               &args[i]),
              0);
#endif
    ++started;
  }

  while (barrier.ready.load(LIBC_NAMESPACE::cpp::MemoryOrder::ACQUIRE) <
         NUM_WORKERS)
    LIBC_NAMESPACE::sleep_briefly();

  barrier.go.store(1, LIBC_NAMESPACE::cpp::MemoryOrder::RELEASE);
  LIBC_NAMESPACE::cpp::optional<unsigned long> main_page_size =
      LIBC_NAMESPACE::auxv::get(AT_PAGESZ);

  join_all.release();
  for (int i = 0; i < NUM_WORKERS; ++i) {
#ifdef LIBC_FULL_BUILD
    ASSERT_EQ(LIBC_NAMESPACE::pthread_join(threads[i], nullptr), 0);
#else
    ASSERT_EQ(::pthread_join(threads[i], nullptr), 0);
#endif
  }

  ASSERT_TRUE(main_page_size.has_value());
  EXPECT_GT(*main_page_size, 0UL);
  for (int i = 0; i < NUM_WORKERS; ++i)
    EXPECT_EQ(args[i].page_size, *main_page_size);
}
#endif

TEST(LlvmLibcOSUtilAuxvTest, FallbackAndOverride) {
  LIBC_NAMESPACE::cpp::optional<unsigned long> page_size =
      LIBC_NAMESPACE::auxv::get(AT_PAGESZ);
  ASSERT_TRUE(page_size.has_value());
  EXPECT_GT(*page_size, 0UL);

  const LIBC_NAMESPACE::auxv::Entry *saved_entries =
      &*LIBC_NAMESPACE::auxv::Vector::begin();
  ASSERT_NE(saved_entries->type, static_cast<unsigned long>(AT_NULL));

  static constexpr LIBC_NAMESPACE::auxv::Entry CUSTOM_AUXV[] = {
      {AT_PAGESZ, 65536UL},
      {AT_HWCAP, 0x1234UL},
      {AT_NULL, 0UL},
  };
  LIBC_NAMESPACE::auxv::Vector::initialize_unsafe(CUSTOM_AUXV);
  LIBC_NAMESPACE::cpp::scope_exit restore_auxv(
      [&] { LIBC_NAMESPACE::auxv::Vector::initialize_unsafe(saved_entries); });

  EXPECT_EQ(LIBC_NAMESPACE::auxv::get(AT_PAGESZ).value_or(0UL), 65536UL);
  EXPECT_EQ(LIBC_NAMESPACE::auxv::get(AT_HWCAP).value_or(0UL), 0x1234UL);
  EXPECT_FALSE(LIBC_NAMESPACE::auxv::get(AT_BASE).has_value());

  restore_auxv.release();
  LIBC_NAMESPACE::auxv::Vector::initialize_unsafe(saved_entries);
  EXPECT_EQ(LIBC_NAMESPACE::auxv::get(AT_PAGESZ).value_or(0UL), *page_size);
}
