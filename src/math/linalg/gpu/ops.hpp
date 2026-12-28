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
  return parallel::gpu::transform<"a==0?x:a==1?y:signbit(x)!=signbit(y)?fma(a,y,fma(-a,x,x)):fma(a,y-x,x)">(p, a, b, out, n, t);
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

#if MC_BITS == 32
typedef float2 T2;
#define LIMIT FLT_MAX
#else
typedef double2 T2;
#define LIMIT DBL_MAX
#endif

// NOTE: scale a direction before squaring it. Reserve power of two headroom
// for the dot product only when the incident vector needs it.
inline T2 scales(T2 peaks, uint n, uint op) {
  T bound = (T)(1u << (32 - clz(n)));
  T s = peaks.x > LIMIT / bound ? bound : (T)1;
  if (op == NORMALIZE && peaks.x != 0) s = peaks.x;
  return (T2)(s, op == PROJECT && peaks.y != 0 ? peaks.y : (T)1);
}

inline T2 reduce_row(local T2 *scratch, T2 x, uint largest, uint lane, uint stride) {
  uint idx = get_local_id(0);
  scratch[idx] = x;
  for (uint d = stride / 2; d; d >>= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (lane < d) {
      T2 y = scratch[idx + d];
      scratch[idx] = x = largest ? fmax(x, y) : x + y;
    }
  }
  barrier(CLK_LOCAL_MEM_FENCE);
  return scratch[idx - lane];
}

inline T coefficient(T2 sums, uint op) {
  if (op == NORMALIZE) return sums.x == 0 ? (T)1 : rsqrt(sums.x);
  return op == PROJECT ? sums.x / sums.y : sums.x;
}

inline T result(T x, T y, T2 scale, T coeff, uint op) {
  if (op == NORMALIZE) return x / scale.x * coeff;
  if (op == PROJECT) return coeff * (y / scale.y) * scale.x;
  return fma((-2 * y) * scale.x, coeff, x);
}

// NOTE: each lane keeps one coordinate while several rows share the group
kernel void mc_packed(global const T *a, global const T *b, global T *out, uint rows, uint n,
                      uint lda, uint ldb, uint ldc, uint op, uint shift) {
  local T2 cache[W];
  uint width = 1u << shift;
  uint i = get_global_id(0) >> shift, j = get_local_id(0) & (width - 1);
  uint valid = i < rows && j < n;
  T x = valid ? a[i * lda + j] : 0, y = valid && op != NORMALIZE ? b[i * ldb + j] : 0;
  T2 scale = scales(reduce_row(cache, fabs((T2)(x, y)), 1, j, width), n, op);
  T u = x / scale.x, v = op == NORMALIZE ? u : y / scale.y;
  barrier(CLK_LOCAL_MEM_FENCE);
  T2 sums = reduce_row(cache, (T2)(u * v, v * v), 0, j, width);
  if (valid) out[i * ldc + j] = result(x, y, scale, coefficient(sums, op), op);
}

// NOTE: keep all coordinates of a short vector in registers
inline T4 load_row(global const T *a, uint n) {
  if (n == 4) return vload4(0, a);
  if (n == 3) return (T4)(vload3(0, a), (T)0);
  if (n == 2) return (T4)(a[0], a[1], 0, 0);
  return (T4)(a[0], 0, 0, 0);
}

inline T peak(T4 v) {
  v = fabs(v);
  return fmax(fmax(v.x, v.y), fmax(v.z, v.w));
}

kernel void mc_short(global const T *a, global const T *b, global T *out, uint rows, uint n,
                    uint lda, uint ldb, uint ldc, uint op) {
  uint i = get_global_id(0);
  if (i >= rows) return;
  T4 x = load_row(a + i * lda, n);
  T4 y = op == NORMALIZE ? (T4)0 : load_row(b + i * ldb, n);
  T2 scale = scales((T2)(peak(x), peak(y)), n, op);
  T4 u = x / scale.x;
  if (op == NORMALIZE) {
    T sq = dot(u, u);
    x = sq == 0 ? u : u * rsqrt(sq);
  } else {
    y /= scale.y;
    T d = dot(u, y);
    x = op == PROJECT ? d / dot(y, y) * y * scale.x : fma((-2 * y) * scale.x, (T4)d, x);
  }
  out += i * ldc;
  if (n == 4) vstore4(x, 0, out);
  else if (n == 3) vstore3(x.s012, 0, out);
  else {
    out[0] = x.s0;
    if (n == 2) out[1] = x.s1;
  }
}

