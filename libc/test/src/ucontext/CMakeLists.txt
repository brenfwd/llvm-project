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
      libc.src.ucontext.getcontext
      libc.src.ucontext.setcontext
      libc.src.signal.sigemptyset
      libc.src.signal.sigaddset
      libc.src.signal.sigismember
      libc.src.signal.sigprocmask
  )

  if(NOT LLVM_USE_SANITIZER)
    set(getcontext_rt_copts -O2 -fno-builtin)
    if(LIBC_TARGET_ARCHITECTURE_IS_X86_64)
      list(APPEND getcontext_rt_copts -fcf-protection=branch)
    endif()
    set(getcontext_rt_deps
      libc.hdr.stdint_proxy
      libc.src.ucontext.getcontext
    )
    if(LLVM_LIBC_FULL_BUILD)
      list(APPEND getcontext_rt_deps libc.include.ucontext)
    endif()
    add_libc_test(
      getcontext_returns_twice_test
      SUITE
        libc-ucontext-tests
      SRCS
        getcontext_returns_twice_test.cpp
      COMPILE_OPTIONS
        ${getcontext_rt_copts}
      DEPENDS
        ${getcontext_rt_deps}
    )
  endif()
endif()
