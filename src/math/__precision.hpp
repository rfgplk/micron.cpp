//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bits/__arch.hpp"
#include "../bits/__compilers.hpp"
#include "../concepts.hpp"
#include "../types.hpp"

#if defined(__micron_compiler_clang) && (defined(__micron_arch_arm32) || defined(__micron_arch_wasm_any))
#define __micron_math_precise_begin __micron_pragma_(clang fp reciprocal(off))
#define __micron_math_precise_end
#elif defined(__micron_compiler_clang)
#define __micron_math_precise_begin __micron_pragma_(float_control(precise, on, push)) __micron_pragma_(clang fp reciprocal(off))
#define __micron_math_precise_end __micron_pragma_(float_control(pop))
#else
#define __micron_math_precise_begin __micron_push_options __micron_optimize_no_fast_math __micron_pragma_(GCC optimize("fp-contract=off"))
#define __micron_math_precise_end __micron_pop_options
#endif

namespace micron::math::__impl
{
template<class F>
concept binary_real = micron::is_floating_point_v<F> && (sizeof(F) == 4 || sizeof(F) == 8);

template<class T>
concept real_parameter = micron::is_arithmetic_v<T>;

template<class C>
concept contiguous_sample = requires(const C &values) {
  { values.cbegin() } -> micron::same_as<const typename C::value_type *>;
  values.size();
};

template<class C>
concept real_sample = contiguous_sample<C> && binary_real<typename C::value_type>;

template<class C>
concept writable_sample = real_sample<C> && requires(C &values) {
  { values.begin() } -> micron::same_as<typename C::value_type *>;
};

// Hosted fast-math startup can also enable hardware flushing of subnormals.
// Scope the change to the calling thread and preserve accrued exception flags.
struct gradual_underflow {
#if defined(__micron_fast_math) && (defined(__micron_x86_sse2) || defined(__micron_arm_neon))
#if defined(__micron_x86_sse2)
  static constexpr u32 mask = 0x8040;

  static u32
  read() noexcept
  {
    return __builtin_ia32_stmxcsr();
  }

  static void
  write(u32 flags) noexcept
  {
    __builtin_ia32_ldmxcsr(flags);
  }
#elif defined(__micron_arch_arm64)
  static constexpr u32 mask = 1u << 24;

  static u32
  read() noexcept
  {
    u64 flags;
    asm volatile("mrs %0, fpcr" : "=r"(flags) : : "memory");
    return u32(flags);
  }

  static void
  write(u32 flags) noexcept
  {
    asm volatile("msr fpcr, %0" : : "r"(u64(flags)) : "memory");
  }
#else
  static constexpr u32 mask = 1u << 24;

  static u32
  read() noexcept
  {
    u32 flags;
    asm volatile("vmrs %0, fpscr" : "=r"(flags) : : "memory");
    return flags;
  }

  static void
  write(u32 flags) noexcept
  {
    asm volatile("vmsr fpscr, %0" : : "r"(flags) : "memory");
  }
#endif
  u32 saved = 0;

  constexpr gradual_underflow() noexcept
  {
    if !consteval {
      const auto flags = read();
      saved = flags & mask;
      if ( saved ) write(flags & ~mask);
    }
  }

  constexpr ~gradual_underflow()
  {
    if ( saved ) write(read() | saved);
  }
#endif
};

template<class In, writable_sample Out, class Fn>
[[nodiscard]] constexpr bool
transform_sample(const In &input, Out &output, Fn fn) noexcept
{
  const usize n = input.size();
  if ( n > output.size() ) return false;
  [[maybe_unused]] const gradual_underflow fp{};
  const auto *src = input.cbegin();
  auto *dst = output.begin();
  for ( usize i = 0; i < n; ++i ) dst[i] = fn(src[i]);
  return true;
}
}      // namespace micron::math::__impl