kernel void mc_wide(global const T *a, global const T *b, global T *out, uint rows, uint n,
                    uint lda, uint ldb, uint ldc, uint op) {
  local T2 cache[W];
  uint lane = get_local_id(0);
  for (uint i = get_group_id(0); i < rows; i += get_num_groups(0)) {
    global const T *x = a + i * lda, *y = b + i * ldb;
    T2 peaks = (T2)0;
    for (uint j = lane; j < n; j += W) {
      peaks.x = fmax(peaks.x, fabs(x[j]));
      if (op == PROJECT) peaks.y = fmax(peaks.y, fabs(y[j]));
    }
    T2 scale = scales(reduce_row(cache, peaks, 1, lane, W), n, op);
    T2 sums = (T2)0;
    for (uint j = lane; j < n; j += W) {
      T u = x[j] / scale.x, v = op == NORMALIZE ? u : y[j] / scale.y;
      sums.x = fma(u, v, sums.x);
      if (op == PROJECT) sums.y = fma(v, v, sums.y);
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    T coeff = coefficient(reduce_row(cache, sums, 0, lane, W), op);
    for (uint j = lane; j < n; j += W)
      out[i * ldc + j] = result(x[j], op == NORMALIZE ? (T)0 : y[j], scale, coeff, op);
    barrier(CLK_LOCAL_MEM_FENCE);
  }
}

// NOTE: bound serial work on long rows even when the plan has only two lanes
kernel void mc_chunks(global const T *a, global const T *b, global T2 *partial, global const T2 *params,
                      uint4 dim, uint4 ld, uint peak_pass, uint first) {
  local T2 cache[W];
  uint group = first + get_group_id(0), lane = get_local_id(0), row = group / dim.z;
  uint start = (group % dim.z) * W + lane, step = dim.z * W;
  a += row * ld.x;
  b += row * ld.y;
  T2 part = (T2)0;
  if (peak_pass) {
    for (uint j = start; j < dim.y; j += step) {
      part.x = fmax(part.x, fabs(a[j]));
      if (dim.w == PROJECT) part.y = fmax(part.y, fabs(b[j]));
    }
  } else {
    T2 scale = params[row];
    for (uint j = start; j < dim.y; j += step) {
      T u = a[j] / scale.x, v = dim.w == NORMALIZE ? u : b[j] / scale.y;
      part.x = fma(u, v, part.x);
      if (dim.w == PROJECT) part.y = fma(v, v, part.y);
    }
  }
  T2 total = reduce_row(cache, part, peak_pass, lane, W);
  if (!lane) partial[group] = total;
}

kernel void mc_collect(global const T2 *partial, global T2 *params, uint4 dim, uint peak_pass, uint groups, uint offset, uint first) {
  local T2 cache[W];
  uint group = first + get_group_id(0), row = group / groups, lane = get_local_id(0);
  T2 part = (T2)0;
  for (uint i = (group % groups) * W + lane; i < dim.z; i += groups * W) {
    T2 v = partial[offset + row * dim.z + i];
    part = peak_pass ? fmax(part, v) : part + v;
  }
  T2 total = reduce_row(cache, part, peak_pass, lane, W);
  if (!lane) {
    if (groups > 1) params[2 * dim.x + group] = total;
    else if (peak_pass) params[row] = scales(total, dim.y, dim.w);
    else params[dim.x + row] = (T2)(coefficient(total, dim.w), 0);
  }
}

kernel void mc_result(global const T *a, global const T *b, global T *out, global const T2 *params,
                      uint4 dim, uint4 ld, uint first, uint end) {
  for (uint at = first + get_global_id(0); at < end; at += get_global_size(0)) {
    uint i = at / dim.y, j = at % dim.y;
    out[i * ld.z + j] = result(a[i * ld.x + j], dim.w == NORMALIZE ? (T)0 : b[i * ld.y + j],
                              params[i], params[dim.x + i].x, dim.w);
  }
}
)";

// NOTE: bound both group count and work per submission on long rows
inline constexpr usize max_groups = 16384, max_elements = 1u << 24;

template<real T, usize W, class... Args>
[[nodiscard]] i32
reduce_groups(plan<T, W> &p, const char *entry, usize groups, const Args &...args) noexcept
{
  constexpr usize limit = max_elements / matrix::gpu::__chunks<W>::span;
  for ( usize first = 0; first < groups; first += limit ) {
    const usize count = groups - first < limit ? groups - first : limit;
    if ( i32 e = p.template launch<source>(entry, count * W, args..., u32(first)) ) return e;
  }
  return 0;
}

