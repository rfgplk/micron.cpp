//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#define FFT_BENCH_MICRON
#include "v_fft.hpp"

template<typename F>
int
vs::benchmark<F>::run()
{
  namespace ft = micron::math::fft;
  if ( op >= operation::dct2 ) {
    constexpr ft::r2r_kind kinds[] = { ft::r2r_kind::dct_ii, ft::r2r_kind::dct_iii, ft::r2r_kind::dct_iv,
                                      ft::r2r_kind::dst_ii, ft::r2r_kind::dst_iii, ft::r2r_kind::dst_iv };
    ft::r2r_plan<F> plan(n, kinds[unsigned(op) - unsigned(operation::dct2)]);
    ft::workspace<F> work(plan);
    return measure([&] { return plan.execute(a, b, work.view()) >= 0; });
  }
  auto d = op == operation::square ? ft::descriptor<F>({ n, n }) : ft::descriptor<F>(n);
  d.norm = ft::normalization::none;
  if ( op == operation::r2c ) d.kind = ft::domain::real_forward;
  if ( op == operation::c2r ) d.kind = ft::domain::real_backward;
  ft::plan<F> plan(d);
  ft::workspace<F> work(plan);
  if ( op == operation::r2c ) return measure([&] { return plan.execute(a, y, work.view()) >= 0; });
  if ( op == operation::c2r ) return measure([&] { return plan.execute(x, b, work.view()) >= 0; });
  auto dir = op == operation::inverse ? ft::direction::backward : ft::direction::forward;
  return measure([&] { return plan.execute(x, y, work.view(), dir) >= 0; });
}
