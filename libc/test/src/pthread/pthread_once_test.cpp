//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit test for pthread_once under spurious futex wakeups.
///
//===----------------------------------------------------------------------===//

#include "hdr/pthread_macros.h"
#include "hdr/types/pthread_t.h"
#include "src/__support/CPP/atomic.h"
#include "src/__support/CPP/scope.h"
#include "src/__support/threads/futex_utils.h"
#include "src/pthread/pthread_create.h"
#include "src/pthread/pthread_join.h"
#include "src/pthread/pthread_once.h"
#include "src/sched/sched_yield.h"
#include "test/UnitTest/Test.h"

static pthread_once_t once_flag = PTHREAD_ONCE_INIT;
static LIBC_NAMESPACE::cpp::Atomic<int> init_entered(0);
static LIBC_NAMESPACE::Futex init_gate(0);
static LIBC_NAMESPACE::cpp::Atomic<int> waiter_done(0);
static int init_done = 0;
static int waiter_saw_init_done = 0;
static int fastpath_saw_init_done = 0;

static void init_fn() {
  init_entered.store(1, LIBC_NAMESPACE::cpp::MemoryOrder::RELEASE);
  while (init_gate.load(LIBC_NAMESPACE::cpp::MemoryOrder::ACQUIRE) == 0)
    init_gate.wait(0);
  ++init_done;
}

static void *init_runner(void *) {
  LIBC_NAMESPACE::pthread_once(&once_flag, init_fn);
  return nullptr;
}

static void *waiter_runner(void *) {
  LIBC_NAMESPACE::pthread_once(&once_flag, init_fn);
  waiter_saw_init_done = init_done;
  waiter_done.store(1, LIBC_NAMESPACE::cpp::MemoryOrder::RELEASE);
  return nullptr;
}

static void *fastpath_runner(void *) {
  LIBC_NAMESPACE::pthread_once(&once_flag, init_fn);
  fastpath_saw_init_done = init_done;
  return nullptr;
}

TEST(LlvmLibcPThreadOnceTest, SpuriousFutexWakeWaitsForInitCompletion) {
  once_flag = PTHREAD_ONCE_INIT;
  init_entered.store(0, LIBC_NAMESPACE::cpp::MemoryOrder::RELAXED);
  init_gate.store(0, LIBC_NAMESPACE::cpp::MemoryOrder::RELAXED);
  waiter_done.store(0, LIBC_NAMESPACE::cpp::MemoryOrder::RELAXED);
  init_done = 0;
  waiter_saw_init_done = 0;
  fastpath_saw_init_done = 0;

  auto unblock_init = [&] {
    init_gate.store(1, LIBC_NAMESPACE::cpp::MemoryOrder::RELEASE);
    init_gate.notify_all();
  };

  pthread_t t1, t2, t3;
  ASSERT_EQ(LIBC_NAMESPACE::pthread_create(&t1, nullptr, init_runner, nullptr),
            0);
  LIBC_NAMESPACE::cpp::scope_exit join_t1([&] {
    unblock_init();
    LIBC_NAMESPACE::pthread_join(t1, nullptr);
  });
  while (init_entered.load(LIBC_NAMESPACE::cpp::MemoryOrder::ACQUIRE) == 0)
    LIBC_NAMESPACE::sched_yield();

  ASSERT_EQ(
      LIBC_NAMESPACE::pthread_create(&t2, nullptr, waiter_runner, nullptr), 0);
  LIBC_NAMESPACE::cpp::scope_exit join_t2(
      [&] { LIBC_NAMESPACE::pthread_join(t2, nullptr); });
  LIBC_NAMESPACE::cpp::scope_exit open_gate(unblock_init);
  auto *once_futex = reinterpret_cast<LIBC_NAMESPACE::Futex *>(&once_flag);
  // Wait until t2 sleeps in FUTEX_WAIT and issue a first spurious wake, then
  // wait until t2 either exits prematurely or re-blocks for a second wake.
  while (once_futex->notify_all().value() < 1)
    LIBC_NAMESPACE::sched_yield();
  while (waiter_done.load(LIBC_NAMESPACE::cpp::MemoryOrder::ACQUIRE) == 0 &&
         once_futex->notify_all().value() < 1)
    LIBC_NAMESPACE::sched_yield();

  int premature_done =
      waiter_done.load(LIBC_NAMESPACE::cpp::MemoryOrder::ACQUIRE);
  unblock_init();
  open_gate.release();
  join_t2.release();
  join_t1.release();

  EXPECT_EQ(LIBC_NAMESPACE::pthread_join(t1, nullptr), 0);
  EXPECT_EQ(LIBC_NAMESPACE::pthread_join(t2, nullptr), 0);
  EXPECT_EQ(premature_done, 0);
  EXPECT_EQ(waiter_saw_init_done, 1);

  ASSERT_EQ(
      LIBC_NAMESPACE::pthread_create(&t3, nullptr, fastpath_runner, nullptr),
      0);
  EXPECT_EQ(LIBC_NAMESPACE::pthread_join(t3, nullptr), 0);
  EXPECT_EQ(fastpath_saw_init_done, 1);
  ASSERT_EQ(LIBC_NAMESPACE::pthread_once(&once_flag, init_fn), 0);
  EXPECT_EQ(init_done, 1);
}
