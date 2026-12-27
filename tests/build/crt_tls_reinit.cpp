//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

// Use -k with a single thread and no registered destructors.
#include "../../start/__stack.hpp"
#include "../../start/__tls.hpp"

thread_local volatile int sample = 45;

extern "C" int
main(int, char **, char **envp)
{
  constexpr uintptr_t top = sizeof(uintptr_t) == 4 ? 0x7fffe000u : 0x7fffffffe000ull;
  const micron::auxv_t test[] = { { micron::at_pagesz, 4096 }, { micron::at_usrstackbase, top }, {} };
  micron::__stack_init(test);
  const auto stack = micron::__micron_main_stack;
  if ( !stack.size || reinterpret_cast<uintptr_t>(stack.start) + stack.size != top ) micron::sys_group_exit(6);

  while ( *envp ) ++envp;
  const auto *auxv = reinterpret_cast<const micron::auxv_t *>(envp + 1);
  for ( unsigned i = 0; i < 8; ++i ) {
    sample = 0;
    micron::__tls_destroy();
    if ( micron::__micron_main_tls.base ) micron::sys_group_exit(6);
    micron::__tls_init(auxv);
    if ( sample != 45 ) micron::sys_group_exit(6);
  }
  micron::sys_group_exit(1);
}
