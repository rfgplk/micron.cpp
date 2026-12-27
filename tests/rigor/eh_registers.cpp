//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/types.hpp"
#include "../snowball/snowball.hpp"

#if defined(__micron_eh) && !defined(__micron_arch_wasm32)
#include "../../src/except.hpp"
extern "C" [[noreturn]] void __cxa_throw_bad_array_new_length();
#endif

#if defined(__micron_exceptions)
namespace
{
[[gnu::noinline]] void
throw_value(int value)
{
  throw value;
}

[[gnu::noinline]] bool
preserved(usize value, bool rethrow)
{
#if defined(__micron_arch_arm32)
  register usize held asm("r4") = value;
#else
  usize held = value;
#endif
  asm volatile("" : "+r"(held) : : "memory");
  int caught = 0;
  try {
    if ( rethrow ) {
      try {
        throw_value(99);
      } catch ( ... ) {
        throw;
      }
    } else
      throw_value(99);
  } catch ( int error ) {
    caught = error;
  }
  asm volatile("" : "+r"(held) : : "memory");
  return held == value && caught == 99;
}

[[gnu::noinline]] void
throw_with_arguments(usize *out, usize a, usize b, usize c, usize d, usize e)
{
  *out = a + b + c + d + e;
  throw 73;
}

[[gnu::noinline]] bool
stack_arguments()
{
  auto *volatile call = throw_with_arguments;
#if defined(__micron_arch_x86)
  usize previous = 0;
#endif
  for ( int i = 0; i < 8; ++i ) {
    usize result = 0;
    try {
      call(&result, 1, 2, 3, 4, 5);
      return false;
    } catch ( int error ) {
      if ( error != 73 || result != 15 ) return false;
#if defined(__micron_arch_x86)
      // a frame pointer can hide stack drift from the value checks
      usize stack;
      asm volatile("movl %%esp, %0" : "=r"(stack) : : "memory");
      if ( i && stack != previous ) return false;
      previous = stack;
#endif
    }
  }
  return true;
}
}      // namespace

int
main()
{
  sb::test_case("catch restores the caller stack after passing arguments");
  sb::require_true(stack_arguments());
  sb::end_test_case();
  sb::test_case("throw and catch preserve live callee-saved registers");
  for ( const usize value : { usize(1), usize(0x12345678), usize(0x7abcdef0), usize(0xffffffff) } )
    sb::require_true(preserved(value, false) && preserved(value, true));
  sb::end_test_case();
#if defined(__micron_eh) && !defined(__micron_arch_wasm32)
  sb::test_case("the native array length ABI raises a micron length error through the unwinder");
  u32 code = 0;
  try {
    __cxa_throw_bad_array_new_length();
  } catch ( const micron::except::length_error &error ) {
    code = error.which();
  }
  sb::require(code == micron::except::length_errno);
  sb::end_test_case();
#endif
  return 1;
}
#else
int
main()
{
  sb::skip("callee-saved exception registers require exception support");
  return 1;
}
#endif
