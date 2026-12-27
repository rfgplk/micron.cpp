//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../namespace.hpp"

#include "../__bits/__asm_blocks_amd64.hpp"
#include "../__bits/__vec_ld.hpp"

namespace micron
{
namespace simd
{

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// memcpy - unaligned

template<typename T>
__attribute__((nonnull)) T *
memcpy128(T *__restrict dest, const T *__restrict src, const u64 count) noexcept
{
  static_assert(micron::is_trivially_copyable_v<T>, "memcpy128 requires trivially copyable type");

  auto *__restrict d = reinterpret_cast<u8 *>(dest);
  const auto *__restrict s = reinterpret_cast<const u8 *>(src);

  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 16;

  for ( u64 i = 0; i < n; i++ ) __bits::__block_copy_16(d + i * 16, s + i * 16);

  const u64 rem = bytes % 16;
  if ( rem ) {
    u8 tmp[16] = {};
    for ( u64 i = 0; i < rem; i++ ) tmp[i] = s[n * 16 + i];
    for ( u64 i = 0; i < rem; i++ ) d[n * 16 + i] = tmp[i];
  }

  return dest;
}

template<typename T>
__attribute__((nonnull)) T *
memcpy256(T *__restrict dest, const T *__restrict src, const u64 count) noexcept
{
  static_assert(micron::is_trivially_copyable_v<T>, "memcpy256 requires trivially copyable type");

  auto *__restrict d = reinterpret_cast<u8 *>(dest);
  const auto *__restrict s = reinterpret_cast<const u8 *>(src);

  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 32;

  for ( u64 i = 0; i < n; i++ ) __bits::__block_copy_32(d + i * 32, s + i * 32);

  const u64 rem = bytes % 32;
  if ( rem ) {
    u8 tmp[32] = {};
    for ( u64 i = 0; i < rem; i++ ) tmp[i] = s[n * 32 + i];
    for ( u64 i = 0; i < rem; i++ ) d[n * 32 + i] = tmp[i];
  }

  return dest;
}

template<typename T>
__attribute__((nonnull)) T *
memcpy512(T *__restrict dest, const T *__restrict src, const u64 count) noexcept
{
#if defined(__micron_x86_avx512f)
  static_assert(micron::is_trivially_copyable_v<T>, "memcpy512 requires trivially copyable type");

  auto *__restrict d = reinterpret_cast<u8 *>(dest);
  const auto *__restrict s = reinterpret_cast<const u8 *>(src);

  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 64;

  for ( u64 i = 0; i < n; i++ ) {
    i512 pkt = _mm512_loadu_si512(reinterpret_cast<const i512 *>(s + i * 64));
    _mm512_storeu_si512(reinterpret_cast<i512 *>(d + i * 64), pkt);
  }

  const u64 rem = bytes % 64;
  if ( rem ) {
    u8 tmp[64] = {};
    for ( u64 i = 0; i < rem; i++ ) tmp[i] = s[n * 64 + i];
    for ( u64 i = 0; i < rem; i++ ) d[n * 64 + i] = tmp[i];
  }

  return dest;
#else
  return memcpy256(dest, src, count);
#endif
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// memcpy - aligned

template<typename T>
__attribute__((nonnull)) T *
amemcpy128(T *__restrict dest, const T *__restrict src, const u64 count) noexcept
{
  static_assert(micron::is_trivially_copyable_v<T>, "amemcpy128 requires trivially copyable type");

  auto *__restrict d = reinterpret_cast<u8 *>(__builtin_assume_aligned(dest, 16));
  const auto *__restrict s = reinterpret_cast<const u8 *>(__builtin_assume_aligned(src, 16));

  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 16;

  for ( u64 i = 0; i < n; i++ ) __bits::__block_copy_16_a(d + i * 16, s + i * 16);

  const u64 rem = bytes % 16;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) d[n * 16 + i] = s[n * 16 + i];
  }

  return dest;
}

template<typename T>
__attribute__((nonnull)) T *
amemcpy256(T *__restrict dest, const T *__restrict src, const u64 count) noexcept
{
  static_assert(micron::is_trivially_copyable_v<T>, "amemcpy256 requires trivially copyable type");

  auto *__restrict d = reinterpret_cast<u8 *>(__builtin_assume_aligned(dest, 32));
  const auto *__restrict s = reinterpret_cast<const u8 *>(__builtin_assume_aligned(src, 32));

  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 32;

  for ( u64 i = 0; i < n; i++ ) __bits::__block_copy_32_a(d + i * 32, s + i * 32);

  const u64 rem = bytes % 32;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) d[n * 32 + i] = s[n * 32 + i];
  }

  return dest;
}

template<typename T>
__attribute__((nonnull)) T *
amemcpy512(T *__restrict dest, const T *__restrict src, const u64 count) noexcept
{
#if defined(__micron_x86_avx512f)
  static_assert(micron::is_trivially_copyable_v<T>, "amemcpy512 requires trivially copyable type");

  auto *__restrict d = reinterpret_cast<u8 *>(__builtin_assume_aligned(dest, 64));
  const auto *__restrict s = reinterpret_cast<const u8 *>(__builtin_assume_aligned(src, 64));

  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 64;

  for ( u64 i = 0; i < n; i++ ) {
    i512 pkt = _mm512_load_si512(reinterpret_cast<const i512 *>(s + i * 64));
    _mm512_store_si512(reinterpret_cast<i512 *>(d + i * 64), pkt);
  }

  const u64 rem = bytes % 64;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) d[n * 64 + i] = s[n * 64 + i];
  }

  return dest;
#else
  return amemcpy256(dest, src, count);
#endif
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// memcpy - non-temporal

template<typename T>
__attribute__((nonnull)) T *
ntmemcpy128(T *__restrict dest, const T *__restrict src, const u64 count) noexcept
{
  static_assert(micron::is_trivially_copyable_v<T>, "ntmemcpy128 requires trivially copyable type");

  auto *__restrict d = reinterpret_cast<u8 *>(__builtin_assume_aligned(dest, 16));
  const auto *__restrict s = reinterpret_cast<const u8 *>(src);

  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 16;

  for ( u64 i = 0; i < n; i++ ) __bits::__block_copy_16_nt(d + i * 16, s + i * 16);

  _mm_sfence();

  const u64 rem = bytes % 16;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) d[n * 16 + i] = s[n * 16 + i];
  }

  return dest;
}

template<typename T>
__attribute__((nonnull)) T *
ntmemcpy256(T *__restrict dest, const T *__restrict src, const u64 count) noexcept
{
  static_assert(micron::is_trivially_copyable_v<T>, "ntmemcpy256 requires trivially copyable type");

  auto *__restrict d = reinterpret_cast<u8 *>(__builtin_assume_aligned(dest, 32));
  const auto *__restrict s = reinterpret_cast<const u8 *>(src);

  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 32;

  for ( u64 i = 0; i < n; i++ ) __bits::__block_copy_32_nt(d + i * 32, s + i * 32);

  _mm_sfence();

  const u64 rem = bytes % 32;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) d[n * 32 + i] = s[n * 32 + i];
  }

  return dest;
}

template<typename T>
__attribute__((nonnull)) T *
ntmemcpy512(T *__restrict dest, const T *__restrict src, const u64 count) noexcept
{
#if defined(__micron_x86_avx512f)
  static_assert(micron::is_trivially_copyable_v<T>, "ntmemcpy512 requires trivially copyable type");

  auto *__restrict d = reinterpret_cast<u8 *>(__builtin_assume_aligned(dest, 64));
  const auto *__restrict s = reinterpret_cast<const u8 *>(src);

  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 64;

  for ( u64 i = 0; i < n; i++ ) {
    i512 pkt = _mm512_loadu_si512(reinterpret_cast<const i512 *>(s + i * 64));
    _mm512_stream_si512(reinterpret_cast<i512 *>(d + i * 64), pkt);
  }

  _mm_sfence();

  const u64 rem = bytes % 64;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) d[n * 64 + i] = s[n * 64 + i];
  }

  return dest;
