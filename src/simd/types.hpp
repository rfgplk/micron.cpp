#pragma once

#include "../bits/__arch.hpp"

// the native scalar tier handles MICRON_NO_SIMD, the generic arch tier, x86 below SSE2,
// or ARM without NEON. see bits/__arch.hpp
#if defined(__micron_arch_wasm_any)
#include "../bits/wasm/simd/types.hpp"
#elif defined(__micron_simd_generic)
#include "arch/types_generic.hpp"
#elif defined(__micron_arm_neon) && defined(__micron_arch_arm64)
#include "arch/types_arm64.hpp"
#elif defined(__micron_arm_neon) && defined(__micron_arch_arm32)
#include "arch/types_arm32.hpp"
#elif defined(__micron_arch_x86) || defined(__micron_arch_amd64)
#include "arch/types_amd64.hpp"
#else
#error "simd/types.hpp: no SIMD type backend matched. Build for x86_64/aarch64/armv7-a+NEON, or extend with a scalar fallback."
#endif

#if defined(__micron_arm_neon)
namespace micron::simd
{

template<typename T>
concept is_neon_simd_class = requires {
  typename T::bit_width;
  typename T::lane_width;
};

template<is_neon_simd_class T>
__attribute__((always_inline)) static inline typename T::bit_width
__r(T &v) noexcept
{
  return static_cast<typename T::bit_width>(v);
}

};      // namespace micron::simd
#endif

#if defined(__micron_arm_neon) || defined(__micron_x86_sse2)
namespace micron::simd
{

// Unsigned lanes give mullo its wraparound semantics even for signed packets.
// The compiler splits unsupported widths into narrower operations.
template<typename F, typename T, typename B>
inline T
__lane_product(T a, B b)
{
  if constexpr ( micron::is_floating_point_v<F> )
    return a * b;
  else {
    using U = micron::make_unsigned_t<F>;
    typedef U V __attribute__((vector_size(sizeof(T))));
    const V lhs = __builtin_bit_cast(V, a);
    if constexpr ( micron::is_same_v<T, B> )
      return __builtin_bit_cast(T, lhs * __builtin_bit_cast(V, b));
    else
      return __builtin_bit_cast(T, lhs * static_cast<U>(b));
  }
}

};      // namespace micron::simd
#endif

#if defined(__micron_x86_sse2)
namespace micron::simd
{

// Each PSHUFB control byte addresses its own 16-byte lane.
inline i128
__shuffle_bytes_128(i128 value, i128 mask) noexcept
{
#if defined(__micron_x86_ssse3)
  return _mm_shuffle_epi8(value, mask);
#else
  struct block {
    u8 data[16];
  };

  const block source = __builtin_bit_cast(block, value), control = __builtin_bit_cast(block, mask);
  block out;
  for ( usize i = 0; i < 16; ++i ) {
    const auto m = control.data[i];
    out.data[i] = (m & 0x80) ? 0 : source.data[m & 0x0f];
  }
  return __builtin_bit_cast(i128, out);
#endif
}

// i128's signed 64-bit lanes let the compiler lower these comparisons
// to SSE2 sequences on CPUs without PCMPEQQ or PCMPGTQ.
inline i128
__eq_i64(i128 a, i128 b) noexcept
{
  return __builtin_bit_cast(i128, a == b);
}

inline i128
__gt_i64(i128 a, i128 b) noexcept
{
  return __builtin_bit_cast(i128, a > b);
}

};      // namespace micron::simd
#endif
