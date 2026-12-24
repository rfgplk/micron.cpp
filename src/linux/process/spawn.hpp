//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/__abc_mt.hpp"

#include "../../memory/mman.hpp"
#include "../io.hpp"
#include "../sys/spawn.hpp"

#include "capabilities.hpp"
#include "fork.hpp"
#include "resource.hpp"
#include "wait.hpp"

#include "spawn_basic.hpp"

#include "../sys/signal.hpp"

namespace micron
{
constexpr static const bool exec_wait = true;
constexpr static const bool exec_continue = false;
template<typename T>
concept is_limits_set = requires(const T &t) {
  t.lim[0];      // posix::rlimit_t
};

template<is_limits_set Lims>
inline int
__child_apply_limits(const Lims &lims)
{
  if constexpr ( micron::is_array_v<decltype(lims.lim)> ) {
    if constexpr ( micron::extent_v<decltype(lims.lim)> < posix::rlimit_nlimits ) return -error::invalid_arg;
  } else if constexpr ( requires { lims.lim.size(); } ) {
    if ( lims.lim.size() < posix::rlimit_nlimits ) return -error::invalid_arg;
  }
  for ( rlim_t i = 0; i < posix::rlimit_nlimits; ++i ) {
    posix::rlimit64_t rl = lims.lim[i];
    if ( auto r = posix::set_process_limits(0, i, rl); r < 0 ) return static_cast<int>(r);
  }
  return 0;
}

template<is_limits_set Lims>
inline void
child_apply_limits(const Lims &lims)
{
  if ( __child_apply_limits(lims) < 0 ) exc<except::system_error>("micron process failed to apply limits");
}

[[noreturn]] inline void
__inplace_spawn([[maybe_unused]] pid_t &pid, const char *__restrict path, char *const *argv, char *const *envp)
{
  micron::posix::spawn_ctx ctx = { path, argv, envp, nullptr, nullptr, -1 };
  micron::posix::spawn_process(ctx);
}

[[noreturn]] inline void
inplace_spawn(pid_t &pid, const char *__restrict path, char *const *argv, char *const *envp)
{
  __inplace_spawn(pid, path, argv, envp);
}

// NOTE: __spawn and the plain 4-arg spawn moved to spawn_basic.hpp

template<bool Lim = false, bool Cap = false, typename Lims = posix::limits_t, typename Caps = ucap_set_t>
inline int
__spawn_caps(pid_t &pid, const char *path, char *const *argv, char *const *envp, [[maybe_unused]] const Lims *lims = nullptr,
             [[maybe_unused]] const Caps *caps = nullptr, const posix::spawn_file_actions_t *fa = nullptr,
             const posix::spawnattr_t *attr = nullptr, const char *cwd = nullptr)
{
  int pipefd[2];
  int pr = __impl::__spawn_pipe(pipefd, fa);
  if ( pr < 0 ) return micron::syscall_errno(pr);

  const pid_t child = micron::try_fork();
  if ( child == 0 ) {
    micron::close(pipefd[0]);
    if ( cwd ) {
      if ( auto r = posix::chdir(cwd); r < 0 ) posix::__spawn_failed(pipefd[1], r);
    }
    if constexpr ( Lim ) {
      if ( lims )
        if ( int r = __child_apply_limits(*lims); r < 0 ) posix::__spawn_failed(pipefd[1], r);
    }
    if constexpr ( Cap ) {
      if ( caps )
        if ( int r = apply_caps_child(*caps); r < 0 ) posix::__spawn_failed(pipefd[1], r);
    }
    posix::spawn_ctx ctx{ path, argv, envp, fa, attr, pipefd[1] };
    posix::spawn_process(ctx);
  }
  return __impl::__spawn_finish(pid, child, pipefd);
}

// rudimentary spawns are here, additional overloads in process
// NOTE: the plain 4-arg spawn is in spawn_basic.hpp; the overloads below add caps and rlimits

template<is_limits_set Lims>
inline int
spawn(pid_t &pid, const char *__restrict path, char *const *argv, char *const *envp, const Lims &lims)
{
  return __spawn_caps<true, false>(pid, path, argv, envp, &lims);
}

template<is_cap_set Caps>
inline int
spawn(pid_t &pid, const char *__restrict path, char *const *argv, char *const *envp, const Caps &caps)
{
  return __spawn_caps<false, true, posix::limits_t, Caps>(pid, path, argv, envp, nullptr, &caps);
}

template<is_cap_set Caps, is_limits_set Lims>
inline int
spawn(pid_t &pid, const char *__restrict path, char *const *argv, char *const *envp, const Caps &caps, const Lims &lims)
{
  return __spawn_caps<true, true, Lims, Caps>(pid, path, argv, envp, &lims, &caps);
}

inline int
spawn(pid_t &pid, const char *__restrict path, char *const *argv, char *const *envp, const posix::spawn_file_actions_t *fa,
      const posix::spawnattr_t *attr, const char *cwd = nullptr, const posix::limits_t *lims = nullptr, const ucap_set_t *caps = nullptr)
{
  return __spawn_caps<true, true, posix::limits_t, ucap_set_t>(pid, path, argv, envp, lims, caps, fa, attr, cwd);
}

namespace unsafe
{
struct __spawn_clone_arg {
  micron::posix::spawn_ctx ctx;
  int read_fd;      // pipe read end, closed in the child
};

static int
__spawn_child_thunk(void *p)
{
  auto *a = static_cast<__spawn_clone_arg *>(p);
  micron::close(a->read_fd);
  micron::posix::spawn_process(&a->ctx);
  return 127;
}

inline int
__spawn(pid_t &pid, const char *__restrict path, const posix::spawn_file_actions_t *__restrict file_actions,
        const posix::spawnattr_t *__restrict attrp, char *const *argv, char *const *envp)
{
  constexpr usize stack_size = 1 << 20;
  constexpr usize guard_size = __micron_page_size_default;
  constexpr usize length = stack_size + guard_size;
  auto *stack = micron::mmap(nullptr, length, prot_read | prot_write, map_private | map_anonymous, -1, 0);
  if ( mmap_failed(stack) ) return micron::syscall_errno(reinterpret_cast<long>(stack));

  int pipefd[2];
  int r = micron::mprotect(stack, guard_size, prot_none);
  if ( r == 0 ) r = __impl::__spawn_pipe(pipefd, file_actions);
  if ( r < 0 ) {
    micron::munmap(stack, length);
    return micron::syscall_errno(r);
  }

  // This clone does not share VM. The child owns a COW copy of the arguments and stack.
  __spawn_clone_arg arg{ { path, argv, envp, file_actions, attrp, pipefd[1] }, pipefd[0] };
  const auto f = posix::__micron_fold_exit_signal(0, posix::sig_chld);
  auto *sp = reinterpret_cast<void *>(reinterpret_cast<uintptr_t>(stack) + length);
  const auto child = static_cast<pid_t>(::__micron_clone_entry(&__spawn_child_thunk, sp, f, &arg, nullptr, nullptr, nullptr));
  micron::munmap(stack, length);
  return __impl::__spawn_finish(pid, child, pipefd);
}

inline int
spawn(pid_t &pid, const char *__restrict path, char *const *argv, char *const *envp)
{
  return __spawn(pid, path, nullptr, nullptr, argv, envp);
}

inline int
spawn(pid_t &pid, const char *__restrict path, const posix::spawnattr_t &attrp, char *const *argv, char *const *envp)
{
  return __spawn(pid, path, nullptr, &attrp, argv, envp);
}

inline int
spawn(pid_t &pid, const char *__restrict path, const posix::spawn_file_actions_t &file_actions, const posix::spawnattr_t &attrp,
      char *const *argv, char *const *envp)
{
  return __spawn(pid, path, &file_actions, &attrp, argv, envp);
}
};      // namespace unsafe

// POSIX compliance, if we need it
};      // namespace micron
