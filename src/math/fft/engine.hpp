//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "kernels.hpp"

namespace micron::math::fft::__impl
{

template<fft_scalar F> class __engine
{
  usize __n{}, __m{};
  buffer<complex<F>> __twiddles, __chirp, __kernel;
  buffer<usize> __sizes, __radices, __twiddle_offsets;

  static usize
  __radix(usize n) noexcept
  {
    if ( n >= 32 && !(n & (n - 1)) && (__builtin_ctzll(n) & 1) ) return 2;
    if ( n == 8 ) return 8;
    for ( usize r : { usize(4), usize(2), usize(3), usize(5), usize(7) } )
      if ( n % r == 0 ) return r;
    return n;
  }

  template<bool Inverse>
  void
  __combine_stage(complex<F> *out, usize stage, usize begin, usize end) const noexcept
  {
    usize m = __sizes[stage + 1];
    const auto *tw = __twiddles.data() + __twiddle_offsets[stage];
    switch ( __radices[stage] ) {
    case 2:
      __stage<2, Inverse>(out, tw, m, begin, end);
      break;
    case 3:
      __stage<3, Inverse>(out, tw, m, begin, end);
      break;
    case 4:
      __stage<4, Inverse>(out, tw, m, begin, end);
      break;
    case 5:
      __stage<5, Inverse>(out, tw, m, begin, end);
      break;
    case 7:
      __stage<7, Inverse>(out, tw, m, begin, end);
      break;
    }
  }

  template<bool Inverse>
  void
  __smooth_stage(const complex<F> *in, complex<F> *out, usize stage, usize stride) const noexcept
  {
    if ( stage == __radices.size() ) {
      *out = *in;
      return;
    }
    usize r = __radices[stage], m = __sizes[stage + 1];
    if ( m == 1 ) {
      switch ( r ) {
      case 2:
        __leaf<2, Inverse>(in, out, stride);
        break;
      case 3:
        __leaf<3, Inverse>(in, out, stride);
        break;
      case 4:
        __leaf<4, Inverse>(in, out, stride);
        break;
      case 5:
        __leaf<5, Inverse>(in, out, stride);
        break;
      case 7:
        __leaf<7, Inverse>(in, out, stride);
        break;
      case 8:
        __leaf<8, Inverse>(in, out, stride);
        break;
      }
      return;
    }
    for ( usize j = 0; j < r; ++j ) __smooth_stage<Inverse>(in + j * stride, out + j * m, stage + 1, stride * r);
    __combine_stage<Inverse>(out, stage, 0, m);
  }

  // powers of four end in a fixed block of 16 points
  template<bool Inverse>
  static void
  __power4(const complex<F> *__restrict in, complex<F> *__restrict out, const complex<F> *__restrict tw, usize n, usize stride) noexcept
  {
    using P = __complex_packet<F>;
    static_assert(4 % P::width == 0);
    const usize m = n / 4;
    if ( m == 4 ) {
      __leaf<4, Inverse>(in, out, 4 * stride);
      __leaf<4, Inverse>(in + stride, out + 4, 4 * stride);
      __leaf<4, Inverse>(in + 2 * stride, out + 8, 4 * stride);
      __leaf<4, Inverse>(in + 3 * stride, out + 12, 4 * stride);
      for ( usize k = 0; k < 4; k += P::width ) __stage_packet<4, Inverse, P>(out, tw, 4, k);
      return;
    }
    for ( usize j = 0; j < 4; ++j ) __power4<Inverse>(in + j * stride, out + m * j, tw + 3 * m, m, 4 * stride);
    for ( usize k = 0; k < m; k += P::width ) __stage_packet<4, Inverse, P>(out, tw, m, k);
  }

  // NOTE: split odd powers of two once at radix two
  // both halves then finish in full packets without reloading scalar leaves
  template<bool Inverse>
  static void
  __power2(const complex<F> *in, complex<F> *out, const complex<F> *tw, usize n, usize stride, usize radix) noexcept
  {
    if ( radix == 4 ) return __power4<Inverse>(in, out, tw, n, stride);
    const usize m = n / 2;
    __power4<Inverse>(in, out, tw + m, m, 2 * stride);
    __power4<Inverse>(in + stride, out + m, tw + m, m, 2 * stride);
    using P = __complex_packet<F>;
    for ( usize k = 0; k < m; k += P::width ) __stage_packet<2, Inverse, P>(out, tw, m, k);
  }

  void
  __smooth(const complex<F> *in, complex<F> *out, usize n, usize stride, bool inverse) const noexcept
  {
    usize stage = 0;
    while ( __sizes[stage] != n ) ++stage;
    if ( n >= 16 && !(n & (n - 1)) ) {
      const auto *tw = __twiddles.data() + __twiddle_offsets[stage];
      return inverse ? __power2<true>(in, out, tw, n, stride, __radices[stage]) : __power2<false>(in, out, tw, n, stride, __radices[stage]);
    }
    if ( inverse )
      __smooth_stage<true>(in, out, stage, stride);
    else
      __smooth_stage<false>(in, out, stage, stride);
  }

  void
  __combine(complex<F> *out, usize, bool inverse, usize begin, usize end) const noexcept
  {
    if ( inverse )
      __combine_stage<true>(out, 0, begin, end);
    else
      __combine_stage<false>(out, 0, begin, end);
  }

  template<typename Runner>
  void
  __parallel_smooth(const complex<F> *in, complex<F> *out, bool inverse, Runner &runner) const noexcept
  {
    if ( __m < 1024 || runner.workers == 1 ) {
      __smooth(in, out, __m, 1, inverse);
      return;
    }
    usize r = __radices[0], m = __m / r;
    runner(r, out, 0, [&](usize j, complex<F> *) noexcept { __smooth(in + j, out + j * m, m, r, inverse); });
    constexpr usize block = 64;
    runner((m + block - 1) / block, out, 0, [&](usize j, complex<F> *) noexcept {
      usize end = (j + 1) * block < m ? (j + 1) * block : m;
      __combine(out, __m, inverse, j * block, end);
    });
  }

public:
  explicit __engine(usize n) : __n(n)
  {
    if ( !n || n > __limit / (16 * sizeof(complex<F>)) ) exc<except::length_error>("fft: unsupported length");
    usize remaining = n;
    for ( usize r : { usize(2), usize(3), usize(5), usize(7) } )
      while ( remaining % r == 0 ) remaining /= r;
    __m = n;
    if ( remaining != 1 ) {
      __m = next_fast_len(__add(n, n) - 1);
      // allow at most one sixteenth more padding for a power of two
      usize power = 1;
      while ( power < __m ) power *= 2;
      if ( power - __m <= __m / 16 ) __m = power;
    }
    usize offset = 0;
    for ( usize size = __m; size > 1; ) {
      usize radix = __radix(size);
      __sizes.push_back(size);
      __radices.push_back(radix);
      __twiddle_offsets.push_back(offset);
      offset += (radix - 1) * (size / radix);
      size /= radix;
    }
    __sizes.push_back(1);
    __twiddles.resize(offset);
    // radix two and four leave room in the first row for a full quadrant
    // the standalone eight point leaf has only unit twiddles
    const usize quarter = __m != 8 && __m % 4 == 0 ? __m / 4 : 0;
    if ( quarter ) root_prefix(__twiddles.data(), quarter, __m);
    for ( usize stage = 0; stage < __radices.size(); ++stage ) {
      usize r = __radices[stage], m = __sizes[stage + 1], step = __m / __sizes[stage];
      auto *tw = __twiddles.data() + __twiddle_offsets[stage];
      for ( usize j = 1; j < r; ++j )
        for ( usize k = !stage && j == 1 ? quarter : 0; k < m; ++k ) {
          const usize phase = j * k * step;
          auto &w = tw[(j - 1) * m + k];
          if ( !quarter )
            w = __root<F>(phase, __m);
          else {
            const auto z = __twiddles[phase % quarter];
            switch ( phase / quarter ) {
            case 0:
              w = z;
              break;
            case 1:
              w = { z.imag, -z.real };
              break;
            case 2:
              w = -z;
              break;
            default:
              w = { -z.imag, z.real };
              break;
            }
          }
        }
    }
    if ( __m == __n ) return;
    __chirp.resize(n);
    __kernel.resize(__m);
    buffer<complex<F>> time(__m);
    usize square = 0, delta = 1, modulus = 2 * n;
    // (n-k)^2 and k^2 differ by n^2 modulo 2n.
    for ( usize k = 0; k <= n / 2; ++k ) {
      __chirp[k] = __root<F>(square, modulus);
      if ( k && k != n - k ) __chirp[n - k] = n % 2 ? -__chirp[k] : __chirp[k];
      square = (square + delta) % modulus;
      delta = (delta + 2) % modulus;
    }
    time[0] = conj(__chirp[0]);
    for ( usize k = 1; k < n; ++k ) time[__m - k] = time[k] = conj(__chirp[k]);
    __smooth(time.data(), __kernel.data(), __m, 1, false);
  }

  usize
  size() const noexcept
  {
    return __n;
  }

  usize
  scratch_size() const noexcept
  {
    return __m == __n ? 0 : 2 * __m;
  }

  bool
  uses_bluestein() const noexcept
  {
    return __m != __n;
  }

  template<typename Runner>
  void
  execute_parallel(const complex<F> *in, complex<F> *out, complex<F> *scratch, bool inverse, Runner &runner) const noexcept
  {
    if ( __m == __n ) {
      __parallel_smooth(in, out, inverse, runner);
      return;
    }
    auto *a = scratch, *b = scratch + __m;
    for ( usize k = 0; k < __m; ++k ) a[k] = k < __n ? (inverse ? conj(in[k]) : in[k]) * __chirp[k] : complex<F>{};
    __parallel_smooth(a, b, false, runner);
    constexpr usize block = 256;
    runner((__m + block - 1) / block, b, 0, [&](usize j, complex<F> *) noexcept {
      usize begin = j * block, count = __m - begin < block ? __m - begin : block;
      __multiply(b + begin, __kernel.data() + begin, count);
    });
    __parallel_smooth(b, a, true, runner);
    for ( usize k = 0; k < __n; ++k ) {
      auto z = (a[k] * __chirp[k]) / F(__m);
      out[k] = inverse ? conj(z) : z;
    }
  }

  void
  execute(const complex<F> *in, complex<F> *out, complex<F> *scratch, bool inverse, usize stride = 1) const noexcept
  {
    if ( __m == __n ) {
      __smooth(in, out, __n, stride, inverse);
      return;
    }
    auto *a = scratch, *b = scratch + __m;
    for ( usize k = 0; k < __m; ++k ) a[k] = k < __n ? (inverse ? conj(in[k * stride]) : in[k * stride]) * __chirp[k] : complex<F>{};
    __smooth(a, b, __m, 1, false);
    __multiply(b, __kernel.data(), __m);
    __smooth(b, a, __m, 1, true);
    for ( usize k = 0; k < __n; ++k ) {
      auto z = (a[k] * __chirp[k]) / F(__m);
      out[k] = inverse ? conj(z) : z;
    }
  }
};

};      // namespace micron::math::fft::__impl
