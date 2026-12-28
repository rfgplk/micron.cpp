//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "blas.hpp"
#include "level3.hpp"

namespace micron::math::blas::gpu
{
using compute::gpu::batch_view;
using parallel::gpu::buffer;

namespace __batch
{
inline constexpr char source[] = R"(
// NOTE: keep short dot products in registers instead of allocating an entire group
kernel void mc_short_dot(global const T *x, global const T *y, global T *out, uint count, uint n, uint sx, uint sy) {
  uint b = get_global_id(0);
  if (b >= count) return;
  x += b * sx;
  y += b * sy;
  uint j = 0;
  T4 acc = (T4)0;
  for (; j + 4 <= n; j += 4) acc = fma(vload4(0, x + j), vload4(0, y + j), acc);
  T sum = (acc.x + acc.y) + (acc.z + acc.w);
  for (; j < n; ++j) sum = fma(x[j], y[j], sum);
  out[b] = sum;
}

kernel void mc_batch_small(global const T *a, global const T *b, global T *c, uint4 dim, uint4 ld,
                           uint4 stride, T alpha, T beta) {
  uint i = get_global_id(0) * 4;
  if (i >= dim.x) return;
  uint batch = i / dim.y, pos = i % dim.y, r = pos / dim.z, col = pos % dim.z;
  a += batch * stride.x;
  b += batch * stride.y;
  c += batch * stride.z + r * ld.z + col;
  T4 acc = (T4)0;
  for (uint t = 0; t < dim.w; ++t) {
    T u = (ld.w & 8) ? a[t * ld.x + r] : a[r * ld.x + t];
    T4 v;
    if (ld.w & 16) {
      for (uint j = 0; j < 4; ++j) v[j] = b[(col + j) * ld.y + t];
    } else v = vload4(0, b + t * ld.y + col);
    acc = fma((T4)u, v, acc);
  }
  acc *= alpha;
  if (beta != 0) acc = fma((T4)beta, vload4(0, c), acc);
  vstore4(acc, 0, c);
}

// NOTE: one work item per result covers narrow rows without crossing row or batch padding
kernel void mc_batch_scalar(global const T *a, global const T *b, global T *c, uint4 dim, uint4 ld,
                            uint4 stride, T alpha, T beta) {
  uint i = get_global_id(0);
  if (i >= dim.x) return;
  uint batch = i / dim.y, pos = i % dim.y, r = pos / dim.z, col = pos % dim.z;
  uint ta = ld.w & 8, tb = ld.w & 16;
  a += batch * stride.x + (ta ? r : r * ld.x);
  b += batch * stride.y + (tb ? col * ld.y : col);
  c += batch * stride.z + r * ld.z + col;
  T acc = 0;
  for (uint t = 0; t < dim.w; ++t)
    acc = fma(a[ta ? t * ld.x : t], b[tb ? t : t * ld.y], acc);
  *c = beta == 0 ? alpha * acc : fma(beta, *c, alpha * acc);
}

kernel void mc_batch_scale(global T *a, uint count, uint cols, uint size, uint ld, uint stride, T beta) {
  uint i = get_global_id(0);
  if (i >= count) return;
  uint pos = i % size;
  uint j = (i / size) * stride + (pos / cols) * ld + pos % cols;
  a[j] = beta == 0 ? (T)0 : beta * a[j];
}

kernel void mc_batch_axpby(global const T *x, global T *y, uint count, uint n, uint sx, uint sy, T alpha, T beta) {
  uint i = get_global_id(0);
  if (i >= count) return;
  uint b = i / n, j = i % n;
  y += b * sy + j;
  T v = beta == 0 ? (T)0 : beta * *y;
  *y = alpha == 0 ? v : fma(alpha, x[b * sx + j], v);
}

kernel void mc_long_dot(global const T *x, global const T *y, global T *out, uint n, uint sx, uint sy) {
  local T acc[W];
  uint b = get_group_id(0), lane = get_local_id(0);
  x += b * sx;
  y += b * sy;
  T sum = 0;
  for (uint j = lane; j < n; j += W) sum = fma(x[j], y[j], sum);
  acc[lane] = sum;
  for (uint d = W / 2; d; d >>= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (lane < d) acc[lane] = sum += acc[lane + d];
  }
  if (!lane) out[b] = sum;
}

// NOTE: share a group across short vectors and keep consecutive inputs together
kernel void mc_batch_dot(global const T *x, global const T *y, global T *out, uint count, uint n, uint sx, uint sy, uint width) {
  local T acc[W];
  uint b = get_global_id(0) / width, i = get_local_id(0), lane = i % width;
  T sum = 0;
  if (b < count) {
    x += b * sx;
    y += b * sy;
    T4 v = (T4)0;
    uint j = 4 * lane;
    for (; j + 4 <= n; j += 4 * width) v = fma(vload4(0, x + j), vload4(0, y + j), v);
    sum = (v.x + v.y) + (v.z + v.w);
    for (; j < n; ++j) sum = fma(x[j], y[j], sum);
  }
  acc[i] = sum;
  for (uint d = width / 2; d; d >>= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (lane < d) acc[i] = sum += acc[i + d];
  }
  if (!lane && b < count) out[b] = sum;
}

kernel void mc_batch_ger(global T *a, global const T *x, global const T *y, uint count, uint n,
                         uint size, uint4 stride, T alpha) {
  uint i = get_global_id(0) * (n % 4 == 0 ? 4 : 1);
  if (i >= count) return;
  uint b = i / size, pos = i % size, row = pos / n, col = pos % n;
  a += b * stride.x + row * stride.w + col;
  T scale = alpha * x[b * stride.y + row];
  y += b * stride.z + col;
  if (n % 4 == 0) vstore4(fma((T4)scale, vload4(0, y), vload4(0, a)), 0, a);
  else *a = fma(scale, *y, *a);
}
)";

template<real T, usize W>
[[nodiscard]] i32
vectors(plan<T, W> &p, batch_view<T> x, batch_view<T> y) noexcept
{
  if ( x.count != y.count || x.rows != 1 || y.rows != 1 ) return cl::invalid_value;
  if ( i32 e = x.check(p) ) return e;
  return y.check(p);
}
}      // namespace __batch

