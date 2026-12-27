//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../../parallel/gpu/elementwise.hpp"
#include "view.hpp"

namespace micron::math::matrix::gpu
{
inline constexpr char __matrix_source[] = R"(
#if W >= 128
#define TILE 32u
#else
#define TILE 16u
#endif

// NOTE: the extra column avoids local bank conflicts when the tile is read by column
kernel void mc_transpose(global const T *a, global T *b, uint rows, uint cols, uint lda, uint ldb, uint tiles) {
  local T block[TILE][TILE + 1];
  uint x = (get_group_id(0) % tiles) * TILE, y = (get_group_id(0) / tiles) * TILE;
  for (uint j = get_local_id(0); j < TILE * TILE; j += W) {
    uint r = j / TILE, c = j % TILE;
    if (y + r < rows && x + c < cols) block[r][c] = a[(y + r) * lda + x + c];
  }
  barrier(CLK_LOCAL_MEM_FENCE);
  for (uint j = get_local_id(0); j < TILE * TILE; j += W) {
    uint r = j / TILE, c = j % TILE;
    if (x + r < cols && y + c < rows) b[(x + r) * ldb + y + c] = block[c][r];
  }
}

// NOTE: stream short rows directly instead of staging a mostly empty tile
kernel void mc_strip(global const T *a, global T *b, uint rows, uint cols, uint lda, uint ldb) {
  uint i = get_global_id(0);
  if (cols <= 4) {
    if (i >= rows) return;
    if (cols == 4) {
      T4 v = vload4(0, a + i * lda);
      for (uint j = 0; j < 4; ++j) b[j * ldb + i] = v[j];
    } else for (uint j = 0; j < cols; ++j) b[j * ldb + i] = a[i * lda + j];
  } else {
    if (i >= cols) return;
    if (rows == 4) {
      T4 v;
      for (uint j = 0; j < 4; ++j) v[j] = a[j * lda + i];
      vstore4(v, 0, b + i * ldb);
    } else for (uint j = 0; j < rows; ++j) b[i * ldb + j] = a[j * lda + i];
  }
}

kernel void mc_binary(global const T *a, global const T *b, global T *out, uint rows, uint cols,
                      uint lda, uint ldb, uint ldc, uint op) {
  uint i = get_global_id(0);
  if (i >= rows * cols) return;
  uint r = i / cols, c = i % cols;
  T x = a[r * lda + c], y = b[r * ldb + c];
  out[r * ldc + c] = op == 0 ? x + y : op == 1 ? x - y : x * y;
}
)";

template<real T, usize W>
[[nodiscard]] i32
transpose(plan<T, W> &p, view<T> a, view<T> out) noexcept
{
  if ( a.rows != out.cols || a.cols != out.rows ) return cl::invalid_value;
  if ( i32 e = a.check(p) ) return e;
  if ( i32 e = out.check(p) ) return e;
  if ( !a.size() ) return 0;
  if ( &a.data == &out.data ) return cl::copy_overlap;
  if ( a.cols <= 4 || a.rows <= 4 )
    return p.template launch<__matrix_source>("mc_strip", a.cols <= 4 ? a.rows : a.cols, a.data.storage(), out.data.storage(),
                                              static_cast<u32>(a.rows), static_cast<u32>(a.cols), static_cast<u32>(a.ld),
                                              static_cast<u32>(out.ld));
  constexpr usize tile = W >= 128 ? 32 : 16;
  const usize cols = (a.cols + tile - 1) / tile, rows = (a.rows + tile - 1) / tile;
  if ( rows > max_count / W / cols ) return cl::invalid_value;
  return p.template launch<__matrix_source>("mc_transpose", rows * cols * W, a.data.storage(), out.data.storage(), static_cast<u32>(a.rows),
                                            static_cast<u32>(a.cols), static_cast<u32>(a.ld), static_cast<u32>(out.ld),
                                            static_cast<u32>(cols));
}

template<real T>
[[nodiscard]] constexpr bool
__conform(view<T> a, view<T> out) noexcept
{
  return a.rows == out.rows && a.cols == out.cols && (&a.data != &out.data || a.ld == out.ld);
}

enum class __op : u32 { add, subtract, multiply };

template<__op Op, real T, usize W>
[[nodiscard]] i32
__binary(plan<T, W> &p, view<T> a, view<T> b, view<T> out) noexcept
{
  if ( !__conform(a, out) || !__conform(b, out) ) return cl::invalid_value;
  if ( i32 e = a.check(p) ) return e;
  if ( i32 e = b.check(p) ) return e;
  if ( i32 e = out.check(p) ) return e;
  if ( !a.size() ) return 0;
  if ( a.ld == a.cols && b.ld == a.cols && out.ld == a.cols ) {
    constexpr fixed_string expr(Op == __op::add ? "x+y" : Op == __op::subtract ? "x-y" : "x*y");
    return parallel::gpu::transform<expr>(p, a.data, b.data, out.data, a.size());
  }
  return p.template launch<__matrix_source>("mc_binary", a.rows * a.cols, a.data.storage(), b.data.storage(), out.data.storage(),
                                            static_cast<u32>(a.rows), static_cast<u32>(a.cols), static_cast<u32>(a.ld),
                                            static_cast<u32>(b.ld), static_cast<u32>(out.ld), static_cast<u32>(Op));
}

template<real T, usize W>
[[nodiscard]] i32
add(plan<T, W> &p, view<T> a, view<T> b, view<T> out) noexcept
{
  return __binary<__op::add>(p, a, b, out);
}

template<real T, usize W>
[[nodiscard]] i32
subtract(plan<T, W> &p, view<T> a, view<T> b, view<T> out) noexcept
{
  return __binary<__op::subtract>(p, a, b, out);
}

template<real T, usize W>
[[nodiscard]] i32
hadamard(plan<T, W> &p, view<T> a, view<T> b, view<T> out) noexcept
{
  return __binary<__op::multiply>(p, a, b, out);
}
}      // namespace micron::math::matrix::gpu
