//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../matrix/gpu/matrix.hpp"

namespace micron::math::linalg::gpu
{
using matrix::gpu::__value_t;
using matrix::gpu::buffer;
using matrix::gpu::hadamard;
using matrix::gpu::plan;
using matrix::gpu::real;
using matrix::gpu::transpose;
using matrix::gpu::view;

template<real T, usize W>
[[nodiscard]] i32
lerp(plan<T, W> &p, const buffer<T> &a, const buffer<T> &b, buffer<T> &out, usize n, __value_t<T> t) noexcept
{
  return parallel::gpu::transform<"fma(a,y-x,x)">(p, a, b, out, n, t);
}

namespace __rows
{
enum class op : u32 { normalize, project, reflect };

inline constexpr char source[] = R"(
kernel void mc_outer(global const T *a, global const T *b, global T *out, uint rows, uint cols, uint ld) {
  uint i = get_global_id(0);
  if (i >= rows * cols) return;
  uint r = i / cols, c = i % cols;
  out[r * ld + c] = a[r] * b[c];
}

// NOTE: short vectors use one lane per row while longer rows share the reduction
enum { NORMALIZE, PROJECT, REFLECT };

inline T reduce_row(volatile local T *scratch, T x, uint largest, uint lane, uint stride) {
  uint idx = get_local_id(0);
  scratch[idx] = x;
  for (uint d = stride / 2; d; d >>= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (lane < d) {
      T y = scratch[idx + d];
      x = largest ? fmax(x, y) : x + y;
      scratch[idx] = x;
    }
  }
  barrier(CLK_LOCAL_MEM_FENCE);
  return scratch[idx - lane];
}

// NOTE: keep independent local arrays for the two reductions in each group
// NOTE: each lane keeps one coordinate while several rows share the group
kernel void mc_packed(global const T *a, global const T *b, global T *out, uint rows, uint n,
                      uint lda, uint ldb, uint ldc, uint op, uint shift) {
  local T cache[W], second[W];
  uint width = 1u << shift;
  uint i = get_global_id(0) >> shift, j = get_local_id(0) & (width - 1);
  uint valid = i < rows && j < n;
  T x = valid ? a[i * lda + j] : 0, y = valid && op != NORMALIZE ? b[i * ldb + j] : 0;
  T scale = 1, dot = 0, sq = 0;
  if (op == NORMALIZE) {
    scale = reduce_row(cache, fabs(x), 1, j, width);
    x /= scale == 0 ? (T)1 : scale;
    sq = reduce_row(second, x * x, 0, j, width);
  } else {
    dot = reduce_row(cache, x * y, 0, j, width);
    if (op == PROJECT) sq = reduce_row(second, y * y, 0, j, width);
  }
  if (!valid) return;
  if (op == NORMALIZE) out[i * ldc + j] = sq == 0 ? x : x * rsqrt(sq);
  else if (op == PROJECT) out[i * ldc + j] = dot / sq * y;
  else out[i * ldc + j] = fma(-2 * dot, y, x);
}

// NOTE: keep all coordinates of a short vector in registers
inline T4 load_row(global const T *a, uint n) {
  if (n == 4) return vload4(0, a);
  if (n == 3) return (T4)(vload3(0, a), (T)0);
  return (T4)(a[0], a[1], 0, 0);
}

kernel void mc_short(global const T *a, global const T *b, global T *out, uint rows, uint n,
                    uint lda, uint ldb, uint ldc, uint op) {
  uint i = get_global_id(0);
  if (i >= rows) return;
  T4 x = load_row(a + i * lda, n);
  out += i * ldc;
  if (op == NORMALIZE) {
    T4 t = fabs(x);
    T scale = fmax(fmax(t.s0, t.s1), fmax(t.s2, t.s3));
    x /= scale == 0 ? (T)1 : scale;
    T sq = dot(x, x);
    if (sq != 0) x *= rsqrt(sq);
  } else {
    T4 y = load_row(b + i * ldb, n);
    T d = dot(x, y);
    x = op == PROJECT ? d / dot(y, y) * y : fma((T4)(-2 * d), y, x);
  }
  if (n == 4) vstore4(x, 0, out);
  else if (n == 3) vstore3(x.s012, 0, out);
  else {
    out[0] = x.s0;
    out[1] = x.s1;
  }
}

kernel void mc_rows(global const T *a, global const T *b, global T *out, uint rows, uint n,
                    uint lda, uint ldb, uint ldc, uint op) {
  uint i = get_global_id(0);
  if (i >= rows) return;
  a += i * lda;
  b += i * ldb;
  out += i * ldc;
  T scale = 0, dot = 0, sq = 0;
  if (op == NORMALIZE) {
    for (uint j = 0; j < n; ++j) scale = fmax(scale, fabs(a[j]));
    if (scale == 0) scale = 1;
    for (uint j = 0; j < n; ++j) {
      T x = a[j] / scale;
      sq = fma(x, x, sq);
    }
    T inv = sq == 0 ? 1 : rsqrt(sq);
    for (uint j = 0; j < n; ++j) out[j] = a[j] / scale * inv;
  } else {
    for (uint j = 0; j < n; ++j) {
      dot = fma(a[j], b[j], dot);
      if (op == PROJECT) sq = fma(b[j], b[j], sq);
    }
    for (uint j = 0; j < n; ++j) out[j] = op == PROJECT ? dot / sq * b[j] : fma(-2 * dot, b[j], a[j]);
  }
}

kernel void mc_wide(global const T *a, global const T *b, global T *out, uint rows, uint n,
                    uint lda, uint ldb, uint ldc, uint op) {
  local T cache[W], second[W];
  uint i = get_group_id(0), lane = get_local_id(0);
  a += i * lda;
  b += i * ldb;
  out += i * ldc;
  T scale = 0, dot = 0, sq = 0;
  if (op == NORMALIZE) {
    for (uint j = lane; j < n; j += W) scale = fmax(scale, fabs(a[j]));
    scale = reduce_row(cache, scale, 1, lane, W);
    if (scale == 0) scale = 1;
    for (uint j = lane; j < n; j += W) {
      T x = a[j] / scale;
      sq = fma(x, x, sq);
    }
    sq = reduce_row(second, sq, 0, lane, W);
    T inv = sq == 0 ? 1 : rsqrt(sq);
    for (uint j = lane; j < n; j += W) out[j] = a[j] / scale * inv;
  } else {
    for (uint j = lane; j < n; j += W) {
      dot = fma(a[j], b[j], dot);
      if (op == PROJECT) sq = fma(b[j], b[j], sq);
    }
    dot = reduce_row(cache, dot, 0, lane, W);
    if (op == PROJECT) sq = reduce_row(second, sq, 0, lane, W);
    for (uint j = lane; j < n; j += W) out[j] = op == PROJECT ? dot / sq * b[j] : fma(-2 * dot, b[j], a[j]);
  }
}
)";

template<op Op, real T, usize W>
[[nodiscard]] i32
apply(plan<T, W> &p, view<T> a, view<T> b, view<T> out) noexcept
{
  if ( !matrix::gpu::__conform(a, out) || !matrix::gpu::__conform(b, out) ) return cl::invalid_value;
  if ( i32 e = a.check(p) ) return e;
  if constexpr ( Op != op::normalize )
    if ( i32 e = b.check(p) ) return e;
  if ( i32 e = out.check(p) ) return e;
  if ( !a.size() ) return 0;
  if ( a.cols > 4 && a.cols <= 64 && a.cols <= W ) {
    u32 shift = 3;
    while ( (1u << shift) < a.cols ) ++shift;
    if ( a.rows <= matrix::gpu::max_count >> shift )
      return p.template launch<source>("mc_packed", a.rows << shift, a.data.storage(), b.data.storage(), out.data.storage(),
                                       static_cast<u32>(a.rows), static_cast<u32>(a.cols), static_cast<u32>(a.ld), static_cast<u32>(b.ld),
                                       static_cast<u32>(out.ld), static_cast<u32>(Op), shift);
  }
  const bool wide = a.cols > 4 && a.rows <= matrix::gpu::max_count / W;
  const char *entry = wide ? "mc_wide" : a.cols >= 2 && a.cols <= 4 ? "mc_short" : "mc_rows";
  return p.template launch<source>(entry, wide ? W * a.rows : a.rows, a.data.storage(), b.data.storage(), out.data.storage(),
                                   static_cast<u32>(a.rows), static_cast<u32>(a.cols), static_cast<u32>(a.ld), static_cast<u32>(b.ld),
                                   static_cast<u32>(out.ld), static_cast<u32>(Op));
}
}      // namespace __rows

