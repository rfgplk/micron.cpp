//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../concepts.hpp"
#include "../errno.hpp"
#include "../linux/io.hpp"

namespace micron
{

namespace io
{
using posix::fd_t;

// Syscall counts are bytes. Containers track elements and strings need a terminator.
template<typename T>
inline usize
__read_capacity(const T &buf)
{
  usize n;
  if constexpr ( requires { buf.max_size(); } )
    n = buf.max_size();
  else
    n = buf.size();
  if constexpr ( is_string<T> ) {
    if ( n ) --n;
  }
  return n * sizeof(typename T::value_type);
}

template<typename T>
inline max_t
__read_count(T &buf, max_t n)
{
  if constexpr ( requires { buf.set_size(usize{}); } ) {
    if ( n >= 0 ) buf.set_size(static_cast<usize>(n) / sizeof(typename T::value_type));
  }
  return n;
}

struct error_t {
  i32 code = 0;

  constexpr error_t() = default;

  constexpr explicit error_t(i32 e) : code(e < 0 ? static_cast<i32>(0u - static_cast<u32>(e)) : e) { }

  const char *
  message() const
  {
    return micron::error::get_errno(code);
  }

  constexpr explicit
  operator bool() const
  {
    return code != 0;
  }
};
};      // namespace io

};      // namespace micron
