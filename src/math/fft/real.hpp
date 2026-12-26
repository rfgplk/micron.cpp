//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "plan.hpp"

namespace micron::math::fft
{

enum class r2r_kind { dct_i, dct_ii, dct_iii, dct_iv, dst_i, dst_ii, dst_iii, dst_iv, hartley, halfcomplex_fftw, halfcomplex_fftpack };

// fftw stores real parts first and imaginary parts in reverse
// fftpack interleaves both after dc; neither stores imaginary dc or nyquist
enum class halfcomplex_layout { fftw, fftpack };

namespace __impl
{
inline r2r_kind
__halfcomplex_kind(halfcomplex_layout layout)
{
  if ( layout == halfcomplex_layout::fftw ) return r2r_kind::halfcomplex_fftw;
  if ( layout == halfcomplex_layout::fftpack ) return r2r_kind::halfcomplex_fftpack;
  exc<except::invalid_argument>("fft: invalid half-complex layout");
}

inline r2r_kind
__inverse_kind(r2r_kind kind) noexcept
{
  switch ( kind ) {
  case r2r_kind::dct_ii:
    return r2r_kind::dct_iii;
  case r2r_kind::dct_iii:
    return r2r_kind::dct_ii;
  case r2r_kind::dst_ii:
    return r2r_kind::dst_iii;
  case r2r_kind::dst_iii:
    return r2r_kind::dst_ii;
  default:
    return kind;
  }
}

inline usize
__logical_size(usize n, r2r_kind kind)
{
  if ( unsigned(kind) > unsigned(r2r_kind::halfcomplex_fftpack) ) exc<except::invalid_argument>("fft: invalid real transform kind");
  if ( !n || (kind == r2r_kind::dct_i && n < 2) ) exc<except::invalid_argument>("fft: invalid real transform length");
  if ( kind == r2r_kind::dct_i ) return __mul(2, n - 1);
  if ( kind == r2r_kind::dst_i ) return __mul(2, __add(n, 1));
  return kind >= r2r_kind::hartley ? n : __mul(2, n);
}

template<fft_scalar F> class __real_engine
{
  usize __n, __logical, __length;
  r2r_kind __kind;
  __engine<F> __fft;
  buffer<complex<F>> __phase, __roots;

  static constexpr F __sqrt2 = F(1.414213562373095048801688724209698078569671875376948073L);

  // type ii orders even samples first then reversed odd samples
  // type iii undoes this permutation
  usize
  __index(usize j) const noexcept
  {
    return 2 * j < __n ? 2 * j : 2 * (__n - j) - 1;
  }

  template<typename Transform, typename Read, typename Write>
  void
  __forward(complex<F> *time, complex<F> *freq, Transform run, Read read, Write write) const noexcept
  {
    if ( __length & 1 ) {
      for ( usize j = 0; j < __length; ++j ) time[j] = { read(j) };
      run(false);
      for ( usize k = 0; k <= __length / 2; ++k ) write(k, freq[k]);
    } else {
      usize h = __length / 2;
      for ( usize j = 0; j < h; ++j ) time[j] = { read(2 * j), read(2 * j + 1) };
      run(false);
      __real_pairs<false>(h, __roots.data(), [&](usize k) { return freq[k]; }, write);
    }
  }

  template<typename Transform, typename Read, typename Write>
  void
  __backward(complex<F> *time, complex<F> *freq, Transform run, Read read, Write write) const noexcept
  {
    usize h = __n / 2;
    if ( __n & 1 ) {
      for ( usize k = 0; k <= h; ++k ) time[k] = read(k);
      for ( usize k = h + 1; k < __n; ++k ) time[k] = conj(time[__n - k]);
      run(true);
      for ( usize j = 0; j < __n; ++j ) write(j, freq[j].real);
    } else {
      __real_pairs<true>(h, __roots.data(), read, [&](usize k, complex<F> z) { time[k] = z; });
      run(true);
      for ( usize j = 0; j < h; ++j ) {
        write(2 * j, F(2) * freq[j].real);
        write(2 * j + 1, F(2) * freq[j].imag);
      }
    }
  }

  template<typename Transform>
  void
  __type_iv(complex<F> *data, complex<F> *time, complex<F> *freq, Transform run) const noexcept
  {
    // pair opposite samples; the rotated fft gives even coefficients in the real part
    // and reversed odd coefficients in the negative imaginary part
    const bool sine = __kind == r2r_kind::dst_iv;
    usize m = __fft.size();
    if ( !(__n & 1) ) {
      for ( usize j = 0; j < m; ++j ) {
        F x = data[2 * j].real, y = data[__n - 1 - 2 * j].real;
        time[j] = (sine ? complex<F>{ y, x } : complex<F>{ x, y }) * __phase[j];
      }
      run(false);
      for ( usize k = 0; k < m; ++k ) {
        auto z = freq[k] * __phase[m + k];
        data[2 * k] = { F(2) * z.real };
        data[__n - 1 - 2 * k] = { (sine ? F(2) : F(-2)) * z.imag };
      }
    } else {
      // doubling indices modulo odd n visits every bin
      // reflect the upper half of the odd extension at both ends
      for ( usize j = 0; j < __n; ++j ) {
        usize index = __index(j);
        F x = data[sine ? __n - 1 - index : index].real;
        time[j] = __phase[j] * (2 * j < __n ? x : -x);
      }
      run(false);
      for ( usize k = 0; k < __n; ++k ) {
        bool high = 2 * k >= __n;
        auto z = freq[high ? 2 * k - __n : 2 * k] * __phase[m + k];
        data[__index(k)] = { (high && !sine ? F(-2) : F(2)) * z.real };
      }
    }
  }

public:
  __real_engine(usize n, r2r_kind kind)
      : __n(n), __logical(__logical_size(n, kind)), __length(kind == r2r_kind::dct_i || kind == r2r_kind::dst_i ? __logical : n),
        __kind(kind), __fft(__length & 1 ? __length : __length / 2)
  {
    if ( kind == r2r_kind::dct_iv || kind == r2r_kind::dst_iv ) {
      usize m = __fft.size();
      __phase.resize(2 * m);
      root_prefix(__phase.data(), m, 2 * n);
      auto shift = __root<F>(1, 8 * n);
      for ( usize k = 0; k < m; ++k ) __phase[m + k] = __phase[k] * shift;
      return;
    }
    if ( !(__length & 1) ) {
      __roots.resize(__length / 4 + 1);
      root_prefix(__roots.data(), __roots.size(), __length);
    }
    if ( kind == r2r_kind::dct_ii || kind == r2r_kind::dct_iii || kind == r2r_kind::dst_ii || kind == r2r_kind::dst_iii ) {
      __phase.resize(n / 2 + 1);
      root_prefix(__phase.data(), __phase.size(), 4 * n);
    }
  }

  usize
  logical_size() const noexcept
  {
    return __logical;
  }

  usize
  scratch_size() const noexcept
  {
    return 2 * __fft.size() + __fft.scratch_size();
  }

  template<typename Runner>
  void
  execute(complex<F> *data, complex<F> *scratch, bool inverse, bool ortho, Runner &runner, bool parallel) const noexcept
  {
    auto kind = inverse ? __inverse_kind(__kind) : __kind;
    auto *time = scratch, *freq = time + __fft.size(), *temp = freq + __fft.size();
    auto run = [&](bool backward) {
      if ( parallel )
        __fft.execute_parallel(time, freq, temp, backward, runner);
      else
        __fft.execute(time, freq, temp, backward);
    };
    if ( kind == r2r_kind::dct_iv || kind == r2r_kind::dst_iv ) return __type_iv(data, time, freq, run);
    if ( kind == r2r_kind::dct_i ) {
      __forward(
          time, freq, run,
          [&](usize j) {
            F x = data[j < __n ? j : __length - j].real;
            return ortho && (j == 0 || j == __n - 1) ? x * __sqrt2 : x;
          },
          [&](usize k, complex<F> z) { data[k] = { ortho && (k == 0 || k == __n - 1) ? z.real / __sqrt2 : z.real }; });
    } else if ( kind == r2r_kind::dst_i ) {
      __forward(
          time, freq, run,
          [&](usize j) {
            if ( !j || j == __n + 1 ) return F(0);
            return j <= __n ? data[j - 1].real : -data[__length - j - 1].real;
          },
          [&](usize k, complex<F> z) {
            if ( k && k <= __n ) data[k - 1] = { -z.imag };
          });
    } else if ( kind == r2r_kind::dct_ii || kind == r2r_kind::dst_ii ) {
      const bool sine = kind == r2r_kind::dst_ii;
      __forward(
          time, freq, run,
          [&](usize j) {
            usize index = __index(j);
            F x = data[index].real;
            return sine && (index & 1) ? -x : x;
          },
          [&](usize k, complex<F> z) {
            auto t = z * __phase[k];
            data[sine ? __n - 1 - k : k] = { ortho && !k ? __sqrt2 * t.real : F(2) * t.real };
            if ( k && 2 * k != __n ) data[sine ? k - 1 : __n - k] = { F(-2) * t.imag };
          });
    } else if ( kind == r2r_kind::dct_iii || kind == r2r_kind::dst_iii ) {
      const bool sine = kind == r2r_kind::dst_iii;
      __backward(
          time, freq, run,
          [&](usize k) {
            F x = data[sine ? __n - 1 - k : k].real;
            if ( !k ) return complex<F>{ ortho ? x * __sqrt2 : x };
            return complex<F>{ x, -data[sine ? k - 1 : __n - k].real } * conj(__phase[k]);
          },
          [&](usize j, F x) {
            usize index = __index(j);
            data[index] = { sine && (index & 1) ? -x : x };
          });
    } else if ( kind == r2r_kind::hartley ) {
      __forward(
          time, freq, run, [&](usize j) { return data[j].real; },
          [&](usize k, complex<F> z) {
            data[k] = { z.real - z.imag };
            if ( k && 2 * k != __n ) data[__n - k] = { z.real + z.imag };
          });
    } else {
      const bool interleaved = kind == r2r_kind::halfcomplex_fftpack;
      auto re = [&](usize k) { return interleaved && k ? 2 * k - 1 : k; };
      auto im = [&](usize k) { return interleaved ? 2 * k : __n - k; };
      if ( inverse ) {
        __backward(
            time, freq, run,
            [&](usize k) {
              if ( !k || 2 * k == __n ) return complex<F>{ data[re(k)].real };
              complex<F> z{ data[re(k)].real, data[im(k)].real };
              return ortho ? z / __sqrt2 : z;
            },
            [&](usize j, F x) { data[j] = { x }; });
      } else {
        __forward(
            time, freq, run, [&](usize j) { return data[j].real; },
            [&](usize k, complex<F> z) {
              if ( k && 2 * k != __n ) {
                if ( ortho ) z *= __sqrt2;
                data[im(k)] = { z.imag };
              }
              data[re(k)] = { z.real };
            });
      }
    }
  }
};
}      // namespace __impl

template<fft_scalar F> class r2r_plan
{
  descriptor<F> __desc;
  buffer<__impl::__real_engine<F>> __engines;
  buffer<usize> __steps;
  usize __volume{}, __logical{ 1 }, __line_size{}, __scratch_size{}, __data_size{};

public:
  r2r_plan(usize n, r2r_kind kind, normalization norm = normalization::backward)
      : r2r_plan(
            [&] {
              descriptor<F> d(n);
              d.norm = norm;
              return d;
            }(),
            buffer<r2r_kind>{ kind })
  {
  }

  r2r_plan(const descriptor<F> &d, const buffer<r2r_kind> &kinds) : __desc(d)
  {
    if ( unsigned(d.norm) > unsigned(normalization::ortho) ) exc<except::invalid_argument>("fft: invalid normalization");
    if ( d.shape.empty() || d.kind != domain::complex ) exc<except::invalid_argument>("fft: invalid real transform descriptor");
    __volume = __impl::__product(d.shape);
    if ( __desc.axes.empty() )
      for ( usize i = 0; i < d.shape.size(); ++i ) __desc.axes.push_back(i);
    if ( kinds.size() != __desc.axes.size() ) exc<except::invalid_argument>("fft: one real transform kind per axis required");
    usize engine_scratch = 0;
    for ( usize i = 0; i < __desc.axes.size(); ++i ) {
      usize axis = __desc.axes[i];
      if ( axis >= d.shape.size() ) exc<except::invalid_argument>("fft: axis out of range");
      for ( usize j = 0; j < i; ++j )
        if ( __desc.axes[j] == axis ) exc<except::invalid_argument>("fft: duplicate axis");
      __engines.push_back(__impl::__real_engine<F>(d.shape[axis], kinds[i]));
      __logical = __impl::__mul(__logical, __engines[i].logical_size());
      if ( __engines[i].scratch_size() > engine_scratch ) engine_scratch = __engines[i].scratch_size();
      if ( d.shape[axis] > __line_size ) __line_size = d.shape[axis];
    }
    __scratch_size = __impl::__add(__line_size, engine_scratch);
    __data_size = __impl::__mul(__volume, d.batches);
    __steps.resize(d.shape.size());
    usize step = 1;
    for ( usize i = d.shape.size(); i-- > 0; ) {
      __steps[i] = step;
      step *= d.shape[i];
    }
    __impl::__mul(__impl::__add(__impl::__complete_layout(__desc.input, d.shape, d.batches), 1), sizeof(F));
    __impl::__mul(__impl::__add(__impl::__complete_layout(__desc.output, d.shape, d.batches), 1), sizeof(F));
    __impl::__mul(workspace_size(), sizeof(complex<F>));
  }

  const descriptor<F> &
  configuration() const noexcept
  {
    return __desc;
  }

  usize
  size() const noexcept
  {
    return __data_size;
  }

  usize
  workspace_size(usize workers = 1) const
  {
    if ( !workers ) exc<except::invalid_argument>("fft: zero workers");
    return __impl::__add(__data_size, __impl::__mul(workers, __scratch_size));
  }

  usize
  workspace_bytes(usize workers = 1) const
  {
    return __impl::__mul(workspace_size(workers), sizeof(complex<F>));
  }

  template<typename Runner>
  max_t
  __execute(const F *input, F *output, workspace_view<F> work, direction dir, Runner &runner) const noexcept
  {
    if ( dir != direction::forward && dir != direction::backward ) return -22;
    if ( !__desc.batches ) return 0;
    if ( !input || !output ) return -22;
    if ( !runner.workers || runner.workers > (__impl::__limit - __data_size) / __scratch_size || !work.data
         || work.size < __data_size + runner.workers * __scratch_size )
      return -105;
    F scale = __impl::__scale<F>(__desc.norm, dir, __logical) * (dir == direction::forward ? __desc.forward_scale : __desc.backward_scale);
    if ( __desc.shape.size() == 1 && __desc.batches == 1 && __desc.input.strides[0] == 1 && __desc.output.strides[0] == 1 ) {
      input += __desc.input.offset;
      output += __desc.output.offset;
      for ( usize j = 0; j < __volume; ++j ) work.data[j] = { input[j] };
      __engines[0].execute(work.data, work.data + __volume, dir == direction::backward, __desc.norm == normalization::ortho, runner, true);
      for ( usize j = 0; j < __volume; ++j ) output[j] = work.data[j].real * scale;
      return max_t(__volume * sizeof(F));
    }
    auto *data = work.data;
    for ( usize b = 0; b < __desc.batches; ++b )
      for ( usize k = 0; k < __volume; ++k ) data[b * __volume + k] = { input[__impl::__offset(k, __desc.shape, __desc.input, b)] };
    for ( usize a = 0; a < __desc.axes.size(); ++a ) {
      usize axis = __desc.axes[a], n = __desc.shape[axis], stride = __steps[axis];
      runner(__data_size / n, data + __data_size, __scratch_size, [&](usize line, complex<F> *scratch) noexcept {
        usize base = (line / stride) * (stride * n) + line % stride;
        auto *row = stride == 1 ? data + base : scratch;
        if ( stride != 1 )
          for ( usize j = 0; j < n; ++j ) row[j] = data[base + j * stride];
        __engines[a].execute(row, scratch + __line_size, dir == direction::backward, __desc.norm == normalization::ortho, runner,
                             __data_size / n == 1);
        if ( stride != 1 )
          for ( usize j = 0; j < n; ++j ) data[base + j * stride] = row[j];
      });
    }
    for ( usize b = 0; b < __desc.batches; ++b )
      for ( usize k = 0; k < __volume; ++k )
        output[__impl::__offset(k, __desc.shape, __desc.output, b)] = data[b * __volume + k].real * scale;
    return max_t(__data_size * sizeof(F));
  }

  max_t
  execute(const F *input, F *output, workspace_view<F> work, direction dir = direction::forward) const noexcept
  {
    __impl::__serial<F> runner;
    return __execute(input, output, work, dir, runner);
  }
};

template<fft_scalar F>
buffer<F>
real_transform(const F *input, usize n, r2r_kind kind, direction dir = direction::forward, normalization norm = normalization::backward)
{
  r2r_plan<F> p(n, kind, norm);
  workspace<F> work(p);
  buffer<F> out(n);
  if ( p.execute(input, out.data(), work.view(), dir) < 0 ) exc<except::invalid_argument>("fft: invalid real transform input");
  return out;
}

template<fft_scalar F>
buffer<F>
dht(const F *input, usize n, normalization norm = normalization::backward, direction dir = direction::forward)
{
  return real_transform(input, n, r2r_kind::hartley, dir, norm);
}

template<fft_scalar F>
buffer<F>
r2hc(const F *input, usize n, halfcomplex_layout layout = halfcomplex_layout::fftw, normalization norm = normalization::backward)
{
  return real_transform(input, n, __impl::__halfcomplex_kind(layout), direction::forward, norm);
}

template<fft_scalar F>
buffer<F>
hc2r(const F *input, usize n, halfcomplex_layout layout = halfcomplex_layout::fftw, normalization norm = normalization::backward)
{
  return real_transform(input, n, __impl::__halfcomplex_kind(layout), direction::backward, norm);
}

template<fft_scalar F>
buffer<F>
dct(const F *input, usize n, unsigned type = 2, normalization norm = normalization::backward, direction dir = direction::forward)
{
  if ( type < 1 || type > 4 ) exc<except::invalid_argument>("fft: DCT type must be 1..4");
  return real_transform(input, n, r2r_kind(type - 1), dir, norm);
}

template<fft_scalar F>
buffer<F>
dst(const F *input, usize n, unsigned type = 2, normalization norm = normalization::backward, direction dir = direction::forward)
{
  if ( type < 1 || type > 4 ) exc<except::invalid_argument>("fft: DST type must be 1..4");
  return real_transform(input, n, r2r_kind(type + 3), dir, norm);
}

};      // namespace micron::math::fft
