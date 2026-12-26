//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/sec.hpp"

void
capsicum(int fd)
{
  unsigned mode{};
  micron::sec::cap_rights_t rights{};
  (void)micron::sec::cap_getmode(mode);
  (void)micron::sec::cap_rights_get(fd, rights);
  (void)micron::sec::cap_rights_limit(fd, rights);
  (void)micron::sec::cap_enter();
}
