//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../blas/gpu/level3.hpp"

namespace micron::math::linalg::gpu
{
using compute::gpu::plan;
using compute::gpu::real;
using compute::gpu::view;
using parallel::gpu::buffer;

namespace __spd
{

inline constexpr char source[] = R"(
#define BLOCK (W < 16 ? W : 16)

kernel void mc_lower(global const T *a, global T *l, global T *diag, uint n, uint lda, uint ld) {
  uint at = get_global_id(0), i = at / n, j = at % n;
  if (i >= n) return;
  T value = j <= i ? a[i * lda + j] : (T)0;
  if (i == j) diag[i] = value;
  l[i * ld + j] = value;
}

// NOTE: factor a diagonal block and solve for all rows directly below it
// NOTE: only lane zero records failed pivots across the ordered panel launches
kernel void mc_panel(global T *l, global const T *diag, global uint *ok, uint n, uint ld, uint base, T rtol) {
  local T col[BLOCK][BLOCK + 1];
  uint lane = get_local_id(0), len = min((uint)BLOCK, n - base);
  l += base * ld + base;
  local uint valid;
  if (!lane) valid = 1;
  barrier(CLK_LOCAL_MEM_FENCE);
  for (uint start = 0; start < n - base; start += W) {
    uint i = start + lane;
    T v[BLOCK];
    #pragma unroll
    for (uint j = 0; j < BLOCK; ++j) v[j] = i < n - base && j < len ? l[i * ld + j] : 0;
    for (uint j = 0; j < len; ++j) {
      if (!start) {
        if (lane == j) {
          if (!(v[j] > rtol * fabs(diag[base + j])) || !isfinite(v[j])) {
            valid = 0;
            v[j] = 1;
          }
          col[j][j] = v[j] = sqrt(v[j]);
        }
        barrier(CLK_LOCAL_MEM_FENCE);
      }
      if (i > j) {
        v[j] /= col[j][j];
        if (i < len) col[j][i] = v[j];
      }
      if (!start) barrier(CLK_LOCAL_MEM_FENCE);
      if (i >= j && i < n - base) l[i * ld + j] = v[j];
      for (uint t = j + 1; t < len; ++t) v[t] = fma(-v[j], col[j][t], v[t]);
    }
  }
  if (!lane && (!base || !valid)) *ok = valid;
}

kernel void mc_eye(global T *x, uint n, uint ld) {
  uint at = get_global_id(0), i = at / n, j = at % n;
  if (i < n) x[i * ld + j] = i == j;
}

kernel void mc_logdet(global const T *l, global T *result, uint n, uint ld) {
  local T acc[W];
  uint lane = get_local_id(0);
  T sum = 0;
  for (uint i = lane; i < n; i += W) sum += log(l[i * ld + i]);
  acc[lane] = sum;
  for (uint d = W / 2; d; d >>= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    if (lane < d) acc[lane] = sum += acc[lane + d];
  }
  if (!lane) *result = 2 * sum;
}
)";
// NOTE: a rounded Schur complement may leave a small positive pivot for a singular matrix.
// Compare with the original diagonal so independent row scaling preserves the test.
template<real T> inline constexpr T tolerance = T(4) * numeric_limits<T>::epsilon();
}      // namespace __spd

template<real T, usize W>
[[nodiscard]] i32
chol(plan<T, W> &p, view<T> a, view<T> l, bool &spd, parallel::gpu::__value_t<T> rtol = __spd::tolerance<T>) noexcept
{
  constexpr usize block = W < 16 ? W : 16;
  const usize n = a.rows;
  if ( a.cols != n || l.rows != n || l.cols != n ) return cl::invalid_value;
  if ( !(rtol >= T{}) || !__builtin_isfinite(rtol) ) return cl::invalid_value;
  if ( i32 e = a.read(p) ) return e;
  if ( i32 e = l.update(p) ) return e;
  if ( !n ) {
    spd = true;
    return 0;
  }
  if ( &a.data == &l.data && a.ld != l.ld ) return cl::copy_overlap;
  if ( i32 e = p.reserve(n * sizeof(T), sizeof(u32)) ) return e;
  auto &factor = l.data.storage();
  if ( i32 e = p.template launch<__spd::source>("mc_lower", n * n, a.data.storage(), factor, p.scratch(), u32(n), u32(a.ld), u32(l.ld)) )
    return e;
  for ( usize base = 0; base < n; base += block ) {
    if ( i32 e = p.template launch<__spd::source>("mc_panel", W, factor, p.scratch(), p.scratch(true), u32(n), u32(l.ld), u32(base), rtol) )
      return e;
    if ( base + block < n ) {
      // NOTE: apply the symmetric rank update to the trailing lower triangle
      const usize start = base + block, tail = n - start;
      const u32 panel = u32(start * l.ld + base), target = u32(start * l.ld + start);
      const blas::gpu::__level3::tuple offset{ { panel, panel, target, 0 } }, ld{ { u32(l.ld), u32(l.ld), u32(l.ld), 16 } };
      if ( i32 e = blas::gpu::__level3::product<blas::gpu::__level3::kind::rank>(p, factor, factor, factor, tail, tail, block, ld, T(-1),
                                                                                 T(1), 1, {}, offset) )
        return e;
    }
  }
  u32 status{};
  if ( i32 e = p.device().read(p.scratch(true), &status, sizeof(status)) ) return e;
  spd = status != 0;
  return 0;
}

template<real T, usize W>
[[nodiscard]] i32
chol_solve(plan<T, W> &p, view<T> l, view<T> x) noexcept
{
  if ( i32 e = blas::gpu::trsm(p, l, x) ) return e;
  return blas::gpu::trsm<blas::side::left, blas::op::trans>(p, l, x);
}

template<real T, usize W>
[[nodiscard]] i32
chol_solve(plan<T, W> &p, view<T> l, buffer<T> &x) noexcept
{
  return chol_solve(p, l, view<T>(x, l.rows, 1));
}

template<real T, usize W>
[[nodiscard]] i32
inv_sympd(plan<T, W> &p, view<T> a, view<T> l, view<T> out, bool &spd, parallel::gpu::__value_t<T> rtol = __spd::tolerance<T>) noexcept
{
  const usize n = a.rows;
  if ( out.rows != n || out.cols != n ) return cl::invalid_value;
  if ( i32 e = out.update(p) ) return e;
  if ( n && &out.data == &l.data ) return cl::copy_overlap;
  if ( i32 e = chol(p, a, l, spd, rtol) ) return e;
  if ( !spd || !n ) return 0;
  if ( i32 e = p.template launch<__spd::source>("mc_eye", n * n, out.data.storage(), u32(n), u32(out.ld)) ) return e;
  return chol_solve(p, l, out);
}

template<real T, usize W>
[[nodiscard]] i32
log_det_sympd(plan<T, W> &p, view<T> a, view<T> l, T &result, bool &spd, parallel::gpu::__value_t<T> rtol = __spd::tolerance<T>) noexcept
{
  if ( i32 e = chol(p, a, l, spd, rtol) ) return e;
  if ( !spd || !a.rows ) {
    result = T{};
    return 0;
  }
  if ( i32 e = p.template launch<__spd::source>("mc_logdet", W, l.data.storage(), p.scratch(), u32(l.rows), u32(l.ld)) ) return e;
  return p.device().read(p.scratch(), &result, sizeof(result));
}
}      // namespace micron::math::linalg::gpu
