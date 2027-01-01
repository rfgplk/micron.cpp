// Compile-only ABI sentinels for the spline surface consumed by Meridionalis.

#include "../../src/math/splines.hpp"
#include "../../src/version.hpp"

using namespace micron;
using namespace micron::math;
using namespace micron::math::splines;

static_assert(MICRON_ABI == 9);
static_assert(static_cast<u32>(bc_kind::natural) == 0);
static_assert(static_cast<u32>(bc_kind::clamped) == 1);
static_assert(static_cast<u32>(bc_kind::not_a_knot) == 2);
static_assert(static_cast<u32>(extrap::clamp_to_endpoints) == 0);
static_assert(static_cast<u32>(extrap::linear_continue) == 1);
static_assert(static_cast<u32>(extrap::error_value) == 2);
static_assert(static_cast<u32>(build_status::ok) == 0);
static_assert(static_cast<u32>(build_status::invalid_argument) == 7);

// offsetof on a non-standard-layout type is conditionally-supported, and supported here; the whole
// point of this file is that these offsets are what Meridionalis compiles against
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
static_assert(__builtin_offsetof(cubic_spline_1d<f64>, xs) == 0);
static_assert(__builtin_offsetof(cubic_spline_1d<f64>, seg) == sizeof(vector<f64>));
static_assert(__builtin_offsetof(cubic_spline_1d<f64>, last_hit) == 2 * sizeof(vector<f64>));
static_assert(__builtin_offsetof(cubic_curve_nd<f64, 6>, ts) == 0);
static_assert(__builtin_offsetof(cubic_curve_nd<f64, 6>, seg) == sizeof(vector<f64>));
static_assert(__builtin_offsetof(cubic_curve_nd<f64, 6>, last_hit) == 2 * sizeof(vector<f64>));
#pragma GCC diagnostic pop

static_assert(sizeof(curve_seg<f32, 2>) == 64 && alignof(curve_seg<f32, 2>) == 16);
static_assert(sizeof(curve_seg<f64, 2>) == 64 && alignof(curve_seg<f64, 2>) == 16);
static_assert(sizeof(curve_seg<f32, 3>) == 64 && alignof(curve_seg<f32, 3>) == 16);
static_assert(sizeof(curve_seg<f64, 3>) == 128 && alignof(curve_seg<f64, 3>) == 32);
static_assert(sizeof(curve_seg<f32, 6>) == 128 && alignof(curve_seg<f32, 6>) == 32);
static_assert(sizeof(curve_seg<f64, 6>) == 256 && alignof(curve_seg<f64, 6>) == 64);

#if defined(__micron_arch_width_64)
static_assert(sizeof(nearest_1d<f32>) == 64 && sizeof(nearest_1d<f64>) == 64);
static_assert(sizeof(linear_1d<f32>) == 64 && sizeof(linear_1d<f64>) == 64);
static_assert(sizeof(cubic_spline_1d<f32>) == 64 && sizeof(cubic_spline_1d<f64>) == 64);
static_assert(sizeof(bspline<f32>) == 64 && sizeof(bspline<f64>) == 64);
static_assert(sizeof(cubic_curve_nd<f32, 6>) == 64 && sizeof(cubic_curve_nd<f64, 6>) == 64);
static_assert(sizeof(regular_cubic_curve_nd<f32, 6>) == 40);
static_assert(sizeof(regular_cubic_curve_nd<f64, 6>) == 48);
static_assert(sizeof(constant_1d<f64>) == 64 && sizeof(quadratic_spline_1d<f64>) == 64 && sizeof(quintic_spline_1d<f64>) == 64);
static_assert(sizeof(piecewise_polynomial_1d<f64>) == 72 && sizeof(periodic_cubic_spline_1d<f64>) == 72);
static_assert(sizeof(packed_cubic_curve_nd<f64, 6>) == 64);
static_assert(sizeof(bezier_curve_nd<f64, 6>) == 32 && sizeof(rational_bezier_curve_nd<f64, 6>) == 56);
static_assert(sizeof(bspline_curve_nd<f64, 6>) == 96 && sizeof(nurbs_curve_nd<f64, 6>) == 120);
static_assert(sizeof(tensor_bspline<f64, f64, 2>) == 168 && sizeof(tensor_nurbs<f64, f64, 2>) == 192);
#endif

