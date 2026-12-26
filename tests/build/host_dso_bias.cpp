//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

// Compile with -rdynamic -no-pie. The exported symbol is already a virtual address.
#include <micron/linux/dynamic.hpp>

extern "C" [[gnu::visibility("default")]] int
host_dso_probe()
{
  return 42;
}

int
main(int, char **argv)
{
  const auto *name = micron::elf::__path_basename(argv[0]);
  const auto *image = micron::elf::host_find(name);
  if ( !image || image->bias != 0 ) return 2;
  if ( micron::elf::host_resolve_sym("host_dso_probe") != reinterpret_cast<void *>(&host_dso_probe) ) return 3;
  micron::host_dso self(name);
  return self.sym_as<int (*)()>("host_dso_probe") == &host_dso_probe ? 1 : 6;
}