template<real T, usize W>
[[nodiscard]] i32
axpby_batched(plan<T, W> &p, batch_view<T> x, batch_view<T> y, __value_t<T> alpha, __value_t<T> beta) noexcept
{
  if ( x.cols != y.cols ) return cl::invalid_value;
  if ( i32 e = __batch::vectors(p, x, y) ) return e;
  if ( !x.size() || (alpha == 0 && beta == 1) ) return 0;
  if ( alpha != 0 )
    if ( i32 e = x.read(p) ) return e;
  if ( i32 e = beta == 0 ? y.write(p) : y.update(p) ) return e;
  if ( alpha != 0 && &x.data == &y.data && x.stride != y.stride && x.count > 1 ) return cl::copy_overlap;
  const usize n = x.cols * x.count;
  if ( x.stride == x.cols && y.stride == y.cols ) return axpby(p, x.data, y.data, n, alpha, beta);
  return p.template launch<__batch::source>("mc_batch_axpby", n, x.data.storage(), y.data.storage(), u32(n), u32(x.cols), u32(x.stride),
                                            u32(y.stride), alpha, beta);
}

template<real T, usize W>
[[nodiscard]] i32
dot_batched(plan<T, W> &p, batch_view<T> x, batch_view<T> y, buffer<T> &out) noexcept
{
  if ( x.cols != y.cols ) return cl::invalid_value;
  if ( i32 e = __batch::vectors(p, x, y) ) return e;
  if ( i32 e = x.read(p) ) return e;
  if ( i32 e = y.read(p) ) return e;
  if ( i32 e = p.write(x.count, out) ) return e;
  if ( !x.count ) return 0;
  if ( !x.cols ) return p.device().fill(out.storage(), T{}, x.count * sizeof(T));
  if ( &x.data == &out || &y.data == &out ) return cl::copy_overlap;
  if ( x.cols >= math::gemm::gpu::__impl::deep ) {
    const __level3::tuple ld{ { u32(x.ld), u32(y.ld), 1, 16 } }, stride{ { u32(x.stride), u32(y.stride), 1, 0 } };
    return math::gemm::gpu::__impl::contract(p, x.data.storage(), y.data.storage(), out.storage(), 1, 1, x.cols, ld, T(1), T{}, x.count,
                                             stride);
  }
  if ( x.cols <= 12 )
    return p.template launch<__batch::source>("mc_short_dot", x.count, x.data.storage(), y.data.storage(), out.storage(), u32(x.count),
                                              u32(x.cols), u32(x.stride), u32(y.stride));
  if ( x.cols >= 2 * W )
    return p.template launch<__batch::source>("mc_long_dot", x.count * W, x.data.storage(), y.data.storage(), out.storage(), u32(x.cols),
                                              u32(x.stride), u32(y.stride));
  usize width = 4;
  while ( width < W && width * 4 < x.cols ) width *= 2;
  if ( width > W ) width = W;
  return p.template launch<__batch::source>("mc_batch_dot", x.count * width, x.data.storage(), y.data.storage(), out.storage(),
                                            u32(x.count), u32(x.cols), u32(x.stride), u32(y.stride), u32(width));
}

