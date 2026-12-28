//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_FIBER_FPENV

#include "../../src/tasks/tasks.hpp"

#include "../snowball/snowball.hpp"

namespace coro = micron::coro;
static int FAILS = 0;

#if defined(__micron_arch_x86_any)

#if defined(__micron_x86_sse)
static u32
get_mxcsr()
{
  u32 v;
  asm volatile("stmxcsr %0" : "=m"(v));
  return v;
}

static void
set_mxcsr(u32 v)
{
  asm volatile("ldmxcsr %0" ::"m"(v));
}
#endif

static u16
get_fcw()
{
  u16 v;
  asm volatile("fnstcw %0" : "=m"(v));
  return v;
}

static void
set_fcw(u16 v)
{
  asm volatile("fldcw %0" ::"m"(v));
}

[[gnu::always_inline]] static inline u64
tsc()
{
  u32 lo, hi;
  asm volatile("rdtsc" : "=a"(lo), "=d"(hi));
  return (static_cast<u64>(hi) << 32) | lo;
}

int
main()
{
  sb::check_callback([]() { ++FAILS; });

#if defined(__micron_x86_sse)
  sb::test_case("fiber-local MXCSR rounding mode survives suspend/resume; host untouched");
  {
    const u32 host0 = (get_mxcsr() >> 13) & 3u;
    auto r = coro::spin<void>([]() {
      u32 m = get_mxcsr();
      set_mxcsr((m & ~0x6000u) | 0x2000u);
      coro::yield();
      sb::check(((get_mxcsr() >> 13) & 3u) == 1u);
      set_mxcsr(m);
    });
    (void)r.jump();
    sb::check(((get_mxcsr() >> 13) & 3u) == host0);
    r.finish();
    sb::check(((get_mxcsr() >> 13) & 3u) == host0);
  }
  sb::end_test_case();
#endif

  sb::test_case("fiber-local x87 control word survives suspend/resume; host untouched");
  {
    const u16 host0 = get_fcw();
    auto r = coro::spin<void>([]() {
      u16 w = get_fcw();
      set_fcw(static_cast<u16>((w & ~0x0C00u) | 0x0400u));
      coro::yield();
      sb::check(((get_fcw() >> 10) & 3u) == 1u);
      set_fcw(w);
    });
    (void)r.jump();
    sb::check(get_fcw() == host0);
    r.finish();
  }
  sb::end_test_case();

#if defined(__micron_x86_sse)
  sb::test_case("sticky exception bits are masked when seeding and saving a context");
  {
    const u32 original = get_mxcsr();
    set_mxcsr(original | 0x3fu);
    auto dirty = coro::spin([] {
      sb::check((get_mxcsr() & 0x3fu) == 0);
      set_mxcsr(get_mxcsr() | 0x3fu);
      coro::yield();
      sb::check((get_mxcsr() & 0x3fu) == 0);
    });
    sb::check((dirty.native_handle()->ctx.mxcsr & 0x3fu) == 0);
    sb::check(dirty.jump());
    sb::check((dirty.native_handle()->ctx.mxcsr & 0x3fu) == 0);
    dirty.finish();
    set_mxcsr(original);

    auto r = coro::spin<void>([]() {
      for ( ;; ) coro::yield();
    });
    for ( u64 i = 0; i < 20000; ++i ) (void)r.jump();
    const u64 N = 2000000;
    u64 t0 = tsc();
    for ( u64 i = 0; i < N; ++i ) (void)r.jump();
    u64 dt = tsc() - t0;
    double per = static_cast<double>(dt) / static_cast<double>(N);
    sb::print("fpenv jump and yield took ", per, " cycles per round trip");
    r.dismiss();
  }
  sb::end_test_case();
#endif

  sb::require(FAILS == 0);
  sb::print("=== ALL FPENV TESTS PASSED ===");
  return 1;
}

#elif defined(__micron_arm_fp) || defined(__micron_arch_riscv64)

#if defined(__micron_arch_riscv64)

static u32
rounding()
{
  u32 mode;
  asm volatile("frrm %0" : "=r"(mode));
  return mode;
}

static void
set_rounding(u32 mode)
{
  asm volatile("fsrm %0" : : "r"(mode));
}

#else

static u32
rounding()
{
#if defined(__micron_arch_arm64)
  u64 control;
  asm volatile("mrs %0, fpcr" : "=r"(control));
#else
  u32 control;
  asm volatile("vmrs %0, fpscr" : "=r"(control));
#endif
  return (control >> 22) & 3u;
}

static void
set_rounding(u32 mode)
{
#if defined(__micron_arch_arm64)
  u64 control;
  asm volatile("mrs %0, fpcr" : "=r"(control));
  control = (control & ~(3ull << 22)) | (mode << 22);
  asm volatile("msr fpcr, %0" : : "r"(control));
#else
  u32 control;
  asm volatile("vmrs %0, fpscr" : "=r"(control));
  control = (control & ~(3u << 22)) | (mode << 22);
  asm volatile("vmsr fpscr, %0" : : "r"(control));
#endif
}

#endif

int
main()
{
  sb::check_callback([]() { ++FAILS; });
  sb::test_case("rounding modes survive nested transfers and segment reuse");
  const u32 original = rounding();
  for ( u32 m = 0; m < 4; ++m ) {
    set_rounding(m);
    auto outer = coro::spin([m] {
      sb::check(rounding() == m);
      set_rounding(m ^ 1);
      auto inner = coro::launch([m] {
        sb::check(rounding() == (m ^ 1));
        set_rounding(m ^ 2);
        coro::yield();
        sb::check(rounding() == (m ^ 2));
      });
      sb::check(rounding() == (m ^ 1));
      coro::yield();
      inner.finish();
      sb::check(rounding() == (m ^ 1));
    });
    set_rounding(m ^ 3);
    sb::check(outer.jump());
    sb::check(rounding() == (m ^ 3));
    outer.finish();
    sb::check(rounding() == (m ^ 3));
  }
  set_rounding(original);
  sb::end_test_case();
  sb::require(FAILS == 0);
  return 1;
}

#else

int
main()
{

  sb::skip("no supported floating point control register");
  return 1;
}

#endif
