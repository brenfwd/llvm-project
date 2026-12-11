//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Implementation of internal environment management utilities.
///
//===----------------------------------------------------------------------===//

#include "src/stdlib/environ_internal.h"
#include "config/app.h"
#include "hdr/stdint_proxy.h"
#include "hdr/types/size_t.h"
#include "src/__support/CPP/limits.h"
#include "src/__support/CPP/new.h"
#include "src/__support/CPP/optional.h"
#include "src/__support/CPP/string_view.h"
#include "src/__support/checked_ptr.h"
#include "src/__support/macros/attributes.h"
#include "src/__support/macros/config.h"
#include "src/string/memory_utils/inline_memcpy.h"
#ifdef LIBC_COPT_SUPPORT_ENVIRON
#include "src/unistd/environ.h"
#endif

namespace LIBC_NAMESPACE_DECL {
namespace internal {

// Minimum initial capacity for the environment array when first allocated.
// This avoids frequent reallocations for small environments.
constexpr size_t MIN_ENVIRON_CAPACITY = 32;

// Growth factor for environment array capacity when expanding.
// When capacity is exceeded, new_capacity = needed * ENVIRON_GROWTH_FACTOR.
constexpr size_t ENVIRON_GROWTH_FACTOR = 2;

static char **active_array() {
#ifdef LIBC_COPT_SUPPORT_ENVIRON
  return LIBC_NAMESPACE::environ;
#else
  return reinterpret_cast<char **>(app.env_ptr);
#endif
}

static void set_active_array(char **env_array) {
  app.env_ptr = reinterpret_cast<uintptr_t *>(env_array);
#ifdef LIBC_COPT_SUPPORT_ENVIRON
  LIBC_NAMESPACE::environ = env_array;
#endif
}

static constexpr size_t count_env_entries(const char *const *env_array) {
  if (env_array == nullptr)
    return 0;
  size_t c = 0;
  while (env_array[c] != nullptr)
    ++c;
  return c;
}

static constexpr bool entry_matches(const char *entry, cpp::string_view name) {
  size_t j = 0;
  while (j < name.size() && entry[j] == name[j])
    ++j;
  return j == name.size() && entry[j] == '=';
}

static constexpr cpp::optional<size_t>
find_var_in_array(const char *const *env_array, cpp::string_view name) {
  if (env_array == nullptr)
    return cpp::nullopt;

  // Non-empty names containing '=' or embedded NUL cannot match any entry.
  for (char ch : name) {
    if (ch == '=' || ch == '\0')
      return cpp::nullopt;
  }

  for (size_t i = 0; env_array[i] != nullptr; ++i) {
    if (entry_matches(env_array[i], name))
      return i;
  }

  return cpp::nullopt;
}

EnvironmentManager &EnvironmentManager::get_instance() {
  LIBC_CONSTINIT static EnvironmentManager mgr;
  return mgr;
}

EnvironmentManager::iterator EnvironmentManager::begin() const {
  return active_array();
}

EnvironmentManager::iterator EnvironmentManager::end() const {
  char **env_array = active_array();
  return env_array ? env_array + count_env_entries(env_array) : nullptr;
}

size_t EnvironmentManager::size() const {
  return count_env_entries(active_array());
}

char *EnvironmentManager::get(cpp::string_view name) const {
  if (name.empty())
    return nullptr;
  char **env_array = active_array();
  cpp::optional<size_t> idx = find_var_in_array(env_array, name);
  if (!idx.has_value())
    return nullptr;
  return env_array[*idx] + name.size() + 1;
}

void EnvironmentManager::free_if_owned(size_t idx) {
  if (owned[idx] != nullptr && owned[idx] == storage[idx])
    delete[] owned[idx];
  owned[idx] = nullptr;
}

bool EnvironmentManager::ensure_capacity(size_t count, size_t needed) {
  char **env_array = active_array();
  bool is_ours = storage != nullptr && env_array == storage;
  // Nothing to do if we already own an array that is large enough.
  if (is_ours && needed <= capacity)
    return true;

  // Either transition from an external environ to our own managed storage,
  // which allows us to track ownership of strings and safely expand the array,
  // or grow the array we already own. We avoid realloc to ensure that failures
  // don't leave the manager in an inconsistent state.
  //
  // Keep `(new_capacity + 1) * sizeof(char *)` within `PTRDIFF_MAX` to satisfy
  // GCC's `-Walloc-size-larger-than=` check.
  constexpr size_t MAX_ENVIRON_CAPACITY =
      (cpp::numeric_limits<size_t>::max() / (2 * sizeof(char *))) - 1;
  if (needed > MAX_ENVIRON_CAPACITY / ENVIRON_GROWTH_FACTOR)
    return false;

  size_t new_capacity = (!is_ours && needed < MIN_ENVIRON_CAPACITY)
                            ? MIN_ENVIRON_CAPACITY
                            : needed * ENVIRON_GROWTH_FACTOR;

  auto new_storage = make_unique<char *[]>(new_capacity + 1);
  if (!new_storage)
    return false;
  // All ownership entries start out as not-owned (nullptr).
  auto new_owned = make_unique<char *[]>(new_capacity);
  if (!new_owned)
    return false;

  for (size_t i = 0; i < count; ++i) {
    new_storage[i] = env_array[i];
    if (is_ours && i < capacity)
      new_owned[i] = owned[i];
  }
  new_storage[count] = nullptr;

  delete[] storage;
  delete[] owned;
  storage = new_storage.release();
  owned = new_owned.release();
  capacity = new_capacity;
  set_active_array(storage);

  return true;
}

int EnvironmentManager::set(cpp::string_view name, cpp::string_view value,
                            bool overwrite) {
  char **env_array = active_array();
  cpp::optional<size_t> idx = find_var_in_array(env_array, name);

  // If the variable exists and we're not overwriting, do nothing.
  if (idx.has_value() && !overwrite)
    return 0;

  cpp::optional<size_t> total_len =
      compute_env_entry_size(name.size(), value.size());
  if (!total_len.has_value())
    return -1;

  // Allocate the new "name=value" string before growing storage so an
  // allocation failure leaves the environment unchanged.
  auto new_string = make_unique_for_overwrite<char[]>(*total_len);
  if (!new_string)
    return -1;

  // Ensure we have capacity. If the variable doesn't exist, we need one
  // more slot.
  size_t count = count_env_entries(env_array);
  size_t needed = idx.has_value() ? count : count + 1;
  if (!ensure_capacity(count, needed))
    return -1;

  inline_memcpy(new_string.get(), name.data(), name.size());
  new_string[name.size()] = '=';
  inline_memcpy(new_string.get() + name.size() + 1, value.data(), value.size());
  new_string[name.size() + 1 + value.size()] = '\0';

  char *raw = new_string.release();

  if (idx.has_value()) {
    free_if_owned(*idx);
    storage[*idx] = raw;
    owned[*idx] = raw;
  } else {
    storage[count] = raw;
    owned[count] = raw;
    storage[count + 1] = nullptr;
  }

  return 0;
}

int EnvironmentManager::unset(cpp::string_view name) {
  char **env_array = active_array();
  cpp::optional<size_t> idx = find_var_in_array(env_array, name);
  if (!idx.has_value())
    return 0; // Variable not found; POSIX defines this as success.

  // Transition to managed storage so we can modify the array and track
  // ownership correctly.
  size_t count = count_env_entries(env_array);
  if (!ensure_capacity(count, count))
    return -1;

  size_t first = *idx;
  // storage[first] starts with a live copy of `name`. Rebind `name` to it and
  // defer freeing it until compaction finishes so calls like
  // `unsetenv(getenv("FOO"))` stay valid across duplicate removal.
  char *first_owned =
      (owned[first] != nullptr && owned[first] == storage[first]) ? owned[first]
                                                                  : nullptr;
  name = cpp::string_view(storage[first], name.size());

  // Remove all matching instances (e.g., duplicates from execve) in a single
  // order-preserving compaction pass.
  size_t write_idx = first;
  for (size_t read_idx = first + 1; read_idx < count; ++read_idx) {
    if (entry_matches(storage[read_idx], name)) {
      free_if_owned(read_idx);
    } else {
      storage[write_idx] = storage[read_idx];
      owned[write_idx] = owned[read_idx];
      ++write_idx;
    }
  }
  for (size_t i = write_idx; i < count; ++i) {
    storage[i] = nullptr;
    owned[i] = nullptr;
  }

  delete[] first_owned;
  return 0;
}

int EnvironmentManager::put(char *string) {
  size_t name_len = 0;
  while (string[name_len] != '\0' && string[name_len] != '=')
    ++name_len;

  cpp::string_view name(string, name_len);
  // No '=' found: treat as unset (POSIX behavior).
  if (string[name_len] == '\0')
    return unset(name);

  char **env_array = active_array();
  cpp::optional<size_t> idx = find_var_in_array(env_array, name);
  if (idx.has_value() && env_array[*idx] == string)
    return 0;

  size_t count = count_env_entries(env_array);
  size_t needed = idx.has_value() ? count : count + 1;
  if (!ensure_capacity(count, needed))
    return -1;

  if (idx.has_value()) {
    free_if_owned(*idx);
    storage[*idx] = string;
  } else {
    storage[count] = string;
    owned[count] = nullptr;
    storage[count + 1] = nullptr;
  }

  return 0;
}

int EnvironmentManager::clear() {
  // Free the pointer array, but leave the string buffers intact so that
  // existing getenv pointers remain valid.
  delete[] storage;
  delete[] owned;
  storage = nullptr;
  owned = nullptr;
  capacity = 0;
  set_active_array(nullptr);

  return 0;
}

} // namespace internal
} // namespace LIBC_NAMESPACE_DECL
