//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../compute/device.hpp"
#include "../../gemm/gpu/gemm.hpp"
#include "../tags.hpp"

namespace micron::math::blas::gpu
{
using compute::gpu::__value_t;
using compute::gpu::max_count;
using compute::gpu::plan;
using compute::gpu::real;
using compute::gpu::view;

namespace __level3
{
enum class kind : u32 { general, rank, rank_two, symmetric, triangular };

inline constexpr char source[] = R"(
#define SIZE (W >= 128 ? 32 : W >= 32 ? 16 : 8)
#define DEPTH 16
#define REPEAT (SIZE * SIZE / (4 * W))
#define STEP (SIZE / REPEAT)
enum { GENERAL, RANK, RANK_TWO, SYMMETRIC, TRIANGULAR };

inline T fetch(global const T *p, uint ld, uint i, uint j, uint trans, uint kind, uint upper, uint unit) {
  uint r = trans ? j : i, c = trans ? i : j;
  if (kind >= SYMMETRIC) {
    if (r == c && unit) return 1;
    if (upper ? r > c : r < c) return kind == TRIANGULAR ? (T)0 : p[c * ld + r];
  }
  return p[r * ld + c];
}

// NOTE: stage both panels in contraction order with padding between consecutive rows
inline void product(global const T *a, global const T *b, global T *c, uint4 dim, uint4 ld,
                    uint4 stride, uint kind, T alpha, T beta, uint4 offset, uint triangular,
                    local T lhs[DEPTH][SIZE + 1], local T rhs[DEPTH][SIZE + 1]) {
  uint batch = triangular ? 0 : get_group_id(0) / stride.w;
  uint group = triangular ? get_group_id(0) : get_group_id(0) % stride.w;
  uint row = group / dim.w * SIZE, col = group % dim.w * SIZE;
  uint flags = ld.w, upper = flags & 1, right = flags & 2, unit = flags & 4;
  uint ta = flags & 8, tb = flags & 16;
  uint rank = kind == RANK || kind == RANK_TWO;
  if (rank && (upper ? row > col : row < col)) return;
  a += batch * stride.x + offset.x;
  b += batch * stride.y + offset.y;
  c += batch * stride.z + offset.z;
  uint lane = get_local_id(0), y = lane / (SIZE / 4), x = 4 * (lane % (SIZE / 4));
  T4 acc[REPEAT];
  for (uint r = 0; r < REPEAT; ++r) acc[r] = (T4)0;
  for (uint pass = 0; pass <= (kind == RANK_TWO); ++pass) {
    global const T *p = pass ? b : a, *q = pass ? a : b;
    uint lp = pass ? ld.y : ld.x, lq = pass ? ld.x : ld.y;
    uint first = 0, end = dim.z, start = right ? col : row;
    uint suffix = !!upper ^ !!(right ? tb : ta) ^ !!right;
    if (triangular) {
      if (suffix) first = start;
      else end = min(end, start + SIZE);
    }
    for (uint base = first; base < end; base += DEPTH) {
      for (uint i = lane; i < SIZE * DEPTH; i += W) {
        uint u = ta ? i % SIZE : i / DEPTH, v = ta ? i / SIZE : i % DEPTH;
        lhs[v][u] = row + u < dim.x && base + v < end
          ? fetch(p, lp, row + u, base + v, ta, right ? GENERAL : kind, upper, unit) : 0;
        u = tb ? i / DEPTH : i % SIZE;
        v = tb ? i % DEPTH : i / SIZE;
        rhs[v][u] = col + u < dim.y && base + v < end
          ? fetch(q, lq, base + v, col + u, tb, right ? kind : GENERAL, upper, unit) : 0;
      }
      barrier(CLK_LOCAL_MEM_FENCE);
      // NOTE: omitted terms must ignore nonfinite entries of the dense operand
      if (triangular && base < start + SIZE && base + DEPTH > start) {
        for (uint t = 0; t < DEPTH; ++t) {
          T4 v = vload4(0, rhs[t] + x);
          for (uint r = 0; r < REPEAT; ++r) {
            uint i = row + y + r * STEP;
            T u = lhs[t][y + r * STEP];
            if (right) {
              for (uint j = 0; j < 4; ++j)
                if (suffix ? col + x + j <= base + t : col + x + j >= base + t) acc[r][j] = fma(u, v[j], acc[r][j]);
            } else if (suffix ? i <= base + t : i >= base + t) acc[r] = fma((T4)u, v, acc[r]);
          }
        }
      } else {
        #pragma unroll
        for (uint t = 0; t < DEPTH; ++t) {
          T4 v = vload4(0, rhs[t] + x);
          for (uint r = 0; r < REPEAT; ++r) acc[r] = fma((T4)lhs[t][y + r * STEP], v, acc[r]);
        }
      }
      barrier(CLK_LOCAL_MEM_FENCE);
    }
  }
  uint j = col + x;
  if (j >= dim.y) return;
  for (uint r = 0; r < REPEAT; ++r) {
    uint i = row + y + r * STEP;
    if (i >= dim.x) break;
    global T *dst = c + i * ld.z + j;
    T4 v = acc[r] * alpha;
    if (j + 4 <= dim.y && (!rank || row != col)) {
      if (beta != 0) v = fma((T4)beta, vload4(0, dst), v);
      vstore4(v, 0, dst);
    } else for (uint t = 0; t < 4 && j + t < dim.y; ++t) {
      if (!rank || (upper ? i <= j + t : i >= j + t)) dst[t] = beta == 0 ? v[t] : fma(beta, dst[t], v[t]);
    }
  }
}

kernel void mc_product(global const T *a, global const T *b, global T *c, uint4 dim, uint4 ld,
                       uint4 stride, uint kind, T alpha, T beta, uint4 offset) {
  local T lhs[DEPTH][SIZE + 1], rhs[DEPTH][SIZE + 1];
  product(a, b, c, dim, ld, stride, kind, alpha, beta, offset, 0, lhs, rhs);
}

kernel void mc_trmm(global const T *a, global const T *b, global T *c, uint4 dim, uint4 ld, T alpha) {
  local T lhs[DEPTH][SIZE + 1], rhs[DEPTH][SIZE + 1];
  product(a, b, c, dim, ld, (uint4)0, TRIANGULAR, alpha, 0, (uint4)0, 1, lhs, rhs);
}

kernel void mc_triangle_scale(global T *c, uint n, uint ld, uint upper, T beta) {
  uint x = get_global_id(0);
  uint i = x / n, j = x % n;
  if (i >= n || (upper ? i > j : i < j)) return;
  c[i * ld + j] = beta == 0 ? (T)0 : beta * c[i * ld + j];
}

kernel void mc_unpack(global const T *packed, global T *b, uint count, uint cols, uint ld) {
  uint i = get_global_id(0);
  if (i < count) b[(i / cols) * ld + i % cols] = packed[i];
}

// NOTE: each group solves one right hand side in blocks of work group width
// NOTE: alternate the pivot broadcasts so one barrier per step suffices
kernel void mc_solve(global const T *a, global T *b, uint n, uint4 step, uint reverse, uint unit, T alpha, uint start) {
  local T pivot[2];
  uint lane = get_local_id(0);
  a += start * (step.x + step.y);
  b += get_group_id(0) * step.w + start * step.z;
  for (uint base = 0; base < n; base += W) {
    uint r = base + lane;
    uint i = reverse ? n - 1 - r : r;
    T value = 0;
    if (r < n) {
      value = alpha * b[i * step.z];
      for (uint j = 0; j < base; ++j) {
        uint col = reverse ? n - 1 - j : j;
        value = fma(-a[i * step.x + col * step.y], b[col * step.z], value);
      }
    }
    uint length = min((uint)W, n - base);
    for (uint j = 0; j < length; ++j) {
      uint col = reverse ? n - 1 - base - j : base + j;
      if (lane == j) {
        if (!unit) value /= a[i * step.x + col * step.y];
        pivot[j & 1] = value;
        b[i * step.z] = value;
      }
      barrier(CLK_LOCAL_MEM_FENCE);
      if (lane > j && r < n) value = fma(-a[i * step.x + col * step.y], pivot[j & 1], value);
    }
    barrier(CLK_GLOBAL_MEM_FENCE);
  }
}
)";

using tuple = cl::api::cl_uint4;

template<usize W>
[[nodiscard]] constexpr usize
tiles(usize n) noexcept
{
  constexpr usize tile = W >= 128 ? 32 : W >= 32 ? 16 : 8;
  return (n + tile - 1) / tile;
}

template<usize W>
[[nodiscard]] constexpr bool
fits(usize m, usize n, usize count) noexcept
{
  return tiles<W>(m) <= max_count / W / tiles<W>(n) / count;
}

template<kind K, real T, usize W>
[[nodiscard]] i32
product(plan<T, W> &p, const cl::buffer &a, const cl::buffer &b, const cl::buffer &c, usize m, usize n, usize k, tuple ld, T alpha, T beta,
        usize count = 1, tuple stride = {}, tuple offset = {}) noexcept
{
  if constexpr ( K == kind::general || K == kind::rank || K == kind::rank_two ) {
    // NOTE: offset subpanels contract at most W columns
    if ( k >= math::gemm::gpu::__impl::deep ) {
      if constexpr ( K != kind::general ) ld.s[3] |= 32u;
      if constexpr ( K == kind::rank_two ) ld.s[3] |= 64u;
      return math::gemm::gpu::__impl::contract(p, a, b, c, m, n, k, ld, alpha, beta, count, stride);
    }
  }
  const usize gx = tiles<W>(n), gy = tiles<W>(m);
  if ( !fits<W>(m, n, count) ) return cl::invalid_value;
  const tuple dim{ { u32(m), u32(n), u32(k), u32(gx) } };
  if constexpr ( K == kind::triangular ) return p.template launch<source>("mc_trmm", gx * gy * W, a, b, c, dim, ld, alpha);
  stride.s[3] = u32(gx * gy);
  return p.template launch<source>("mc_product", gx * gy * count * W, a, b, c, dim, ld, stride, u32(K), alpha, beta, offset);
}

template<kind K, op::op_tag Op, uplo::uplo_tag U, real T, usize W>
[[nodiscard]] i32
rank_update(plan<T, W> &p, view<T> a, view<T> b, view<T> c, T alpha, T beta) noexcept
{
  constexpr bool trans = !same_as<Op, op::none>, upper = same_as<U, uplo::upper>;
  const usize n = c.rows, k = trans ? a.rows : a.cols;
  if ( c.cols != n || (trans ? a.cols : a.rows) != n || a.rows != b.rows || a.cols != b.cols ) return cl::invalid_value;
  if ( i32 e = a.check(p) ) return e;
  if ( i32 e = b.check(p) ) return e;
  if ( i32 e = c.check(p) ) return e;
  if ( !n ) return 0;
  if ( !k || alpha == 0 ) {
    if ( beta == 1 ) return 0;
    if ( i32 e = beta == 0 ? c.write(p) : c.update(p) ) return e;
    return p.template launch<source>("mc_triangle_scale", n * n, c.data.storage(), u32(n), u32(c.ld), u32(upper), beta);
  }
  if ( i32 e = a.read(p) ) return e;
  if ( i32 e = b.read(p) ) return e;
  if ( i32 e = beta == 0 ? c.write(p) : c.update(p) ) return e;
  if ( &a.data == &c.data || &b.data == &c.data ) return cl::copy_overlap;
  constexpr u32 flags = u32(upper) | (trans ? 8u : 16u);
  const tuple ld{ { u32(a.ld), u32(b.ld), u32(c.ld), flags } };
  return product<K>(p, a.data.storage(), b.data.storage(), c.data.storage(), n, n, k, ld, alpha, beta);
}

template<side::side_tag S, op::op_tag Op, uplo::uplo_tag U, diag::diag_tag D, bool Solve, real T, usize W>
[[nodiscard]] i32
triangular(plan<T, W> &p, view<T> a, view<T> b, T alpha) noexcept
{
  constexpr bool right = same_as<S, side::right>, upper = same_as<U, uplo::upper>;
  constexpr bool trans = !same_as<Op, op::none>, unit = same_as<D, diag::unit>;
  const usize n = right ? b.cols : b.rows;
  if ( a.rows != n || a.cols != n ) return cl::invalid_value;
  if ( i32 e = a.check(p) ) return e;
  if ( i32 e = b.check(p) ) return e;
  if ( !b.size() ) return 0;
  if ( alpha == 0 ) return math::gemm::gpu::__impl::scale_output(p, b, T{});
  if ( i32 e = a.read(p) ) return e;
  if ( i32 e = b.update(p) ) return e;
  if ( &a.data == &b.data ) return cl::copy_overlap;
  if constexpr ( Solve ) {
    constexpr bool flip = trans != right;
    const tuple step{ { u32(flip ? 1 : a.ld), u32(flip ? a.ld : 1), u32(right ? 1 : b.ld), u32(right ? b.ld : 1) } };
    const usize rhs = right ? b.rows : b.cols;
    if ( rhs > max_count / W ) return cl::invalid_value;
    constexpr bool reverse = upper != flip;
    auto solve = [&](usize start, usize width, T scale) {
      return p.template launch<source>("mc_solve", rhs * W, a.data.storage(), b.data.storage(), u32(width), step, u32(reverse), u32(unit),
                                       scale, u32(start));
    };
    if ( n <= W + W / 4 || rhs < 16 || W < 16 ) return solve(0, n, alpha);
    // NOTE: solve one diagonal block then update the unsolved rows with a matrix product
    const auto left = right ? b : a, other = right ? a : b;
    constexpr u32 flags = trans ? (right ? 16u : 8u) : 0u;
    const tuple ld{ { u32(left.ld), u32(other.ld), u32(b.ld), flags } };
    for ( usize done = 0; done < n; done += W ) {
      const usize width = n - done < W ? n - done : W;
      const usize remaining = n - done - width;
      const usize start = reverse ? remaining : done;
      const T scale = done ? T(1) : alpha;
      if ( i32 e = solve(start, width, scale) ) return e;
      if ( !remaining ) break;
      const usize next = reverse ? 0 : start + width;
      const u32 panel = u32(start * step.s[2]), coeff = u32(next * step.s[0] + start * step.s[1]);
      const tuple offset{ { right ? panel : coeff, right ? coeff : panel, u32(next * step.s[2]), 0 } };
      if ( i32 e = product<kind::general>(p, left.data.storage(), other.data.storage(), b.data.storage(), right ? rhs : remaining,
                                          right ? remaining : rhs, width, ld, T(-1), scale, 1, {}, offset) )
        return e;
    }
    return 0;
  } else {
    const usize count = b.rows * b.cols;
    if ( i32 e = p.reserve(count * sizeof(T)) ) return e;
    const auto left = right ? b : a, other = right ? a : b;
    constexpr u32 flags = u32(upper) | (right ? 2u : 0u) | (unit ? 4u : 0u) | (trans ? (right ? 16u : 8u) : 0u);
    const tuple ld{ { u32(left.ld), u32(other.ld), u32(b.cols), flags } };
    if ( i32 e = product<kind::triangular>(p, left.data.storage(), other.data.storage(), p.scratch(), b.rows, b.cols, n, ld, alpha, T{}) )
      return e;
    if ( b.cols == b.ld ) return p.device().copy(p.scratch(), b.data.storage(), count * sizeof(T));
    return p.template launch<source>("mc_unpack", count, p.scratch(), b.data.storage(), u32(count), u32(b.cols), u32(b.ld));
  }
}
}      // namespace __level3

