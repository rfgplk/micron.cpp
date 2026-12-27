//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// projections: perspective, orthographic, frustum, look_at
//
// standard right-handed graphics conventions:
//   -> eye looks down -Z
//   -> +X right, +Y up

#include "../../concepts.hpp"
#include "../../types.hpp"
#include "../ieee.hpp"
#include "../linalg/ops.hpp"
#include "../mk.hpp"
#include "../quants/vec.hpp"
#include "../sqrt.hpp"
#include "../trig.hpp"
#include "direction.hpp"
#include "transform.hpp"

#if defined(__micron_fast_math)
__micron_math_precise_begin
#endif
    namespace micron
{
  namespace math
  {
  namespace geometry
  {

  //   right          = OpenGL/GLM default, eye looks down -Z (current behavior)
  //   left           = D3D-style, eye looks down +Z
  //   neg_one_to_one = OpenGL NDC, clip z in [-1, 1]  (current behavior)
  //   zero_to_one    = Vulkan/D3D/Metal/WebGPU NDC, clip z in [0, 1]  ("ZO")
  enum class handedness { right, left };
  enum class clip_depth { neg_one_to_one, zero_to_one };

  namespace detail
  {

  // Ratios of a projection interval. Center and width can individually
  // overflow even if both normalized coefficients are representable.
  template<ieee754_floating F> struct projection_interval {
    F lo, hi;

    constexpr F
    ratio(F value) const noexcept
    {
      const F width = hi - lo;
      if ( ieee::is_finite(width) ) return value / width;
      return (value * F(0.5)) / (hi * F(0.5) - lo * F(0.5));
    }

    constexpr F
    twice(F value) const noexcept
    {
      const F width = hi - lo;
      if ( !ieee::is_finite(width) ) return value / (hi * F(0.5) - lo * F(0.5));
      const F numerator = value + value;
      return ieee::is_finite(numerator) ? numerator / width : F(2) * (value / width);
    }

    constexpr F
    center() const noexcept
    {
      const F sum = hi + lo;
      return ieee::is_finite(sum) ? ratio(sum) : twice(hi * F(0.5) + lo * F(0.5));
    }
  };

  template<handedness Hd, clip_depth Cd, ieee754_floating F>
  constexpr void
  perspective_depth(mat<F, 4, 4> &matrix, F near_z, F far_z) noexcept
  {
    const projection_interval<F> z{ near_z, far_z };
    constexpr F sign = Hd == handedness::right ? F(-1) : F(1);
    matrix.data[14] = sign;
    if ( ieee::is_inf(far_z) && ieee::is_finite(near_z) ) {
      matrix.data[10] = sign;
      matrix.data[11] = Cd == clip_depth::neg_one_to_one ? -F(2) * near_z : -near_z;
      return;
    }
    const F far_ratio = z.ratio(far_z);
    if constexpr ( Cd == clip_depth::neg_one_to_one ) {
      matrix.data[10] = sign * z.center();
      matrix.data[11] = F(-2) * (near_z * far_ratio);
    } else {
      matrix.data[10] = sign * far_ratio;
      matrix.data[11] = -near_z * far_ratio;
    }
  }

  }      // namespace detail

  template<handedness Hd = handedness::right, clip_depth Cd = clip_depth::neg_one_to_one, ieee754_floating F>
  [[nodiscard]] inline transform<F, 3, transform_mode::projective>
  perspective_projection(F fov_y, F aspect, F near_z, F far_z) noexcept
  {
    [[maybe_unused]] const math::__impl::gradual_underflow fp{};
    transform<F, 3, transform_mode::projective> out{};      // value-init zeroes M once
    const F f = F(1) / math::tan(fov_y * F(0.5));
    out.M.data[0 * 4 + 0] = f / aspect;
    out.M.data[1 * 4 + 1] = f;
    detail::perspective_depth<Hd, Cd>(out.M, near_z, far_z);
    return out;
  }