using make_cubic_f64_t
    = cubic_spline_1d<f64> (*)(raw_slice<const f64>, raw_slice<const f64>, bc_kind, f64, f64, build_info<f64> *) noexcept;
using eval_cubic_f64_t = f64 (*)(const cubic_spline_1d<f64> &, f64) noexcept;
using eval_cubic_batch_f64_t = void (*)(const cubic_spline_1d<f64> &, const f64 *, f64 *, usize) noexcept;
using make_curve_f64_6_t = cubic_curve_nd<f64, 6> (*)(raw_slice<const f64>, const vec<f64, 6> *, usize, bc_kind, vec<f64, 6>, vec<f64, 6>,
                                                      build_info<f64> *) noexcept;
using locate_f64_t = usize (*)(const f64 *, usize, f64, usize &) noexcept;

// binding each pointer is the assertion: it only compiles if the overload resolves to exactly that
// signature. a != nullptr on the result adds nothing -- the address of a function is never null
constexpr make_cubic_f64_t __abi_make_cubic = &make_cubic<f64>;
constexpr eval_cubic_f64_t __abi_evaluate = &evaluate<f64>;
constexpr eval_cubic_batch_f64_t __abi_evaluate_batch = &evaluate<f64>;
constexpr make_curve_f64_6_t __abi_make_cubic_curve = &make_cubic_curve<f64, 6>;
constexpr locate_f64_t __abi_locate_segment = &__impl_splines_bits::locate_segment<f64>;

using cubic = cubic_spline_1d<f64>;
using surface = tensor_bspline<f64, f64, 2>;
using point = vec<f64, 6>;
using samples = raw_slice<const f64>;

static_assert(sizeof(spline_cursor) == 64 && alignof(spline_cursor) == 64);
constexpr f64 (*__abi_cursor)(const cubic &, f64, spline_cursor &) noexcept = &evaluate<f64>;
constexpr eval_cubic_batch_f64_t __abi_sorted = &evaluate_sorted<f64>;
constexpr eval_cubic_batch_f64_t __abi_streaming = &evaluate_streaming<f64>;
constexpr void (*__abi_derivative)(const cubic &, const f64 *, f64 *, usize, u32) noexcept = &derivative<f64>;
constexpr void (*__abi_integral)(const cubic &, f64, const f64 *, f64 *, usize) noexcept = &splines::integral<f64>;
constexpr f64 (*__abi_power)(const piecewise_polynomial_1d<f64> &, f64, f64) noexcept = &splines::integral<f64>;
constexpr cubic (*__abi_adaptive)(samples, samples, f64, usize, build_info<f64> *) noexcept = &make_adaptive_knots<f64>;
constexpr cubic (*__abi_smoothing)(samples, samples, samples, f64, build_info<f64> *) noexcept = &make_smoothing<f64>;
constexpr cubic (*__abi_steffen)(samples, samples, build_info<f64> *) noexcept = &make_steffen<f64>;
constexpr cubic (*__abi_pchip)(samples, samples, build_info<f64> *) noexcept = &make_pchip<f64>;
constexpr void (*__abi_deboor)(const bspline<f64> &, const f64 *, f64 *, usize) noexcept = &evaluate<f64>;
constexpr void (*__abi_basis)(const bspline<f64> &, f64, f64 *, usize) noexcept = &basis<f64>;
constexpr point (*__abi_bezier)(const bezier_curve_nd<f64, 6> &, f64) noexcept = &evaluate<f64, 6>;
constexpr point (*__abi_rational)(const rational_bezier_curve_nd<f64, 6> &, f64) noexcept = &evaluate<f64, 6>;
constexpr point (*__abi_nurbs)(const nurbs_curve_nd<f64, 6> &, f64, u32) noexcept = &derivative<f64, 6>;
constexpr point (*__abi_bspline_curve)(const bspline_curve_nd<f64, 6> &, f64, u32) noexcept = &derivative<f64, 6>;
constexpr f64 (*__abi_tensor)(const surface &, const f64 *) noexcept = &evaluate<f64, f64, 2>;
constexpr vec<f64, 2> (*__abi_gradient)(const surface &, const f64 *) noexcept = &gradient<f64, 2>;

int
main()
{
  return 1;
}
