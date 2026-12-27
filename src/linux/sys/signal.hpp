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

// NOTE: this is a bare-minimum implementation to make signals work. a LOT of functions/code are missing (especially for
// more advanced signal handling).

// WARNING: this is an absolute minumum for signal trampolines to work. there is a LOT of code missing, specifically in
// regards to debuggers (gdb et al.) which will entirely mess up any attempts at debugging/backtracing through signals.
// although the below code is 100% valid and will work in all instances, it will fail for debugging.

#if defined(__micron_arch_amd64)
[[maybe_unused]] static naked_fn
restore_rt(void)
{
  // i was dumb :/
  asm volatile("mov $15, %rax\n\t"
               "syscall\n\t"
               "ud2\n\t");
}
#elif defined(__micron_arch_arm32)
[[maybe_unused]] static naked_fn
restore_rt(void)
{
  asm volatile("mov r7, #173\n\t"
               "svc #0\n\t"
               "udf #0\n\t");
}
#elif defined(__micron_arch_x86)
// i386 one-argument handlers receive a legacy signal frame even with rt_sigaction.
[[maybe_unused]] static naked_fn
__micron_restore_legacy(void)
{
  asm volatile("popl %eax\n\t"
               "movl $119, %eax\n\t"
               "int $0x80\n\t"
               "ud2\n\t");
}

[[maybe_unused]] static naked_fn
restore_rt(void)
{
  asm volatile("mov $173, %eax\n\t"      // SYS_rt_sigreturn (i386)
               "int $0x80\n\t"
               "ud2\n\t");
}
#endif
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

constexpr static const int sig_hup = 1;
constexpr static const int sig_int = 2;
constexpr static const int sig_quit = 3;
constexpr static const int sig_ill = 4;
constexpr static const int sig_trap = 5;
constexpr static const int sig_abrt = 6;
constexpr static const int sig_iot = 6;
constexpr static const int sig_fpe = 8;
constexpr static const int sig_kill = 9;
constexpr static const int sig_usr1 = 10;
constexpr static const int sig_segv = 11;
constexpr static const int sig_usr2 = 12;
constexpr static const int sig_pipe = 13;
constexpr static const int sig_alrm = 14;
constexpr static const int sig_term = 15;
constexpr static const int sig_bus = 7;          // SIGBUS (was missing)
constexpr static const int sig_stkflt = 16;      // 16 is SIGSTKFLT, NOT SIGURG
constexpr static const int sig_urg = 23;         // SIGURG is 23 (was wrongly 16)
constexpr static const int sig_chld = 17;
constexpr static const int sig_cont = 18;
constexpr static const int sig_stop = 19;
constexpr static const int sig_tstp = 20;
constexpr static const int sig_ttin = 21;
constexpr static const int sig_ttou = 22;
constexpr static const int sig_xcpu = 24;
constexpr static const int sig_xfsz = 25;
constexpr static const int sig_vtalrm = 26;
constexpr static const int sig_prof = 27;
constexpr static const int sig_pwr = 30;      // SIGPWR (was missing)
constexpr static const int sig_sys = 31;      // SIGSYS (was missing)
constexpr static const int sig_winch = 28;
constexpr static const int sig_poll = 29;
constexpr static const int sig_io = 29;

constexpr static const int sig_block = 0;   /* Block signals.  */
constexpr static const int sig_unblock = 1; /* Unblock signals.  */
constexpr static const int sig_setmask = 2; /* Set the set of blocked signals.  */
// sa_flags are an unsigned bitmask; sa_resethand (bit 31) does not fit a signed int.
constexpr static const u32 sa_nocldstop = 1;          /* Don't send SIGCHLD when children stop.  */
constexpr static const u32 sa_nocldwait = 2;          /* Don't create zombie on child death.  */
constexpr static const u32 sa_siginfo = 4;            /* Invoke signal-catching function with
                            three arguments instead of one.  */
constexpr static const u32 sa_onstack = 0x08000000;   /* Use signal stack by using `sa_restorer'. */
constexpr static const u32 sa_restart = 0x10000000;   /* Restart syscall on signal return.  */
constexpr static const u32 sa_nodefer = 0x40000000;   /* Don't automatically block the signal when
                                     its handler is being executed.  */
constexpr static const u32 sa_resethand = 0x80000000; /* Reset to SIG_DFL on entry to handler.  */
constexpr static const u32 sa_interrupt = 0x20000000; /* Historical no-op.  */

constexpr static const u32 sa_nomask = sa_nodefer;
constexpr static const u32 sa_oneshot = sa_resethand;
constexpr static const u32 sa_stack = sa_onstack;

constexpr static const u64 __kernel_sigset_bytes = 64 / 8;

constexpr static const int __sigwords = static_cast<int>(__kernel_sigset_bytes / sizeof(unsigned long int));