  template<handedness Hd = handedness::right, clip_depth Cd = clip_depth::neg_one_to_one, ieee754_floating F>
  [[nodiscard]] inline transform<F, 3, transform_mode::projective>
  orthographic_projection(F left, F right, F bottom, F top, F near_z, F far_z) noexcept
  {
    [[maybe_unused]] const math::__impl::gradual_underflow fp{};
    transform<F, 3, transform_mode::projective> out{};      // value-init zeroes M once
    const detail::projection_interval<F> x{ left, right }, y{ bottom, top }, z{ near_z, far_z };
    out.M.data[0] = x.twice(F(1));
    out.M.data[5] = y.twice(F(1));
    out.M.data[3] = -x.center();
    out.M.data[7] = -y.center();
    constexpr F sign = Hd == handedness::right ? F(-1) : F(1);
    if constexpr ( Cd == clip_depth::neg_one_to_one ) {
      out.M.data[10] = z.twice(sign);
      out.M.data[11] = -z.center();
    } else {
      out.M.data[10] = z.ratio(sign);
      out.M.data[11] = -z.ratio(near_z);
    }
    out.M.data[15] = F(1);
    return out;
  }

  template<handedness Hd = handedness::right, clip_depth Cd = clip_depth::neg_one_to_one, ieee754_floating F>
  [[nodiscard]] inline transform<F, 3, transform_mode::projective>
  frustum(F left, F right, F bottom, F top, F near_z, F far_z) noexcept
  {
    [[maybe_unused]] const math::__impl::gradual_underflow fp{};
    transform<F, 3, transform_mode::projective> out{};      // value-init zeroes M once
    const detail::projection_interval<F> x{ left, right }, y{ bottom, top };
    constexpr F sign = Hd == handedness::right ? F(1) : F(-1);
    out.M.data[0] = x.twice(near_z);
    out.M.data[5] = y.twice(near_z);
    out.M.data[2] = sign * x.center();
    out.M.data[6] = sign * y.center();
    detail::perspective_depth<Hd, Cd>(out.M, near_z, far_z);
    return out;
  }

