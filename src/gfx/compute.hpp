//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "../types.hpp"

namespace micron::gfx
{
struct compute_adapter {
  char name[256]{};
  bool gpu{};
};

struct compute_grid {
  u32 groups{};
  u32 local{};
  usize bytes[4]{};

  constexpr u32
  count() const noexcept
  {
    if ( !groups || !local || !bytes[0] ) return 0;
    u32 n = 0;
    for ( u32 j = 0; j < 4; ++j ) {
      if ( !bytes[j] ) continue;
      if ( j != n ) return 0;
      ++n;
    }
    return n;
  }
};
};      // namespace micron::gfx
