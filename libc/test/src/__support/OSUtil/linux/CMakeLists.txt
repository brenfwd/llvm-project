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

add_libc_test(
  stat_via_statx_test
  SUITE libc-osutil-tests
  SRCS stat_via_statx_test.cpp
  DEPENDS
    libc.hdr.fcntl_macros
    libc.hdr.stdint_proxy
    libc.hdr.sys_stat_macros
    libc.hdr.types.dev_t
    libc.hdr.types.mode_t
    libc.hdr.types.struct_stat
    libc.src.__support.CPP.scope
    libc.src.__support.OSUtil.linux.stat.kernel_statx_types
    libc.src.__support.OSUtil.linux.stat.stat_via_statx
    libc.src.__support.error_or
    libc.src.fcntl.open
    libc.src.sys.stat.stat
    libc.src.sys.sysmacros.major
    libc.src.sys.sysmacros.makedev
    libc.src.sys.sysmacros.minor
    libc.src.unistd.close
    libc.src.unistd.unlink
    libc.test.UnitTest.ErrnoCheckingTest
    libc.test.UnitTest.ErrnoSetterMatcher
)
