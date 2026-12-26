//  copyright since 2024 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file
#define FFT_BENCH_MICRON
#include "v_fft.hpp"

template<typename F>
int
vs::benchmark<F>::run()
{
  namespace ft = micron::math::fft;
  if ( op == operation::dht2d ) {
    ft::plan<F> plan(ft::descriptor<F>({ n, n }));
    ft::workspace<F> work(plan);
    return measure([&] { return plan.execute_hartley(a, b, work.view()) >= 0; });
  }
  if ( op >= operation::dct1 ) {
    constexpr ft::r2r_kind kinds[] = { ft::r2r_kind::dct_i,
                                       ft::r2r_kind::dct_ii,
                                       ft::r2r_kind::dct_iii,
                                       ft::r2r_kind::dct_iv,
                                       ft::r2r_kind::dst_i,
                                       ft::r2r_kind::dst_ii,
                                       ft::r2r_kind::dst_iii,
                                       ft::r2r_kind::dst_iv,
                                       ft::r2r_kind::hartley,
                                       ft::r2r_kind::halfcomplex_fftw,
                                       ft::r2r_kind::halfcomplex_fftw,
                                       ft::r2r_kind::halfcomplex_fftpack,
                                       ft::r2r_kind::halfcomplex_fftpack };
    bool inverse = op == operation::fftw_inv || op == operation::fftpack_inv;
    ft::r2r_plan<F> plan(n, kinds[unsigned(op) - unsigned(operation::dct1)], ft::normalization::none);
    ft::workspace<F> work(plan);
    return measure([&] { return plan.execute(a, b, work.view(), inverse ? ft::direction::backward : ft::direction::forward) >= 0; });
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
