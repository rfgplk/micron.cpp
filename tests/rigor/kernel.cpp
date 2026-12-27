//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../snowball/snowball.hpp"

#include "../../src/kernel.hpp"
#include "../../src/bsd/sysctl.hpp"

namespace kn = micron::kernel;
namespace ki = micron::kernel::__impl;

static_assert(ki::__parse_release("11.1") == kn::ver(11, 1));
static_assert(ki::__parse_release("11.99.2") == kn::ver(11, 99, 2));
static_assert(ki::__parse_release("bad") == 0);
static_assert(ki::__bucket(kn::ver(10)) == kn::floor_version);
static_assert(kn::ver(256, 256, 256) == kn::ver(255, 255, 255));

int
main()
{
  sb::test_case("kernel release agrees with kern.osrevision");
  const auto release = micron::posix::sysctl_value<int>("kern.osrevision");
  sb::require_true(release >= 1101000000);
  const auto version = kn::ver(release / 100000000, (release / 1000000) % 100);
  sb::require_true(kn::version() == ki::__bucket(version));
  sb::require_true(kn::has(kn::baseline) && kn::since(11, 1));
  sb::require_true(!kn::since(kn::version() + 1));
  sb::end_test_case();
  return 1;
}
