//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../algorithm/gpu/algorithm.hpp"
#include "../../parallel/gpu/algo.hpp"
#include "../activation/gpu/activation.hpp"
#include "../blas/gpu/batched.hpp"
#include "../blas/gpu/blas.hpp"
#include "../blas/gpu/level3.hpp"
#include "../blas/gpu/mixed.hpp"
#include "../compute.hpp"
#include "../fft/gpu/convolution.hpp"
#include "../fft/gpu/fft.hpp"
#include "../gemm/gpu/gemm.hpp"
#include "../integrate/gpu/samples.hpp"
#include "../linalg/gpu/ops.hpp"
#include "../linalg/gpu/spd.hpp"
#include "../matrix/gpu/host.hpp"
#include "../quants/gpu/tensors.hpp"
#include "../sparse/gpu/product.hpp"
#include "../splines/gpu/batch.hpp"
#include "../statistics/gpu/statistics.hpp"
#include "device.hpp"

namespace micron::math::compute::gpu
{
using fft::convolution_descriptor;
using fft::convolution_mode;
using fft::direction;
using fft::domain;
using fft::normalization;
using fft::gpu::convolution_plan;
using math::bfloat16;
using math::complex;
using math::float16;
using parallel::gpu::predicate;
using sparse::gpu::device_csc;
using sparse::gpu::device_csr;
using splines::gpu::spline;
using statistics::paired_moments;
using statistics::sample_moments;
template<real T, usize W = 128> using fft_workspace = fft::gpu::workspace<T, W>;
}      // namespace micron::math::compute::gpu
