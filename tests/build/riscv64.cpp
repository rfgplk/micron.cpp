//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include <micron/bits/__ar.hpp>
#include <micron/io.hpp>
#include <micron/linux/elf/reloc.hpp>
#include <micron/math/blas/level1.hpp>
#include <micron/std.hpp>
#include <micron/stdthread.hpp>
#include <micron/sync/latch.hpp>
#include <micron/vector.hpp>

static_assert(__micron_width == 64 && __micron_arch == __micron_arch_riscv64);
static_assert(sizeof(long double) == 16 && __LDBL_MANT_DIG__ == 113);
static_assert(__micron_x86_simd_width == 0);
#if !defined(__micron_freestanding) || !defined(__micron_simd_generic)
#error "expected a freestanding scalar riscv64 build"
#endif

namespace
{
alignas(64) thread_local u64 value = 41;
thread_local byte zero[4097];
mc::atomic_token<u32> count{ 0 };
mc::latch done(1);
u64 result;

alignas(16) byte stack[16384];
mc::ar::__fiber_ctx caller{}, child{};
volatile int step = 0;

void
resume(void *arg)
{
  if ( arg == &child ) step = 1;
  mc::ar::__micron_swap_context(&child, &caller);
  if ( step == 2 ) step = 3;
  mc::ar::__micron_swap_context(&child, &caller);
  __builtin_trap();
}

struct init {
  init() { ++value; }
};

init boot;

void
worker()
{
  if ( value != 41 || zero[4096] || (reinterpret_cast<uintptr_t>(&value) & 63) ) {
    done.count_down();
    return;
  }
  ++value;
  zero[4096] = 1;
  mc::vector<u64> data;
  for ( u64 i = 0; i < 128; ++i ) data.push_back(i);
  for ( auto x : data ) result += x;
  count.fetch_add(1, mc::memory_order_release);
  done.count_down();
}
}      // namespace

int
main(int argc, char **argv, char **envp)
{
  if ( argc < 1 || !argv[0] || argv[argc] || !envp || value != 42 || zero[4096] ) return 2;
  if ( mc::syscall(SYS_getpid) <= 0 || mc::syscall(SYS_close, -1) != -EBADF ) return 3;
  mc::vector<u64> values;
  for ( int i = 0; i < 64; ++i ) values.push_back(1ULL << i);
  for ( int i = 0; i < 64; ++i ) {
    volatile u64 x = values[i];
    if ( __builtin_ctzll(x) != i || __builtin_clzll(x) != 63 - i || __builtin_popcountll(x) != 1 ) return 4;
  }
  byte a[131]{}, b[131]{};
  for ( usize i = 0; i < sizeof(a); ++i ) a[i] = static_cast<byte>(i);
  mc::bytecpy(b + 1, a + 2, 129);
  mc::bytemove(b + 2, b + 1, 129);
  for ( usize i = 2; i < sizeof(b); ++i )
    if ( b[i] != i ) return 5;
  value = 77;
  auto &job = mc::go(worker);
  done.wait();
  mc::await(job);
  if ( result != 8128 ) return 10;
  if ( count.get(mc::memory_order_acquire) != 1 || value != 77 || zero[4096] ) return 6;
  mc::ar::make_context(&child, stack + sizeof(stack), resume, &child);
  mc::ar::__micron_swap_context(&caller, &child);
  if ( step != 1 ) return 7;
  step = 2;
  mc::ar::__micron_swap_context(&caller, &child);
  if ( step != 3 ) return 8;
  u64 slot = 0;
  mc::elf::reloc_ctx_t ctx{ reinterpret_cast<u8 *>(&slot) };
  mc::elf::reloc_view r{ 0, 0, mc::elf::r_riscv_relative, 32, true };
  if ( mc::elf::apply_reloc(ctx, r) != mc::elf::reloc_result::applied || slot != reinterpret_cast<u64>(&slot) + 32 ) return 9;
  auto *p = abc::alloc(127);
  if ( !p ) return 11;
  for ( int i = 0; i < 127; ++i ) p[i] = static_cast<byte>(i);
  p = static_cast<byte *>(abc::realloc(p, 8193));
  if ( !p || abc::query_size(p) < 8193 ) return 12;
  for ( int i = 0; i < 127; ++i )
    if ( p[i] != i ) return 13;
  abc::dealloc(p);
  f64 x[17], y[17];
  for ( int i = 0; i < 17; ++i ) {
    x[i] = static_cast<f64>(i + argc);
    y[i] = static_cast<f64>(16 - i);
  }
  if ( mc::math::blas::level1::dot<f64>(17, x, 1, y, 1) != 680.0 + 136.0 * argc ) return 14;
  f64 pair[] = { static_cast<f64>(3 * argc), static_cast<f64>(4 * argc) };
  if ( mc::math::blas::level1::nrm2<f64>(2, pair, 1) != 5.0 * argc ) return 15;
  if ( mc::math::hw::fmadd_sd(pair[0], pair[1], 0.5) != 12.0 * argc * argc + 0.5 ) return 16;
  mc::console("riscv64 runtime passed");
  return 1;
}
