//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "../../bits/__arch.hpp"
#if defined(__micron_arch_wasm32)
#error "micron: native thread arenas and scheduling types are unavailable on wasm; use micron::thread or micron::wasm::spawn"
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
// bounded start handshake budget
// regular time for a new thread to reach its kernel worker prologue is ~microseconds;
// this is a generous ceiling above which we declare it faulted and hard-error rather
inline constexpr f64 __thread_start_timeout_ms = 1000.0;

// group_thread, a regular group_thread
template<usize Stack_Size = thread_stack_size> class group_thread
{
  using thread_type = thread_tag;

  template<typename F, typename... Args>
    requires(micron::is_invocable_v<micron::decay_t<F>, micron::decay_t<Args> &...>)
  inline __attribute__((always_inline)) void
  __impl_preparethread(F &&f, Args &&...args)
  {
    if ( attributes.stack_addr == nullptr ) {
      micron::exc<except::thread_error>("micron thread::__impl_preparethread(): a stack isn't allocated");
    }
    payload.alive.store(true, memory_order_seq_cst);
    payload.started.store(false, memory_order_seq_cst);
    __link_launch_sized<&__thread_kernel<micron::decay_t<F> &&, micron::decay_t<Args> &&...>>(
        attributes.pid, attributes.ctid, attributes.tls, attributes.pth, &payload, attributes.stack_addr, attributes.stack_size,
        micron::forward<F>(f), micron::forward<Args>(args)...);

    // bounded start handshake
    if ( !micron::until_timeout(true, __thread_start_timeout_ms, [this]() noexcept {
           const bool s = payload.started.get(memory_order_acquire);
           if ( !s ) micron::yield();
           return s;
         }) ) {
      // WARNING: child was created (clone3 succeeded) but never published in time: scheduler-starved
      // or wedged; NEVER throw and unwind out from under it, the live child WILL write &payload
      // and the kernel still clears &attributes.ctid, so reclaiming this object's
      // storage would be a use-after-free / cross-object corruption
      payload.park.store(__park_dying, memory_order_release);
      micron::wake_futex(payload.park.ptr(), 1);
      __reap_on_timeout();
      micron::exc<except::thread_error>(
          "micron thread::__impl_preparethread(): spawned thread never reached its kernel (faulted on entry?)");
    }
  }

  // The constructor's rollback may only resume after the native join.
  void
  __reap_on_timeout() noexcept
  {
    __link_join(attributes.pid, &attributes.ctid, attributes.pth);
    __release();
  }

  void
  __release(void) noexcept
  {
    if ( attributes.stack_addr != nullptr ) {
      micron::try_unmap(attributes.stack_addr, attributes.stack_size);
    }
    micron::__tls_release_frame(attributes.tls);      // free this thread's from-scratch TLS block
    attributes.clear();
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

  thread_attr_t attributes;

public:
  __thread_payload payload;

  ~group_thread()
  {
    if ( __link_valid(attributes.pid, attributes.pth) ) __link_join(attributes.pid, &attributes.ctid, attributes.pth);
    __release();
  }

  group_thread(const group_thread &o) = delete;
  group_thread &operator=(const group_thread &) = delete;

  group_thread(void) : attributes(posix::getpid()), payload{} { }

  // moving an already-spawned thread is UB (kernel holds &payload/&ctid); guard rejects a live source
  group_thread(group_thread &&o)
      : attributes((micron::__thread_assert_movable_src(o.attributes.pid, o.attributes.pth), micron::move(o.attributes))),
        payload(micron::move(o.payload))
  {
  }

  // prepared functions
  template<typename Fn, typename... Args>
    requires(micron::is_invocable_v<micron::decay_t<Fn>, micron::decay_t<Args> &...>)
  group_thread(const thread_attr_t &_attrs, Fn &&fn, Args &&...args) : attributes(posix::getpid()), payload{}
  {
    if ( !micthread::__stack_extent_valid(_attrs.stack_addr, _attrs.stack_size)
         || reinterpret_cast<uintptr_t>(_attrs.stack_addr) % micthread::__guard_size() )
      micron::exc<except::thread_error>("micron group_thread: invalid stack mapping");
    // All paths after adoption own exactly the mapping specified by the caller.
    attributes.stack_addr = _attrs.stack_addr;
    attributes.stack_size = _attrs.stack_size;
    attributes.sched_policy = _attrs.sched_policy;
    attributes.sched_priority = _attrs.sched_priority;
    __owned_stack_rollback rollback{ attributes.stack_addr, attributes.stack_size };
    __impl_preparethread(micron::forward<Fn>(fn), micron::forward<Args>(args)...);
    rollback.armed = false;
  }

  group_thread &
  operator=(group_thread &&o)
  {
    if ( this == &o ) return *this;
    micron::__thread_assert_movable_src(o.attributes.pid, o.attributes.pth);      // o must be pre-spawn/joined
    // release *this's current thread+stack BEFORE adopting o; otherwise the running thread is orphaned
    if ( __link_valid(attributes.pid, attributes.pth) ) __link_join(attributes.pid, &attributes.ctid, attributes.pth);
    __release();
    attributes = micron::move(o.attributes);      // thread_attr_t move nulls o.pid / o.stack_addr
    payload = micron::move(o.payload);
    return *this;
  }

  auto swap(group_thread &o) = delete;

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
    // more reliable, although slower
    return (micthread::thread_kill(attributes.parent, __link_tid(attributes.pid, attributes.pth), 0) == 0 ? true : false);
  }

  auto
  can_join(void) -> int
  {
    if ( !__link_valid(attributes.pid, attributes.pth) ) return 0;
    int r = __link_ready(attributes.pid, &attributes.ctid, attributes.pth);
    if ( r == 0 ) {
      return 1;
    }
    if ( r == error::busy or r == error::invalid_arg ) return r;
    return 0;
  }

  auto
  join(void) -> int      // group_thread
  {
    if ( __thread_owns(&payload) ) return error::deadlock;
    if ( !__link_valid(attributes.pid, attributes.pth) ) return 0;      // nothing to join (default/moved-from/already-joined)
    auto r = __link_join(attributes.pid, &attributes.ctid, attributes.pth);
    __safe_release();
    return r;
  }

  auto
  dismiss(void) -> int      // group_thread
  {
    if ( __thread_owns(&payload) ) return error::deadlock;
    int r = try_join();
    if ( r == error::busy ) {
      auto rr = __link_join(attributes.pid, &attributes.ctid, attributes.pth);
      __release();
      return rr;
    }
    return r;
  }

  auto
  try_join(void) -> int
  {
    if ( __thread_owns(&payload) ) return error::deadlock;
    if ( !__link_valid(attributes.pid, attributes.pth) ) return 0;      // already joined
    int r = __link_try_join(attributes.pid, &attributes.ctid, attributes.pth);
    if ( r == 0 ) {
      __release();
      return 0;
    }
    return r;
  }

  auto
  thread_id(void) const
  {
    return __link_tid(attributes.pid, attributes.pth);
  }

  auto
  native_handle(void) const
  {
    return __link_tid(attributes.pid, attributes.pth);
  }

  long int
  signal(const micron::signal s)
  {
    if ( alive() ) {
      return micthread::thread_kill(attributes.parent, __link_tid(attributes.pid, attributes.pth), (int)s);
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
    __link_join(attributes.pid, &attributes.ctid, attributes.pth);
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
    __link_join(attributes.pid, &attributes.ctid, attributes.pth);
    __release();
    return 0;
  }

  void
  wait_for(void) const
  {
    if ( __thread_owns(&payload) ) micron::exc<except::thread_error>("micron thread: cannot wait for self");
    until(false, &group_thread<Stack_Size>::alive, this);
  }

  template<typename R>
    requires(micron::is_trivially_copyable_v<R> && sizeof(R) <= sizeof(byte *))
  R
  result(void)
  {
    wait_for();
    return payload.result<R>();
  }

  const auto &
  attrs() const
  {
    return attributes;
  }

  addr_t *
  stack()
  {
    return attributes.stack_addr;
  }

  constexpr usize
  stack_size() const
  {
    return attributes.stack_addr ? attributes.stack_size : Stack_Size;
  }
};
};      // namespace micron

#endif      // __micron_arch_wasm32
