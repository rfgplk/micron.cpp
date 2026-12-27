//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../errno.hpp"
#include "../../syscall.hpp"
#include "../../types.hpp"
#include "../sys/types.hpp"

#include "../../memory/cmemory.hpp"

#include "time.hpp"

namespace micron
{
namespace posix
{
using sig_t = void (*)(int);

// the only type an object may portably have if it is written by a handler and read outside one
using sig_atomic_t = int;

// children exit codes
constexpr static const int cld_exited = 1;
constexpr static const int cld_killed = 2;
constexpr static const int cld_dumped = 3;
constexpr static const int cld_trapped = 4;
constexpr static const int cld_stopped = 5;
constexpr static const int cld_continued = 6;

inline constexpr int sig_hup = 1;
inline constexpr int sig_int = 2;
inline constexpr int sig_quit = 3;
inline constexpr int sig_ill = 4;
inline constexpr int sig_trap = 5;
inline constexpr int sig_abrt = 6;
inline constexpr int sig_emt = 7;
inline constexpr int sig_fpe = 8;
inline constexpr int sig_kill = 9;
inline constexpr int sig_bus = 10;
inline constexpr int sig_segv = 11;
inline constexpr int sig_sys = 12;
inline constexpr int sig_pipe = 13;
inline constexpr int sig_alrm = 14;
inline constexpr int sig_term = 15;
inline constexpr int sig_urg = 16;
inline constexpr int sig_stop = 17;
inline constexpr int sig_tstp = 18;
inline constexpr int sig_cont = 19;
inline constexpr int sig_chld = 20;
inline constexpr int sig_ttin = 21;
inline constexpr int sig_ttou = 22;
inline constexpr int sig_io = 23;
inline constexpr int sig_xcpu = 24;
inline constexpr int sig_xfsz = 25;
inline constexpr int sig_vtalrm = 26;
inline constexpr int sig_prof = 27;
inline constexpr int sig_winch = 28;
inline constexpr int sig_info = 29;
inline constexpr int sig_usr1 = 30;
inline constexpr int sig_usr2 = 31;
inline constexpr int sig_pwr = 32;
inline constexpr int sig_thr = -1;
inline constexpr int sig_librt = -1;
inline constexpr int sig_rtmin = 33;
inline constexpr int sig_rtmax = 63;
inline constexpr int sig_block = 1;
inline constexpr int sig_unblock = 2;
inline constexpr int sig_setmask = 3;
inline constexpr int sig_iot = sig_abrt;
inline constexpr int sig_poll = sig_io;
inline constexpr u32 sa_nocldstop = 0x0008;
inline constexpr u32 sa_onstack = 0x0001;
inline constexpr u32 sa_restart = 0x0002;
inline constexpr u32 sa_resethand = 0x0004;
inline constexpr u32 sa_nodefer = 0x0010;
inline constexpr u32 sa_nocldwait = 0x0020;
inline constexpr u32 sa_siginfo = 0x0040;

constexpr static const u32 sa_nomask = sa_nodefer;
constexpr static const u32 sa_oneshot = sa_resethand;
constexpr static const u32 sa_stack = sa_onstack;

constexpr static const u64 __kernel_sigset_bytes = 16;

constexpr static const int __sigwords = static_cast<int>(__kernel_sigset_bytes / sizeof(u32));

constexpr static const int __sigsize = __sigwords;

struct sigset_t {
  u32 __val[__sigsize];
};

union sigval_t {
  int sival_int;
  void *sival_ptr;
};

typedef void (*sighandler_t)(int);

#if defined(__micron_arch_amd64)
struct __fault_regs {
  u64 rdi, rsi, rdx, rcx, r8, r9, r10, r11, r12, r13, r14, r15, rbp, rbx, rax;
  u64 gs, fs, es, ds, trapno, err, rip, cs, eflags, rsp, ss;
};
struct __fault_context {
  byte __prefix[16];
  sigset_t sigmask;
  byte __stack[24];
  __fault_regs mc;
};
static_assert(__builtin_offsetof(__fault_regs, rip) == 168 && __builtin_offsetof(__fault_context, mc) == 56);
#endif

__extension__ struct siginfo_t {
  int si_signo, si_code, si_errno;
#if defined(__micron_arch_width_64)
  int __pad;
#endif
  union {
    __extension__ struct {
      pid_t si_pid;
      uid_t si_uid;
    };
    void *si_addr;
  };
  union {
    int si_status;
    sigval_t si_value;
  };
  byte __reason[sizeof(long) == 4 ? 104 : 96];
};
static_assert(sizeof(siginfo_t) == 128);

struct sigaction_t {
  union {
    sighandler_t sa_handler;
    void (*sa_sigaction)(int, siginfo_t *, void *);
  } sigaction_handler;

