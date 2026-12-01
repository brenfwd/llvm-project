//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unit tests for Linux vDSO symbol resolution and ELF table parsing.
///
//===----------------------------------------------------------------------===//

#include "hdr/elf_proxy.h"
#include "hdr/link_macros.h"
#include "hdr/offsetof_macros.h"
#include "hdr/signal_macros.h"
#include "hdr/stdint_proxy.h"
#include "hdr/time_macros.h"
#include "hdr/types/clockid_t.h"
#include "hdr/types/size_t.h"
#include "hdr/types/struct_sigaction.h"
#include "hdr/types/struct_timespec.h"
#include "hdr/types/struct_timeval.h"
#include "hdr/types/time_t.h"
#include "src/__support/CPP/string_view.h"
#include "src/__support/OSUtil/linux/vdso.h"
#include "src/__support/OSUtil/syscall.h"
#include "src/__support/macros/properties/architectures.h"
#include "src/signal/raise.h"
#include "src/signal/sigaction.h"
#include "src/string/memory_utils/inline_memcpy.h"
#include "test/UnitTest/ErrnoSetterMatcher.h"
#include "test/UnitTest/Test.h"
#include <linux/time_types.h>
#include <sys/syscall.h>

struct riscv_hwprobe {
  int64_t key;
  uint64_t value;
};

