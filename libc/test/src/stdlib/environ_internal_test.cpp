//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for EnvironmentManager helpers and internal lookups.
///
//===----------------------------------------------------------------------===//

#include "config/app.h"
#include "hdr/stdint_proxy.h"
#include "hdr/types/size_t.h"
#include "src/__support/CPP/limits.h"
#include "src/__support/CPP/optional.h"
#include "src/__support/CPP/scope.h"
#include "src/__support/CPP/string_view.h"
#include "src/stdlib/environ_internal.h"
#ifdef LIBC_COPT_SUPPORT_ENVIRON
#include "src/unistd/environ.h"
#endif
#include "test/UnitTest/Test.h"

static void set_external_env(char **env) {
  LIBC_NAMESPACE::app.env_ptr = reinterpret_cast<uintptr_t *>(env);
#ifdef LIBC_COPT_SUPPORT_ENVIRON
  LIBC_NAMESPACE::environ = env;
#endif
}

namespace {

struct SavedExternalEnv {
  uintptr_t *saved_app_env;
#ifdef LIBC_COPT_SUPPORT_ENVIRON
  char **saved_environ;
#endif

  SavedExternalEnv()
      : saved_app_env(LIBC_NAMESPACE::app.env_ptr)
#ifdef LIBC_COPT_SUPPORT_ENVIRON
        ,
        saved_environ(LIBC_NAMESPACE::environ)
#endif
  {
  }

  void restore(LIBC_NAMESPACE::internal::EnvironmentManager &mgr) const {
    mgr.clear();
    LIBC_NAMESPACE::app.env_ptr = saved_app_env;
#ifdef LIBC_COPT_SUPPORT_ENVIRON
    LIBC_NAMESPACE::environ = saved_environ;
#endif
  }
};

} // namespace

TEST(LlvmLibcEnvironInternalTest, ComputeEntrySizeBounds) {
  using LIBC_NAMESPACE::internal::compute_env_entry_size;
  constexpr size_t MAX_SIZE =
      LIBC_NAMESPACE::cpp::numeric_limits<size_t>::max();
  constexpr size_t MAX_ENTRY_SIZE = MAX_SIZE / 2;

  static_assert(compute_env_entry_size(0, 0).has_value());
  static_assert(*compute_env_entry_size(0, 0) == 2);
  static_assert(*compute_env_entry_size(3, 5) == 10);
  static_assert(*compute_env_entry_size(MAX_ENTRY_SIZE - 2, 0) ==
                MAX_ENTRY_SIZE);
  static_assert(*compute_env_entry_size(0, MAX_ENTRY_SIZE - 2) ==
                MAX_ENTRY_SIZE);
  static_assert(*compute_env_entry_size(10, MAX_ENTRY_SIZE - 12) ==
                MAX_ENTRY_SIZE);
  static_assert(!compute_env_entry_size(MAX_ENTRY_SIZE - 1, 0).has_value());
  static_assert(!compute_env_entry_size(0, MAX_ENTRY_SIZE - 1).has_value());
  static_assert(!compute_env_entry_size(10, MAX_ENTRY_SIZE - 11).has_value());
  static_assert(!compute_env_entry_size(MAX_SIZE, 0).has_value());
  static_assert(!compute_env_entry_size(0, MAX_SIZE).has_value());
  static_assert(!compute_env_entry_size(MAX_SIZE - 1, 1).has_value());

  EXPECT_EQ(*compute_env_entry_size(4, 6), static_cast<size_t>(12));
  EXPECT_FALSE(compute_env_entry_size(MAX_ENTRY_SIZE, 0).has_value());
  EXPECT_FALSE(compute_env_entry_size(10, MAX_ENTRY_SIZE - 11).has_value());
}

