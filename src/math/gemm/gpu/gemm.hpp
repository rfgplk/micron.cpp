//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../matrix/gpu/view.hpp"

namespace micron::math::gemm::gpu
{
using matrix::gpu::__value_t;
using matrix::gpu::plan;
using matrix::gpu::real;
using matrix::gpu::view;

namespace __impl
{
inline constexpr char scale[] = R"(
kernel void mc_gemm_scale(global T *c, uint count, uint cols, uint ld, T beta) {
  uint i = get_global_id(0);
  if (i >= count) return;
  uint offset = ld == cols ? i : (i / cols) * ld + (i % cols);
  c[offset] = beta == 0 ? (T)0 : beta * c[offset];
}
)";

template<real T, usize W>
[[nodiscard]] i32
scale_output(plan<T, W> &p, view<T> c, __value_t<T> beta) noexcept
{
  const usize m = c.rows, n = c.cols;
  if ( beta == T(1) ) return 0;
  if ( beta == T(0) && c.ld == n ) return p.device().fill(c.data.storage(), T(0), m * n * sizeof(T));
  return p.template launch<scale>("mc_gemm_scale", m * n, c.data.storage(), static_cast<u32>(m * n), static_cast<u32>(n),
                                  static_cast<u32>(c.ld), beta);
}

// NOTE: stage both panels in shared memory with the contraction dimension first
inline constexpr char body[] = R"(
#define LY (W / LX)
#define TM (LY * MR)
#define TN (LX * 4 * STRIPS)
#if MC_BITS == 32
#define TK 16
#else
#define TK 8
#endif

#ifndef MC_INPUT
#define MC_INPUT T
#define MC_A 0
#define MC_B 0
inline T4 mc_load(global const T *p, uint i, uint j, uint rows, uint cols, uint ld, int full, uint format, int zero) {
  if (full) return vload4(0, p + i * ld + j);
  if (i >= rows || j >= cols) return (T4)0;
  p += i * ld + j;
  if (j + 4 <= cols) return vload4(0, p);
  T4 v = (T4)0;
  for (uint t = 0; t < 4; ++t) if (j + t < cols) v[t] = p[t];
  return v;
}

#endif
#if MC_FLOAT
#define MC_ACC(a,b,c) fma(a,b,c)
#else
#define MC_ACC(a,b,c) ((a)*(b)+(c))
#endif

#if !MC_FLOAT && MC_BITS == 64
#define MC_UPDATE(a,b,c) (convert_long4(convert_int4(a)*convert_int4(b))+(c))
#else
#define MC_UPDATE(a,b,c) MC_ACC(a,b,c)
#endif

inline void mc_stage(global const MC_INPUT *p, uint ld, uint dim, uint k, uint base, uint offset,
                     local T *tile, uint width, uint pitch, int outer, int full, uint format, int zero) {
  for (uint i = 4 * get_local_id(0); i < TK * width; i += 4 * W) {
    if (outer) {
      uint r = i / width, c = i % width;
      T4 v = mc_load(p, offset + r, base + c, k, dim, ld, full, format, zero);
      vstore4(v, 0, tile + r * pitch + c);
    } else {
      uint r = i / TK, c = i % TK;
      T4 v = mc_load(p, base + r, offset + c, dim, k, ld, full, format, zero);
      for (uint t = 0; t < 4; ++t) tile[(c + t) * pitch + r] = v[t];
    }
  }
}

kernel void mc_gemm(global const MC_INPUT *a, global const MC_INPUT *b, global T *c,
                    uint4 dim, uint4 ld, T alpha, T beta) {
  local T as[TK * (TM + 1)], bs[TK * (TN + 1)];
  uint group = get_group_id(0), lane = get_local_id(0);
  uint row = (group / dim.w) * TM, col = (group % dim.w) * TN;
  int full = row + TM <= dim.x && col + TN <= dim.y;
  uint y = lane / LX, x = 4 * (lane % LX);
  // NOTE: each lane accumulates one or two groups of four adjacent columns
  T4 sum[STRIPS][MR];
  for (uint q = 0; q < STRIPS; ++q)
    for (uint r = 0; r < MR; ++r) sum[q][r] = (T4)0;

  for (uint base = 0; base < dim.z; base += TK) {
    int interior = full && base + TK <= dim.z;
    mc_stage(a, ld.x, dim.x, dim.z, row, base, as, TM, TM + 1, TA, interior, MC_A, (int)(ld.w & 255)-128);
    mc_stage(b, ld.y, dim.y, dim.z, col, base, bs, TN, TN + 1, !TB, interior, MC_B, (int)(ld.w >> 8)-128);
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint t = 0; t < TK; ++t) {
      T4 v[STRIPS];
      for (uint q = 0; q < STRIPS; ++q)
        v[q] = vload4(0, bs + t * (TN + 1) + x + q * LX * 4);
      for (uint r = 0; r < MR; ++r) {
        T u = as[t * (TM + 1) + y + r * LY];
        for (uint q = 0; q < STRIPS; ++q) sum[q][r] = MC_UPDATE((T4)u, v[q], sum[q][r]);
      }
    }
    barrier(CLK_LOCAL_MEM_FENCE);
  }

