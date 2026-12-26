//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../syscall.hpp"
#include "../../types.hpp"

namespace micron::posix
{
// The top bits identify the version and index of each Capsicum rights word.
struct cap_rights_t {
  u64 words[2]{ 1ULL << 57, 1ULL << 58 };
};

inline long cap_enter() noexcept { return micron::syscall(SYS_cap_enter); }
inline long cap_getmode(unsigned &mode) noexcept { return micron::syscall(SYS_cap_getmode, &mode); }
inline long cap_rights_get(int fd, cap_rights_t &rights) noexcept { return micron::syscall(SYS___cap_rights_get, 0, fd, &rights); }
inline long cap_rights_limit(int fd, const cap_rights_t &rights) noexcept { return micron::syscall(SYS_cap_rights_limit, fd, &rights); }
}      // namespace micron::posix