template<op::op_tag Op = op::none, uplo::uplo_tag U = uplo::lower, real T, usize W>
[[nodiscard]] i32
syrk(plan<T, W> &p, view<T> a, view<T> c, __value_t<T> alpha = 1, __value_t<T> beta = 0) noexcept
{
  return __level3::rank_update<__level3::kind::rank, Op, U>(p, a, a, c, alpha, beta);
}

template<op::op_tag Op = op::none, uplo::uplo_tag U = uplo::lower, real T, usize W>
[[nodiscard]] i32
syr2k(plan<T, W> &p, view<T> a, view<T> b, view<T> c, __value_t<T> alpha = 1, __value_t<T> beta = 0) noexcept
{
  return __level3::rank_update<__level3::kind::rank_two, Op, U>(p, a, b, c, alpha, beta);
}

template<side::side_tag S = side::left, uplo::uplo_tag U = uplo::lower, real T, usize W>
[[nodiscard]] i32
symm(plan<T, W> &p, view<T> a, view<T> b, view<T> c, __value_t<T> alpha = 1, __value_t<T> beta = 0) noexcept
{
  constexpr bool right = same_as<S, side::right>, upper = same_as<U, uplo::upper>;
  const usize n = right ? b.cols : b.rows;
  if ( a.rows != n || a.cols != n || b.rows != c.rows || b.cols != c.cols ) return cl::invalid_value;
  if ( i32 e = a.check(p) ) return e;
  if ( i32 e = b.check(p) ) return e;
  if ( i32 e = c.check(p) ) return e;
  if ( !b.size() ) return 0;
  if ( alpha == 0 ) return math::gemm::gpu::__impl::scale_output(p, c, beta);
  if ( i32 e = a.read(p) ) return e;
  if ( i32 e = b.read(p) ) return e;
  if ( i32 e = beta == 0 ? c.write(p) : c.update(p) ) return e;
  if ( &a.data == &c.data || &b.data == &c.data ) return cl::copy_overlap;
  const auto left = right ? b : a, other = right ? a : b;
  const __level3::tuple ld{ { u32(left.ld), u32(other.ld), u32(c.ld), u32(upper) | (right ? 2u : 0u) } };
  return __level3::product<__level3::kind::symmetric>(p, left.data.storage(), other.data.storage(), c.data.storage(), b.rows, b.cols, n, ld,
                                                      alpha, beta);
}

template<side::side_tag S = side::left, op::op_tag Op = op::none, uplo::uplo_tag U = uplo::lower, diag::diag_tag D = diag::non_unit, real T,
         usize W>
[[nodiscard]] i32
trmm(plan<T, W> &p, view<T> a, view<T> b, __value_t<T> alpha = 1) noexcept
{
  return __level3::triangular<S, Op, U, D, false>(p, a, b, alpha);
}

template<side::side_tag S = side::left, op::op_tag Op = op::none, uplo::uplo_tag U = uplo::lower, diag::diag_tag D = diag::non_unit, real T,
         usize W>
[[nodiscard]] i32
trsm(plan<T, W> &p, view<T> a, view<T> b, __value_t<T> alpha = 1) noexcept
{
  return __level3::triangular<S, Op, U, D, true>(p, a, b, alpha);
}
}      // namespace micron::math::blas::gpu