  namespace detail
  {
  template<handedness Hd, ieee754_floating F>
  [[nodiscard]] inline transform<F, 3, transform_mode::isometry>
  scaled_look_at(const vec<F, 3> &eye, const vec<F, 3> &target, const vec<F, 3> &up) noexcept
  {
    [[maybe_unused]] const math::__impl::gradual_underflow fp{};
    // Scale the two inputs separately before the cross product. Parallel
    // directions retain the same component ratios even at extreme magnitudes.
    const auto forward = detail::edge_direction(eye, target);
    auto vertical = up;
    detail::rescale(vertical);
    const auto f = detail::unit_direction(forward);
    const auto s = Hd == handedness::right ? detail::unit_cross(forward, vertical) : detail::unit_cross(vertical, forward);
    // u (true up): RH = s x f, LH = f x s
    vec<F, 3> u{};
    if constexpr ( Hd == handedness::right )
      u = linalg::ops::cross<F>(s, f);
    else
      u = linalg::ops::cross<F>(f, s);

    transform<F, 3, transform_mode::isometry> out{};      // value-init zeroes M once
    // rotation part: rows are (s, u, -f) for RH, (s, u, +f) for LH
    const F fz = (Hd == handedness::right) ? F(-1) : F(1);
    out.M.data[0 * 4 + 0] = s.data[0];
    out.M.data[0 * 4 + 1] = s.data[1];
    out.M.data[0 * 4 + 2] = s.data[2];
    out.M.data[1 * 4 + 0] = u.data[0];
    out.M.data[1 * 4 + 1] = u.data[1];
    out.M.data[1 * 4 + 2] = u.data[2];
    out.M.data[2 * 4 + 0] = fz * f.data[0];
    out.M.data[2 * 4 + 1] = fz * f.data[1];
    out.M.data[2 * 4 + 2] = fz * f.data[2];
    // translation: -R * eye
    F tx = F(0), ty = F(0), tz = F(0);
    for ( usize j = 0; j < 3; ++j ) {
      tx -= out.M.data[0 * 4 + j] * eye.data[j];
      ty -= out.M.data[1 * 4 + j] * eye.data[j];
      tz -= out.M.data[2 * 4 + j] * eye.data[j];
    }
    out.M.data[0 * 4 + 3] = tx;
    out.M.data[1 * 4 + 3] = ty;
    out.M.data[2 * 4 + 3] = tz;
    out.M.data[3 * 4 + 3] = F(1);
    return out;
  }

  }      // namespace detail

#if defined(__micron_gfx_simd)
  // shared f32 kernel; Fast selects the rsqrt+Newton tier for the two normalizes
  template<handedness Hd, bool Fast>
  [[nodiscard, gnu::always_inline]] inline transform<f32, 3, transform_mode::isometry>
  __look_at_f32(const vec<f32, 3> &eye, const vec<f32, 3> &target, const vec<f32, 3> &up) noexcept
  {
    namespace vs = math::__vsimd;
    const simd::f128 e = vs::__setr(eye.data[0], eye.data[1], eye.data[2], 0.0f);
    const simd::f128 t = vs::__setr(target.data[0], target.data[1], target.data[2], 0.0f);
    const simd::f128 u = vs::__setr(up.data[0], up.data[1], up.data[2], 0.0f);

    // Only the three coordinates belong to each input. A fourth load would read padding.
    const simd::f128 fv = vs::__sub(t, e);
    const simd::f128 fn2 = vs::__dot3_splat(fv, fv);
    if ( !ieee::is_finite(fn2[0]) || fn2[0] < 0x1p-126f ) [[unlikely]]
      return detail::scaled_look_at<Hd>(eye, target, up);
    simd::f128 fi;
    if constexpr ( Fast )
      fi = vs::__inv_sqrt_fast(fn2);
    else
      fi = vs::__inv_sqrt_exact(fn2);
    const simd::f128 fN = vs::__mul(fv, fi);
    // s (side): RH = f x up, LH = up x f
    simd::f128 sv;
    if constexpr ( Hd == handedness::right )
      sv = vs::__cross3(fN, u);
    else
      sv = vs::__cross3(u, fN);
    const simd::f128 sn2 = vs::__dot3_splat(sv, sv);
    const auto up2 = vs::__dot3_splat(u, u);
    if ( !ieee::is_finite(sn2[0]) || sn2[0] < 0x1p-126f || sn2[0] <= 0x1p-32f * up2[0] ) [[unlikely]]
      return detail::scaled_look_at<Hd>(eye, target, up);
    simd::f128 si;
    if constexpr ( Fast )
      si = vs::__inv_sqrt_fast(sn2);
    else
      si = vs::__inv_sqrt_exact(sn2);
    const simd::f128 sN = vs::__mul(sv, si);
    // u (true up): RH = s x f, LH = f x s
    simd::f128 uv;
    if constexpr ( Hd == handedness::right )
      uv = vs::__cross3(sN, fN);
    else
      uv = vs::__cross3(fN, sN);
    // forward row is -f for RH, +f for LH; sign flip is exact
    simd::f128 fz;
    if constexpr ( Hd == handedness::right )
      fz = vs::__xor(fN, vs::__splat(-0.0f));
    else
      fz = fN;

    // translation: -R * eye via the column form -- transpose the three rotation
    // rows into columns once, then one mul + two fma cover all three dots
    const simd::f128 lo = vs::__shuf2<0, 1, 0, 1>(sN, uv);      // (s0 s1 u0 u1)
    const simd::f128 hi = vs::__shuf2<2, 3, 2, 3>(sN, uv);      // (s2 s3 u2 u3)
    const simd::f128 c0 = vs::__shuf2<0, 2, 0, 0>(lo, fz);      // (s0 u0 f0 .)
    const simd::f128 c1 = vs::__shuf2<1, 3, 1, 1>(lo, fz);      // (s1 u1 f1 .)
    const simd::f128 c2 = vs::__shuf2<0, 2, 2, 2>(hi, fz);      // (s2 u2 f2 .)
    simd::f128 acc = vs::__mul(c0, vs::__swz<0, 0, 0, 0>(e));
    acc = vs::__fma(c1, vs::__swz<1, 1, 1, 1>(e), acc);
    acc = vs::__fma(c2, vs::__swz<2, 2, 2, 2>(e), acc);
    const simd::f128 tv = vs::__xor(acc, vs::__splat(-0.0f));      // (t0 t1 t2 .)

    transform<f32, 3, transform_mode::isometry> out{ mat<f32, 4, 4>(micron::__mat_uninit) };
    float *op = reinterpret_cast<float *>(out.M.data);
    vs::__store(op + 0, vs::__insert_lane3(sN, tv));
    vs::__store(op + 4, vs::__insert_lane3(uv, vs::__swz<1, 1, 1, 1>(tv)));
    vs::__store(op + 8, vs::__insert_lane3(fz, vs::__swz<2, 2, 2, 2>(tv)));
    vs::__store(op + 12, vs::__setr(0.0f, 0.0f, 0.0f, 1.0f));
    return out;
  }
#endif

