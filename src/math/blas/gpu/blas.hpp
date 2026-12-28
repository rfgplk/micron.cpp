//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../../parallel/gpu/elementwise.hpp"
#include "../../../parallel/gpu/memory.hpp"
#include "../../../parallel/gpu/numeric.hpp"
#include "../../gemm/gpu/gemm.hpp"
#include "../../matrix/gpu/view.hpp"

namespace micron::math::blas::gpu
{
using micron::math::gemm::gpu::gemm;
using micron::math::matrix::gpu::real;
using micron::math::matrix::gpu::view;
using micron::parallel::gpu::__value_t;
using micron::parallel::gpu::buffer;
using micron::parallel::gpu::max_count;
using micron::parallel::gpu::plan;

template<real T, usize W>
[[nodiscard]] i32
dot(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, usize n, T &result) noexcept
{
  return parallel::gpu::inner_product(p, x, y, n, T{}, result);
}

template<real T, usize W>
[[nodiscard]] i32
scal(plan<T, W> &p, buffer<T> &x, usize n, __value_t<T> alpha) noexcept
{
  if ( alpha == 0 ) return parallel::gpu::fill(p, x, n, T{});
  return parallel::gpu::multiply(p, x, n, alpha);
}

template<real T, usize W>
[[nodiscard]] i32
axpy(plan<T, W> &p, const buffer<T> &x, buffer<T> &y, usize n, __value_t<T> alpha) noexcept
{
  if ( alpha == 0 ) return p.check(n, x, y);
  return parallel::gpu::transform<"fma(a,x,y)">(p, x, y, y, n, alpha);
}

template<real T, usize W>
[[nodiscard]] i32
axpby(plan<T, W> &p, const buffer<T> &x, buffer<T> &y, usize n, __value_t<T> alpha, __value_t<T> beta) noexcept
{
  if ( alpha == 0 ) {
    if ( i32 e = p.check(n, x, y) ) return e;
    if ( beta == 1 ) return 0;
    return scal(p, y, n, beta);
  }
  if ( beta == 0 ) return parallel::gpu::transform<"a*x">(p, x, y, n, alpha);
  return parallel::gpu::transform<"fma(a,x,b*y)">(p, x, y, y, n, alpha, beta);
}

inline constexpr char __blas_source[] = R"(
// NOTE: represent partial sums of squares by a scale and a dimensionless sum
typedef struct { T scale; T sum; } Pair;

inline Pair combine(Pair a, Pair b, uint norm) {
  if (!norm) return (Pair){0, a.sum + b.sum};
  if (isnan(a.scale) || isnan(b.scale)) return (Pair){NAN, 1};
  if (a.scale < b.scale) { Pair tmp = a; a = b; b = tmp; }
  if (b.scale == 0 || isinf(a.scale)) return a;
  T r = b.scale / a.scale;
  return (Pair){a.scale, fma(r, r * b.sum, a.sum)};
}

kernel void mc_norm(global const T *x, global const Pair *partial, global Pair *out, uint n, uint pass, uint norm) {
  Pair acc = {0, 0};
  uint lane = get_local_id(0);
  if (pass) {
    for (uint i = lane; i < n; i += W) acc = combine(acc, partial[i], norm);
  } else {
    uint i = get_global_id(0) * 4;
    for (; i + 4 <= n; i += get_global_size(0) * 4) {
      T4 v = fabs(vload4(0, x + i));
      if (norm) {
        // NOTE: scale a full vector before squaring to avoid overflow and underflow
        T scale = any(isnan(v)) ? NAN : fmax(fmax(v.x, v.y), fmax(v.z, v.w));
        if (scale != 0) {
          T4 unit = v / scale;
          acc = combine(acc, (Pair){scale, isinf(scale) ? (T)1 : dot(unit, unit)}, 1);
        }
      } else acc.sum += (v.x + v.y) + (v.z + v.w);
    }
    for (; i < n; ++i) {
      if (norm) acc = combine(acc, (Pair){fabs(x[i]), 1}, 1);
      else acc.sum += fabs(x[i]);
    }
  }
  local Pair tile[W];
  tile[lane] = acc;
  for (uint step = W / 2; step; step >>= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (lane < step) {
      acc = combine(acc, tile[lane + step], norm);
      tile[lane] = acc;
    }
  }
  if (!lane) {
    if (get_num_groups(0) == 1) acc.scale = norm ? acc.scale * sqrt(acc.sum) : acc.sum;
    out[get_group_id(0)] = acc;
  }
}

inline void store_y(global T *y, uint i, T sum, T alpha, T beta) {
  y[i] = beta == 0 ? alpha * sum : fma(alpha, sum, beta * y[i]);
}

kernel void mc_rows(global const T *a, global const T *x, global T *y, uint m, uint n, uint ld, T alpha, T beta) {
  uint row = get_group_id(0), lane = get_local_id(0);
  uint j = lane * 4;
  T4 acc = (T4)0;
  for (; j + 4 <= n; j += W * 4)
    acc = fma(vload4(0, a + row * ld + j), vload4(0, x + j), acc);
  T sum = (acc.x + acc.y) + (acc.z + acc.w);
  for (; j < n; ++j) sum = fma(a[row * ld + j], x[j], sum);
  local T tile[W];
  tile[lane] = sum;
  for (uint step = W / 2; step; step >>= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (lane < step) tile[lane] = sum += tile[lane + step];
  }
  if (!lane) store_y(y, row, sum, alpha, beta);
}

kernel void mc_direct(global const T *a, global const T *x, global T *y, uint m, uint n, uint rs, uint cs, T alpha, T beta) {
  uint row = get_global_id(0);
  if (row >= m) return;
  T sum = 0;
  for (uint j = 0; j < n; ++j) sum = fma(a[row * rs + j * cs], x[j], sum);
  store_y(y, row, sum, alpha, beta);
}

// NOTE: use more lanes per dot product when few output columns are available
inline void columns(global const T *a, global const T *x, global T *y, uint m, uint n, uint ld, T alpha, T beta,
                    local T *tile, uint width) {
  uint lane = get_local_id(0), col = get_group_id(0) * width + lane % width;
  T sum = 0;
  if (col < n)
    for (uint i = lane / width; i < m; i += W / width) sum = fma(a[i * ld + col], x[i], sum);
  tile[lane] = sum;
  for (uint step = W / 2; step >= width; step >>= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (lane < step) tile[lane] = sum += tile[lane + step];
  }
  if (lane < width && col < n) store_y(y, col, sum, alpha, beta);
}

#define COLUMNS(width) \
kernel void mc_cols_##width(global const T *a, global const T *x, global T *y, uint m, uint n, uint ld, T alpha, T beta) { \
  local T tile[W]; \
  columns(a, x, y, m, n, ld, alpha, beta, tile, W < width ? W : width); \
}
COLUMNS(1)
COLUMNS(4)
COLUMNS(16)

