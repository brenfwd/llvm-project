//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Implementation of system for Linux.
///
//===----------------------------------------------------------------------===//

#include "src/stdlib/system.h"
#include "hdr/signal_macros.h"
#include "hdr/types/pid_t.h"
#include "hdr/types/sigset_t.h"
#include "hdr/types/size_t.h"
#include "src/__support/CPP/mutex.h"
#include "src/__support/OSUtil/linux/shell_fork.h"
#include "src/__support/OSUtil/linux/sigmask.h"
#include "src/__support/OSUtil/linux/syscall_wrappers/rt_sigaction.h"
#include "src/__support/common.h"
#include "src/__support/error_or.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/attributes.h"
#include "src/__support/macros/config.h"
#include "src/__support/threads/mutex.h"
#include "src/signal/linux/signal_utils.h"

namespace LIBC_NAMESPACE_DECL {

static LIBC_CONSTINIT Mutex signal_mutex(false, false, false, false);
static LIBC_CONSTINIT size_t active_callers = 0;
static LIBC_CONSTINIT KernelSigaction saved_int{};
static LIBC_CONSTINIT KernelSigaction saved_quit{};

static void release_signal_actions() {
  cpp::lock_guard lock(signal_mutex);
  if (--active_callers == 0) {
    linux_syscalls::rt_sigaction(SIGINT, &saved_int, nullptr);
    linux_syscalls::rt_sigaction(SIGQUIT, &saved_quit, nullptr);
  }
}

static void restore_parent_signals(const sigset_t &orig_mask) {
  signals::set_mask(orig_mask);
  release_signal_actions();
}

LLVM_LIBC_FUNCTION(int, system, (const char *command)) {
  if (command == nullptr)
    return 1;

  KernelSigaction child_int{};
  KernelSigaction child_quit{};
  {
    cpp::lock_guard lock(signal_mutex);
    if (active_callers == 0) {
      KernelSigaction ignore_action{};
      ignore_action.sa_handler = SIG_IGN;
      if (auto res =
              linux_syscalls::rt_sigaction(SIGINT, &ignore_action, &saved_int);
          !res.has_value()) {
        libc_errno = res.error();
        return -1;
      }
      if (auto res = linux_syscalls::rt_sigaction(SIGQUIT, &ignore_action,
                                                  &saved_quit);
          !res.has_value()) {
        linux_syscalls::rt_sigaction(SIGINT, &saved_int, nullptr);
        libc_errno = res.error();
        return -1;
      }
    }
    ++active_callers;
    child_int = saved_int;
    child_quit = saved_quit;
  }

  sigset_t orig_mask{};
  if (auto res = signals::block(SIGCHLD, &orig_mask); !res.has_value()) {
    release_signal_actions();
    libc_errno = res.error();
    return -1;
  }

  // The child restores the original signal state before running the shell.
  ErrorOr<pid_t> fork_res = shell_fork(command, [&] {
    linux_syscalls::rt_sigaction(SIGINT, &child_int, nullptr);
    linux_syscalls::rt_sigaction(SIGQUIT, &child_quit, nullptr);
    signals::set_mask(orig_mask);
    return true;
  });
  if (!fork_res.has_value()) {
    restore_parent_signals(orig_mask);
    libc_errno = fork_res.error();
    return -1;
  }

  ErrorOr<int> wait_res = shell_wait(*fork_res);

  restore_parent_signals(orig_mask);

  if (!wait_res.has_value()) {
    libc_errno = wait_res.error();
    return -1;
  }
  return *wait_res;
}

} // namespace LIBC_NAMESPACE_DECL
