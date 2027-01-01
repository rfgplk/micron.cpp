//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

// include the standalone header first to catch missing coefficient declarations
#define __packed __attribute__((__packed__))
#include "../../src/math/simd/log.hpp"

struct __packed packed_probe {
  u8 first;
  u32 second;
};

static_assert(sizeof(packed_probe) == 5);
#undef __packed

#if defined(__micron_math_packed) && !defined(__micron_simd_generic) && !defined(__micron_arch_wasm_any)
namespace coeff = micron::math::mkbits::coeff;
static_assert(sizeof(coeff::log_f32_data::__packed) == 10 * sizeof(f32));
static_assert(sizeof(coeff::log_f64_data::__packed) == 20 * sizeof(f64));

namespace v = micron::simd;
[[maybe_unused]] constexpr v::f128 (*log_f128)(v::f128) noexcept = micron::math::mk::log;
#if defined(__micron_x86_avx2) || defined(__micron_arch_arm64)
[[maybe_unused]] constexpr v::d128 (*log_d128)(v::d128) noexcept = micron::math::mk::log;
#endif
#if defined(__micron_x86_avx2)
[[maybe_unused]] constexpr v::f256 (*log_f256)(v::f256) noexcept = micron::math::mk::log;
[[maybe_unused]] constexpr v::d256 (*log_d256)(v::d256) noexcept = micron::math::mk::log;
#endif
#if defined(__micron_x86_avx512f)
[[maybe_unused]] constexpr v::f512 (*log_f512)(v::f512) noexcept = micron::math::mk::log;
[[maybe_unused]] constexpr v::d512 (*log_d512)(v::d512) noexcept = micron::math::mk::log;
#endif
#endif

int
main()
{
  return 0;
}
