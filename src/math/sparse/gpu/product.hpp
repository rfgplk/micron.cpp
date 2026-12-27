//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../matrix/gpu/view.hpp"
#include "../csr.hpp"

namespace micron::math::sparse::gpu
{
using matrix::gpu::__value_t;
using matrix::gpu::buffer;
using matrix::gpu::max_count;
using matrix::gpu::plan;
using matrix::gpu::real;
using matrix::gpu::view;

namespace __product
{
// NOTE: shape holds output rows and columns followed by input and output strides
inline constexpr char source[] = R"(
kernel void mc_csr_scale(global T *y, uint4 shape, T beta) {
  uint i = get_global_id(0);
  if (i >= shape.x * shape.y) return;
  uint pos = (i / shape.y) * shape.w + i % shape.y;
  y[pos] = beta == 0 ? (T)0 : beta * y[pos];
}

#define MC_ARGS global const uint *rows, global const uint *indices, global const T *a, \
                global const T *x, global T *y, uint4 shape, T alpha, T beta

inline void mc_store(global T *y, uint pos, T sum, T alpha, T beta, uint skip) {
  y[pos] = beta == 0 ? alpha * sum : fma(alpha, sum, beta * y[pos]);
}

inline void mc_store4(global T *y, uint pos, T4 sum, T alpha, T beta, uint skip) {
  if (skip) {
    for (uint j = skip; j < 4; ++j) mc_store(y, pos + j, sum[j], alpha, beta, 0);
    return;
  }
  T4 out = beta == 0 ? alpha * sum : fma((T4)alpha, sum, beta * vload4(0, y + pos));
  vstore4(out, 0, y + pos);
}

// NOTE: each team reduces one row of one or four right hand sides
// NOTE: slide the final load back into the row and skip overlapping columns on store
#define MC_LOAD(p) (*(p))
#define MC_LOAD4(p) vload4(0, p)
#define MC_PRODUCT(name, V, width, lanes, load, store)                                    \
kernel void name(MC_ARGS) {                                                               \
  uint t = get_local_id(0), lane = t % (lanes), id = get_global_id(0) / (lanes);          \
  uint chunks = (shape.y + (width) - 1) / (width), i = id, col = 0;                       \
  if (chunks > 1) {                                                                       \
    i = id / chunks;                                                                      \
    col = (width) * (id % chunks);                                                        \
  }                                                                                       \
  uint skip = sub_sat(col + (width), shape.y);                                            \
  col -= skip;                                                                            \
  V sum = (V)0;                                                                           \
  if (i < shape.x)                                                                        \
    for (uint j = rows[i] + lane; j < rows[i + 1]; j += (lanes))                          \
      sum = fma((V)a[j], load(x + indices[j] * shape.z + col), sum);                      \
  local V scratch[W];                                                                     \
  if ((lanes) > 1) {                                                                      \
    scratch[t] = sum;                                                                     \
    for (uint d = (lanes) / 2; d; d >>= 1) {                                              \
      barrier(CLK_LOCAL_MEM_FENCE);                                                       \
      if (lane < d) {                                                                     \
        sum += scratch[t + d];                                                            \
        scratch[t] = sum;                                                                 \
      }                                                                                   \
    }                                                                                     \
  }                                                                                       \
  if (!lane && i < shape.x) store(y, i * shape.w + col, sum, alpha, beta, skip);          \
}

MC_PRODUCT(mc_csr_row, T, 1, 1, MC_LOAD, mc_store)
MC_PRODUCT(mc_csr_mm4, T4, 4, 1, MC_LOAD4, mc_store4)
MC_PRODUCT(mc_csr_block, T, 1, W, MC_LOAD, mc_store)
#if W >= 8
MC_PRODUCT(mc_csr_eight, T, 1, 8, MC_LOAD, mc_store)
MC_PRODUCT(mc_csr_4x8, T4, 4, 8, MC_LOAD4, mc_store4)
#endif
#if W >= 32
MC_PRODUCT(mc_csr_warp, T, 1, 32, MC_LOAD, mc_store)
MC_PRODUCT(mc_csr_4x32, T4, 4, 32, MC_LOAD4, mc_store4)
#endif
)";

struct dispatch {
  const char *entry;
  usize items;
};

// NOTE: short rows favor a single lane while wider dense outputs supply their own parallelism
template<usize W>
[[nodiscard]] constexpr dispatch
select(usize rows, usize n, usize nnz) noexcept
{
  const usize average = nnz / rows;
  const bool wide = n >= 4;
  const usize items = rows * (wide ? (n + 3) / 4 : n);
  if ( n == 1 && average >= 2 * W ) return { "mc_csr_block", items * W };
  if constexpr ( W >= 32 )
    if ( average >= (n == 1 ? 48u : 128u) && items <= max_count / 32 ) return { wide ? "mc_csr_4x32" : "mc_csr_warp", items * 32 };
  if constexpr ( W >= 8 )
    if ( average >= (n <= 8 ? 8u : n <= 32 ? 24u : 48u) && items <= max_count / 8 )
      return { wide ? "mc_csr_4x8" : "mc_csr_eight", items * 8 };
  return { wide ? "mc_csr_mm4" : "mc_csr_row", items };
}

template<real T>
[[nodiscard]] bool
valid(const csr<T, u32> &a) noexcept
{
  if ( a.rows > max_count || a.cols > max_count || a.nnz() > max_count || a.inner.size() != a.nnz() ) return false;
  if ( !a.rows && !a.outer.size() ) return !a.nnz();
  if ( a.outer.size() != a.rows + 1 || a.outer[0] || a.outer[a.rows] != a.nnz() ) return false;
  u32 invalid{};
  const u32 columns = static_cast<u32>(a.cols);
  for ( usize i = 0; i < a.rows; ++i ) invalid |= a.row_begin(i) > a.row_end(i);
  for ( usize j = 0; j < a.nnz(); ++j ) invalid |= a.inner[j] >= columns;
  return !invalid;
}
}      // namespace __product