#else
  return ntmemcpy256(dest, src, count);
#endif
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// memcpy - reference variants

template<typename F, typename D>
F &
rmemcpy128(F &__restrict dest, const D &__restrict src, const u64 cnt) noexcept
{
  const u64 n = (cnt * sizeof(D)) / sizeof(i128);
  auto *__restrict d = reinterpret_cast<u8 *>(&dest);
  const auto *__restrict s = reinterpret_cast<const u8 *>(&src);
  for ( u64 i = 0; i < n; i++ ) __bits::__block_copy_16(d + i * 16, s + i * 16);
  const u64 rem = (cnt * sizeof(D)) % 16;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) d[n * 16 + i] = s[n * 16 + i];
  }
  return dest;
}

template<typename F, typename D>
F &
rmemcpy256(F &__restrict dest, const D &__restrict src, const u64 cnt) noexcept
{
  const u64 n = (cnt * sizeof(D)) / sizeof(i256);
  auto *__restrict d = reinterpret_cast<u8 *>(&dest);
  const auto *__restrict s = reinterpret_cast<const u8 *>(&src);
  for ( u64 i = 0; i < n; i++ ) __bits::__block_copy_32(d + i * 32, s + i * 32);
  const u64 rem = (cnt * sizeof(D)) % 32;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) d[n * 32 + i] = s[n * 32 + i];
  }
  return dest;
}

template<typename F, typename D>
F &
rmemcpy512(F &__restrict dest, const D &__restrict src, const u64 cnt) noexcept
{
#if defined(__micron_x86_avx512f)
  const u64 n = (cnt * sizeof(D)) / sizeof(i512);
  auto *__restrict d = reinterpret_cast<u8 *>(&dest);
  const auto *__restrict s = reinterpret_cast<const u8 *>(&src);
  for ( u64 i = 0; i < n; i++ ) {
    i512 pkt = _mm512_loadu_si512(reinterpret_cast<const i512 *>(s + i * 64));
    _mm512_storeu_si512(reinterpret_cast<i512 *>(d + i * 64), pkt);
  }
  const u64 rem = (cnt * sizeof(D)) % 64;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) d[n * 64 + i] = s[n * 64 + i];
  }
  return dest;
#else
  return rmemcpy256(dest, src, cnt);
#endif
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// memmove - unaligned

template<typename T>
__attribute__((nonnull)) T *
memmove128(T *dest, const T *src, const u64 count) noexcept
{
  static_assert(micron::is_trivially_copyable_v<T>, "memmove128 requires trivially copyable type");

  auto *d = reinterpret_cast<u8 *>(dest);
  const auto *s = reinterpret_cast<const u8 *>(src);
  const u64 bytes = count * sizeof(T);

  if ( d == s || bytes == 0 ) return dest;

  if ( d < s || d >= s + bytes ) {
    // non-overlapping or dest is before src: forward copy
    const u64 n = bytes / 16;
    for ( u64 i = 0; i < n; i++ ) __bits::__block_move_16(d + i * 16, s + i * 16);
    const u64 rem = bytes % 16;
    if ( rem ) {
      for ( u64 i = 0; i < rem; i++ ) d[n * 16 + i] = s[n * 16 + i];
    }
  } else {
    // overlapping: dest is after src, must copy backward to avoid clobbering
    const u64 n = bytes / 16;
    const u64 rem = bytes % 16;
    if ( rem ) {
      for ( u64 i = rem; i > 0; i-- ) d[n * 16 + i - 1] = s[n * 16 + i - 1];
    }
    for ( u64 i = n; i > 0; i-- ) __bits::__block_move_16(d + (i - 1) * 16, s + (i - 1) * 16);
  }

  return dest;
}

template<typename T>
__attribute__((nonnull)) T *
memmove256(T *dest, const T *src, const u64 count) noexcept
{
  static_assert(micron::is_trivially_copyable_v<T>, "memmove256 requires trivially copyable type");

  auto *d = reinterpret_cast<u8 *>(dest);
  const auto *s = reinterpret_cast<const u8 *>(src);
  const u64 bytes = count * sizeof(T);

  if ( d == s || bytes == 0 ) return dest;

  if ( d < s || d >= s + bytes ) {
    const u64 n = bytes / 32;
    for ( u64 i = 0; i < n; i++ ) __bits::__block_move_32(d + i * 32, s + i * 32);
    const u64 rem = bytes % 32;
    if ( rem ) {
      for ( u64 i = 0; i < rem; i++ ) d[n * 32 + i] = s[n * 32 + i];
    }
  } else {
    // overlapping backward path: use __block_move_32 (no __restrict)
    const u64 n = bytes / 32;
    const u64 rem = bytes % 32;
    if ( rem ) {
      for ( u64 i = rem; i > 0; i-- ) d[n * 32 + i - 1] = s[n * 32 + i - 1];
    }
    for ( u64 i = n; i > 0; i-- ) __bits::__block_move_32(d + (i - 1) * 32, s + (i - 1) * 32);
  }

  return dest;
}

