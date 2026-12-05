if(NOT "libc.src.search.hsearch" IN_LIST TARGET_LLVMLIBC_ENTRYPOINTS)
  return()
endif()

list(FIND TARGET_ENTRYPOINT_NAME_LIST getrandom getrandom_index)
if(NOT ${getrandom_index} EQUAL -1 AND LIBC_TARGET_OS_IS_LINUX)
  libc_set_definition(randomness_test_compile_flags LIBC_HASHTABLE_USE_GETRANDOM)
  set(randomness_test_extra_depends
    libc.hdr.errno_macros
    libc.hdr.offsetof_macros
    libc.src.__support.OSUtil.linux.syscall_wrappers.prctl
  )
endif()

add_libc_test(
  randomness_test
  SUITE
    libc-support-tests
  SRCS
    randomness_test.cpp
  DEPENDS
    libc.hdr.stdint_proxy
    libc.src.__support.HashTable.randomness
    libc.src.__support.macros.config
    ${randomness_test_extra_depends}
  COMPILE_OPTIONS
    ${randomness_test_compile_flags}
)

add_libc_test(
  bitmask_test
  SUITE
    libc-support-tests
  SRCS
    bitmask_test.cpp
  DEPENDS
    libc.src.__support.HashTable.bitmask
)

add_libc_test(
  table_test
  SUITE
    libc-support-tests
  SRCS
    table_test.cpp
  DEPENDS
    libc.hdr.types.ENTRY
    libc.src.__support.HashTable.randomness
    libc.src.__support.HashTable.table
    libc.src.__support.common
)

add_libc_test(
  group_test
  SUITE
    libc-support-tests
  SRCS
    group_test.cpp
  DEPENDS
    libc.hdr.stdint_proxy
    libc.src.__support.HashTable.bitmask
    libc.src.stdlib.rand
)