kernel void mc_ger4(global T *a, global const T *x, global const T *y, uint size, uint n, uint ld, T alpha) {
  uint i = get_global_id(0) * 4;
  if (i >= size) return;
  uint r = i / n, c = i - r * n, at = r * ld + c;
  vstore4(fma((T4)(alpha * x[r]), vload4(0, y + c), vload4(0, a + at)), 0, a + at);
}

kernel void mc_ger(global T *a, global const T *x, global const T *y, uint size, uint n, uint ld, T alpha) {
  uint i = get_global_id(0);
  if (i >= size) return;
  uint r = i / n, c = i - r * n, at = r * ld + c;
  a[at] = fma(alpha * x[r], y[c], a[at]);
}
)";

template<bool Norm, real T, usize W>
[[nodiscard]] i32
__norm(plan<T, W> &p, const buffer<T> &x, usize n, T &result) noexcept
{
  if ( !n ) {
    result = T{};
    return 0;
  }
  if ( i32 e = p.read(n, x) ) return e;
  constexpr usize stride = sizeof(T) * 2;
  const usize blocks = 1 + (n - 1) / (4 * W);
  const usize groups = blocks < 256 ? blocks : 256;
  if ( i32 e = p.reserve(groups * stride, groups > 1 ? stride : 0) ) return e;
  auto pass = [&](bool final, usize work, usize count) {
    return p.template launch<__blas_source>("mc_norm", work, x.storage(), p.scratch(), p.scratch(final), static_cast<u32>(count),
                                            static_cast<u32>(final), static_cast<u32>(Norm));
  };
  if ( i32 e = pass(false, groups * W, n) ) return e;
  if ( groups > 1 )
    if ( i32 e = pass(true, W, groups) ) return e;
  return p.device().read(p.scratch(groups > 1), &result, sizeof(T));
}

