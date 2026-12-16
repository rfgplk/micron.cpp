//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/__arch.hpp"

#if !defined(__micron_arch_arm64) && !defined(__micron_arch_arm32)
#error "__neon_aes.hpp included on a non-ARM build"
#endif

#if !defined(__ARM_FEATURE_AES) && !defined(__ARM_FEATURE_CRYPTO) && !defined(__micron_arm_aes)
#else

#if defined(__micron_arch_arm64)
#include "__vector_types_arm64.hpp"
#elif defined(__micron_arch_arm32)
#include "__vector_types_arm32.hpp"
#endif

namespace micron
{
namespace simd
{
namespace __bits
{

__micron_diagnostic_push __micron_diagnostic_ignored("-Wignored-attributes")
#define __inline_g [[gnu::always_inline, gnu::artificial]] static inline

#if defined(__micron_compiler_gcc)
#if defined(__micron_arch_arm32)
    // NOTE: aarch64 builtins __builtin_aarch64_crypto_aes* are not available on 32-bit targets
    __inline_g uint8x16_t vaeseq_u8(uint8x16_t d, uint8x16_t k) noexcept
{
  uint8x16_t r = d;
  __asm__("aese.8 %q0, %q1" : "+w"(r) : "w"(k));
  return r;
}

__inline_g uint8x16_t
vaesdq_u8(uint8x16_t d, uint8x16_t k) noexcept
{
  uint8x16_t r = d;
  __asm__("aesd.8 %q0, %q1" : "+w"(r) : "w"(k));
  return r;
}

__inline_g uint8x16_t
vaesmcq_u8(uint8x16_t d) noexcept
{
  uint8x16_t r;
  __asm__("aesmc.8 %q0, %q1" : "=w"(r) : "w"(d));
  return r;
}

__inline_g uint8x16_t
vaesimcq_u8(uint8x16_t d) noexcept
{
  uint8x16_t r;
  __asm__("aesimc.8 %q0, %q1" : "=w"(r) : "w"(d));
  return r;
}
#else       // arm64
    __inline_g uint8x16_t vaeseq_u8(uint8x16_t d, uint8x16_t k) noexcept
{
  return (uint8x16_t)__builtin_aarch64_crypto_aesev16qi_uuu(d, k);
}

__inline_g uint8x16_t
vaesdq_u8(uint8x16_t d, uint8x16_t k) noexcept
{
  return (uint8x16_t)__builtin_aarch64_crypto_aesdv16qi_uuu(d, k);
}

__inline_g uint8x16_t
vaesmcq_u8(uint8x16_t d) noexcept
{
  return (uint8x16_t)__builtin_aarch64_crypto_aesmcv16qi_uu(d);
}

__inline_g uint8x16_t
vaesimcq_u8(uint8x16_t d) noexcept
{
  return (uint8x16_t)__builtin_aarch64_crypto_aesimcv16qi_uu(d);
}
#endif      // arm32 vs arm64
#elif defined(__micron_compiler_clang)
    __inline_g uint8x16_t vaeseq_u8(uint8x16_t d, uint8x16_t k) noexcept
{
  return (uint8x16_t)__builtin_neon_vaeseq_u8((int8x16_t)d, (int8x16_t)k, 48);
  // return __builtin_neon_vaeseq_v(d, k, 48);
}

__inline_g uint8x16_t
vaesdq_u8(uint8x16_t d, uint8x16_t k) noexcept
{
  return (uint8x16_t)__builtin_neon_vaesdq_u8((int8x16_t)d, (int8x16_t)k, 48);
  // return __builtin_neon_vaesdq_v(d, k, 48);
}

__inline_g uint8x16_t
vaesmcq_u8(uint8x16_t d) noexcept
{
  return (uint8x16_t)__builtin_neon_vaesmcq_u8((int8x16_t)d, 48);
  // return __builtin_neon_vaesmcq_v(d, 48);
}

__inline_g uint8x16_t
vaesimcq_u8(uint8x16_t d) noexcept
{
  return (uint8x16_t)__builtin_neon_vaesimcq_u8((int8x16_t)d, 48);
  // return __builtin_neon_vaesimcq_v(d, 48);
}
#endif

#undef __inline_g

__micron_diagnostic_pop
};      // namespace __bits
};      // namespace simd
};      // namespace micron

#endif      // __ARM_FEATURE_AES
