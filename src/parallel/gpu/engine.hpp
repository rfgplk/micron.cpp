//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../opencl.hpp"
#include "../../string/fixed_string.hpp"
#include "../device.hpp"

namespace micron::parallel::gpu
{
template<class T>
concept element = is_same_v<T, i32> || is_same_v<T, u32> || is_same_v<T, i64> || is_same_v<T, u64> || is_same_v<T, float>
                  || is_same_v<T, double> || ((is_same_v<T, f32> || is_same_v<T, f64>) && cl::scalar<T>);

template<element T> using buffer = device_buffer<cl::device, T>;
template<class T> using __value_t = micron::__type_identity_t<T>;

enum class predicate : u32 { eq, ne, lt, le, gt, ge };

inline constexpr usize max_count = 0x7fffffffu;

// NOTE: assemble the source once without pointer null tests on constant arrays
template<usize... N>
consteval auto
__kernel_text(const fixed_string<N> &...parts)
{
  fixed_string<1 + ((N - 1) + ...)> text{};
  usize offset{};
  auto append = [&](const auto &part) {
    for ( usize i = 0; i < part.size() && part[i]; ++i ) text[offset++] = part[i];
  };
  (append(parts), ...);
  return text;
}

template<element T, usize W>
consteval auto
__preamble()
{
  fixed_string<4> width;
  for ( usize n = W, i = W >= 100 ? 3 : W >= 10 ? 2 : 1; i; n /= 10 ) width[--i] = static_cast<char>('0' + n % 10);
  return __kernel_text(fixed_string("#define W "), width,
                       fixed_string(is_floating_point_v<T> ? "\n#define MC_FLOAT 1" : "\n#define MC_FLOAT 0"),
                       fixed_string(is_signed_v<T> ? "\n#define MC_SIGNED 1" : "\n#define MC_SIGNED 0"),
                       fixed_string(sizeof(T) == 8 ? "\n#define MC_BITS 64" : "\n#define MC_BITS 32"), fixed_string(R"(
#if MC_FLOAT
#if MC_BITS == 64
#pragma OPENCL EXTENSION cl_khr_fp64 : enable
typedef double T;
typedef double4 T4;
typedef ulong mc_key_t;
#define MC_INF_KEY 0x7ff0000000000000ul
#define MC_REPR(x) as_ulong(x)
#else
typedef float T;
typedef float4 T4;
typedef uint mc_key_t;
#define MC_INF_KEY 0x7f800000u
#define MC_REPR(x) as_uint(x)
#endif
#define MC_MIN (-(T)INFINITY)
#define MC_MAX ((T)INFINITY)
#define MC_NAN_KEY ((mc_key_t)~(mc_key_t)0)

// NOTE: integer comparisons preserve subnormals even on devices that flush floating inputs to zero
inline mc_key_t mc_order_key(mc_key_t x) {
  mc_key_t sign = (mc_key_t)1 << (MC_BITS - 1);
  mc_key_t mag = x & (sign - 1);
  return mag > MC_INF_KEY ? MC_NAN_KEY : x & sign ? sign - mag : sign + mag;
}
#elif MC_BITS == 64
#if MC_SIGNED
typedef long T;
typedef long4 T4;
#define MC_MIN LONG_MIN
#define MC_MAX LONG_MAX
#else
typedef ulong T;
typedef ulong4 T4;
#define MC_MIN 0UL
#define MC_MAX ULONG_MAX
#endif
#elif MC_SIGNED
typedef int T;
typedef int4 T4;
#define MC_MIN INT_MIN
#define MC_MAX INT_MAX
#else
typedef uint T;
typedef uint4 T4;
#define MC_MIN 0U
#define MC_MAX UINT_MAX
#endif
inline int mc_test(T x, T value, uint pred) {
#if MC_FLOAT
  mc_key_t a = mc_order_key(MC_REPR(x)), b = mc_order_key(MC_REPR(value));
  if (a == MC_NAN_KEY || b == MC_NAN_KEY) return pred == 1;
#else
  T a = x, b = value;
#endif
  switch (pred) {
    case 0: return a == b;
    case 1: return a != b;
    case 2: return a < b;
    case 3: return a <= b;
    case 4: return a > b;
    default: return a >= b;
  }
}
)"));
}

template<element T, usize W, const auto &Source> inline constexpr auto __source = __kernel_text(__preamble<T, W>(), fixed_string(Source));

template<usize W>
concept __valid_width = W >= 2 && W <= 256 && !(W & (W - 1));

// NOTE: one plan per in order queue and submitting thread
template<element T, usize W = 128>
  requires __valid_width<W>
class plan
{
  struct __module {
    const char *source{};
    cl::program code;
  };

  struct __entry {
    const char *source{};
    fixed_string<48> name;
    cl::kernel<10> fn;
  };

  cl::device &__dev;
  cl::api::cl_context __ctx;
  aggregate_array<__module, 8> __modules{};
  aggregate_array<__entry, 24> __entries{};
  // NOTE: the in order queue lets all algorithms share temporary storage
  cl::buffer __scratch, __result;
  usize __next_program{}, __next_kernel{};
  const cl::program *__last_build{};

  template<class B>
  [[nodiscard]] static const cl::buffer &
  __storage(const B &b) noexcept
  {
    if constexpr ( is_same_v<B, cl::buffer> )
      return b;
    else
      return b.storage();
  }

  [[nodiscard]] i32
  __lookup(const char *source, const char *name, __entry *&result) noexcept
  {
    for ( auto &entry : __entries ) {
      if ( entry.source != source ) continue;
      usize j{};
      while ( name[j] && name[j] == entry.name[j] ) ++j;
      if ( !name[j] && !entry.name[j] ) {
        result = &entry;
        return 0;
      }
    }
    __module *module{};
    for ( auto &item : __modules )
      if ( item.source == source ) {
        module = &item;
        break;
      }
    if ( !module ) {
      module = &__modules[__next_program++ % __modules.size()];
      module->source = nullptr;
      module->code.reset();
      __last_build = &module->code;
      // NOTE: query argument kinds before the first binding when the compiler exposes them
      i32 err = __dev.build(module->code, source, "-cl-std=CL1.2 -cl-kernel-arg-info");
      if ( err == cl::api::value::cl_invalid_build_options ) {
        module->code.reset();
        err = __dev.build(module->code, source, "-cl-std=CL1.2");
      }
      if ( err ) return err;
      module->source = source;
    }
    auto &entry = __entries[__next_kernel++ % __entries.size()];
    entry.source = nullptr;
    entry.fn.reset();
    if ( i32 err = __dev.create(entry.fn, module->code, name) ) return err;
    entry.name = fixed_string<48>(name, micron::strnlen(name, 47));
    entry.source = source;
    result = &entry;
    return 0;
  }

public:
  using value_type = T;
  static constexpr usize width = W;

  explicit plan(cl::device &dev) noexcept : __dev(dev), __ctx(dev.native_context()) { }

  [[nodiscard]] cl::device &
  device() const noexcept
  {
    return __dev;
  }

  [[nodiscard]] i32
  build_log(char *out, usize bytes, usize *required = nullptr) const noexcept
  {
    return __last_build ? __last_build->build_log(out, bytes, required) : cl::invalid_program;
  }

  template<class... B>
  [[nodiscard]] i32
  check(usize n, const B &...buffers) const noexcept
  {
    if ( !__ctx || __dev.native_context() != __ctx ) return cl::invalid_context;
    if ( n > max_count || ((n > buffers.size()) || ...) ) return cl::invalid_value;
    if ( n && ((__storage(buffers).native_context() != __ctx) || ...) ) return cl::invalid_context;
    return 0;
  }

  template<class... B>
  [[nodiscard]] i32
  read(usize n, const B &...buffers) const noexcept
  {
    if ( i32 e = check(n, buffers...) ) return e;
    return n && ((!__storage(buffers).readable()) || ...) ? cl::invalid_operation : 0;
  }

  template<class... B>
  [[nodiscard]] i32
  write(usize n, const B &...buffers) const noexcept
  {
    if ( i32 e = check(n, buffers...) ) return e;
    return n && ((!__storage(buffers).writable()) || ...) ? cl::invalid_operation : 0;
  }

  template<class... B>
  [[nodiscard]] i32
  update(usize n, const B &...buffers) const noexcept
  {
    if ( i32 e = read(n, buffers...) ) return e;
    return n && ((!__storage(buffers).writable()) || ...) ? cl::invalid_operation : 0;
  }

  [[nodiscard]] const cl::buffer &
  scratch(bool result = false) const noexcept
  {
    return result ? __result : __scratch;
  }

  [[nodiscard]] i32
  reserve(usize bytes, usize result_bytes = 0) noexcept
  {
    if ( i32 err = check(0) ) return err;
    auto grow = [&](cl::buffer &b, usize size) -> i32 {
      if ( b.size() >= size ) return 0;
      b.reset();
      // NOTE: prefer host accessible memory for scalar readback
      if ( size <= 2 * sizeof(u64) && !__dev.allocate_host(b, size) ) return 0;
      return __dev.allocate(b, size);
    };
    if ( i32 err = grow(__scratch, bytes) ) return err;
    return grow(__result, result_bytes);
  }

  void
  reset() noexcept
  {
    for ( auto &entry : __entries ) {
      entry.fn.reset();
      entry.source = nullptr;
    }
    for ( auto &module : __modules ) {
      module.code.reset();
      module.source = nullptr;
    }
    __scratch.reset();
    __result.reset();
    __next_program = __next_kernel = 0;
    __last_build = nullptr;
    __ctx = __dev.native_context();
  }

  template<const auto &Source, class... Args>
    requires(sizeof...(Args) <= 10 && (kernel_argument<cl::kernel<10>, Args> && ...))
  [[nodiscard]] i32
  launch(const char *entry, usize items, const Args &...args) noexcept
  {
    if ( i32 err = check(items) ) return err;
    if ( !items || !entry || !*entry || micron::strnlen(entry, 48) == 48 ) return cl::invalid_value;
    if constexpr ( is_floating_point_v<T> && sizeof(T) == 8 )
      if ( !__dev.info().limits.fp64 ) return cl::invalid_operation;
    constexpr auto &source = __source<T, W, Source>;
    const cl::compute_range grid{ 1, { (items + W - 1) & ~(W - 1) }, { W } };
    if ( !grid.valid(__dev.info().limits) ) return cl::invalid_group_size;
    __entry *cached{};
    if ( i32 err = __lookup(source.data(), entry, cached) ) return err;
    auto &fn = cached->fn;
    if ( fn.argument_count() != sizeof...(Args) ) return cl::invalid_kernel_args;
    i32 status{};
    [[maybe_unused]] u32 index{};
    if ( ((!(status = fn.set(index++, args))) && ...) ) status = __dev.enqueue(fn, grid);
    fn.release_arguments();
    return status;
  }
};
}      // namespace micron::parallel::gpu
