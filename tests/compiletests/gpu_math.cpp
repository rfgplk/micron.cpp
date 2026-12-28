//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/math/blas/blas.hpp"
#include "../../src/math/linalg/ops.hpp"
#include "../../src/math/matrix/dynmat.hpp"
#include "../../src/math/sparse/product.hpp"

#include "../../src/math/blas/gpu/blas.hpp"
#include "../../src/math/gemm/gpu/gemm.hpp"
#include "../../src/math/linalg/gpu/ops.hpp"
#include "../../src/math/matrix/gpu/host.hpp"
#include "../../src/math/sparse/gpu/product.hpp"

namespace
{
namespace blas = micron::math::blas::gpu;
namespace la = micron::math::linalg::gpu;
namespace mx = micron::math::matrix::gpu;
namespace sp = micron::math::sparse::gpu;
using micron::math::dynmat;
using micron::math::mat;
using micron::math::matrix::col_view;
using micron::math::matrix::row_view;

template<class T>
concept matrix_scalar = requires {
  typename mx::view<T>;
  typename sp::device_csr<T>;
};

template<class T, class U>
concept can_dot = requires(mx::plan<T> &p, mx::buffer<T> &x, mx::buffer<U> &y, T &r) { blas::dot(p, x, y, 1, r); };

template<class A, class O>
concept can_transpose = requires(mx::workspace<float> &ws, const A &in, O &out) { mx::transpose(ws, in, out); };

static_assert(matrix_scalar<float> && matrix_scalar<double> && !matrix_scalar<i32> && !matrix_scalar<bool>);
static_assert(!matrix_scalar<float *> && !matrix_scalar<const float>);
static_assert(can_dot<double, double> && !can_dot<u32, u32> && !can_dot<float, double>);
static_assert(can_transpose<mat<float, 3, 2>, dynmat<float>> && can_transpose<row_view<float>, mat<float, 2, 3>>);
static_assert(!can_transpose<col_view<float>, dynmat<float>> && !can_transpose<dynmat<double>, dynmat<float>>);
static_assert(!can_transpose<dynmat<float>, const dynmat<float>>);
static_assert(!micron::is_copy_constructible_v<sp::device_csr<float>>);

// NOTE: instantiate the kernel and transfer paths without requiring a driver at link time
[[maybe_unused]] inline void
dense(mx::workspace<float> &ws, const mat<float, 4, 4> &a, const dynmat<float> &b, row_view<float> &out)
{
  (void)mx::matmul<true, false>(ws, a, b, out);
  (void)mx::transpose(ws, b, out);
  (void)mx::hadamard(ws, b, a, out);
  mx::view x(ws.x, 4, 4), y(ws.y, 4, 4, 6), z(ws.z, 4, 4);
  (void)blas::gemm(ws.work, x, y, z);
  (void)blas::gemv<true>(ws.work, y, ws.x, ws.z);
  (void)blas::ger(ws.work, z, ws.x, ws.y);
  (void)la::normalize(ws.work, x, z);
  (void)la::project(ws.work, x, y, z);
  (void)la::reflect(ws.work, x, y, z);
  (void)la::outer(ws.work, ws.x, ws.y, z);
}

[[maybe_unused]] inline void
sparse(mx::plan<double, 32> &p, const micron::math::sparse::csr<double, u32> &src, mx::buffer<double> &x, mx::buffer<double> &y)
{
  sp::device_csr<double> a;
  (void)a.upload(p, src);
  (void)sp::spmv(p, a, x, y);
  (void)sp::spmm(p, a, mx::view(x, a.cols(), 4), mx::view(y, a.rows(), 4));
  double r{};
  (void)blas::nrm2(p, y, a.rows(), r);
  (void)blas::axpby(p, x, y, a.rows(), r, 1);
}
}      // namespace

int
main()
{
  return 1;
}
