//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include <benches/_math_bench.hpp>
#include <micron/math/splines.hpp>

namespace
{
using namespace micron;
using namespace micron::math;
using namespace micron::math::splines;

constexpr usize knots = 257;
constexpr usize count = 4096;

template<typename F> struct suite {
  const char *filter;
  bool matched{ false };
  alignas(64) F x[knots], regular[knots], y[knots], weight[knots];
  alignas(64) F random[count], sorted[count], short_runs[count / 4], narrow[count], out[count];
  alignas(64) vec<F, 6> points[knots], result[count];

  explicit suite(const char *name) : filter(name)
  {
    u64 seed = 0xc07d3ecbd4c18847ULL;
    auto uniform = [&] {
      seed = seed * 6364136223846793005ULL + 1;
      return F(seed >> 40) * F(0x1p-24);
    };
    for ( usize i = 0; i < knots; ++i ) {
      regular[i] = F(i) / F(knots - 1);
      const F u = regular[i];
      x[i] = u * (F(0.5) + F(0.5) * u);
      y[i] = F(0.25) + u * (F(1) - u) + F(0.05) * uniform();
      weight[i] = F(0.5) + uniform();
      for ( usize d = 0; d < 6; ++d ) points[i][d] = y[i] + F(d) * uniform();
    }
    for ( usize i = 0; i < count; ++i ) {
      random[i] = uniform();
      sorted[i] = (F(i) + F(0.5)) / F(count);
      narrow[i] = sorted[i] / F(knots);
      if ( i < count / 4 ) short_runs[i] = (F(i) + F(0.5)) / F(count / 4);
    }
  }

  template<typename Fn>
  [[gnu::noinline]] void
  measure(const char *name, usize items, Fn fn, usize repeats = 32)
  {
    if ( filter ) {
      usize i = 0;
      while ( name[i] && name[i] == filter[i] ) ++i;
      if ( name[i] || filter[i] ) return;
    }
    matched = true;
    const usize passes = filter ? repeats : 2;
    u64 samples[7];
    i64 checksum = 0;
    for ( usize round = 0; round < 9; ++round ) {
      const auto begin = math_bench::now();
      for ( usize pass = 0; pass < passes; ++pass ) {
        fn();
        asm volatile("" : : "m"(out) : "memory");
      }
      const auto elapsed = math_bench::now() - begin;
      f64 sum = 0;
      for ( usize i = 0; i < items; ++i ) sum += f64(out[i]) * f64(1 + i % 7);
      if ( !ieee::is_finite(sum) ) __builtin_trap();
      const i64 check = i64(sum * 16);
      if ( round && check != checksum ) __builtin_trap();
      checksum = check;
      if ( round >= 2 ) samples[round - 2] = elapsed;
    }
    io::println(name, ",", items * passes, ",", math::median(samples, samples + 7) * 1000 / (items * passes), ",", checksum);
  }

  template<typename Fn>
  void
  queries(const char *name, Fn fn)
  {
    measure(name, count, [&] {
      for ( usize i = 0; i < count; ++i ) out[i] = fn(i);
    });
  }

  template<typename Fn>
  void
  curve(const char *name, Fn fn)
  {
    measure(
        name, count,
        [&] {
          for ( usize i = 0; i < count; ++i ) result[i] = fn(random[i]);
          asm volatile("" : : "m"(result));
          for ( usize i = 0; i < count; ++i ) out[i] = result[i][i & 3];
        },
        16);
  }

  template<typename Fn>
  void
  construct(const char *name, Fn fn)
  {
    measure(
        name, knots,
        [&] {
          const auto s = fn();
          if ( s.xs.size() != knots ) __builtin_trap();
          asm volatile("" : : "r"(s.seg.data()) : "memory");
          for ( usize i = 0; i + 1 < knots; ++i ) out[i] = s.seg[i][1];
          out[knots - 1] = s.xs[knots - 1];
        },
        256);
  }

  bool
  run()
  {
    const raw_slice<const F> xs{ x, knots }, ys{ y, knots }, grid{ regular, knots };
    const auto cubic = make_cubic<F>(xs, ys);
    const auto reg = make_cubic<F>(grid, ys);
    const auto linear = make_linear<F>(grid, ys);
    const auto nearest = make_nearest<F>(grid, ys);
    constexpr bool single = sizeof(F) == 4;
#define NAME(s) (single ? s "_f32" : s "_f64")
    queries(NAME("cubic_uniform"), [&](usize i) { return evaluate(reg, random[i]); });
    queries(NAME("cubic_irregular"), [&](usize i) { return evaluate(cubic, random[i]); });
    queries(NAME("cubic_coherent"), [&](usize i) { return evaluate(reg, sorted[i]); });
    measure(NAME("cubic_random_batch"), count, [&] { evaluate(cubic, random, out, count); });
    measure(NAME("cubic_checked"), count, [&] { evaluate(reg, sorted, out, count); }, 256);
    measure(NAME("cubic_sorted"), count, [&] { evaluate_sorted(reg, sorted, out, count); }, 256);
    measure(NAME("cubic_long_run"), count, [&] { evaluate_sorted(reg, narrow, out, count); }, 256);
    measure(NAME("linear_sorted"), count, [&] { evaluate_sorted(linear, sorted, out, count); }, 256);
    if constexpr ( single ) return matched;
    const auto uneven = make_cubic<F>({ x, 244 }, { y, 244 });
    queries("cubic_243", [&](usize i) { return evaluate(uneven, random[i] * x[243]); });
    queries("linear_random", [&](usize i) { return evaluate(linear, random[i]); });
    queries("nearest_random", [&](usize i) { return evaluate(nearest, random[i]); });
    measure("nearest_sorted", count, [&] { evaluate_sorted(nearest, sorted, out, count); }, 256);
    measure("cubic_stream", count, [&] { evaluate_streaming(reg, sorted, out, count); }, 256);
    measure("cubic_sorted_4", 1024, [&] { evaluate_sorted(reg, short_runs, out, 1024); }, 512);
    measure("cubic_derivative", count, [&] { derivative(reg, sorted, out, count); }, 128);
    measure("cubic_integral", count, [&] { splines::integral(reg, F(0), sorted, out, count); }, 128);
    const auto quadratic = make_quadratic<F>(grid, ys);
    const auto quintic = make_quintic_hermite<F>(grid, ys, ys, ys);
    measure("quadratic_sorted", count, [&] { evaluate(quadratic, sorted, out, count); }, 128);
    measure("quintic_sorted", count, [&] { evaluate(quintic, sorted, out, count); }, 128);
    measure("quintic_random", count, [&] { evaluate(quintic, random, out, count); });
    construct("build_natural", [&] { return make_cubic<F>(xs, ys); });
    construct("build_pchip", [&] { return make_pchip<F>(xs, ys); });
    construct("build_steffen", [&] { return make_steffen<F>(xs, ys); });
    construct("build_smoothing", [&] { return make_smoothing<F>(xs, ys, {}, F(0.00001)); });
    measure(
        "adaptive", knots,
        [&] {
          const auto fit = make_adaptive_knots<F>(xs, ys, F(0.01), 24);
          if ( !fit.seg.size() ) __builtin_trap();
          for ( usize i = 0; i < knots; ++i ) out[i] = evaluate(fit, x[i]);
        },
        96);
    const auto power = to_power_basis(cubic);
    measure(
        "power_integral", 128,
        [&] {
          for ( usize i = 0; i < 128; ++i ) out[i] = splines::integral(power, random[i], random[i + 128]);
        },
        8);
    const auto k3 = make_uniform_clamped_knots<F>(128, 3, F(0), F(1));
    const auto k5 = make_uniform_clamped_knots<F>(128, 5, F(0), F(1));
    const raw_slice<const F> ku{ k3.data(), k3.size() };
    const auto b3 = make_bspline_from_ctrl<F>(ku, { y, 128 }, 3);
    const auto b5 = make_bspline_from_ctrl<F>({ k5.data(), k5.size() }, { y, 128 }, 5);
    queries("deboor_3", [&](usize i) { return evaluate(b3, random[i]); });
    queries("deboor_5", [&](usize i) { return evaluate(b5, random[i]); });
    measure("deboor_sorted", count, [&] { evaluate_sorted(b3, sorted, out, count); });
    queries("basis_3", [&](usize i) {
      F values[128];
      basis(b3, random[i], values, 128);
      asm volatile("" : : "m"(values));
      return values[usize(random[i] * 125) + 1];
    });
    measure(
        "build_curve_6", knots,
        [&] {
          const auto fit = make_cubic_curve<F, 6>(xs, points, knots, bc_kind::not_a_knot);
          if ( fit.ts.size() != knots ) __builtin_trap();
          asm volatile("" : : "r"(fit.seg.data()) : "memory");
          for ( usize i = 0; i + 1 < knots; ++i ) out[i] = fit.seg[i].b[0];
          out[knots - 1] = fit.ts[knots - 1];
        },
        128);
    const auto c6 = make_cubic_curve<F, 6>(xs, points, knots);
    const auto b6 = make_bspline_curve_from_ctrl<F, 6>(ku, points, 128, 3);
    const auto n6 = make_nurbs_curve<F, 6>(ku, points, { weight, 128 }, 128, 3);
    const auto bez = make_bezier_curve<F, 6>(points, 8);
    const auto rbez = make_rational_bezier_curve<F, 6>(points, { weight, 8 }, 8);
    curve("curve_6", [&](F t) { return evaluate(c6, t); });
    curve("bspline_curve", [&](F t) { return evaluate(b6, t); });
    curve("nurbs", [&](F t) { return evaluate(n6, t); });
    curve("nurbs_derivative", [&](F t) { return derivative(n6, t); });
    curve("bezier_7", [&](F t) { return evaluate(bez, t); });
    curve("rational_bezier_7", [&](F t) { return evaluate(rbez, t); });
    measure(
        "arc_samples", 64,
        [&] {
          const auto samples = sample_uniform_arc_length(c6, 64, 128);
          asm volatile("" : : "r"(samples.data()) : "memory");
          for ( usize j = 0; j < 64; ++j ) out[j] = samples[j][j & 3];
        },
        64);
    vec<F, 3> p3[knots];
    for ( usize i = 0; i < knots; ++i )
      for ( usize d = 0; d < 3; ++d ) p3[i][d] = points[i][d];
    const auto c3 = make_cubic_curve<F, 3>(xs, p3, knots);
    const auto bez3 = make_bezier_curve<F, 3>(p3, 4);
    queries("bezier_3", [&](usize i) {
      const auto p = evaluate(bez3, random[i]);
      return p[0] + p[1] + p[2];
    });
    queries("torsion", [&](usize i) { return torsion(c3, random[i]); });
    const auto k = make_uniform_clamped_knots<F>(12, 3, F(0), F(1));
    const raw_slice<const F> axes[2]{ { k.data(), k.size() }, { k.data(), k.size() } };
    const usize shape[2]{ 12, 12 };
    const u32 degree[2]{ 3, 3 };
    const auto surface = make_tensor_bspline<F, F, 2>(axes, shape, degree, { y, 144 });
    const auto rational = make_tensor_nurbs<F, F, 2>(axes, shape, degree, { y, 144 }, { weight, 144 });
    measure("surface", count / 2, [&] { evaluate(surface, random, out, count / 2); });
    measure("rational_surface", count / 2, [&] { evaluate(rational, random, out, count / 2); });
    measure("gradient", count / 2, [&] {
      for ( usize i = 0; i < count / 2; ++i ) {
        const auto g = gradient(surface, random + 2 * i);
        out[i] = g[0] + g[1];
      }
    });
    const auto v = make_uniform_clamped_knots<F>(6, 3, F(0), F(1));
    const raw_slice<const F> axis{ v.data(), v.size() }, cube[3]{ axis, axis, axis };
    const usize dims[3]{ 6, 6, 6 };
    const u32 degrees[3]{ 3, 3, 3 };
    const auto volume = make_tensor_bspline<F, F, 3>(cube, dims, degrees, { y, 216 });
    measure("volume", count / 3, [&] { evaluate(volume, random, out, count / 3); });
    return matched;
#undef NAME
  }
};
}      // namespace

int
main(int argc, char **argv)
{
  const auto *name = argc > 1 ? argv[1] : nullptr;
  micron::io::println("case,items_per_sample,ps_per_item,checksum");
  const bool single = suite<f32>(name).run();
  const bool twice = suite<f64>(name).run();
  return single || twice ? 0 : 2;
}
