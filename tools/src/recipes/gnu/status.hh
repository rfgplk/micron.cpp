//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "linux/process/wait.hpp"

namespace recipes::gnu
{

inline constexpr int
verdict_of(int status)
{
  if ( mc::wifsignaled(status) ) return 128 + mc::wtermsig(status);
  return mc::wifexited(status) ? mc::wexitstatus(status) : 127;
}

inline constexpr int
verdict_of(const mc::status_t &child)
{
  return verdict_of(child.status);
}

inline void
collect(mc::status_t &child)
{
  if ( child.pid <= 0 || mc::waitpid(child) != child.pid ) child.status = mc::w_exitcode(127, 0);
}

}
