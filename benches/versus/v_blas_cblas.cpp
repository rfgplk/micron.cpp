//  copyright since 2024 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file
#include "v_blas.hpp"
#include <cblas.h>

template<typename T>
int
vs::benchmark<T>::run()
{
  auto select = [](auto single, auto dbl) {
    if constexpr ( sizeof(T) == 4 )
      return single;
    else
      return dbl;
  };
  if ( is("dot") || is("dot2") ) {
    int inc = is("dot2") ? 2 : 1;
    return measure(&result, 1, [&] { result = select(cblas_sdot, cblas_ddot)(n, a, inc, b, inc); });
  }
  if ( is("axpy") ) return measure(b, n, [&] { select(cblas_saxpy, cblas_daxpy)(n, T(0.5), a, 1, b, 1); });
  if ( is("scal") ) return measure(a, n, [&] { select(cblas_sscal, cblas_dscal)(n, T(0.999999), a, 1); });
  if ( is("copy") ) return measure(b, n, [&] { select(cblas_scopy, cblas_dcopy)(n, a, 1, b, 1); });
  if ( is("asum") ) return measure(&result, 1, [&] { result = select(cblas_sasum, cblas_dasum)(n, a, 1); });
  if ( is("iamax") ) return measure(&result, 1, [&] { result = T(select(cblas_isamax, cblas_idamax)(n, a, 1)); });
  if ( is("nrm2") ) return measure(&result, 1, [&] { result = select(cblas_snrm2, cblas_dnrm2)(n, a, 1); });

  constexpr auto row = CblasRowMajor;
  constexpr auto lower = CblasLower;
  constexpr auto no = CblasNoTrans;
  if ( is("gemv_n") || is("gemv_t") ) {
    auto tr = is("gemv_t") ? CblasTrans : no;
    return measure(c, tr == no ? m : n, [&] { select(cblas_sgemv, cblas_dgemv)(row, tr, m, n, T(1), a, n, b, 1, T(0), c, 1); });
  }
  if ( is("ger") ) return measure(a, m * n, [&] { select(cblas_sger, cblas_dger)(row, m, n, T(0.5), b, 1, c, 1, a, n); });
  if ( is("symv") ) return measure(c, n, [&] { select(cblas_ssymv, cblas_dsymv)(row, lower, n, T(1), a, n, b, 1, T(0), c, 1); });
  if ( is("trsv") ) return measure(b, n, [&] { select(cblas_strsv, cblas_dtrsv)(row, lower, no, CblasNonUnit, n, a, n, b, 1); });

  if ( is("syrk") ) return measure(c, n * n, [&] { select(cblas_ssyrk, cblas_dsyrk)(row, lower, no, n, k, T(1), a, k, T(0), c, n); });
  if ( is("syr2k") )
    return measure(c, n * n, [&] { select(cblas_ssyr2k, cblas_dsyr2k)(row, lower, no, n, k, T(1), a, k, b, k, T(0), c, n); });
  if ( is("symm") )
    return measure(c, m * n, [&] { select(cblas_ssymm, cblas_dsymm)(row, CblasLeft, lower, m, n, T(1), a, m, b, n, T(0), c, n); });
  if ( is("trmm") )
    return measure(b, m * n, [&] { select(cblas_strmm, cblas_dtrmm)(row, CblasLeft, lower, no, CblasNonUnit, m, n, T(1), a, m, b, n); });
  if ( is("trsm") )
    return measure(b, m * n, [&] { select(cblas_strsm, cblas_dtrsm)(row, CblasLeft, lower, no, CblasNonUnit, m, n, T(1), a, m, b, n); });

  if ( !is("nn") && !is("nt") && !is("tn") && !is("tt") && !is("beta") && !is("col") ) return 2;
  bool col = is("col"), ta = is("tn") || is("tt"), tb = is("nt") || is("tt");
  T alpha = is("beta") ? T(0.75) : T(1), beta = is("beta") ? T(-0.5) : T(0);
  return measure(c, m * n, [&] {
    select(cblas_sgemm, cblas_dgemm)(col ? CblasColMajor : row, ta ? CblasTrans : no, tb ? CblasTrans : no, m, n, k, alpha, a,
                                     col || ta ? m : k, b, col || tb ? k : n, beta, c, col ? m : n);
  });
}
