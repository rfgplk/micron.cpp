//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../slice.hpp"
#include "mk.hpp"

#include "__precision.hpp"

__micron_math_precise_begin namespace micron::math::finance
{

  namespace detail
  {

  // Growth and the accumulated value of one payment per period. Computing
  // expm1(n log1p(r)) directly retains the payment factor for rates near zero.
  struct accumulation {
    f64 growth, payments;
  };

  constexpr accumulation
  accumulate(f64 rate, f64 periods, bool beginning) noexcept
  {
    if ( !ieee::is_finite(rate) || !ieee::is_finite(periods) ) return { ieee::qnan_v<f64>(), ieee::qnan_v<f64>() };
    if ( !periods || !rate ) return { 1, periods };
    const f64 base = 1 + rate;
    f64 growth, increment;
    if ( base > 0 ) {
      const auto exponent = periods * mk::log_ns::log1p<f64>(rate);
      increment = mk::exp_ns::expm1<f64>(exponent);
      growth = exponent < -0.5 ? mk::exp_ns::exp<f64>(exponent) : 1 + increment;
    } else {
      growth = mk::pow_ns::pow<f64>(base, periods);
      increment = growth - 1;
    }
    return { growth, (increment / rate) * (beginning ? base : 1) };
  }

  constexpr f64
  combine(f64 balance, f64 growth, f64 payment, f64 factor) noexcept
  {
    if ( !ieee::is_finite(balance) || !ieee::is_finite(payment) || ieee::is_nan(growth) || ieee::is_nan(factor) )
      return ieee::qnan_v<f64>();
    return -(balance ? balance * growth : 0) - (payment ? payment * factor : 0);
  }

  }      // namespace detail

  constexpr f64 present_value(f64 rate, f64 periods, f64 payment, f64 future = 0, bool beginning = false) noexcept
  {
    if ( rate == -1 && periods > 0 ) return ieee::qnan_v<f64>();
    const auto factors = detail::accumulate(rate, -periods, beginning);
    return detail::combine(future, factors.growth, payment, -factors.payments);
  }

  constexpr f64 future_value(f64 rate, f64 periods, f64 payment, f64 present = 0, bool beginning = false) noexcept
  {
    const auto factors = detail::accumulate(rate, periods, beginning);
    return detail::combine(present, factors.growth, payment, factors.payments);
  }

  constexpr f64 payment(f64 rate, f64 periods, f64 present, f64 future = 0, bool beginning = false) noexcept
  {
    // Use the discounted form when compounding would overflow and vice versa.
    const bool discount = (rate > 0 && periods > 0) || (rate < 0 && rate > -1 && periods < 0);
    const auto factors = detail::accumulate(rate, discount ? -periods : periods, beginning);
    if ( !factors.payments ) return ieee::qnan_v<f64>();
    const f64 amount = discount ? detail::combine(future, factors.growth, present, 1) : detail::combine(present, factors.growth, future, 1);
    return amount / (discount ? -factors.payments : factors.payments);
  }

  namespace detail
  {
  // The difference retains close balances. Separate logs avoid overflow or
  // underflow in the ratio when balances span most of the binary64 range.
  constexpr f64
  log_growth(f64 present, f64 future) noexcept
  {
    const auto change = future - present;
    if ( mk::manip::fabs(change) <= .5 * present ) return mk::log_ns::log1p<f64>(change / present);
    return mk::log_ns::log<f64>(future) - mk::log_ns::log<f64>(present);
  }
  }      // namespace detail

  constexpr f64 effective_rate(f64 nominal, f64 frequency) noexcept
  {
    if ( !ieee::is_finite(nominal) || !ieee::is_finite(frequency) || nominal <= 0 || frequency < 1 ) return ieee::qnan_v<f64>();
    const auto count = mk::round_ns::trunc(frequency);
    if ( count == 1 || nominal < 0x1p-54 ) return nominal;
    const auto part = nominal / count;
    return mk::exp_ns::expm1<f64>(part < 0x1p-54 ? nominal : count * mk::log_ns::log1p<f64>(part));
  }

  constexpr f64 nominal_rate(f64 effective, f64 frequency) noexcept
  {
    if ( !ieee::is_finite(effective) || !ieee::is_finite(frequency) || effective <= 0 || frequency < 1 ) return ieee::qnan_v<f64>();
    const auto count = mk::round_ns::trunc(frequency);
    if ( count == 1 || effective < 0x1p-54 ) return effective;
    const auto growth = mk::log_ns::log1p<f64>(effective);
    const auto part = growth / count;
    return part < 0x1p-54 ? growth : count * mk::exp_ns::expm1<f64>(part);
  }

  constexpr f64 equivalent_rate(f64 periods, f64 present, f64 future) noexcept
  {
    if ( !ieee::is_finite(periods) || !ieee::is_finite(present) || !ieee::is_finite(future) || periods <= 0 || !present )
      return ieee::qnan_v<f64>();
    if ( !future ) return -1;
    if ( (present < 0) != (future < 0) ) return ieee::qnan_v<f64>();
    const auto growth = detail::log_growth(mk::manip::fabs(present), mk::manip::fabs(future));
    return mk::exp_ns::expm1<f64>(growth / periods);
  }

  constexpr f64 investment_duration(f64 rate, f64 present, f64 future) noexcept
  {
    if ( !ieee::is_finite(rate) || !ieee::is_finite(present) || !ieee::is_finite(future) || rate <= 0 || present <= 0 || future <= 0 )
      return ieee::qnan_v<f64>();
    return detail::log_growth(present, future) / mk::log_ns::log1p<f64>(rate);
  }

  constexpr f64 scheduled_future_value(f64 principal, raw_slice<const f64> rates) noexcept
  {
    if ( !ieee::is_finite(principal) || (rates.len && !rates.ptr) ) return ieee::qnan_v<f64>();
    // Normalize after each period. A later contraction can bring even an
    // overflowing intermediate balance back into range, and vice versa.
    int shift = 0;
    auto balance = mk::manip::frexp(principal, &shift);
    i64 exponent = shift;
    f64 residual = 0;
    for ( usize i = 0; i < rates.len; ++i ) {
      const auto rate = rates.ptr[i];
      if ( !ieee::is_finite(rate) ) return ieee::qnan_v<f64>();
      if ( !balance || !rate ) continue;
      int factor = 0;
      if ( rate > -.5 && rate < .5 ) {
        const auto change = balance * rate + residual * (1 + rate);
        const auto next = balance + change;
        residual = change - (next - balance);
        balance = next;
      } else {
        balance = (balance + residual) * mk::manip::frexp(1 + rate, &factor);
        residual = 0;
      }
      balance = mk::manip::frexp(balance, &shift);
      if ( residual ) residual = mk::manip::ldexp(residual, -shift);
      if ( __builtin_add_overflow(exponent, i64(factor + shift), &exponent) ) return ieee::qnan_v<f64>();
    }
    if ( !balance ) return balance;
    return mk::manip::ldexp(balance + residual, exponent < -1074 ? -1075 : exponent > 1024 ? 1025 : int(exponent));
  }

  constexpr f64 periods(f64 rate, f64 payment, f64 present, f64 future = 0, bool beginning = false) noexcept
  {
    constexpr auto invalid = ieee::qnan_v<f64>();
    if ( !ieee::is_finite(rate) || rate <= -1 || !ieee::is_finite(payment) || !ieee::is_finite(present) || !ieee::is_finite(future) )
      return invalid;
    const auto magnitude = [](f64 x) { return x < 0 ? -x : x; };
    const auto greater = [](f64 x, f64 y) { return x < y ? y : x; };
    const auto scale = greater(magnitude(payment), greater(magnitude(present), magnitude(future)));
    if ( !scale ) return invalid;
    if ( !rate ) {
      if ( !payment ) return invalid;
      const auto sum = present + future;
      return ieee::is_finite(sum) ? -sum / payment : -present / payment - future / payment;
    }
    if ( !payment ) {
      if ( !present || !future || (present < 0) == (future < 0) ) return invalid;
      return detail::log_growth(magnitude(present), magnitude(future)) / mk::log_ns::log1p<f64>(rate);
    }
    // Divide by the larger of 1 and the rate before forming either balance.
    // Near zero use the exact difference, avoiding cancellation in the log.
    const auto cash = payment / scale;
    const auto pv = present / scale, fv = future / scale;
    const auto factor = rate > 1 ? 1 : rate;
    const auto adjusted = rate > 1 ? cash / rate + (beginning ? cash : 0) : cash * (beginning ? 1 + rate : 1);
    const auto numerator = adjusted - factor * fv;
    const auto denominator = adjusted + factor * pv;
    if ( !numerator || !denominator || (numerator < 0) != (denominator < 0) ) return invalid;
    const auto delta = -((fv + pv) / denominator) * factor;
    const auto logarithm = magnitude(delta) < .5
                               ? mk::log_ns::log1p<f64>(delta)
                               : mk::log_ns::log<f64>(magnitude(numerator)) - mk::log_ns::log<f64>(magnitude(denominator));
    return logarithm / mk::log_ns::log1p<f64>(rate);
  }

  namespace detail
  {

  // Split a level payment without subtracting nearly equal amounts. For
  // positive rates use a discounted expression so long loans stay finite.
  constexpr f64
  payment_part(bool principal, f64 rate, f64 period, f64 count, f64 present, f64 future, bool beginning) noexcept
  {
    if ( !ieee::is_finite(rate) || rate <= -1 || !ieee::is_finite(period) || !ieee::is_finite(count) || period < 1 || period > count
         || !ieee::is_finite(present) || !ieee::is_finite(future) )
      return ieee::qnan_v<f64>();
    if ( !rate || (beginning && period == 1) ) return principal ? payment(rate, count, present, future, beginning) : 0;
    const auto log_rate = mk::log_ns::log1p<f64>(rate);
    const auto elapsed = (period - 1) * log_rate, remaining = (count - period + 1) * log_rate;
    const auto total = mk::exp_ns::expm1<f64>((rate > 0 ? -count : count) * log_rate);
    const auto growth = mk::exp_ns::exp<f64>(rate > 0 ? -remaining : elapsed);
    const auto timing = beginning ? 1 + rate : 1;
    if ( principal ) {
      const auto factor = ((rate > 0 ? rate : -rate) / total) * growth / timing;
      return present * factor + future * factor;
    }
    const auto left = rate > 0 ? mk::exp_ns::expm1<f64>(-remaining) : growth * mk::exp_ns::expm1<f64>(remaining);
    const auto right = rate > 0 ? growth * mk::exp_ns::expm1<f64>(-elapsed) : mk::exp_ns::expm1<f64>(elapsed);
    return -(rate / timing) * (present * (left / total) - future * (right / total));
  }

  }      // namespace detail

  constexpr f64 interest_payment(f64 rate, f64 period, f64 count, f64 present, f64 future = 0, bool beginning = false) noexcept
  {
    return detail::payment_part(false, rate, period, count, present, future, beginning);
  }

  constexpr f64 principal_payment(f64 rate, f64 period, f64 count, f64 present, f64 future = 0, bool beginning = false) noexcept
  {
    return detail::payment_part(true, rate, period, count, present, future, beginning);
  }

  constexpr f64 equal_principal_interest(f64 rate, f64 period, f64 count, f64 present) noexcept
  {
    if ( !ieee::is_finite(rate) || !ieee::is_finite(period) || !ieee::is_finite(count) || !ieee::is_finite(present) || !count )
      return ieee::qnan_v<f64>();
    return (-rate * ((count - period) / count)) * present;
  }

  constexpr f64 straight_line(f64 cost, f64 salvage, f64 life) noexcept
  {
    if ( !ieee::is_finite(cost) || !ieee::is_finite(salvage) || !ieee::is_finite(life) || !life ) return ieee::qnan_v<f64>();
    const auto base = cost - salvage;
    return ieee::is_finite(base) ? base / life : cost / life - salvage / life;
  }

  constexpr f64 sum_of_years_digits(f64 cost, f64 salvage, f64 life, f64 period) noexcept
  {
    if ( !ieee::is_finite(period) || period <= 0 || period > life ) return ieee::qnan_v<f64>();
    return straight_line(cost, salvage, life) * (2 * ((life - period + 1) / (life + 1)));
  }

  // Accumulate the two signs at opposite ends of the schedule. Scaled
  // logarithms also cover intermediate balances above the binary64 range.
  constexpr f64 modified_internal_rate_of_return(raw_slice<const f64> flows, f64 finance, f64 reinvest) noexcept
  {
    constexpr auto invalid = ieee::qnan_v<f64>();
    if ( !flows.ptr || flows.len < 2 || !ieee::is_finite(finance) || !ieee::is_finite(reinvest) || finance <= -1 || reinvest <= -1 )
      return invalid;
    const auto discount = -mk::log_ns::log1p<f64>(finance);
    const auto compound = mk::log_ns::log1p<f64>(reinvest);
    const auto periods = flows.len - 1;
    f64 maximum[2]{}, scaled[2]{};
    for ( usize i = 0; i < flows.len; ++i ) {
      const auto cash = flows.ptr[i];
      if ( !ieee::is_finite(cash) ) return invalid;
      if ( !cash ) continue;
      const bool positive = cash > 0;
      const auto term = mk::log_ns::log<f64>(positive ? cash : -cash) + (positive ? f64(periods - i) * compound : f64(i) * discount);
      auto &scale = maximum[positive];
      auto &sum = scaled[positive];
      if ( !sum || term > scale ) {
        sum = 1 + (sum ? sum * mk::exp_ns::exp<f64>(scale - term) : 0);
        scale = term;
      } else
        sum += mk::exp_ns::exp<f64>(term - scale);
    }
    if ( !scaled[0] || !scaled[1] ) return invalid;
    const auto log_ratio = (maximum[1] - maximum[0]) + mk::log_ns::log<f64>(scaled[1] / scaled[0]);
    return mk::exp_ns::expm1<f64>(log_ratio / f64(periods));
  }

  // Flows are in chronological order. The first is discounted by one period.
  constexpr f64 net_present_value(f64 rate, raw_slice<const f64> flows) noexcept
  {
    if ( !ieee::is_finite(rate) || rate == -1 || (flows.len && !flows.ptr) ) return ieee::qnan_v<f64>();
    const f64 base = 1 + rate;
    f64 value = 0;
    for ( usize i = flows.len; i; --i ) {
      const auto cash = flows.ptr[i - 1];
      if ( !ieee::is_finite(cash) ) return ieee::qnan_v<f64>();
      const auto sum = cash + value;
      value = ieee::is_finite(sum) ? sum / base : cash / base + value / base;
    }
    return value;
  }

  // Newton's method in the discount factor or its reciprocal. In either
  // direction the polynomial argument is in (0,1], keeping intermediate powers
  // bounded. Retain the sign bracket for conventional cash flows. A guess can
  // choose between multiple roots when there are several changes of sign.
  constexpr f64 internal_rate_of_return(raw_slice<const f64> flows, f64 guess = 0.1) noexcept
  {
    constexpr auto invalid = ieee::qnan_v<f64>();
    if ( !flows.ptr || flows.len < 2 || !ieee::is_finite(guess) || guess <= -1 ) return invalid;
    usize begin = 0, end = flows.len;
    while ( begin < end && !flows.ptr[begin] ) ++begin;
    while ( begin < end && !flows.ptr[end - 1] ) --end;
    if ( end - begin < 2 ) return invalid;
    f64 scale = 0;
    bool positive = false, negative = false;
    for ( usize i = begin; i < end; ++i ) {
      const f64 cash = flows.ptr[i];
      if ( !ieee::is_finite(cash) ) return invalid;
      const auto size = mk::manip::fabs(cash);
      if ( size > scale ) scale = size;
      positive |= cash > 0;
      negative |= cash < 0;
    }
    if ( !positive || !negative ) return invalid;
    if ( end - begin == 2 ) {
      const auto rate = -(flows.ptr[begin] + flows.ptr[end - 1]) / flows.ptr[begin];
      return rate > -1 ? rate : invalid;
    }
    const bool low_positive = flows.ptr[end - 1] > 0;
    const bool bracket = low_positive != (flows.ptr[begin] > 0);
    f64 lower = 0, upper = ieee::inf_v<f64>(0), growth = 1 + guess;
    for ( unsigned step = 0; step < 20; ++step ) {
      const bool reverse = growth >= 1;
      const auto x = reverse ? 1 / growth : growth;
      f64 amount = 0, derivative = 0, magnitude = 0;
      for ( usize j = 0; j < end - begin; ++j ) {
        const auto cash = flows.ptr[reverse ? end - 1 - j : begin + j] / scale;
        derivative = derivative * x + amount;
        amount = amount * x + cash;
        magnitude = magnitude * x + mk::manip::fabs(cash);
      }
      if ( !magnitude ) return invalid;
      if ( mk::manip::fabs(amount) <= 0x1p-48 * magnitude ) return growth - 1 > -1 ? growth - 1 : invalid;
      if ( bracket ) {
        if ( (amount > 0) == low_positive )
          lower = growth;
        else
          upper = growth;
      }
      const auto root = derivative ? x - amount / derivative : 0;
      auto next = reverse && root > 0 ? 1 / root : root;
      if ( !ieee::is_finite(next) || next <= lower || next >= upper ) {
        if ( !bracket ) return invalid;
        next = ieee::is_finite(upper) ? lower + (upper - lower) / 2 : 2 * lower;
      }
      if ( !(next > 0) || !ieee::is_finite(next) || next == growth ) return invalid;
      growth = next;
    }
    return invalid;
  }

}      // namespace micron::math::finance
__micron_math_precise_end
