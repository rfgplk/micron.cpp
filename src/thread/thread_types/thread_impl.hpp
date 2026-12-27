//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/__abc_mt.hpp"      // autofires MICRON_ABC_MT; must precede abcmalloc

#include "../../type_traits.hpp"
#include "../../types.hpp"

#include "../../tuple.hpp"

#include "../../bsd/__includes.hpp"

#include "sig_callbacks.hpp"

#include "../../bsd/sys/micthread/threads.hpp"
#include "../../bsd/sys/resource.hpp"
#include "../../bsd/sys/system.hpp"
#include "../../memory/stack_constants.hpp"
#include "../../new.hpp"
#include "../../queue/lambda_queue.hpp"
#include "../../sync/futex.hpp"
#include "../../sync/invoke.hpp"

#include "../../except.hpp"

#include "../../atomic/atomic.hpp"
#include "../../bits/__thread_exit_hook.hpp"
#include "../../memory/cmemory.hpp"

#if defined(__micron_attach_capable)
#include "../../attach/info.hpp"
#endif

// NOTE: this file should contain all the constructors and implementations for the underlying threads (separate from the
// classes themselves), for readability

namespace micron
{
enum thread_returns : i32 { return_success, return_force, return_fail };

enum join_status { join_success, join_fail, join_allowed, join_busy };

// give a thread's TLS frame back to whoever built it.
// WARNING: when attached, the frame came from the host's info->make_child_frame() and must go back
// through info->free_frame() -- that callback exists in the ABI precisely so the host can own frame
// lifetime (a recycling pool, landlord accounting). A guest that munmaps it itself hands back memory
// the host still believes it owns, and the next attached thread handed that frame faults on its
// first thread_local access. Every teardown path routes here, not just the spawn-failure one.
inline void
__tls_release_frame(const micron::__tls_frame &f) noexcept
{
#if defined(__micron_attach_capable)
  if ( !f.base ) return;
  if ( micron::__micron_attach_info != nullptr ) {
    micron::__micron_attach_info->free_frame(&f);
    return;
  }
#endif
  micron::__tls_free_frame(f);
}

// A cooperative stop leaves the handle intact if the worker misses this budget.
inline constexpr f64 __thread_term_timeout_ms = 1000.0;

template<typename T> struct __async_payload {
  atomic_token<bool> alive;
  atomic_token<u64> ret_val;
  posix::rusage_t usage{};

  void
  clear(void)
  {
    alive.store(false);
    ret_val.store(0);
    usage = posix::rusage_t{};
  }
};

struct __thread_payload {
  atomic_token<bool> alive;
  // the child sets this true the instant it reaches __thread_kernel
  atomic_token<bool> started{ false };
  // native park/sleep/awake/terminate control word
  atomic_token<u32> park{ __park_run };
  atomic_ptr<byte *> ret_val;
  enum class tag : u8 { none = 0, literal, heap, __end };
  atomic_token<u8> tag_val{ (u8)tag::none };
  void (*deleter)(byte *) = nullptr;

  posix::rusage_t usage{};

  void
  clear(void)
  {
    alive.store(false);
    started.store(false, memory_order_release);
    park.store(__park_run, memory_order_release);
    tag_val.store((u8)tag::none, memory_order_release);
    ret_val.store(nullptr, memory_order_release);
    deleter = nullptr;
    usage = posix::rusage_t{};
  }

  void
  release() noexcept
  {
    alive.store(false, memory_order_release);
    // Inline results stay readable after join, until the next launch.
    if ( tag_val.get(memory_order_acquire) != static_cast<u8>(tag::heap) ) return;
    auto *ptr = ret_val.exchange(nullptr, memory_order_acq_rel);
    auto del = deleter;
    deleter = nullptr;
    tag_val.store(static_cast<u8>(tag::none), memory_order_release);
    if ( ptr && del ) del(ptr);
  }

  template<typename R>
  R
  result() const
  {
    R val{};
    if ( tag_val.get(memory_order_acquire) == static_cast<u8>(tag::literal) ) {
      const auto raw = reinterpret_cast<uintptr_t>(ret_val.get(memory_order_acquire));
      micron::cbytecpy<sizeof(R)>(reinterpret_cast<byte *>(micron::addr(val)), reinterpret_cast<const byte *>(&raw));
    }
    return val;
  }

