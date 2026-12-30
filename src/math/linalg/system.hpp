//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "decomp.hpp"

__micron_math_precise_begin namespace micron::math::linalg::decomp
{

  enum class solve_method : u8 { partial_lu, full_lu, column_qr, full_qr, minimum_norm };
  enum class solve_status : u8 { ok, bad_shape, singular, nonfinite, cancelled };

  template<ieee754_floating F> struct linear_solution {
    dynmat<F> x{};
    usize rank = 0;
    solve_status status = solve_status::ok;
  };

  namespace detail
  {
  struct __never_cancel {
    constexpr bool operator()() const noexcept { return false; }
  };

  // NOTE: reuse an exact power of two unless the shift needs multiple multiplies
  template<ieee754_floating F> struct __scale {
    int shift;
    F factor;

    explicit __scale(int value) noexcept : shift(value), factor(0)
    {
      constexpr int bias = ieee::traits<F>::exp_bias;
      if ( value >= 1 - bias && value <= bias ) factor = mkbits::manip::scalbn(F(1), value);
    }

    F operator()(F x) const noexcept
    {
      if ( factor ) return x * factor;
      return mkbits::manip::scalbn(x, shift);
    }
  };

  // Apply a single stored reflector without constructing a temporary matrix.
  template<ieee754_floating F>
  inline void
  reflect_column(const householder_sequence_dyn<F> &q, usize k, F *column) noexcept
  {
    const auto beta = q.betas.data()[k];
    if ( !beta ) return;
    F dot = 0;
    for ( usize i = k; i < q.R; ++i ) dot = math::fma<F>(q.V.at(i, k), column[i], dot);
    const F factor = beta * dot;
    for ( usize i = k; i < q.R; ++i ) column[i] = math::fma<F>(-factor, q.V.at(i, k), column[i]);
  }

  template<ieee754_floating F>
  inline void
  back_substitute(const dynmat<F> &upper, usize rank, F *column) noexcept
  {
    for ( usize i = rank; i-- > 0; ) {
      F s = column[i];
      for ( usize k = i + 1; k < rank; ++k ) s = math::fma<F>(-upper.at(i, k), column[k], s);
      column[i] = s / upper.at(i, i);
    }
  }
  }      // namespace detail

  // Factor A once for all columns of B. Inputs are never changed. The caller
  // can transfer the coefficient buffer by moving it into the function.
  // A zero-column B requests only the rank of the chosen factorization.
  template<ieee754_floating F, typename Cancel>
  [[nodiscard]] inline linear_solution<F> solve(dynmat<F> a, const dynmat<F> &b, solve_method method, Cancel &&cancel) noexcept
  {
    [[maybe_unused]] const math::__impl::gradual_underflow fp{};
    using mkbits::manip::ilogb;
    using mkbits::manip::scalbn;
    const usize m = a.rows, n = a.cols;
    if ( !m || !n || b.rows != m || (method <= solve_method::full_lu && m != n) || method > solve_method::minimum_norm
         || !detail::valid_storage(a) || !detail::valid_storage(b) || b.cols > (~usize{ 0 } / sizeof(F)) / n )
      return { .status = solve_status::bad_shape };
    if ( cancel() ) return { .status = solve_status::cancelled };

    // Normalize coefficients and each response separately. Rank decisions
    // are relative to the largest coefficient, independent of response units.
    F scale = 0;
    for ( usize i = 0; i < m; ++i )
      for ( usize j = 0; j < n; ++j ) {
        const F x = math::fabs(a.at(i, j));
        if ( !ieee::is_finite(x) ) return { .status = solve_status::nonfinite };
        if ( x > scale ) scale = x;
      }
    const int exponent = scale ? ilogb(scale) : 0;
    if ( exponent ) {
      const detail::__scale<F> normalize(-exponent);
      for ( usize i = 0; i < m; ++i )
        for ( usize j = 0; j < n; ++j ) {
          F &entry = a.at(i, j);
          const F scaled = normalize(entry);
          if ( !scaled && entry && method <= solve_method::full_lu ) return { .status = solve_status::nonfinite };
          entry = scaled;
        }
    }
    const F tolerance = scalbn(scalbn(scale, -exponent) * F(m > n ? m : n), -ieee::traits<F>::mant_bits);
    const auto prepare = [&](F *rhs, usize stride, const usize *rows, usize j, int &power) {
      F peak = 0;
      for ( usize i = 0; i < m; ++i ) {
        const F x = math::fabs(b.at(i, j));
        if ( !ieee::is_finite(x) ) return false;
        if ( x > peak ) peak = x;
      }
      power = peak ? ilogb(peak) : 0;
      const detail::__scale<F> normalize(-power);
      for ( usize i = 0; i < m; ++i ) {
        const F entry = b.at(rows ? rows[i] : i, j);
        const F scaled = normalize(entry);
        if ( !scaled && entry ) return false;
        rhs[i * stride] = scaled;
      }
      return true;
    };
    const auto finish = [&](dynmat<F> &result, const F *rhs, usize stride, const usize *cols, usize j, int power) {
      const detail::__scale<F> restore(power - exponent);
      for ( usize i = 0; i < n; ++i ) {
        const F value = restore(rhs[i * stride]);
        if ( !ieee::is_finite(value) ) return false;
        result.at(cols ? cols[i] : i, j) = value;
      }
      return true;
    };
    const auto apply = [&](usize rank, const usize *rows, const usize *cols, const auto &column) -> linear_solution<F> {
      if ( cancel() ) return { .status = solve_status::cancelled };
      if ( !b.cols ) return { .rank = rank };
      dynmat<F> result(n, b.cols);
      dynvec<F> workspace(m > n ? m : n);
      F *const rhs = workspace.data();
      for ( usize j = 0; j < b.cols; ++j ) {
        if ( cancel() ) return { .status = solve_status::cancelled };
        int power;
        if ( !prepare(rhs, 1, rows, j, power) ) return { .status = solve_status::nonfinite };
        column(rhs);
        if ( !finish(result, rhs, 1, cols, j, power) ) return { .status = solve_status::nonfinite };
      }
      return { micron::move(result), rank };
    };
    const auto lu = [&](const dynmat<F> &factors, const usize *rows, const usize *cols) -> linear_solution<F> {
      // NOTE: preserve cancellation between columns and use the result as workspace when rows need no final permutation
      if constexpr ( micron::is_same_v<Cancel, detail::__never_cancel> ) {
        if ( !cols && b.cols > 1 ) {
          dynmat<F> result(n, b.cols);
          dynvec<int> powers(b.cols);
          for ( usize j = 0; j < b.cols; ++j )
            if ( !prepare(result.data() + j, b.cols, rows, j, powers[j]) ) return { .status = solve_status::nonfinite };
          detail::__solve_rows<false>(factors.data(), factors.ld, result.data(), n, b.cols);
          for ( usize j = 0; j < b.cols; ++j )
            if ( !finish(result, result.data() + j, b.cols, nullptr, j, powers[j]) ) return { .status = solve_status::nonfinite };
          return { micron::move(result), n };
        }
      }
      return apply(n, rows, cols, [&](F *rhs) {
        for ( usize i = 0; i < n; ++i ) {
          F sum = rhs[i];
          for ( usize k = 0; k < i; ++k ) sum = math::fma<F>(-factors.at(i, k), rhs[k], sum);
          rhs[i] = sum;
        }
        detail::back_substitute(factors, n, rhs);
      });
    };
    if ( method == solve_method::partial_lu ) {
      const auto factors = lu_pivot(a);
      if ( factors.singular ) return { .status = solve_status::singular };
      return lu(factors.LU, factors.perm.data(), nullptr);
    }
    if ( method == solve_method::full_lu ) {
      const auto factors = lu_pivot_full(a);
      if ( factors.singular ) return { .rank = factors.rank, .status = solve_status::singular };
      return lu(factors.LU, factors.perm_row.data(), factors.perm_col.data());
    }
    const auto qr = [&](const auto &factors, const usize *cols, const usize *swaps) {
      return apply(factors.rank, nullptr, cols, [&](F *rhs) {
        for ( usize k = 0; k < factors.rank; ++k ) {
          if ( swaps && swaps[k] != k ) {
            const auto old = rhs[k];
            rhs[k] = rhs[swaps[k]];
            rhs[swaps[k]] = old;
          }
          detail::reflect_column(factors.Q, k, rhs);
        }
        for ( usize i = factors.rank; i < n; ++i ) rhs[i] = 0;
        detail::back_substitute(factors.R, factors.rank, rhs);
      });
    };
    if ( method == solve_method::full_qr ) {
      const auto factors = qr_householder_fullpiv(a, tolerance);
      return qr(factors, factors.perm_col.data(), factors.row_transp.data());
    }
    if ( method == solve_method::column_qr || !b.cols ) {
      const auto factors = qr_householder_colpiv(a, tolerance * tolerance);
      return qr(factors, factors.perm.data(), nullptr);
    }
    const auto factors = cod(a, tolerance * tolerance);
    return apply(factors.rank, nullptr, factors.perm_col.data(), [&](F *rhs) {
      for ( usize k = 0; k < factors.rank; ++k ) detail::reflect_column(factors.Q, k, rhs);
      for ( usize i = 0; i < factors.rank; ++i ) {
        F s = rhs[i];
        for ( usize k = 0; k < i; ++k ) s = math::fma<F>(-factors.T_lower.at(i, k), rhs[k], s);
        rhs[i] = s / factors.T_lower.at(i, i);
      }
      for ( usize i = factors.rank; i < n; ++i ) rhs[i] = 0;
      for ( usize k = factors.rank; k-- > 0; ) detail::reflect_column(factors.Z, k, rhs);
    });
  }

  template<ieee754_floating F> [[nodiscard]] inline linear_solution<F> solve(dynmat<F> a, const dynmat<F> &b, solve_method method) noexcept
  {
    return solve(micron::move(a), b, method, detail::__never_cancel{});
  }

}      // namespace micron::math::linalg::decomp

__micron_math_precise_end
