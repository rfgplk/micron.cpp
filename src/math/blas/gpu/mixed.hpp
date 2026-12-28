//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../compute/device.hpp"
#include "../../gemm/gpu/gemm.hpp"
#include "../mixed.hpp"

namespace micron::math::blas::gpu
{
namespace __mixed
{
// NOTE: widen stored operands only while staging the shared panels
inline constexpr char loaders[] = R"(
#define MC_INPUT uchar
#if MC_FLOAT && MC_BITS == 64
// NOTE: even the smallest BF16 subnormal is a normal binary64 number.
// Widen the fields directly without relying on single precision denormals.
inline double mc_bf16(ushort bits) {
  ulong sign = (ulong)(bits & 0x8000) << 48;
  uint e = (bits >> 7) & 255, fraction = bits & 127;
  if (!e) return as_double(sign | as_ulong((double)fraction * 0x1p-133));
  return as_double(sign | ((ulong)(e == 255 ? 2047 : e + 896) << 52) | ((ulong)fraction << 45));
}
#endif
inline T mc_decode(global const uchar *p, uint i, uint format, int zero) {
#if MC_FLOAT
  if (format==0) return (T)vload_half(i,(global const half *)p);
#if MC_BITS == 64
  if (format==1) return mc_bf16(((global const ushort *)p)[i]);
#else
  if (format==1) return as_float((uint)((global const ushort *)p)[i]<<16);
#endif
  if (format==2) return (T)((global const float *)p)[i];
  return ((global const T *)p)[i];
#else
  return (T)((global const char *)p)[i]-zero;
#endif
}

inline T4 mc_load(global const uchar *p, uint i, uint j, uint rows, uint cols, uint ld, int full, uint format, int zero) {
  T4 v=(T4)0;
  if (!full && (i>=rows || j>=cols)) return v;
  uint offset=i*ld+j;
  if (full || j+4<=cols) {
#if MC_FLOAT
#if MC_BITS==64
#define MC_CAST convert_double4
#else
#define MC_CAST convert_float4
#endif
    if (format==0) return MC_CAST(vload_half4(0,(global const half *)p+offset));
    if (format==1) {
      ushort4 u = vload4(0,(global const ushort *)p+offset);
#if MC_BITS == 64
      return (T4)(mc_bf16(u.x), mc_bf16(u.y), mc_bf16(u.z), mc_bf16(u.w));
#else
      return as_float4(convert_uint4(u)<<16);
#endif
    }
    if (format==2) return MC_CAST(vload4(0,(global const float *)p+offset));
    return vload4(0,(global const T *)p+offset);
#elif MC_BITS==64
    return convert_long4(vload4(0,(global const char *)p+offset))-zero;
#else
    return convert_int4(vload4(0,(global const char *)p+offset))-zero;
#endif
  }
  for(uint t=0;t<4;++t) if (j+t<cols) v[t]=mc_decode(p,offset+t,format,zero);
  return v;
}
)";

template<class T>
consteval auto
format()
{
  if constexpr ( is_same_v<T, float16> ) return fixed_string("0\n");
  if constexpr ( is_same_v<T, bfloat16> ) return fixed_string("1\n");
  if constexpr ( sizeof(T) == 4 ) return fixed_string("2\n");
  return fixed_string("3\n");
}

template<class A, class B, class Tile, bool TA, bool TB>
inline constexpr auto source = parallel::gpu::__kernel_text(fixed_string("#define MC_A "), format<A>(), fixed_string("#define MC_B "),
                                                            format<B>(), fixed_string(loaders), Tile::template source<TA, TB>);

template<bool TA, bool TB, class A, class B, class T, usize W>
[[nodiscard]] i32
product(compute::gpu::plan<T, W> &p, compute::gpu::batch_view<A> a, compute::gpu::batch_view<B> b, compute::gpu::batch_view<T> c, T alpha,
        T beta, u32 zeros) noexcept
{
  using namespace compute::gpu;
  const usize m = c.rows, n = c.cols, k = TA ? a.rows : a.cols;
  if ( a.count != 1 || b.count != 1 || c.count != 1 || (TA ? a.cols : a.rows) != m || (TB ? b.cols : b.rows) != k
       || (TB ? b.rows : b.cols) != n )
    return cl::invalid_value;
  if ( i32 e = beta == 0 ? c.write(p) : c.update(p) ) return e;
  if ( !m || !n ) return 0;
  if ( !k || alpha == T(0) ) {
    if constexpr ( real<T> )
      return math::gemm::gpu::__impl::scale_output(p, view(c.data, m, n, c.ld), beta);
    else
      return p.template launch<math::gemm::gpu::__impl::scale>("mc_gemm_scale", m * n, c.data.storage(), u32(m * n), u32(n), u32(c.ld),
                                                               T(0));
  }
  if ( i32 e = a.read(p) ) return e;
  if ( i32 e = b.read(p) ) return e;
  if constexpr ( is_same_v<A, T> )
    if ( &a.data == &c.data ) return cl::copy_overlap;
  if constexpr ( is_same_v<B, T> )
    if ( &b.data == &c.data ) return cl::copy_overlap;
  if constexpr ( real<T> ) {
    if ( k >= math::gemm::gpu::__impl::deep ) {
      constexpr auto deep
          = parallel::gpu::__kernel_text(fixed_string("#define MC_A "), format<A>(), fixed_string("#define MC_B "), format<B>(),
                                         fixed_string(loaders), fixed_string(math::gemm::gpu::__impl::contraction));
      const cl::api::cl_uint4 ld{ { u32(a.ld), u32(b.ld), u32(c.ld), (TA ? 8u : 0u) | (TB ? 16u : 0u) } };
      return math::gemm::gpu::__impl::contract<deep>(p, a.data.storage(), b.data.storage(), c.data.storage(), m, n, k, ld, alpha, beta);
    }
  }
  auto dispatch = [&]<bool Compact>() {
    using tile = math::gemm::gpu::__impl::tile<W, Compact>;
    const usize gx = (n + tile::cols - 1) / tile::cols, gy = (m + tile::rows - 1) / tile::rows;
    if ( gy > max_count / W / gx ) return i32(cl::invalid_value);
    const cl::api::cl_uint4 dim{ { u32(m), u32(n), u32(k), u32(gx) } };
    const cl::api::cl_uint4 ld{ { u32(a.ld), u32(b.ld), u32(c.ld), zeros } };
    return p.template launch<source<A, B, tile, TA, TB>>("mc_gemm", gx * gy * W, a.data.storage(), b.data.storage(), c.data.storage(), dim,
                                                         ld, alpha, beta);
  };
  if constexpr ( W >= 32 && W <= 128 )
    if ( m * n <= u64{ 64 } * W * p.device().info().limits.units ) return dispatch.template operator()<true>();
  return dispatch.template operator()<false>();
}

inline constexpr char quantize[] = R"(
// NOTE: OpenCL division may miss an exact half by several ulps. Compare
// the residual with half an ulp to reproduce a correctly rounded quotient
// followed by ties-to-even. Normalize the divisor to keep the residual normal.
inline T mc_round(T x, T scale) {
  if (isnan(x)) return 0;
  T q=x/scale, rounded=rint(q);
  if (fabs(q)<256 && fabs(q-rounded)>(T)0.4999f) {
    T mid=floor(fabs(q))+(T)0.5f;
    int e;
    T s=frexp(scale,&e);
    T residual=fma(-mid,s,ldexp(fabs(x),-e));
    T threshold=ldexp(s,ilogb(mid)-(MC_BITS==32 ? 24 : 53));
    rounded=fabs(residual)<=threshold ? rint(mid) : residual<0 ? floor(mid) : ceil(mid);
    return copysign(rounded,x);
  }
  return rounded;
}

kernel void mc_quantize(global const T *x, global char *y, uint n, T scale, int zero) {
  uint i=4*get_global_id(0);
  if(i+4<=n) {
    T4 v=vload4(0,x+i), q;
    for (uint j=0;j<4;++j) q[j]=mc_round(v[j],scale);
    vstore4(convert_char4_sat(q+zero),0,y+i);
  } else {
    for(;i<n;++i) y[i]=convert_char_sat(mc_round(x[i],scale)+zero);
  }
}

// NOTE: use units of the smallest subnormal so flush to zero cannot alter the quotient
#if MC_BITS == 32
typedef uint U;
#define MANT 23
#define INF_BITS 0x7f800000u
#else
typedef ulong U;
#define MANT 52
#define INF_BITS 0x7ff0000000000000ul
#endif
kernel void mc_quantize_tiny(global const U *x, global char *y, uint n, T scale, int zero) {
  uint i=get_global_id(0);
  if(i>=n) return;
  U raw=x[i], sign=(U)1<<(MC_BITS-1), mag=raw&(sign-1);
  int e=(int)(mag>>MANT);
  if(e>=10) {
    y[i]=mag>INF_BITS ? (char)zero : (raw&sign) ? (char)-128 : (char)127;
    return;
  }
  U hidden=(U)1<<MANT;
  T units=e<2 ? (T)mag : ldexp((T)((mag&(hidden-1))|hidden),e-1);
  y[i]=convert_char_sat(mc_round(raw&sign ? -units : units,scale)+zero);
}
)";
}      // namespace __mixed

