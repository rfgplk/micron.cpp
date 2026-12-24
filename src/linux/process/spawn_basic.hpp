//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/__abc_mt.hpp"

#include "../../types.hpp"
#include "../io/sys.hpp"
#include "../sys/spawn.hpp"
#include "fork.hpp"
#include "wait.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// plain spawn
//
// pipe2(O_CLOEXEC) -> fork -> execve

namespace micron
{

namespace __impl
{
inline int
__dup_cloexec(int fd, int minimum)
{
  constexpr int dupfd_cloexec = 1030;      // F_DUPFD_CLOEXEC
  return posix::fcntl(fd, dupfd_cloexec, minimum);
}

// An action must never close, overwrite or accidentally inherit the reporting pipe.
inline int
__spawn_pipe(int (&fds)[2], const posix::spawn_file_actions_t *fa)
{
  if ( fa && !posix::__valid_actions(*fa) ) return -error::invalid_arg;
  int r = micron::pipe2(fds, posix::o_cloexec);
  if ( r < 0 || !fa ) return r;
  for ( int i = 0; i < fa->used; ++i ) {
    const auto &a = fa->__actions[i];
    if ( a.fd != fds[1] && (a.type != posix::SPAWN_ACTION_DUP2 || a.newfd != fds[1]) ) continue;
    int next = __dup_cloexec(fds[1], fds[1] + 1);
    micron::close(fds[1]);
    if ( next < 0 ) {
      micron::close(fds[0]);
      return next;
    }
    fds[1] = next;
    i = -1;
  }
  return 0;
}

// A successful exec closes the writer atomically. A failed child sends one int.
inline int
__spawn_finish(pid_t &pid, pid_t child, int (&fds)[2])
{
  micron::close(fds[1]);
  if ( child < 0 ) {
    micron::close(fds[0]);
    return micron::syscall_errno(child);
  }
  int err = 0;
  max_t n;
  do {
    n = micron::read(fds[0], &err, sizeof(err));
  } while ( n == -error::interrupted );
  micron::close(fds[0]);
  if ( n == 0 ) {
    pid = child;
    return 0;
  }
  if ( n != static_cast<max_t>(sizeof(err)) ) {
    err = n < 0 ? micron::syscall_errno(n) : error::io_error;
    posix::kill(child, posix::sig_kill);
  }
  micron::wait4(child, nullptr, 0, nullptr);
  return err;
}
};      // namespace __impl

// spawn returns positive errno. Only publish a PID on success.
inline int
__spawn(pid_t &pid, const char *__restrict path, char *const *argv, char *const *envp)
{
  int pipefd[2];
  int pr = __impl::__spawn_pipe(pipefd, nullptr);
  if ( pr < 0 ) return micron::syscall_errno(pr);
  const pid_t child = micron::try_fork();
  if ( child == 0 ) {
    micron::close(pipefd[0]);
    posix::spawn_ctx ctx{ path, argv, envp, nullptr, nullptr, pipefd[1] };
    posix::spawn_process(ctx);
  }
  return __impl::__spawn_finish(pid, child, pipefd);
}

inline int
spawn(pid_t &pid, const char *__restrict path, char *const *argv, char *const *envp)
{
  return __spawn(pid, path, argv, envp);
}

};      // namespace micron