  int
  set_park(u32 to)
  {
    if ( !alive.get(memory_order_acquire) ) return -1;
    u32 current = park.get(memory_order_acquire);
    do {
      // A late resume must not revoke a stop request that timed out.
      if ( current == __park_dying ) return -1;
    } while ( !park.compare_exchange_weak(current, to, memory_order_acq_rel, memory_order_acquire) );
    if ( to == __park_run ) micron::wake_futex(park.ptr(), 1);
    return 0;
  }
};

// The checkpoint exits directly, bypassing normal return through the launch box.
// Keep its cleanup on this thread's stack so both paths can retire it exactly once.
struct __thread_exit_context {
  const void *payload;
  void *box = nullptr;
  void (*destroy)(void *) = nullptr;
  atomic_token<bool> *alive = nullptr;
};

inline bool
__thread_owns(const void *payload) noexcept
{
  auto *context = static_cast<__thread_exit_context *>(micron::__micron_thread_alive_word);
  return context && context->payload == payload;
}

inline void
__finish_thread() noexcept
{
  auto *context = static_cast<__thread_exit_context *>(micron::__micron_thread_alive_word);
  micron::__micron_thread_die = nullptr;
  micron::__micron_thread_park = nullptr;
  if ( context && context->destroy ) {
    auto destroy = context->destroy;
    context->destroy = nullptr;
    destroy(context->box);
  }
  micron::__run_thread_dtors();
#if !defined(__micron_freestanding)
  // pthread exit runs native destructors before the key releases dynamic tls
  if ( micron::__micron_join_word )
#endif
    if ( micron::__dynamic_tls_exit_hook ) micron::__dynamic_tls_exit_hook();
  if ( auto hook = __atomic_load_n(&micron::__thread_exit_hook, __ATOMIC_ACQUIRE) ) hook();
#if defined(MICRON_ENABLE_ATTACH) && !defined(__micron_freestanding)
  if ( __attach_host_tls_ready() ) __attach_frame_unregister(__attach_pthread_base());
#endif
  micron::__micron_thread_alive_word = nullptr;
  if ( context && context->alive ) context->alive->store(false, memory_order_release);
}

[[noreturn]] inline void
__micron_thread_die_impl() noexcept
{
  __finish_thread();
  micthread::__exit_thread(0);
}

struct __worker_payload {
  // Bit 0 wakes the futex, bits 1..30 count publishers, and bit 31
  // protects the worker's own nonblocking capacity check.
  static constexpr u32 __recursive = u32{ 1 } << 31;
  atomic_token<u32> has_work{ 0 };
  atomic_token<bool> should_die{ false };
  micron::lambda_queue<256> queue;
  mutable atomic_token<u32> usage_seq{ 0 };
  posix::rusage_t usage{};

  void
  complete_publish() noexcept
  {
    has_work.fetch_or(1, memory_order_release);
    has_work.fetch_sub(2, memory_order_seq_cst);
    micron::wake_futex(has_work.ptr(), 1);
  }

  void
  reserve()
  {
    if ( should_die.get(memory_order_acquire) ) micron::exc<except::thread_error>("micron worker: submit after stop");
    has_work.fetch_add(2, memory_order_seq_cst);
    if ( should_die.get(memory_order_seq_cst) ) {
      complete_publish();
      micron::exc<except::thread_error>("micron worker: submit after stop");
    }
  }

  template<typename Fn, typename... Args>
  void
  publish(Fn &&fn, Args &&...args)
  {
    struct __publish {
      __worker_payload &worker;

      ~__publish() { worker.complete_publish(); }
    } guard{ *this };

    auto job = [f = micron::forward<Fn>(fn), ... a = micron::forward<Args>(args)]() mutable { micron::invoke(micron::move(f), a...); };
    if ( !__thread_owns(this) ) {
      while ( has_work.get(memory_order_acquire) & __recursive ) __cpu_pause();
      queue.push(micron::move(job));
      return;
    }

    // The executing task occupies one slot until this call returns. Count
    // earlier publishers as well, and keep later ones out until we push.
    const u32 before = has_work.fetch_or(__recursive, memory_order_acq_rel);
    if ( !(before & __recursive) ) {
      struct __unlock {
        atomic_token<u32> &word;

        ~__unlock() { word.fetch_and(~__recursive, memory_order_release); }
      } unlock{ has_work };

      if ( queue.size() + (before >> 1) < queue.max_size() ) {
        queue.push(micron::move(job));
        return;
      }
    }
    // A worker cannot wait for itself to free a slot. Run this job inline.
    job();
  }

