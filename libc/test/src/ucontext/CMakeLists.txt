add_libc_testsuite(libc-ucontext-tests)

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${LIBC_TARGET_ARCHITECTURE})
  add_subdirectory(${LIBC_TARGET_ARCHITECTURE})
endif()

if(TARGET libc.src.ucontext.getcontext)
  add_libc_test(
    ucontext_test
    SUITE
      libc-ucontext-tests
    SRCS
      ucontext_test.cpp
    DEPENDS
      libc.hdr.signal_macros
      libc.hdr.types.sigset_t
      libc.include.llvm-libc-types.ucontext_t
      libc.src.__support.macros.config
      libc.src.signal.sigaddset
      libc.src.signal.sigemptyset
      libc.src.signal.sigismember
      libc.src.signal.sigprocmask
      libc.src.ucontext.getcontext
      libc.src.ucontext.setcontext
  )
endif()
