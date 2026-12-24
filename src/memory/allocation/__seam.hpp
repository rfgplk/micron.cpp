//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../types.hpp"

namespace micron
{
// Standalone cmemory users have no allocator to query.
[[gnu::weak, gnu::visibility("hidden")]] bool __heap_range(const void *, usize) noexcept;

inline bool
__heap_owns(const void *p) noexcept
{
  return __heap_range && __heap_range(p, 1);
}
};      // namespace micron
