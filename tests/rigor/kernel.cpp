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

static_assert(ki::__parse_release("15.2-RELEASE-p1") == kn::ver(15, 2));
static_assert(ki::__parse_release("16.0-CURRENT") == kn::ver(16));
static_assert(ki::__parse_release("bad") == 0);
static_assert(ki::__bucket(kn::ver(14)) == kn::floor_version);
static_assert(kn::ver(256, 256, 256) == kn::ver(255, 255, 255));

int
main()
{
  sb::test_case("kernel release agrees with kern.osreldate");
  const auto release = micron::posix::sysctl_value<int>("kern.osreldate");
  sb::require_true(release >= 1405000);
  const auto version = kn::ver(release / 100000, (release / 1000) % 100);
  sb::require_true(version >= kn::baseline);
  sb::require_true(kn::version() == ki::__bucket(version));
  sb::require_true(kn::has(kn::baseline) && kn::since(14, 5));
  sb::require_true(!kn::since(kn::version() + 1));
  sb::end_test_case();
  return 1;
}
