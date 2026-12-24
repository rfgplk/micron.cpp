//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

// Use -k with a single thread and no registered destructors. Eight iterations
// exceed the number of GDT TLS slots Linux allows to one i386 thread.
#include "../../start/__stack.hpp"
#include "../../start/__tls.hpp"

thread_local volatile int sample = 45;

extern "C" int
main(int, char **, char **envp)
{
  alignas(4096) char name[4097];
  name[4095] = 'x';
  name[4096] = 0;
  const micron::auxv_t test[] = { { micron::at_pagesz, 4096 }, { micron::at_execfn, reinterpret_cast<uintptr_t>(name + 4095) }, {} };
  micron::__stack_init(test);
  const auto stack = micron::__micron_main_stack;
  if ( reinterpret_cast<uintptr_t>(stack.start) + stack.size != reinterpret_cast<uintptr_t>(name) + 8192 ) micron::sys_group_exit(6);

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
