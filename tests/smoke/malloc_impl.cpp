//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../../src/alloc.hpp"
#include "../../src/new.hpp"

#if defined(MICRON_MALLOC_IMPL_LEGACY)
static_assert(abc::abc_inspect_magic == 0x49434241u);      // ABCI
#else
static_assert(abc::abc_inspect_magic == 0x49424946u);      // FIBI
#endif

int
main()
{
  byte *p = micron::alloc<byte>(96);
  auto *q = static_cast<byte *>(::malloc(4096));
  auto *r = new byte[128];
  if ( !p || !q || !r ) return 6;
#if defined(__micron_abcmalloc_std_backend)
  if ( abc::query_size(p) < 96 || abc::query_size(q) < 4096 || abc::query_size(r) < 128 ) return 6;
  if ( !micron::__heap_owns(p + 95) || !micron::__heap_owns(q + 4095) || !micron::__heap_owns(r + 127) ) return 6;
#endif
  micron::free(p);
  ::free(q);
  delete[] r;
  return 1;
}
