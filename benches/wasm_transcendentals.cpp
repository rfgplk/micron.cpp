//  copyright since 2026 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file
#include "../src/math/mk.hpp"

namespace mk = micron::math::mk;
namespace s = micron::simd;

template<typename F> alignas(16) static F input[1024];
template<typename F> alignas(16) static F second[1024];
template<typename F> alignas(16) static F output[1024];

template<typename V, typename Fn>
static void
run(Fn fn)
{
  using F = mk::elem_t<V>;
  for ( unsigned i = 0; i < 1024; i += mk::lanes_v<V> ) {
    V x;
    __builtin_memcpy(&x, input<F> + i, sizeof(V));
    V y = fn(x);
    __builtin_memcpy(output<F> + i, &y, sizeof(V));
  }
}

#define EXPORTED(NAME) extern "C" __attribute__((export_name(#NAME)))

EXPORTED(input32) float *input32() { return input<float>; }

EXPORTED(input64) double *input64() { return input<double>; }

EXPORTED(second32) float *second32() { return second<float>; }

EXPORTED(second64) double *second64() { return second<double>; }

EXPORTED(output32) float *output32() { return output<float>; }

EXPORTED(output64) double *output64() { return output<double>; }

#define PACKED(NAME)                                                                                                                       \
  EXPORTED(NAME##32) void NAME##32()                                                                                                       \
  {                                                                                                                                        \
    run<s::f128>([](auto x) { return mk::NAME(x); });                                                                                      \
  }                                                                                                                                        \
  EXPORTED(NAME##64) void NAME##64()                                                                                                       \
  {                                                                                                                                        \
    run<s::d128>([](auto x) { return mk::NAME(x); });                                                                                      \
  }
PACKED(sin)
PACKED(cos)
PACKED(tan)
PACKED(exp)
PACKED(exp2)
PACKED(exp10)
PACKED(expm1)
PACKED(log)
PACKED(log2)
PACKED(log10)
PACKED(log1p)
#undef PACKED

#define SCALAR(NAME, NS)                                                                                                                   \
  EXPORTED(NAME##32) void NAME##32()                                                                                                       \
  {                                                                                                                                        \
    for ( unsigned i = 0; i < 1024; ++i ) output<float>[i] = mk::NS::NAME(input<float>[i]);                                                \
  }                                                                                                                                        \
  EXPORTED(NAME##64) void NAME##64()                                                                                                       \
  {                                                                                                                                        \
    for ( unsigned i = 0; i < 1024; ++i ) output<double>[i] = mk::NS::NAME(input<double>[i]);                                              \
  }
SCALAR(asin, trig)
SCALAR(acos, trig)
SCALAR(atan, trig)
SCALAR(sinh, hyp)
SCALAR(cosh, hyp)
SCALAR(tanh, hyp)
SCALAR(asinh, hyp)
SCALAR(acosh, hyp)
SCALAR(atanh, hyp)
#undef SCALAR

#define BINARY(NAME, NS)                                                                                                                   \
  EXPORTED(NAME##32) void NAME##32()                                                                                                       \
  {                                                                                                                                        \
    for ( unsigned i = 0; i < 1024; ++i ) output<float>[i] = mk::NS::NAME(input<float>[i], second<float>[i]);                              \
  }                                                                                                                                        \
  EXPORTED(NAME##64) void NAME##64()                                                                                                       \
  {                                                                                                                                        \
    for ( unsigned i = 0; i < 1024; ++i ) output<double>[i] = mk::NS::NAME(input<double>[i], second<double>[i]);                           \
  }
BINARY(atan2, trig)
BINARY(pow, pow_ns)
#undef BINARY
#undef EXPORTED

int
main()
{
  return 1;
}
