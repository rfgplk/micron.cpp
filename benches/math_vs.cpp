//  copyright since 2024 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file

#if defined(VS_PACKED) && defined(VS_EXTERNAL)
#include <micron/simd/types.hpp>
#elif defined(VS_PACKED)
#include <micron/math/mk.hpp>
#elif defined(VS_QUICK)
#include <micron/math/quick.hpp>
#elif !defined(VS_EXTERNAL)
#include <micron/math/sqrt.hpp>
#include <micron/math/trig.hpp>
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

namespace
{
constexpr int count = 1024;

struct inputs {
  double lo, hi;
};

template<typename F> struct samples {
  alignas(64) F x[count], y[count], out[count];
};

uint64_t
now()
{
  timespec ts;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
  return uint64_t(ts.tv_sec) * 1000000000 + ts.tv_nsec;
}

bool
control(const char *command)
{
  const char *ctl = getenv("VS_CTL"), *ack = getenv("VS_ACK");
  if ( !ctl || !ack ) return false;
  auto size = strlen(command);
  if ( write(atoi(ctl), command, size) != ssize_t(size) ) return false;
  char c;
  do {
    if ( read(atoi(ack), &c, 1) != 1 ) return false;
  } while ( c != '\n' );
  return true;
}

template<typename F, typename Function, typename Reference>
int
measure(inputs domain, int passes, int repeats, bool perf, Function fn, Reference ref)
{
  samples<F> data;
  uint64_t seed = 0x184b9e57c73a8d1bULL;
  auto uniform = [&] {
    seed = seed * 6364136223846793005ULL + 1;
    return double(seed >> 11) * 0x1p-53;
  };
  for ( int i = 0; i < count; ++i ) {
    data.x[i] = F(domain.lo + (domain.hi - domain.lo) * uniform());
    data.y[i] = F(8 * uniform() - 4);
  }

  auto run = [&](int n) {
    for ( int j = 0; j < n; ++j ) {
      if constexpr ( requires { fn(data.x, data.out, count); } )
        fn(data.x, data.out, count);
      else
        for ( int i = 0; i < count; ++i ) data.out[i] = fn(data.x[i], data.y[i]);
      // NOTE: materialize every pass without a loop carried sum dependency
      asm volatile("" : : "m"(data.out) : "memory");
    }
  };
  run(8);
  if ( perf && !control("enable\n") ) return 2;
  uint64_t times[101];
  for ( int i = 0; i < repeats; ++i ) {
    auto t = now();
    run(passes);
    times[i] = now() - t;
  }
  if ( perf && !control("disable\n") ) return 2;
  // NOTE: compare with the rounded long double reference outside the measured region
  uint64_t ulp = 0;
  double scaled = 0, sum = 0;
  for ( int i = 0; i < count; ++i ) {
    const F a = data.out[i], b = F(ref(data.x[i], data.y[i]));
    if ( !__builtin_isfinite(a) || !__builtin_isfinite(b) ) return 3;
    auto rank = [](F x) -> uint64_t {
      if constexpr ( sizeof(F) == 4 ) {
        auto bits = __builtin_bit_cast(uint32_t, x);
        return (bits >> 31) ? ~bits + 1u : bits | 0x80000000u;
      } else {
        auto bits = __builtin_bit_cast(uint64_t, x);
        return (bits >> 63) ? ~bits + 1 : bits | (uint64_t(1) << 63);
      }
    };
    auto u = rank(a), v = rank(b);
    auto diff = u >= v ? u - v : v - u;
    if ( diff > ulp ) ulp = diff;
    double mag = __builtin_fabs(double(b));
    double err = __builtin_fabs(double(a) - double(b)) / (mag > 1 ? mag : 1);
    if ( err > scaled ) scaled = err;
    sum += a;
  }
  printf("%d %llu %.17g %.17g", count, (unsigned long long)ulp, scaled, sum);
  for ( int i = 0; i < repeats; ++i ) printf(" %llu", (unsigned long long)times[i]);
  puts("");
  return 0;
}
}      // namespace

