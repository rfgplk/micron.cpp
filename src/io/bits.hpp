//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../concepts.hpp"
#include "../errno.hpp"
#include "../memory/addr.hpp"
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

template<bool Write, typename T>
inline void *
__io_storage(T &buf, usize len)
{
  using U = micron::remove_cv_t<T>;
  if constexpr ( !Write && micron::is_const_v<micron::remove_pointer_t<T>> ) return nullptr;
  if constexpr ( is_iterable_container<U> ) {
    if constexpr ( !is_contiguous_container<U> || !micron::is_trivially_copyable_v<typename U::value_type> ) return nullptr;
    if constexpr ( !Write && micron::is_const_v<micron::remove_pointer_t<decltype(buf.data())>> ) return nullptr;
    const usize bytes = Write ? buf.size() * sizeof(typename U::value_type) : __read_capacity(buf);
    return len <= bytes ? micron::voidify(buf.data()) : nullptr;
  } else if constexpr ( micron::is_null_pointer_v<U> ) {
    return nullptr;
  } else if constexpr ( micron::is_array_v<U> ) {
    return len <= sizeof(U) ? micron::voidify(buf) : nullptr;
  } else if constexpr ( requires { micron::voidify(buf); } ) {
    return micron::voidify(buf);
  } else {
    static_assert(micron::is_trivially_copyable_v<U>);
    return len <= sizeof(U) ? micron::voidify(micron::addressof(buf)) : nullptr;
  }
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
