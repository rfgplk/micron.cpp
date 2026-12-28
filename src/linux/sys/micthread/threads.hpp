//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#pragma once

#include "../../../bits/__abc_mt.hpp"      // autofires MICRON_ABC_MT; must precede abcmalloc

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// mic-thread
//
// micron's own novel threading backend
//
// threads are created via clone3, each gets a from-scratch per-thread TLS block
// join is a race-free futex wait on the kernel's CHILD_CLEARTID word
// handle is the kernel tid; control is futex/tgkill

#include "../../../bits/__arch.hpp"
#include "../../../errno.hpp"
#include "../../../memory/mman.hpp"
#include "../../../type_traits.hpp"

#include "../sched.hpp"

#include "../cpu.hpp"
#include "../prctl.hpp"
#include "../system.hpp"
#if defined(__micron_arch_arm64) && !defined(MICRON_TLS_NO_PROC)
#include "../sysinfo.hpp"
#endif

#include "../../io/sys.hpp"

#include "../../../atomic/atomic.hpp"

#include "../../../bits/__thread_exit_hook.hpp"

#include "../../../exit.hpp"

#include "../../../sync/futex.hpp"

#include "../clone.hpp"
#include "tls.hpp"

// legacy + transitional reasons
// TODO: remove
#include "../../../__special/pthread"

namespace micron
{

// lives in micthread, not posix
namespace micthread
{

enum class thread_create_state : int { joinable = 0, detached = 1 };

constexpr int thread_create_joinable = static_cast<int>(thread_create_state::joinable);
constexpr int thread_create_detached = static_cast<int>(thread_create_state::detached);

enum class thread_mutex_type : int {
  timed_np = 0,
  recursive_np,
  errorcheck_np,
  adaptive_np,

  normal = timed_np,
  recursive = recursive_np,
  errorcheck = errorcheck_np,
  default_type = normal,

