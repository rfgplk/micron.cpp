//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/port/pages.hpp"

#include "../snowball/snowball.hpp"

using sb::end_test_case;
using sb::require_true;
using sb::test_case;

int
main(void)
{
  test_case("resources reports a live memory snapshot");
  {
    const auto rs = micron::port::heap_extent();
    require_true(rs.total > 0);
    require_true(rs.free <= rs.total);
    sb::print("total=", rs.total, " free=", rs.free);
  }
  end_test_case();

  test_case("a second snapshot agrees on the invariants");
  {
    const auto a = micron::port::heap_extent();
    const auto b = micron::port::heap_extent();
    require_true(a.total == b.total);
    require_true(b.free <= b.total);
  }
  end_test_case();

  sb::print("=== ALL RESOURCES TESTS PASSED ===");
  return 1;
}