#if defined(VS_PACKED)
#define VS_STR_(x) #x
#define VS_STR(x) VS_STR_(x)
#if defined(VS_F64)
using element = double;
#if VS_PACKED == 2
using pack = micron::simd::d128;
#else
using pack = micron::simd::d256;
#endif
#define VS_KIND "d"
#define VS_SUFFIX ""
#else
using element = float;
#if VS_PACKED == 4
using pack = micron::simd::f128;
#else
using pack = micron::simd::f256;
#endif
#define VS_KIND "s"
#define VS_SUFFIX "f"
#endif
static_assert(sizeof(pack) == VS_PACKED * sizeof(element) && count % VS_PACKED == 0);

#if defined(VS_EXTERNAL)
#if defined(VS_AOCL)
#define VS_PREFIX "amd_vr" VS_KIND VS_STR(VS_PACKED) "_"
extern "C" pack v_powx(pack, element) asm(VS_PREFIX "powx" VS_SUFFIX);
#elif (defined(VS_F64) && VS_PACKED == 2) || (!defined(VS_F64) && VS_PACKED == 4)
#define VS_PREFIX "_ZGVbN" VS_STR(VS_PACKED) "v_"
#define VS_BINARY "_ZGVbN" VS_STR(VS_PACKED) "vv_"
#else
#define VS_PREFIX "_ZGVdN" VS_STR(VS_PACKED) "v_"
#define VS_BINARY "_ZGVdN" VS_STR(VS_PACKED) "vv_"
#endif
#if !defined(VS_AOCL)
extern "C" pack v_pow(pack, pack) asm(VS_BINARY "pow" VS_SUFFIX);
#endif
#define VECTOR(NAME) extern "C" pack v_##NAME(pack) asm(VS_PREFIX #NAME VS_SUFFIX)
VECTOR(sqrt);
VECTOR(cbrt);
VECTOR(log);
VECTOR(log2);
VECTOR(log10);
VECTOR(log1p);
#undef VECTOR
#define VS_VECTOR(NAME, X) v_##NAME(X)
#else
#define VS_VECTOR(NAME, X) micron::math::mk::NAME(X)
#endif

#elif defined(VS_EXTERNAL)
#if defined(VS_AOCL)
#define VS_PREFIX "amd_"
#elif defined(VS_FDLIBM)
#define VS_PREFIX "__ieee754_"
#else
#define VS_PREFIX ""
#endif
#define UNARY(NAME, NS)                                                                                                                    \
  extern "C" float vs_##NAME(float) asm(VS_PREFIX #NAME "f");                                                                              \
  extern "C" double vd_##NAME(double) asm(VS_PREFIX #NAME);
#define BINARY(NAME, NS)                                                                                                                   \
  extern "C" float vs_##NAME(float, float) asm(VS_PREFIX #NAME "f");                                                                       \
  extern "C" double vd_##NAME(double, double) asm(VS_PREFIX #NAME);
UNARY(sin, trig_ns)
UNARY(cos, trig_ns)
UNARY(tan, trig_ns)
UNARY(asin, trig_ns)
UNARY(acos, trig_ns)
UNARY(atan, trig_ns)
BINARY(atan2, trig_ns)
UNARY(sinh, hyp_ns)
UNARY(cosh, hyp_ns)
UNARY(tanh, hyp_ns)
UNARY(asinh, hyp_ns)
UNARY(acosh, hyp_ns)
UNARY(atanh, hyp_ns)
UNARY(exp, exp_ns)
UNARY(exp2, exp_ns)
UNARY(exp10, exp_ns)
UNARY(expm1, exp_ns)
UNARY(log, log_ns)
UNARY(log2, log_ns)
UNARY(log10, log_ns)
UNARY(log1p, log_ns)
BINARY(pow, pow_ns)
UNARY(sqrt, sqrt_ns)
#if defined(VS_FDLIBM)
extern "C" float vs_cbrt(float) asm("__cbrtf");
extern "C" double vd_cbrt(double) asm("__cbrt");
#else
UNARY(cbrt, sqrt_ns)
#endif
#if defined(VS_ROOTN)
UNARY(rsqrt, sqrt_ns)
extern "C" float vs_rootn(float, long long) asm("rootnf");
extern "C" double vd_rootn(double, long long) asm("rootn");
#endif
#undef UNARY
#undef BINARY
#define VS32(NAME, NS, ...) vs_##NAME(__VA_ARGS__)
#define VS64(NAME, NS, ...) vd_##NAME(__VA_ARGS__)
#elif defined(VS_QUICK)
#define VS32(NAME, NS, ...) micron::math::quick_##NAME(__VA_ARGS__)
#define VS64 VS32
#else
#define VS32(NAME, NS, ...) micron::math::mkbits::NS::NAME(__VA_ARGS__)
#define VS64 VS32
#endif

