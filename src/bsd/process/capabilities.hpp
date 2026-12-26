//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../sys/capabilities.hpp"

namespace micron
{
enum class cap : u64 {
  read = 1, write = 2, seek = 12, mmap = 16, fexecve = 128, lookup = 0x400, fstat = 0x80000
};

struct ucap_set_t {
  int fd = -1;
  posix::cap_rights_t rights{};
  bool enter = false;

  constexpr ucap_set_t &
  allow(cap right) noexcept
  {
    rights.words[0] |= static_cast<u64>(right);
    return *this;
  }
};

template<typename T>
concept is_cap_set = requires(const T &t) { t.fd; t.rights.words; t.enter; };

template<is_cap_set T>
inline int
apply_caps_child(const T &caps) noexcept
{
  if ( caps.fd >= 0 ) {
    const long r = posix::cap_rights_limit(caps.fd, caps.rights);
    if ( r < 0 ) return static_cast<int>(r);
  }
  return caps.enter ? static_cast<int>(posix::cap_enter()) : 0;
}
}      // namespace micron