  posix::sigset_t sa_mask;
  u32 sa_flags;
};
static_assert(sizeof(sigaction_t) == (sizeof(void *) == 4 ? 24 : 32) && __builtin_offsetof(sigaction_t, sa_mask) == sizeof(void *));

// start funcs

inline constexpr unsigned long int
sigmask(const u64 mask)
{
  return (1UL << (((mask)-1) % (8 * sizeof(u32))));
}

inline constexpr int
sigword(const int mask)
{
  return mask > 0 ? (mask - 1) / static_cast<int>(8 * sizeof(u32)) : 0;
}

inline void
sigemptyset(posix::sigset_t &set)
{
  auto cnt = __sigsize;
  while ( --cnt >= 0 ) set.__val[cnt] = 0;
}

inline void
sigfillset(posix::sigset_t &set)
{
  sigemptyset(set);
  auto cnt = __sigwords;
  while ( --cnt >= 0 ) set.__val[cnt] = ~0u;
}

inline int
sigisemptyset(const posix::sigset_t &set)
{
  auto cnt = __sigwords;
  u64 ret = set.__val[--cnt];
  while ( ret == 0 && --cnt >= 0 ) ret = set.__val[cnt];
  return (ret == 0);
}

inline posix::sigset_t
sigandset(const posix::sigset_t &a, const posix::sigset_t &b)
{
  posix::sigset_t ret{};
  auto cnt = __sigwords;
  while ( --cnt >= 0 ) ret.__val[cnt] = a.__val[cnt] & b.__val[cnt];
  return ret;
}

inline posix::sigset_t
sigorset(const posix::sigset_t &a, const posix::sigset_t &b)
{
  posix::sigset_t ret{};
  auto cnt = __sigwords;
  while ( --cnt >= 0 ) ret.__val[cnt] = a.__val[cnt] | b.__val[cnt];
  return ret;
}

inline int
sigismember(const posix::sigset_t &a, int sig)
{
  if ( sig < 1 || sig > sig_rtmax ) return -1;
  unsigned long int mask = sigmask(static_cast<u64>(sig));
  int word = sigword(sig);
  return a.__val[word] & mask ? 1 : 0;
}

inline void
sigaddset(posix::sigset_t &a, int sig)
{
  if ( sig < 1 || sig > sig_rtmax ) return;
  unsigned long int mask = sigmask(static_cast<u64>(sig));
  int word = sigword(sig);
  a.__val[word] |= mask;
}

inline void
sigdelset(posix::sigset_t &a, int sig)
{
  if ( sig < 1 || sig > sig_rtmax ) return;
  unsigned long int mask = sigmask(static_cast<u64>(sig));
  int word = sigword(sig);
  a.__val[word] &= ~mask;
}

// start of syscalls
inline int
sigprocmask(int how, const posix::sigset_t &set, posix::sigset_t *old)
{
  int rc = static_cast<int>(micron::syscall(SYS___sigprocmask14, how, &set, old));
  return rc;
}

// the kernel preserves the interrupted context in a callee saved register
[[gnu::naked, noreturn]] inline void
__sigtramp()
{
#if defined(__micron_arch_x86)
  asm volatile("lea 140(%esp),%eax; mov %eax,4(%esp); mov $308,%eax; int $0x80; ud2");
#elif defined(__micron_arch_amd64)
  asm volatile("mov %r15,%rdi; mov $308,%eax; syscall; ud2");
#else
  asm volatile("mov x0,x28; svc #308; brk #0");
#endif
}

inline int
__sigaction(int sig, const sigaction_t *action, sigaction_t *old)
{
  return static_cast<int>(micron::syscall(SYS___sigaction_sigtramp, sig, action, old, &__sigtramp, 2));
}

inline int
sigaction(int sig, const sigaction_t &action, sigaction_t *old)
{
  return __sigaction(sig, &action, old);
}

// share the temporary continue disposition across concurrent waiters
namespace __cont_wait
{
inline unsigned waiters;
inline bool locked;
inline sigaction_t saved;

inline void
catch_cont(int)
{
}

inline int
update(bool enter)
{
  while ( __atomic_test_and_set(&locked, __ATOMIC_ACQUIRE) ) { }
  int rc = 0;
  if ( enter ) {
    if ( !waiters ) {
      rc = __sigaction(sig_cont, nullptr, &saved);
      if ( !rc && !saved.sigaction_handler.sa_handler ) {
        sigaction_t action{};
        action.sigaction_handler.sa_handler = catch_cont;
        action.sa_flags = sa_restart;
        rc = __sigaction(sig_cont, &action, nullptr);
      }
    }
    if ( !rc ) ++waiters;
  } else if ( !--waiters && !saved.sigaction_handler.sa_handler ) {
    sigaction_t current{};
    rc = __sigaction(sig_cont, nullptr, &current);
    if ( !rc && current.sigaction_handler.sa_handler == catch_cont ) rc = __sigaction(sig_cont, &saved, nullptr);
  }
  __atomic_clear(&locked, __ATOMIC_RELEASE);
  return rc;
}
}      // namespace __cont_wait

inline int
sigwait(const posix::sigset_t &set, int &sig)
{
  auto waitable = set;
  sigdelset(waitable, sig_kill);
  sigdelset(waitable, sig_stop);
  if ( sigisemptyset(waitable) ) return error::invalid_arg;
  const bool cont = sigismember(waitable, sig_cont);
  if ( cont ) {
    const int rc = __cont_wait::update(true);
    if ( rc < 0 ) return -rc;
  }
  siginfo_t info = {};
  long ret = 0;
  do {
    ret = micron::syscall(SYS_____sigtimedwait50, &waitable, &info, nullptr);
  } while ( micron::syscall_failed(ret) && micron::syscall_errno(ret) == EINTR );
  if ( cont ) {
    const int rc = __cont_wait::update(false);
    if ( rc < 0 ) return -rc;
  }
  if ( micron::syscall_failed(ret) ) return micron::syscall_errno(ret);      // POSIX sigwait: positive errno
  sig = info.si_signo;
  return 0;
}

struct stack_t {
  void *ss_sp;
  usize ss_size;
  int ss_flags;
};

constexpr int ss_onstack = 1;
constexpr int ss_disable = 4;

inline int
sigaltstack(const stack_t *ss, stack_t *old_ss)
{
  return static_cast<int>(micron::syscall(SYS___sigaltstack14, ss, old_ss));
}

inline int
sigpending(posix::sigset_t &set)
{
  int rc = static_cast<int>(micron::syscall(SYS___sigpending14, &set));
  return rc;
}

inline int
sigsuspend(const posix::sigset_t &mask)
{
  return static_cast<int>(micron::syscall(SYS___sigsuspend14, &mask));
}

inline int
sigqueue(posix::pid_t pid, int sig, const sigval_t &value)
{
  siginfo_t info{};
  info.si_signo = sig;
  info.si_code = -1;
  info.si_pid = static_cast<pid_t>(micron::syscall(SYS_getpid));
  info.si_value = value;
  return static_cast<int>(micron::syscall(SYS_sigqueueinfo, pid, &info));
}
};      // namespace posix
};      // namespace micron