namespace LIBC_NAMESPACE_DECL {
// For x86_64, we explicitly test some traditional vdso symbols are indeed
// available.

TEST(LlvmLibcOSUtilVDSOTest, GetTimeOfDay) {
  vdso::TypedSymbol<vdso::VDSOSym::GetTimeOfDay> symbol;
  if (!symbol)
    return;
  timeval tv;
  EXPECT_EQ(symbol(&tv, nullptr), 0);
  // hopefully people are not building time machines using our libc.
  EXPECT_GT(tv.tv_sec, static_cast<decltype(tv.tv_sec)>(0));
}

TEST(LlvmLibcOSUtilVDSOTest, Time) {
  vdso::TypedSymbol<vdso::VDSOSym::Time> symbol;
  if (!symbol)
    return;
  time_t a, b;
  EXPECT_GT(symbol(&a), static_cast<time_t>(0));
  EXPECT_GT(symbol(&b), static_cast<time_t>(0));
  EXPECT_GE(b, a);
}

TEST(LlvmLibcOSUtilVDSOTest, ClockGetTime) {
  vdso::TypedSymbol<vdso::VDSOSym::ClockGetTime> symbol;
  if (!symbol)
    return;
  timespec a, b;
  EXPECT_EQ(symbol(CLOCK_MONOTONIC, &a), 0);
  EXPECT_EQ(symbol(CLOCK_MONOTONIC, &b), 0);
  if (a.tv_sec == b.tv_sec) {
    EXPECT_LT(a.tv_nsec, b.tv_nsec);
  } else {
    EXPECT_LT(a.tv_sec, b.tv_sec);
  }
}

TEST(LlvmLibcOSUtilVDSOTest, ClockGetTime64) {
  vdso::TypedSymbol<vdso::VDSOSym::ClockGetTime64> symbol;
  if (!symbol)
    return;
  // See kernel API at
  // https://elixir.bootlin.com/linux/latest/source/tools/testing/selftests/vDSO/vdso_test_correctness.c#L155
  __kernel_timespec a, b;
  EXPECT_EQ(symbol(CLOCK_MONOTONIC, &a), 0);
  EXPECT_EQ(symbol(CLOCK_MONOTONIC, &b), 0);
  if (a.tv_sec == b.tv_sec) {
    EXPECT_LT(a.tv_nsec, b.tv_nsec);
  } else {
    EXPECT_LT(a.tv_sec, b.tv_sec);
  }
}

TEST(LlvmLibcOSUtilVDSOTest, ClockGetRes) {
  vdso::TypedSymbol<vdso::VDSOSym::ClockGetRes> symbol;
  if (!symbol)
    return;
  timespec res{};
  EXPECT_EQ(symbol(CLOCK_MONOTONIC, &res), 0);
  EXPECT_TRUE(res.tv_sec > 0 || res.tv_nsec > 0);
}

TEST(LlvmLibcOSUtilVDSOTest, GetCpu) {
  // The kernel system call has a third argument, which should be passed as
  // nullptr.
  vdso::TypedSymbol<vdso::VDSOSym::GetCpu> symbol;
  if (!symbol)
    return;
  unsigned cpu = static_cast<unsigned>(-1), node = static_cast<unsigned>(-1);
  EXPECT_EQ(symbol(&cpu, &node, nullptr), 0);
  EXPECT_GE(cpu, 0u);
  EXPECT_GE(node, 0u);
}

static bool flag = false;
static void sigprof_handler [[gnu::used]] (int) { flag = true; }

TEST(LlvmLibcOSUtilVDSOTest, RtSigReturn) {
  using namespace testing::ErrnoSetterMatcher;
  // must use struct since there is a function of the same name in the same
  // scope.
  struct sigaction sa{};
  struct sigaction old_sa{};
  sa.sa_handler = sigprof_handler;
  sa.sa_flags = SA_RESTORER;
  vdso::TypedSymbol<vdso::VDSOSym::RTSigReturn> symbol;
  if (!symbol)
    return;
  sa.sa_restorer = symbol;
  ASSERT_THAT(LIBC_NAMESPACE::sigaction(SIGPROF, &sa, &old_sa), Succeeds());
  raise(SIGPROF);
  ASSERT_TRUE(flag);
  flag = false;
  ASSERT_THAT(LIBC_NAMESPACE::sigaction(SIGPROF, &old_sa, nullptr), Succeeds());
}

TEST(LlvmLibcOSUtilVDSOTest, FlushICache) {
  vdso::TypedSymbol<vdso::VDSOSym::FlushICache> symbol;
  if (!symbol)
    return;
  char buf[512];
  // we just check that the flush will not panic the program.
  // the flags part only take 0/1 as up to kernel 6.10, which is used to
  // indicate whether the flush is local to the core or global.
  symbol(buf, buf + sizeof(buf), 0);
  symbol(buf, buf + sizeof(buf), 1);
}

// https://docs.kernel.org/6.5/riscv/hwprobe.html
TEST(LlvmLibcOSUtilVDSOTest, RiscvHwProbe) {
  using namespace testing::ErrnoSetterMatcher;
  vdso::TypedSymbol<vdso::VDSOSym::RiscvHwProbe> symbol;
  if (!symbol)
    return;
  // If a key is unknown to the kernel, its key field will be cleared to -1, and
  // its value set to 0. We expect probes.value are all 0.
  // Usermode can supply NULL for cpus and 0 for cpu_count as a shortcut for all
  // online CPUs
  riscv_hwprobe probes[2] = {{-1, 1}, {-1, 1}};
  ASSERT_THAT(symbol(/*pairs=*/probes, /*count=*/2, /*cpusetsize=*/0,
                     /*cpuset=*/nullptr,
                     /*flags=*/0),
              Succeeds());
  for (auto &probe : probes) {
    EXPECT_EQ(probe.key, static_cast<decltype(probe.key)>(-1));
    EXPECT_EQ(probe.value, static_cast<decltype(probe.value)>(0));
  }
}

TEST(LlvmLibcOSUtilVDSOTest, GetRandom) {
  using namespace testing::ErrnoSetterMatcher;
  vdso::TypedSymbol<vdso::VDSOSym::GetRandom> symbol;
  if (!symbol)
    return;
  // This structure exists in kernel UAPI header; but we define it on our own to
  // make sure we can test it even on platform without support.
  struct VGetrandomOpaqueParams {
    uint32_t size_of_opaque_states;
    uint32_t mmap_prot;
    uint32_t mmap_flags;
    uint32_t reserved[13];
  };
  VGetrandomOpaqueParams param{0, 0, 0, {}};
  // When getrandom vDSO symbol is called with special parameters (~0 for state
  // size), it populates the desired configuration into VGetrandomOpaqueParams.
  int res = symbol(
      /*buf=*/nullptr, /*count=*/0, /*flags=*/0,
      /*opaque_states=*/&param,
      /*size_of_opaque_states=*/~0);
  // Test that the size of the states are correctly populated after a successful
  // call.
  EXPECT_EQ(res, 0);
  EXPECT_GT(param.size_of_opaque_states, 0u);
}

} // namespace LIBC_NAMESPACE_DECL

