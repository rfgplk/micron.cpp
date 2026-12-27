//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/version.hpp"

#if (defined(__micron_os_linux) + defined(__micron_os_metal) + defined(__micron_os_wasm)) != 1
#error "expected one kernel target"
#endif

static_assert(__micron_width == 8 * sizeof(void *));

#if defined(__micron_arch_wasm32) || defined(MICRON_PORT_METAL)
static_assert(MICRON_KERNEL_TYPE == kernel_none && __builtin_strcmp(MICRON_KERNEL_NAME, "none") == 0);
#if defined(__micron_os_posix) || defined(__micron_os_bsd) || defined(__micron_os_linux)
#error "native kernel selected for a target without a kernel"
#endif
#if defined(MICRON_PORT_METAL) != defined(__micron_os_metal) || defined(__micron_arch_wasm32) != defined(__micron_os_wasm)
#error "unexpected kernel-free target"
#endif
#else
static_assert(MICRON_KERNEL_TYPE == kernel_linux && __builtin_strcmp(MICRON_KERNEL_NAME, "Linux") == 0);
#if !defined(__micron_os_posix) || !defined(__micron_os_linux) || defined(__micron_os_bsd)
#error "unexpected kernel for this branch"
#endif
#endif

int
main()
{
  return 1;
}
