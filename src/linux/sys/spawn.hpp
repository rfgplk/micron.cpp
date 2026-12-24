
//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#pragma once

#include "system.hpp"

#include "../io.hpp"

#include "exec.hpp"

#include "signal.hpp"

namespace micron
{
constexpr static const int posix_spawn_resetids = 0x01;
constexpr static const int posix_spawn_setpgroup = 0x02;
constexpr static const int posix_spawn_setsigdef = 0x04;
constexpr static const int posix_spawn_setsigmask = 0x08;
constexpr static const int posix_spawn_setschedparam = 0x10;
constexpr static const int posix_spawn_setscheduler = 0x20;
constexpr static const int posix_spawn_usevfork = 0x40;
constexpr static const int posix_spawn_setsid = 0x80;
constexpr static const int posix_spawn_setcgroup = 0x100;

namespace posix
{

enum spawn_action_type { SPAWN_ACTION_OPEN, SPAWN_ACTION_CLOSE, SPAWN_ACTION_DUP2 };

struct spawn_action {
  int type;
  int fd;
  int newfd;
  const char *path;
  int oflag;
  mode_t mode;
};

struct spawnattr_t {
  short int __flags;
  posix::pid_t pgrp;
  sigset_t sd;
  sigset_t ss;
  struct sched_param __sp;
  int policy;
  int cgroup;
  int pad[15];
};

struct spawn_file_actions_t {
  int allocated;
  int used;
  struct spawn_action *__actions;
  int pad[16];
};

struct spawn_ctx {
  const char *path;
  char *const *argv;
  char *const *envp;
  const spawn_file_actions_t *fa;
  const spawnattr_t *attr;
  int errfd;
};

inline int
spawnattr_init(spawnattr_t &attr)
{
  attr.__flags = 0;
  attr.pgrp = 0;

  sigemptyset(attr.sd);
  sigemptyset(attr.ss);

  attr.__sp.sched_priority = 0;
  attr.policy = sched_other;

  attr.cgroup = -1;

  for ( int i = 0; i < 15; ++i ) attr.pad[i] = 0;

  return 0;
}

inline bool
__valid_actions(const spawn_file_actions_t &fa)
{
  return fa.used >= 0 && fa.used <= fa.allocated && (!fa.used || fa.__actions);
}

inline int
__apply_file_actions(const spawn_file_actions_t &fa)
{
  if ( !__valid_actions(fa) ) return -error::invalid_arg;
  for ( int i = 0; i < fa.used; ++i ) {
    const spawn_action &a = fa.__actions[i];
    if ( a.fd < 0 ) return -error::bad_file_number;
    switch ( a.type ) {
    case SPAWN_ACTION_OPEN: {
      // Free the target first so an open can succeed at the descriptor limit.
      micron::close(a.fd);
      int fd = micron::openat(at_fdcwd, a.path, a.oflag, a.mode);
      if ( fd < 0 ) return fd;
      if ( fd != a.fd ) {
        int r = micron::dup3(fd, a.fd, 0);
        micron::close(fd);
        if ( r < 0 ) return r;
      }
      break;
    }
    case SPAWN_ACTION_CLOSE: {
      int r = micron::close(a.fd);
      if ( r < 0 && r != -error::bad_file_number ) return r;
      break;
    }
    case SPAWN_ACTION_DUP2: {
      // A spawn dup to itself explicitly clears FD_CLOEXEC.
      int r = a.fd == a.newfd ? fcntl(a.fd, f_setfd, 0) : micron::dup2(a.fd, a.newfd);
      if ( r < 0 ) return r;
      break;
    }
    default:
      return -error::invalid_arg;
    }
  }
  return 0;
}

inline int
__apply_spawnattr(const spawnattr_t &attr)
{
  if ( attr.__flags & posix_spawn_setcgroup ) return -error::op_not_supported;
  if ( attr.__flags & ~0xff ) return -error::invalid_arg;
  if ( attr.__flags & posix_spawn_setsid ) {
    long r = micron::syscall(SYS_setsid);      // new session + process group leader; do this before setpgid
    if ( micron::syscall_failed(r) ) return static_cast<int>(r);
  }
  if ( attr.__flags & posix_spawn_setpgroup ) {
    long r = micron::syscall(SYS_setpgid, 0, attr.pgrp);
    if ( micron::syscall_failed(r) ) return static_cast<int>(r);
  }
  if ( attr.__flags & posix_spawn_setsigmask ) {
    long r = micron::syscall(SYS_rt_sigprocmask, sig_setmask, &attr.ss, nullptr, __sig_syscall_size);
    if ( micron::syscall_failed(r) ) return static_cast<int>(r);
  }
  if ( attr.__flags & posix_spawn_setsigdef ) {
    for ( int s = 1; s <= 64; ++s ) {
      if ( s == sig_kill || s == sig_stop || !sigismember(attr.sd, s) ) continue;
      __syscall_sigaction_t act{};
      act.k_sa_handler = reinterpret_cast<sighandler_t>(0);      // SIG_DFL
      long r = micron::syscall(SYS_rt_sigaction, s, &act, nullptr, __sig_syscall_size);
      if ( micron::syscall_failed(r) ) return static_cast<int>(r);
    }
  }
  if ( attr.__flags & posix_spawn_setscheduler ) {
    long r = micron::syscall(SYS_sched_setscheduler, 0, attr.policy, &attr.__sp);
    if ( micron::syscall_failed(r) ) return static_cast<int>(r);
  } else if ( attr.__flags & posix_spawn_setschedparam ) {
    long r = micron::syscall(SYS_sched_setparam, 0, &attr.__sp);
    if ( micron::syscall_failed(r) ) return static_cast<int>(r);
  }

  if ( attr.__flags & posix_spawn_resetids ) {
#if defined(__micron_arch_width_32)
    constexpr auto setgid_nr = SYS_setresgid32;
    constexpr auto setuid_nr = SYS_setresuid32;
#else
    constexpr auto setgid_nr = SYS_setresgid;
    constexpr auto setuid_nr = SYS_setresuid;
#endif
    long r = micron::syscall(setgid_nr, -1, getgid(), -1);
    if ( r < 0 ) return static_cast<int>(r);
    r = micron::syscall(setuid_nr, -1, getuid(), -1);
    if ( r < 0 ) return static_cast<int>(r);
  }
  return 0;
}

[[noreturn]] inline void
__spawn_failed(int fd, long err)
{
  if ( fd >= 0 ) {
    int e = micron::syscall_errno(err);
    while ( micron::write(fd, &e, sizeof(e)) == -error::interrupted ) {
    }
  }
  micron::posix::exit(127);
  __builtin_unreachable();
}

[[noreturn]] inline int
spawn_process(spawn_ctx &ctx)
{
  if ( ctx.attr ) {
    if ( int r = __apply_spawnattr(*ctx.attr); r < 0 ) __spawn_failed(ctx.errfd, r);
  }
  if ( ctx.fa ) {
    if ( int r = __apply_file_actions(*ctx.fa); r < 0 ) __spawn_failed(ctx.errfd, r);
  }
  __spawn_failed(ctx.errfd, posix::execve(ctx.path, ctx.argv, ctx.envp));
}

[[noreturn]] inline int
spawn_process(spawn_ctx *ctx)
{
  spawn_process(*ctx);
}
};      // namespace posix
};      // namespace micron
