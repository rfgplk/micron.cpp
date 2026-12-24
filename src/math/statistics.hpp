//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../slice.hpp"
#include "../sort/sort.hpp"
#include "bits/exp.hpp"
#include "bits/log.hpp"
#include "bits/manip.hpp"
#include "bits/sqrt.hpp"
#include "reduce.hpp"

#include "__precision.hpp"

__micron_math_precise_begin namespace micron::math::statistics
{

  namespace detail
  {
  template<ieee754_floating F> struct compensated_sum {
    F sum = 0, correction = 0;

    constexpr void
    add(F value) noexcept
    {
      const F next = sum + value;
      correction += mkbits::manip::fabs(sum) >= mkbits::manip::fabs(value) ? (sum - next) + value : (value - next) + sum;
      sum = next;
    }

    constexpr F
    total() const noexcept
    {
      return sum + correction;
    }
  };

  template<ieee754_floating F> struct sample_scale {
    int exponent;
    F factor;

    constexpr explicit sample_scale(int e) noexcept
        : exponent(e), factor(e >= -ieee::traits<F>::exp_bias && e < ieee::traits<F>::exp_bias ? mkbits::manip::scalbn(F(1), -e) : F(0))
    {
    }

    constexpr F
    operator()(F value) const noexcept
    {
      return factor ? value * factor : mkbits::manip::scalbn(value, -exponent);
    }
  };

  template<ieee754_floating F> struct positive_bounds {
    F low = 0, high = 0;

    constexpr F
    clamp(F value) const noexcept
    {
      return value < low ? low : value > high ? high : value;
    }
  };

  template<ieee754_floating F>
  constexpr positive_bounds<F>
  positive_sample(raw_slice<const F> values) noexcept
  {
    if ( !values.ptr || !values.len ) return {};
    positive_bounds<F> bounds{ values[0], values[0] };
    for ( const F item : values ) {
      if ( !(item > 0) || !ieee::is_finite(item) ) return {};
      if ( item < bounds.low ) bounds.low = item;
      if ( item > bounds.high ) bounds.high = item;
    }
    return bounds;
  }
  }      // namespace detail

  template<ieee754_floating F> struct frequency_edge {
    F upper;
    usize index;

    constexpr bool
    operator<(const frequency_edge &other) const noexcept
    {
      return upper < other.upper || (upper == other.upper && index < other.index);
    }
  };

  // Counts follow input order. The first occurrence of a repeated upper
  // boundary receives the interval. The final count covers the upper tail.
  // All four buffers are disjoint. Invalid inputs leave the output untouched.
  template<ieee754_floating F>
  [[nodiscard]] inline bool frequency(raw_slice<const F> data, raw_slice<const F> upper, raw_slice<u64> counts,
                                      raw_slice<frequency_edge<F>> scratch) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !counts.ptr || !counts.len || counts.len - 1 != upper.len || scratch.len < upper.len || (data.len && !data.ptr)
         || (upper.len && (!upper.ptr || !scratch.ptr)) )
      return false;
    bool ordered = true;
    for ( usize i = 0; i < upper.len; ++i ) {
      if ( !ieee::is_finite(upper[i]) ) return false;
      ordered &= !i || upper[i] >= upper[i - 1];
    }
    for ( usize i = 0; i < data.len; ++i )
      if ( !ieee::is_finite(data[i]) ) return false;

    if ( !ordered ) {
      struct table: raw_slice<frequency_edge<F>> {
        using size_type [[maybe_unused]] = usize;

        frequency_edge<F> *
        data() noexcept
        {
          return this->ptr;
        }
      } edges{ { scratch.ptr, upper.len } };

      for ( usize i = 0; i < upper.len; ++i ) edges[i] = { upper[i], i };
      micron::sort::sort(edges);
    }
    for ( u64 &count : counts ) count = 0;
    if ( !upper.len ) {
      counts[0] = data.len;
      return true;
    }
    // Advance independent searches together to hide the latency of each
    // dependent load. An odd left half retains one known upper bound.
    const auto fill = [&]<bool Ordered>() {
      const auto edge = [&](usize j) { return Ordered ? upper[j] : scratch[j].upper; };
      const auto record = [&](usize j) { ++counts[Ordered || j == upper.len ? j : scratch[j].index]; };
      usize i = 0;
      for ( ; data.len - i >= 4; i += 4 ) {
        usize lo[4]{};
        for ( usize width = upper.len; width > 1; width -= width / 2 ) {
          const usize step = width / 2;
          for ( usize k = 0; k < 4; ++k ) lo[k] += edge(lo[k] + step - 1) < data[i + k] ? step : 0;
        }
        for ( usize k = 0; k < 4; ++k ) record(lo[k] + (edge(lo[k]) < data[i + k]));
      }
      for ( ; i < data.len; ++i ) {
        usize lo = 0, hi = upper.len;
        while ( lo < hi ) {
          const usize mid = lo + (hi - lo) / 2;
          if ( edge(mid) < data[i] )
            lo = mid + 1;
          else
            hi = mid;
        }
        record(lo);
      }
    };
    if ( ordered )
      fill.template operator()<true>();
    else
      fill.template operator()<false>();
    return true;
  }

  template<__impl::real_sample X, __impl::real_sample B, class Counts, class Scratch>
    requires micron::same_as<typename X::value_type, typename B::value_type> && requires(Counts &counts, Scratch &scratch) {
      { counts.begin() } -> micron::same_as<u64 *>;
      { scratch.begin() } -> micron::same_as<frequency_edge<typename X::value_type> *>;
      counts.size();
      scratch.size();
    }
  [[nodiscard]] inline bool frequency(const X &data, const B &upper, Counts &counts, Scratch &scratch) noexcept
  {
    return frequency<typename X::value_type>({ data.cbegin(), data.size() }, { upper.cbegin(), upper.size() },
                                             { counts.begin(), counts.size() }, { scratch.begin(), scratch.size() });
  }

  // Partition writable scratch around the retained middle. The fraction
  // specifies the total discarded share, rounded down to whole pairs.
  template<ieee754_floating F> [[nodiscard]] inline F trimmed_mean(raw_slice<F> values, f64 fraction) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !values.ptr || !values.len || !(fraction >= 0 && fraction <= 1) ) return ieee::qnan_v<F>();
    const usize cut = fraction == 1 ? values.len / 2 : usize(f64(values.len) * fraction * .5);
    if ( cut >= values.len - cut ) return ieee::qnan_v<F>();
    for ( const F item : values )
      if ( !ieee::is_finite(item) ) return ieee::qnan_v<F>();
    F *const end = values.ptr + values.len;
    F *const first = values.ptr + cut;
    F *const last = end - cut;
    if ( cut ) {
      (void)micron::math::nth_element(values.ptr, end, cut - 1);
      (void)micron::math::nth_element(first, end, usize(last - first));
    }
    detail::compensated_sum<F> sum;
    for ( const F *p = first; p < last; ++p ) sum.add(*p);
    const F count = F(last - first);
    if ( ieee::is_finite(sum.total()) ) return sum.total() / count;

    // If the sum overflowed, divide by a power of two before accumulating.
    const int shift = mkbits::manip::ilogb(count) + 1;
    const detail::sample_scale<F> scale(shift);
    detail::compensated_sum<F> scaled;
    for ( const F *p = first; p < last; ++p ) scaled.add(scale(*p));
    return scaled.total() / scale(count);
  }

  // Sort caller-owned scratch in place. A sample with no repeated value
  // has no mode. Ties resolve to the smallest of the most frequent values.
  template<ieee754_floating F> [[nodiscard]] inline F mode(raw_slice<F> values) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !values.ptr || values.len < 2 ) return ieee::qnan_v<F>();
    for ( const F item : values )
      if ( !ieee::is_finite(item) ) return ieee::qnan_v<F>();

    struct sample: raw_slice<F> {
      using size_type = usize;

      F *
      data() noexcept
      {
        return this->ptr;
      }
    } scratch{ values };

    micron::sort::sort(scratch);
    usize best = 1;
    F result = ieee::qnan_v<F>();
    for ( usize first = 0; first < values.len; ) {
      usize past = first + 1;
      while ( past < values.len && values[past] == values[first] ) ++past;
      if ( past - first > best ) {
        result = values[first];
        best = past - first;
      }
      first = past;
    }
    return result;
  }

  // Both means require a nonempty sample of positive finite values.
  template<ieee754_floating F> [[nodiscard]] constexpr F geometric_mean(raw_slice<const F> values) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    const auto bounds = detail::positive_sample(values);
    if ( bounds.low == 0 ) return ieee::qnan_v<F>();
    if ( bounds.low == bounds.high ) return bounds.low;
    detail::compensated_sum<F> exponents, mantissas;
    for ( const F value : values ) {
      const int exponent = mkbits::manip::ilogb(value);
      exponents.add(F(exponent));
      mantissas.add(mkbits::log_ns::log2(mkbits::manip::scalbn(value, -exponent)));
    }
    // Keep the fraction separate so the common power of two does not absorb it.
    const F average_exponent = exponents.total() / F(values.len);
    const int integral = int(average_exponent);
    const F fraction = (average_exponent - F(integral)) + mantissas.total() / F(values.len);
    return bounds.clamp(mkbits::manip::scalbn(mkbits::exp_ns::exp2(fraction), integral));
  }

  template<ieee754_floating F> [[nodiscard]] constexpr F harmonic_mean(raw_slice<const F> values) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    const auto bounds = detail::positive_sample(values);
    if ( bounds.low == 0 ) return ieee::qnan_v<F>();
    detail::compensated_sum<F> scaled_reciprocals;
    for ( const F value : values ) scaled_reciprocals.add(bounds.low / value);
    return bounds.clamp(bounds.low / (scaled_reciprocals.total() / F(values.len)));
  }

  template<ieee754_floating F> struct paired_moments {
    usize count = 0;
    int x_exponent = 0, y_exponent = 0;
    F x_origin = 0, y_origin = 0, x_offset = 0, y_offset = 0;
    F xx = 0, yy = 0, xy = 0;

    [[nodiscard]] constexpr F
    covariance(bool sample = false) const noexcept
    {
      [[maybe_unused]] const __impl::gradual_underflow fp{};
      return count > usize(sample) ? mkbits::manip::scalbn(xy / F(count - usize(sample)), x_exponent + y_exponent) : ieee::qnan_v<F>();
    }

    [[nodiscard]] constexpr F
    correlation() const noexcept
    {
      [[maybe_unused]] const __impl::gradual_underflow fp{};
      if ( xx == 0 || yy == 0 ) return ieee::qnan_v<F>();
      const F result = xy / (mkbits::sqrt_ns::sqrt(xx) * mkbits::sqrt_ns::sqrt(yy));
      return result > F(1) ? F(1) : result < F(-1) ? F(-1) : result;
    }

    [[nodiscard]] constexpr F
    r_squared() const noexcept
    {
      const F r = correlation();
      return r * r;
    }

    [[nodiscard]] constexpr F
    slope() const noexcept
    {
      [[maybe_unused]] const __impl::gradual_underflow fp{};
      return xx > 0 ? mkbits::manip::scalbn(xy / xx, y_exponent - x_exponent) : ieee::qnan_v<F>();
    }

    [[nodiscard]] constexpr F
    intercept() const noexcept
    {
      [[maybe_unused]] const __impl::gradual_underflow fp{};
      if ( xx == 0 ) return ieee::qnan_v<F>();
      const F slope_normalized = xy / xx;
      const F intercept_normalized = (y_origin - slope_normalized * x_origin) + (y_offset - slope_normalized * x_offset);
      return mkbits::manip::scalbn(intercept_normalized, y_exponent);
    }

    // Evaluate the fitted line without first rounding the slope to the units
    // of the original observations. That slope can overflow or underflow even
    // for interpolation between two finite endpoints.
    [[nodiscard]] constexpr F
    forecast(F x) const noexcept
    {
      [[maybe_unused]] const __impl::gradual_underflow fp{};
      using mkbits::manip::scalbn;
      if ( xx == 0 || !ieee::is_finite(x) ) return ieee::qnan_v<F>();
      if ( xy == 0 ) return scalbn(y_origin + y_offset, y_exponent);
      if ( x == 0 ) return intercept();
      const F rate = xy / xx;
      const int exponent = mkbits::manip::ilogb(mkbits::manip::fabs(x));
      const int shift = exponent - x_exponent;
      if ( shift < -1 ) {
        // Subtracting the origin would discard small queries near zero.
        const F base = (y_origin - rate * x_origin) + (y_offset - rate * x_offset);
        const F product = rate * scalbn(x, -exponent);
        if ( base == 0 ) return scalbn(product, y_exponent + shift);
        return scalbn(base + scalbn(product, shift), y_exponent);
      }
      // Scale a distant query and the fitted coordinates together.
      const int extra = shift > 0 ? shift : 0;
      const F dx = (scalbn(x, -x_exponent - extra) - scalbn(x_origin, -extra)) - scalbn(x_offset, -extra);
      return scalbn(scalbn(y_origin, -extra) + (scalbn(y_offset, -extra) + rate * dx), y_exponent + extra);
    }

    // The samples must be the same paired observations passed to moments().
    [[nodiscard]] constexpr F
    regression_error(raw_slice<const F> x, raw_slice<const F> y) const noexcept
    {
      [[maybe_unused]] const __impl::gradual_underflow fp{};
      if ( count < 3 || xx == 0 || x.len != count || y.len != count || !x.ptr || !y.ptr ) return ieee::qnan_v<F>();
      const F slope_normalized = xy / xx;
      const F offset = y_offset - slope_normalized * x_offset;
      const detail::sample_scale<F> xs(x_exponent), ys(y_exponent);
      detail::compensated_sum<F> residuals;
      F scale = 0;
      for ( usize i = 0; i < count; ++i ) {
        const F delta_x = xs(x[i]) - x_origin;
        const F delta_y = ys(y[i]) - y_origin;
        const F residual = mkbits::manip::fabs((delta_y - slope_normalized * delta_x) - offset);
        if ( residual == 0 ) continue;
        // A tiny residual can have a representable norm even when its square vanishes.
        if ( residual > scale ) {
          const F ratio = scale / residual;
          const F previous = residuals.total() * ratio * ratio;
          residuals = { 1, 0 };
          residuals.add(previous);
          scale = residual;
        } else {
          const F ratio = residual / scale;
          residuals.add(ratio * ratio);
        }
      }
      if ( !scale ) return 0;
      const int shift = mkbits::manip::ilogb(scale);
      const F norm = mkbits::manip::scalbn(scale, -shift) * mkbits::sqrt_ns::sqrt(residuals.total() / F(count - 2));
      return mkbits::manip::scalbn(norm, y_exponent + shift);
    }

    template<__impl::real_sample X, __impl::real_sample Y>
      requires(micron::same_as<typename X::value_type, F> && micron::same_as<typename Y::value_type, F>)
    [[nodiscard]] constexpr F
    regression_error(const X &x, const Y &y) const noexcept
    {
      return regression_error({ x.cbegin(), x.size() }, { y.cbegin(), y.size() });
    }
  };

  // Independent power-of-two scales keep squares and products representable.
  // Centering at the first pair before taking the mean retains small deviations
  // around a large shared offset. Invalid inputs return an empty result.
  template<ieee754_floating F> [[nodiscard]] constexpr paired_moments<F> moments(raw_slice<const F> x, raw_slice<const F> y) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !x.len || x.len != y.len || !x.ptr || !y.ptr ) return {};
    F xmax = 0, ymax = 0;
    bool mixed_x = false, mixed_y = false;
    for ( usize i = 0; i < x.len; ++i ) {
      if ( !ieee::is_finite(x[i]) || !ieee::is_finite(y[i]) ) return {};
      mixed_x |= ieee::sign_of(x[i]) != ieee::sign_of(x[0]);
      mixed_y |= ieee::sign_of(y[i]) != ieee::sign_of(y[0]);
      const F ax = mkbits::manip::fabs(x[i]), ay = mkbits::manip::fabs(y[i]);
      if ( ax > xmax ) xmax = ax;
      if ( ay > ymax ) ymax = ay;
    }
    paired_moments<F> result{ .count = x.len,
                              .x_exponent = xmax != 0 ? mkbits::manip::ilogb(xmax) : 0,
                              .y_exponent = ymax != 0 ? mkbits::manip::ilogb(ymax) : 0 };
    const detail::sample_scale<F> xs(result.x_exponent), ys(result.y_exponent);
    // A large origin can absorb an entire small observation before summation.
    result.x_origin = mixed_x ? F(0) : xs(x[0]);
    result.y_origin = mixed_y ? F(0) : ys(y[0]);
    detail::compensated_sum<F> sum_x, sum_y;
    for ( usize i = 0; i < x.len; ++i ) {
      sum_x.add(xs(x[i]) - result.x_origin);
      sum_y.add(ys(y[i]) - result.y_origin);
    }
    result.x_offset = sum_x.total() / F(x.len);
    result.y_offset = sum_y.total() / F(y.len);
    detail::compensated_sum<F> x2, y2, product;
    for ( usize i = 0; i < x.len; ++i ) {
      const F a = (xs(x[i]) - result.x_origin) - result.x_offset;
      const F b = (ys(y[i]) - result.y_origin) - result.y_offset;
      x2.add(a * a);
      y2.add(b * b);
      product.add(a * b);
    }
    result.xx = x2.total();
    result.yy = y2.total();
    result.xy = product.total();
    return result;
  }

  // Centered sums in units of 2^exponent. Restore the units only after
  // division or taking the root, so a finite deviation can survive even
  // when the variance would overflow or underflow.
  template<ieee754_floating F> struct sample_moments {
    usize count = 0;
    int exponent = 0;
    F absolute = 0, second = 0, third = 0, fourth = 0;

    [[nodiscard]] constexpr F
    mean_absolute_deviation() const noexcept
    {
      [[maybe_unused]] const __impl::gradual_underflow fp{};
      return count ? mkbits::manip::scalbn(absolute / F(count), exponent) : ieee::qnan_v<F>();
    }

    [[nodiscard]] constexpr F
    sum_squared_deviations() const noexcept
    {
      [[maybe_unused]] const __impl::gradual_underflow fp{};
      return count ? mkbits::manip::scalbn(second, exponent * 2) : ieee::qnan_v<F>();
    }

    [[nodiscard]] constexpr F
    variance(bool sample = false) const noexcept
    {
      [[maybe_unused]] const __impl::gradual_underflow fp{};
      if ( count <= usize(sample) ) return ieee::qnan_v<F>();
      return mkbits::manip::scalbn(second / F(count - usize(sample)), exponent * 2);
    }

    [[nodiscard]] constexpr F
    standard_deviation(bool sample = false) const noexcept
    {
      [[maybe_unused]] const __impl::gradual_underflow fp{};
      if ( count <= usize(sample) ) return ieee::qnan_v<F>();
      return mkbits::manip::scalbn(mkbits::sqrt_ns::sqrt(second / F(count - usize(sample))), exponent);
    }

    [[nodiscard]] constexpr F
    skewness(bool sample = true) const noexcept
    {
      [[maybe_unused]] const __impl::gradual_underflow fp{};
      if ( count < (sample ? 3u : 2u) || second == 0 ) return ieee::qnan_v<F>();
      const F n = F(count);
      const F population = (third / second) / mkbits::sqrt_ns::sqrt(second / n);
      return sample ? population * mkbits::sqrt_ns::sqrt(n * (n - 1)) / (n - 2) : population;
    }

    // Bias-corrected sample excess kurtosis, zero for a normal population in expectation.
    [[nodiscard]] constexpr F
    excess_kurtosis() const noexcept
    {
      [[maybe_unused]] const __impl::gradual_underflow fp{};
      if ( count < 4 || second == 0 ) return ieee::qnan_v<F>();
      const F n = F(count);
      const F ratio = (fourth / second) / (second / n);
      return (n - 1) * ((n + 1) * ratio - 3 * (n - 1)) / ((n - 2) * (n - 3));
    }
  };

  // The first observation provides an exact local origin for tightly clustered
  // data. With opposite signs, use zero to retain cancellation in the mean.
  template<ieee754_floating F> [[nodiscard]] constexpr sample_moments<F> central_moments(raw_slice<const F> values) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    if ( !values.ptr || !values.len ) return {};
    F largest = 0;
    bool mixed = false;
    for ( const F item : values ) {
      if ( !ieee::is_finite(item) ) return {};
      mixed |= ieee::sign_of(item) != ieee::sign_of(values[0]);
      const F magnitude = mkbits::manip::fabs(item);
      if ( magnitude > largest ) largest = magnitude;
    }
    if ( !largest ) return { values.len };
    const int exponent = mkbits::manip::ilogb(largest);
    const detail::sample_scale<F> scale(exponent);
    const F origin = mixed ? F(0) : scale(values[0]);
    detail::compensated_sum<F> sum;
    for ( const F item : values ) sum.add(scale(item) - origin);
    const F offset = sum.total() / F(values.len);
    detail::compensated_sum<F> absolute, second, third, fourth;
    for ( const F item : values ) {
      const F delta = (scale(item) - origin) - offset;
      const F square = delta * delta;
      absolute.add(mkbits::manip::fabs(delta));
      second.add(square);
      third.add(square * delta);
      fourth.add(square * square);
    }
    return { values.len, exponent, absolute.total(), second.total(), third.total(), fourth.total() };
  }

  template<__impl::binary_real F> [[nodiscard]] constexpr auto central_moments(const F *first, const F *last) noexcept
  {
    if ( !first || !last || last <= first ) return sample_moments<F>{};
    return central_moments<F>({ first, usize(last - first) });
  }

  template<__impl::real_sample C> [[nodiscard]] constexpr auto central_moments(const C &values) noexcept
  {
    return central_moments<typename C::value_type>({ values.cbegin(), values.size() });
  }

  struct rank_position {
    usize preceding = 0, matches = 0;

    [[nodiscard]] constexpr usize
    first() const noexcept
    {
      return matches ? preceding + 1 : 0;
    }

    [[nodiscard]] constexpr f64
    average() const noexcept
    {
      return matches ? f64(preceding) + (f64(matches) + 1.0) / 2.0 : ieee::qnan_v<f64>();
    }
  };

  template<ieee754_floating F>
  [[nodiscard]] constexpr rank_position rank(raw_slice<const F> values, F wanted, bool ascending = false) noexcept
  {
    [[maybe_unused]] const __impl::gradual_underflow fp{};
    rank_position result;
    if ( !values.ptr ) return result;
    for ( const F entry : values ) {
      result.preceding += ascending ? entry < wanted : entry > wanted;
      result.matches += entry == wanted;
    }
    return result;
  }

  template<__impl::binary_real F> [[nodiscard]] inline F trimmed_mean(F * first, F * last, f64 fraction) noexcept
  {
    if ( !first || !last || last <= first ) return ieee::qnan_v<F>();
    return trimmed_mean<F>({ first, usize(last - first) }, fraction);
  }

  template<__impl::writable_sample C> [[nodiscard]] inline auto trimmed_mean(C & values, f64 fraction) noexcept
  {
    return trimmed_mean<typename C::value_type>({ values.begin(), values.size() }, fraction);
  }

  template<__impl::binary_real F> [[nodiscard]] inline F mode(F * first, F * last) noexcept
  {
    return mode<F>({ first, first == last ? 0 : usize(last - first) });
  }

  template<__impl::writable_sample C> [[nodiscard]] inline auto mode(C & values) noexcept
  {
    return mode<typename C::value_type>({ values.begin(), values.size() });
  }

  template<__impl::binary_real F> [[nodiscard]] constexpr auto geometric_mean(const F *first, const F *last) noexcept
  {
    return geometric_mean<F>({ first, first == last ? 0 : usize(last - first) });
  }

  template<__impl::real_sample C> [[nodiscard]] constexpr auto geometric_mean(const C &values) noexcept
  {
    return geometric_mean<typename C::value_type>({ values.cbegin(), values.size() });
  }

  template<__impl::binary_real F> [[nodiscard]] constexpr auto harmonic_mean(const F *first, const F *last) noexcept
  {
    return harmonic_mean<F>({ first, first == last ? 0 : usize(last - first) });
  }

  template<__impl::real_sample C> [[nodiscard]] constexpr auto harmonic_mean(const C &values) noexcept
  {
    return harmonic_mean<typename C::value_type>({ values.cbegin(), values.size() });
  }

  template<__impl::binary_real F>
  [[nodiscard]] constexpr auto rank(const F *first, const F *last, micron::__type_identity_t<F> wanted, bool ascending = false) noexcept
  {
    return rank<F>({ first, first == last ? 0 : usize(last - first) }, wanted, ascending);
  }

  template<__impl::real_sample C>
  [[nodiscard]] constexpr auto rank(const C &values, typename C::value_type wanted, bool ascending = false) noexcept
  {
    return rank<typename C::value_type>({ values.cbegin(), values.size() }, wanted, ascending);
  }

  template<__impl::binary_real F> [[nodiscard]] constexpr auto moments(const F *x, const F *x_end, const F *y, const F *y_end) noexcept
  {
    return moments<F>({ x, x == x_end ? 0 : usize(x_end - x) }, { y, y == y_end ? 0 : usize(y_end - y) });
  }

  template<__impl::real_sample X, __impl::real_sample Y>
    requires micron::same_as<typename X::value_type, typename Y::value_type>
  [[nodiscard]] constexpr auto moments(const X &x, const Y &y) noexcept
  {
    return moments<typename X::value_type>({ x.cbegin(), x.size() }, { y.cbegin(), y.size() });
  }

}      // namespace micron::math::statistics

__micron_math_precise_end
