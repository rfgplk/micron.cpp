//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "bits/__arch.hpp"
#if defined(__micron_arch_wasm32)
#error "micron: FreeBSD security controls are unavailable in WebAssembly"
#else
#include "bsd/process/capabilities.hpp"

namespace micron::sec
{
using posix::cap_enter;
using posix::cap_getmode;
using posix::cap_rights_get;
using posix::cap_rights_limit;
using posix::cap_rights_t;
}      // namespace micron::sec
#endif
