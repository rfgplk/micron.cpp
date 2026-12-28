//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../../parallel/gpu/sorts.hpp"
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

template<class Matrix>
[[nodiscard]] bool
valid(const Matrix &a, usize rows, usize cols) noexcept
{
  if ( rows > max_count || cols > max_count || a.nnz() > max_count || a.inner.size() != a.nnz() ) return false;
  if ( !rows && !a.outer.size() ) return !a.nnz();
  if ( a.outer.size() != rows + 1 || a.outer[0] || a.outer[rows] != a.nnz() ) return false;
  u32 invalid{};
  for ( usize i = 0; i < rows; ++i ) invalid |= a.outer[i] > a.outer[i + 1];
  for ( usize j = 0; j < a.nnz(); ++j ) invalid |= a.inner[j] >= cols;
  return !invalid;
}

template<real T>
[[nodiscard]] bool
valid(const csr<T, u32> &a) noexcept
{
  return valid(a, a.rows, a.cols);
}
}      // namespace __product

template<real T> class device_csc;

template<real T> class device_csr
{
  friend class device_csc<T>;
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
    return __upload(p, a, a.rows, a.cols, cl::buffer_access::read_only);
  }

private:
  template<usize W, class Matrix>
  [[nodiscard]] i32
  __upload(plan<T, W> &p, const Matrix &a, usize rows, usize cols, cl::buffer_access access) noexcept
  {
    if ( i32 e = p.check(0) ) return e;
    if ( !__product::valid(a, rows, cols) ) return cl::invalid_value;
    auto &dev = p.device();
    if ( __ctx && __ctx != dev.native_context() ) reset();
    if ( a.nnz() ) {
      auto copy = [&](auto &dst, const auto &src, cl::event *done) -> i32 {
        if ( dst.size() < src.size() ) {
          dst.reset();
          if ( i32 e = dst.allocate(dev, src.size(), access) ) return e;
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
    __rows = rows;
    __cols = cols;
    __nnz = a.nnz();
    return 0;
  }

public:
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
  const bool multiply = a.nnz() && alpha;
  if ( i32 e = multiply ? p.read(a.cols(), x) : p.check(a.cols(), x) ) return e;
  if ( i32 e = !multiply && beta == T(1) ? p.check(a.rows(), y) : beta ? p.update(a.rows(), y) : p.write(a.rows(), y) ) return e;
  return a.__apply(p, x, y, 1, 1, 1, alpha, beta);
}

template<real T, usize W>
[[nodiscard]] i32
spmm(plan<T, W> &p, const device_csr<T> &a, view<T> x, view<T> y, __value_t<T> alpha = T(1), __value_t<T> beta = T(0)) noexcept
{
  if ( x.rows != a.cols() || y.rows != a.rows() || x.cols != y.cols ) return cl::invalid_value;
  const bool multiply = a.nnz() && alpha;
  if ( i32 e = multiply ? x.read(p) : x.check(p) ) return e;
  if ( i32 e = !multiply && beta == T(1) ? y.check(p) : beta ? y.update(p) : y.write(p) ) return e;
  return a.__apply(p, x.data, y.data, x.cols, x.ld, y.ld, alpha, beta);
}

namespace __csc
{
inline constexpr char source[] = R"(
kernel void mc_counts_rows(global const uint *rows, global uint *counts, global uint *keys, global uint *order, uint nnz) {
  uint i=get_global_id(0);
  if(i>=nnz) return;
  uint r=rows[i];
  atomic_inc(counts+r);
  keys[i]=r;
  order[i]=i;
}

// NOTE: stable row sorting retains source column and duplicate order
kernel void mc_transpose(global const uint *ap,global const T *av,global uint *indices,global T *values,uint cols,uint nnz) {
  uint i=get_global_id(0);
  if(i>=nnz) return;
  uint src=indices[i], lo=0, hi=cols;
  while (lo+1<hi) {
    uint mid=lo+(hi-lo)/2;
    if (ap[mid]<=src) lo=mid;
    else hi=mid;
  }
  indices[i]=lo;
  values[i]=av[src];
}

// NOTE: a bit per occupied row counts duplicates once without floating point atomics
inline uint mc_mask(global const uint *ap,global const uint *ai,global const uint *bp,
                    global const uint *bi,global const T *bv,uint j,uint tile) {
  uint bits=0;
  for(uint k=bp[j];k<bp[j+1];++k) {
    if(bv[k]==0) continue;
    uint c=bi[k];
    for(uint i=ap[c];i<ap[c+1];++i)
      if(ai[i]/32==tile) bits|=1u<<(ai[i]%32);
  }
  return bits;
}

kernel void mc_symbolic(global const uint *ap,global const uint *ai,global const uint *bp,global const uint *bi,
                        global const T *bv,global uint *counts,uint tiles,uint n) {
  uint t=get_global_id(0);
  if(t<n) {
    uint bits=mc_mask(ap,ai,bp,bi,bv,t/tiles,t%tiles);
    counts[t]=popcount(bits);
    counts[n+t]=bits;
  }
}

kernel void mc_overflow(global const uint *counts,global uint *error,uint n) {
  uint t=get_global_id(0);
  if(t<n && counts[t]>0x7fffffffu) atomic_or(error,1u);
}

kernel void mc_numeric_product(global const uint *ap,global const uint *ai,global const T *av,
                               global const uint *bp,global const uint *bi,global const T *bv,
                               global const uint *prefix,global uint *ci,global T *cv,uint4 dim) {
  uint t=get_global_id(0);
  if(t>=dim.y) return;
  uint offset=t ? prefix[t-1] : 0;
  if(prefix[t]==offset) return;
  uint j=t/dim.x,tile=t%dim.x;
  uint bits=prefix[dim.y+t],seen=0;
  for(uint k=bp[j];k<bp[j+1];++k) {
    T b=bv[k];
    if(b==0) continue;
    uint c=bi[k];
    for(uint i=ap[c];i<ap[c+1];++i) {
      uint row=ai[i];
      if(row/32!=tile) continue;
      uint bit=1u<<(row%32),dst=offset+popcount(bits&(bit-1));
      if(seen&bit) cv[dst]=fma(av[i],b,cv[dst]);
      else { ci[dst]=row; cv[dst]=av[i]*b; seen|=bit; }
    }
  }
}

kernel void mc_column_offsets(global const uint *prefix, global uint *cp, uint tiles, uint cols) {
  uint j=get_global_id(0);
  if(j<cols) cp[j+1]=prefix[(j+1)*tiles-1];
  if(!j) cp[0]=0;
}
)";

template<real T, usize W>
[[nodiscard]] i32
reserve(plan<T, W> &p, usize count) noexcept
{
  using namespace parallel::gpu::__scan;
  return p.reserve((count + __space<W>(u32(count))) * sizeof(u32), sizeof(u32));
}
}      // namespace __csc

template<real T> class device_csc
{
  device_csr<T> __columns;
  mutable device_csr<T> __rows;

  template<usize W>
  [[nodiscard]] static i32
  __prepare(plan<T, W> &p, device_csr<T> &a, usize m, usize n, usize nnz) noexcept
  {
    auto &dev = p.device();
    if ( a.__ctx != dev.native_context() ) a.reset();
    a.__ctx = nullptr;
    auto grow = [&](auto &v, usize size) -> i32 {
      if ( v.size() >= size ) return 0;
      v.reset();
      return v.allocate(dev, size);
    };
    if ( i32 e = grow(a.__outer, m + 1) ) return e;
    if ( i32 e = grow(a.__inner, nnz) ) return e;
    if ( i32 e = grow(a.__values, nnz) ) return e;
    a.__rows = m;
    a.__cols = n;
    a.__nnz = nnz;
    return 0;
  }

public:
  [[nodiscard]] constexpr usize
  rows() const noexcept
  {
    return __columns.cols();
  }

  [[nodiscard]] constexpr usize
  cols() const noexcept
  {
    return __columns.rows();
  }

  [[nodiscard]] constexpr usize
  nnz() const noexcept
  {
    return __columns.nnz();
  }

  [[nodiscard]] const device_csr<T> &
  transposed() const noexcept
  {
    return __columns;
  }

  void
  reset() noexcept
  {
    __columns.reset();
    __rows.reset();
  }

  template<usize W>
  [[nodiscard]] i32
  upload(plan<T, W> &p, const csc<T, u32> &a) noexcept
  {
    __rows.reset();
    return __columns.__upload(p, a, a.cols, a.rows, cl::buffer_access::read_write);
  }

  template<usize W>
  [[nodiscard]] i32
  download(plan<T, W> &p, csc<T, u32> &a) const
  {
    if ( i32 e = p.check(0) ) return e;
    auto &dev = p.device();
    if ( __columns.__ctx != dev.native_context() ) return cl::invalid_context;
    a = csc<T, u32>(rows(), cols());
    if ( !nnz() ) return 0;
    a.inner.resize(nnz());
    a.values.resize(nnz());
    if ( i32 e = __columns.__outer.read(dev, a.outer.data(), cols() + 1) ) return e;
    if ( i32 e = __columns.__inner.read(dev, a.inner.data(), nnz()) ) return e;
    return __columns.__values.read(dev, a.values.data(), nnz());
  }

  template<usize W>
  [[nodiscard]] i32
  __apply(plan<T, W> &p, const buffer<T> &x, buffer<T> &y, usize n, usize ldx, usize ldy, T alpha, T beta) const noexcept
  {
    if ( !n || !rows() || !nnz() || !alpha ) {
      device_csr<T> empty;
      empty.__ctx = __columns.__ctx;
      empty.__rows = rows();
      return empty.__apply(p, x, y, n, ldx, ldy, alpha, beta);
    }
    if ( &x == &y ) return cl::copy_overlap;
    if ( i32 e = __forward(p) ) return e;
    return __rows.__apply(p, x, y, n, ldx, ldy, alpha, beta);
  }

private:
  // NOTE: materialize the forward orientation only when a dense product needs it
  template<usize W>
  [[nodiscard]] i32
  __forward(plan<T, W> &p) const noexcept
  {
    if ( i32 e = p.check(0) ) return e;
    auto &dev = p.device();
    const auto &a = __columns;
    if ( a.__ctx != dev.native_context() ) return cl::invalid_context;
    auto &b = __rows;
    if ( b.__ctx == a.__ctx ) return 0;
    if ( i32 e = __prepare(p, b, rows(), cols(), nnz()) ) return e;
    if ( nnz() ) {
      if ( i32 e = __csc::reserve(p, rows() + 1) ) return e;
      const auto &s = p.scratch();
      if ( i32 e = dev.fill(s, u32(0), (rows() + 1) * sizeof(u32)) ) return e;
      buffer<u32> keys;
      if ( i32 e = keys.allocate(dev, nnz()) ) return e;
      if ( i32 e = p.template launch<__csc::source>("mc_counts_rows", nnz(), a.__inner.storage(), s, keys.storage(), b.__inner.storage(),
                                                    u32(nnz())) )
        return e;
      using namespace parallel::gpu::__scan;
      if ( i32 e = __level<true>(p, s, b.__outer.storage(), s, u32(rows() + 1), 0, u32(rows() + 1), 0u, __mode::exclusive) ) return e;
      if ( rows() > 1 && nnz() > 1 ) {
        plan<u32, W> order(dev);
        if ( i32 e = parallel::gpu::radix_by_key(order, keys, b.__inner, nnz()) ) return e;
      }
      if ( i32 e = p.template launch<__csc::source>("mc_transpose", nnz(), a.__outer.storage(), a.__values.storage(), b.__inner.storage(),
                                                    b.__values.storage(), u32(cols()), u32(nnz())) )
        return e;
    }
    b.__ctx = a.__ctx;
    return 0;
  }

public:
  template<usize W>
  [[nodiscard]] i32
  multiply(plan<T, W> &p, const device_csc &left, const device_csc &right) noexcept
  {
    if ( i32 e = p.check(0) ) return e;
    if ( this == &left || this == &right ) return cl::copy_overlap;
    if ( left.cols() != right.rows() ) return cl::invalid_value;
    const auto &a = left.__columns, &b = right.__columns;
    auto &dev = p.device();
    if ( a.__ctx != dev.native_context() || b.__ctx != a.__ctx ) return cl::invalid_context;
    const usize m = left.rows(), n = right.cols(), tiles = (m + 31) / 32;
    auto &c = __columns;
    __rows.reset();
    if ( !a.nnz() || !b.nnz() ) {
      c.reset();
      c.__ctx = a.__ctx;
      c.__rows = n;
      c.__cols = m;
      return 0;
    }
    if ( n > max_count / 2 / tiles ) return cl::invalid_value;
    const usize count = tiles * n;
    const usize scratch = 2 * count + parallel::gpu::__scan::__space<W>(u32(count));
    if ( scratch > max_count || scratch > usize(-1) / sizeof(u32) ) return cl::invalid_value;
    if ( i32 e = p.reserve(scratch * sizeof(u32), sizeof(u32)) ) return e;
    const auto &s = p.scratch();
    if ( i32 e = p.template launch<__csc::source>("mc_symbolic", count, a.__outer.storage(), a.__inner.storage(), b.__outer.storage(),
                                                  b.__inner.storage(), b.__values.storage(), s, u32(tiles), u32(count)) )
      return e;
    using namespace parallel::gpu::__scan;
    if ( i32 e = __level<true>(p, s, s, s, u32(count), 0, u32(2 * count), 0u, __mode::inclusive) ) return e;
    u32 total{};
    if ( m > max_count / n ) {
      const auto &error = p.scratch(true);
      if ( i32 e = dev.fill(error, u32(0), sizeof(u32)) ) return e;
      if ( i32 e = p.template launch<__csc::source>("mc_overflow", count, s, error, u32(count)) ) return e;
      if ( i32 e = dev.read(error, &total, sizeof(total)) ) return e;
      if ( total ) return cl::invalid_value;
    }
    if ( i32 e = dev.read(s, &total, sizeof(total), (count - 1) * sizeof(u32)) ) return e;
    if ( i32 e = __prepare(p, c, n, m, total) ) return e;
    if ( total ) {
      const cl::api::cl_uint4 dims{ { u32(tiles), u32(count), 0, 0 } };
      if ( i32 e = p.template launch<__csc::source>("mc_numeric_product", count, a.__outer.storage(), a.__inner.storage(),
                                                    a.__values.storage(), b.__outer.storage(), b.__inner.storage(), b.__values.storage(), s,
                                                    c.__inner.storage(), c.__values.storage(), dims) )
        return e;
      if ( i32 e = p.template launch<__csc::source>("mc_column_offsets", n, s, c.__outer.storage(), u32(tiles), u32(n)) ) return e;
    }
    c.__ctx = a.__ctx;
    return 0;
  }
};

template<real T, usize W>
[[nodiscard]] i32
spgemm(plan<T, W> &p, const device_csc<T> &a, const device_csc<T> &b, device_csc<T> &c) noexcept
{
  return c.multiply(p, a, b);
}

template<real T, usize W>
[[nodiscard]] i32
spmv_transposed(plan<T, W> &p, const device_csc<T> &a, const buffer<T> &x, buffer<T> &y, __value_t<T> alpha = T(1),
                __value_t<T> beta = {}) noexcept
{
  return spmv(p, a.transposed(), x, y, alpha, beta);
}

template<real T, usize W>
[[nodiscard]] i32
spmv(plan<T, W> &p, const device_csc<T> &a, const buffer<T> &x, buffer<T> &y, __value_t<T> alpha = T(1), __value_t<T> beta = {}) noexcept
{
  const bool multiply = a.nnz() && alpha;
  if ( i32 e = multiply ? p.read(a.cols(), x) : p.check(a.cols(), x) ) return e;
  if ( i32 e = !multiply && beta == T(1) ? p.check(a.rows(), y) : beta ? p.update(a.rows(), y) : p.write(a.rows(), y) ) return e;
  return a.__apply(p, x, y, 1, 1, 1, alpha, beta);
}

template<real T, usize W>
[[nodiscard]] i32
spmm(plan<T, W> &p, const device_csc<T> &a, view<T> x, view<T> y, __value_t<T> alpha = T(1), __value_t<T> beta = {}) noexcept
{
  if ( x.rows != a.cols() || y.rows != a.rows() || x.cols != y.cols ) return cl::invalid_value;
  const bool multiply = a.nnz() && alpha;
  if ( i32 e = multiply ? x.read(p) : x.check(p) ) return e;
  if ( i32 e = !multiply && beta == T(1) ? y.check(p) : beta ? y.update(p) : y.write(p) ) return e;
  return a.__apply(p, x.data, y.data, x.cols, x.ld, y.ld, alpha, beta);
}
}      // namespace micron::math::sparse::gpu
