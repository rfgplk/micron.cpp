//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../support/gpu.hpp"
#include <micron/math/splines/gpu/batch.hpp>

namespace sp = micron::math::splines;
namespace sg = sp::gpu;

template<class T, usize W>
void
exercise(cl::device &dev)
{
  sb::test_case("spline batches at knots outside the domain and between intervals");
  constexpr usize n = 73, cap = 4107;
  micron::vector<T> knots(n), values(n), queries(cap), result(cap);
  u32 state = 0x9b7ac50d;
  auto rnd = [&] {
    state = state * 1664525u + 1013904223;
    return state >> 9;
  };
  knots[0] = -8;
  for ( usize i = 0; i < n; ++i ) {
    if ( i ) knots[i] = knots[i - 1] + T(rnd() % 8 + 1) / T(8);
    values[i] = T(i32(rnd() % 47) - 23) / 8;
  }
  for ( usize i = 0; i < cap; ++i ) {
    queries[i] = i < n ? knots[i] : i < 2 * n - 1 ? (knots[i - n] + knots[i - n + 1]) / 2 : T(i32(rnd() % 2048) - 512) / 32;
  }
  const micron::raw_slice<const T> x(knots.data(), n), y(values.data(), n);
  auto near = sp::make_nearest<T>(x, y);
  auto line = sp::make_linear<T>(x, y);
  auto cubic = sp::make_cubic<T>(x, y);
  sg::spline<T> snapshot;
  sg::plan<T, W> p(dev);
  sg::buffer<T> a, b;
  check(a.allocate(dev, cap));
  check(b.allocate(dev, cap));
  check(a.write(dev, queries.data(), cap));
  require_true(sg::evaluate(p, snapshot, a, b, cap) == cl::invalid_operation);
  check(sg::evaluate(p, snapshot, a, b, 0));
  auto compare = [&](auto &s, u32 order = 0) {
    constexpr bool is_cubic = micron::is_same_v<micron::remove_reference_t<decltype(s)>, sp::cubic_spline_1d<T>>;
    check(snapshot.upload(p, s));
    const usize length = cap - 1;
    auto &dst = order % 2 ? a : b;
    check(a.write(dev, queries.data(), cap));
    check(b.write(dev, queries.data(), cap));
    const auto stats = dev.stats();
    if ( order )
      check(sg::derivative(p, snapshot, a, dst, length, order));
    else
      check(sg::evaluate(p, snapshot, a, dst, length));
    require_true(dev.stats().blocking_calls == stats.blocking_calls && dev.stats().uploaded_bytes == stats.uploaded_bytes);
    check(dst.read(dev, result.data(), cap));
    require_true(result[length] == queries[length]);
    for ( usize i = 0; i < length; ++i ) {
      T ref;
      if constexpr ( is_cubic )
        ref = sp::derivative<T>(s, queries[i], order);
      else
        ref = sp::evaluate<T>(s, queries[i]);
      T diff = result[i] - ref, tol = (1 + (ref < 0 ? -ref : ref)) * T(sizeof(T) == 4 ? 0.00005 : 1e-12);
      if ( !(diff >= -tol && diff <= tol) ) {
        sb::print("spline mismatch ", i, " q ", queries[i], " result ", result[i], " expected ", ref, " order ", order);
        require_true(false);
      }
    }
  };
  for ( auto mode : { sp::extrap::clamp_to_endpoints, sp::extrap::linear_continue, sp::extrap::error_value } ) {
    near.mode = line.mode = cubic.mode = mode;
    compare(near);
    compare(line);
    for ( u32 order = 0; order <= 4; ++order ) compare(cubic, order);
  }
  for ( u32 degree : { 1, 2, 3, 4, 5, 8, 16 } ) {
    auto u = sp::make_uniform_clamped_knots<T>(n, degree, -8, 32);
    if ( degree == 3 ) u[15] = u[14];
    auto basis = sp::make_bspline_from_ctrl<T>({ u.data(), u.size() }, y, degree);
    queries[0] = u[degree];
    queries[1] = u[n];
    queries[2] = u[15];
    compare(basis);
    require_true(sg::derivative(p, snapshot, a, b, cap) == cl::invalid_operation);
    basis.degree = 17;
    require_true(snapshot.upload(p, basis) == cl::invalid_value);
  }
  require_true(sg::evaluate(p, snapshot, a, b, cap + 1) == cl::invalid_value);
  line.xs[1] = line.xs[0];
  require_true(snapshot.upload(p, line) == cl::invalid_value);
  cubic.seg.pop_back();
  require_true(snapshot.upload(p, cubic) == cl::invalid_value);
  sp::nearest_1d<T> empty;
  require_true(snapshot.upload(p, empty) == cl::invalid_value);
  sb::end_test_case();
}

int
main()
{
  cl::device dev;
  open_device(dev);
  exercise<float, 128>(dev);
  if ( dev.info().limits.fp64 ) exercise<double, 32>(dev);
  if constexpr ( !micron::is_same_v<f32, float> ) exercise<f32, 32>(dev);
  if constexpr ( !micron::is_same_v<f64, double> )
    if ( dev.info().limits.fp64 ) exercise<f64, 32>(dev);
  return 1;
}
