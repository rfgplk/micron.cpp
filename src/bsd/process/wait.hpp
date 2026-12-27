//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../errno.hpp"
#include "../../syscall.hpp"
#include "../sys/resource.hpp"
#include "../sys/signal.hpp"

namespace micron
{
constexpr static const int wnohang = 0x00000001;
constexpr static const int wuntraced = 0x00000002;
constexpr static const int wcontinued = 16;

constexpr static const int wexited = 32;
constexpr static const int wstopped = wuntraced;
constexpr static const int wnowait = 0x10000;

constexpr int
wexitstatus(int status) noexcept
{
  return (status >> 8) & 0xff;
}

constexpr int
wtermsig(int status) noexcept
{
  return status & 0x7f;
}

constexpr int
wstopsig(int status) noexcept
{
  return wexitstatus(status);
}

constexpr bool
wifexited(int status) noexcept
{
  return wtermsig(status) == 0;
}

constexpr bool
wifsignaled(int status) noexcept
{
  return wtermsig(status) != 0 && wtermsig(status) != 0x7f;
}

constexpr bool
wifstopped(int status) noexcept
{
  return status != 0xffff && wtermsig(status) == 0x7f;
}

constexpr bool
wifcontinued(int status) noexcept
{
  return status == 0xffff;
}

constexpr bool
wcoredump(int status) noexcept
{
  return (status & 0x80) != 0;
}

constexpr int
w_exitcode(int ret, int sig) noexcept
{
  return (ret << 8) | sig;
}

constexpr int
w_stopcode(int sig) noexcept
{
  return (sig << 8) | 0x7f;
}

struct status_t {
  posix::pid_t pid;
  int status;
  ~status_t() = default;

  status_t(void) : pid(0), status(0) { }

  status_t(const status_t &) = default;
  status_t(status_t &&) = default;
  status_t &operator=(const status_t &) = default;
  status_t &operator=(status_t &&) = default;
};

constexpr int
wexitstatus(status_t status) noexcept
{
  return wexitstatus(status.status);
}

constexpr int
wtermsig(status_t status) noexcept
{
  return status.status & 0x7f;
}

constexpr int
wstopsig(status_t status) noexcept
{
  return wexitstatus(status);
}

constexpr bool
wifexited(status_t status) noexcept
{
  return wtermsig(status) == 0;
}

constexpr bool
wifsignaled(status_t status) noexcept
{
  return wifsignaled(status.status);
}

constexpr bool
wifstopped(status_t status) noexcept
{
  return wifstopped(status.status);
}

constexpr bool
wifcontinued(status_t status) noexcept
{
  return status.status == 0xffff;
}

constexpr bool
wcoredump(status_t status) noexcept
{
  return (status.status & 0x80) != 0;
}

typedef enum {
  P_ALL = 0, P_PID = 1, P_PGID = 4
} idtype_t;

inline __attribute__((always_inline)) posix::pid_t
wait4(posix::pid_t pid, int *stat, int options, posix::rusage_t *usage)
{
  long r;
  do {
    r = micron::syscall(SYS___wait450, pid, stat, options, usage);
  } while ( r == -static_cast<long>(error::interrupted) );      // retry spurious EINTR (was a silent failure)
  return (posix::pid_t)r;
}

inline posix::pid_t
wait(int *status)
{
  return wait4(-1, status, 0, nullptr);
}

inline posix::pid_t
waitpid(posix::pid_t pid, int *status, int options)
{
  return wait4(pid, status, options, nullptr);
}

inline posix::pid_t
waitpid(status_t &status)
{
  return wait4(status.pid, &status.status, 0, nullptr);
}

inline auto
waitid(idtype_t idtype, posix::id_t id, posix::siginfo_t &info, int options)
{
  info = posix::siginfo_t{};
  long r;
  do {
    r = micron::syscall(SYS_wait6, idtype, id, nullptr, options, nullptr, &info);
  } while ( r == -static_cast<long>(error::interrupted) );      // retry spurious EINTR
  return r < 0 ? r : 0;
}

};      // namespace micron