  template<typename Fn, typename... Args>
  void
  submit(Fn &&fn, Args &&...args)
  {
    reserve();
    publish(micron::forward<Fn>(fn), micron::forward<Args>(args)...);
  }

  void
  stop()
  {
    if ( should_die.swap(true, memory_order_seq_cst) ) return;
    has_work.fetch_or(1, memory_order_seq_cst);
    micron::wake_futex(has_work.ptr(), 1);
  }

  // A sequence check after a plain struct copy still races with the writer.
  // Exclude the short copies themselves, and do the syscall outside the lock.
  void
  lock_usage() const noexcept
  {
    while ( usage_seq.swap(1, memory_order_acquire) ) __cpu_pause();
  }

  posix::rusage_t
  stats() const noexcept
  {
    lock_usage();
    auto copy = usage;
    usage_seq.store(0, memory_order_release);
    return copy;
  }
};

// A checkpoint can exit while the callable is still constructing a heap result.
// The joiner owns the allocation from the outset and destroys only a complete object.
template<typename T> struct __thread_return_storage {
  union {
    T value;
  };

  bool constructed = false;

  __thread_return_storage() noexcept { }

  ~__thread_return_storage()
  {
    if ( constructed ) value.~T();
  }
};

// Bind arguments to the launch box so large captures stay off the worker stack.
template<typename Fn, typename... Args>
  requires(micron::is_invocable_v<Fn, Args &...>)
i32
__thread_kernel(__thread_payload *payload, Fn fn, Args... args)
{
  using result_t = micron::invoke_result_t<Fn, Args &...>;
  using ret_t = micron::remove_cvref_t<result_t>;
  auto *context = static_cast<__thread_exit_context *>(micron::__micron_thread_alive_word);
  context->alive = &payload->alive;
  micron::__micron_thread_park = payload->park.ptr();
  micron::__micron_thread_die = &__micron_thread_die_impl;
  payload->started.store(true, memory_order_release);

  if constexpr ( micron::is_void_v<ret_t> ) {
    micron::invoke(micron::forward<Fn>(fn), args...);
    payload->ret_val.store(reinterpret_cast<byte *>(1), memory_order_release);
  } else if constexpr ( micron::is_trivially_copyable_v<ret_t> && sizeof(ret_t) <= sizeof(byte *) ) {
    ret_t value = micron::invoke(micron::forward<Fn>(fn), args...);
    uintptr_t raw = 0;
    micron::cbytecpy<sizeof(ret_t)>(reinterpret_cast<byte *>(&raw), reinterpret_cast<const byte *>(micron::addr(value)));
    payload->ret_val.store(reinterpret_cast<byte *>(raw), memory_order_release);
    payload->tag_val.store(static_cast<u8>(__thread_payload::tag::literal), memory_order_release);
  } else if constexpr ( micron::is_reference_v<result_t> ) {
    // A reference to a non-inline result remains owned by the caller.
    (void)micron::invoke(micron::forward<Fn>(fn), args...);
  } else {
    using storage = __thread_return_storage<ret_t>;
    auto *ret = new storage();
    payload->deleter = +[](byte *p) { delete reinterpret_cast<storage *>(p); };
    payload->ret_val.store(reinterpret_cast<byte *>(ret), memory_order_release);
    payload->tag_val.store(static_cast<u8>(__thread_payload::tag::heap), memory_order_release);
    ::new (static_cast<void *>(micron::addr(ret->value))) ret_t(micron::invoke(micron::forward<Fn>(fn), args...));
    ret->constructed = true;
  }
  posix::getrusage(posix::rusage_thread, payload->usage);
  return return_success;
}

inline i32
__worker_loop(__worker_payload *payload)
{
  for ( ;; ) {
    while ( payload->queue.empty() ) {
      u32 token = 1;
      payload->has_work.compare_exchange_strong(token, 0u, memory_order_acq_rel, memory_order_acquire);
      if ( payload->should_die.get(memory_order_seq_cst) && payload->has_work.get(memory_order_seq_cst) == 0 && payload->queue.empty() )
        return return_force;
      if ( !payload->queue.empty() ) break;
      wait_futex(payload->has_work.ptr(), 0);
    }
    payload->has_work.fetch_or(1, memory_order_release);
    while ( !payload->queue.empty() ) payload->queue.execute();
    posix::rusage_t snapshot{};
    posix::getrusage(posix::rusage_thread, snapshot);
    payload->lock_usage();
    payload->usage = snapshot;
    payload->usage_seq.store(0, memory_order_release);
  }
}

inline i32
__worker_kernel(__worker_payload *payload)
{
  return __worker_loop(payload);
}

template<auto KFn, typename... Args> struct __launch_box {
  micron::tuple<Args...> args;
#if !defined(__micron_freestanding)
  pid_t *published_tid = nullptr;
#endif

  template<typename... U>
    requires(sizeof...(U) == sizeof...(Args))
  explicit __launch_box(U &&...values) : args(micron::forward<U>(values)...)
  {
  }

  static int
  entry(void *p)
  {
    auto *self = static_cast<__launch_box *>(p);
    __thread_exit_context context{ micron::get<0>(self->args), self, [](void *box) { delete static_cast<__launch_box *>(box); } };
    micron::__micron_thread_alive_word = &context;

    struct __exit_guard {
      ~__exit_guard() { __finish_thread(); }
    } cleanup;

    return __invoke(self, micron::make_index_sequence<sizeof...(Args)>{});
  }

  static void *
  trampoline(void *p)
  {
#if !defined(__micron_freestanding)
    auto *box = static_cast<__launch_box *>(p);
    __atomic_store_n(box->published_tid, static_cast<pid_t>(micron::__thread_id()), __ATOMIC_RELEASE);
#endif
#if defined(MICRON_ENABLE_ATTACH) && !defined(__micron_freestanding)
    if ( __attach_host_tls_init() ) {
      byte *base = __attach_pthread_base();
      __attach_frame_register(base);
      __attach_copy_registered_tdata(base);
    }
#endif
    entry(p);
    return nullptr;
  }

  static void
  destroy(__launch_box *self)
  {
    delete self;
  }

private:
  template<usize... I>
  static int
  __invoke(__launch_box *self, micron::index_sequence<I...>)
  {
    return KFn(static_cast<Args &&>(micron::get<I>(self->args))...);
  }
};

inline bool
__link_valid([[maybe_unused]] pid_t tid, [[maybe_unused]] unsigned long pth) noexcept
{
#if defined(__micron_freestanding)
  return tid != 0;
#else
  return pth != 0;
#endif
}

// NOTE: moving an already spawned thread (one whos kernel points back to a thread controlled control block is strictly UB
inline void
__thread_assert_movable_src([[maybe_unused]] pid_t tid, [[maybe_unused]] unsigned long pth)
{
  if ( __link_valid(tid, pth) )
    micron::exc<except::thread_error>("micron thread: cannot move a live/un-joined thread; join, cancel, or terminate it first");
}

// kernel tid for tgkill / identity
inline pid_t
__link_tid([[maybe_unused]] pid_t tid, [[maybe_unused]] unsigned long pth) noexcept
{
#if defined(__micron_freestanding)
  return tid;
#else
  return pth && tid > 0 && micron::syscall(SYS_thr_kill, tid, 0) != -error::no_process ? tid : 0;
#endif
}

// A readiness check leaves the native join token for join() or try_join().
inline int
__link_ready([[maybe_unused]] pid_t tid, [[maybe_unused]] long *ctid, [[maybe_unused]] unsigned long pth) noexcept
{
#if defined(__micron_freestanding)
  return micthread::try_join(ctid);
#else
  return __link_tid(tid, pth) > 0 ? static_cast<int>(error::busy) : 0;
#endif
}

struct __owned_stack_rollback {
  addr_t *&base;
  usize size;
  __thread_payload *payload = nullptr;
  bool armed = true;

