//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../../src/math/compute/gpu.hpp"
namespace c = micron::math::compute::gpu;
namespace a = micron::math::activation::gpu;

static_assert(!micron::is_copy_constructible_v<c::device_csc<float>>);
static_assert(!micron::is_copy_constructible_v<c::device_csr<double>>);
static_assert(sizeof(c::float16) == 2 && sizeof(c::bfloat16) == 2);
static_assert(c::real<float> && c::real<double> && !c::real<i32>);
static_assert(sizeof(c::fft_workspace<float>) > 0 && sizeof(c::convolution_plan<float>) > 0);
static_assert(sizeof(c::spline<double>) > 0 && sizeof(c::sample_moments<float>) > 0 && sizeof(c::paired_moments<double>) > 0);
static_assert(requires(c::plan<float> &p, c::buffer<float> &x, c::buffer<c::float16> &y, c::buffer<i8> &z) {
  c::batch_view(y, 1, 1, 1);
  a::gelu(p, x, 1);
  micron::math::blas::gpu::quantize_i8(p, x, z, 1, 1);
  micron::parallel::gpu::reduce<"a+b">(p, x, 1, 0, x);
});

namespace
{
namespace cg = micron::math::compute::gpu;

[[maybe_unused]] i32
scores(cg::plan<float> &p, cg::buffer<float> &x, cg::buffer<float> &weights, cg::buffer<float> &bias, cg::buffer<float> &out)
{
  cg::view a(x, 32, 256), b(weights, 256, 64), c(out, 32, 64);
  if ( i32 e = micron::math::blas::gpu::gemm(p, a, b, c) ) return e;
  if ( i32 e = micron::math::activation::gpu::bias_gelu(p, out, bias, out, 32, 64) ) return e;
  cg::batch_view rows(out, 1, 32, 64);
  return micron::math::quants::gpu::softmax(p, rows, rows);
}

}      // namespace
