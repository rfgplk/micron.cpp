//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#if defined(MICRON_TEST_TLS_DSO)
#if defined(MICRON_TEST_TLS_PIC)
#include <micron/linux/elf/tls.hpp>
auto *volatile keep_micron_resolver = &__tls_get_addr;
#endif

extern "C" {
thread_local int hosted_value = 72;

int *
hosted_address()
{
  return &hosted_value;
}
}
#else

#include <micron/dynamic.hpp>

extern "C" int *hosted_address();

int
main(int argc, char **argv)
{
  if ( argc != 2 ) return 6;
  int *native = hosted_address();
  if ( !native || *native != 72 ) return 6;
  *native = 73;

  auto module = micron::dynamic_open(argv[1]);
  auto get = micron::dynamic_sym_as<int *(*)()>(module, "hosted_address");
  if ( !get ) return 6;
  int *managed = get();
  if ( !managed || managed == native || *managed != 72 ) return 6;
  if ( micron::dynamic_sym(module, "hosted_value") != managed ) return 6;
  *managed = 74;
  if ( *hosted_address() != 73 || *get() != 74 ) return 6;
  auto *code = reinterpret_cast<addr_t *>(micron::elf::__page_floor(reinterpret_cast<uintptr_t>(get)));
  unsigned char resident = 0;
  if ( micron::mincore(code, 1, &resident) ) return 6;
  if ( !micron::dynamic_close(module) || *hosted_address() != 73 ) return 6;
  if ( micron::mincore(code, 1, &resident) != -ENOMEM ) return 6;
  micron::elf::__tls_release_thread();
  return 1;
}

#endif
