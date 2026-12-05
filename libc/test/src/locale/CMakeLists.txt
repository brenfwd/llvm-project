add_libc_testsuite(libc-locale-tests)

add_libc_test(
  locale_test
  SUITE
    libc-locale-tests
  SRCS
    locale_test.cpp
  DEPENDS
    libc.hdr.errno_macros
    libc.hdr.locale_macros
    libc.src.__support.CPP.scope
    libc.src.locale.freelocale
    libc.src.locale.newlocale
    libc.src.locale.setlocale
    libc.src.locale.uselocale
    libc.test.UnitTest.ErrnoCheckingTest
)

set(duplocale_test_deps
  libc.hdr.locale_macros
  libc.hdr.types.locale_t
  libc.src.__support.CPP.scope
  libc.src.__support.macros.config
  libc.src.locale.duplocale
  libc.src.locale.freelocale
  libc.src.locale.locale
  libc.src.locale.newlocale
  libc.src.locale.uselocale
  libc.test.UnitTest.ErrnoCheckingTest
)
set(duplocale_test_copts "")
if("libc.src.langinfo.nl_langinfo_l" IN_LIST TARGET_LLVMLIBC_ENTRYPOINTS)
  list(APPEND duplocale_test_deps
    libc.hdr.langinfo_macros
    libc.src.langinfo.nl_langinfo
    libc.src.langinfo.nl_langinfo_l
  )
  list(APPEND duplocale_test_copts "-DLIBC_TEST_HAS_NL_LANGINFO_L")
endif()

add_libc_test(
  duplocale_test
  SUITE
    libc-locale-tests
  SRCS
    duplocale_test.cpp
  COMPILE_OPTIONS
    ${duplocale_test_copts}
  DEPENDS
    ${duplocale_test_deps}
)

add_libc_test(
  localeconv_test
  SUITE
    libc-locale-tests
  SRCS
    localeconv_test.cpp
  DEPENDS
    libc.hdr.locale_macros
    libc.src.locale.localeconv
)
