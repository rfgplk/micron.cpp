//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// doesn't use __builtins anymore; reroutes through to the math kernel qualified namespaces (mkbits::)

// NOTE: logs have been moved to log.hpp

#include "../types.hpp"
#include "bits/exp.hpp"
#include "bits/hyp.hpp"
#include "bits/log.hpp"
#include "bits/manip.hpp"
#include "bits/pow.hpp"
#include "bits/rem.hpp"
#include "bits/round.hpp"
#include "bits/special.hpp"
#include "bits/sqrt.hpp"
#include "bits/trig.hpp"

namespace micron
{
namespace math
{

#if defined(__micron_no_long_double)
#define __micron_trig_long_double(SIGNATURE, EXPR)
#else
#define __micron_trig_long_double(SIGNATURE, EXPR) constexpr long double SIGNATURE noexcept { return static_cast<long double>(EXPR); }
#endif

#define __micron_trig_unary_fn(NAME, KERNEL_NS, KERNEL_FN)                                                                                 \
  constexpr float NAME(float x) noexcept { return float(mkbits::KERNEL_NS::KERNEL_FN<f32>(f32(x))); }                                      \
  constexpr double NAME(double x) noexcept { return double(mkbits::KERNEL_NS::KERNEL_FN<f64>(f64(x))); }                                   \
  __micron_trig_long_double(NAME(long double x), mkbits::KERNEL_NS::KERNEL_FN<f64>(f64(x)))

#define __micron_trig_binary_fn(NAME, KERNEL_NS, KERNEL_FN)                                                                                \
  constexpr float NAME(float x, float y) noexcept { return float(mkbits::KERNEL_NS::KERNEL_FN<f32>(f32(x), f32(y))); }                     \
  constexpr double NAME(double x, double y) noexcept { return double(mkbits::KERNEL_NS::KERNEL_FN<f64>(f64(x), f64(y))); }                 \
  __micron_trig_long_double(NAME(long double x, long double y), mkbits::KERNEL_NS::KERNEL_FN<f64>(f64(x), f64(y)))

__micron_trig_unary_fn(sin, trig_ns, sin);
__micron_trig_unary_fn(cos, trig_ns, cos);
__micron_trig_unary_fn(tan, trig_ns, tan);
__micron_trig_unary_fn(asin, trig_ns, asin);
__micron_trig_unary_fn(acos, trig_ns, acos);
__micron_trig_unary_fn(atan, trig_ns, atan);
__micron_trig_binary_fn(atan2, trig_ns, atan2);
__micron_trig_unary_fn(sinh, hyp_ns, sinh);
__micron_trig_unary_fn(cosh, hyp_ns, cosh);
__micron_trig_unary_fn(tanh, hyp_ns, tanh);
__micron_trig_unary_fn(exp, exp_ns, exp);
#if defined(__micron_arch_wasm_any)
constexpr float
sqrt(float x) noexcept
{
  return mkbits::sqrt_ns::sqrt(x);
}

constexpr double
sqrt(double x) noexcept
{
  return mkbits::sqrt_ns::sqrt(x);
}

__micron_trig_long_double(sqrt(long double x), mkbits::sqrt_ns::sqrt(x))
#else
__micron_trig_unary_fn(sqrt, sqrt_ns, sqrt);
#endif
__micron_trig_binary_fn(pow, pow_ns, pow);
__micron_trig_unary_fn(floor, round_ns, floor);
__micron_trig_unary_fn(ceil, round_ns, ceil);
__micron_trig_unary_fn(fabs, manip, fabs);
__micron_trig_binary_fn(fmod, rem, fmod);
__micron_trig_unary_fn(erf, special_ns, erf);
__micron_trig_unary_fn(erfc, special_ns, erfc);
__micron_trig_unary_fn(tgamma, special_ns, tgamma);
__micron_trig_unary_fn(exp2, exp_ns, exp2);
__micron_trig_unary_fn(fcos, trig_ns, cos);
__micron_trig_unary_fn(ftan, trig_ns, tan);
__micron_trig_unary_fn(fasin, trig_ns, asin);
__micron_trig_unary_fn(facos, trig_ns, acos);
__micron_trig_unary_fn(fatan, trig_ns, atan);
__micron_trig_binary_fn(fatan2, trig_ns, atan2);

#undef __micron_trig_long_double
#undef __micron_trig_unary_fn
#undef __micron_trig_binary_fn

inline float
frexp(float x, int *exponent) noexcept
{
  return float(mkbits::manip::frexp<f32>(f32(x), exponent));
}

inline double
frexp(double x, int *exponent) noexcept
{
  return double(mkbits::manip::frexp<f64>(f64(x), exponent));
}

#if !defined(__micron_no_long_double)
inline long double
frexp(long double x, int *exponent) noexcept
{
  return static_cast<long double>(mkbits::manip::frexp<f64>(f64(x), exponent));
}
#endif

constexpr float
ldexp(float x, int n) noexcept
{
  return float(mkbits::manip::ldexp<f32>(f32(x), n));
}

constexpr double
ldexp(double x, int n) noexcept
{
  return double(mkbits::manip::ldexp<f64>(f64(x), n));
}

#if !defined(__micron_no_long_double)
constexpr long double
ldexp(long double x, int n) noexcept
{
  return static_cast<long double>(mkbits::manip::ldexp<f64>(f64(x), n));
}
#endif

inline float
modf(float x, float *iptr) noexcept
{
  float i = float(mkbits::round_ns::trunc<f32>(f32(x)));
  *iptr = i;
  return x == i ? float(mkbits::manip::copysign<f32>(0, x)) : x - i;
}

inline double
modf(double x, double *iptr) noexcept
{
  double i = double(mkbits::round_ns::trunc<f64>(f64(x)));
  *iptr = i;
  return x == i ? double(mkbits::manip::copysign<f64>(0, x)) : x - i;
}

#if !defined(__micron_no_long_double)
inline long double
modf(long double x, long double *iptr) noexcept
{
  long double i = static_cast<long double>(mkbits::round_ns::trunc<f64>(f64(x)));
  *iptr = i;
  return x - i;
}
#endif

#if defined(__micron_stdfloat16) && defined(_GLIBCXX_FLOAT_IS_IEEE_BINARY32)
constexpr _Float16
sin(_Float16 x) noexcept
{
  return _Float16(mkbits::trig_ns::sin<f32>(f32(x)));
}

constexpr _Float16
cos(_Float16 x) noexcept
{
  return _Float16(mkbits::trig_ns::cos<f32>(f32(x)));
}

constexpr _Float16
tan(_Float16 x) noexcept
{
  return _Float16(mkbits::trig_ns::tan<f32>(f32(x)));
}

constexpr _Float16
asin(_Float16 x) noexcept
{
  return _Float16(mkbits::trig_ns::asin<f32>(f32(x)));
}

constexpr _Float16
acos(_Float16 x) noexcept
{
  return _Float16(mkbits::trig_ns::acos<f32>(f32(x)));
}

constexpr _Float16
atan(_Float16 x) noexcept
{
  return _Float16(mkbits::trig_ns::atan<f32>(f32(x)));
}

constexpr _Float16
atan2(_Float16 y, _Float16 x) noexcept
{
  return _Float16(mkbits::trig_ns::atan2<f32>(f32(y), f32(x)));
}

constexpr _Float16
sinh(_Float16 x) noexcept
{
  return _Float16(mkbits::hyp_ns::sinh<f32>(f32(x)));
}

constexpr _Float16
cosh(_Float16 x) noexcept
{
  return _Float16(mkbits::hyp_ns::cosh<f32>(f32(x)));
}

constexpr _Float16
tanh(_Float16 x) noexcept
{
  return _Float16(mkbits::hyp_ns::tanh<f32>(f32(x)));
}

constexpr _Float16
asinh(_Float16 x) noexcept
{
  return _Float16(mkbits::hyp_ns::asinh<f32>(f32(x)));
}

constexpr _Float16
acosh(_Float16 x) noexcept
{
  return _Float16(mkbits::hyp_ns::acosh<f32>(f32(x)));
}

constexpr _Float16
atanh(_Float16 x) noexcept
{
  return _Float16(mkbits::hyp_ns::atanh<f32>(f32(x)));
}

constexpr _Float16
exp(_Float16 x) noexcept
{
  return _Float16(mkbits::exp_ns::exp<f32>(f32(x)));
}

constexpr _Float16
sqrt(_Float16 x) noexcept
{
  return _Float16(mkbits::sqrt_ns::sqrt<f32>(f32(x)));
}

constexpr _Float16
pow(_Float16 x, _Float16 y) noexcept
{
  return _Float16(mkbits::pow_ns::pow<f32>(f32(x), f32(y)));
}

constexpr _Float16
floor(_Float16 x) noexcept
{
  return _Float16(mkbits::round_ns::floor<f32>(f32(x)));
}

constexpr _Float16
ceil(_Float16 x) noexcept
{
  return _Float16(mkbits::round_ns::ceil<f32>(f32(x)));
}

constexpr _Float16
fabs(_Float16 x) noexcept
{
  return _Float16(mkbits::manip::fabs<f32>(f32(x)));
}

constexpr _Float16
fmod(_Float16 x, _Float16 y) noexcept
{
  return _Float16(mkbits::rem::fmod<f32>(f32(x), f32(y)));
}

inline _Float16
frexp(_Float16 x, int *ex) noexcept
{
  return _Float16(mkbits::manip::frexp<f32>(f32(x), ex));
}

constexpr _Float16
ldexp(_Float16 x, int n) noexcept
{
  return _Float16(mkbits::manip::ldexp<f32>(f32(x), n));
}

inline _Float16
modf(_Float16 x, _Float16 *iptr) noexcept
{
  f32 i = f32(mkbits::round_ns::trunc<f32>(f32(x)));
  *iptr = _Float16(i);
  return _Float16(f32(x) - i);
}
#endif

#if defined(__micron_stdfloat128) && defined(_GLIBCXX_HAVE_FLOAT128_MATH)
constexpr _Float128
sin(_Float128 x) noexcept
{
  return _Float128(mkbits::trig_ns::sin<f64>(f64(x)));
}

constexpr _Float128
cos(_Float128 x) noexcept
{
  return _Float128(mkbits::trig_ns::cos<f64>(f64(x)));
}

constexpr _Float128
tan(_Float128 x) noexcept
{
  return _Float128(mkbits::trig_ns::tan<f64>(f64(x)));
}

constexpr _Float128
asin(_Float128 x) noexcept
{
  return _Float128(mkbits::trig_ns::asin<f64>(f64(x)));
}

constexpr _Float128
acos(_Float128 x) noexcept
{
  return _Float128(mkbits::trig_ns::acos<f64>(f64(x)));
}

constexpr _Float128
atan(_Float128 x) noexcept
{
  return _Float128(mkbits::trig_ns::atan<f64>(f64(x)));
}

constexpr _Float128
atan2(_Float128 y, _Float128 x) noexcept
{
  return _Float128(mkbits::trig_ns::atan2<f64>(f64(y), f64(x)));
}

constexpr _Float128
sinh(_Float128 x) noexcept
{
  return _Float128(mkbits::hyp_ns::sinh<f64>(f64(x)));
}

constexpr _Float128
cosh(_Float128 x) noexcept
{
  return _Float128(mkbits::hyp_ns::cosh<f64>(f64(x)));
}

constexpr _Float128
tanh(_Float128 x) noexcept
{
  return _Float128(mkbits::hyp_ns::tanh<f64>(f64(x)));
}

constexpr _Float128
exp(_Float128 x) noexcept
{
  return _Float128(mkbits::exp_ns::exp<f64>(f64(x)));
}

constexpr _Float128
sqrt(_Float128 x) noexcept
{
  return _Float128(mkbits::sqrt_ns::sqrt<f64>(f64(x)));
}

constexpr _Float128
pow(_Float128 x, _Float128 y) noexcept
{
  return _Float128(mkbits::pow_ns::pow<f64>(f64(x), f64(y)));
}

constexpr _Float128
floor(_Float128 x) noexcept
{
  return _Float128(mkbits::round_ns::floor<f64>(f64(x)));
}

constexpr _Float128
ceil(_Float128 x) noexcept
{
  return _Float128(mkbits::round_ns::ceil<f64>(f64(x)));
}

constexpr _Float128
fabs(_Float128 x) noexcept
{
  return _Float128(mkbits::manip::fabs<f64>(f64(x)));
}

constexpr _Float128
fmod(_Float128 x, _Float128 y) noexcept
{
  return _Float128(mkbits::rem::fmod<f64>(f64(x), f64(y)));
}

inline _Float128
frexp(_Float128 x, int *ex) noexcept
{
  return _Float128(mkbits::manip::frexp<f64>(f64(x), ex));
}

constexpr _Float128
ldexp(_Float128 x, int n) noexcept
{
  return _Float128(mkbits::manip::ldexp<f64>(f64(x), n));
}

inline _Float128
modf(_Float128 x, _Float128 *iptr) noexcept
{
  f64 i = f64(mkbits::round_ns::trunc<f64>(f64(x)));
  *iptr = _Float128(i);
  return _Float128(f64(x) - i);
}
#endif

};      // namespace math
};      // namespace micron
