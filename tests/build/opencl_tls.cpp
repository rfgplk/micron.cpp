//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../../start/__tls.hpp"
#include <micron/opencl/registry.hpp>
#include "../snowball/snowball.hpp"

extern "C" const char *__progname;
extern "C" char **environ;

thread_local volatile unsigned sample = 45;
thread_local volatile unsigned zero;

extern "C" int
main(int, char **, char **envp)
{
  namespace cl = micron::cl::api;
  if ( !__progname || !*__progname || environ != envp ) return 7;
  while ( *envp ) ++envp;
  const auto *auxv = reinterpret_cast<const micron::auxv_t *>(envp + 1);
  if ( !micron::__auxv_lookup(auxv, micron::at_base) || micron::__micron_main_tls.base ) return 2;
  if ( sample != 45 || zero != 0 ) return 3;
  sample = 91;
  zero = 12;
  for ( unsigned i = 0; i < 3; ++i ) {
    cl::cl_uint count = 0;
    const auto status = cl::clGetPlatformIDs(0, nullptr, &count);
    if ( status != cl::value::cl_platform_not_found_khr && (status != cl::value::cl_success || !count) ) return 4;
    micron::__tls_destroy();
    micron::__tls_init(auxv);
    if ( micron::__micron_main_tls.base || sample != 91 || zero != 12 ) return 5;
  }
  sb::print("opencl loader preserved main thread tls");
  return 1;
}
