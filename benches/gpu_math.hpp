//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "gpu_measure.hpp"
#include <micron/math/matrix/gpu/view.hpp>
#include <micron/vector/vector.hpp>

namespace gpu_math
{
using gpu_bench::check;
using gpu_bench::println;
using gpu_bench::samples;

struct suite {
  micron::cl::device &dev;
  const char *type;
  usize m, n, k;

  template<class Fn, class Prepare>
  void
  run(const char *name, u64 ops, Fn fn, Prepare prepare) const
  {
    gpu_bench::measurement trial;
    trial.run(dev, fn, prepare);
    trial.report(dev, name, type, m, ",", n, ",", k, ",", ops);
  }

  template<class Fn>
  void
  run(const char *name, u64 ops, Fn fn) const
  {
    run(name, ops, fn, [] { });
  }
};
}      // namespace gpu_math