template<real T, usize W>
[[nodiscard]] i32
asum(plan<T, W> &p, const buffer<T> &x, usize n, T &result) noexcept
{
  return __norm<false>(p, x, n, result);
}

template<real T, usize W>
[[nodiscard]] i32
nrm2(plan<T, W> &p, const buffer<T> &x, usize n, T &result) noexcept
{
  return __norm<true>(p, x, n, result);
}

template<bool Transpose = false, real T, usize W>
[[nodiscard]] i32
gemv(plan<T, W> &p, view<T> a, const buffer<T> &x, buffer<T> &y, __value_t<T> alpha = 1, __value_t<T> beta = 0) noexcept
{
  if ( i32 e = a.check(p) ) return e;
  const usize inner = Transpose ? a.rows : a.cols, outer = Transpose ? a.cols : a.rows;
  if ( !outer ) return 0;
  if ( i32 e = p.check(outer, y) ) return e;
  if ( !inner || alpha == 0 ) {
    if ( beta == 1 ) return 0;
    if ( beta == 0 ) return parallel::gpu::fill(p, y, outer, T{});
    return scal(p, y, outer, beta);
  }
  if ( i32 e = a.read(p) ) return e;
  if ( i32 e = beta == 0 ? p.write(outer, y) : p.update(outer, y) ) return e;
  if ( i32 e = p.read(inner, x) ) return e;
  if ( &x == &y || &a.data == &y ) return cl::copy_overlap;
  if ( inner >= math::gemm::gpu::__impl::deep ) {
    const math::gemm::gpu::__impl::tuple ld{ { u32(a.ld), 1, 1, Transpose ? 8u : 0u } };
    return math::gemm::gpu::__impl::contract(p, a.data.storage(), x.storage(), y.storage(), outer, 1, inner, ld, alpha, beta);
  }
  auto run = [&](const char *entry, usize work) {
    return p.template launch<__blas_source>(entry, work, a.data.storage(), x.storage(), y.storage(), static_cast<u32>(a.rows),
                                            static_cast<u32>(a.cols), static_cast<u32>(a.ld), alpha, beta);
  };
  if constexpr ( Transpose ) {
    constexpr usize narrow = W < 4 ? W : 4;
    constexpr usize wide = W < 16 ? W : 16;
    if ( outer < 128 && inner >= W ) return run("mc_cols_1", outer * W);
    if ( outer < 2048 && inner >= W / narrow ) return run("mc_cols_4", outer * (W / narrow));
    if ( inner >= W / wide ) return run("mc_cols_16", outer * (W / wide));
  } else {
    if ( inner >= W / 2 && outer <= max_count / W ) return run("mc_rows", outer * W);
  }
  return p.template launch<__blas_source>("mc_direct", outer, a.data.storage(), x.storage(), y.storage(), static_cast<u32>(outer),
                                          static_cast<u32>(inner), static_cast<u32>(Transpose ? 1 : a.ld),
                                          static_cast<u32>(Transpose ? a.ld : 1), alpha, beta);
}

template<real T, usize W>
[[nodiscard]] i32
ger(plan<T, W> &p, view<T> a, const buffer<T> &x, const buffer<T> &y, __value_t<T> alpha = 1) noexcept
{
  if ( i32 e = a.check(p) ) return e;
  if ( !a.rows || !a.cols || alpha == 0 ) return 0;
  if ( i32 e = a.update(p) ) return e;
  if ( i32 e = p.read(a.rows, x) ) return e;
  if ( i32 e = p.read(a.cols, y) ) return e;
  if ( &a.data == &x || &a.data == &y ) return cl::copy_overlap;
  const bool wide = a.cols % 4 == 0;
  return p.template launch<__blas_source>(wide ? "mc_ger4" : "mc_ger", a.rows * (wide ? a.cols / 4 : a.cols), a.data.storage(), x.storage(),
                                          y.storage(), static_cast<u32>(a.rows * a.cols), static_cast<u32>(a.cols), static_cast<u32>(a.ld),
                                          alpha);
}
}      // namespace micron::math::blas::gpu
