//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../defs.hpp"

#include "../math/generic.hpp"
#include "../memory/actions.hpp"
#include "../memory/addr.hpp"
#include "../memory/memory.hpp"

#include "../except.hpp"
#include "../type_traits.hpp"

namespace micron
{

// NOTE: these distance functions only calculate the difference between contiguous memory pointers, they don't (and
// likely never will) support generalized iterators

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// distances

template<typename T, typename F>
  requires micron::is_pointer_v<T> && micron::is_pointer_v<F>
inline usize
distance(T a, F b)      // distance between two pointers, can be of different types
{
  const auto from = reinterpret_cast<uintptr_t>(a);
  const auto to = reinterpret_cast<uintptr_t>(b);
  return to < from ? usize{ 0 } - (from - to) / sizeof(word) : (to - from) / sizeof(word);
}

template<typename T, typename F>
  requires micron::is_pointer_v<T> && micron::is_pointer_v<F>
inline usize
adistance(T a, F b)      // absolute distance between two pointers, can be of different types
{
  const auto from = reinterpret_cast<uintptr_t>(a);
  const auto to = reinterpret_cast<uintptr_t>(b);
  return (to < from ? from - to : to - from) / sizeof(word);
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// destroys

template<typename T>
inline void
destroy(T &mem)
  requires(!micron::is_array<T>::value)
{
  if constexpr ( micron::is_class<T>::value ) {
    mem.~T();
  } else if constexpr ( micron::is_pointer<T>::value && !micron::is_null_pointer<T>::value && !micron::is_array<T>::value ) {
    delete mem;
  }
}

template<typename T, usize N = micron::extent_v<T>>
inline void
destroy(T &mem)
  requires micron::is_array<T>::value
{
  static_assert(N <= micron::extent_v<T>);
  if constexpr ( !micron::is_trivially_destructible_v<T> )
    for ( usize i = N; i-- > 0; ) micron::destroy(mem[i]);
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// overwrite

template<typename T, typename F>
void
overwrite(T &src, F &dest)
{
  micron::bytecpy(&src, &dest, dest.size());
  // NOTE: yes it's supposed to look like this
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// zeros

template<usize N, typename T>
void
zero(T *src)
{
  czero<N>(src);
}

template<typename T, usize M>
void
zero(char (*ptr)[M])
{
  micron::cmemset<M>(ptr, 0);
}

template<typename T>
void
zero(T *src)
{
  bset(src, 0x0, sizeof(T));
}

template<typename T>
inline bool
is_zero(const T *src)
{
  if ( src == nullptr ) exc<except::library_error>("micron::is_zero invalid pointer.");
  const byte *b_ptr = reinterpret_cast<const byte *>(src);
  for ( usize i = 0; i < sizeof(T); i++ )
    if ( *b_ptr++ != 0x0 ) return false;
  return true;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// Counts are elements, except for the byte-oriented swap_n family below.
// cmemory owns the size and ISA dispatch.

namespace __impl
{
template<usize Width, typename N>
inline usize
__range_count(N count)
{
  if constexpr ( micron::is_signed_v<N> )
    if ( count < 0 ) exc<except::library_error>("micron negative range count.");
  if constexpr ( sizeof(N) > sizeof(usize) )
    if ( count > static_cast<N>(~usize(0)) ) exc<except::library_error>("micron range size overflow.");
  const auto n = static_cast<usize>(count);
  if ( n > ~usize(0) / Width ) exc<except::library_error>("micron range size overflow.");
  return n;
}
};      // namespace __impl

template<typename N, typename T, typename F>
F *
copy_n(const T *restrict src, F *restrict dst, const N cnt)
{
  if ( src == nullptr or dst == nullptr ) exc<except::library_error>("micron::copy_n invalid pointers.");
  return micron::memcpy(dst, src, __impl::__range_count<(sizeof(T) > sizeof(F) ? sizeof(T) : sizeof(F))>(cnt));
}

template<usize N, typename T, typename F>
F *
copy(const T *restrict src, F *restrict dst)
{
  if ( src == nullptr or dst == nullptr ) exc<except::library_error>("micron::copy invalid pointers.");
  return micron::cmemcpy<N>(dst, src);
}

template<usize N, typename T, typename F>
F &
rcopy(const T &restrict src, F &restrict dst)
{
  micron::cmemcpy<N>(micron::addressof(dst), micron::addressof(src));
  return dst;
}

template<usize N, typename T, typename F>
F *
copy(T *restrict start_src, T *restrict end_src, F *restrict dest)
{
  if ( end_src < start_src ) exc<except::library_error>("micron::copy invalid pointers.");
  return micron::memcpy(dest, start_src, static_cast<usize>(end_src - start_src));
}

template<usize N, typename T, typename F>
F *
ccopy(const T *restrict src, F *restrict dst)
{
  if ( src == nullptr or dst == nullptr ) exc<except::library_error>("micron::ccopy invalid pointers.");
  if constexpr ( micron::is_class_v<T> ) {
    for ( usize i = 0; i < N; ++i ) dst[i] = src[i];
    return dst;
  } else {
    return micron::cmemcpy<N>(dst, src);
  }
}

template<typename T>
void
scopy(const T &restrict src, T &restrict dst)
{
  const auto count = src.size() < dst.size() ? src.size() : dst.size();
  for ( usize i = 0; i < count; ++i ) dst[i] = src[i];
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// moves

template<usize N, typename T, typename F>
F *
cmove(T *restrict src, F *restrict dst)
{
  if ( src == nullptr or dst == nullptr ) exc<except::library_error>("micron::cmove invalid pointers.");
  if constexpr ( micron::is_class_v<T> ) {
    for ( usize i = 0; i < N; ++i ) dst[i] = micron::move(src[i]);
  } else {
    micron::cmemcpy<N>(dst, src);
    micron::czero<N>(src);
  }
  return dst;
}

template<typename T, typename F>
void
cmove(T &&src, const F &dst)
{
  dst = micron::move(src);
}

template<typename T, typename F>
void
cmove(T &&src, F &dst)
{
  dst = micron::move(src);
}

template<typename N, typename T, typename F>
F *
move_n(T *restrict src, F *restrict dst, const N cnt)
{
  if ( src == nullptr or dst == nullptr ) exc<except::library_error>("micron::move_n invalid pointers.");
  const usize n = __impl::__range_count<(sizeof(T) > sizeof(F) ? sizeof(T) : sizeof(F))>(cnt);
  if constexpr ( micron::is_class_v<T> ) {
    for ( usize i = 0; i < n; ++i ) dst[i] = micron::move(src[i]);
  } else {
    micron::memcpy(dst, src, n);
    micron::byteset(src, 0x0, n * sizeof(T));
  }
  return dst;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// byte fills of typed ranges

template<typename T, typename N>
T *
set_n(T *restrict dst, const byte val, const N cnt)
{
  if ( dst == nullptr ) exc<except::library_error>("micron::set_n invalid pointer.");
  return micron::byteset(dst, val, __impl::__range_count<sizeof(T)>(cnt) * sizeof(T));
}

template<usize N, typename T>
T *
cset_n(T *restrict dst, const byte val)
{
  static_assert(N <= ~usize(0) / sizeof(T));
  if ( dst == nullptr ) exc<except::library_error>("micron::cset_n invalid pointer.");
  return micron::cmemset<N * sizeof(T)>(dst, val);
}

template<typename T, typename N>
T *
zero_n(T *restrict dst, const N cnt)
{
  if ( dst == nullptr ) exc<except::library_error>("micron::zero_n invalid pointer.");
  return micron::byteset(dst, 0x0, __impl::__range_count<sizeof(T)>(cnt) * sizeof(T));
}

template<usize N, typename T>
T *
czero_n(T *restrict dst)
{
  static_assert(N <= ~usize(0) / sizeof(T));
  if ( dst == nullptr ) exc<except::library_error>("micron::czero_n invalid pointer.");
  return micron::cmemset<N * sizeof(T)>(dst, 0x0);
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// bytewise comparison of typed ranges

template<typename N, typename T>
i64
compare_n(const T *restrict src, const T *restrict dst, const N cnt)
{
  if ( src == nullptr or dst == nullptr ) exc<except::library_error>("micron::compare_n invalid pointers.");
  const auto bytes = __impl::__range_count<sizeof(T)>(cnt) * sizeof(T);
  return micron::bytecmp(reinterpret_cast<const byte *>(src), reinterpret_cast<const byte *>(dst), bytes);
}

template<usize N, typename T>
i64
ccompare_n(const T *restrict src, const T *restrict dst)
{
  static_assert(N <= ~usize(0) / sizeof(T));
  if ( src == nullptr or dst == nullptr ) exc<except::library_error>("micron::ccompare_n invalid pointers.");
  return micron::cmemcmp<N * sizeof(T), byte>(reinterpret_cast<const byte *>(src), reinterpret_cast<const byte *>(dst));
}

template<typename N, typename T>
bool
equal_n(const T *restrict src, const T *restrict dst, const N cnt)
{
  return compare_n(src, dst, cnt) == 0;
}

template<usize N, typename T>
bool
cequal_n(const T *restrict src, const T *restrict dst)
{
  return ccompare_n<N>(src, dst) == 0;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// swap_ns

template<typename N, typename T>
void
swap_n(T *restrict a, T *restrict b, const N cnt)
{
  if ( a == nullptr or b == nullptr ) exc<except::library_error>("micron::swap_n invalid pointers.");
  byte tmp[32];
  byte *pa = reinterpret_cast<byte *>(a);
  byte *pb = reinterpret_cast<byte *>(b);
  usize remaining = __impl::__range_count<1>(cnt);
  while ( remaining >= 32 ) {
    __memcpy_32(tmp, pa, 32);
    __memcpy_32(pa, pb, 32);
    __memcpy_32(pb, tmp, 32);
    pa += 32;
    pb += 32;
    remaining -= 32;
  }
  for ( usize i = 0; i < remaining; i++ ) {
    byte t = pa[i];
    pa[i] = pb[i];
    pb[i] = t;
  }
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// cswap_ns

template<usize N, typename T>
void
cswap_n(T *restrict a, T *restrict b)
{
  if ( a == nullptr or b == nullptr ) exc<except::library_error>("micron::cswap_n invalid pointers.");
  micron::swap_n(a, b, N);
}

};      // namespace micron
