//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "numeric.hpp"

namespace micron::parallel::gpu
{
enum class binary_op : u32 { add, multiply, minimum, maximum, bit_and, bit_or, bit_xor };

namespace __reduce
{
template<binary_op Op, class T>
concept supported = Op <= binary_op::maximum || (Op <= binary_op::bit_xor && is_integral_v<T>);

template<binary_op Op>
inline constexpr auto expression = [] {
  if constexpr ( Op == binary_op::add ) return fixed_string("a+b");
  if constexpr ( Op == binary_op::multiply ) return fixed_string("a*b");
  // NOTE: prefer numbers to NaNs and keep the first equivalent value, including signed zeros
  if constexpr ( Op == binary_op::minimum ) return fixed_string("mc_test(a,b,3) || mc_test(b,b,1) ? a : b");
  if constexpr ( Op == binary_op::maximum ) return fixed_string("mc_test(a,b,5) || mc_test(b,b,1) ? a : b");
  if constexpr ( Op == binary_op::bit_and ) return fixed_string("a&b");
  if constexpr ( Op == binary_op::bit_or ) return fixed_string("a|b");
  if constexpr ( Op == binary_op::bit_xor ) return fixed_string("a^b");
}();

// NOTE: recognize plain commutative arithmetic in legacy expressions with optional parentheses and whitespace
template<fixed_string Op>
inline constexpr char arithmetic = [] {
  usize depth{}, used{};
  char tokens[3]{};
  for ( usize i = 0; i < Op.size(); ++i ) {
    const char c = Op[i];
    if ( c == ' ' || (c >= '\t' && c <= '\r') ) continue;
    if ( c == '(' && !(used & 1) )
      ++depth;
    else if ( c == ')' && (used & 1) && depth )
      --depth;
    else if ( used < 3 )
      tokens[used++] = c;
    else
      return char{};
  }
  if ( depth || used != 3 ) return char{};
  if ( (tokens[0] == 'a' && tokens[2] == 'b') || (tokens[0] == 'b' && tokens[2] == 'a') ) return tokens[1];
  return char{};
}();

template<fixed_string Op> inline constexpr bool is_sum = arithmetic<Op> == '+';

// NOTE: unsigned intermediate values give signed addition and multiplication defined wrapping
template<fixed_string Op>
inline constexpr auto combine = [] {
  if constexpr ( is_sum<Op> || arithmetic<Op> == '*' ) {
    constexpr fixed_string op(is_sum<Op> ? "+" : "*");
    return __kernel_text(fixed_string("#define MC_JOIN "), op, fixed_string(R"(
inline T join(T a, T b) {
#if MC_FLOAT || !MC_SIGNED
  return a MC_JOIN b;
#elif MC_BITS == 32
  return as_int(as_uint(a) MC_JOIN as_uint(b));
#else
  return as_long(as_ulong(a) MC_JOIN as_ulong(b));
#endif
}
#undef MC_JOIN
)"));
  } else
    return __kernel_text(fixed_string("inline T join(T a, T b) { return ("), Op, fixed_string("); }\n"));
}();

// NOTE: contiguous leaves and adjacent tree nodes preserve operand order without requiring an identity
template<fixed_string Map, fixed_string Op, bool Binary>
inline constexpr auto source = __kernel_text(fixed_string(Binary ? "#define BINARY 1\n" : "#define BINARY 0\n"),
                                             fixed_string("inline T transform_item(T x, T y, uint i) { return ("), Map,
                                             fixed_string("); }\n"), combine<Op>, fixed_string(R"(
kernel void mc_fold(global const T *left, global const T *right, global T *out, uint n, T init, uint first) {
  uint g = get_group_id(0), lane = get_local_id(0);
  uint width = get_num_groups(0) == 1 ? 4 * ((n + 4 * W - 1) / (4 * W)) : 4;
  uint valid = min(width * W, n - width * W * g);
  uint beg = width * get_global_id(0), end = min(beg + width, n);
  T acc = 0;
  uint i = beg;
  for (; i + 4 <= end; i += 4) {
    T4 v = vload4(0, left + i);
    if (first) {
      T4 rhs = BINARY ? vload4(0, right + i) : (T4)0;
      for (uint j = 0; j < 4; ++j) v[j] = transform_item(v[j], rhs[j], i + j);
    }
    T r = join(join(v.x, v.y), join(v.z, v.w));
    acc = i == beg ? r : join(acc, r);
  }
  for (; i < end; ++i) {
    T v = first ? transform_item(left[i], BINARY ? right[i] : (T)0, i) : left[i];
    acc = i == beg ? v : join(acc, v);
  }

  local T tile[W];
  tile[lane] = acc;
  for (uint step = 1; step < W; step <<= 1) {
    barrier(CLK_LOCAL_MEM_FENCE);
    uint k = lane * step * 2;
    if (width * (k + step) < valid) tile[k] = join(tile[k], tile[k + step]);
  }
  if (!lane) out[g] = get_num_groups(0) == 1 ? join(init, tile[0]) : tile[0];
}
)"));

template<fixed_string Map, fixed_string Op, bool Binary, element T, usize W, class R>
[[nodiscard]] i32
run(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, usize n, T init, R &result) noexcept
{
  constexpr bool resident = is_same_v<R, buffer<T>>;
  if constexpr ( resident ) {
    if ( i32 e = p.write(1, result) ) return e;
    if ( !n ) return p.device().fill(result.storage(), init, sizeof(T));
    if ( &x == &result || &y == &result ) return cl::copy_overlap;
  } else if ( !n ) {
    result = init;
    return 0;
  }
  if ( i32 e = p.read(n, x, y) ) return e;
  constexpr usize tile = 4 * W;
  // NOTE: a longer final fold saves a launch and scratch storage for small partial arrays
  constexpr auto group_count
      = [](usize count, bool first) { return count <= (first ? 8 : 128) * W ? usize{ 1 } : (count + tile - 1) / tile; };
  const usize blocks = group_count(n, true);
  const usize next = group_count(blocks, false);
  if ( blocks > 1 || !resident ) {
    if ( i32 e = p.reserve(blocks * sizeof(T), blocks > 1 && (!resident || next > 1) ? next * sizeof(T) : 0) ) return e;
  }
  const cl::buffer *src = &x.storage();
  bool alternate = false, first = true;
  for ( ;; ) {
    const usize groups = group_count(n, first);
    const cl::buffer *dst = &p.scratch(alternate);
    if constexpr ( resident )
      if ( groups == 1 ) dst = &result.storage();
    if ( i32 e = p.template launch<source<Map, Op, Binary>>("mc_fold", groups * W, *src, y.storage(), *dst, static_cast<u32>(n), init,
                                                            static_cast<u32>(first)) )
      return e;
    if ( groups == 1 ) {
      if constexpr ( resident )
        return 0;
      else
        return p.device().read(*dst, &result, sizeof(T));
    }
    first = false;
    alternate = !alternate;
    src = dst;
    n = groups;
  }
}
}      // namespace __reduce

// NOTE: map uses x y and i and the associative operation uses a and b in trusted opencl c
// NOTE: custom expressions must avoid undefined behavior including signed overflow
template<fixed_string Map, fixed_string Op = "a+b", element T, usize W, class R>
  requires(is_same_v<R, T> || is_same_v<R, buffer<T>>)
[[nodiscard]] i32
transform_reduce(plan<T, W> &p, const buffer<T> &x, usize n, __value_t<T> init, R &result) noexcept
{
  return __reduce::run<Map, Op, false>(p, x, x, n, init, result);
}

template<fixed_string Map, fixed_string Op = "a+b", element T, usize W, class R>
  requires(is_same_v<R, T> || is_same_v<R, buffer<T>>)
[[nodiscard]] i32
transform_reduce(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, usize n, __value_t<T> init, R &result) noexcept
{
  return __reduce::run<Map, Op, true>(p, x, y, n, init, result);
}

template<fixed_string Op, element T, usize W, class R>
  requires(is_same_v<R, T> || is_same_v<R, buffer<T>>)
[[nodiscard]] i32
reduce(plan<T, W> &p, const buffer<T> &x, usize n, __value_t<T> init, R &result) noexcept
{
  return transform_reduce<"x", Op>(p, x, n, init, result);
}

template<fixed_string Map, binary_op Op, element T, usize W, class R>
  requires(__reduce::supported<Op, T> && (is_same_v<R, T> || is_same_v<R, buffer<T>>))
[[nodiscard]] i32
transform_reduce(plan<T, W> &p, const buffer<T> &x, usize n, __value_t<T> init, R &result) noexcept
{
  return __reduce::run<Map, __reduce::expression<Op>, false>(p, x, x, n, init, result);
}

template<fixed_string Map, binary_op Op, element T, usize W, class R>
  requires(__reduce::supported<Op, T> && (is_same_v<R, T> || is_same_v<R, buffer<T>>))
[[nodiscard]] i32
transform_reduce(plan<T, W> &p, const buffer<T> &x, const buffer<T> &y, usize n, __value_t<T> init, R &result) noexcept
{
  return __reduce::run<Map, __reduce::expression<Op>, true>(p, x, y, n, init, result);
}

template<binary_op Op, element T, usize W, class R>
  requires(__reduce::supported<Op, T> && (is_same_v<R, T> || is_same_v<R, buffer<T>>))
[[nodiscard]] i32
reduce(plan<T, W> &p, const buffer<T> &x, usize n, __value_t<T> init, R &result) noexcept
{
  return transform_reduce<"x", Op>(p, x, n, init, result);
}
}      // namespace micron::parallel::gpu
