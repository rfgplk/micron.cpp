//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../src/cmalloc.hpp"

namespace
{
#if defined(MICRON_MALLOC_IMPL_LEGACY)
constexpr char allocator_name[] = "abcmalloc";
#else
constexpr char allocator_name[] = "fibmalloc";
#endif
}      // namespace
