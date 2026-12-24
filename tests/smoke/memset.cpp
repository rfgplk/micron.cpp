//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/memory/memory.hpp"
#include "../snowball/snowball.hpp"

int
main()
{
  sb::test_case("a 64 byte fill leaves the adjoining bytes intact");
  alignas(64) byte buf[192]{};
  mc::memset_64b(buf + 64, 6);
  for ( usize i = 0; i < sizeof(buf); ++i ) sb::require(buf[i] == (i >= 64 && i < 128 ? 6 : 0));
  sb::end_test_case();
  return 1;
}
