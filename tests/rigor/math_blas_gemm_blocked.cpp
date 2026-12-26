// math_blas_gemm_blocked.cpp — Snowball tests for the blocked GEMM
// path at matrix/pack.hpp::gemm_blocked, dispatched from
// blas::bits::gemm_kernel for sufficiently large inputs.
//
// Each case computes the same product two ways: through level3::gemm
// (which routes to gemm_blocked when dims are large enough) and a
// hand-rolled triple-loop reference.  The relative residual must
// stay under ~1e-10 (f64) / ~1e-4 (f32).

#include "../../src/math/blas/blas.hpp"
#include "../../src/math/matrix/matrices.hpp"
#include "../../src/std.hpp"
#include "../../src/strings.hpp"
#include "../../src/vector/vector.hpp"

#include "../snowball/snowball.hpp"

using sb::end_test_case;
using sb::print;
using sb::require;
using sb::require_true;
using sb::test_case;

using namespace micron;
using namespace micron::math;

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// utilities

template<typename T>
static T
fabs_(T x) noexcept
{
  return x < T(0) ? -x : x;
}

// Naive ijk gemm reference — pure scalar, no SIMD, no blocking.
// Computes C = α·op(A)·op(B) + β·C with op selected by trA / trB.
template<typename T>
static void
ref_gemm(bool trA, bool trB, usize m, usize n, usize k, T alpha, const T *A, usize lda, const T *B, usize ldb, T beta, T *C,
         usize ldc) noexcept
{
  for ( usize i = 0; i < m; ++i ) {
    for ( usize j = 0; j < n; ++j ) {
      T s{};
      for ( usize p = 0; p < k; ++p ) {
        const T a = trA ? A[p * lda + i] : A[i * lda + p];
        const T b = trB ? B[j * ldb + p] : B[p * ldb + j];
        s = s + a * b;
      }
      T &c = C[i * ldc + j];
      c = alpha * s + beta * c;
    }
  }
}

// Deterministic in [-0.5, 0.5) — distinct enough across (m, n, k, seed)
// that any indexing bug in the blocked path manifests as a residual.
template<typename T>
static void
fill_pattern(T *p, usize len, u64 seed) noexcept
{
  u64 x = seed | 1u;
  for ( usize i = 0; i < len; ++i ) {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    const u64 m = x & 0xFFFFFFu;
    p[i] = T(f64(m) / f64(0x1000000) - 0.5);
  }
}

