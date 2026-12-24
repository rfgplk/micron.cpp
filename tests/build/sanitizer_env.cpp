//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/linux/process/environ.hpp"

static bool
ends_with(const char *text, const char *suffix)
{
  if ( !text ) return false;
  usize n = 0, m = 0;
  while ( text[n] ) ++n;
  while ( suffix[m] ) ++m;
  if ( n < m ) return false;
  for ( usize i = 0; i < m; ++i )
    if ( text[n - m + i] != suffix[i] ) return false;
  return true;
}

int
main()
{
  if ( !ends_with(micron::env_get("ASAN_OPTIONS"), "halt_on_error=1:exitcode=97") ) return 6;
  if ( !ends_with(micron::env_get("UBSAN_OPTIONS"), "halt_on_error=1:exitcode=97") ) return 6;
  if ( !ends_with(micron::env_get("LSAN_OPTIONS"), "exitcode=97") ) return 6;
  return 1;
}