  ~__owned_stack_rollback()
  {
    if ( !armed ) return;
    if ( base ) micron::try_unmap(base, size);
    base = nullptr;
    if ( payload ) payload->clear();
  }
};

template<auto KFn, typename P, typename... KArgs>
void
__link_launch_sized([[maybe_unused]] pid_t &tid, [[maybe_unused]] long &ctid, [[maybe_unused]] micron::__tls_frame &tls,
                    [[maybe_unused]] unsigned long &pth, P *payload, addr_t *fstack, usize bytes, KArgs &&...kargs)
{
  if ( payload == nullptr || fstack == nullptr ) micron::exc<except::thread_error>("micron thread::__link_launch(): invalid arguments");
  __thread_handler();
  const auto reg = micthread::guard_stack(fstack, bytes);
  if ( !reg.low ) micron::exc<except::thread_error>("micron thread: invalid stack extent or guard page");

  struct __guard_rollback {
    addr_t *base;

    ~__guard_rollback()
    {
      if ( base ) micthread::__restore_guard(base);
    }
  } protection{ reg.low != fstack ? fstack : nullptr };

  using box_t = __launch_box<KFn, P *, micron::decay_t<KArgs>...>;
#if defined(__micron_freestanding)
  micron::__tls_frame frame{};

  struct __frame_rollback {
    micron::__tls_frame &frame;

    ~__frame_rollback()
    {
      if ( frame.base ) micron::__tls_release_frame(frame);
    }
  } rollback{ frame };
#if defined(__micron_attach_capable)
  // a guest (attached) thread's frame must be built by the host
  if ( micron::__micron_attach_info != nullptr ) {
    if ( micron::__micron_attach_info->make_child_frame(&frame) != 0 || frame.base == nullptr )
      micron::exc<except::thread_error>("micron thread::__link_launch(): host failed to build attached TLS");
  } else
#endif
  {
    frame = micron::__tls_make_child_frame();
    if ( frame.base == nullptr ) micron::exc<except::thread_error>("micron thread::__link_launch(): failed to build thread TLS");
  }
  auto *box = new box_t(payload, static_cast<KArgs &&>(kargs)...);
  pid_t t = posix::__thr_spawn(&box_t::entry, box, reg.low, reg.usable, reinterpret_cast<unsigned long>(frame.tp), &ctid);
  if ( micron::syscall_failed(t) ) {
    box_t::destroy(box);
    errno = static_cast<int>(micron::syscall_errno(t));
    micron::exc<except::thread_error>("micron thread::__link_launch(): thread failed to spawn");
  }
  tls = frame;
  frame = {};
  tid = t;
#else
  auto *box = new box_t(payload, static_cast<KArgs &&>(kargs)...);
  pthread_attr_t attr;
  int err = pthread_attr_init(&attr);
  if ( err != 0 ) {
    box_t::destroy(box);
    micron::exc<except::thread_error>("micron thread::__link_launch(): failed to initialize pthread attributes");
  }
  err = pthread_attr_setstack(&attr, reg.low, reg.usable);
  if ( err != 0 ) {
    pthread_attr_destroy(&attr);
    box_t::destroy(box);
    micron::exc<except::thread_error>("micron thread::__link_launch(): invalid pthread stack");
  }
  // FreeBSD can query only the caller's kernel id. Publish it before
  // entering user code, while the parent still owns the launch arguments.
  tid = 0;
  box->published_tid = &tid;
  pthread_t th{};
  err = pthread_create(&th, &attr, &box_t::trampoline, box);
  pthread_attr_destroy(&attr);
  if ( err != 0 ) {
    box_t::destroy(box);
    micron::exc<except::thread_error>("micron thread::__link_launch(): thread failed to spawn");
  }
  pth = reinterpret_cast<unsigned long>(th);
  while ( !__atomic_load_n(&tid, __ATOMIC_ACQUIRE) ) micron::yield();
#endif
  protection.base = nullptr;
}

template<usize Stack_Size, auto KFn, typename P, typename... KArgs>
void
__link_launch(pid_t &tid, long &ctid, micron::__tls_frame &tls, unsigned long &pth, P *payload, addr_t *fstack, KArgs &&...kargs)
{
  __link_launch_sized<KFn>(tid, ctid, tls, pth, payload, fstack, static_cast<usize>(Stack_Size), micron::forward<KArgs>(kargs)...);
}

inline int
__link_join([[maybe_unused]] pid_t tid, [[maybe_unused]] long *ctid, [[maybe_unused]] unsigned long pth)
{
  if ( !__link_valid(tid, pth) ) return 0;
#if defined(__micron_freestanding)
  if ( (micron::__micron_thread_alive_word && tid == micthread::self()) || micthread::join(ctid) != 0 )
    micron::exc<except::thread_error>("micron thread: failed to join worker before releasing its stack");
#else
  if ( pthread_join(reinterpret_cast<pthread_t>(pth), nullptr) != 0 )
    micron::exc<except::thread_error>("micron thread: failed to join worker before releasing its stack");
#endif
  return 0;
}

// non-blocking: 0 if exited/none, error::busy if still running
inline int
__link_try_join([[maybe_unused]] pid_t tid, [[maybe_unused]] long *ctid, [[maybe_unused]] unsigned long pth)
{
  if ( !__link_valid(tid, pth) ) return 0;
#if defined(__micron_freestanding)
  return micthread::try_join(ctid);
#elif __micron_freebsd_major >= 15
  return pthread_tryjoin_np(reinterpret_cast<pthread_t>(pth), nullptr);
#else
  const timespec_t expired{};
  const int result = pthread_timedjoin_np(reinterpret_cast<pthread_t>(pth), nullptr, reinterpret_cast<const ::timespec *>(&expired));
  return result == error::timed_out ? error::busy : result;
#endif
}

struct thread_attr_t {
  ~thread_attr_t() = default;

