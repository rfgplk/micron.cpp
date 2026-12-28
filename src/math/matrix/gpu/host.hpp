//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../../algorithm/gpu/workspace.hpp"
#include "../../../slice.hpp"
#include "../../gemm/gpu/gemm.hpp"
#include "matrix.hpp"

namespace micron::math::matrix::gpu
{
using micron::gpu::workspace;

namespace __host
{
// NOTE: dynmat stores a vector while mat and row_view expose data directly
template<class C, class P>
concept matrix = requires(C &m) {
  static_cast<usize>(m.rows);
  static_cast<usize>(m.cols);
} && (requires(C &m) {
  static_cast<P>(m.data());
  m.size();
  m.ld;
} || requires(C &m) {
  static_cast<P>(m.data);
  typename C::row_major_tag;
  m.ld;
} || requires(C &m) {
  static_cast<P>(m.data);
  C::__size;
});

template<class C>
constexpr auto
ptr(C &m) noexcept
{
  if constexpr ( requires { m.data(); } )
    return m.data();
  else
    return m.data;
}

template<real T, class C>
[[nodiscard]] constexpr view<T>
bind(buffer<T> &b, const C &m) noexcept
{
  view<T> v(b, m.rows, m.cols);
  if constexpr ( requires { m.ld; } ) v.ld = m.ld;
  return v;
}

template<real T, class C>
[[nodiscard]] constexpr bool
valid(const C &m, view<T> v) noexcept
{
  if ( !v.valid() || (v.size() && !ptr(m)) ) return false;
  if constexpr ( requires { m.data(); } ) return v.size() <= m.size();
  return true;
}

template<real T, usize W, class C>
[[nodiscard]] i32
upload(workspace<T, W> &ws, view<T> v, const C &m, cl::event &done) noexcept
{
  return ws.__upload(v.data, raw_slice<T>(ptr(m), v.size()), done);
}

template<real T, usize W, class O, class Fn>
[[nodiscard]] i32
store(workspace<T, W> &ws, view<T> v, O &out, bool accumulate, micron::gpu::__uploads &inputs, Fn fn) noexcept
{
  // NOTE: keep the gaps between rows intact on download
  micron::gpu::__uploads pending;
  if ( accumulate || (v.rows > 1 && v.ld != v.cols) ) {
    if ( i32 e = upload(ws, v, out, pending.first) ) return inputs.finish(e);
  } else if ( i32 e = ws.reserve(v.data, v.size()) )
    return inputs.finish(e);
  if ( i32 e = pending.finish(inputs.finish(fn())) ) return e;
  raw_slice<T> dst(ptr(out), v.size());
  return ws.download(v.data, dst, v.size());
}

template<real T, usize W, class A, class B, class O, class Fn>
[[nodiscard]] i32
apply(workspace<T, W> &ws, const A &a, const B &b, O &out, bool inputs, bool accumulate, Fn fn) noexcept
{
  auto x = bind(ws.x, a), y = bind(ws.y, b), z = bind(ws.z, out);
  if ( !valid(a, x) || !valid(b, y) || !valid(out, z) ) return cl::invalid_value;
  if ( !z.size() ) return 0;
  micron::gpu::__uploads pending;
  if ( inputs ) {
    if ( i32 e = upload(ws, x, a, pending.first) ) return e;
    if ( ptr(a) == ptr(b) && x.size() >= y.size() ) {
      const auto shared = bind(ws.x, b);
      return store(ws, z, out, accumulate, pending, [&] { return fn(x, shared, z); });
    }
    if ( i32 e = upload(ws, y, b, pending.second) ) return pending.finish(e);
  }
  return store(ws, z, out, accumulate, pending, [&] { return fn(x, y, z); });
}
}      // namespace __host

template<real T, usize W, __host::matrix<const T *> A, __host::matrix<T *> O>
[[nodiscard]] i32
transpose(workspace<T, W> &ws, const A &a, O &out) noexcept
{
  if ( a.rows != out.cols || a.cols != out.rows ) return cl::invalid_value;
  auto x = __host::bind(ws.x, a), y = __host::bind(ws.y, out);
  if ( !__host::valid(a, x) || !__host::valid(out, y) ) return cl::invalid_value;
  if ( !y.size() ) return 0;
  micron::gpu::__uploads pending;
  if ( i32 e = __host::upload(ws, x, a, pending.first) ) return e;
  return __host::store(ws, y, out, false, pending, [&] { return transpose(ws.work, x, y); });
}

#define MICRON_MATRIX_BINARY(NAME)                                                                                                         \
  template<real T, usize W, __host::matrix<const T *> A, __host::matrix<const T *> B, __host::matrix<T *> O>                               \
  [[nodiscard]] i32 NAME(workspace<T, W> &ws, const A &a, const B &b, O &out) noexcept                                                     \
  {                                                                                                                                        \
    if ( a.rows != b.rows || a.cols != b.cols || a.rows != out.rows || a.cols != out.cols ) return cl::invalid_value;                      \
    return __host::apply(ws, a, b, out, true, false, [&](auto x, auto y, auto z) { return NAME(ws.work, x, y, z); });                      \
  }
MICRON_MATRIX_BINARY(add)
MICRON_MATRIX_BINARY(subtract)
MICRON_MATRIX_BINARY(hadamard)
#undef MICRON_MATRIX_BINARY

template<bool TransA = false, bool TransB = false, real T, usize W, __host::matrix<const T *> A, __host::matrix<const T *> B,
         __host::matrix<T *> O>
[[nodiscard]] i32
matmul(workspace<T, W> &ws, const A &a, const B &b, O &out, __value_t<T> alpha = T(1), __value_t<T> beta = T(0)) noexcept
{
  const usize k = TransA ? a.rows : a.cols;
  if ( (TransA ? a.cols : a.rows) != out.rows || (TransB ? b.cols : b.rows) != k || (TransB ? b.rows : b.cols) != out.cols )
    return cl::invalid_value;
  return __host::apply(ws, a, b, out, alpha != T(0) && k, beta != T(0), [&](auto x, auto y, auto z) {
    if ( alpha == T(0) || !k ) return math::gemm::gpu::__impl::scale_output(ws.work, z, beta);
    return math::gemm::gpu::gemm<TransA, TransB>(ws.work, x, y, z, alpha, beta);
  });
}
}      // namespace micron::math::matrix::gpu