namespace {

struct VerdefEntry {
  ElfW(Verdef) def;
  ElfW(Verdaux) aux;
};

struct FakeVdsoElf {
  ElfW(Ehdr) ehdr;
  ElfW(Phdr) phdrs[3];
  ElfW(Shdr) shdrs[2];
  ElfW(Dyn) dyns[5];
  ElfW(Sym) syms[3];
  ElfW(Versym) versyms[3];
  VerdefEntry verdefs[3];
  char strtab[192];
};

} // namespace

constexpr size_t CLOCK_GETTIME_SYM_IDX =
    static_cast<size_t>(LIBC_NAMESPACE::vdso::VDSOSym::ClockGetTime);

static void fake_clock_gettime() {}
static void wrong_clock_gettime() {}

static size_t append_str(char *buf, size_t offset,
                         LIBC_NAMESPACE::cpp::string_view s) {
  LIBC_NAMESPACE::inline_memcpy(buf + offset, s.data(), s.size());
  buf[offset + s.size()] = '\0';
  return s.size() + 1;
}

static FakeVdsoElf make_base_vdso() {
  using LIBC_NAMESPACE::cpp::string_view;
  using LIBC_NAMESPACE::vdso::Symbol;

  FakeVdsoElf img = {};
  img.ehdr.e_phoff = offsetof(FakeVdsoElf, phdrs);
  img.ehdr.e_phnum = 2;
  img.ehdr.e_shoff = offsetof(FakeVdsoElf, shdrs);
  img.ehdr.e_shnum = 2;

  img.phdrs[0].p_type = PT_LOAD;
  img.phdrs[0].p_offset = 0;
  img.phdrs[0].p_vaddr = 0;
  img.phdrs[1].p_type = PT_DYNAMIC;
  img.phdrs[1].p_offset = offsetof(FakeVdsoElf, dyns);

  img.shdrs[1].sh_type = SHT_DYNSYM;
  img.shdrs[1].sh_size = 2 * sizeof(ElfW(Sym));
  img.shdrs[1].sh_entsize = sizeof(ElfW(Sym));

  Symbol target_sym(CLOCK_GETTIME_SYM_IDX);
  size_t off = 1;
  size_t sym_name_off = off;
  off += append_str(img.strtab, off, target_sym.name());
  size_t ver_name_off = off;
  off += append_str(img.strtab, off, target_sym.version());
  size_t other_ver_off = off;
  off += append_str(img.strtab, off, string_view("LINUX_0.0"));
  size_t base_name_off = off;
  append_str(img.strtab, off, string_view("linux-vdso.so.1"));

  img.dyns[0].d_tag = DT_STRTAB;
  img.dyns[0].d_un.d_ptr = offsetof(FakeVdsoElf, strtab);
  img.dyns[1].d_tag = DT_SYMTAB;
  img.dyns[1].d_un.d_ptr = offsetof(FakeVdsoElf, syms);
  img.dyns[2].d_tag = DT_VERSYM;
  img.dyns[2].d_un.d_ptr = offsetof(FakeVdsoElf, versyms);
  img.dyns[3].d_tag = DT_VERDEF;
  img.dyns[3].d_un.d_ptr = offsetof(FakeVdsoElf, verdefs);
  img.dyns[4].d_tag = DT_NULL;

  img.syms[1].st_name = static_cast<ElfW(Word)>(sym_name_off);
  img.syms[1].st_shndx = 1;
  img.versyms[1] = 3;

  img.verdefs[0].def.vd_version = 1;
  img.verdefs[0].def.vd_flags = VER_FLG_BASE;
  img.verdefs[0].def.vd_ndx = 1;
  img.verdefs[0].def.vd_cnt = 1;
  img.verdefs[0].def.vd_aux = offsetof(VerdefEntry, aux);
  img.verdefs[0].def.vd_next = sizeof(VerdefEntry);
  img.verdefs[0].aux.vda_name = static_cast<ElfW(Word)>(base_name_off);

  img.verdefs[1].def.vd_version = 1;
  img.verdefs[1].def.vd_flags = 0;
  img.verdefs[1].def.vd_ndx = 2;
  img.verdefs[1].def.vd_cnt = 1;
  img.verdefs[1].def.vd_aux = offsetof(VerdefEntry, aux);
  img.verdefs[1].def.vd_next = sizeof(VerdefEntry);
  img.verdefs[1].aux.vda_name = static_cast<ElfW(Word)>(other_ver_off);

  img.verdefs[2].def.vd_version = 1;
  img.verdefs[2].def.vd_flags = 0;
  img.verdefs[2].def.vd_ndx = 3;
  img.verdefs[2].def.vd_cnt = 1;
  img.verdefs[2].def.vd_aux = offsetof(VerdefEntry, aux);
  img.verdefs[2].def.vd_next = 0;
  img.verdefs[2].aux.vda_name = static_cast<ElfW(Word)>(ver_name_off);

  return img;
}