template<typename T>
__attribute__((nonnull)) T *
memmove512(T *dest, const T *src, const u64 count) noexcept
{
#if defined(__micron_x86_avx512f)
  static_assert(micron::is_trivially_copyable_v<T>, "memmove512 requires trivially copyable type");

  auto *d = reinterpret_cast<u8 *>(dest);
  const auto *s = reinterpret_cast<const u8 *>(src);
  const u64 bytes = count * sizeof(T);

  if ( d == s || bytes == 0 ) return dest;

  if ( d < s || d >= s + bytes ) {
    const u64 n = bytes / 64;
    for ( u64 i = 0; i < n; i++ ) {
      i512 pkt = _mm512_loadu_si512(reinterpret_cast<const i512 *>(s + i * 64));
      _mm512_storeu_si512(reinterpret_cast<i512 *>(d + i * 64), pkt);
    }
    const u64 rem = bytes % 64;
    if ( rem ) {
      for ( u64 i = 0; i < rem; i++ ) d[n * 64 + i] = s[n * 64 + i];
    }
  } else {
    const u64 n = bytes / 64;
    const u64 rem = bytes % 64;
    if ( rem ) {
      for ( u64 i = rem; i > 0; i-- ) d[n * 64 + i - 1] = s[n * 64 + i - 1];
    }
    for ( u64 i = n; i > 0; i-- ) {
      i512 pkt = _mm512_loadu_si512(reinterpret_cast<const i512 *>(s + (i - 1) * 64));
      _mm512_storeu_si512(reinterpret_cast<i512 *>(d + (i - 1) * 64), pkt);
    }
  }

  return dest;
#else
  return memmove256(dest, src, count);
#endif
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// memmove - aligned variants

template<typename T>
__attribute__((nonnull)) T *
amemmove128(T *dest, const T *src, const u64 count) noexcept
{
  static_assert(micron::is_trivially_copyable_v<T>, "amemmove128 requires trivially copyable type");

  auto *d = reinterpret_cast<u8 *>(__builtin_assume_aligned(dest, 16));
  const auto *s = reinterpret_cast<const u8 *>(__builtin_assume_aligned(src, 16));
  const u64 bytes = count * sizeof(T);

  if ( d == s || bytes == 0 ) return dest;

  if ( d < s || d >= s + bytes ) {
    const u64 n = bytes / 16;
    for ( u64 i = 0; i < n; i++ ) __bits::__block_copy_16_a(d + i * 16, s + i * 16);
    const u64 rem = bytes % 16;
    if ( rem ) {
      for ( u64 i = 0; i < rem; i++ ) d[n * 16 + i] = s[n * 16 + i];
    }
  } else {
    // overlapping backward path: __block_move_16 (no __restrict)
    const u64 n = bytes / 16;
    const u64 rem = bytes % 16;
    if ( rem ) {
      for ( u64 i = rem; i > 0; i-- ) d[n * 16 + i - 1] = s[n * 16 + i - 1];
    }
    for ( u64 i = n; i > 0; i-- ) __bits::__block_move_16(d + (i - 1) * 16, s + (i - 1) * 16);
  }

  return dest;
}

template<typename T>
__attribute__((nonnull)) T *
amemmove256(T *dest, const T *src, const u64 count) noexcept
{
  static_assert(micron::is_trivially_copyable_v<T>, "amemmove256 requires trivially copyable type");

  auto *d = reinterpret_cast<u8 *>(__builtin_assume_aligned(dest, 32));
  const auto *s = reinterpret_cast<const u8 *>(__builtin_assume_aligned(src, 32));
  const u64 bytes = count * sizeof(T);

  if ( d == s || bytes == 0 ) return dest;

  if ( d < s || d >= s + bytes ) {
    const u64 n = bytes / 32;
    for ( u64 i = 0; i < n; i++ ) __bits::__block_copy_32_a(d + i * 32, s + i * 32);
    const u64 rem = bytes % 32;
    if ( rem ) {
      for ( u64 i = 0; i < rem; i++ ) d[n * 32 + i] = s[n * 32 + i];
    }
  } else {
    const u64 n = bytes / 32;
    const u64 rem = bytes % 32;
    if ( rem ) {
      for ( u64 i = rem; i > 0; i-- ) d[n * 32 + i - 1] = s[n * 32 + i - 1];
    }
    for ( u64 i = n; i > 0; i-- ) __bits::__block_move_32(d + (i - 1) * 32, s + (i - 1) * 32);
  }

  return dest;
}

template<typename T>
__attribute__((nonnull)) T *
amemmove512(T *dest, const T *src, const u64 count) noexcept
{
#if defined(__micron_x86_avx512f)
  static_assert(micron::is_trivially_copyable_v<T>, "amemmove512 requires trivially copyable type");

  auto *d = reinterpret_cast<u8 *>(__builtin_assume_aligned(dest, 64));
  const auto *s = reinterpret_cast<const u8 *>(__builtin_assume_aligned(src, 64));
  const u64 bytes = count * sizeof(T);

  if ( d == s || bytes == 0 ) return dest;

  if ( d < s || d >= s + bytes ) {
    const u64 n = bytes / 64;
    for ( u64 i = 0; i < n; i++ ) {
      i512 pkt = _mm512_load_si512(reinterpret_cast<const i512 *>(s + i * 64));
      _mm512_store_si512(reinterpret_cast<i512 *>(d + i * 64), pkt);
    }
    const u64 rem = bytes % 64;
    if ( rem ) {
      for ( u64 i = 0; i < rem; i++ ) d[n * 64 + i] = s[n * 64 + i];
    }
  } else {
    const u64 n = bytes / 64;
    const u64 rem = bytes % 64;
    if ( rem ) {
      for ( u64 i = rem; i > 0; i-- ) d[n * 64 + i - 1] = s[n * 64 + i - 1];
    }
    for ( u64 i = n; i > 0; i-- ) {
      i512 pkt = _mm512_load_si512(reinterpret_cast<const i512 *>(s + (i - 1) * 64));
      _mm512_store_si512(reinterpret_cast<i512 *>(d + (i - 1) * 64), pkt);
    }
  }

  return dest;
#else
  return amemmove256(dest, src, count);
#endif
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// memset - unaligned

template<typename T>
__attribute__((nonnull)) T *
memset128(T *__restrict src, const u8 in, const u64 count) noexcept
{
  auto *s = reinterpret_cast<u8 *>(src);
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 16;

  const i128 v = __bits::__broadcast_byte_16(in);

  for ( u64 i = 0; i < n; i++ ) __bits::__block_set_16(s + i * 16, v);

  const u64 rem = bytes % 16;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) s[n * 16 + i] = in;
  }

  return src;
}

#if defined(__micron_x86_avx2)
__attribute__((nonnull)) inline u8 *__memset_bulk(u8 *__restrict d, u8 v, u64 n) noexcept;
#endif

template<typename T>
__attribute__((nonnull)) T *
memset256(T *__restrict src, const u8 in, const u64 count) noexcept
{
  auto *s = reinterpret_cast<u8 *>(src);
  const u64 bytes = count * sizeof(T);
#if defined(__micron_x86_avx2)
  if ( bytes >= 512 ) {
    __memset_bulk(s, in, bytes);
    return src;
  }
#endif
  if ( bytes < 32 ) return memset128(src, in, count);
  const auto v = __bits::__broadcast_byte_32(in);
  u64 i = 0;
  for ( ; bytes - i >= 32; i += 32 ) __bits::__block_set_32(s + i, v);
  if ( __builtin_constant_p(bytes) && bytes % 32 <= 8 ) {
    for ( ; i < bytes; ++i ) s[i] = in;
  } else if ( i < bytes ) {
    __bits::__block_set_32(s + bytes - 32, v);
  }
  return src;
}

template<typename T>
__attribute__((nonnull)) T *
memset512(T *__restrict src, const u8 in, const u64 count) noexcept
{
#if defined(__micron_x86_avx512f)
  auto *s = reinterpret_cast<u8 *>(src);
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 64;

  const i512 v = _mm512_set1_epi8(static_cast<char>(in));

  for ( u64 i = 0; i < n; i++ ) _mm512_storeu_si512(reinterpret_cast<i512 *>(s + i * 64), v);

  const u64 rem = bytes % 64;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) s[n * 64 + i] = in;
  }

  return src;
#else
  return memset256(src, in, count);
#endif
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// memset - aligned

template<typename T>
__attribute__((nonnull)) T *
amemset128(T *__restrict src, const u8 in, const u64 count) noexcept
{
  auto *s = reinterpret_cast<u8 *>(__builtin_assume_aligned(src, 16));
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 16;

  const i128 v = __bits::__broadcast_byte_16(in);

  for ( u64 i = 0; i < n; i++ ) __bits::__block_set_16_a(s + i * 16, v);

  const u64 rem = bytes % 16;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) s[n * 16 + i] = in;
  }

  return src;
}

template<typename T>
__attribute__((nonnull)) T *
amemset256(T *__restrict src, const u8 in, const u64 count) noexcept
{
  return memset256(static_cast<T *>(__builtin_assume_aligned(src, 32)), in, count);
}

template<typename T>
__attribute__((nonnull)) T *
amemset512(T *__restrict src, const u8 in, const u64 count) noexcept
{
#if defined(__micron_x86_avx512f)
  auto *s = reinterpret_cast<u8 *>(__builtin_assume_aligned(src, 64));
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 64;

  const i512 v = _mm512_set1_epi8(static_cast<char>(in));

  for ( u64 i = 0; i < n; i++ ) _mm512_storeu_si512(reinterpret_cast<i512 *>(s + i * 64), v);

  const u64 rem = bytes % 64;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) s[n * 64 + i] = in;
  }

  return src;
#else
  return amemset256(src, in, count);
#endif
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// memset - non-temporal

template<typename T>
__attribute__((nonnull)) T *
ntmemset128(T *__restrict src, const u8 in, const u64 count) noexcept
{
  auto *s = reinterpret_cast<u8 *>(__builtin_assume_aligned(src, 16));
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 16;

  const i128 v = __bits::__broadcast_byte_16(in);

  for ( u64 i = 0; i < n; i++ ) __bits::__block_set_16_nt(s + i * 16, v);

  _mm_sfence();

  const u64 rem = bytes % 16;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) s[n * 16 + i] = in;
  }

  return src;
}

