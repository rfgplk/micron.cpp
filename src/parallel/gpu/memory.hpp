//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "engine.hpp"

namespace micron::parallel::gpu
{
template<element T, usize W>
[[nodiscard]] i32
fill(plan<T, W> &p, buffer<T> &out, usize n, __value_t<T> value) noexcept
{
  if ( !n ) return 0;
  if ( i32 err = p.write(n, out) ) return err;
  return p.device().fill(out.storage(), value, n * sizeof(T));
}

template<element T, usize W>
[[nodiscard]] i32
copy_n(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n) noexcept
{
  if ( !n ) return 0;
  if ( i32 err = p.read(n, in) ) return err;
  if ( i32 err = p.write(n, out) ) return err;
  return &in == &out ? 0 : in.copy_to(p.device(), out, n);
}

template<element T, usize W>
[[nodiscard]] i32
move_n(plan<T, W> &p, buffer<T> &in, buffer<T> &out, usize n) noexcept
{
  return copy_n(p, in, out, n);
}

// NOTE: set zero and swap count bytes as in parallel memory
template<element T, usize W>
[[nodiscard]] i32
set_n(plan<T, W> &p, buffer<T> &out, u8 value, usize bytes) noexcept
{
  if ( !bytes ) return 0;
  if ( i32 err = p.write(1, out) ) return err;
  return p.device().fill(out.storage(), value, bytes);
}

template<element T, usize W>
[[nodiscard]] i32
zero_n(plan<T, W> &p, buffer<T> &out, usize bytes) noexcept
{
  return set_n(p, out, 0, bytes);
}

inline constexpr char __memory_source[] = R"(
kernel void mc_swap(global uchar *a, global uchar *b, uint bytes) {
  uint i = get_global_id(0);
  uint offset = i * 16;
  if (i < bytes / 16) {
    uchar16 tmp = vload16(i,a);
    vstore16(vload16(i,b),i,a);
    vstore16(tmp,i,b);
  } else if (i == bytes / 16) {
    for (; offset < bytes; ++offset) {
      uchar tmp = a[offset];
      a[offset] = b[offset];
      b[offset] = tmp;
    }
  }
}

kernel void mc_reverse(global T *data, uint n) {
  uint i = get_global_id(0);
  if (i >= n / 2) return;
  T tmp = data[i];
  data[i] = data[n-1-i];
  data[n-1-i] = tmp;
}

kernel void mc_reverse_copy(global const T *in, global T *out, uint n) {
  uint i = get_global_id(0);
  if (i < n) out[i] = in[n-1-i];
}

// NOTE: one work group can move a short range without a temporary buffer
kernel void mc_shift_local(global T *data, uint n, uint offset, uint begin, uint end) {
  local T block[8 * W];
  uint lane = get_local_id(0);
  for (uint i = lane; i < n; i += W) block[i] = data[i];
  barrier(CLK_LOCAL_MEM_FENCE);
  for (uint i = lane; i < n; i += W) {
    uint j = i + offset;
    data[i] = (i >= begin && i < end) ? block[j >= n ? j - n : j] : (T)0;
  }
}

kernel void mc_shift(global const T *in, global T *out, uint n, uint offset, uint begin, uint end) {
  uint i = get_global_id(0);
  if (i >= n) return;
  uint j = i + offset;
  out[i] = (i >= begin && i < end) ? in[j >= n ? j - n : j] : (T)0;
}
)";

template<element T, usize W>
[[nodiscard]] i32
swap_n(plan<T, W> &p, buffer<T> &a, buffer<T> &b, usize bytes) noexcept
{
  if ( !bytes ) return 0;
  if ( i32 err = p.update(bytes, a.storage(), b.storage()) ) return err;
  if ( &a == &b ) return 0;
  return p.template launch<__memory_source>("mc_swap", (bytes + 15) / 16, a.storage(), b.storage(), static_cast<u32>(bytes));
}

template<element T, usize W>
[[nodiscard]] i32
reverse(plan<T, W> &p, buffer<T> &values, usize n) noexcept
{
  if ( !n ) return 0;
  if ( i32 err = p.update(n, values) ) return err;
  if ( n == 1 ) return 0;
  return p.template launch<__memory_source>("mc_reverse", n / 2, values.storage(), static_cast<u32>(n));
}

template<element T, usize W>
[[nodiscard]] i32
reverse_copy(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n) noexcept
{
  if ( !n ) return 0;
  if ( &in == &out ) return reverse(p, out, n);
  if ( i32 err = p.read(n, in) ) return err;
  if ( i32 err = p.write(n, out) ) return err;
  return p.template launch<__memory_source>("mc_reverse_copy", n, in.storage(), out.storage(), static_cast<u32>(n));
}

template<bool Right, bool Rotate, element T, usize W>
[[nodiscard]] i32
__shift(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, usize k) noexcept
{
  if ( !n ) return 0;
  if ( i32 err = p.read(n, in) ) return err;
  if ( i32 err = p.write(n, out) ) return err;
  if constexpr ( Rotate ) k %= n;
  if ( !k ) return copy_n(p, in, out, n);
  if ( k >= n ) return fill(p, out, n, T{});
  const bool alias = &in == &out;
  const auto offset = static_cast<u32>(Right ? n - k : k);
  const auto begin = static_cast<u32>(Right && !Rotate ? k : 0);
  const auto end = static_cast<u32>(!Right && !Rotate ? n - k : n);
  if ( alias && n <= 8 * W && 8 * W * sizeof(T) <= p.device().info().limits.local_bytes )
    return p.template launch<__memory_source>("mc_shift_local", W, out.storage(), static_cast<u32>(n), offset, begin, end);
  if ( alias )
    if ( i32 err = p.reserve(n * sizeof(T)) ) return err;
  const auto &dst = alias ? p.scratch() : out.storage();
  if ( i32 err = p.template launch<__memory_source>("mc_shift", n, in.storage(), dst, static_cast<u32>(n), offset, begin, end) ) return err;
  return alias ? p.device().copy(dst, out.storage(), n * sizeof(T)) : 0;
}

#define MICRON_GPU_SHIFT(NAME, RIGHT, ROTATE)                                                                                              \
  template<element T, usize W> [[nodiscard]] i32 NAME(plan<T, W> &p, const buffer<T> &in, buffer<T> &out, usize n, usize k) noexcept       \
  {                                                                                                                                        \
    return __shift<RIGHT, ROTATE>(p, in, out, n, k);                                                                                       \
  }                                                                                                                                        \
  template<element T, usize W> [[nodiscard]] i32 NAME(plan<T, W> &p, buffer<T> &values, usize n, usize k) noexcept                         \
  {                                                                                                                                        \
    return NAME(p, values, values, n, k);                                                                                                  \
  }
MICRON_GPU_SHIFT(shift_left, false, false)
MICRON_GPU_SHIFT(shift_right, true, false)
MICRON_GPU_SHIFT(rotate_left, false, true)
MICRON_GPU_SHIFT(rotate_right, true, true)
#undef MICRON_GPU_SHIFT
}      // namespace micron::parallel::gpu