  thread_attr_t(pid_t a)
      : parent(a), pid(0), ctid(0), tls{}, pth(0), sched_policy(0), sched_priority(0), sched_niceness(0), detach_state(0), stack_size(0),
        stack_addr(nullptr)
  {
  }

  thread_attr_t(pid_t a, const pthread_attr_t &)
      : parent(a), pid(0), ctid(0), tls{}, pth(0), sched_policy(0), sched_priority(0), sched_niceness(0), detach_state(0), stack_size(0),
        stack_addr(nullptr)
  {
  }

  void
  clear()
  {
    pid = 0;
    ctid = 0;
    tls = micron::__tls_frame{};
    pth = 0;
    stack_size = 0;
    stack_addr = nullptr;
  }

  thread_attr_t(thread_attr_t &&o) noexcept
      : parent(o.parent), pid(o.pid), ctid(o.ctid), tls(o.tls), pth(o.pth), sched_policy(o.sched_policy), sched_priority(o.sched_priority),
        sched_niceness(o.sched_niceness), detach_state(o.detach_state), stack_size(o.stack_size), stack_addr(o.stack_addr)
  {
    o.pid = 0;
    o.ctid = 0;
    o.tls = micron::__tls_frame{};
    o.pth = 0;
    o.stack_size = 0;
    o.stack_addr = nullptr;
  }

