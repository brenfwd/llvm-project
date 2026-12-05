//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for system.
///
//===----------------------------------------------------------------------===//

#include "hdr/sys_wait_macros.h"
#include "src/stdlib/system.h"
#include "test/UnitTest/ErrnoCheckingTest.h"
#include "test/UnitTest/Test.h"

#ifdef LIBC_COPT_SYSTEM_TEST_CONCURRENT
#include "hdr/errno_macros.h"
#include "hdr/signal_macros.h"
#include "hdr/types/pthread_t.h"
#include "hdr/types/ssize_t.h"
#include "hdr/types/struct_sigaction.h"
#include "src/__support/CPP/atomic.h"
#include "src/__support/CPP/scope.h"
#include "src/__support/CPP/stringstream.h"
#include "src/__support/libc_errno.h"
#include "src/pthread/pthread_create.h"
#include "src/pthread/pthread_join.h"
#include "src/signal/raise.h"
#include "src/signal/sigaction.h"
#include "src/unistd/close.h"
#include "src/unistd/pipe.h"
#include "src/unistd/read.h"
#include "src/unistd/write.h"
#include "test/UnitTest/ErrnoSetterMatcher.h"
#endif // LIBC_COPT_SYSTEM_TEST_CONCURRENT

using LlvmLibcSystemTest = LIBC_NAMESPACE::testing::ErrnoCheckingTest;

TEST_F(LlvmLibcSystemTest, NullCommand) {
  int status = LIBC_NAMESPACE::system(nullptr);
  EXPECT_NE(status, 0);
}

TEST_F(LlvmLibcSystemTest, ValidCommandExitZero) {
  int status = LIBC_NAMESPACE::system("exit 0");
  EXPECT_TRUE(WIFEXITED(status));
  EXPECT_EQ(WEXITSTATUS(status), 0);
}

TEST_F(LlvmLibcSystemTest, ValidCommandExitNonZero) {
  int status = LIBC_NAMESPACE::system("exit 42");
  EXPECT_TRUE(WIFEXITED(status));
  EXPECT_EQ(WEXITSTATUS(status), 42);
}

TEST_F(LlvmLibcSystemTest, EmptyCommand) {
  int status = LIBC_NAMESPACE::system("");
  EXPECT_TRUE(WIFEXITED(status));
  EXPECT_EQ(WEXITSTATUS(status), 0);
}

TEST_F(LlvmLibcSystemTest, NonExistentCommand) {
  int status = LIBC_NAMESPACE::system("definitely_nonexistent_command_xyz123");
  EXPECT_TRUE(WIFEXITED(status));
  EXPECT_EQ(WEXITSTATUS(status), 127);
}

#ifdef LIBC_COPT_SYSTEM_TEST_CONCURRENT

static LIBC_NAMESPACE::cpp::Atomic<int> sigint_hits(0);
static void on_sigint(int) {
  sigint_hits.store(1, LIBC_NAMESPACE::cpp::MemoryOrder::RELAXED);
}
static void on_sigquit(int) {}

static bool read_byte(int fd, char *out) {
  for (;;) {
    ssize_t res = LIBC_NAMESPACE::read(fd, out, 1);
    if (res == 1)
      return true;
    if (res < 0 && libc_errno == EINTR) {
      libc_errno = 0;
      continue;
    }
    return false;
  }
}

static bool write_byte(int fd, char ch) {
  for (;;) {
    ssize_t res = LIBC_NAMESPACE::write(fd, &ch, 1);
    if (res == 1)
      return true;
    if (res < 0 && libc_errno == EINTR) {
      libc_errno = 0;
      continue;
    }
    return false;
  }
}

static void *run_system(void *arg);

namespace {

struct Pipe {
  int fds[2] = {-1, -1};

  void close_fd(int idx) {
    if (fds[idx] >= 0) {
      LIBC_NAMESPACE::close(fds[idx]);
      fds[idx] = -1;
    }
  }

  ~Pipe() {
    close_fd(0);
    close_fd(1);
  }
};

struct SystemTask {
  char cmd[128] = {};
  Pipe *ready_pipe = nullptr;
  int status = -1;
};

struct ThreadRunner {
  pthread_t thread{};
  Pipe *hold_pipe = nullptr;
  bool started = false;

  int start(SystemTask *task, Pipe *hold) {
    hold_pipe = hold;
    int err =
        LIBC_NAMESPACE::pthread_create(&thread, nullptr, &run_system, task);
    if (err == 0)
      started = true;
    return err;
  }

  int join() {
    if (!started)
      return 0;
    started = false;
    return LIBC_NAMESPACE::pthread_join(thread, nullptr);
  }

  ~ThreadRunner() {
    if (started) {
      if (hold_pipe != nullptr && hold_pipe->fds[1] >= 0) {
        write_byte(hold_pipe->fds[1], '\n');
        hold_pipe->close_fd(1);
      }
      LIBC_NAMESPACE::pthread_join(thread, nullptr);
    }
  }
};

} // namespace

static void *run_system(void *arg) {
  auto *task = static_cast<SystemTask *>(arg);
  task->status = LIBC_NAMESPACE::system(task->cmd);
  if (task->ready_pipe != nullptr)
    task->ready_pipe->close_fd(1);
  return nullptr;
}