template<bool TA = false, bool TB = false, mixed::floating_input A, mixed::floating_input B, mixed::accumulator T, usize W>
  requires(sizeof(A) <= sizeof(T) && sizeof(B) <= sizeof(T))
[[nodiscard]] i32
gemm_row(compute::gpu::plan<T, W> &p, compute::gpu::batch_view<A> a, compute::gpu::batch_view<B> b, compute::gpu::batch_view<T> c,
         compute::gpu::__value_t<T> alpha = T(1), compute::gpu::__value_t<T> beta = {}) noexcept
{
  return __mixed::product<TA, TB>(p, a, b, c, alpha, beta, 0);
}

template<bool TA = false, bool TB = false, mixed::integer_accumulator T, usize W>
[[nodiscard]] i32
gemm_i8_row(compute::gpu::plan<T, W> &p, compute::gpu::batch_view<i8> a, compute::gpu::batch_view<i8> b, compute::gpu::batch_view<T> c,
            i32 zero_a = 0, i32 zero_b = 0) noexcept
{
  if ( zero_a < -128 || zero_a > 127 || zero_b < -128 || zero_b > 127 || (TA ? a.rows : a.cols) > mixed::max_i8_terms<T> )
    return cl::invalid_value;
  return __mixed::product<TA, TB>(p, a, b, c, T(1), T(0), u32(zero_a + 128) | (u32(zero_b + 128) << 8));
}

template<mixed::accumulator T, usize W>
[[nodiscard]] i32
quantize_i8(compute::gpu::plan<T, W> &p, const compute::gpu::buffer<T> &x, compute::gpu::buffer<i8> &out, usize n,
            compute::gpu::__value_t<T> scale, i32 zero = 0) noexcept
{
  using traits = ieee::traits<T>;
  const auto raw = ieee::to_bits(scale);
  if ( zero < -128 || zero > 127 || !raw || raw >= traits::exp_mask ) return cl::invalid_value;
  if ( i32 e = p.read(n, x) ) return e;
  if ( i32 e = p.write(n, out) ) return e;
  if ( !n ) return 0;
  // NOTE: at larger scales every subnormal rounds to zero before adding the zero point
  if ( raw < 2 * traits::implicit_one )
    return p.template launch<__mixed::quantize>("mc_quantize_tiny", n, x.storage(), out.storage(), u32(n), T(raw), zero);
  return p.template launch<__mixed::quantize>("mc_quantize", (n + 3) / 4, x.storage(), out.storage(), u32(n), scale, zero);
}
}      // namespace micron::math::blas::gpu
