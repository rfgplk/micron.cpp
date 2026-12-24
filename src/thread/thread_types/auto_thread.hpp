//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "../../bits/__arch.hpp"
#if defined(__micron_arch_wasm32)
#include "../../bits/wasm/thread_api.hpp"
#else

#include "../../bits/__abc_mt.hpp"      // autofires MICRON_ABC_MT; must precede abcmalloc

#include "../../type_traits.hpp"
#include "../../types.hpp"

#include "../../linux/__includes.hpp"
#include "../../linux/sys/micthread/threads.hpp"
#include "../../linux/sys/resource.hpp"
#include "../../linux/sys/system.hpp"
#include "../../memory/stack_constants.hpp"

#include "../../except.hpp"

#include "../../atomic/atomic.hpp"
#include "../../control.hpp"
#include "../../memory/cmemory.hpp"
#include "../../memory/mman.hpp"
#include "../../pointer.hpp"
#include "../../sync/until.hpp"
#include "../../sync/yield.hpp"
#include "../../tags.hpp"
#include "../../tuple.hpp"

#include "sig_callbacks.hpp"
#include "thread_impl.hpp"

namespace micron
{
// auto_thread
// unlike a regular thread, this one auto cleans up after itself (similar to a std::jthread)
// the worker stack is mapped separately so parallel auto_threads do not exhaust the parent stack
template<usize Stack_Size = auto_thread_stack_size> class auto_thread
{
  using thread_type = thread_tag;

  template<typename F, typename... Args>
    requires(micron::is_invocable_v<micron::decay_t<F>, micron::decay_t<Args> &...>)
  inline __attribute__((always_inline)) void
  __impl_makethread(F &&f, Args &&...args)
  {
    parent_pid = micron::posix::getpid();
    // NOTE: auto_thread used to allocate it's stack on the parent stack, this was technically correct but caused issues with
    // valgrind/debugging PLUS it also caused massive issues with stack overflowing; so we've now swapped it back to a more standard mmapped
    // approach; this is more robust but slower
    if ( fstack != nullptr ) micron::exc<except::thread_error>("micron auto_thread: stack is already allocated");
    fstack = micron::addrmap(Stack_Size);
    if ( fstack == nullptr || micron::mmap_failed(fstack) ) {
      fstack = nullptr;
      micron::exc<except::thread_error>("micron auto_thread: failed to allocate stack");
    }
    __owned_stack_rollback rollback{ fstack, Stack_Size, &payload };
    // WARNING: alive must be set to true before invoking the kernel, else we risk a race (rare but happens)
    payload.clear();
    payload.alive.store(true, micron::memory_order_seq_cst);
    __link_launch<Stack_Size, &__thread_kernel<micron::decay_t<F> &&, micron::decay_t<Args> &&...>>(
        pid, __ctid, __tls, __pth, &payload, fstack, micron::forward<F>(f), micron::forward<Args>(args)...);
    rollback.armed = false;
  }

  void
  __release(void)
  {
    micron::try_unmap(fstack, Stack_Size);
    fstack = nullptr;
    // free this thread's from-scratch TLS block (the spawner owns it; safe now the thread is reaped)
    micron::__tls_release_frame(__tls);
    __tls = micron::__tls_frame{};
    __ctid = 0;
    __pth = 0;
    // NOTE: do NOT zero parent_pid here; tt is the tgid used to signal the thread and must stay valid for
    // the object's whole life
    pid = 0;
    payload.release();
  }

  void
  __safe_release(void)
  {
    // The native join token was consumed even if the worker bypassed its epilogue.
    const bool abrupt = alive();
    __release();
    if ( abrupt ) micron::exc<except::thread_error>("micron thread: worker exited without completing");
  }

  auto
  __join(void) -> int
  {
    join();
    return 0;
  }

  pid_t parent_pid;
  pid_t pid;                        // kernel tid (freestanding; 0 = none/joined)
  int __ctid = 0;                   // CHILD_CLEARTID join futex word (freestanding; address stable for the object's life)
  micron::__tls_frame __tls{};      // per-thread TLS block (freestanding; freed on release)
  unsigned long __pth = 0;          // pthread_t handle (hosted backend)
  addr_t *fstack = nullptr;         // separately mapped; released only after the child is reaped
  __thread_payload payload;

public:
  ~auto_thread()
  {
    if ( __link_valid(pid, __pth) ) {
      __link_join(pid, &__ctid, __pth);
      __release();
    }
  }

  auto_thread(const auto_thread &o) = delete;
  auto_thread(void) = delete;
  auto_thread &operator=(const auto_thread &) = delete;
  // the live child holds pointers into this control block
  auto_thread(auto_thread &&) = delete;
  auto_thread &operator=(auto_thread &&) = delete;

  template<typename Fn, typename... Args>
    requires(micron::is_invocable_v<micron::decay_t<Fn>, micron::decay_t<Args> &...>)
  auto_thread(Fn &&fn, Args &&...args) : parent_pid(micron::posix::getpid()), pid(0), payload{}
  {
    __impl_makethread(micron::forward<Fn>(fn), micron::forward<Args>(args)...);
  }

  template<typename F, typename... Args>
    requires(micron::is_invocable_v<micron::decay_t<F>, micron::decay_t<Args> &...>)
  auto_thread &
  operator[](F f, Args &&...args)
  {
    if ( __thread_owns(&payload) ) micron::exc<except::thread_error>("micron thread: cannot replace self");
    join();
    __impl_makethread(micron::move(f), micron::forward<Args>(args)...);
    return *this;
  }

  void swap(auto_thread &o) = delete;

  inline posix::rusage_t
  stats(void) const
  {
    if ( alive() ) return {};
    return payload.usage;
  }

  inline bool
  alive(void) const
  {
    return payload.alive.get(micron::memory_order_seq_cst);
  }

  inline bool
  active(void) const
  {
    // more reliable, although slower: probe the thread with signal 0 (tgkill)
    return (micthread::thread_kill(parent_pid, __link_tid(pid, __pth), 0) == 0 ? true : false);
  }

  auto
  can_join(void) -> int
  {
    if ( !__link_valid(pid, __pth) ) return 0;
    return __link_ready(pid, &__ctid, __pth) == 0 ? 1 : (int)error::busy;
  }

  auto
  dismiss(void) -> int      // auto_thread
  {
    if ( __thread_owns(&payload) ) return error::deadlock;
    if ( !__link_valid(pid, __pth) ) return 1;
    __link_join(pid, &__ctid, __pth);      // futex-wait on the CHILD_CLEARTID word
    __release();
    return 0;
  }

  auto
  join(void) -> int      // auto_thread
  {
    if ( __thread_owns(&payload) ) return error::deadlock;
    if ( !__link_valid(pid, __pth) ) return 1;
    __link_join(pid, &__ctid, __pth);
    __safe_release();
    return 0;
  }

  auto
  try_join(void) -> int
  {
    if ( __thread_owns(&payload) ) return error::deadlock;
    if ( !__link_valid(pid, __pth) ) return 1;      // already joined/released, idempotent
    const int status = __link_try_join(pid, &__ctid, __pth);
    if ( status == 0 ) {
      __safe_release();
      return 1;
    }
    return status;
  }

  auto
  thread_id(void) const
  {
    return __link_tid(pid, __pth);
  }

  auto
  native_handle(void) const
  {
    return __link_tid(pid, __pth);
  }

  int
  signal(const micron::signal s)
  {
    if ( alive() ) {
      return micthread::thread_kill(parent_pid, __link_tid(pid, __pth), (int)s);
    }
    return -1;
  }

  // throttle alias: park (the old USR1 pseudo-sleep is gone)
  int
  sleep_second(void)
  {
    return sleep();
  }

  int
  sleep(void)
  {
    return payload.set_park(__park_parked);
  }

  int
  awaken(void)
  {
    return payload.set_park(__park_run);
  }

  int
  cancel(void)
  {
    if ( __thread_owns(&payload) ) return -error::deadlock;
    if ( !alive() ) return -1;
    payload.park.store(__park_dying, memory_order_release);
    micron::wake_futex(payload.park.ptr(), 1);
    __link_join(pid, &__ctid, __pth);
    __release();
    return 0;
  }

  // SIGKILL targets the entire process even via tgkill. A missed checkpoint
  // leaves the stop request pending and the stack owned until an actual join.
  int
  terminate(void)
  {
    if ( __thread_owns(&payload) ) return -error::deadlock;
    if ( !alive() ) return -1;
    payload.park.store(__park_dying, memory_order_release);
    micron::wake_futex(payload.park.ptr(), 1);
    if ( !micron::until_timeout(__thread_term_timeout_ms, [this]() noexcept { return !alive(); }) ) return -error::timed_out;
    __link_join(pid, &__ctid, __pth);
    __release();
    return 0;
  }

  byte *
  stack()
  {
    return reinterpret_cast<byte *>(fstack);
  }

  void
  wait_for(void) const
  {
    if ( __thread_owns(&payload) ) micron::exc<except::thread_error>("micron thread: cannot wait for self");
    until(false, &auto_thread<Stack_Size>::alive, this);
  }

  template<typename R>
    requires(micron::is_trivially_copyable_v<R> && sizeof(R) <= sizeof(byte *))
  R
  result(void)
  {
    wait_for();
    return payload.result<R>();
  }

  constexpr usize
  stack_size() const
  {
    return Stack_Size;
  }

  void
  cleanup()
  {
    __join();
  }
};
};      // namespace micron

#endif      // __micron_arch_wasm32
