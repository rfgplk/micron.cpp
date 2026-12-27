//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include <micron/types.hpp>

namespace
{
alignas(64) thread_local u64 value = 17;
thread_local byte zero[4097];

__attribute__((constructor)) void
init()
{
  ++value;
}
}      // namespace

int
main(int argc, char **argv)
{
  if ( argc < 1 || !argv[0] || argv[argc] ) return 2;
  if ( value != 17 || (reinterpret_cast<uintptr_t>(&value) & 63) || zero[4096] ) return 3;
  return 1;
}
