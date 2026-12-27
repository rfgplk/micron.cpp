//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../errno.hpp"
#include "../../syscall.hpp"
#include "../../types.hpp"

namespace micron::posix
{
// The top bits identify the version and index of each Capsicum rights word.
struct cap_rights_t {
  u64 words[2]{ 1ULL << 57, 1ULL << 58 };
};

inline long cap_enter() noexcept { return -error::op_not_supported; }
inline long cap_getmode(unsigned &) noexcept { return -error::op_not_supported; }
inline long cap_rights_get(int, cap_rights_t &) noexcept { return -error::op_not_supported; }
inline long cap_rights_limit(int, const cap_rights_t &) noexcept { return -error::op_not_supported; }
}      // namespace micron::posix
