//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../../src/math/finance.hpp"

#include "../snowball/snowball.hpp"

namespace
{
constexpr bool
near(f64 result, f64 expected, f64 tolerance = 2e-13)
{
  return micron::math::mk::manip::fabs(result - expected) <= tolerance * (1 + micron::math::mk::manip::fabs(expected));
}
}      // namespace

__micron_math_precise_begin int
main()
{
  using namespace micron::math;
  using namespace micron::math::finance;
  constexpr auto nan = ieee::qnan_v<f64>();
  constexpr auto infinity = ieee::inf_v<f64>(0);
  sb::test_case("annuity timing, signs, zero rate, small rates and overflow-safe discounting");
  static_assert(present_value(0, 4, -10, -3) == 43 && payment(0, 4, 43, -3) == -10);
  sb::require(near(present_value(1, 2, -20, -80), 35) && near(present_value(1, 2, -20, -80, true), 50));
  sb::require(near(future_value(1, 2, -20, -10), 100) && near(future_value(1, 2, -20, -10, true), 160));
  sb::require(near(payment(1, 2, -10, 100), -20) && near(payment(1, 2, -10, 160, true), -20));
  sb::require(near(future_value(1e-20, 2000, -4), 8000) && near(present_value(-1e-20, 2000, -4), 8000));
  sb::require(near(future_value(1e-10, 2, -1), 2.0000000001, 1e-15));
  sb::require(near(present_value(1, 2048, -20, 100), 20) && near(payment(1, 2048, 10, 100), -10));
  sb::require(near(payment(-.5, 2048, 100, -20), 10));
  sb::require(near(present_value(1, 60, 0, -0x1p60), 1));
  sb::require(near(future_value(-1, 3, 5, 10), -5) && future_value(-1, 3, 5, 10, true) == 0);
  sb::require(ieee::is_nan(payment(.25, 0, 3)) && ieee::is_nan(present_value(-1, 4, 1)));
  sb::require(ieee::is_nan(present_value(nan, 5, 1)) && ieee::is_nan(future_value(.1, infinity, 0)));
  sb::require(ieee::is_nan(future_value(-2, .5, 5)) && near(future_value(-2, 2, 5, -12), 12));
  sb::end_test_case();

  sb::test_case("fixed seed payment schedules agree with period-by-period balances");
  u32 state = 0xe7d2a901;
  for ( int i = 0; i < 768; ++i ) {
    state = state * 1664525u + 1013904223u;
    const auto rate = (int(state % 17) - 6) / 128.0;
    const auto count = int((state >> 7) % 40) + 1;
    const bool due = state & 0x80000000u;
    const auto amount = f64((state >> 12) % 1000) - 500;
    const auto deposit = f64((state >> 19) % 50) - 25;
    f64 balance = amount;
    for ( int j = 0; j < count; ++j ) {
      if ( due ) balance += deposit;
      balance *= 1 + rate;
      if ( !due ) balance += deposit;
    }
    sb::require(near(future_value(rate, count, deposit, amount, due), -balance, 5e-12));
    sb::require(near(present_value(rate, count, deposit, -balance, due), amount, 5e-12));
    sb::require(near(payment(rate, count, amount, -balance, due), deposit, 5e-12));
  }
  sb::end_test_case();

  sb::test_case("discounted flows start one period ahead and keep their original sequence");
  constexpr f64 cash[]{ -100, 50, 60, 0, 30 };
  sb::require(net_present_value(1, { cash, 5 }) == -29.0625);
  sb::require(net_present_value(0, { cash, 5 }) == 40 && net_present_value(.1, {}) == 0);
  sb::require(ieee::is_nan(net_present_value(-1, { cash, 5 })) && ieee::is_nan(net_present_value(.2, { nullptr, 3 })));
  constexpr f64 big[]{ 1.6e308, 1.6e308 };
  sb::require(near(net_present_value(1, { big, 2 }), 1.2e308));
  sb::end_test_case();

  sb::test_case("internal rate selection, negative roots, scaled cash flows and rejected nonconvergence");
  constexpr f64 positive[]{ -50, 0, 72 }, negative[]{ 0, -6, 1, 1, 0 }, multiple[]{ -100, 230, -132 }, none[]{ -10, 5, -10 };
  constexpr f64 scaled[]{ -5e306, 0, 7.2e306 }, tiny[]{ -5e-306, 0, 7.2e-306 }, bad[]{ 1, nan, -1 };
  sb::require(near(internal_rate_of_return({ positive, 3 }), .2) && near(internal_rate_of_return({ negative, 5 }), -.5));
  sb::require(near(internal_rate_of_return({ multiple, 3 }, .06), .1) && near(internal_rate_of_return({ multiple, 3 }, .3), .2));
  sb::require(near(internal_rate_of_return({ scaled, 3 }), .2) && near(internal_rate_of_return({ tiny, 3 }), .2));
  sb::require(ieee::is_nan(internal_rate_of_return({ none, 3 })) && ieee::is_nan(internal_rate_of_return({ positive + 1, 2 })));
  sb::require(ieee::is_nan(internal_rate_of_return({ bad, 3 })) && ieee::is_nan(internal_rate_of_return({ positive, 3 }, -1)));
  sb::require(ieee::is_nan(internal_rate_of_return({})) && ieee::is_nan(internal_rate_of_return({ nullptr, 1 })));
  for ( int i = -20; i < 65; ++i ) {
    const auto growth = 1 + i / 32.0;
    const f64 sequence[]{ -256, 0, 0, 0, 256 * growth * growth * growth * growth };
    const f64 result = internal_rate_of_return({ sequence, 5 });
    sb::require(near(result, growth - 1) && near(net_present_value(result, { sequence, 5 }), 0, 1e-10));
  }
  sb::end_test_case();
  sb::test_case("compound rate, term and balance preserve close values and large exponent differences");
  sb::require(effective_rate(.5, 1.99) == .5 && nominal_rate(.5, 1) == .5);
  sb::require(near(effective_rate(.5, 2.9), .5625) && near(nominal_rate(.5625, 2.5), .5));
  sb::require(effective_rate(0x1p-1074, 1024) == 0x1p-1074 && nominal_rate(0x1p-1074, 1024) == 0x1p-1074);
  for ( int n = 1; n <= 120; ++n ) {
    const f64 rate = n / 1024.;
    f64 balance = 1;
    for ( int i = 0; i < n; ++i ) balance *= 1 + rate;
    sb::require(near(effective_rate(n * rate, n), balance - 1));
    sb::require(near(nominal_rate(balance - 1, n), n * rate));
    sb::require(near(equivalent_rate(n, 1, balance), rate) && near(investment_duration(rate, 1, balance), n));
  }
  sb::require(near(equivalent_rate(2000, 0x1p-1000, 0x1p1000), 1));
  sb::require(near(investment_duration(1, 0x1p1000, 0x1p-1000), -2000));
  sb::require(near(periods(1, 0, 0x1p-1000, -0x1p1000), 2000));
  sb::require(near(investment_duration(0x1p-52, 0x1p1000, 0x1.0000000000001p1000), 1));
  sb::require(near(equivalent_rate(2, -16, -4), -.5) && equivalent_rate(2, 1, 0) == -1);
  sb::require(ieee::is_nan(equivalent_rate(0, 1, 2)) && ieee::is_nan(equivalent_rate(1, 0, 2)));
  sb::require(ieee::is_nan(equivalent_rate(2, 4, -1)) && ieee::is_nan(investment_duration(0, 1, 2)));
  sb::require(ieee::is_nan(effective_rate(-1, 1)) && ieee::is_nan(nominal_rate(.2, .99)));
  sb::require(ieee::is_nan(effective_rate(nan, 1)) && ieee::is_nan(nominal_rate(.2, infinity)));
  sb::end_test_case();
  sb::test_case("scheduled growth survives intermediate overflows, small changes and complete losses");
  constexpr f64 rates[]{ .5, 0, -.25, -2, -1, infinity };
  sb::require(scheduled_future_value(100, {}) == 100 && scheduled_future_value(80, { rates, 3 }) == 90);
  sb::require(scheduled_future_value(80, { rates, 4 }) == -90 && scheduled_future_value(80, { rates, 5 }) == 0);
  sb::require(ieee::is_nan(scheduled_future_value(80, { rates, 6 })) && ieee::is_nan(scheduled_future_value(80, { nullptr, 1 })));
  constexpr f64 overflow[]{ 3, -.75 }, underflow[]{ -.75, 3 };
  sb::require(scheduled_future_value(0x1p1023, { overflow, 2 }) == 0x1p1023);
  sb::require(scheduled_future_value(0x1p-1074, { underflow, 2 }) == 0x1p-1074);
  f64 small[256];
  for ( auto &rate : small ) rate = 0x1p-58;
  sb::require(scheduled_future_value(1, { small, 256 }) == 1 + 0x1p-50);
  sb::end_test_case();
  sb::test_case("term and payment portions agree with a period by period loan ledger");
  static_assert(periods(0, -25, 100) == 4 && principal_payment(0, 4, 4, 100) == -25);
  sb::require(near(periods(1e-20, -25, 100), 4));
  sb::require(near(periods(1, 0, 4, -1024), 8));
  sb::require(near(periods(.5, -12, 16, -6), 2));
  sb::require(ieee::is_nan(periods(-1, -3, 10)) && ieee::is_nan(periods(.5, -5, 10)));
  sb::require(ieee::is_nan(principal_payment(.5, 0, 3, 10)) && ieee::is_nan(interest_payment(.5, 4, 3, 10)));
  for ( bool due : { false, true } )
    for ( const f64 rate : { -.0625, 0., 1e-12, .03125, .125 } ) {
      const auto amount = payment(rate, 12, 1500, -120, due);
      sb::require(near(periods(rate, amount, 1500, -120, due), 12, 1e-11));
      f64 balance = 1500;
      for ( unsigned i = 1; i <= 12; ++i ) {
        const auto interest = due && i == 1 ? 0 : -rate * balance;
        const auto principal = amount - interest;
        sb::require(near(interest_payment(rate, i, 12, 1500, -120, due), interest, 1e-11));
        sb::require(near(principal_payment(rate, i, 12, 1500, -120, due), principal, 1e-11));
        balance += principal;
      }
      sb::require(near(balance * (due ? 1 + rate : 1), 120, 1e-11));
    }
  sb::require(near(interest_payment(1, 4096, 4096, 8), -4) && near(principal_payment(1, 4096, 4096, 8), -4));
  sb::require(near(interest_payment(1e-20, 2, 4, 400) * 1e20, -300));
  sb::require(near(principal_payment(.125, 1, 2, 200, -200), 0));
  sb::end_test_case();

  sb::test_case("equal principal interest, depreciation and distinct reinvestment and borrowing rates");
  static_assert(equal_principal_interest(.125, 0, 8, 800) == -100 && equal_principal_interest(.125, 7, 8, 800) == -12.5);
  static_assert(straight_line(120, 20, 4) == 25 && sum_of_years_digits(120, 20, 4, 1) == 40);
  sb::require(ieee::is_nan(straight_line(100, 0, 0)) && ieee::is_nan(sum_of_years_digits(100, 0, 5, 6)));
  sb::require(ieee::is_nan(equal_principal_interest(1, 1, 0, 1)) && ieee::is_nan(interest_payment(nan, 1, 1, 1)));
  const f64 flows[]{ -100, -25, 80, 320 }, positive_only[]{ 5, 3 }, zeros[]{ -10, 0, 40 }, nonfinite_flows[]{ -1, infinity };
  sb::require(near(modified_internal_rate_of_return({ flows, 4 }, .25, .0625), .5));
  sb::require(near(modified_internal_rate_of_return({ zeros, 3 }, .25, .5), 1));
  sb::require(ieee::is_nan(modified_internal_rate_of_return({ positive_only, 2 }, 0, 0)));
  sb::require(ieee::is_nan(modified_internal_rate_of_return({ nonfinite_flows, 2 }, 0, 0)));
  sb::require(ieee::is_nan(modified_internal_rate_of_return({ flows, 4 }, -1, 0)));
  sb::require(ieee::is_nan(modified_internal_rate_of_return({}, 0, 0)));
  f64 large[2001]{ -10, 20 };
  sb::require(near(modified_internal_rate_of_return({ large, 2001 }, 0, 1), 1));
  sb::end_test_case();
  return 1;
}

__micron_math_precise_end
