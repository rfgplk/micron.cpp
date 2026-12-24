//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include <micron/bits/__eh.hpp>

#if defined(__micron_eh) && !defined(__micron_arch_wasm32)
#include <micron/except.hpp>

extern "C" [[noreturn]] void
__cxa_throw_bad_array_new_length()
{
  micron::exc<micron::except::length_error>("array length exceeds the native allocation limit");
}
#endif