template<real T, usize W>
[[nodiscard]] i32
outer(plan<T, W> &p, const buffer<T> &a, const buffer<T> &b, view<T> out) noexcept
{
  if ( i32 e = out.check(p) ) return e;
  if ( !out.size() ) return 0;
  if ( i32 e = p.check(out.rows, a) ) return e;
  if ( i32 e = p.check(out.cols, b) ) return e;
  if ( &a == &out.data || &b == &out.data ) return cl::copy_overlap;
  return p.template launch<__rows::source>("mc_outer", out.rows * out.cols, a.storage(), b.storage(), out.data.storage(),
                                           static_cast<u32>(out.rows), static_cast<u32>(out.cols), static_cast<u32>(out.ld));
}

template<real T, usize W>
[[nodiscard]] i32
normalize(plan<T, W> &p, view<T> a, view<T> out) noexcept
{
  return __rows::apply<__rows::op::normalize>(p, a, a, out);
}

template<real T, usize W>
[[nodiscard]] i32
project(plan<T, W> &p, view<T> a, view<T> b, view<T> out) noexcept
{
  return __rows::apply<__rows::op::project>(p, a, b, out);
}

template<real T, usize W>
[[nodiscard]] i32
reflect(plan<T, W> &p, view<T> a, view<T> b, view<T> out) noexcept
{
  return __rows::apply<__rows::op::reflect>(p, a, b, out);
}
}      // namespace micron::math::linalg::gpu
