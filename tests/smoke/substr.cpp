//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/string/string.hpp"
#include "../../src/vector/fvector.hpp"
#include "../snowball/snowball.hpp"

int
main()
{
  sb::test_case("stored substrings survive a change to the original string");
  mc::string str{ "Hello World Hello World !" };
  mc::fvector<mc::string> parts;
  parts.push_back(str.substr(5, 10));
  parts.push_back(str.substr(6, 11));
  str[6] = 'w';
  sb::require(parts.size() == 2);
  sb::require(parts[0] == " World Hel");
  sb::require(parts[1] == "World Hello");
  sb::end_test_case();
  return 1;
}