template<op Op, real T, usize W>
[[nodiscard]] i32
apply(plan<T, W> &p, view<T> a, view<T> b, view<T> out) noexcept
{
  if ( !matrix::gpu::__conform(a, out) || !matrix::gpu::__conform(b, out) ) return cl::invalid_value;
  if ( i32 e = a.read(p) ) return e;
  if constexpr ( Op != op::normalize )
    if ( i32 e = b.read(p) ) return e;
  if ( i32 e = out.write(p) ) return e;
  if ( !a.size() ) return 0;
  if ( a.cols > 4 && a.cols <= 64 && a.cols <= W ) {
    u32 shift = 3;
    while ( (1u << shift) < a.cols ) ++shift;
    if ( a.rows <= matrix::gpu::max_count >> shift )
      return p.template launch<source>("mc_packed", a.rows << shift, a.data.storage(), b.data.storage(), out.data.storage(),
                                       static_cast<u32>(a.rows), static_cast<u32>(a.cols), static_cast<u32>(a.ld), static_cast<u32>(b.ld),
                                       static_cast<u32>(out.ld), static_cast<u32>(Op), shift);
  }
  if ( a.cols > matrix::gpu::__chunks<W>::span ) {
    const matrix::gpu::__chunks<W> split(a.cols);
    const usize blocks = split.blocks;
    const cl::api::cl_uint4 dim{ { u32(a.rows), u32(a.cols), u32(blocks), u32(Op) } }, ld{ { u32(a.ld), u32(b.ld), u32(out.ld), 0 } };
    // NOTE: parameters occupy the first two rows of scratch, followed by any intermediate summaries.
    const bool fold = split.summaries > 1;
    const usize bytes = 2 * sizeof(T) * a.rows;
    if ( i32 e = p.reserve(bytes * blocks, bytes * (2 + (fold ? split.summaries : 0))) ) return e;
    for ( u32 pass = 2; pass; --pass ) {
      if ( i32 e = reduce_groups(p, "mc_chunks", a.rows * blocks, a.data.storage(), b.data.storage(), p.scratch(), p.scratch(true), dim, ld,
                                 pass - 1) )
        return e;
      auto shape = dim;
      if ( fold ) {
        if ( i32 e = reduce_groups(p, "mc_collect", a.rows * split.summaries, p.scratch(), p.scratch(true), dim, pass - 1,
                                   u32(split.summaries), 0u) )
          return e;
        shape.s[2] = u32(split.summaries);
      }
      if ( i32 e
           = reduce_groups(p, "mc_collect", a.rows, p.scratch(fold), p.scratch(true), shape, pass - 1, 1u, fold ? u32(2 * a.rows) : 0u) )
        return e;
    }
    constexpr usize grid = max_groups * W;
    constexpr usize chunk = grid * 64 < max_elements ? grid * 64 : max_elements;
    const usize n = a.rows * a.cols;
    for ( usize first = 0; first < n; first += chunk ) {
      const usize count = n - first < chunk ? n - first : chunk;
      if ( i32 e = p.template launch<source>("mc_result", count < grid ? count : grid, a.data.storage(), b.data.storage(),
                                             out.data.storage(), p.scratch(true), dim, ld, u32(first), u32(first + count)) )
        return e;
    }
    return 0;
  }
  const bool wide = a.cols > 4;
  const usize groups = a.rows < matrix::gpu::max_count / W ? a.rows : matrix::gpu::max_count / W;
  return p.template launch<source>(wide ? "mc_wide" : "mc_short", wide ? W * groups : a.rows, a.data.storage(), b.data.storage(),
                                   out.data.storage(), static_cast<u32>(a.rows), static_cast<u32>(a.cols), static_cast<u32>(a.ld),
                                   static_cast<u32>(b.ld), static_cast<u32>(out.ld), static_cast<u32>(Op));
}
}      // namespace __rows

template<real T, usize W>
[[nodiscard]] i32
outer(plan<T, W> &p, const buffer<T> &a, const buffer<T> &b, view<T> out) noexcept
{
  if ( i32 e = out.write(p) ) return e;
  if ( !out.size() ) return 0;
  if ( i32 e = p.read(out.rows, a) ) return e;
  if ( i32 e = p.read(out.cols, b) ) return e;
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
