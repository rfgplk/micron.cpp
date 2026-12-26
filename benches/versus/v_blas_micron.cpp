//  copyright since 2024 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file
#define BLAS_BENCH_MICRON
#include "v_blas.hpp"

template<typename T>
int
vs::benchmark<T>::run()
{
  namespace blas = micron::math::blas;
  namespace l1 = blas::level1;
  namespace l2 = blas::level2;
  namespace l3 = blas::level3;
  namespace pack = micron::math::matrix::pack;
  using row = l3::row_view<T>;
  using col = l3::col_view<T>;
  using sym = l3::sym_row_view<T, blas::uplo::lower>;
  using tri = l3::tri_row_view<T, blas::uplo::lower, blas::diag::non_unit>;
  using vec = l2::vec_view<T>;
  using tr = blas::op::trans;
  using no = blas::op::none;

  auto nn = [&] { l3::gemm(T(1), row(a, m, k), row(b, k, n), T(0), row(c, m, n)); };
  if ( is("nn") ) return measure(c, m * n, nn);
  if constexpr ( micron::same_as<T, f32> || micron::same_as<T, f64> ) {
    if ( is("dot") ) return measure(&result, 1, [&] { result = l1::dot<T>(a, a + n, b); });
    if ( is("dot2") ) return measure(&result, 1, [&] { result = l1::dot<T>(n, a, 2, b, 2); });
    if ( is("axpy") ) return measure(b, n, [&] { l1::axpy<T>(T(0.5), a, a + n, b); });
    if ( is("scal") ) return measure(a, n, [&] { l1::scal<T>(T(0.999999), a, a + n); });
    if ( is("copy") ) return measure(b, n, [&] { l1::copy<T>(a, a + n, b); });
    if ( is("asum") ) return measure(&result, 1, [&] { result = l1::asum<T>(a, a + n); });
    if ( is("iamax") ) return measure(&result, 1, [&] { result = T(l1::iamax<T>(a, a + n)); });
    if ( is("nrm2") ) return measure(&result, 1, [&] { result = l1::nrm2<T>(a, a + n); });
    if ( is("nrm2_fast") ) return measure(&result, 1, [&] { result = l1::nrm2_fast<T>(a, a + n); });

    row A(a, m, n);
    vec x{ b, m, 1 }, y{ c, n, 1 };
    if ( is("gemv_n") ) return measure(c, m, [&] { l2::gemv(T(1), A, vec{ b, n, 1 }, T(0), vec{ c, m, 1 }); });
    if ( is("gemv_t") ) return measure(c, n, [&] { l2::gemv<tr>(T(1), A, x, T(0), y); });
    if ( is("ger") ) return measure(a, m * n, [&] { l2::ger(T(0.5), x, y, A); });
    if ( is("symv") ) return measure(c, n, [&] { l2::symv(T(1), sym(A), x, T(0), y); });
    if ( is("trsv") ) return measure(b, m, [&] { l2::trsv(tri(A), x); });

    if ( is("nt") ) return measure(c, m * n, [&] { l3::gemm<no, tr>(T(1), row(a, m, k), row(b, n, k), T(0), row(c, m, n)); });
    if ( is("tn") ) return measure(c, m * n, [&] { l3::gemm<tr, no>(T(1), row(a, k, m), row(b, k, n), T(0), row(c, m, n)); });
    if ( is("tt") ) return measure(c, m * n, [&] { l3::gemm<tr, tr>(T(1), row(a, k, m), row(b, n, k), T(0), row(c, m, n)); });
    if ( is("beta") ) return measure(c, m * n, [&] { l3::gemm(T(0.75), row(a, m, k), row(b, k, n), T(-0.5), row(c, m, n)); });
    if ( is("col") ) return measure(c, m * n, [&] { l3::gemm(T(1), col(a, m, k), col(b, k, n), T(0), col(c, m, n)); });
    if ( is("syrk") ) return measure(c, n * n, [&] { l3::syrk(T(1), row(a, n, k), T(0), sym(c, n, n, n)); });
    if ( is("syr2k") ) return measure(c, n * n, [&] { l3::syr2k(T(1), row(a, n, k), row(b, n, k), T(0), sym(c, n, n, n)); });
    if ( is("symm") ) return measure(c, m * n, [&] { l3::symm(T(1), sym(A), row(b, m, n), T(0), row(c, m, n)); });
    if ( is("trmm") ) return measure(b, m * n, [&] { l3::trmm(T(1), tri(A), row(b, m, n)); });
    if ( is("trsm") ) return measure(b, m * n, [&] { l3::trsm(T(1), tri(A), row(b, m, n)); });

    // controls for dispatch and data movement
    if ( is("row") ) return measure(c, m * n, [&] { l3::gemm_row(false, false, m, n, k, T(1), a, k, b, n, T(0), c, n); });
    if ( is("col_swap") ) return measure(c, m * n, [&] { l3::gemm(T(1), row(b, n, k), row(a, k, m), T(0), row(c, n, m)); });
    if ( is("gemv_axpy") )
      return measure(c, n, [&] {
        for ( unsigned j = 0; j < n; ++j ) c[j] = T(0);
        for ( unsigned i = 0; i < m; ++i ) l1::axpy<T>(b[i], a + i * n, a + (i + 1) * n, c);
      });

    pack::workspace<T> panels;
    pack::scoped_workspace<T> use(panels);
    if ( is("workspace") ) return measure(c, m * n, nn);
    if ( is("blocked") ) return measure(c, m * n, [&] { pack::gemm_blocked(m, n, k, T(1), a, k, 1, b, n, 1, T(0), c, n, 1); });

#if defined(__micron_x86_avx2) && defined(__micron_x86_fma)
    constexpr auto mr = pack::gemm_mr_v<T>, nr = pack::gemm_nr_v<T>;
    if ( is("prepacked") && m <= pack::default_mc && n <= pack::default_nc && k <= pack::default_kc && !(m % mr) && !(n % nr) ) {
      T *ap = panels.a.data(), *bp = panels.b.data();
      pack::pack_a_panel<mr>(a, k, 1, m, k, ap);
      pack::pack_b_panel<nr>(b, n, 1, k, n, bp);
      return measure(c, m * n, [&] {
        for ( unsigned j = 0; j < n; j += nr ) {
          for ( unsigned i = 0; i < m; i += mr ) {
            T *out = c + i * n + j;
            if constexpr ( sizeof(T) == 8 )
              pack::micro_kernel_6x8_avx2_f64_asm_unr4_sp(reinterpret_cast<const double *>(ap + i * k),
                                                          reinterpret_cast<const double *>(bp + j * k), k, 1, 0,
                                                          reinterpret_cast<double *>(out), n, 1);
            else
              pack::micro_kernel_8x8_avx2_f32(reinterpret_cast<const float *>(ap + i * k), reinterpret_cast<const float *>(bp + j * k), k,
                                              1, 0, reinterpret_cast<float *>(out), n, 1);
          }
        }
      });
    }
#endif
  }
  return 2;
}
