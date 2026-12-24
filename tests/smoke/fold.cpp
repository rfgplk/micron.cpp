//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/algorithm/fold.hpp"
#include "../../src/vector/vector.hpp"
#include "../snowball/snowball.hpp"

int
main()
{
  sb::test_case("fold visits elements in order and respects the initial value and limit");
  const mc::vector<u64> digits{ 1, 2, 3, 4 };
  const auto append = [](u64 value, const u64 *digit) { return 10 * value + *digit; };
  sb::require(mc::fold(digits, 5ULL, append) == 51234);
  sb::require(mc::fold_left(digits, 0ULL, append, 3) == 123);
  sb::require(mc::fold_left(digits.begin(), digits.begin(), 9ULL, append) == 9);
  sb::end_test_case();
  return 1;
}
