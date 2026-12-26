//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../algorithm/memory.hpp"
#include "../slice.hpp"
#include "../string/strings.hpp"
#include "../types.hpp"
#include "io.hpp"
#include "stdout.hpp"

namespace micron
{
namespace io
{

template<is_string S = micron::string, char C = '\n'>
inline bool
__read_from(S &buf, const fd_t &handle)
{
  if ( handle.has_error() or !handle.open() ) return false;
  constexpr usize __heap_cap = 16u * 1024u * 1024u;
  usize needle = 0;
  for ( ;; ) {
    if constexpr ( requires { requires micron::is_same_v<typename S::memory_type, stack_tag>; } ) {
      if ( buf.size() + 1 >= buf.max_size() ) break;
    } else {
      if ( needle >= __heap_cap ) break;
    }
    char ch = 0;
    max_t r = io::fget_byte(&ch, handle);
    if ( r == -error::interrupted ) continue;
    if ( r < 0 ) return false;
    if ( r == 0 ) break;
    buf.push_back(ch);
    if ( ch == C ) break;
    needle++;
  }
  return true;
}

inline void
copy_to(const fd_t &handle)
{
  if ( stdin.invalid() || handle.invalid() || handle == stdin ) {
    set_errno(handle == stdin ? error::invalid_arg : error::bad_file_number);
    return;
  }
  byte chunk[4096];
  for ( ;; ) {
    const max_t n = posix::read(stdin.fd, chunk, sizeof(chunk));
    if ( n == -error::interrupted ) continue;
    if ( n <= 0 ) {
      if ( n < 0 ) set_errno(static_cast<i32>(-n));
      return;
    }
    const max_t written = __fwrite_bytes(chunk, static_cast<usize>(n), handle);
    if ( written < 0 ) {
      set_errno(static_cast<i32>(-written));
      return;
    }
  }
}
};      // namespace io

// functions intended for reading from the terminal and retrieving the data
template<is_string S = micron::string, bool Echo = false>
void
terminal(S &bf)
{
  if ( !io::__read_from<S, '\n'>(bf, micron::io::stdin) ) exc<except::io_error>("from_terminal(): failed to read from stream.");
  if constexpr ( Echo ) io::println(bf);
}

template<is_string S = micron::string, char End = '\n'>
void
from_terminal(S &bf)
{
  if ( !io::__read_from<S, End>(bf, micron::io::stdin) ) exc<except::io_error>("from_terminal(): failed to read from stream.");
}

template<is_string S = micron::string, char End = '\n'>
S
from_terminal(void)
{
  S bf{};
  if ( !io::__read_from<S, End>(bf, micron::io::stdin) ) exc<except::io_error>("from_terminal(): failed to read from stream.");
  return bf;
}

template<is_string S = micron::string, bool Echo = false>
S
terminal(void)
{
  S bf;
  if ( !io::__read_from<S, '\n'>(bf, micron::io::stdin) ) exc<except::io_error>("from_terminal(): failed to read from stream.");
  if constexpr ( Echo ) io::println(bf);
  return bf;
}

};      // namespace micron
