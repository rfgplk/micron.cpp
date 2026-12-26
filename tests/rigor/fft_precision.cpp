//  Copyright (c) 2024- David Lucius Severus
//  Distributed under the Boost Software License, Version 1.0.
#include "../../src/math/fft.hpp"
#include "../snowball/snowball.hpp"
namespace ft = micron::math::fft;
using ft::buffer;
using micron::math::complex;
#include "../support/fft/fixtures.hpp"
#include "../support/fft/oracle.hpp"

// Original reduced series, evaluated independently for every requested root.
template<typename F>
static complex<F>
full_series(usize k, usize n)
{
  const usize quadrant = 4 * k / n, residue = 4 * k % n;
  const bool reflect = residue > n / 2;
  const F x = F(reflect ? n - residue : residue) / F(n) * F(1.5707963267948966192313216916397514421L);
  const F square = x * x;
  F s = x, c = 1, st = x, ct = 1;
  for ( int j = 1; j <= 20; ++j ) {
    st *= -square / F(2 * j * (2 * j + 1));
    ct *= -square / F(2 * j * (2 * j - 1));
    s += st;
    c += ct;
  }
  complex<F> z = reflect ? complex<F>{ s, -c } : complex<F>{ c, -s };
  for ( usize i = 0; i < quadrant; ++i ) z = { z.imag, -z.real };
  return z;
}

template<typename F, typename Bits>
static void
check_phases()
{
  for ( usize n = 1; n <= 520; ++n ) {
    buffer<complex<F>> roots(n + 1);
    roots[n] = { 7, 9 };
    ft::__impl::root_prefix(roots.data(), n, n);
    for ( usize k = 0; k < n; ++k ) {
      const auto expected = full_series<F>(k, n);
      sb::require_true(__builtin_bit_cast(Bits, roots[k].real) == __builtin_bit_cast(Bits, expected.real));
      sb::require_true(__builtin_bit_cast(Bits, roots[k].imag) == __builtin_bit_cast(Bits, expected.imag));
    }
    sb::require_true(roots[n].real == 7 && roots[n].imag == 9);
  }
}

template<typename F>
static void
check_prime_transforms()
{
  for ( usize n : { 257u, 514u, 1024u } ) {
    buffer<complex<F>> signal(n);
    signal[1] = { 1, 0 };
    const auto spectrum = ft::transform(signal.data(), n);
    const auto tolerance = epsilon<F>() * 128;
    for ( usize i = 0; i < n; ++i ) {
      auto expected = full_series<F>(i, n);
      check(spectrum[i].real, expected.real, tolerance);
      check(spectrum[i].imag, expected.imag, tolerance);
    }
    buffer<F> values(n);
    for ( usize i = 0; i < n; ++i ) values[i] = F(int(i % 17) - 8);
    const auto coefficients = ft::dct(values.data(), n);
    const auto back = ft::dct(coefficients.data(), n, 2, ft::normalization::backward, ft::direction::backward);
    for ( usize i = 0; i < n; ++i ) check(back[i], values[i], 8 * tolerance);
  }
}

template<typename F>
static void
precision()
{
  for ( usize n : { usize(17), usize(32), usize(101), usize(256) } ) {
    ft::plan<F> p(n);
    ft::workspace<F> w(p);
    buffer<complex<F>> x(n), y(n);
    for ( usize j = 0; j < n; ++j ) x[j] = { F(int(j % 13) - 6) / F(8), F(int(j % 7) - 3) / F(16) };
    sb::require_true(p.execute(x.data(), y.data(), w.view()) > 0);
    for ( const auto &ref : fft_references )
      if ( ref.n == n ) {
        long double tolerance = epsilon<F>() * 64 * n;
        check(y[ref.k].real, ref.real, tolerance);
        check(y[ref.k].imag, ref.imag, tolerance);
      }
  }
}

int
main()
{
  sb::test_case("twiddle prefixes agree bit for bit with the full series, including quadrant axes");
  check_phases<float, u32>();
  check_phases<double, u64>();
  sb::end_test_case();
  sb::test_case("prime, even composite and radix-four plans preserve impulse phases and cosine round trips");
  check_prime_transforms<float>();
  check_prime_transforms<double>();
  sb::end_test_case();
  sb::test_case("FFT against independent 256-bit fixtures in every supported scalar precision");
  precision<float>();
  precision<double>();
  precision<long double>();
  sb::end_test_case();
  return 1;
}