template<real T> class device_csr
{
  buffer<u32> __outer, __inner;
  buffer<T> __values;
  cl::api::cl_context __ctx{};
  usize __rows{}, __cols{}, __nnz{};

public:
  [[nodiscard]] constexpr usize
  rows() const noexcept
  {
    return __rows;
  }

  [[nodiscard]] constexpr usize
  cols() const noexcept
  {
    return __cols;
  }

  [[nodiscard]] constexpr usize
  nnz() const noexcept
  {
    return __nnz;
  }

  void
  reset() noexcept
  {
    __outer.reset();
    __inner.reset();
    __values.reset();
    __ctx = nullptr;
    __rows = __cols = __nnz = 0;
  }

  template<usize W>
  [[nodiscard]] i32
  upload(plan<T, W> &p, const csr<T, u32> &a) noexcept
  {
    if ( i32 e = p.check(0) ) return e;
    if ( !__product::valid(a) ) return cl::invalid_value;
    auto &dev = p.device();
    if ( __ctx && __ctx != dev.native_context() ) reset();
    if ( a.nnz() ) {
      auto copy = [&](auto &dst, const auto &src, cl::event *done) -> i32 {
        if ( dst.size() < src.size() ) {
          dst.reset();
          if ( i32 e = dst.allocate(dev, src.size(), cl::buffer_access::read_only) ) return e;
        }
        if ( done ) return dev.write_async(*done, dst.storage(), src.data(), src.size() * sizeof(*src.data()));
        return dst.write(dev, src.data(), src.size());
      };
      // NOTE: queue index transfers before the blocking value upload and drain them on failure
      aggregate_array<cl::event, 2> transfers;
      i32 e = copy(__outer, a.outer, &transfers[0]);
      if ( !e ) e = copy(__inner, a.inner, &transfers[1]);
      if ( !e ) e = copy(__values, a.values, nullptr);
      for ( const auto &done : transfers )
        if ( done.valid() ) {
          const i32 status = done.wait();
          if ( !e ) e = status;
        }
      if ( e ) {
        reset();
        return e;
      }
    }
    __ctx = dev.native_context();
    __rows = a.rows;
    __cols = a.cols;
    __nnz = a.nnz();
    return 0;
  }

  template<usize W>
  [[nodiscard]] i32
  __apply(plan<T, W> &p, const buffer<T> &x, buffer<T> &y, usize n, usize ldx, usize ldy, T alpha, T beta) const noexcept
  {
    if ( !__ctx || __ctx != p.device().native_context() ) return cl::invalid_context;
    if ( !n || !__rows ) return 0;
    const cl::api::cl_uint4 shape{ { static_cast<u32>(__rows), static_cast<u32>(n), static_cast<u32>(ldx), static_cast<u32>(ldy) } };
    if ( !__nnz || !alpha ) {
      if ( beta == T(1) ) return 0;
      if ( !beta && ldy == n ) return p.device().fill(y.storage(), T(0), __rows * n * sizeof(T));
      return p.template launch<__product::source>("mc_csr_scale", __rows * n, y.storage(), shape, beta);
    }
    if ( &x == &y ) return cl::copy_overlap;
    const auto work = __product::select<W>(__rows, n, __nnz);
    return p.template launch<__product::source>(work.entry, work.items, __outer.storage(), __inner.storage(), __values.storage(),
                                                x.storage(), y.storage(), shape, alpha, beta);
  }
};

template<real T, usize W>
[[nodiscard]] i32
spmv(plan<T, W> &p, const device_csr<T> &a, const buffer<T> &x, buffer<T> &y, __value_t<T> alpha = T(1), __value_t<T> beta = T(0)) noexcept
{
  if ( i32 e = p.check(a.cols(), x) ) return e;
  if ( i32 e = p.check(a.rows(), y) ) return e;
  return a.__apply(p, x, y, 1, 1, 1, alpha, beta);
}

template<real T, usize W>
[[nodiscard]] i32
spmm(plan<T, W> &p, const device_csr<T> &a, view<T> x, view<T> y, __value_t<T> alpha = T(1), __value_t<T> beta = T(0)) noexcept
{
  if ( x.rows != a.cols() || y.rows != a.rows() || x.cols != y.cols ) return cl::invalid_value;
  if ( i32 e = x.check(p) ) return e;
  if ( i32 e = y.check(p) ) return e;
  return a.__apply(p, x.data, y.data, x.cols, x.ld, y.ld, alpha, beta);
}
}      // namespace micron::math::sparse::gpu