TEST_F(LlvmLibcSystemTest, ConcurrentSignalDispositions) {
  using LIBC_NAMESPACE::testing::ErrnoSetterMatcher::Succeeds;

  sigint_hits.store(0, LIBC_NAMESPACE::cpp::MemoryOrder::RELAXED);

  struct sigaction prev_int_action = {};
  struct sigaction sa_int = {};
  sa_int.sa_handler = &on_sigint;
  ASSERT_THAT(LIBC_NAMESPACE::sigaction(SIGINT, &sa_int, &prev_int_action),
              Succeeds(0));
  LIBC_NAMESPACE::cpp::scope_exit restore_int(
      [&] { LIBC_NAMESPACE::sigaction(SIGINT, &prev_int_action, nullptr); });

  struct sigaction prev_quit_action = {};
  struct sigaction sa_quit = {};
  sa_quit.sa_handler = &on_sigquit;
  ASSERT_THAT(LIBC_NAMESPACE::sigaction(SIGQUIT, &sa_quit, &prev_quit_action),
              Succeeds(0));
  LIBC_NAMESPACE::cpp::scope_exit restore_quit(
      [&] { LIBC_NAMESPACE::sigaction(SIGQUIT, &prev_quit_action, nullptr); });

  Pipe ready_pipe_1;
  Pipe hold_pipe_1;
  ASSERT_THAT(LIBC_NAMESPACE::pipe(ready_pipe_1.fds), Succeeds(0));
  ASSERT_THAT(LIBC_NAMESPACE::pipe(hold_pipe_1.fds), Succeeds(0));

  SystemTask task_1;
  task_1.ready_pipe = &ready_pipe_1;
  LIBC_NAMESPACE::cpp::StringStream stream_1(task_1.cmd);
  stream_1 << "echo 1 >&" << ready_pipe_1.fds[1] << "; read x <&"
           << hold_pipe_1.fds[0] << LIBC_NAMESPACE::cpp::StringStream::ENDS;
  ASSERT_FALSE(stream_1.overflow());

  ThreadRunner runner_1;
  char ch = 0;

  ASSERT_EQ(runner_1.start(&task_1, &hold_pipe_1), 0);
  ASSERT_TRUE(read_byte(ready_pipe_1.fds[0], &ch));

  Pipe ready_pipe_2;
  Pipe hold_pipe_2;
  ASSERT_THAT(LIBC_NAMESPACE::pipe(ready_pipe_2.fds), Succeeds(0));
  ASSERT_THAT(LIBC_NAMESPACE::pipe(hold_pipe_2.fds), Succeeds(0));

  SystemTask task_2;
  task_2.ready_pipe = &ready_pipe_2;
  LIBC_NAMESPACE::cpp::StringStream stream_2(task_2.cmd);
  stream_2 << "echo 1 >&" << ready_pipe_2.fds[1] << "; read x <&"
           << hold_pipe_2.fds[0] << "; kill -INT $$"
           << LIBC_NAMESPACE::cpp::StringStream::ENDS;
  ASSERT_FALSE(stream_2.overflow());

  ThreadRunner runner_2;
  ASSERT_EQ(runner_2.start(&task_2, &hold_pipe_2), 0);
  ASSERT_TRUE(read_byte(ready_pipe_2.fds[0], &ch));

  ASSERT_TRUE(write_byte(hold_pipe_1.fds[1], '\n'));
  ASSERT_EQ(runner_1.join(), 0);

  struct sigaction mid_int_action = {};
  struct sigaction mid_quit_action = {};
  ASSERT_THAT(LIBC_NAMESPACE::sigaction(SIGINT, nullptr, &mid_int_action),
              Succeeds(0));
  ASSERT_THAT(LIBC_NAMESPACE::sigaction(SIGQUIT, nullptr, &mid_quit_action),
              Succeeds(0));

  ASSERT_TRUE(write_byte(hold_pipe_2.fds[1], '\n'));
  ASSERT_EQ(runner_2.join(), 0);

  struct sigaction final_int_action = {};
  struct sigaction final_quit_action = {};
  ASSERT_THAT(LIBC_NAMESPACE::sigaction(SIGINT, nullptr, &final_int_action),
              Succeeds(0));
  ASSERT_THAT(LIBC_NAMESPACE::sigaction(SIGQUIT, nullptr, &final_quit_action),
              Succeeds(0));

  ASSERT_THAT(LIBC_NAMESPACE::raise(SIGINT), Succeeds(0));
  EXPECT_TRUE(WIFEXITED(task_1.status));
  EXPECT_EQ(WEXITSTATUS(task_1.status), 0);
  EXPECT_EQ(mid_int_action.sa_handler, SIG_IGN);
  EXPECT_EQ(mid_quit_action.sa_handler, SIG_IGN);
  EXPECT_TRUE(WIFSIGNALED(task_2.status));
  EXPECT_EQ(WTERMSIG(task_2.status), SIGINT);
  EXPECT_EQ(final_int_action.sa_handler, &on_sigint);
  EXPECT_EQ(final_quit_action.sa_handler, &on_sigquit);
  EXPECT_EQ(sigint_hits.load(LIBC_NAMESPACE::cpp::MemoryOrder::RELAXED), 1);
}

#endif // LIBC_COPT_SYSTEM_TEST_CONCURRENT