  for (uint q = 0; q < STRIPS; ++q) {
    uint j = col + x + q * LX * 4;
    if (j >= dim.y) return;
    for (uint r = 0; r < MR; ++r) {
      uint i = row + y + r * LY;
      if (i >= dim.x) break;
      global T *dst = c + i * ld.z + j;
      T4 v = sum[q][r] * alpha;
      if (j + 4 <= dim.y) {
        if (beta != 0) v = MC_ACC((T4)beta, vload4(0, dst), v);
        vstore4(v, 0, dst);
      } else {
        for (uint t = 0; t < 4 && j + t < dim.y; ++t)
          dst[t] = beta == 0 ? v[t] : MC_ACC(beta, dst[t], v[t]);
      }
    }
  }
}
)";

template<usize W, bool Compact> struct tile {
  static constexpr usize lanes = W == 256 ? 16 : W < 8 ? W : 8;
  static constexpr usize block = W < 16 ? 8 : 4;
  static constexpr usize strips = !Compact && W >= 16 && W < 256 ? 2 : 1;
  static constexpr usize rows = W / lanes * block, cols = lanes * 4 * strips;

  template<bool TransA, bool TransB>
  static constexpr auto source = micron::parallel::gpu::__kernel_text(
      fixed_string(TransA ? "#define TA 1\n" : "#define TA 0\n"), fixed_string(TransB ? "#define TB 1\n" : "#define TB 0\n"),
      fixed_string("#define LX (W == 256 ? 16 : W < 8 ? W : 8)\n"), fixed_string(block == 4 ? "#define MR 4\n" : "#define MR 8\n"),
      fixed_string(strips == 2 ? "#define STRIPS 2\n" : "#define STRIPS 1\n"), fixed_string(body));
};
}      // namespace __impl

template<bool TransA = false, bool TransB = false, real T, usize W>
[[nodiscard]] i32
gemm(plan<T, W> &p, view<T> a, view<T> b, view<T> c, __value_t<T> alpha = T(1), __value_t<T> beta = T(0)) noexcept
{
  const usize m = c.rows, n = c.cols, k = TransA ? a.rows : a.cols;
  if ( (TransA ? a.cols : a.rows) != m || (TransB ? b.cols : b.rows) != k || (TransB ? b.rows : b.cols) != n ) return cl::invalid_value;
  if ( i32 e = c.check(p) ) return e;
  if ( i32 e = a.check(p) ) return e;
  if ( i32 e = b.check(p) ) return e;
  if ( !m || !n ) return 0;
  if ( !k || alpha == T(0) ) return __impl::scale_output(p, c, beta);
  if ( &a.data == &c.data || &b.data == &c.data ) return cl::copy_overlap;
  auto dispatch = [&]<bool Compact>() -> i32 {
    using tile = __impl::tile<W, Compact>;
    const usize gx = (n + tile::cols - 1) / tile::cols, gy = (m + tile::rows - 1) / tile::rows;
    if ( gy > matrix::gpu::max_count / W / gx ) return cl::invalid_value;
    const cl::api::cl_uint4 dim{ { static_cast<u32>(m), static_cast<u32>(n), static_cast<u32>(k), static_cast<u32>(gx) } };
    const cl::api::cl_uint4 ld{ { static_cast<u32>(a.ld), static_cast<u32>(b.ld), static_cast<u32>(c.ld), 0 } };
    return p.template launch<tile::template source<TransA, TransB>>("mc_gemm", gx * gy * W, a.data.storage(), b.data.storage(),
                                                                    c.data.storage(), dim, ld, alpha, beta);
  };
  // NOTE: use smaller panels when full tiles would yield at most two groups per compute unit
  if constexpr ( W >= 32 && W <= 128 )
    if ( m * n <= u64{ 64 } * W * p.device().info().limits.units ) return dispatch.template operator()<true>();
  return dispatch.template operator()<false>();
}
}      // namespace micron::math::gemm::gpu
