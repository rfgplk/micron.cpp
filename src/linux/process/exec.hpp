//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "process.hpp"

#include "../../string/format.hpp"
#include "../sys/spawn.hpp"

namespace micron
{

namespace __impl
{
// Duck supplies the complete command string including argv[0]. Split a private copy.
template<is_string A>
inline micron::vector<char *>
__command_argv(const char *path, A &buf)
{
  micron::vector<char *> argv;
  bool start = true;
  for ( usize i = 0; i < buf.size(); ++i ) {
    if ( buf[i] == ' ' || buf[i] == 0 ) {
      buf[i] = 0;
      start = true;
    } else if ( start ) {
      argv.push_back(&buf[i]);
      start = false;
    }
  }
  if ( argv.empty() ) argv.push_back(const_cast<char *>(path));
  argv.push_back(nullptr);
  return argv;
}

template<bool W>
inline status_t
__execute(const char *path, char *const *argv)
{
  status_t status;
  if ( micron::spawn(status.pid, path, argv, environ) ) exc<except::system_error>("micron process failed to start posix_spawn");
  return __finish_execute<W>(status);
}
};      // namespace __impl

// replace and execute

[[noreturn]] inline void
rexecute(uprocess_t &t)
{
  __impl::__replace_process(t);
}

// run process at path location specified by T
template<is_string T>
[[noreturn]] inline void
rexecute(const T &t)
{
  pid_t pid;
  char *argv[] = { const_cast<char *>(t.c_str()), nullptr };
  micron::inplace_spawn(pid, t.c_str(), argv, environ);
}

template<is_string T, is_string... R>
[[noreturn]] inline void
rexecute(const T &t, const R &...args)
{
  pid_t pid;
  char *argv[] = { const_cast<char *>(t.c_str()), const_cast<char *>(args.c_str())..., nullptr };
  micron::inplace_spawn(pid, t.c_str(), argv, environ);
}

// for passing a preprocessed string to be split up
template<is_string T, is_string A>
[[noreturn]] inline void
rexecute(const T &t, A &__argv)
{
  pid_t pid;
  auto buf = __argv;
  auto argv = __impl::__command_argv(t.c_str(), buf);
  micron::inplace_spawn(pid, t.c_str(), &argv[0], environ);
}

[[noreturn]] inline void
rexecute(const char *t)
{
  pid_t pid;
  char *argv[] = { const_cast<char *>(t), nullptr };
  micron::inplace_spawn(pid, t, argv, environ);
}

template<typename... R>
[[noreturn]] inline void
rexecute(const char *t, R *...args)
{
  pid_t pid;
  char *argv[] = { const_cast<char *>(t), const_cast<char *>(args)..., nullptr };
  micron::inplace_spawn(pid, t, argv, environ);
}

[[noreturn]] inline void
rexecute(const char *t, char **args)
{
  pid_t pid;
  micron::inplace_spawn(pid, t, args, environ);
}

// fork and execute

inline void
execute(uprocess_t &t)
{
  if ( micron::spawn(t) ) exc<except::system_error>("micron process failed to start posix_spawn");
}

// fork and run process at path location specified by T
template<bool W = exec_continue, is_string T>
status_t
execute(const T &t)
{
  char *argv[] = { const_cast<char *>(t.c_str()), nullptr };
  return __impl::__execute<W>(t.c_str(), argv);
}

// fork and run process at path location specified by T
template<bool W = exec_continue, is_string T, is_string... R>
status_t
execute(const T &t, const R &...args)
{
  char *argv[] = { const_cast<char *>(t.c_str()), const_cast<char *>(args.c_str())..., nullptr };
  return __impl::__execute<W>(t.c_str(), argv);
}

// for passing a preprocessed string to be split up
template<bool W = exec_continue, is_string T, is_string A>
status_t
execute(const T &t, A &__argv)
{
  auto buf = __argv;
  auto argv = __impl::__command_argv(t.c_str(), buf);
  return __impl::__execute<W>(t.c_str(), &argv[0]);
}

template<bool W = exec_continue>
status_t
execute(const char *t)
{
  char *argv[] = { const_cast<char *>(t), nullptr };
  return __impl::__execute<W>(t, argv);
}

template<bool W = exec_continue, typename... R>
status_t
execute(const char *t, R *...args)
{
  char *argv[] = { const_cast<char *>(t), const_cast<char *>(args)..., nullptr };
  return __impl::__execute<W>(t, argv);
}

template<bool W = exec_continue>
status_t
execute(const char *t, char **args)
{
  return __impl::__execute<W>(t, args);
}

};      // namespace micron