  thread_attr_t &
  operator=(thread_attr_t &&o) noexcept
  {
    if ( this == &o ) return *this;
    parent = o.parent;
    pid = o.pid;
    ctid = o.ctid;
    tls = o.tls;
    pth = o.pth;
    sched_policy = o.sched_policy;
    sched_priority = o.sched_priority;
    sched_niceness = o.sched_niceness;
    detach_state = o.detach_state;
    stack_size = o.stack_size;
    stack_addr = o.stack_addr;
    o.pid = 0;
    o.ctid = 0;
    o.tls = micron::__tls_frame{};
    o.pth = 0;
    o.stack_size = 0;
    o.stack_addr = nullptr;
    return *this;
  }

  pid_t parent;
  pid_t pid;                    // kernel tid (freestanding; 0 = none/joined)
  long ctid;                     // thr_exit completion word (freestanding; address must stay stable while running)
  micron::__tls_frame tls;      // per-thread TLS block (freestanding; joiner frees)
  unsigned long pth;            // pthread_t handle (hosted backend)
  i32 sched_policy;
  u32 sched_priority;
  u32 sched_niceness;
  i32 detach_state;
  usize stack_size;
  addr_t *stack_addr;
};

inline thread_attr_t
__thread_attr_with_stack(pid_t parent, int policy, addr_t *stack, usize sz, int prio = 0) noexcept
{
  thread_attr_t a(parent);
  a.stack_addr = stack;
  a.stack_size = sz;
  a.sched_policy = policy;
  a.sched_priority = static_cast<u32>(prio);
  return a;
}

};      // namespace micron