template<real T, usize W>
[[nodiscard]] i32
ger_batched(plan<T, W> &p, batch_view<T> a, batch_view<T> x, batch_view<T> y, __value_t<T> alpha = 1) noexcept
{
  if ( a.rows != x.cols || a.cols != y.cols || a.count != x.count ) return cl::invalid_value;
  if ( i32 e = a.check(p) ) return e;
  if ( i32 e = __batch::vectors(p, x, y) ) return e;
  if ( !a.size() || alpha == 0 ) return 0;
  if ( i32 e = a.update(p) ) return e;
  if ( i32 e = x.read(p) ) return e;
  if ( i32 e = y.read(p) ) return e;
  if ( &a.data == &x.data || &a.data == &y.data ) return cl::copy_overlap;
  const usize size = a.rows * a.cols, n = size * a.count;
  const __level3::tuple stride{ { u32(a.stride), u32(x.stride), u32(y.stride), u32(a.ld) } };
  return p.template launch<__batch::source>("mc_batch_ger", a.cols % 4 ? n : n / 4, a.data.storage(), x.data.storage(), y.data.storage(),
                                            u32(n), u32(a.cols), u32(size), stride, alpha);
}

template<bool TransA = false, bool TransB = false, real T, usize W>
[[nodiscard]] i32
gemm_batched(plan<T, W> &p, batch_view<T> a, batch_view<T> b, batch_view<T> c, __value_t<T> alpha = 1, __value_t<T> beta = 0) noexcept
{
  const usize m = c.rows, n = c.cols, k = TransA ? a.rows : a.cols;
  if ( a.count != c.count || b.count != c.count || (TransA ? a.cols : a.rows) != m || (TransB ? b.cols : b.rows) != k
       || (TransB ? b.rows : b.cols) != n )
    return cl::invalid_value;
  if ( i32 e = a.check(p) ) return e;
  if ( i32 e = b.check(p) ) return e;
  if ( i32 e = c.check(p) ) return e;
  if ( !c.size() ) return 0;
  if ( !k || alpha == 0 ) {
    if ( beta == 1 ) return 0;
    if ( i32 e = beta == 0 ? c.write(p) : c.update(p) ) return e;
    const usize size = m * n, total = size * c.count;
    return p.template launch<__batch::source>("mc_batch_scale", total, c.data.storage(), u32(total), u32(n), u32(size), u32(c.ld),
                                              u32(c.stride), beta);
  }
  if ( i32 e = a.read(p) ) return e;
  if ( i32 e = b.read(p) ) return e;
  if ( i32 e = beta == 0 ? c.write(p) : c.update(p) ) return e;
  if ( &a.data == &c.data || &b.data == &c.data ) return cl::copy_overlap;
  constexpr u32 flags = (TransA ? 8u : 0u) | (TransB ? 16u : 0u);
  const __level3::tuple ld{ { u32(a.ld), u32(b.ld), u32(c.ld), flags } };
  const __level3::tuple stride{ { u32(a.stride), u32(b.stride), u32(c.stride), 0 } };
  // NOTE: a tiled launch can exceed the work item limit even when all batch views fit
  if ( (m <= 16 && n <= 16 && k <= 16 && (!TransB || n <= 8))
       || (k < math::gemm::gpu::__impl::deep && !__level3::fits<W>(m, n, c.count)) ) {
    const usize size = m * n, total = size * c.count;
    const __level3::tuple dim{ { u32(total), u32(size), u32(n), u32(k) } };
    return p.template launch<__batch::source>(n % 4 ? "mc_batch_scalar" : "mc_batch_small", n % 4 ? total : total / 4, a.data.storage(),
                                              b.data.storage(), c.data.storage(), dim, ld, stride, alpha, beta);
  }
  return __level3::product<__level3::kind::general>(p, a.data.storage(), b.data.storage(), c.data.storage(), m, n, k, ld, alpha, beta,
                                                    c.count, stride);
}
}      // namespace micron::math::blas::gpu
