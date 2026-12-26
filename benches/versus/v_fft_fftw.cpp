//  copyright since 2024 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file
#include "v_fft.hpp"
#include <fftw3.h>

template<typename F>
int
vs::benchmark<F>::run()
{
  if ( op >= operation::fftpack_hc ) return 2;
  auto bench = [&](auto dft, auto r2c, auto c2r, auto r2r, auto execute, auto destroy) {
    using pair = F[2];
    auto *in = reinterpret_cast<pair *>(x), *out = reinterpret_cast<pair *>(y);
    constexpr unsigned flags = FFTW_ESTIMATE | FFTW_PRESERVE_INPUT;
    int dims[] = { int(n), int(n) };
    auto prepare = [&] {
      if ( op == operation::r2c ) return r2c(n, a, out, flags);
      if ( op == operation::c2r ) return c2r(n, in, b, flags);
      if ( op >= operation::dct1 ) {
        constexpr fftw_r2r_kind kinds[] = { FFTW_REDFT00, FFTW_REDFT10, FFTW_REDFT01, FFTW_REDFT11, FFTW_RODFT00, FFTW_RODFT10,
                                            FFTW_RODFT01, FFTW_RODFT11, FFTW_DHT,     FFTW_R2HC,    FFTW_HC2R };
        return r2r(n, a, b, kinds[unsigned(op) - unsigned(operation::dct1)], flags);
      }
      return dft(op == operation::square ? 2 : 1, dims, in, out, op == operation::inverse ? FFTW_BACKWARD : FFTW_FORWARD, flags);
    };
    auto plan = prepare();
    if ( !plan ) return 1;
    int status = measure([&] {
      execute(plan);
      return true;
    });
    destroy(plan);
    return status;
  };
  if constexpr ( sizeof(F) == 4 )
    return bench(fftwf_plan_dft, fftwf_plan_dft_r2c_1d, fftwf_plan_dft_c2r_1d, fftwf_plan_r2r_1d, fftwf_execute, fftwf_destroy_plan);
  else
    return bench(fftw_plan_dft, fftw_plan_dft_r2c_1d, fftw_plan_dft_c2r_1d, fftw_plan_r2r_1d, fftw_execute, fftw_destroy_plan);
}