constexpr static const int __sigsize = (1024 / (8 * sizeof(unsigned long int)));

struct sigset_t {
  unsigned long int __val[__sigsize];
};

union sigval_t {
  int sival_int;
  void *sival_ptr;
};

typedef void (*sighandler_t)(int);

struct siginfo_t {
  int si_signo; /* Signal number.  */
  int si_errno; /* If non-zero, an errno value associated with
                   this signal, as defined in <errno.h>.  */
  int si_code;  /* Signal code.  */
#if defined(__micron_arch_width_64)
  int __pad0; /* explicit padding to 8-align _sifields on LP64; the kernel has no __pad0 on ILP32 */
#endif

  union {
#if defined(__micron_arch_width_64)
    int _pad[((128 / sizeof(int)) - 4)];
#else
    int _pad[((128 / sizeof(int)) - 3)];
#endif

    /* kill().  */
    struct {
      posix::pid_t si_pid; /* Sending process ID.  */
      posix::uid_t si_uid; /* Real user ID of sending process.  */
    } _kill;

    /* POSIX.1b timers.  */
    struct {
      int si_tid;         /* Timer ID.  */
      int si_overrun;     /* Overrun count.  */
      sigval_t si_sigval; /* Signal value.  */
    } _timer;

    /* POSIX.1b signals.  */
    struct {
      posix::pid_t si_pid; /* Sending process ID.  */
      posix::uid_t si_uid; /* Real user ID of sending process.  */
      sigval_t si_sigval;  /* Signal value.  */
    } _rt;

    /* SIGCHLD.  */
    struct {
      posix::pid_t si_pid; /* Which child.	 */
      posix::uid_t si_uid; /* Real user ID of sending process.  */
      int si_status;       /* Exit value or signal.  */
      posix::clock_t si_utime;
      posix::clock_t si_stime;
    } _sigchld;

    /* SIGILL, SIGFPE, SIGSEGV, SIGBUS.  */
    struct {
      void *si_addr;         /* Faulting insn/memory ref.  */
      short int si_addr_lsb; /* Valid LSB of the reported address.  */

      union {
        /* used when si_code=SEGV_BNDERR */
        struct {
          void *_lower;
          void *_upper;
        } _addr_bnd;

        /* used when si_code=SEGV_PKUERR */
        u32 _pkey;
      } _bounds;
    } _sigfault;

    /* SIGPOLL.  */
    struct {
      long int si_band; /* Band event for SIGPOLL.  */
      int si_fd;
    } _sigpoll;

    /* SIGSYS.  */
    struct {
      void *_call_addr;   /* Calling user insn.  */
      int _syscall;       /* Triggering system call number.  */
      unsigned int _arch; /* AUDIT_ARCH_* of syscall.  */
    } _sigsys;
  } _sifields;
};

// AArch64 reserves the restorer slot too, even when the kernel supplies the trampoline.
struct __syscall_sigaction_t {
  sighandler_t k_sa_handler;
  unsigned long sa_flags;
#if !defined(__micron_arch_riscv64)
  void (*sa_restorer)(void);
#endif
  posix::sigset_t sa_mask;
};

struct sigaction_t {
  union {
    sighandler_t sa_handler;
    void (*sa_sigaction)(int, siginfo_t *, void *);
  } sigaction_handler;

  posix::sigset_t sa_mask;

  u32 sa_flags;

  void (*sa_restorer)(void);
};

// start funcs

// returns a sigset_t word, so it is typed as one -- the shift is already reduced modulo the word
// width, which is 32 bits on a width-32 target
inline constexpr unsigned long int
sigmask(const u64 mask)
{
  return (1UL << (((mask)-1) % (8 * sizeof(unsigned long))));
}

inline constexpr int
sigword(const int mask)
{
  return mask > 0 ? (mask - 1) / static_cast<int>(8 * sizeof(unsigned long)) : 0;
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
  while ( --cnt >= 0 ) set.__val[cnt] = ~0UL;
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
  if ( sig < 1 || sig > 64 ) return -1;
  unsigned long int mask = sigmask(static_cast<u64>(sig));
  int word = sigword(sig);
  return a.__val[word] & mask ? 1 : 0;
}

inline void
sigaddset(posix::sigset_t &a, int sig)
{
  if ( sig < 1 || sig > 64 ) return;
  unsigned long int mask = sigmask(static_cast<u64>(sig));
  int word = sigword(sig);
  a.__val[word] |= mask;
}

inline void
sigdelset(posix::sigset_t &a, int sig)
{
  if ( sig < 1 || sig > 64 ) return;
  unsigned long int mask = sigmask(static_cast<u64>(sig));
  int word = sigword(sig);
  a.__val[word] &= ~mask;
}

