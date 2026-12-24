//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
//
// duck build benches/simd_bench.cpp -k --start ./start -i . -i ./src --perf --fp --no-ssp --no-lto
// Use MICRON_SIMD_BENCH_STAT for an outer perf stat run without nested counters.
// MICRON_SIMD_BENCH_CLOCK uses thread CPU time when counters are absent (e.g. QEMU).
// MICRON_SIMD_BENCH_COMMON selects the same workload on the original headers.

#include "../external/bbench/bench.hpp"
#include "../src/io/console.hpp"
#include "../src/io/stdout.hpp"
#include "../src/linux/sys/time.hpp"
#include "../src/std.hpp"

#if defined(MICRON_SIMD_BENCH_COMMON)
#include "../src/simd/bitwise.hpp"
#include "../src/simd/memory.hpp"
#include "../src/simd/network.hpp"
#include "../src/simd/reduce.hpp"
#include "../src/simd/strings.hpp"
#else
#include "../src/simd.hpp"
#endif

namespace
{
namespace s = micron::simd;

constexpr usize N = 4096;
alignas(64) u8 src[N + 128], dst[N + 128], match[N + 128], key[128];
alignas(64) u32 values[N], levels[N];
#if !defined(MICRON_SIMD_BENCH_FOCUS)
alignas(64) u32 staging[N];
#endif
alignas(64) float floats[N];
volatile usize length = N;

template<typename T>
[[gnu::always_inline]] inline void
consume(T x)
{
  asm volatile("" : : "g"(x) : "memory");
}

template<typename V>
[[gnu::always_inline]] inline void
consume_register(V x)
{
#if defined(__micron_x86_sse2)
  asm volatile("" : : "x"(x) : "memory");
#else
  asm volatile("" : : "w"(x) : "memory");
#endif
}

[[gnu::noinline]] void
sample(const char *name, usize n, usize reps, void (*run)(usize))
{
  run(4);
#if defined(MICRON_SIMD_BENCH_STAT)
  (void)name;
  (void)n;
  run(reps * 5);
#elif defined(MICRON_SIMD_BENCH_CLOCK)
  reps = reps >= 65536 ? 4096 : reps / 4;
  u64 samples[5];
  auto now = []() {
    micron::timespec_t t{};
    micron::clock_gettime(micron::clock_thread_cputime_id, t);
    return static_cast<u64>(t.tv_sec) * 1000000000 + t.tv_nsec;
  };
  for ( int i = 0; i < 5; ++i ) {
    const auto start = now();
    run(reps);
    const auto elapsed = now() - start;
    int j = i;
    while ( j && samples[j - 1] > elapsed ) {
      samples[j] = samples[j - 1];
      --j;
    }
    samples[j] = elapsed;
  }
  micron::io::println(name, ",", n, ",", (1000 * samples[2] + reps / 2) / reps);
#else
  using counters = bbench::event_group<bbench::hardware_cycles, bbench::hardware_instructions, bbench::branches, bbench::branch_misses>;

  struct reading {
    u64 cycles, instructions, branches, misses;
  } samples[7];

  counters ev{ bbench::quiet{} };
  ev.open();
  for ( int i = 0; i < 7; ++i ) {
    ev.begin();
    run(reps);
    ev.end();
    const reading r
        = { static_cast<u64>(ev.get<bbench::hardware_cycles>().retrieve()),
            static_cast<u64>(ev.get<bbench::hardware_instructions>().retrieve()), static_cast<u64>(ev.get<bbench::branches>().retrieve()),
            static_cast<u64>(ev.get<bbench::branch_misses>().retrieve()) };
    int j = i;
    while ( j && samples[j - 1].cycles > r.cycles ) {
      samples[j] = samples[j - 1];
      --j;
    }
    samples[j] = r;
  }
  const auto &m = samples[3];
  auto per_thousand = [reps](u64 x) { return (1000 * x + reps / 2) / reps; };
  micron::io::println(name, ",", n, ",", per_thousand(m.cycles), ",", per_thousand(m.instructions), ",", per_thousand(m.branches), ",",
                      per_thousand(m.misses));
#endif
}

// Keep each loop in its own function. The memory barrier makes successive
// calls observe fresh input, including no-match scans on unchanged bytes.
#define MEASURE(NAME, SIZE, REPS, ...)                                                                                                     \
  sample(NAME, SIZE, REPS, [](usize reps) {                                                                                                \
    const usize n = length;                                                                                                                \
    for ( usize rep = 0; rep < reps; ++rep ) {                                                                                             \
      asm volatile("" ::: "memory");                                                                                                       \
      __VA_ARGS__;                                                                                                                         \
    }                                                                                                                                      \
    (void)n;                                                                                                                               \
  })
#define SCAN(NAME, ...) MEASURE(#NAME, N, 1024, consume(s::NAME(__VA_ARGS__)))
#define UPDATE(NAME, ...) MEASURE(#NAME, N, 1024, s::NAME(__VA_ARGS__))

#if defined(MICRON_SIMD_BENCH_FOCUS)
void
focus()
{
  // Exercise the long scan, the default heap ratio, and a scan needing every product bit.
  alignas(64) static u32 heap[32], wide[N];
  for ( usize i = 0; i < 32; ++i ) heap[i] = (1u << 24) >> i;
  for ( usize i = 0; i < N; ++i ) wide[i] = 0xffffffffu - i;
  SCAN(first_quake_violation, levels, n, 3, 2);
  MEASURE("quake.wide", N, 1024, consume(s::first_quake_violation(wide, n, 0xfffffff1u, 0xfffffff0u)));
  for ( usize i = 0; i < N; ++i ) wide[i] = 1000 + (i * 37) % 410;
  MEASURE("quake.irregular", N, 1024, consume(s::first_quake_violation(wide, n, 3, 2)));
  MEASURE("quake.heap", 32, 32768, consume(s::first_quake_violation(heap, 32, 3, 4)));
  MEASURE("quake.first", 32, 32768, consume(s::first_quake_violation(levels, 32, 3, 4)));

  UPDATE(to_lower_elem, dst, n);
  UPDATE(to_upper_elem, dst, n);
  for ( usize i = 0; i < N; ++i ) dst[i] = static_cast<u8>(i);
  // One repetition includes both passes. Each changes the ASCII letters.
  MEASURE("ascii.roundtrip", N, 1024, s::to_lower_elem(dst, n); s::to_upper_elem(dst, n));
  MEASURE("ascii.short", 31, 32768, s::to_lower_elem(dst + 65, 31); s::to_upper_elem(dst + 65, 31));

#if defined(__micron_x86_sse2)
  SCAN(memcmp256, src, match, n);
  SCAN(amemcmp256, src, match, n);
  match[N - 1] = 'A';
  MEASURE("memcmp256.equal", N, 1024, consume(s::memcmp256(src, match, n)));
  match[N - 1] = 'B';
  MEASURE("memcmp256.early", N, 32768, consume(s::memcmp256(src, dst, n)));
  MEASURE("memcmp256.unaligned", N - 3, 1024, consume(s::memcmp256(src + 1, match + 3, n - 3)));
  MEASURE("memcmp256.short", 63, 32768, consume(s::memcmp256(src + 1, match + 2, 63)));
  UPDATE(memset256, dst + 3, 29, n);
  UPDATE(amemset256, dst, 29, n);
  MEASURE("memset256.short", 63, 32768, s::memset256(dst + 3, 29, 63));
  MEASURE("memset256.tail", 257, 8192, s::memset256(dst + 3, 29, 257));
#endif
}
#else
void
sequences()
{
  SCAN(sse_strlen, reinterpret_cast<const char *>(src));
  SCAN(find_first_elem, src, n, u8(1));
  SCAN(find_first_ne_elem, src, n, u8('A'));
  SCAN(find_last_elem, src, n, u8(1));
  SCAN(count_elem, src, n, u8('A'));
  SCAN(find_first_of_elem, src, n, key, 3, 0);
  SCAN(find_first_not_of_elem, src, n, src, 3, 0);
  SCAN(find_last_of_elem, src, n, key, 3);
  SCAN(find_last_not_of_elem, src, n, src, 3);
  SCAN(find_substr_elem, src, n, key, 13);
  MEASURE("find_substr_elem.shared_prefix", N, 128, consume(s::find_substr_elem(src, n, match + N - 13, 13)));
#if !defined(MICRON_SIMD_BENCH_COMMON)
  SCAN(find_last_ne_elem, src, n, u8('A'));
  SCAN(find_last_substr_elem, src, n, key, 13);
#endif
  SCAN(lexcmp_elem, src, n, match, n);
  UPDATE(to_lower_elem, dst, n);
  UPDATE(to_upper_elem, dst, n);
  UPDATE(reverse_elem, dst, n);
  UPDATE(xor_bytes_cycle, dst, src, n, key, 65);
  UPDATE(and_bytes_cycle, dst, src, n, key, 65);
  UPDATE(or_bytes_cycle, dst, src, n, key, 65);
  MEASURE("xor_bytes_cycle.short", N, 256, s::xor_bytes_cycle(dst, src, n, key, 7));
  MEASURE("xor_bytes_cycle.single", N, 256, s::xor_bytes_cycle(dst, src, n, key, 1));
  SCAN(argmin, values, n);
  SCAN(argmax, values, n);
  MEASURE("argmin.float", N, 1024, consume(s::argmin(floats, n)));
  MEASURE("argmax.float", N, 1024, consume(s::argmax(floats, n)));
  SCAN(first_quake_violation, levels, n, 3, 2);
  MEASURE("bitonic_sort_pow2", 128, 256, s::memcpy128(staging, values, 128); s::bitonic_sort_pow2(staging, 128));
  MEASURE("bitonic_sort_pow2", 1024, 64, s::memcpy128(staging, values, 1024); s::bitonic_sort_pow2(staging, 1024));
}

#define MEASURE_BYTES(W)                                                                                                                   \
  SCAN(find_first_set_##W, src, n, 'B');                                                                                                   \
  SCAN(count_set_##W, src, n, 'A');                                                                                                        \
  SCAN(any_set_##W, src, n, 'B');                                                                                                          \
  SCAN(all_set_##W, src, n, 'A');                                                                                                          \
  SCAN(none_set_##W, src, n, 'B');                                                                                                         \
  UPDATE(wordset##W, dst, 0x12345678abcdef00ULL, n);                                                                                       \
  UPDATE(mempcpy##W, dst, src, n);                                                                                                         \
  SCAN(memchr##W, src, 'B', n);                                                                                                            \
  SCAN(memrchr##W, src, 'B', n);                                                                                                           \
  SCAN(memmem##W, src, n, key, 13)
#define MEASURE_MEMORY(W)                                                                                                                  \
  UPDATE(memcpy##W, dst + 1, src + 3, n);                                                                                                  \
  UPDATE(amemcpy##W, dst, src, n);                                                                                                         \
  UPDATE(ntmemcpy##W, dst, src, n);                                                                                                        \
  UPDATE(rmemcpy##W, dst[0], src[0], n);                                                                                                   \
  UPDATE(memmove##W, dst + 13, dst, n);                                                                                                    \
  UPDATE(amemmove##W, dst + 64, dst, n);                                                                                                   \
  UPDATE(memset##W, dst + 3, 29, n);                                                                                                       \
  UPDATE(amemset##W, dst, 29, n);                                                                                                          \
  UPDATE(ntmemset##W, dst, 29, n);                                                                                                         \
  SCAN(memcmp##W, src, match, n);                                                                                                          \
  SCAN(amemcmp##W, src, match, n)

void
memory()
{
  MEASURE_BYTES(128);
  MEASURE_MEMORY(128);
#if defined(__micron_x86_sse2)
  MEASURE_BYTES(256);
  MEASURE_MEMORY(256);
#if !defined(MICRON_SIMD_BENCH_COMMON)
  MEASURE_MEMORY(512);
#endif
#endif
  UPDATE(__memcpy_bulk, dst, src, n);
  UPDATE(__memset_bulk, dst, 29, n);
  UPDATE(__wordset_bulk, dst, 0x12345678abcdef00ULL, n);
  UPDATE(__memmove_bulk_fwd, dst, dst + 13, n);
  UPDATE(__memmove_bulk_bwd, dst + 13, dst, n);
#if defined(__micron_arch_arm64)
  UPDATE(__memset_bulk_zero, dst, n);
#endif
#if defined(__micron_x86_sse2) || defined(__micron_arch_arm64)
  UPDATE(__memcpy_bulk_nt, dst, src, n);
  UPDATE(__memset_bulk_nt, dst, 29, n);
#endif
}

#if !defined(MICRON_SIMD_BENCH_COMMON)
alignas(64) int indices[4] = { 0, 3, 1, 2 }, mask[4] = { -1, 0, -1, 0 }, ints[8] = { 3, 1, 9, 7 };
alignas(64) long long indices64[2] = { 2, 1 }, longs[8] = { 81, -7, 9, 35 };
#if !defined(__micron_arch_arm32)
alignas(64) double doubles[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
#endif
using I = s::i128;

#define REG(NAME, ...) MEASURE(NAME, 16, 262144, consume_register(__VA_ARGS__))
#define BINARY(F, P)                                                                                                                       \
  MEASURE(#F, 16, 262144, s::P a(s::load<I>(ints)); s::P b(s::load<I>(indices)); consume_register(static_cast<I>(s::F(a, b))))
#define SHIFT(F, ...)                                                                                                                      \
  MEASURE(#F, 16, 262144, s::v32 a(s::load<I>(ints)); s::v32 b(s::load<I>(indices)); (void)b;                                              \
          consume_register(static_cast<I>(s::F(a, __VA_ARGS__))))
#define FLOAT(F, ...)                                                                                                                      \
  MEASURE(#F ".float", 16, 262144, s::f128 a = s::load<s::f128>(floats); s::f128 b = s::load<s::f128>(floats + 4); (void)b;                \
          consume_register(s::F(__VA_ARGS__)))
#define FUSED(F)                                                                                                                           \
  MEASURE(#F, 16, 262144, s::vfloat a(s::load<s::f128>(floats)); s::vfloat b(s::load<s::f128>(floats + 4));                                \
          consume_register(static_cast<s::f128>(s::fma::F(a, b, a))))

void
packets()
{
  REG("load", s::load<I>(ints));
  REG("loadu", s::loadu<I>(ints + 1));
  REG("loadu_16", s::loadu_16(ints + 1));
  REG("loadu_32", s::loadu_32(ints + 1));
  REG("loadu_64", s::loadu_64(ints + 1));
  REG("load_scalar", s::load_scalar(floats + 1));
  REG("stream_load", s::stream_load<I>(static_cast<void *>(ints)));
  REG("broadcast_8", s::broadcast_8<I>(s::load<I>(ints)));
  REG("broadcast_16", s::broadcast_16<I>(s::load<I>(ints)));
  REG("broadcast_32", s::broadcast_32<I>(s::load<I>(ints)));
  REG("broadcast_64", s::broadcast_64<I>(s::load<I>(ints)));
  REG("maskload_32", s::maskload_32(ints, s::load<I>(mask)));
  REG("maskload_64", s::maskload_64(longs, s::load<I>(mask)));
  REG("maskload_ps", s::maskload_ps<s::f128>(floats, s::load<I>(mask)));
  REG("gather_32_i32", s::gather_32_i32<I, 4>(ints, s::load<I>(indices)));
  REG("gather_32_i64", s::gather_32_i64<I, 4>(ints, s::load<I>(indices64)));
  REG("gather_64_i32", s::gather_64_i32<8>(longs, s::load<I>(indices)));
  REG("gather_64_i64", s::gather_64_i64<I, 8>(longs, s::load<I>(indices64)));
  REG("maskgather_32_i32", s::maskgather_32_i32<I, 4>(s::load<I>(ints), ints, s::load<I>(indices), s::load<I>(mask)));
  REG("maskgather_32_i64", s::maskgather_32_i64<I, 4>(s::load<I>(ints), ints, s::load<I>(indices64), s::load<I>(mask)));
  REG("gather_ps_i32", s::gather_ps_i32<4>(floats, s::load<I>(indices)));
  REG("gather_ps_i64", s::gather_ps_i64<I, 4>(floats, s::load<I>(indices64)));
  REG("maskgather_ps_i32", s::maskgather_ps_i32<4>(s::load<s::f128>(floats), floats, s::load<I>(indices), s::load<s::f128>(mask)));
  REG("maskgather_ps_i64", s::maskgather_ps_i64<I, 4>(s::load<s::f128>(floats), floats, s::load<I>(indices64), s::load<s::f128>(mask)));
  REG("maskgather_64_i32", s::maskgather_64_i32<8>(s::load<I>(longs), longs, s::load<I>(indices), s::load<I>(mask)));
  REG("maskgather_64_i64", s::maskgather_64_i64<I, 8>(s::load<I>(longs), longs, s::load<I>(indices64), s::load<I>(mask)));
  REG("loadl_64", s::loadl_64(longs + 1));
  MEASURE("movemask", 16, 262144, consume(s::v8(s::load<I>(ints)).movemask()));
  MEASURE("packet_divide", 16, 262144, s::vfloat a(s::load<s::f128>(floats)), b(s::load<s::f128>(floats + 4));
          consume_register(static_cast<s::f128>(a / b)));
  MEASURE("packet_broadcast", 16, 262144, s::vfloat a; a.broadcast(floats + 1); consume_register(static_cast<s::f128>(a)));
  MEASURE("packet_equal", 16, 262144, s::v32 a(s::load<I>(ints)), b(s::load<I>(indices)); consume(a == b));
  MEASURE("packet_less", 16, 262144, s::v32 a(s::load<I>(ints)), b(s::load<I>(indices)); consume(a < b));
  MEASURE("packet_byte0", 16, 262144, consume(s::v8(s::load<I>(ints)).byte0()));
  MEASURE("packet_all_zeroes", 16, 262144, consume(s::v32(s::load<I>(ints)).all_zeroes()));
  MEASURE("packet_all_ones", 16, 262144, consume(s::v32(s::load<I>(ints)).all_ones()));
  MEASURE("packet_alignr", 16, 262144, s::v8 a(s::load<I>(ints)), b(s::load<I>(indices)); consume_register(static_cast<I>(a.alignr<3>(b))));
  MEASURE("packet_aligned_store", 16, 262144, s::v32(s::load<I>(indices)).get_aligned(ints));
  MEASURE("packet_store", 16, 262144, s::v32(s::load<I>(indices)).get(ints));
  MEASURE("packet_shuffle", 16, 262144, s::v8 a(s::load<I>(ints)), b(s::load<I>(indices)); consume_register(static_cast<I>(a.shuffle(b))));
  MEASURE("packet_andnot", 16, 262144, s::v8 a(s::load<I>(ints)), b(s::load<I>(indices)); consume_register(static_cast<I>(a.andnot(b))));
  MEASURE("packet_multiply_scalar", 16, 262144, s::vfloat a(s::load<s::f128>(floats)); consume_register(static_cast<s::f128>(a * 2.0f)));
  MEASURE("is_aligned", 1, 262144, consume(micron::is_aligned<128>(src + (rep & 31))));
  MEASURE("prefetch", 1, 262144, micron::prefetch(src + (rep & (N - 1))));
  MEASURE("clflush", 1, 4096, micron::clflush(src + (rep & (N - 1))));
  MEASURE("lfence", 1, 65536, micron::lfence());
  MEASURE("sfence", 1, 65536, micron::sfence());
  MEASURE("mfence", 1, 65536, micron::mfence());
  MEASURE("load_fence", 1, 65536, micron::load_fence());
  MEASURE("store_fence", 1, 65536, micron::store_fence());
  MEASURE("memory_fence", 1, 65536, micron::memory_fence());

#if defined(__micron_x86_avx2)
  MEASURE("broadcast_ss", 32, 262144, consume_register(s::broadcast_ss(floats + 1)));
  MEASURE("broadcast_sd", 32, 262144, consume_register(s::broadcast_sd(doubles + 1)));
  MEASURE("broadcast_ps", 32, 262144, auto x = s::load<s::f128>(floats); consume_register(s::broadcast_ps(x)));
  MEASURE("broadcast_pd", 32, 262144, auto x = s::load<s::d128>(doubles); consume_register(s::broadcast_pd(x)));
  MEASURE("broadcast_si128", 32, 262144, auto x = s::load<I>(ints); consume_register(s::broadcast_si128(x)));
#endif
#if defined(__micron_x86_sse2)
  REG("loadl_pi", s::loadl_pi(s::load<s::f128>(floats), reinterpret_cast<s::b64 *>(floats + 4)));
  REG("loadh_pi", s::loadh_pi(s::load<s::f128>(floats), reinterpret_cast<s::b64 *>(floats + 4)));
#elif defined(__micron_arch_arm64)
  REG("loadl_pi", s::loadl_pi(s::load<s::f128>(floats), reinterpret_cast<s::__bits::float32x2_t *>(floats + 4)));
  REG("loadh_pi", s::loadh_pi(s::load<s::f128>(floats), reinterpret_cast<s::__bits::float32x2_t *>(floats + 4)));
#else
  REG("loadl_pi", s::loadl_pi(s::load<s::f128>(floats), floats + 4));
  REG("loadh_pi", s::loadh_pi(s::load<s::f128>(floats), floats + 4));
#endif
#if !defined(__micron_arch_arm32)
  REG("loadl_pd", s::loadl_pd(s::load<s::d128>(doubles), doubles + 2));
  REG("loadh_pd", s::loadh_pd(s::load<s::d128>(doubles), doubles + 2));
  REG("maskload_pd", s::maskload_pd<s::d128>(doubles, s::load<I>(mask)));
  REG("gather_pd_i32", s::gather_pd_i32<8>(doubles, s::load<I>(indices)));
  REG("maskgather_pd_i32", s::maskgather_pd_i32<8>(s::load<s::d128>(doubles), doubles, s::load<I>(indices), s::load<s::d128>(mask)));
#if defined(__micron_arch_arm64)
  REG("gather_pd_i64", s::gather_pd_i64<I, 8>(doubles, s::load<I>(indices64)));
  REG("maskgather_pd_i64", s::maskgather_pd_i64<I, 8>(s::load<s::d128>(doubles), doubles, s::load<I>(indices64), s::load<s::d128>(mask)));
#else
  REG("gather_pd_i64", s::gather_pd_i64<s::d128, 8>(doubles, s::load<s::d128>(indices64)));
  REG("maskgather_pd_i64",
      s::maskgather_pd_i64<s::d128, 8>(s::load<s::d128>(doubles), doubles, s::load<s::d128>(indices64), s::load<s::d128>(mask)));
#endif
#endif
  BINARY(avx_and, v32);
  BINARY(avx_or, v32);
  BINARY(avx_xor, v32);
  BINARY(avx_andnot, v32);
  BINARY(add, v32);
  BINARY(sub, v32);
  BINARY(adds, v16);
  BINARY(subs, v16);
  BINARY(adds_unsigned, v16);
  BINARY(subs_unsigned, v16);
  BINARY(mullo_8, v8);
  BINARY(mullo_16, v16);
  BINARY(mullo_32, v32);
  BINARY(mullo_64, v64);
  BINARY(mulhi, v16);
  BINARY(mulhi_unsigned, v16);
  BINARY(mul_u32_64, v32);
  BINARY(madd, v16);
  BINARY(avg_unsigned, v8);
  BINARY(min, v16);
  BINARY(max, v16);
  BINARY(min_unsigned, v8);
  BINARY(max_unsigned, v8);
  BINARY(sad_u8, v8);
  BINARY(cmpeq, v32);
  BINARY(cmpgt, v32);
  BINARY(packs, v16);
  BINARY(packus, v16);
  BINARY(unpacklo, v16);
  BINARY(unpackhi, v16);
#if defined(__micron_x86_ssse3) || defined(__micron_arm_neon)
  BINARY(hadd, v16);
  BINARY(hsub, v16);
  BINARY(hadds_16, v16);
  BINARY(hsubs_16, v16);
  BINARY(sign, v32);
  BINARY(maddubs, v8);
#endif
#if defined(__micron_x86_sse4_1) || defined(__micron_arm_neon)
  BINARY(mul_32_64, v32);
#endif
  MEASURE("abs", 16, 262144, s::v32 a(s::load<I>(ints)); consume_register(static_cast<I>(s::abs(a))));
  SHIFT(shift_left, 3);
  SHIFT(shift_right_logical, 3);
  SHIFT(shift_right_arithmetic, 3);
  SHIFT(slli, 3);
  SHIFT(srli, 3);
  SHIFT(srai, 3);
  SHIFT(sll, static_cast<I>(b));
  SHIFT(srl, static_cast<I>(b));
  SHIFT(sra, static_cast<I>(b));
#if defined(__micron_x86_avx2) || defined(__micron_arm_neon)
  SHIFT(sllv, b);
  SHIFT(srlv, b);
  SHIFT(srav, b);
#endif
#if defined(__micron_x86_sse2)
  MEASURE("byte_shift_left", 16, 262144, s::v8 v(s::load<I>(ints)); consume_register(static_cast<I>(s::byte_shift_left<3>(v))));
  MEASURE("byte_shift_right", 16, 262144, s::v8 v(s::load<I>(ints)); consume_register(static_cast<I>(s::byte_shift_right<3>(v))));
#else
  SHIFT(byte_shift_left, 3);
  SHIFT(byte_shift_right, 3);
#endif
  SHIFT(rolv, b);
  SHIFT(rorv, b);
  SHIFT(shldv, b, b);
  SHIFT(shrdv, b, b);
#define SHIFT_VALUE(NAME, ...)                                                                                                             \
  MEASURE(NAME, 16, 262144, s::v32 a(s::load<I>(ints)), b(s::load<I>(indices)); (void)b; consume_register(static_cast<I>(__VA_ARGS__)))
#if defined(__micron_x86_sse2)
  SHIFT_VALUE("rol", s::rol<3>(a));
  SHIFT_VALUE("ror", s::ror<3>(a));
  SHIFT_VALUE("shldi", s::shldi<3>(a, b));
  SHIFT_VALUE("shrdi", s::shrdi<3>(a, b));
  SHIFT_VALUE("mask_rol", s::mask_rol_32<3>(b, 5, a));
  SHIFT_VALUE("maskz_rol", s::maskz_rol_32<3>(5, a));
  SHIFT_VALUE("mask_ror", s::mask_ror_32<3>(b, 5, a));
  SHIFT_VALUE("maskz_ror", s::maskz_ror_32<3>(5, a));
#else
  SHIFT_VALUE("rol", s::rol(a, 3));
  SHIFT_VALUE("ror", s::ror(a, 3));
  SHIFT_VALUE("shldi", s::shldi(a, b, 3));
  SHIFT_VALUE("shrdi", s::shrdi(a, b, 3));
  SHIFT_VALUE("mask_rol", s::mask_rol_32(b, 5, a, 3));
  SHIFT_VALUE("maskz_rol", s::maskz_rol_32(5, a, 3));
  SHIFT_VALUE("mask_ror", s::mask_ror_32(b, 5, a, 3));
  SHIFT_VALUE("maskz_ror", s::maskz_ror_32(5, a, 3));
#endif
  SHIFT_VALUE("mask_slli", s::mask_slli_32(b, 5, a, 3));
  SHIFT_VALUE("maskz_slli", s::maskz_slli_32(5, a, 3));
  SHIFT_VALUE("mask_srli", s::mask_srli_32(b, 5, a, 3));
  SHIFT_VALUE("maskz_srli", s::maskz_srli_32(5, a, 3));
  SHIFT_VALUE("mask_srai", s::mask_srai_32(b, 5, a, 3));
  SHIFT_VALUE("maskz_srai", s::maskz_srai_32(5, a, 3));
#undef SHIFT_VALUE
#define FUNNEL(NAME, ...)                                                                                                                  \
  MEASURE(NAME, 16, 262144, s::v64 a(s::load<I>(ints)), b(s::load<I>(indices)); consume_register(static_cast<I>(__VA_ARGS__)))
#if defined(__micron_x86_sse2)
  FUNNEL("mask_shldi", s::mask_shldi_64<3>(a, 1, a, b));
  FUNNEL("maskz_shldi", s::maskz_shldi_64<3>(1, a, b));
  FUNNEL("mask_shrdi", s::mask_shrdi_64<3>(a, 1, a, b));
  FUNNEL("maskz_shrdi", s::maskz_shrdi_64<3>(1, a, b));
#else
  FUNNEL("mask_shldi", s::mask_shldi_64(a, 1, a, b, 3));
  FUNNEL("maskz_shldi", s::maskz_shldi_64(1, a, b, 3));
  FUNNEL("mask_shrdi", s::mask_shrdi_64(a, 1, a, b, 3));
  FUNNEL("maskz_shrdi", s::maskz_shrdi_64(1, a, b, 3));
#endif
#undef FUNNEL
  FLOAT(sqrt, a);
  FLOAT(sqrt_ss, a);
  FLOAT(rsqrt_ps, a);
  FLOAT(rsqrt_ss, a);
  FLOAT(rcp_ps, a);
  FLOAT(rcp_ss, a);
  FLOAT(min, a, b);
  FLOAT(max, a, b);
  FLOAT(ceil, a);
  FLOAT(floor, a);
  FLOAT(round, a, 0);
  FLOAT(round_ss, a, b, 0);
  FLOAT(ceil_ss, a, b);
  FLOAT(floor_ss, a, b);
  FLOAT(min_ss, a, b);
  FLOAT(max_ss, a, b);
#if defined(__micron_arm_neon)
  FLOAT(sqrt_round, a, 0);
  FLOAT(rsqrt14, a);
  FLOAT(rcp14, a);
  FLOAT(min_round, a, b, 0);
  FLOAT(max_round, a, b, 0);
  FLOAT(mask_sqrt, b, 5, a);
  FLOAT(maskz_sqrt, 5, a);
  FLOAT(mask_sqrt_ss, a, 1, a, b);
  FLOAT(maskz_sqrt_ss, 1, a, b);
  FLOAT(mask_rsqrt14_ss, a, 1, a, b);
  FLOAT(maskz_rsqrt14_ss, 1, a, b);
  FLOAT(mask_rcp14_ss, a, 1, a, b);
  FLOAT(maskz_rcp14_ss, 1, a, b);
  FLOAT(mask_min_ss, a, 1, a, b);
  FLOAT(maskz_min_ss, 1, a, b);
  FLOAT(mask_max_ss, a, 1, a, b);
  FLOAT(maskz_max_ss, 1, a, b);
  FLOAT(trunc, a);
  FLOAT(nearbyint, a);
  FLOAT(rint, a);
  FLOAT(exp, a);
  FLOAT(exp2, a);
  FLOAT(exp10, a);
  FLOAT(expm1, a);
  FLOAT(log, a);
  FLOAT(log2, a);
  FLOAT(log10, a);
  FLOAT(log1p, a);
  FLOAT(logb, a);
  FLOAT(pow, a, b);
  FLOAT(cbrt, a);
  FLOAT(invcbrt, a);
  FLOAT(invsqrt, a);
  FLOAT(hypot, a, b);
  FLOAT(mask_exp, b, 5, a);
  FLOAT(mask_log, b, 5, a);
  FLOAT(mask_logb, b, 5, a);
  FLOAT(mask_pow, b, 5, a, b);
  FLOAT(mask_cbrt, b, 5, a);
  FLOAT(mask_invsqrt, b, 5, a);
  FLOAT(mask_hypot, b, 5, a, b);
  FLOAT(svml_sqrt, a);
  FLOAT(svml_ceil, a);
  FLOAT(svml_floor, a);
  FLOAT(svml_round, a);
#define REDUCTION(F, ...) MEASURE(#F, 16, 262144, auto x = s::load<I>(ints); consume(s::F(__VA_ARGS__)))
  REDUCTION(reduce_min_i8, x);
  REDUCTION(mask_reduce_min_i8, 5, x);
  REDUCTION(reduce_min_u8, x);
  REDUCTION(mask_reduce_min_u8, 5, x);
  REDUCTION(reduce_min_i16, x);
  REDUCTION(mask_reduce_min_i16, 5, x);
  REDUCTION(reduce_min_u16, x);
  REDUCTION(mask_reduce_min_u16, 5, x);
  REDUCTION(reduce_min_i32, x);
  REDUCTION(mask_reduce_min_i32, 5, x);
  REDUCTION(reduce_min_u32, x);
  REDUCTION(mask_reduce_min_u32, 5, x);
  REDUCTION(reduce_min_i64, x);
  REDUCTION(reduce_min_u64, x);
  REDUCTION(reduce_max_i8, x);
  REDUCTION(mask_reduce_max_i8, 5, x);
  REDUCTION(reduce_max_u8, x);
  REDUCTION(mask_reduce_max_u8, 5, x);
  REDUCTION(reduce_max_i16, x);
  REDUCTION(mask_reduce_max_i16, 5, x);
  REDUCTION(reduce_max_u16, x);
  REDUCTION(mask_reduce_max_u16, 5, x);
  REDUCTION(reduce_max_i32, x);
  REDUCTION(mask_reduce_max_i32, 5, x);
  REDUCTION(reduce_max_u32, x);
  REDUCTION(mask_reduce_max_u32, 5, x);
  REDUCTION(reduce_max_i64, x);
  REDUCTION(reduce_max_u64, x);
#undef REDUCTION
  MEASURE("reduce_min_ps", 16, 262144, auto x = s::load<s::f128>(floats); consume(s::reduce_min_ps(x)));
  MEASURE("reduce_max_ps", 16, 262144, auto x = s::load<s::f128>(floats); consume(s::reduce_max_ps(x)));
  MEASURE("mask_reduce_min_ps", 16, 262144, auto x = s::load<s::f128>(floats); consume(s::mask_reduce_min_ps(5, x)));
  MEASURE("mask_reduce_max_ps", 16, 262144, auto x = s::load<s::f128>(floats); consume(s::mask_reduce_max_ps(5, x)));
#endif
  FUSED(fma);
  FUSED(fms);
  FUSED(fmas);
}
#endif
#endif      // MICRON_SIMD_BENCH_FOCUS
}      // namespace

int
main()
{
  for ( usize i = 0; i < N; ++i ) {
    src[i] = dst[i] = match[i] = 'A';
    values[i] = static_cast<u32>(i * 2654435761u + 1789u);
    floats[i] = static_cast<float>(values[i] % 4096) + 0.125f;
    levels[i] = 100000u - static_cast<u32>(i);
  }
  match[N - 1] = 'B';
  for ( usize i = 0; i < sizeof(key); ++i ) key[i] = static_cast<u8>(i + 1);
#if defined(MICRON_SIMD_BENCH_CLOCK)
  micron::io::println("routine,units,thread_ns_per_1000_calls");
#elif !defined(MICRON_SIMD_BENCH_STAT)
  micron::io::println("routine,units,cycles_per_1000_calls,instructions_per_1000_calls,branches_per_1000_calls,misses_per_1000_calls");
#endif
#if defined(MICRON_SIMD_BENCH_FOCUS)
  focus();
#else
  sequences();
  memory();
#if !defined(MICRON_SIMD_BENCH_COMMON)
  for ( usize i = 0; i < 8; ++i ) floats[i] = static_cast<float>(i + 1) * 0.125f;
  packets();
#endif
#endif
  return 0;
}
