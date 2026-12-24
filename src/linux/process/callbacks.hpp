//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../thread/callbacks.hpp"

namespace micron
{

// The process and thread entry points share one bounded callback stack.
inline int
__default_callback(void)
{
  return __default_callback(nullptr);
}

inline int
__default_daemon_callback(void)
{
  return __default_daemon_callback(nullptr);
}

[[noreturn]] inline int
__default_stop_callback(void)
{
  micron::syscall(SYS_exit_group, 1);
  __builtin_unreachable();
}

inline int
__default_sleep_callback(void)
{
  return __default_sleep_callback(nullptr);
}

};      // namespace micron
