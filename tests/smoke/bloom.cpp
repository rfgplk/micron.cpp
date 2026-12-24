//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/heap/bloom.hpp"
#include "../snowball/snowball.hpp"

int
main()
{
  sb::test_case("bloom filter starts empty and retains every inserted key");
  mc::bloom_filter<u32, 4096> filter;
  sb::require(!filter.contains(0));
  for ( u32 i = 0; i < 512; ++i ) filter.insert(i * 19);
  for ( u32 i = 0; i < 512; ++i ) sb::require(filter.contains(i * 19));
  sb::end_test_case();
  return 1;
}
