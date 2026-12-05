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
    set(getcontext_rt_srcs getcontext_returns_twice_test.cpp)
    set(getcontext_rt_deps
      libc.hdr.stdint_proxy
      libc.include.llvm-libc-types.ucontext_t
      libc.src.__support.macros.attributes
      libc.src.__support.macros.config
      libc.src.string.memory_utils.inline_memcpy
      libc.src.ucontext.getcontext
    )
    if(LLVM_LIBC_FULL_BUILD)
      list(APPEND getcontext_rt_srcs getcontext_public_stub.cpp)
      list(APPEND getcontext_rt_deps libc.include.ucontext)
    endif()
    add_libc_test(
      getcontext_returns_twice_test
      SUITE
        libc-ucontext-tests
      SRCS
        ${getcontext_rt_srcs}
      COMPILE_OPTIONS
        ${getcontext_rt_copts}
      DEPENDS
        ${getcontext_rt_deps}
    )
  endif()
endif()