  fast_np = timed_np
};

enum cancel_state { enable, disable };

enum cancel_type { deferred, async };

constexpr int thread_mutex_timed_np = static_cast<int>(thread_mutex_type::timed_np);
constexpr int thread_mutex_recursive_np = static_cast<int>(thread_mutex_type::recursive_np);
constexpr int thread_mutex_errorcheck_np = static_cast<int>(thread_mutex_type::errorcheck_np);
constexpr int thread_mutex_adaptive_np = static_cast<int>(thread_mutex_type::adaptive_np);

constexpr int thread_mutex_normal = static_cast<int>(thread_mutex_type::normal);
constexpr int thread_mutex_recursive = static_cast<int>(thread_mutex_type::recursive);
constexpr int thread_mutex_errorcheck = static_cast<int>(thread_mutex_type::errorcheck);
constexpr int thread_mutex_default = static_cast<int>(thread_mutex_type::default_type);
constexpr int thread_mutex_fast_np = static_cast<int>(thread_mutex_type::fast_np);

enum class thread_sched_inherit : int { inherit_sched = 0, explicit_sched };

constexpr int thread_inherit_sched = static_cast<int>(thread_sched_inherit::inherit_sched);
constexpr int thread_explicit_sched = static_cast<int>(thread_sched_inherit::explicit_sched);

// the handle is a raw/pure kernel tid now
using tid_t = pid_t;
constexpr tid_t thread_failed = static_cast<tid_t>(-1);

// the calling thread's kernel tid
inline tid_t
self(void) noexcept
{
  return static_cast<tid_t>(posix::gettid());
}

// the handle already IS the tid; kept for call-site compatibility
inline __attribute__((always_inline)) tid_t
get_thread_id(tid_t tid) noexcept
{
  return tid;
}

// directed signal to one thread of a thread group (tgkill); sig 0 probes liveness
inline auto
thread_kill(pid_t tgid, tid_t tid, int sig) noexcept
{
  return posix::tgkill(tgid, static_cast<long unsigned int>(tid), sig);
}

struct stack_region {
  addr_t *low;       // lowest usable byte -> clone_args.stack
  usize usable;      // bytes the kernel may use (it computes the top)
};

inline usize
__guard_size() noexcept
{
#if defined(__micron_arch_arm64)
  if ( __micron_tls_template_state.get(memory_order_acquire) == __tls_tmpl_ready ) return __micron_tls_template.pagesz;
#if !defined(MICRON_TLS_NO_PROC)
  return micron::getpagesizelive();
#endif
#endif
  return __micron_page_size_default;
}

inline bool
__stack_extent_valid(const void *region, usize size) noexcept
{
  const auto addr = reinterpret_cast<uintptr_t>(region);
  const usize guard = __guard_size();
  // Keep at least 16 KiB above a guard. A hosted runtime may require additional space.
  return addr && !micron::mmap_failed(region) && size <= ~uintptr_t(0) - addr && size >= guard && size - guard >= 16384;
}

template<typename T>
inline stack_region
guard_stack(T *region, usize size) noexcept
{
  if ( !__stack_extent_valid(region, size) ) return {};
  const usize guard = __guard_size();
  auto *base = reinterpret_cast<addr_t *>(region);
  // A borrowed, unaligned in-object stack has no exclusive page to protect.
  if ( reinterpret_cast<uintptr_t>(base) % guard ) return { base, size };
  if ( micron::mprotect(base, guard, micron::prot_none) != 0 ) return {};
  return { reinterpret_cast<addr_t *>(reinterpret_cast<uintptr_t>(base) + guard), size - guard };
}

inline void
__restore_guard(addr_t *base) noexcept
{
  if ( base && !(reinterpret_cast<uintptr_t>(base) % __guard_size()) )
    micron::mprotect(base, __guard_size(), micron::prot_read | micron::prot_write);
}

template<auto KFn, typename... KArgs>
inline tid_t
spawn(addr_t *stack_low, usize usable, unsigned long tls, int *ctid, KArgs &&...kargs)
{
  using payload_t = posix::__clone_payload<KFn, micron::decay_t<KArgs>...>;
  auto *p = payload_t::make(static_cast<KArgs &&>(kargs)...);

  pid_t tid = posix::clone3_spawn(&payload_t::thunk, p, stack_low, usable, tls, nullptr, ctid);
  if ( micron::syscall_failed(tid) ) {
    payload_t::destroy(p);      // no child ran; reclaim the payload + arg copies
    errno = static_cast<int>(micron::syscall_errno(tid));
    return thread_failed;
  }
  return static_cast<tid_t>(tid);
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// capabilites
enum class tier : u8 {
  none,        // no TLS template -> spawn() cannot build a child frame
  legacy,      // template ok, clone3 unavailable or demoted -> legacy clone(2)
  full         // template ok + clone3
};

[[nodiscard]] inline tier
level(void) noexcept
{
  if ( !micron::__tls_ensure_template() ) return tier::none;
  return posix::__clone3_gate.open(kernel::feature::clone3) ? tier::full : tier::legacy;
}

[[nodiscard]] inline bool
available(void) noexcept
{
  return level() != tier::none;
}

inline int
join(int *ctid) noexcept
{
  for ( ;; ) {
    int v = atom::load(ctid, static_cast<int>(memory_order_acquire));
    if ( v == 0 ) return 0;
    // NOTE: deliberately NON-private FUTEX_WAIT (no futex_private_flag): the kernel's CHILD_CLEARTID
    // wake on thread exit is a shared-class wake, so a private waiter would miss it.
    auto r = micron::__futex(reinterpret_cast<u32 *>(ctid), futex_wait, static_cast<u32>(v), nullptr, nullptr, 0);
    (void)r;      // -EAGAIN (value changed) / -EINTR are benign; loop re-checks
  }
}

// non-blocking: returns 0 if the thread has exited (ctid cleared), error::busy if still running
inline int
try_join(int *ctid) noexcept
{
  return atom::load(ctid, static_cast<int>(memory_order_acquire)) == 0 ? 0 : static_cast<int>(error::busy);
}

inline void
__thread_comm_path(char (&path)[64], tid_t tid) noexcept
{
  char *q = path;
  for ( const char *s = "/proc/self/task/"; *s; ++s ) *q++ = *s;
  char num[16];
  int n = 0;
  for ( unsigned t = static_cast<unsigned>(tid); t; t /= 10 ) num[n++] = static_cast<char>('0' + (t % 10));
  while ( n ) *q++ = num[--n];
  for ( const char *s = "/comm"; *s; ++s ) *q++ = *s;
  *q = '\0';
}

inline void
set_name(tid_t tid, const char *name) noexcept
{
  if ( tid <= 0 || !name ) return;
  char tmp[16]{};
  usize len = 0;
  while ( len < 15 && name[len] ) {
    tmp[len] = name[len];
    ++len;
  }
  if ( tid == self() ) {
    micron::prctl(micron::PR_SET_NAME, reinterpret_cast<unsigned long>(tmp));
    return;
  }
  char path[64];
  __thread_comm_path(path, tid);
  const i32 fd = posix::open(path, posix::o_wronly | posix::o_cloexec);
  if ( fd < 0 ) return;
  posix::write(fd, tmp, len);
  posix::close(fd);
}

inline auto
get_name(tid_t tid, char *buf, usize sz) noexcept
{
  if ( !buf || !sz ) return -EINVAL;
  buf[0] = '\0';
  if ( tid <= 0 ) return -EINVAL;
  char tmp[16]{};
  if ( tid == self() ) {
    const auto rc = micron::prctl(micron::PR_GET_NAME, reinterpret_cast<unsigned long>(tmp));
    if ( rc < 0 ) return static_cast<int>(rc);
  } else {
    // PR_GET_NAME always reads the caller. A sibling's comm includes one trailing newline.
    char path[64];
    __thread_comm_path(path, tid);
    const i32 fd = posix::open(path, posix::o_rdonly | posix::o_cloexec);
    if ( fd < 0 ) return static_cast<int>(fd);
    auto n = posix::read(fd, tmp, sizeof(tmp));
    posix::close(fd);
    if ( n < 0 ) return static_cast<int>(n);
    if ( n && tmp[n - 1] == '\n' ) tmp[n - 1] = '\0';
  }
  usize i = 0;
  for ( ; i + 1 < sz && i < sizeof(tmp) - 1 && tmp[i]; ++i ) buf[i] = tmp[i];
  buf[i] = '\0';
  return 0;
}

inline void __attribute__((noreturn))
__exit_thread(int code = 0) noexcept
{
  micron::sys_exit(code);
  __builtin_unreachable();
}

// explicit cancellation point
inline __attribute__((always_inline)) void
cancel(void) noexcept
{
  micron::__micron_park_checkpoint();
}

};      // namespace micthread

};      // namespace micron
