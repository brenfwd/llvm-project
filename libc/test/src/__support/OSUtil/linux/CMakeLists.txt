if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${LIBC_TARGET_ARCHITECTURE})
  add_subdirectory(${LIBC_TARGET_ARCHITECTURE})
endif()

add_libc_test(
  sysinfo_test
  SUITE libc-osutil-tests
  SRCS sysinfo_test.cpp
  DEPENDS
    libc.src.__support.CPP.string_view
    libc.src.__support.OSUtil.linux.sysinfo
    libc.src.fcntl.open
    libc.src.unistd.close
    libc.src.unistd.unlink
    libc.src.unistd.write
)

add_libc_test(
  vdso_test
  SUITE libc-osutil-tests
  SRCS vdso_test.cpp
  DEPENDS
    libc.src.__support.OSUtil.linux.vdso
    libc.src.__support.OSUtil.osutil
    libc.hdr.types.struct_sigaction
    libc.hdr.types.struct_timeval
    libc.hdr.types.struct_timespec
    libc.hdr.types.clockid_t
    libc.hdr.types.time_t
    libc.hdr.time_macros
    libc.hdr.signal_macros
    libc.src.signal.sigaction
    libc.src.signal.raise
)

set(auxv_test_deps
  libc.hdr.sys_auxv_macros
  libc.src.__support.CPP.atomic
  libc.src.__support.CPP.optional
  libc.src.__support.CPP.scope
  libc.src.__support.OSUtil.linux.auxv
  libc.src.__support.macros.config
  libc.src.__support.threads.sleep
)
set(auxv_test_copts "")
set(auxv_test_link_libs "")
if(LLVM_LIBC_FULL_BUILD)
  if("libc.src.pthread.pthread_create" IN_LIST TARGET_LLVMLIBC_ENTRYPOINTS)
    list(APPEND auxv_test_deps
      libc.hdr.types.pthread_t
      libc.src.pthread.pthread_create
      libc.src.pthread.pthread_join
    )
    list(APPEND auxv_test_copts "-DLIBC_AUXV_TEST_HAS_PTHREAD")
  endif()
else()
  list(APPEND auxv_test_link_libs -pthread)
  list(APPEND auxv_test_copts "-DLIBC_AUXV_TEST_HAS_PTHREAD")
endif()

add_libc_test(
  auxv_test
  SUITE libc-osutil-tests
  SRCS auxv_test.cpp
  DEPENDS
    ${auxv_test_deps}
  COMPILE_OPTIONS
    ${auxv_test_copts}
  LINK_LIBRARIES
    ${auxv_test_link_libs}
)
