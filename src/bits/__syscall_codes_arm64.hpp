//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "__syscall_codes_generic64.hpp"

template<__nr_t Base = 0> using arm64_syscalls = generic64_syscalls<Base>;
using arm64_native = arm64_syscalls<>;
