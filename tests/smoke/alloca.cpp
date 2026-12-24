//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/memory/actions.hpp"
#include "../snowball/snowball.hpp"

int
main()
{
  sb::test_case("alloca counts elements and balloca counts bytes");
  volatile int *values = alloca(250, int);
  volatile byte *bytes = balloca(250, byte);
  for ( int i = 0; i < 250; ++i ) {
    values[i] = i * 7;
    bytes[i] = static_cast<byte>(249 - i);
  }
  for ( int i = 0; i < 250; ++i ) {
    sb::require(values[i] == i * 7);
    sb::require(bytes[i] == 249 - i);
  }
  sb::end_test_case();
  return 1;
}