  template<handedness Hd = handedness::right, ieee754_floating F>
  [[nodiscard]] inline transform<F, 3, transform_mode::isometry>
  look_at(const vec<F, 3> &eye, const vec<F, 3> &target, const vec<F, 3> &up) noexcept
  {
#if defined(__micron_gfx_simd)
    if constexpr ( micron::same_as<F, f32> ) {
      return __look_at_f32<Hd, false>(eye, target, up);
    }
#endif
    return detail::scaled_look_at<Hd>(eye, target, up);
  }

  // policy::fast
  template<handedness Hd = handedness::right, ieee754_floating F>
  [[nodiscard]] inline transform<F, 3, transform_mode::isometry>
  look_at(const vec<F, 3> &eye, const vec<F, 3> &target, const vec<F, 3> &up, math::policy::fast_tag) noexcept
  {
#if defined(__micron_gfx_simd)
    if constexpr ( micron::same_as<F, f32> ) {
      return __look_at_f32<Hd, true>(eye, target, up);
    }
#endif
    return look_at<Hd, F>(eye, target, up);
  }

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // closed-form O(1) inverses of the projection matrices above
  template<ieee754_floating F>
  [[nodiscard]] inline transform<F, 3, transform_mode::projective>
  inv_perspective(const transform<F, 3, transform_mode::projective> &p) noexcept
  {
    [[maybe_unused]] const math::__impl::gradual_underflow fp{};
    const F A = p.M.data[0 * 4 + 0];
    const F B = p.M.data[1 * 4 + 1];
    const F P = p.M.data[0 * 4 + 2];
    const F Q = p.M.data[1 * 4 + 2];
    const F C = p.M.data[2 * 4 + 2];
    const F D = p.M.data[2 * 4 + 3];
    const F E = p.M.data[3 * 4 + 2];
    transform<F, 3, transform_mode::projective> out{};      // value-init zeroes M once
    out.M.data[0 * 4 + 0] = F(1) / A;
    out.M.data[0 * 4 + 3] = -P / (A * E);
    out.M.data[1 * 4 + 1] = F(1) / B;
    out.M.data[1 * 4 + 3] = -Q / (B * E);
    out.M.data[2 * 4 + 3] = F(1) / E;
    out.M.data[3 * 4 + 2] = F(1) / D;
    out.M.data[3 * 4 + 3] = -C / (D * E);
    return out;
  }

  // inverse of an orthographic matrix; affine-diagonal layout
  template<ieee754_floating F>
  [[nodiscard]] inline transform<F, 3, transform_mode::projective>
  inv_orthographic(const transform<F, 3, transform_mode::projective> &o) noexcept
  {
    [[maybe_unused]] const math::__impl::gradual_underflow fp{};
    const F A = o.M.data[0 * 4 + 0];
    const F B = o.M.data[1 * 4 + 1];
    const F C = o.M.data[2 * 4 + 2];
    const F Tx = o.M.data[0 * 4 + 3];
    const F Ty = o.M.data[1 * 4 + 3];
    const F Tz = o.M.data[2 * 4 + 3];
    transform<F, 3, transform_mode::projective> out{};      // value-init zeroes M once
    out.M.data[0 * 4 + 0] = F(1) / A;
    out.M.data[1 * 4 + 1] = F(1) / B;
    out.M.data[2 * 4 + 2] = F(1) / C;
    out.M.data[0 * 4 + 3] = -Tx / A;
    out.M.data[1 * 4 + 3] = -Ty / B;
    out.M.data[2 * 4 + 3] = -Tz / C;
    out.M.data[3 * 4 + 3] = F(1);
    return out;
  }

  };      // namespace geometry
  };      // namespace math
};      // namespace micron
#if defined(__micron_fast_math)
__micron_math_precise_end
#endif
