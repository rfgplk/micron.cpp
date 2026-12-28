#pragma once

#include <micron/linux/process/wait.hpp>

namespace recipes::gnu
{
inline constexpr int
verdict_of(int status)
{
  if ( mc::wifsignaled(status) )
    return 128 + mc::wtermsig(status);
  return mc::wifexited(status) ? mc::wexitstatus(status) : 1;
}

inline constexpr int
verdict_of(const mc::status_t &s)
{
  return verdict_of(s.status);
}

inline mc::status_t
collect(mc::status_t s)
{
  if ( s.pid <= 0 || mc::waitpid(s) != s.pid )
    s.status = mc::w_exitcode(1, 0);
  return s;
}
}