TEST(LlvmLibcOSUtilVDSOTest, DynamicBeforeLoadResolvesSymbol) {
  using LIBC_NAMESPACE::vdso::Symbol;

  alignas(ElfW(Addr)) FakeVdsoElf img = make_base_vdso();
  uintptr_t base = reinterpret_cast<uintptr_t>(&img);
  uintptr_t target = reinterpret_cast<uintptr_t>(&fake_clock_gettime);
  img.syms[1].st_value = static_cast<ElfW(Addr)>(target - base);

  // Place PT_DYNAMIC before PT_LOAD in the program header table.
  ElfW(Phdr) load_phdr = img.phdrs[0];
  img.phdrs[0] = img.phdrs[1];
  img.phdrs[1] = load_phdr;

  Symbol::VDSOArray cache{};
  Symbol::populate_cache(base, cache);
  EXPECT_EQ(cache[CLOCK_GETTIME_SYM_IDX],
            reinterpret_cast<void *>(&fake_clock_gettime));
}

TEST(LlvmLibcOSUtilVDSOTest, ZeroLoadBiasResolvesSymbol) {
  using LIBC_NAMESPACE::vdso::Symbol;

  alignas(ElfW(Addr)) FakeVdsoElf img = make_base_vdso();
  uintptr_t base = reinterpret_cast<uintptr_t>(&img);
  img.phdrs[0].p_vaddr = static_cast<ElfW(Addr)>(base);
  img.dyns[0].d_un.d_ptr += base;
  img.dyns[1].d_un.d_ptr += base;
  img.dyns[2].d_un.d_ptr += base;
  img.dyns[3].d_un.d_ptr += base;
  img.syms[1].st_value = reinterpret_cast<ElfW(Addr)>(&fake_clock_gettime);

  Symbol::VDSOArray cache{};
  Symbol::populate_cache(base, cache);
  EXPECT_EQ(cache[CLOCK_GETTIME_SYM_IDX],
            reinterpret_cast<void *>(&fake_clock_gettime));
}