template<typename T>
__attribute__((nonnull)) T *
ntmemset256(T *__restrict src, const u8 in, const u64 count) noexcept
{
  auto *s = reinterpret_cast<u8 *>(__builtin_assume_aligned(src, 32));
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 32;

  const auto v = __bits::__broadcast_byte_32(in);

  for ( u64 i = 0; i < n; i++ ) __bits::__block_set_32_nt(s + i * 32, v);

  _mm_sfence();

  const u64 rem = bytes % 32;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) s[n * 32 + i] = in;
  }

  return src;
}

template<typename T>
__attribute__((nonnull)) T *
ntmemset512(T *__restrict src, const u8 in, const u64 count) noexcept
{
#if defined(__micron_x86_avx512f)
  auto *s = reinterpret_cast<u8 *>(__builtin_assume_aligned(src, 64));
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 64;

  const i512 v = _mm512_set1_epi8(static_cast<char>(in));

  for ( u64 i = 0; i < n; i++ ) _mm512_stream_si512(reinterpret_cast<i512 *>(s + i * 64), v);

  _mm_sfence();

  const u64 rem = bytes % 64;
  if ( rem ) {
    for ( u64 i = 0; i < rem; i++ ) s[n * 64 + i] = in;
  }

  return src;
#else
  return ntmemset256(src, in, count);
#endif
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// memcmp - unaligned

template<typename T>
__attribute__((nonnull)) i64
memcmp128(const T *__restrict src, const T *__restrict dest, const u64 count) noexcept
{
  const auto *s = reinterpret_cast<const u8 *>(src);
  const auto *d = reinterpret_cast<const u8 *>(dest);
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 16;

  for ( u64 i = 0; i < n; i++ ) {
    const u32 mask = __bits::__block_neq_mask_16(s + i * 16, d + i * 16);
    if ( mask ) {
      const u64 idx = i * 16 + static_cast<u64>(__builtin_ctz(static_cast<unsigned int>(mask)));
      return static_cast<i64>(static_cast<unsigned>(s[idx])) - static_cast<i64>(static_cast<unsigned>(d[idx]));
    }
  }

  const u64 rem = bytes % 16;
  if ( rem ) {
    const u64 base = n * 16;
    for ( u64 i = 0; i < rem; i++ )
      if ( s[base + i] != d[base + i] )
        return static_cast<i64>(static_cast<unsigned>(s[base + i])) - static_cast<i64>(static_cast<unsigned>(d[base + i]));
  }

  return 0;
}

template<typename T>
__attribute__((nonnull, always_inline)) inline i64
memcmp256(const T *__restrict src, const T *__restrict dest, const u64 count) noexcept
{
  const auto *s = reinterpret_cast<const u8 *>(src);
  const auto *d = reinterpret_cast<const u8 *>(dest);
  const u64 bytes = count * sizeof(T);
  if ( bytes < 32 ) return memcmp128(src, dest, count);
  auto difference = [&](u64 offset, u32 mask) -> i64 {
    const auto pos = offset + static_cast<u64>(__builtin_ctz(mask));
    return static_cast<i64>(s[pos]) - d[pos];
  };

  u64 i = 0;
#if defined(__micron_x86_avx2)
  auto equal = [&](u64 pos) {
    return _mm256_cmpeq_epi8(_mm256_loadu_si256(reinterpret_cast<const __bits::__m256i_u *>(s + pos)),
                             _mm256_loadu_si256(reinterpret_cast<const __bits::__m256i_u *>(d + pos)));
  };
  auto different = [](i256 v) { return ~static_cast<u32>(_mm256_movemask_epi8(v)); };
  if ( const u32 mask = different(equal(0)) ) return difference(0, mask);
  i = 32;
  // Test 128 bytes with one movemask. Only a mismatch needs the individual packet masks.
  for ( ; bytes - i >= 128; i += 128 ) {
    const auto a = equal(i), b = equal(i + 32), c = equal(i + 64), e = equal(i + 96);
    if ( different((a & b) & (c & e)) ) {
      if ( const u32 mask = different(a) ) return difference(i, mask);
      if ( const u32 mask = different(b) ) return difference(i + 32, mask);
      if ( const u32 mask = different(c) ) return difference(i + 64, mask);
      return difference(i + 96, different(e));
    }
  }
#endif
  for ( ; bytes - i >= 32; i += 32 ) {
    if ( const u32 mask = __bits::__block_neq_mask_32(s + i, d + i) ) return difference(i, mask);
  }
  if ( i != bytes ) {
    // All overlapping bytes in this final packet have already compared equal.
    const u64 tail = bytes - 32;
    if ( const u32 mask = __bits::__block_neq_mask_32(s + tail, d + tail) ) return difference(tail, mask);
  }
  return 0;
}

template<typename T>
__attribute__((nonnull)) i64
memcmp512(const T *__restrict src, const T *__restrict dest, const u64 count) noexcept
{
#if defined(__micron_x86_avx512bw)
  const auto *s = reinterpret_cast<const u8 *>(src);
  const auto *d = reinterpret_cast<const u8 *>(dest);
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 64;

  for ( u64 i = 0; i < n; i++ ) {
    i512 va = _mm512_loadu_si512(reinterpret_cast<const i512 *>(s + i * 64));
    i512 vb = _mm512_loadu_si512(reinterpret_cast<const i512 *>(d + i * 64));
    u64 mask = _mm512_cmpeq_epi8_mask(va, vb);
    if ( mask != ~static_cast<u64>(0) ) {
      const u64 idx = i * 64 + static_cast<u64>(__builtin_ctzll(~mask));
      return static_cast<i64>(s[idx]) - d[idx];
    }
  }

  const u64 rem = bytes % 64;
  if ( rem ) {
    const u64 base = n * 64;
    for ( u64 i = 0; i < rem; i++ )
      if ( s[base + i] != d[base + i] )
        return static_cast<i64>(static_cast<unsigned>(s[base + i])) - static_cast<i64>(static_cast<unsigned>(d[base + i]));
  }

  return 0;
#else
  return memcmp256(src, dest, count);
#endif
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// memcmp - aligned

template<typename T>
__attribute__((nonnull)) i64
amemcmp128(const T *__restrict src, const T *__restrict dest, const u64 count) noexcept
{
  const auto *s = reinterpret_cast<const u8 *>(__builtin_assume_aligned(src, 16));
  const auto *d = reinterpret_cast<const u8 *>(__builtin_assume_aligned(dest, 16));
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 16;

  for ( u64 i = 0; i < n; i++ ) {
    const u32 mask = __bits::__block_neq_mask_16(s + i * 16, d + i * 16);
    if ( mask ) {
      const u64 idx = i * 16 + static_cast<u64>(__builtin_ctz(static_cast<unsigned int>(mask)));
      return static_cast<i64>(static_cast<unsigned>(s[idx])) - static_cast<i64>(static_cast<unsigned>(d[idx]));
    }
  }

  const u64 rem = bytes % 16;
  if ( rem ) {
    const u64 base = n * 16;
    for ( u64 i = 0; i < rem; i++ )
      if ( s[base + i] != d[base + i] )
        return static_cast<i64>(static_cast<unsigned>(s[base + i])) - static_cast<i64>(static_cast<unsigned>(d[base + i]));
  }

  return 0;
}

template<typename T>
__attribute__((nonnull, always_inline)) inline i64
amemcmp256(const T *__restrict src, const T *__restrict dest, const u64 count) noexcept
{
  return memcmp256(static_cast<const T *>(__builtin_assume_aligned(src, 32)), static_cast<const T *>(__builtin_assume_aligned(dest, 32)),
                   count);
}

template<typename T>
__attribute__((nonnull)) i64
amemcmp512(const T *__restrict src, const T *__restrict dest, const u64 count) noexcept
{
#if defined(__micron_x86_avx512bw)
  const auto *s = reinterpret_cast<const u8 *>(__builtin_assume_aligned(src, 64));
  const auto *d = reinterpret_cast<const u8 *>(__builtin_assume_aligned(dest, 64));
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 64;

  for ( u64 i = 0; i < n; i++ ) {
    i512 va = _mm512_load_si512(reinterpret_cast<const i512 *>(s + i * 64));
    i512 vb = _mm512_load_si512(reinterpret_cast<const i512 *>(d + i * 64));
    u64 mask = _mm512_cmpeq_epi8_mask(va, vb);
    if ( mask != ~static_cast<u64>(0) ) {
      const u64 idx = i * 64 + static_cast<u64>(__builtin_ctzll(~mask));
      return static_cast<i64>(s[idx]) - d[idx];
    }
  }

  const u64 rem = bytes % 64;
  if ( rem ) {
    const u64 base = n * 64;
    for ( u64 i = 0; i < rem; i++ )
      if ( s[base + i] != d[base + i] )
        return static_cast<i64>(static_cast<unsigned>(s[base + i])) - static_cast<i64>(static_cast<unsigned>(d[base + i]));
  }

  return 0;
#else
  return amemcmp256(src, dest, count);
#endif
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// wordset - splat a u64 across the buffer (bytes count, not word count)

__attribute__((nonnull)) static inline u8 *
wordset128(u8 *__restrict src, const u64 in, const u64 bytes) noexcept
{
  const u64 n = bytes / 16;
  const __m128i v = __bits::__broadcast_word_16(in);
  for ( u64 i = 0; i < n; i++ ) __bits::__block_set_16(src + i * 16, v);
  const u64 rem = bytes % 16;
  if ( rem ) {
    u8 buf[16];
    __bits::__block_set_16(buf, v);
    for ( u64 i = 0; i < rem; i++ ) src[n * 16 + i] = buf[i];
  }
  return src;
}

__attribute__((nonnull)) static inline u8 *
wordset256(u8 *__restrict src, const u64 in, const u64 bytes) noexcept
{
  const u64 n = bytes / 32;
  const auto v = __bits::__broadcast_word_32(in);
  for ( u64 i = 0; i < n; i++ ) __bits::__block_set_32(src + i * 32, v);
  const u64 rem = bytes % 32;
  if ( rem ) {
    u8 buf[32];
    __bits::__block_set_32(buf, v);
    for ( u64 i = 0; i < rem; i++ ) src[n * 32 + i] = buf[i];
  }
  return src;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// memchr - byte search

template<typename T>
__attribute__((nonnull)) T *
memchr128(const T *src, u8 c, const u64 count) noexcept
{
  const auto *p = reinterpret_cast<const u8 *>(src);
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 16;

  for ( u64 i = 0; i < n; i++ ) {
    const u32 m = __bits::__block_eq_mask_16(p + i * 16, c);
    if ( m ) return const_cast<T *>(reinterpret_cast<const T *>(p + i * 16 + __builtin_ctz(m)));
  }

  const u64 base = n * 16;
  const u64 rem = bytes % 16;
  for ( u64 i = 0; i < rem; i++ )
    if ( p[base + i] == c ) return const_cast<T *>(reinterpret_cast<const T *>(p + base + i));

  return nullptr;
}

template<typename T>
__attribute__((nonnull)) T *
memchr256(const T *src, u8 c, const u64 count) noexcept
{
  const auto *p = reinterpret_cast<const u8 *>(src);
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 32;

  for ( u64 i = 0; i < n; i++ ) {
    const u32 m = __bits::__block_eq_mask_32(p + i * 32, c);
    if ( m ) return const_cast<T *>(reinterpret_cast<const T *>(p + i * 32 + __builtin_ctz(m)));
  }

  const u64 base = n * 32;
  const u64 rem = bytes % 32;
  for ( u64 i = 0; i < rem; i++ )
    if ( p[base + i] == c ) return const_cast<T *>(reinterpret_cast<const T *>(p + base + i));

  return nullptr;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// memrchr - reverse byte search

template<typename T>
__attribute__((nonnull)) T *
memrchr128(const T *src, u8 c, const u64 count) noexcept
{
  const auto *p = reinterpret_cast<const u8 *>(src);
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 16;
  const u64 rem = bytes % 16;
  const u64 base = n * 16;

  for ( u64 i = rem; i > 0; i-- )
    if ( p[base + i - 1] == c ) return const_cast<T *>(reinterpret_cast<const T *>(p + base + i - 1));

  for ( u64 i = n; i > 0; i-- ) {
    const u32 m = __bits::__block_eq_mask_16(p + (i - 1) * 16, c);
    if ( m ) {
      const u32 hi = static_cast<u32>(31 - __builtin_clz(static_cast<unsigned int>(m)));
      return const_cast<T *>(reinterpret_cast<const T *>(p + (i - 1) * 16 + hi));
    }
  }

  return nullptr;
}

template<typename T>
__attribute__((nonnull)) T *
memrchr256(const T *src, u8 c, const u64 count) noexcept
{
  const auto *p = reinterpret_cast<const u8 *>(src);
  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 32;
  const u64 rem = bytes % 32;
  const u64 base = n * 32;

  for ( u64 i = rem; i > 0; i-- )
    if ( p[base + i - 1] == c ) return const_cast<T *>(reinterpret_cast<const T *>(p + base + i - 1));

  for ( u64 i = n; i > 0; i-- ) {
    const u32 m = __bits::__block_eq_mask_32(p + (i - 1) * 32, c);
    if ( m ) {
      const u32 hi = static_cast<u32>(31 - __builtin_clz(static_cast<unsigned int>(m)));
      return const_cast<T *>(reinterpret_cast<const T *>(p + (i - 1) * 32 + hi));
    }
  }

  return nullptr;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// mempcpy - memcpy returning d + n

template<typename T>
__attribute__((nonnull)) T *
mempcpy128(T *__restrict dest, const T *__restrict src, const u64 count) noexcept
{
  static_assert(micron::is_trivially_copyable_v<T>, "mempcpy128 requires trivially copyable type");

  auto *__restrict d = reinterpret_cast<u8 *>(dest);
  const auto *__restrict s = reinterpret_cast<const u8 *>(src);

  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 16;

  for ( u64 i = 0; i < n; i++ ) __bits::__block_copy_16(d + i * 16, s + i * 16);

  const u64 rem = bytes % 16;
  if ( rem ) {
    u8 tmp[16] = {};
    for ( u64 i = 0; i < rem; i++ ) tmp[i] = s[n * 16 + i];
    for ( u64 i = 0; i < rem; i++ ) d[n * 16 + i] = tmp[i];
  }

  return reinterpret_cast<T *>(d + bytes);
}

template<typename T>
__attribute__((nonnull)) T *
mempcpy256(T *__restrict dest, const T *__restrict src, const u64 count) noexcept
{
  static_assert(micron::is_trivially_copyable_v<T>, "mempcpy256 requires trivially copyable type");

  auto *__restrict d = reinterpret_cast<u8 *>(dest);
  const auto *__restrict s = reinterpret_cast<const u8 *>(src);

  const u64 bytes = count * sizeof(T);
  const u64 n = bytes / 32;

  for ( u64 i = 0; i < n; i++ ) __bits::__block_copy_32(d + i * 32, s + i * 32);

  const u64 rem = bytes % 32;
  if ( rem ) {
    u8 tmp[32] = {};
    for ( u64 i = 0; i < rem; i++ ) tmp[i] = s[n * 32 + i];
    for ( u64 i = 0; i < rem; i++ ) d[n * 32 + i] = tmp[i];
  }

  return reinterpret_cast<T *>(d + bytes);
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// memmem

template<typename T>
T *
memmem128(const T *hay, const u64 hlen, const T *nee, const u64 nlen) noexcept
{
  const auto *h = reinterpret_cast<const u8 *>(hay);
  const auto *ne = reinterpret_cast<const u8 *>(nee);
  const u64 hbytes = hlen * sizeof(T);
  const u64 nbytes = nlen * sizeof(T);

  if ( nbytes == 0 ) return const_cast<T *>(hay);
  if ( nbytes > hbytes ) return nullptr;

  const u64 limit = hbytes - nbytes + 1;
  const u8 first = ne[0];

  u64 i = 0;
  while ( i + 16 <= limit ) {
    const u32 m = __bits::__block_eq_mask_16(h + i, first);
    if ( m ) {
      u32 mm = m;
      while ( mm ) {
        const u32 off = static_cast<u32>(__builtin_ctz(static_cast<unsigned int>(mm)));
        const u64 cand = i + off;
        if ( cand >= limit ) return nullptr;
        if ( nbytes == 1 ) return const_cast<T *>(reinterpret_cast<const T *>(h + cand));
        bool match = true;
        u64 j = 1;
        while ( j + 16 <= nbytes ) {
          if ( __bits::__block_neq_mask_16(h + cand + j, ne + j) ) {
            match = false;
            break;
          }
          j += 16;
        }
        if ( match ) {
          for ( ; j < nbytes; j++ )
            if ( h[cand + j] != ne[j] ) {
              match = false;
              break;
            }
        }
        if ( match ) return const_cast<T *>(reinterpret_cast<const T *>(h + cand));
        mm &= mm - 1u;
      }
    }
    i += 16;
  }

  for ( ; i < limit; i++ ) {
    if ( h[i] != first ) continue;
    bool match = true;
    for ( u64 j = 1; j < nbytes; j++ )
      if ( h[i + j] != ne[j] ) {
        match = false;
        break;
      }
    if ( match ) return const_cast<T *>(reinterpret_cast<const T *>(h + i));
  }

  return nullptr;
}

template<typename T>
T *
memmem256(const T *hay, const u64 hlen, const T *nee, const u64 nlen) noexcept
{
  const auto *h = reinterpret_cast<const u8 *>(hay);
  const auto *ne = reinterpret_cast<const u8 *>(nee);
  const u64 hbytes = hlen * sizeof(T);
  const u64 nbytes = nlen * sizeof(T);

  if ( nbytes == 0 ) return const_cast<T *>(hay);
  if ( nbytes > hbytes ) return nullptr;

  const u64 limit = hbytes - nbytes + 1;
  const u8 first = ne[0];

  u64 i = 0;
  while ( i + 32 <= limit ) {
    const u32 m = __bits::__block_eq_mask_32(h + i, first);
    if ( m ) {
      u32 mm = m;
      while ( mm ) {
        const u32 off = static_cast<u32>(__builtin_ctz(static_cast<unsigned int>(mm)));
        const u64 cand = i + off;
        if ( cand >= limit ) return nullptr;
        if ( nbytes == 1 ) return const_cast<T *>(reinterpret_cast<const T *>(h + cand));
        bool match = true;
        u64 j = 1;
        while ( j + 32 <= nbytes ) {
          if ( __bits::__block_neq_mask_32(h + cand + j, ne + j) ) {
            match = false;
            break;
          }
          j += 32;
        }
        if ( match ) {
          while ( j + 16 <= nbytes ) {
            if ( __bits::__block_neq_mask_16(h + cand + j, ne + j) ) {
              match = false;
              break;
            }
            j += 16;
          }
        }
        if ( match ) {
          for ( ; j < nbytes; j++ )
            if ( h[cand + j] != ne[j] ) {
              match = false;
              break;
            }
        }
        if ( match ) return const_cast<T *>(reinterpret_cast<const T *>(h + cand));
        mm &= mm - 1u;
      }
    }
    i += 32;
  }

  for ( ; i < limit; i++ ) {
    if ( h[i] != first ) continue;
    bool match = true;
    for ( u64 j = 1; j < nbytes; j++ )
      if ( h[i + j] != ne[j] ) {
        match = false;
        break;
      }
    if ( match ) return const_cast<T *>(reinterpret_cast<const T *>(h + i));
  }

  return nullptr;
}

#if defined(__micron_x86_avx2)

__attribute__((nonnull)) inline u8 *
__memset_bulk(u8 *__restrict d, const u8 v, const u64 n) noexcept
{
  const __m256i vv = __bits::__broadcast_byte_32(v);
  const auto prefix = (-reinterpret_cast<uintptr_t>(d)) & 31;
  if ( prefix ) __bits::__block_set_32(d, vv);
  u8 *p = d + prefix;
  u8 *const e = d + n;
  // The final four stores cover the last 128 bytes, including any overlap.
  for ( ; p < e - 128; p += 128 ) {
    __bits::__block_set_32_a(p, vv);
    __bits::__block_set_32_a(p + 32, vv);
    __bits::__block_set_32_a(p + 64, vv);
    __bits::__block_set_32_a(p + 96, vv);
  }
  __bits::__block_set_32(e - 128, vv);
  __bits::__block_set_32(e - 96, vv);
  __bits::__block_set_32(e - 64, vv);
  __bits::__block_set_32(e - 32, vv);
  return d;
}

__attribute__((nonnull)) inline u8 *
__memset_bulk_nt(u8 *__restrict d, const u8 v, const u64 n) noexcept
{
  const __m256i vv = __bits::__broadcast_byte_32(v);
  __bits::__block_set_32(d, vv);
  u8 *p = reinterpret_cast<u8 *>((reinterpret_cast<uintptr_t>(d) + 32) & ~static_cast<uintptr_t>(31));
  u8 *const e = d + n;
  for ( ; p + 128 <= e; p += 128 ) {
    __bits::__block_set_32_nt(p, vv);
    __bits::__block_set_32_nt(p + 32, vv);
    __bits::__block_set_32_nt(p + 64, vv);
    __bits::__block_set_32_nt(p + 96, vv);
  }
  __bits::__sfence();
  __bits::__block_set_32(e - 128, vv);
  __bits::__block_set_32(e - 96, vv);
  __bits::__block_set_32(e - 64, vv);
  __bits::__block_set_32(e - 32, vv);
  return d;
}

__attribute__((nonnull)) inline u8 *
__wordset_bulk(u8 *__restrict d, const u64 w, const u64 n) noexcept
{
  // WARNING: n must be > 64 and n % period[8] == 0, not guarding behind branch
  // dst is aligned for the bulk loop by rotating the pattern to the aligned
  // phase
  const __m256i vv = __bits::__broadcast_word_32(w);
  if ( n <= 256 ) {
    u64 i = 0;
    for ( ; i + 32 <= n; i += 32 ) __bits::__block_set_32(d + i, vv);
    if ( i < n ) __bits::__block_set_32(d + n - 32, vv);
    return d;
  }
  __bits::__block_set_32(d, vv);
  u8 *p = reinterpret_cast<u8 *>((reinterpret_cast<uintptr_t>(d) + 32) & ~static_cast<uintptr_t>(31));
  const u32 rot = (static_cast<u32>(p - d) & 7u) * 8u;
  const u64 w2 = rot ? ((w >> rot) | (w << (64u - rot))) : w;
  const __m256i vv2 = __bits::__broadcast_word_32(w2);
  u8 *const e = d + n;
  for ( ; p + 128 <= e; p += 128 ) {
    __bits::__block_set_32_a(p, vv2);
    __bits::__block_set_32_a(p + 32, vv2);
    __bits::__block_set_32_a(p + 64, vv2);
    __bits::__block_set_32_a(p + 96, vv2);
  }
  for ( ; p + 32 <= e; p += 32 ) __bits::__block_set_32_a(p, vv2);
  if ( p < e ) __bits::__block_set_32(e - 32, vv);
  return d;
}

__attribute__((nonnull)) inline u8 *
__memcpy_bulk(u8 *__restrict d, const u8 *__restrict s, const u64 n) noexcept
{
  // NOTE: loop batches all 4 loads before any store; interleaving puts every load in the shadow of a store it can 4K alias against
  // leading to a 2x collapse when src/dst are not 32-co-aligned; on HSW-E/Zen(sparse testing on Zen?)
  const __ml::__v32 h = __ml::__ld32(s);
  const __ml::__v32 t0 = __ml::__ld32(s + n - 128);
  const __ml::__v32 t1 = __ml::__ld32(s + n - 96);
  const __ml::__v32 t2 = __ml::__ld32(s + n - 64);
  const __ml::__v32 t3 = __ml::__ld32(s + n - 32);
  __ml::__st32(d, h);
  const u64 off = 32 - (reinterpret_cast<uintptr_t>(d) & 31);
  u8 *pd = d + off;
  const u8 *ps = s + off;
  u64 rem = n - off;
  for ( ; rem >= 128; rem -= 128, pd += 128, ps += 128 ) {
    __ml::__v32 a = __ml::__ld32(ps);
    __ml::__v32 b = __ml::__ld32(ps + 32);
    __ml::__v32 c = __ml::__ld32(ps + 64);
    __ml::__v32 e = __ml::__ld32(ps + 96);
    __ml::__pin4(a, b, c, e);
    __ml::__st32(pd, a);
    __ml::__st32(pd + 32, b);
    __ml::__st32(pd + 64, c);
    __ml::__st32(pd + 96, e);
  }
  __ml::__st32(d + n - 128, t0);
  __ml::__st32(d + n - 96, t1);
  __ml::__st32(d + n - 64, t2);
  __ml::__st32(d + n - 32, t3);
  return d;
}

__attribute__((nonnull)) inline u8 *
__memcpy_bulk_nt(u8 *__restrict d, const u8 *__restrict s, const u64 n) noexcept
{
  __bits::__block_copy_32(d, s);
  const u64 off = 32 - (reinterpret_cast<uintptr_t>(d) & 31);
  u8 *pd = d + off;
  const u8 *ps = s + off;
  u64 rem = n - off;
  for ( ; rem >= 128; rem -= 128, pd += 128, ps += 128 ) {
    __bits::__prefetch_t0(ps + 256);
    __bits::__prefetch_t0(ps + 320);
    __ml::__v32 a = __ml::__ld32(ps);
    __ml::__v32 b = __ml::__ld32(ps + 32);
    __ml::__v32 c = __ml::__ld32(ps + 64);
    __ml::__v32 e = __ml::__ld32(ps + 96);
    __ml::__pin4(a, b, c, e);
    __bits::__block_set_32_nt(pd, reinterpret_cast<__m256i>(a));
    __bits::__block_set_32_nt(pd + 32, reinterpret_cast<__m256i>(b));
    __bits::__block_set_32_nt(pd + 64, reinterpret_cast<__m256i>(c));
    __bits::__block_set_32_nt(pd + 96, reinterpret_cast<__m256i>(e));
  }
  __bits::__sfence();
  __bits::__block_copy_32(d + n - 128, s + n - 128);
  __bits::__block_copy_32(d + n - 96, s + n - 96);
  __bits::__block_copy_32(d + n - 64, s + n - 64);
  __bits::__block_copy_32(d + n - 32, s + n - 32);
  return d;
}

__attribute__((nonnull)) inline u8 *
__memmove_bulk_fwd(u8 *d, const u8 *s, const u64 n) noexcept
{
  const __ml::__v32 h = __ml::__ld32(s);
  const __ml::__v32 t0 = __ml::__ld32(s + n - 128);
  const __ml::__v32 t1 = __ml::__ld32(s + n - 96);
  const __ml::__v32 t2 = __ml::__ld32(s + n - 64);
  const __ml::__v32 t3 = __ml::__ld32(s + n - 32);
  const u64 off = 32 - (reinterpret_cast<uintptr_t>(d) & 31);
  u8 *pd = d + off;
  const u8 *ps = s + off;
  u64 rem = n - off;
  for ( ; rem >= 128; rem -= 128, pd += 128, ps += 128 ) {
    __ml::__v32 a = __ml::__ld32(ps);
    __ml::__v32 b = __ml::__ld32(ps + 32);
    __ml::__v32 c = __ml::__ld32(ps + 64);
    __ml::__v32 e = __ml::__ld32(ps + 96);
    __ml::__pin4(a, b, c, e);
    __ml::__st32(pd, a);
    __ml::__st32(pd + 32, b);
    __ml::__st32(pd + 64, c);
    __ml::__st32(pd + 96, e);
  }
  __ml::__st32(d + n - 128, t0);
  __ml::__st32(d + n - 96, t1);
  __ml::__st32(d + n - 64, t2);
  __ml::__st32(d + n - 32, t3);
  __ml::__st32(d, h);
  return d;
}

__attribute__((nonnull)) inline u8 *
__memmove_bulk_bwd(u8 *d, const u8 *s, const u64 n) noexcept
{
  const __ml::__v32 t = __ml::__ld32(s + n - 32);
  const __ml::__v32 h0 = __ml::__ld32(s);
  const __ml::__v32 h1 = __ml::__ld32(s + 32);
  const __ml::__v32 h2 = __ml::__ld32(s + 64);
  const __ml::__v32 h3 = __ml::__ld32(s + 96);
  u8 *pe = reinterpret_cast<u8 *>(reinterpret_cast<uintptr_t>(d + n) & ~static_cast<uintptr_t>(31));
  const u8 *pse = s + (pe - d);
  while ( static_cast<u64>(pe - d) > 128 ) {
    pe -= 128;
    pse -= 128;
    __ml::__v32 a = __ml::__ld32(pse + 96);
    __ml::__v32 b = __ml::__ld32(pse + 64);
    __ml::__v32 c = __ml::__ld32(pse + 32);
    __ml::__v32 e = __ml::__ld32(pse);
    __ml::__pin4(a, b, c, e);
    __ml::__st32(pe + 96, a);
    __ml::__st32(pe + 64, b);
    __ml::__st32(pe + 32, c);
    __ml::__st32(pe, e);
  }
  __ml::__st32(d, h0);
  __ml::__st32(d + 32, h1);
  __ml::__st32(d + 64, h2);
  __ml::__st32(d + 96, h3);
  __ml::__st32(d + n - 32, t);
  return d;
}

#else
// SSE2 fallback variants
__attribute__((nonnull)) inline u8 *
__memset_bulk(u8 *__restrict d, const u8 v, const u64 n) noexcept
{
  const __m128i vv = __bits::__broadcast_byte_16(v);
  __bits::__block_set_16(d, vv);
  u8 *p = reinterpret_cast<u8 *>((reinterpret_cast<uintptr_t>(d) + 16) & ~static_cast<uintptr_t>(15));
  u8 *const e = d + n;
  for ( ; p + 64 <= e; p += 64 ) {
    __bits::__block_set_16_a(p, vv);
    __bits::__block_set_16_a(p + 16, vv);
    __bits::__block_set_16_a(p + 32, vv);
    __bits::__block_set_16_a(p + 48, vv);
  }
  __bits::__block_set_16(e - 64, vv);
  __bits::__block_set_16(e - 48, vv);
  __bits::__block_set_16(e - 32, vv);
  __bits::__block_set_16(e - 16, vv);
  return d;
}

__attribute__((nonnull)) inline u8 *
__memset_bulk_nt(u8 *__restrict d, const u8 v, const u64 n) noexcept
{
  const __m128i vv = __bits::__broadcast_byte_16(v);
  __bits::__block_set_16(d, vv);
  u8 *p = reinterpret_cast<u8 *>((reinterpret_cast<uintptr_t>(d) + 16) & ~static_cast<uintptr_t>(15));
  u8 *const e = d + n;
  for ( ; p + 64 <= e; p += 64 ) {
    __bits::__block_set_16_nt(p, vv);
    __bits::__block_set_16_nt(p + 16, vv);
    __bits::__block_set_16_nt(p + 32, vv);
    __bits::__block_set_16_nt(p + 48, vv);
  }
  __bits::__sfence();
  __bits::__block_set_16(e - 64, vv);
  __bits::__block_set_16(e - 48, vv);
  __bits::__block_set_16(e - 32, vv);
  __bits::__block_set_16(e - 16, vv);
  return d;
}

__attribute__((nonnull)) inline u8 *
__wordset_bulk(u8 *__restrict d, const u64 w, const u64 n) noexcept
{
  const __m128i vv = __bits::__broadcast_word_16(w);
  if ( n <= 256 ) {
    u64 i = 0;
    for ( ; i + 16 <= n; i += 16 ) __bits::__block_set_16(d + i, vv);
    if ( i < n ) __bits::__block_set_16(d + n - 16, vv);
    return d;
  }
  __bits::__block_set_16(d, vv);
  u8 *p = reinterpret_cast<u8 *>((reinterpret_cast<uintptr_t>(d) + 16) & ~static_cast<uintptr_t>(15));
  const u32 rot = (static_cast<u32>(p - d) & 7u) * 8u;
  const u64 w2 = rot ? ((w >> rot) | (w << (64u - rot))) : w;
  const __m128i vv2 = __bits::__broadcast_word_16(w2);
  u8 *const e = d + n;
  for ( ; p + 64 <= e; p += 64 ) {
    __bits::__block_set_16_a(p, vv2);
    __bits::__block_set_16_a(p + 16, vv2);
    __bits::__block_set_16_a(p + 32, vv2);
    __bits::__block_set_16_a(p + 48, vv2);
  }
  for ( ; p + 16 <= e; p += 16 ) __bits::__block_set_16_a(p, vv2);
  if ( p < e ) __bits::__block_set_16(e - 16, vv);
  return d;
}

__attribute__((nonnull)) inline u8 *
__memcpy_bulk(u8 *__restrict d, const u8 *__restrict s, const u64 n) noexcept
{
  const __ml::__v16 h = __ml::__ld16(s);
  const __ml::__v16 t0 = __ml::__ld16(s + n - 64);
  const __ml::__v16 t1 = __ml::__ld16(s + n - 48);
  const __ml::__v16 t2 = __ml::__ld16(s + n - 32);
  const __ml::__v16 t3 = __ml::__ld16(s + n - 16);
  __ml::__st16(d, h);
  const u64 off = 16 - (reinterpret_cast<uintptr_t>(d) & 15);
  u8 *pd = d + off;
  const u8 *ps = s + off;
  u64 rem = n - off;
  for ( ; rem >= 64; rem -= 64, pd += 64, ps += 64 ) {
    __ml::__v16 a = __ml::__ld16(ps);
    __ml::__v16 b = __ml::__ld16(ps + 16);
    __ml::__v16 c = __ml::__ld16(ps + 32);
    __ml::__v16 e = __ml::__ld16(ps + 48);
    __ml::__pin4(a, b, c, e);
    __ml::__st16(pd, a);
    __ml::__st16(pd + 16, b);
    __ml::__st16(pd + 32, c);
    __ml::__st16(pd + 48, e);
  }
  __ml::__st16(d + n - 64, t0);
  __ml::__st16(d + n - 48, t1);
  __ml::__st16(d + n - 32, t2);
  __ml::__st16(d + n - 16, t3);
  return d;
}

__attribute__((nonnull)) inline u8 *
__memcpy_bulk_nt(u8 *__restrict d, const u8 *__restrict s, const u64 n) noexcept
{
  __bits::__block_copy_16(d, s);
  const u64 off = 16 - (reinterpret_cast<uintptr_t>(d) & 15);
  u8 *pd = d + off;
  const u8 *ps = s + off;
  u64 rem = n - off;
  for ( ; rem >= 64; rem -= 64, pd += 64, ps += 64 ) {
    __bits::__prefetch_t0(ps + 256);
    __ml::__v16 a = __ml::__ld16(ps);
    __ml::__v16 b = __ml::__ld16(ps + 16);
    __ml::__v16 c = __ml::__ld16(ps + 32);
    __ml::__v16 e = __ml::__ld16(ps + 48);
    __ml::__pin4(a, b, c, e);
    __bits::__block_set_16_nt(pd, reinterpret_cast<__m128i>(a));
    __bits::__block_set_16_nt(pd + 16, reinterpret_cast<__m128i>(b));
    __bits::__block_set_16_nt(pd + 32, reinterpret_cast<__m128i>(c));
    __bits::__block_set_16_nt(pd + 48, reinterpret_cast<__m128i>(e));
  }
  __bits::__sfence();
  __bits::__block_copy_16(d + n - 64, s + n - 64);
  __bits::__block_copy_16(d + n - 48, s + n - 48);
  __bits::__block_copy_16(d + n - 32, s + n - 32);
  __bits::__block_copy_16(d + n - 16, s + n - 16);
  return d;
}

__attribute__((nonnull)) inline u8 *
__memmove_bulk_fwd(u8 *d, const u8 *s, const u64 n) noexcept
{
  const __ml::__v16 h = __ml::__ld16(s);
  const __ml::__v16 t0 = __ml::__ld16(s + n - 64);
  const __ml::__v16 t1 = __ml::__ld16(s + n - 48);
  const __ml::__v16 t2 = __ml::__ld16(s + n - 32);
  const __ml::__v16 t3 = __ml::__ld16(s + n - 16);
  const u64 off = 16 - (reinterpret_cast<uintptr_t>(d) & 15);
  u8 *pd = d + off;
  const u8 *ps = s + off;
  u64 rem = n - off;
  for ( ; rem >= 64; rem -= 64, pd += 64, ps += 64 ) {
    __ml::__v16 a = __ml::__ld16(ps);
    __ml::__v16 b = __ml::__ld16(ps + 16);
    __ml::__v16 c = __ml::__ld16(ps + 32);
    __ml::__v16 e = __ml::__ld16(ps + 48);
    __ml::__pin4(a, b, c, e);
    __ml::__st16(pd, a);
    __ml::__st16(pd + 16, b);
    __ml::__st16(pd + 32, c);
    __ml::__st16(pd + 48, e);
  }
  __ml::__st16(d + n - 64, t0);
  __ml::__st16(d + n - 48, t1);
  __ml::__st16(d + n - 32, t2);
  __ml::__st16(d + n - 16, t3);
  __ml::__st16(d, h);
  return d;
}

__attribute__((nonnull)) inline u8 *
__memmove_bulk_bwd(u8 *d, const u8 *s, const u64 n) noexcept
{
  const __ml::__v16 t = __ml::__ld16(s + n - 16);
  const __ml::__v16 h0 = __ml::__ld16(s);
  const __ml::__v16 h1 = __ml::__ld16(s + 16);
  const __ml::__v16 h2 = __ml::__ld16(s + 32);
  const __ml::__v16 h3 = __ml::__ld16(s + 48);
  u8 *pe = reinterpret_cast<u8 *>(reinterpret_cast<uintptr_t>(d + n) & ~static_cast<uintptr_t>(15));
  const u8 *pse = s + (pe - d);
  while ( static_cast<u64>(pe - d) > 64 ) {
    pe -= 64;
    pse -= 64;
    __ml::__v16 a = __ml::__ld16(pse + 48);
    __ml::__v16 b = __ml::__ld16(pse + 32);
    __ml::__v16 c = __ml::__ld16(pse + 16);
    __ml::__v16 e = __ml::__ld16(pse);
    __ml::__pin4(a, b, c, e);
    __ml::__st16(pe + 48, a);
    __ml::__st16(pe + 32, b);
    __ml::__st16(pe + 16, c);
    __ml::__st16(pe, e);
  }
  __ml::__st16(d, h0);
  __ml::__st16(d + 16, h1);
  __ml::__st16(d + 32, h2);
  __ml::__st16(d + 48, h3);
  __ml::__st16(d + n - 16, t);
  return d;
}

#endif      // __micron_x86_avx2

};      // namespace simd
};      // namespace micron
