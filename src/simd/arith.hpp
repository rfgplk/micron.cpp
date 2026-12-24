//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "simd.hpp"

#if defined(__micron_arm_neon) && defined(__micron_arch_arm64)
#include "arch/arith_arm64.hpp"
#elif defined(__micron_arm_neon) && defined(__micron_arch_arm32)
#include "arch/arith_arm32.hpp"
#elif defined(__micron_x86_sse2)
#include "arch/arith_amd64.hpp"
#endif
