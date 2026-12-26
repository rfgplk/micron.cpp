//  copyright since 2024 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file
#define POCKETFFT_CACHE_SIZE 8
#define POCKETFFT_NO_MULTITHREADING
#include "v_fft.hpp"
#include <pocketfft_hdronly.h>

template<typename F>
int
vs::benchmark<F>::run()
{
  namespace pf = pocketfft;
  pf::shape_t shape{ n }, axes{ 0 };
  pf::stride_t rs{ sizeof(F) }, cs{ sizeof(complex<F>) };
  if ( op == operation::fftw_hc || op == operation::fftw_inv ) return 2;
  if ( op == operation::square || op == operation::dht2d ) {
    rs[0] *= n;
    rs.push_back(sizeof(F));
    shape.push_back(n);
    axes.push_back(1);
    cs[0] *= n;
    cs.push_back(sizeof(complex<F>));
  }
  return measure([&] {
    if ( op == operation::r2c )
      pf::r2c(shape, rs, cs, 0, true, a, y, F(1));
    else if ( op == operation::c2r )
      pf::c2r(shape, cs, rs, 0, false, x, b, F(1));
    else if ( op == operation::dht2d )
      pf::r2r_genuine_fht(shape, rs, rs, axes, a, b, F(1));
    else if ( op == operation::dht )
      pf::r2r_separable_fht(shape, rs, rs, axes, a, b, F(1));
    else if ( op == operation::fftpack_hc || op == operation::fftpack_inv )
      pf::r2r_fftpack(shape, rs, rs, axes, op == operation::fftpack_hc, op == operation::fftpack_hc, a, b, F(1));
    else if ( op >= operation::dst1 )
      pf::dst(shape, rs, rs, axes, 1 + int(op) - int(operation::dst1), a, b, F(1), false);
    else if ( op >= operation::dct1 )
      pf::dct(shape, rs, rs, axes, 1 + int(op) - int(operation::dct1), a, b, F(1), false);
    else
      pf::c2c(shape, cs, cs, axes, op != operation::inverse, x, y, F(1));
    return true;
  });
}
