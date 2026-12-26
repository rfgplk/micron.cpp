//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#define POCKETFFT_CACHE_SIZE 8
#define POCKETFFT_NO_MULTITHREADING
#include <pocketfft_hdronly.h>
#include "v_fft.hpp"

template<typename F>
int
vs::benchmark<F>::run()
{
  namespace pf = pocketfft;
  pf::shape_t shape{ n }, axes{ 0 };
  pf::stride_t rs{ sizeof(F) }, cs{ sizeof(complex<F>) };
  if ( op == operation::square ) {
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
    else if ( op >= operation::dst2 )
      pf::dst(shape, rs, rs, axes, 2 + int(op) - int(operation::dst2), a, b, F(1), false);
    else if ( op >= operation::dct2 )
      pf::dct(shape, rs, rs, axes, 2 + int(op) - int(operation::dct2), a, b, F(1), false);
    else
      pf::c2c(shape, cs, cs, axes, op != operation::inverse, x, y, F(1));
    return true;
  });
}