TEST(LlvmLibcEnvironInternalTest, LookupRejectsEqualsAndEmbeddedNull) {
  LIBC_NAMESPACE::internal::EnvironmentManager &mgr =
      LIBC_NAMESPACE::internal::EnvironmentManager::get_instance();
  const LIBC_NAMESPACE::internal::EnvironmentManager &const_mgr = mgr;
  SavedExternalEnv saved_env;
  LIBC_NAMESPACE::cpp::scope_exit cleanup([&] { saved_env.restore(mgr); });

  ASSERT_EQ(mgr.clear(), 0);
  char bare_entry[] = "SHORT_KEY";
  char key_with_eq[] = "KEY_WITH_EQ=first=second";
  char leading_eq[] = "=empty_name_val";
  char *custom_env[] = {key_with_eq, bare_entry, leading_eq, nullptr};
  set_external_env(custom_env);

  EXPECT_EQ(const_mgr.size(), static_cast<size_t>(3));
  EXPECT_EQ(const_mgr.end(), const_mgr.begin() + 3);
  EXPECT_STREQ(const_mgr.get("KEY_WITH_EQ"), "first=second");
  EXPECT_EQ(const_mgr.get(""), nullptr);
  EXPECT_EQ(const_mgr.get("="), nullptr);
  EXPECT_EQ(const_mgr.get("KEY_WITH_EQ=first"), nullptr);
  EXPECT_EQ(const_mgr.get("KEY_WITH_EQ=first=second"), nullptr);
  EXPECT_EQ(
      const_mgr.get(LIBC_NAMESPACE::cpp::string_view("KEY_WITH_EQ\0tail", 16)),
      nullptr);
  EXPECT_EQ(
      const_mgr.get(LIBC_NAMESPACE::cpp::string_view("SHORT_KEY\0tail", 14)),
      nullptr);

  // put("") removes the leading-'=' entry without touching other variables.
  char clear_empty[] = "";
  EXPECT_EQ(mgr.put(clear_empty), 0);
  EXPECT_EQ(const_mgr.size(), static_cast<size_t>(2));
  EXPECT_STREQ(const_mgr.get("KEY_WITH_EQ"), "first=second");
}

TEST(LlvmLibcEnvironInternalTest, ExternalReassignmentAndSelfUpdates) {
  LIBC_NAMESPACE::internal::EnvironmentManager &mgr =
      LIBC_NAMESPACE::internal::EnvironmentManager::get_instance();
  const LIBC_NAMESPACE::internal::EnvironmentManager &const_mgr = mgr;
  SavedExternalEnv saved_env;
  LIBC_NAMESPACE::cpp::scope_exit cleanup([&] { saved_env.restore(mgr); });

  ASSERT_EQ(mgr.clear(), 0);
  ASSERT_EQ(mgr.set("MANAGED_VAR", "heap", true), 0);
  EXPECT_STREQ(const_mgr.get("MANAGED_VAR"), "heap");

  // Reassigning the external environment pointer after transitioning to
  // managed storage updates both const readers and subsequent mutations.
  char dup_a[] = "DUP_KEY=first";
  char keep_entry[] = "KEEP_KEY=mid";
  char dup_b[] = "DUP_KEY=second";
  char *ext_env[] = {dup_a, keep_entry, dup_b, nullptr};
  set_external_env(ext_env);

  EXPECT_EQ(const_mgr.get("MANAGED_VAR"), nullptr);
  EXPECT_EQ(const_mgr.size(), static_cast<size_t>(3));
  EXPECT_STREQ(const_mgr.get("DUP_KEY"), "first");

  // put() with an existing slot pointer is a no-op that does not reallocate.
  ASSERT_EQ(mgr.put(ext_env[0]), 0);
  EXPECT_EQ(const_mgr.begin(), ext_env);

  // unset() removes all duplicate matches while preserving remaining order.
  ASSERT_EQ(mgr.unset("DUP_KEY"), 0);
  EXPECT_EQ(const_mgr.get("DUP_KEY"), nullptr);
  EXPECT_EQ(const_mgr.size(), static_cast<size_t>(1));
  EXPECT_STREQ(const_mgr.get("KEEP_KEY"), "mid");

  // unset() with a pointer returned by get() removes the variable cleanly.
  ASSERT_EQ(mgr.set("SELF_UNSET", "SELF_UNSET", true), 0);
  char *self_val = const_mgr.get("SELF_UNSET");
  ASSERT_NE(self_val, nullptr);
  EXPECT_EQ(mgr.unset(self_val), 0);
  EXPECT_EQ(const_mgr.get("SELF_UNSET"), nullptr);
  EXPECT_STREQ(const_mgr.get("KEEP_KEY"), "mid");

  // Reassigning to nullptr produces an empty environment that recovers on
  // set().
  set_external_env(nullptr);
  EXPECT_EQ(const_mgr.size(), static_cast<size_t>(0));
  EXPECT_EQ(const_mgr.begin(), nullptr);
  EXPECT_EQ(const_mgr.end(), nullptr);
  ASSERT_EQ(mgr.set("AFTER_NULL", "ok", true), 0);
  EXPECT_EQ(const_mgr.size(), static_cast<size_t>(1));
  EXPECT_STREQ(const_mgr.get("AFTER_NULL"), "ok");
}