template<typename T>
static T
max_rel_residual(const T *X, const T *Y, usize n) noexcept
{
  T num{};
  T den{};
  for ( usize i = 0; i < n; ++i ) {
    const T d = fabs_(X[i] - Y[i]);
    if ( ieee::is_nan(d) ) return d;
    if ( d > num ) num = d;
    const T y = fabs_(Y[i]);
    if ( y > den ) den = y;
  }
  return den > T(0) ? num / den : num;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// per-case driver: build random A, B, C, run reference + blas, check.

template<typename T>
static void
run_case(usize m, usize n, usize k, bool trA, bool trB, T alpha, T beta, u64 seed, T tol) noexcept
{
  const usize a_rows = trA ? k : m;
  const usize a_cols = trA ? m : k;
  const usize b_rows = trB ? n : k;
  const usize b_cols = trB ? k : n;

  dynmat<T> A(a_rows, a_cols);
  dynmat<T> B(b_rows, b_cols);
  dynmat<T> C0(m, n);      // initial C used by both paths
  fill_pattern(A.data(), a_rows * a_cols, seed);
  fill_pattern(B.data(), b_rows * b_cols, seed ^ 0xDEADBEEFu);
  fill_pattern(C0.data(), m * n, seed ^ 0xCAFEBABEu);

  dynmat<T> C_ref = C0;
  dynmat<T> C_blas = C0;

  ref_gemm<T>(trA, trB, m, n, k, alpha, A.data(), a_cols, B.data(), b_cols, beta, C_ref.data(), n);

  auto Av = as_row_view(A);
  auto Bv = as_row_view(B);
  auto Cv = as_row_view(C_blas);
  if ( !trA && !trB )
    blas::level3::gemm(alpha, Av, Bv, beta, Cv);
  else if ( !trA && trB )
    blas::level3::gemm<blas::op::none, blas::op::trans>(alpha, Av, Bv, beta, Cv);
  else if ( trA && !trB )
    blas::level3::gemm<blas::op::trans, blas::op::none>(alpha, Av, Bv, beta, Cv);
  else
    blas::level3::gemm<blas::op::trans, blas::op::trans>(alpha, Av, Bv, beta, Cv);

  const T r = max_rel_residual<T>(C_blas.data(), C_ref.data(), m * n);
  require_true(r < tol);
}

template<typename T>
static void
check_padded_product()
{
  // Strided output with a guard on each side, two K blocks and partial tiles.
  constexpr usize m = 7, n = 9, k = 257;
  T a[m * k], b[k * n], c[m * 20];
  for ( usize i = 0; i < m; ++i )
    for ( usize p = 0; p < k; ++p ) a[i * k + p] = T(i + 1) / 8;
  for ( usize p = 0; p < k; ++p )
    for ( usize j = 0; j < n; ++j ) b[p * n + j] = p % 2 ? -T(j + 1) : T(j + 1);
  for ( auto &x : c ) x = T(7);
  for ( usize i = 0; i < m; ++i )
    for ( usize j = 0; j < n; ++j ) c[i * 20 + j * 2 + 1] = T(__builtin_nan(""));
  matrix::pack::gemm_blocked(m, n, k, T(-2), a, k, 1, b, n, 1, T(0), c + 1, 20, 2);
  for ( usize i = 0; i < m; ++i )
    for ( usize j = 0; j < 20; ++j ) {
      const T want = (j % 2 && j / 2 < n) ? -T((i + 1) * (j / 2 + 1)) / 4 : T(7);
      require_true(c[i * 20 + j] == want);
    }
}

// exercise each row remainder and padded output in both layouts
template<typename F, usize n = 32>
static void
check_panel(usize m, usize k)
{
  constexpr usize lda = 259, ldb = n + 3, ldc = n + 5;
  F a[16 * lda], b[257 * ldb], c[16 * ldc];
  fill_pattern(a, 16 * lda, 0x54f125dull);
  fill_pattern(b, 257 * ldb, 0x4eed256ull);
  for ( bool col : { false, true } ) {
    for ( auto &v : c ) v = F(-11);
    for ( usize i = 0; i < m; ++i )
      for ( usize j = 0; j < n; ++j ) c[i * ldc + 1 + j] = ieee::qnan_v<F>();
    if ( col )
      blas::level3::gemm_col(false, false, n, m, k, F(-2), b, ldb, a, lda, F(0), c + 1, ldc);
    else
      blas::level3::gemm_row(false, false, m, n, k, F(-2), a, lda, b, ldb, F(0), c + 1, ldc);
    for ( usize i = 0; i < 16; ++i )
      for ( usize j = 0; j < ldc; ++j ) {
        if ( i >= m || j == 0 || j > n ) {
          require_true(c[i * ldc + j] == F(-11));
          continue;
        }
        double sum = 0;
        for ( usize p = 0; p < k; ++p ) sum += double(a[i * lda + p]) * double(b[p * ldb + j - 1]);
        require_true(fabs_(double(c[i * ldc + j]) + 2 * sum) < 1e-5);
      }
  }
}

int
main()
{
  print("=== BLAS L3 BLOCKED GEMM TESTS ===");

#if defined(__micron_x86_sse2) && !defined(__micron_x86_fma)
  test_case("exact products respect zero beta, guard elements and panel tails");
  check_padded_product<f32>();
  check_padded_product<f64>();
  end_test_case();

  test_case("short significands exclude exceptional exponents and inexact products");
  {
    const f64 small[] = { -0.0, 0x1p-450, -0x1p450, 1 + 0x1p-25 };
    require_true(matrix::pack::short_significands(small, 4));
    const f64 other[] = { 0x1p-451, 0x1p451, 0x1p-1074, __builtin_inf(), __builtin_nan(""), 1 + 0x1p-26 };
    for ( const auto &x : other ) require_true(!matrix::pack::short_significands(&x, 1));
    const f32 other32[] = { 0x1p-51f, 0x1p51f, 0x1p-149f, __builtin_inff(), __builtin_nanf(""), 1 + 0x1p-12f };
    for ( const auto &x : other32 ) require_true(!matrix::pack::short_significands(&x, 1));
    f64 a[8], b[8], c[16]{};
    for ( usize i = 0; i < 4; ++i ) {
      a[2 * i] = -1;
      a[2 * i + 1] = 1 + 0x1p-27;
      b[i] = 1;
      b[i + 4] = 1 - 0x1p-27;
    }
    matrix::pack::gemm_blocked(4, 4, 2, f64(1), a, 2, 1, b, 4, 1, f64(1), c, 4, 1);
    for ( const auto x : c ) require_true(x == -0x1p-54);
  }
  end_test_case();
#endif

  test_case("1×1 (degenerate, scalar path)");
  {
    run_case<f64>(1, 1, 1, false, false, 1.0, 0.0, 0x1ull, 1e-10);
    run_case<f64>(1, 1, 1, false, false, -2.5, 1.0, 0x2ull, 1e-10);
  }
  end_test_case();

  test_case("7×11×13 (small, scalar path, non-divisible dims)");
  {
    run_case<f64>(7, 11, 13, false, false, 1.0, 0.0, 0x10ull, 1e-10);
    run_case<f64>(7, 11, 13, true, false, 1.0, 0.5, 0x11ull, 1e-10);
    run_case<f64>(7, 11, 13, false, true, 0.7, -1.3, 0x12ull, 1e-10);
    run_case<f64>(7, 11, 13, true, true, 1.0, 1.0, 0x13ull, 1e-10);
  }
  end_test_case();

  test_case("32×32×32 (right at the blocked-path threshold, no transpose)");
  {
    // m*n*k = 32768 < 64³ → still goes through scalar; exercises
    // the existing AVX2 4x4 fast path.
    run_case<f64>(32, 32, 32, false, false, 1.0, 0.0, 0x100ull, 1e-10);
    run_case<f64>(32, 32, 32, false, false, 1.5, 0.5, 0x101ull, 1e-10);
  }
  end_test_case();

  test_case("64×64×64 (blocked path engages, dims a multiple of MR/NR)");
  {
    run_case<f64>(64, 64, 64, false, false, 1.0, 0.0, 0x200ull, 1e-10);
    run_case<f64>(64, 64, 64, false, false, 0.0, 1.0, 0x201ull, 1e-10);      // alpha=0 → C·=β
    run_case<f64>(64, 64, 64, false, false, 1.0, 1.0, 0x202ull, 1e-10);
    run_case<f64>(64, 64, 64, true, false, 1.0, 0.0, 0x203ull, 1e-10);
    run_case<f64>(64, 64, 64, false, true, 1.0, 0.0, 0x204ull, 1e-10);
    run_case<f64>(64, 64, 64, true, true, 1.0, 0.0, 0x205ull, 1e-10);
    run_case<f64>(64, 64, 64, false, false, 2.5, -1.5, 0x206ull, 1e-10);
  }
  end_test_case();

  test_case("73×97×113 (blocked path, non-divisible dims → micro_kernel_partial)");
  {
    run_case<f64>(73, 97, 113, false, false, 1.0, 0.0, 0x300ull, 1e-10);
    run_case<f64>(73, 97, 113, true, false, 1.0, 0.5, 0x301ull, 1e-10);
    run_case<f64>(73, 97, 113, false, true, 0.5, -0.5, 0x302ull, 1e-10);
    run_case<f64>(73, 97, 113, true, true, 1.5, 2.0, 0x303ull, 1e-10);
  }
  end_test_case();

  test_case("256×256×256 (blocked path, multiple Mc/Kc/Nc tiles)");
  {
    run_case<f64>(256, 256, 256, false, false, 1.0, 0.0, 0x400ull, 1e-10);
    run_case<f64>(256, 256, 256, true, true, 1.0, 1.0, 0x401ull, 1e-10);
  }
  end_test_case();

  test_case("single precision panel shapes and transpose tags");
  {
    for ( bool ta : { false, true } )
      for ( bool tb : { false, true } ) run_case<f32>(128, 128, 128, ta, tb, 0.75f, -0.5f, 0x128abcull, 1e-4f);
    for ( usize k : { 96u, 97u, 144u, 145u, 256u } ) run_case<f32>(14, 24, k, true, true, -1.5f, 0.25f, 0x8ac32bf1ull, 1e-4f);
    for ( usize m : { 12u, 14u, 15u, 16u } )
      for ( usize k : { 7u, 8u, 127u, 256u, 257u } ) check_panel<f32>(m, k);
    check_panel<f32, 8>(8, 256);
    check_panel<f32, 12>(12, 97);
    check_panel<f32, 24>(16, 128);
    check_panel<float>(14, 128);
    alignas(64) f32 a[128 * 16], b[128 * 16], c[16 * 16];
    for ( auto &v : a ) v = 1;
    for ( auto &v : b ) v = -2;
    for ( auto &v : c ) v = 4;
    blas::level3::gemm_row_aligned<f32>(true, false, 16, 16, 128, 0.75f, a, 16, b, 16, -0.5f, c, 16);
    for ( auto v : c ) require_true(v == -194);
  }
  end_test_case();

  test_case("blocked path on f32");
  {
    run_case<f32>(64, 64, 64, false, false, 1.0f, 0.0f, 0x500ull, 1e-4f);
    run_case<f32>(73, 97, 113, false, false, 1.0f, 0.0f, 0x501ull, 1e-4f);
    run_case<f32>(73, 97, 113, true, true, 1.0f, 1.0f, 0x502ull, 1e-4f);
  }
  end_test_case();

  test_case("aliasing: C aliases A (in-place: C ← α·A·B + β·C with C ≡ A)");
  {
    // Use one buffer for both A and C; B is separate.  The aliasing
    // guard in level3::gemm should detect overlap and route through
    // a temporary.
    const usize m = 64, n = 64, k = 64;
    dynmat<f64> AC(m, k);
    dynmat<f64> B(k, n);
    fill_pattern(AC.data(), m * k, 0x600ull);
    fill_pattern(B.data(), k * n, 0x601ull);
    dynmat<f64> A_orig = AC;
    dynmat<f64> C_ref = AC;      // same contents as A initially

    // reference: read from a separate copy of A, write to C_ref
    ref_gemm<f64>(false, false, m, n, k, 1.0, A_orig.data(), k, B.data(), n, 0.5, C_ref.data(), n);

    // aliased: A and C share the same buffer
    auto Av = as_row_view(AC);
    auto Bv = as_row_view(B);
    auto Cv = as_row_view(AC);      // same view storage as Av
    blas::level3::gemm(f64(1.0), Av, Bv, f64(0.5), Cv);

    const f64 r = max_rel_residual<f64>(AC.data(), C_ref.data(), m * n);
    require_true(r < 1e-10);
  }
  end_test_case();

  test_case("aliasing: C aliases B");
  {
    const usize m = 32, n = 32, k = 32;
    dynmat<f64> A(m, k);
    dynmat<f64> BC(k, n);
    fill_pattern(A.data(), m * k, 0x700ull);
    fill_pattern(BC.data(), k * n, 0x701ull);
    dynmat<f64> B_orig = BC;
    dynmat<f64> C_ref = BC;

    ref_gemm<f64>(false, false, m, n, k, 1.0, A.data(), k, B_orig.data(), n, -0.25, C_ref.data(), n);

    auto Av = as_row_view(A);
    auto Bv = as_row_view(BC);
    auto Cv = as_row_view(BC);
    blas::level3::gemm(f64(1.0), Av, Bv, f64(-0.25), Cv);

    const f64 r = max_rel_residual<f64>(BC.data(), C_ref.data(), m * n);
    require_true(r < 1e-10);
  }
  end_test_case();

  return 1;
}