TEST(LlvmLibcOSUtilVDSOTest, FirstLoadSegmentDeterminesLoadBias) {
  using LIBC_NAMESPACE::vdso::Symbol;

  alignas(ElfW(Addr)) FakeVdsoElf img = make_base_vdso();
  uintptr_t base = reinterpret_cast<uintptr_t>(&img);
  uintptr_t target = reinterpret_cast<uintptr_t>(&fake_clock_gettime);
  img.syms[1].st_value = static_cast<ElfW(Addr)>(target - base);

  // Place PT_DYNAMIC after two PT_LOAD segments with distinct load biases.
  img.ehdr.e_phnum = 3;
  img.phdrs[2] = img.phdrs[1];
  img.phdrs[1].p_type = PT_LOAD;
  img.phdrs[1].p_offset = 0x1000;
  img.phdrs[1].p_vaddr = 0x2000;

  Symbol::VDSOArray cache{};
  Symbol::populate_cache(base, cache);
  EXPECT_EQ(cache[CLOCK_GETTIME_SYM_IDX],
            reinterpret_cast<void *>(&fake_clock_gettime));
}

TEST(LlvmLibcOSUtilVDSOTest, VerdefLoopTerminatesAndMatchesVersion) {
  using LIBC_NAMESPACE::vdso::Symbol;

  alignas(ElfW(Addr)) FakeVdsoElf img = make_base_vdso();
  uintptr_t base = reinterpret_cast<uintptr_t>(&img);
  img.syms[1].st_value = static_cast<ElfW(Addr)>(
      reinterpret_cast<uintptr_t>(&wrong_clock_gettime) - base);

  // Unmatched version identifier reaches vd_next == 0 and terminates.
  img.versyms[1] = 99;
  Symbol::VDSOArray cache{};
  Symbol::populate_cache(base, cache);
  EXPECT_EQ(cache[CLOCK_GETTIME_SYM_IDX], nullptr);

  // Local version index (VER_NDX_LOCAL == 0) reaches vd_next == 0 and
  // terminates.
  img.versyms[1] = 0;
  Symbol::populate_cache(base, cache);
  EXPECT_EQ(cache[CLOCK_GETTIME_SYM_IDX], nullptr);

  // VER_FLG_BASE entry sitting at the end of Verdef (vd_next == 0) terminates.
  img.versyms[1] = 1;
  img.verdefs[2].def.vd_flags = VER_FLG_BASE;
  img.verdefs[2].def.vd_ndx = 1;
  img.verdefs[2].def.vd_next = 0;
  Symbol::populate_cache(base, cache);
  EXPECT_EQ(cache[CLOCK_GETTIME_SYM_IDX], nullptr);

  // Restore Verdef[2] and verify hidden-bit version matching skips the wrong
  // version and selects the matching entry.
  img = make_base_vdso();
  img.shdrs[1].sh_size = 3 * sizeof(ElfW(Sym));
  img.syms[1].st_value = static_cast<ElfW(Addr)>(
      reinterpret_cast<uintptr_t>(&wrong_clock_gettime) - base);
  img.versyms[1] = static_cast<ElfW(Versym)>(0x8000u | 2u);
  img.syms[2] = img.syms[1];
  img.syms[2].st_value = static_cast<ElfW(Addr)>(
      reinterpret_cast<uintptr_t>(&fake_clock_gettime) - base);
  img.versyms[2] = static_cast<ElfW(Versym)>(0x8000u | 3u);
  Symbol::populate_cache(base, cache);
  EXPECT_EQ(cache[CLOCK_GETTIME_SYM_IDX],
            reinterpret_cast<void *>(&fake_clock_gettime));
}

TEST(LlvmLibcOSUtilVDSOTest, NullAddressClearsCache) {
  using LIBC_NAMESPACE::vdso::Symbol;

  Symbol::VDSOArray cache{};
  cache[CLOCK_GETTIME_SYM_IDX] = reinterpret_cast<void *>(&fake_clock_gettime);
  Symbol::populate_cache(0, cache);
  EXPECT_EQ(cache[CLOCK_GETTIME_SYM_IDX], nullptr);
}
