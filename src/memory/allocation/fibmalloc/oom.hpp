// Copyright (c) 2025 David Lucius Severus
//
// Permission is hereby granted, free of charge, to any person obtaining
// a copy of this software and associated documentation files (the
// "Software"), to deal in the Software without restriction, including
// without limitation the rights to use, copy, modify, merge, publish,
// distribute, sublicense, and/or sell copies of the Software, and to
// permit persons to whom the Software is furnished to do so, subject to
// the following conditions:
//
// The above copyright notice and this permission notice shall be
// included in all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
// EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
// NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
// LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
// OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
// WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

#pragma once

#include "config.hpp"
#if defined(__micron_os_bsd)
#include "../../../bsd/sys/sysinfo.hpp"
#else
#include "../../../linux/sys/sysinfo.hpp"
#endif

namespace abc
{

inline auto
check_oom(void) -> bool
{
  if constexpr ( __default_oom_enable ) {
    if ( ++__oom_budget < __default_oom_check_interval ) [[likely]]
      return false;
    __oom_budget = 0;
    micron::resources rs;
    const float fraction = static_cast<float>(rs.free_memory) / static_cast<float>(rs.total_memory);
    if ( fraction <= __default_oom_limit_error ) {
      return true;
    } else if ( fraction <= __default_oom_limit_warn ) {
      // NOTE: crossing the warning threshold alone still allows the allocation
      return false;
    }
  }
  return false;
}

};      // namespace abc