// Size handed to rt_sig* syscalls. MUST equal sizeof(kernel sigset_t) == 8 on
// Linux; passing sizeof(posix::sigset_t) (== 128) yields a silent -EINVAL.
constexpr usize __sig_syscall_size = __kernel_sigset_bytes;      // size_t-typed: 1 syscall slot on arm32 (a u64 would be 2)

// start of syscalls
inline int
sigprocmask(int how, const posix::sigset_t &set, posix::sigset_t *old)
{
  int rc = static_cast<int>(micron::syscall(SYS_rt_sigprocmask, how, &set, old, __sig_syscall_size));
  if ( rc == 0 && old )
    for ( int i = __sigwords; i < __sigsize; ++i ) old->__val[i] = 0;
  return rc;
}

inline int
__sigaction(int sig, const sigaction_t *action, sigaction_t *old)
{
  __syscall_sigaction_t act{}, prev{};
  if ( action ) {
    micron::voidcpy(&act.k_sa_handler, &action->sigaction_handler, sizeof(sighandler_t));
    micron::voidcpy(&act.sa_mask, &action->sa_mask, __sig_syscall_size);
    act.sa_flags = action->sa_flags;
#if defined(__micron_arch_x86_any)
    act.sa_flags |= 0x04000000;      // SA_RESTORER
#if defined(__micron_arch_x86)
    act.sa_restorer = (act.sa_flags & sa_siginfo) ? &restore_rt : &__micron_restore_legacy;
#else
    act.sa_restorer = &restore_rt;
#endif
#elif !defined(__micron_arch_riscv64)
    if ( act.sa_flags & 0x04000000 ) act.sa_restorer = action->sa_restorer;
#endif
  }
  int result = static_cast<int>(micron::syscall(SYS_rt_sigaction, sig, action ? &act : nullptr, old ? &prev : nullptr, __sig_syscall_size));
  if ( old && result >= 0 ) {
    micron::voidcpy(&old->sigaction_handler, &prev.k_sa_handler, sizeof(sighandler_t));
    old->sa_mask = prev.sa_mask;
    old->sa_flags = static_cast<u32>(prev.sa_flags);
#if defined(__micron_arch_riscv64)
    old->sa_restorer = nullptr;
#else
    old->sa_restorer = prev.sa_restorer;
#endif
  }
  return result;
}

inline int
sigaction(int sig, const sigaction_t &action, sigaction_t *old)
{
  return __sigaction(sig, &action, old);
}

inline int
sigwait(const posix::sigset_t &set, int &sig)
{
  auto waitable = set;
  sigdelset(waitable, sig_kill);
  sigdelset(waitable, sig_stop);
  if ( sigisemptyset(waitable) ) return error::invalid_arg;
  siginfo_t info = {};
  long ret = 0;
  do {
    ret = micron::syscall(SYS_rt_sigtimedwait, &set, &info, nullptr, __sig_syscall_size);
  } while ( micron::syscall_failed(ret) && micron::syscall_errno(ret) == EINTR );
  if ( micron::syscall_failed(ret) ) return micron::syscall_errno(ret);      // POSIX sigwait: positive errno
  sig = info.si_signo;
  return 0;
}

struct stack_t {
  void *ss_sp;
  int ss_flags;
  usize ss_size;
};

constexpr int ss_onstack = 1;
constexpr int ss_disable = 2;
constexpr int ss_autodisarm = static_cast<int>(1u << 31);      // SS_AUTODISARM; build the bit unsigned, then convert

inline int
sigaltstack(const stack_t *ss, stack_t *old_ss)
{
  return static_cast<int>(micron::syscall(SYS_sigaltstack, ss, old_ss));
}

inline int
sigpending(posix::sigset_t &set)
{
  int rc = static_cast<int>(micron::syscall(SYS_rt_sigpending, &set, __sig_syscall_size));
  if ( rc == 0 )
    for ( int i = __sigwords; i < __sigsize; ++i ) set.__val[i] = 0;
  return rc;
}

inline int
sigsuspend(const posix::sigset_t &mask)
{
  return static_cast<int>(micron::syscall(SYS_rt_sigsuspend, &mask, __sig_syscall_size));
}

inline int
sigqueue(posix::pid_t pid, int sig, const sigval_t &value)
{
  siginfo_t info{};
  info.si_signo = sig;
  info.si_code = -1;      // SI_QUEUE
  info._sifields._rt.si_pid = static_cast<posix::pid_t>(micron::syscall(SYS_getpid));
#if defined(__micron_arch_width_32)
  info._sifields._rt.si_uid = static_cast<posix::uid_t>(micron::syscall(SYS_getuid32));
#else
  info._sifields._rt.si_uid = static_cast<posix::uid_t>(micron::syscall(SYS_getuid));
#endif
  info._sifields._rt.si_sigval = value;
  return static_cast<int>(micron::syscall(SYS_rt_sigqueueinfo, pid, sig, &info));
}
};      // namespace posix
};      // namespace micron