int
main(int argc, char **argv)
{
  if ( argc != 8 ) return 1;
  bool single = !strcmp(argv[2], "f32");
  inputs domain{ atof(argv[3]), atof(argv[4]) };
  int passes = atoi(argv[5]), repeats = atoi(argv[6]);
  bool perf = atoi(argv[7]);
  if ( passes < 1 || repeats < 1 || repeats > 101 ) return 1;
#if defined(VS_PACKED)
  if ( single != (sizeof(element) == 4) ) return 1;
  auto packed = [&](auto fn, auto ref) {
    auto batch = [fn](const element *in, element *out, int length) {
      for ( int i = 0; i < length; i += VS_PACKED ) {
        pack x;
        __builtin_memcpy(&x, in + i, sizeof(x));
        const pack y = fn(x);
        __builtin_memcpy(out + i, &y, sizeof(y));
      }
    };
    return measure<element>(domain, passes, repeats, perf, batch, ref);
  };
#define PACKED(NAME)                                                                                                                       \
  if ( !strcmp(argv[1], #NAME) )                                                                                                           \
  return packed([](pack x) { return VS_VECTOR(NAME, x); }, [](long double x, long double) { return __builtin_##NAME##l(x); })
#if !defined(VS_F64) && !defined(VS_EXTERNAL)
  PACKED(sin);
  PACKED(cos);
  PACKED(tan);
#endif
#if !defined(VS_EXTERNAL) || defined(VS_AOCL)
  PACKED(sqrt);
  if ( !strcmp(argv[1], "rsqrt") )
    return packed(
        [](pack x) {
#if defined(VS_EXTERNAL)
          return element(1) / v_sqrt(x);
#else
          return micron::math::mk::rsqrt(x);
#endif
        },
        [](long double x, long double) { return 1 / __builtin_sqrtl(x); });
#endif
  PACKED(log);
  PACKED(log2);
#if !defined(VS_AOCL) || !defined(VS_F64) || VS_PACKED == 2
  PACKED(log10);
#if !defined(VS_LEGACY)
  PACKED(cbrt);
#endif
#endif
#if !defined(VS_LEGACY) && (!defined(VS_AOCL) || (defined(VS_F64) && VS_PACKED == 2) || (!defined(VS_F64) && VS_PACKED == 4))
  PACKED(log1p);
#endif
#if !defined(VS_LEGACY)
  auto root = [&]<int N>() {
    return packed(
        [](pack x) {
#if defined(VS_AOCL)
          return v_powx(x, element(1) / N);
#elif defined(VS_EXTERNAL)
          return v_pow(x, pack{} + element(1) / N);
#else
          return micron::math::mk::nth_root(x, N);
#endif
        },
        [](long double x, long double) { return __builtin_powl(x, 1.L / N); });
  };
  if ( !strcmp(argv[1], "root4") ) return root.template operator()<4>();
  if ( !strcmp(argv[1], "root5") ) return root.template operator()<5>();
#endif
#undef PACKED
#else
#if defined(VS_QUICK)
#define BATCH(NAME)                                                                                                                        \
  if ( !strcmp(argv[1], "batch_" #NAME) ) {                                                                                                \
    auto ref = [](long double x, long double) { return __builtin_##NAME##l(x); };                                                          \
    auto fn = [](const auto *in, auto *out, unsigned n) { micron::math::quick_##NAME(in, out, n); };                                       \
    if ( single ) return measure<float>(domain, passes, repeats, perf, fn, ref);                                                           \
    return measure<double>(domain, passes, repeats, perf, fn, ref);                                                                        \
  }
  BATCH(sin)
  BATCH(cos)
  BATCH(tan)
  BATCH(asin)
  BATCH(acos)
  BATCH(atan)
  BATCH(exp)
  BATCH(exp2)
  BATCH(log)
  BATCH(log2)
  BATCH(sinh)
  BATCH(cosh)
  BATCH(tanh)
#undef BATCH
#endif
#define BENCH(NAME, NS, REF, ...)                                                                                                          \
  if ( !strcmp(argv[1], #NAME) ) {                                                                                                         \
    auto ref = [](long double x, [[maybe_unused]] long double y) { return REF; };                                                          \
    if ( single )                                                                                                                          \
      return measure<float>(                                                                                                               \
          domain, passes, repeats, perf, [](float x, [[maybe_unused]] float y) { return VS32(NAME, NS, __VA_ARGS__); }, ref);              \
    return measure<double>(                                                                                                                \
        domain, passes, repeats, perf, [](double x, [[maybe_unused]] double y) { return VS64(NAME, NS, __VA_ARGS__); }, ref);              \
  }
#define UNARY(NAME, NS) BENCH(NAME, NS, __builtin_##NAME##l(x), x)
  UNARY(sin, trig_ns)
  UNARY(cos, trig_ns)
  UNARY(tan, trig_ns)
  UNARY(asin, trig_ns)
  UNARY(acos, trig_ns)
  UNARY(atan, trig_ns)
  UNARY(sinh, hyp_ns)
  UNARY(cosh, hyp_ns)
  UNARY(tanh, hyp_ns)
  UNARY(exp, exp_ns)
  UNARY(exp2, exp_ns)
  UNARY(log, log_ns)
  UNARY(log2, log_ns)
#ifndef VS_QUICK
  BENCH(atan2, trig_ns, __builtin_atan2l(x, y), x, y)
  UNARY(asinh, hyp_ns)
  UNARY(acosh, hyp_ns)
  UNARY(atanh, hyp_ns)
  BENCH(exp10, exp_ns, __builtin_powl(10.0L, x), x)
  UNARY(expm1, exp_ns)
  UNARY(log10, log_ns)
  UNARY(log1p, log_ns)
  BENCH(pow, pow_ns, __builtin_powl(x, y), x, y)
  UNARY(sqrt, sqrt_ns)
  UNARY(cbrt, sqrt_ns)
#if defined(VS_EXTERNAL) && !defined(VS_ROOTN)
  if ( !strcmp(argv[1], "rsqrt") ) {
    auto ref = [](long double x, long double) { return 1 / __builtin_sqrtl(x); };
    if ( single ) return measure<float>(domain, passes, repeats, perf, [](float x, float) { return 1.f / vs_sqrt(x); }, ref);
    return measure<double>(domain, passes, repeats, perf, [](double x, double) { return 1. / vd_sqrt(x); }, ref);
  }
#else
  BENCH(rsqrt, sqrt_ns, 1 / __builtin_sqrtl(x), x)
#endif
  auto root = [&](auto degree) {
    auto ref = [=](long double x, long double y) { return __builtin_powl(x, 1.L / degree(y)); };
    auto fn = [=](auto x, auto y) {
      const int n = degree(y);
#if defined(VS_ROOTN)
      if constexpr ( sizeof(x) == 4 )
        return vs_rootn(x, n);
      else
        return vd_rootn(x, n);
#elif defined(VS_EXTERNAL) || defined(VS_LEGACY)
      if constexpr ( sizeof(x) == 4 )
        return VS32(pow, pow_ns, x, 1.0f / n);
      else
        return VS64(pow, pow_ns, x, 1.0 / n);
#else
      return micron::math::nth_root(x, n);
#endif
    };
    if ( single ) return measure<float>(domain, passes, repeats, perf, fn, ref);
    return measure<double>(domain, passes, repeats, perf, fn, ref);
  };
  if ( !strcmp(argv[1], "root4") ) return root([](auto) { return 4; });
  if ( !strcmp(argv[1], "root5") ) return root([](auto) { return 5; });
  if ( !strcmp(argv[1], "root_variable") ) return root([](auto y) { return 5 + int((y + 4) * 4); });
#endif
#undef UNARY
#undef BENCH
#endif
  return 1;
}
