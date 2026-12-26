//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "../bits/__arch.hpp"
#if defined(__micron_arch_wasm32)
#error "micron: native thread arenas and scheduling types are unavailable on wasm; use micron::thread or micron::wasm::spawn"
#else

#include "../bits/__abc_mt.hpp"      // autofires MICRON_ABC_MT; must precede abcmalloc

#include "../array/iarray.hpp"
#include "../mutex/locks.hpp"
#include "../stack.hpp"
#include "../string/sstring.hpp"
#include "../string/unistring.hpp"
#include "../vector/ivector.hpp"

#include "../algorithm/algorithm.hpp"
#include "../bsd/sys/system.hpp"

#include "../numerics.hpp"
#include "../type_traits.hpp"
#include "cpu.hpp"
#include "thread.hpp"

// #define ABSURD_THREAD_COUNT
// #define HIGH_THREAD_COUNT

namespace micron
{

// NOTE: maximum of 1024 threads, this is a conservative limit, but there's almost no legitimate instance where you would
// want to be running more threads than this due to a) few machines have this many cores, b) see a
// this is solely meant as a memory saving measure, if you need more threads increase the limit or define one of the
// macros below
#if defined(ABSURD_THREAD_COUNT)
constexpr static const u32 maximum_threads = (1 << 15);      // 32768
#elif defined(MICRON_HIGH_THREAD_COUNT)
constexpr static const u32 maximum_threads = (1 << 12);      // 4096
#elif !defined(MICRON_LOW_THREAD_COUNT)
constexpr static const u32 maximum_threads = (1 << 10);      // 1024
#else
constexpr static const u32 maximum_threads = (1 << 8);      // 256
#endif
constexpr static const u32 concurrent_threads = 32;      // reasoning, afaik the cpu with the highest number of threads on a single socket
                                                         // has 256 threads. reduced for performance/mem usage reasons

template<typename Tr> struct thread_t {
  cpu_t<true> cpu_mask;      // cpu mask for that specific thread
  Tr thread;                 // all other attributes are in thread

  thread_t(void) : cpu_mask{}, thread{} { }

  template<typename... Args> thread_t(const cpu_t<true> &c, Args &&...args) : cpu_mask(c), thread(micron::forward<Args>(args)...) { }

  const Tr &
  operator()(void) const
  {
    return thread;
  }

  Tr &
  operator()(void)
  {
    return thread;
  }

  sstring<32, char>
  name() const
  {
    sstring<32, char> n = {};
    const auto tid = thread.native_handle();
    if ( tid <= 0 || micthread::get_name(tid, n.data(), 32) != 0 )
      n = "couldn't get name";
    else
      n.adjust_size();
    return n;
  }

  posix::rusage_t
  stats(void) const
  {
    return thread.stats();
  }

  const auto &
  attrs(void) const
  {
    return thread.attrs();
  }
};

// NOTE: not for external usage, always call from /spawn.hpp
namespace arena
{
class __empty_arena
{
};

inline bool
__match_tid(pid_t tid, unsigned long handle) noexcept
{
  return tid > 0 && static_cast<unsigned long>(tid) == handle;
}

inline void
__adjust_priority(pid_t tid, i64 delta)
{
  if ( tid <= 0 || !delta ) return;
  // Nice values apply to a whole process. rtprio_thread preserves the worker's class.
  struct {
    u16 type, priority;
  } rt{};
  if ( micron::syscall(SYS_rtprio_thread, 0 /* RTP_LOOKUP */, tid, &rt) < 0 ) return;
  const i64 next = rt.priority + delta;
  rt.priority = static_cast<u16>(next < 0 ? 0 : (next > 31 ? 31 : next));
  micron::syscall(SYS_rtprio_thread, 1 /* RTP_SET */, tid, &rt);
}

// Arenas are structures meant to hold and oversee a collection of threads
// __default_arena is the standard arena structure, containing regular threads, nothing special.
// runs on a stack for performance reasons, it's possible to stall out or overload the arena by having the last added
// thread busy while other threads wait for recollection, be warned, use parallel arenas if those workloads are likely
template<umax_t Sz = thread_stack_size, typename Tr = group_thread<Sz>>
  requires(!micron::is_same_v<Tr, auto_thread<>>)      // we don't want to use auto_threads in an arena
class __default_arena
{
  micron::fsstack<thread_t<Tr>, maximum_threads> threads;
  mutable micron::mutex mtx;

  bool
  __verify_domain(const thread_t<Tr> *ptr) const
  {
    for ( usize i = 0; i < threads.size(); ++i )
      if ( &threads[i] == ptr ) return true;
    return false;
  }

  // CPU numbers in the caller's affinity mask may be sparse, even on a
  // machine reporting only a handful of available cores.
  void
  __least_busy(cpu_t<true> &c) const
  {
    posix::cpu_set_t allowed;
    if ( posix::sched_getaffinity(0, sizeof(allowed), allowed) < 0 ) allowed = c.get();
    u32 load[posix::cpu_setsize]{};
    for ( usize i = 0; i < threads.size(); ++i ) {
      const auto &worker = threads[i].thread;
      if ( !worker.alive() ) continue;
      const auto tid = worker.thread_id();
      posix::cpu_set_t mask;
      if ( tid <= 0 || posix::sched_getaffinity(tid, sizeof(mask), mask) < 0 ) continue;
      for ( usize k = 0; k < posix::cpu_setsize; ++k )
        if ( mask.cpu_isset(k) ) ++load[k];
    }
    usize best = posix::cpu_setsize;
    for ( usize k = 0; k < posix::cpu_setsize; ++k )
      if ( allowed.cpu_isset(k) && (best == posix::cpu_setsize || load[k] < load[best]) ) best = k;
    if ( best != posix::cpu_setsize ) {
      c.clear();
      c.get().cpu_set(best);
    }
  }

  template<typename Func, typename... Args>
  auto &
  __create(const cpu_t<true> &mask, bool pin, u32 priority, Func &&f, Args &&...args)
  {
    if ( threads.full_or_overflowed() ) [[unlikely]]
      micron::exc<except::thread_error>("micron arena::create(): arena is full");
    auto *stack = micron::addrmap(Sz);
    if ( !micthread::__stack_extent_valid(stack, Sz) ) {
      if ( stack && !micron::mmap_failed(stack) ) micron::try_unmap(stack, Sz);
      micron::exc<except::thread_error>("micron arena::create(): invalid stack mapping");
    }
    auto attrs = micron::__thread_attr_with_stack(posix::getpid(), priority ? posix::sched_fifo : posix::sched_other, stack, Sz, priority);
    threads.emplace(mask, micron::move(attrs), micron::forward<Func>(f), micron::forward<Args>(args)...);
    auto &entry = threads.top();
    const auto tid = entry.thread.native_handle();
    if ( tid > 0 && entry.thread.alive() ) {
      sstring<16> name = "arena/" + int_to_string_stack<u32, char, 12>(static_cast<u32>(threads.size()));
      micthread::set_name(tid, name.c_str());
      if ( pin ) posix::sched_setaffinity(tid, sizeof(mask.get()), mask.get());
      if ( priority ) {
        posix::sched_param sp{ .sched_priority = static_cast<int>(priority) };
        posix::sched_setscheduler(tid, posix::sched_fifo, sp);      // best effort, subject to scheduling privileges
      }
    }
    return entry;
  }

public:
  using type = thread_t<Tr>;
  using thread_class = Tr;

  ~__default_arena() { join_all(500); }

  __default_arena(void) : threads() { }

  __default_arena(const __default_arena &) = delete;
  __default_arena(__default_arena &&) = delete;
  __default_arena &operator=(const __default_arena &) = delete;
  __default_arena &operator=(__default_arena &&) = delete;

  template<typename Func, typename... Args>
    requires(micron::is_invocable_v<micron::decay_t<Func>, micron::decay_t<Args> &...>)
  auto &
  create(Func f, Args &&...args)
  {
    micron::lock_guard l(mtx);
    return __create(cpu_t<true>{}, false, 0, micron::move(f), micron::forward<Args>(args)...);
  }

  template<typename Func, typename... Args>
    requires(micron::is_invocable_v<micron::decay_t<Func>, micron::decay_t<Args> &...>)
  auto &
  create_at(usize n, Func f, Args &&...args)
  {
    micron::lock_guard l(mtx);
    cpu_t<true> c;
    c.clear();
    c.set_core(n);
    return __create(c, true, 0, micron::move(f), micron::forward<Args>(args)...);
  }

  template<typename Func, typename... Args>
    requires(micron::is_invocable_v<micron::decay_t<Func>, micron::decay_t<Args> &...>)
  auto &
  create_realtime_at(usize n, u32 priority, Func f, Args &&...args)
  {
    if ( !priority || priority > 99 ) micron::exc<except::thread_error>("micron arena: invalid FIFO priority");
    micron::lock_guard l(mtx);
    cpu_t<true> c;
    c.clear();
    c.set_core(n);
    return __create(c, true, priority, micron::move(f), micron::forward<Args>(args)...);
  }

  template<typename Func, typename... Args>
    requires(micron::is_invocable_v<micron::decay_t<Func>, micron::decay_t<Args> &...>)
  auto &
  create_realtime_at(usize n, Func f, Args &&...args)
  {
    return create_realtime_at(n, 1, micron::move(f), micron::forward<Args>(args)...);
  }

  template<typename Func, typename... Args>
    requires(micron::is_invocable_v<micron::decay_t<Func>, micron::decay_t<Args> &...>)
  auto &
  create_burden(Func f, Args &&...args)
  {
    micron::lock_guard l(mtx);
    cpu_t<true> c;
    __least_busy(c);
    return __create(c, true, 0, micron::move(f), micron::forward<Args>(args)...);
  }

  template<typename Func, typename... Args>
    requires(micron::is_invocable_v<micron::decay_t<Func>, micron::decay_t<Args> &...>)
  auto &
  create_burden_realtime(Func f, Args &&...args)
  {
    micron::lock_guard l(mtx);
    cpu_t<true> c;
    __least_busy(c);
    return __create(c, true, 1, micron::move(f), micron::forward<Args>(args)...);
  }

  void
  clean(void)
  {
    if ( join_all() ) micron::exc<except::thread_error>("micron arena::clean(): failed to join");
  }

  void
  force_clean(void)
  {
    {
      micron::lock_guard l(mtx);
      for ( usize i = 0; i < threads.size(); ++i ) {
        auto &worker = threads[i].thread;
        if ( !worker.alive() ) continue;
        worker.payload.park.store(__park_dying, memory_order_release);
        micron::wake_futex(worker.payload.park.ptr(), 1);
      }
    }
    clean();
  }

  // Never wait while holding the arena lock. A callback may need it to
  // inspect the arena or enqueue another child before it can finish.
  i32
  join_all(u64 retries = numeric_limits<u64>::max())
  {
    if ( micron::__micron_thread_alive_word ) {
      micron::lock_guard l(mtx);
      for ( usize i = 0; i < threads.size(); ++i )
        if ( __thread_owns(&threads[i].thread.payload) ) return error::deadlock;
    }
    for ( ;; ) {
      {
        micron::lock_guard l(mtx);
        if ( threads.empty() ) return 0;
        const int r = solo::try_join(threads.top().thread);
        if ( r == 0 ) {
          threads.pop();
          continue;
        }
        if ( r != error::busy ) return r;
      }
      if ( retries ) {
        --retries;
        __cpu_pause();
      } else {
        cpu_pause<10000>();
      }
    }
  }

  i32
  join(unsigned long pid, u64 retries = numeric_limits<u64>::max())
  {
    if ( !pid ) return error::invalid_arg;
    for ( ;; ) {
      int r = 0;
      {
        micron::lock_guard l(mtx);
        for ( usize i = 0; i < threads.size(); ++i ) {
          if ( !__match_tid(threads[i].thread.native_handle(), pid) ) continue;
          r = solo::try_join(threads[i].thread);
          break;
        }
      }
      if ( r != error::busy || retries == 0 ) return r;
      --retries;
      __cpu_pause();
    }
  }

  usize
  count() const
  {
    micron::lock_guard l(mtx);
    return threads.size();
  }

  ivector<const thread_t<Tr> *>
  list() const
  {
    micron::lock_guard l(mtx);
    ivector<const thread_t<Tr> *> r(0);
    for ( umax_t i = 0; i < threads.size(); ++i ) r = r.push_back(&threads[i]);
    return r;
  }

  void
  lower_priority(thread_t<Tr> &rf, const int n = 1)
  {
    micron::lock_guard l(mtx);
    if ( !__verify_domain(&rf) ) micron::exc<except::thread_error>("micron arena::lower_priority(): invalid thread");
    __adjust_priority(rf.thread.thread_id(), n);
  }

  void
  increase_priority(thread_t<Tr> &rf, const int n = 1)
  {
    micron::lock_guard l(mtx);
    if ( !__verify_domain(&rf) ) micron::exc<except::thread_error>("micron arena::increase_priority(): invalid thread");
    __adjust_priority(rf.thread.thread_id(), -static_cast<i64>(n));
    // NOTE: can't go below 0 without scheduling privileges
  }

  void
  move_thread(thread_t<Tr> &rf, const int to_core)
  {
    micron::lock_guard l(mtx);

    if ( !__verify_domain(&rf) ) micron::exc<except::thread_error>("micron arena::move_thread(): invalid thread");
    const auto tid = rf.thread.thread_id();
    if ( tid <= 0 || !rf.thread.alive() ) return;
    auto next = rf.cpu_mask;
    next.clear();
    next.set_core(to_core);
    if ( posix::sched_setaffinity(tid, sizeof(next.get()), next.get()) == 0 ) rf.cpu_mask = next;
  }

  // check if arena controls thread
  bool
  contains(const thread_t<Tr> &t) const
  {
    micron::lock_guard l(mtx);
    return __verify_domain(&t);
  }

  bool
  contains(const unsigned long pid) const
  {
    if ( !pid ) return false;
    micron::lock_guard l(mtx);
    for ( u64 i = 0; i < threads.size(); ++i )
      if ( __match_tid(threads[i].thread.native_handle(), pid) ) return true;
    return false;
  }

  posix::rusage_t
  stats(const unsigned long pid) const
  {
    if ( !pid ) return {};
    micron::lock_guard l(mtx);
    for ( u64 i = 0; i < threads.size(); ++i )
      if ( __match_tid(threads[i].thread.native_handle(), pid) ) return threads[i].thread.stats();
    return posix::rusage_t{};
  }

  posix::rusage_t
  stats(const thread_t<Tr> &t) const
  {
    micron::lock_guard l(mtx);
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::stats(): invalid thread");
    return t.stats();
  }

  auto
  sleep(thread_t<Tr> &t)
  {
    micron::lock_guard l(mtx);
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::sleep(): invalid thread");
    return t().sleep();
  }

  auto
  awaken(thread_t<Tr> &t)
  {
    micron::lock_guard l(mtx);
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::awaken(): invalid thread");
    return t().awaken();
  }

  void
  throttle(thread_t<Tr> &t)
  {
    micron::lock_guard l(mtx);
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::throttle(): invalid thread");
    t().sleep_second();
  }

  auto
  cancel(thread_t<Tr> &t)
  {
    if ( !contains(t) ) micron::exc<except::thread_error>("micron arena::cancel(): invalid thread");
    t().cancel();
  }

  auto
  await(thread_t<Tr> &t)
  {
    if ( !contains(t) ) micron::exc<except::thread_error>("micron arena::await(): invalid thread");
    t().wait_for();
  }

  auto
  lock()
  {
    return mtx.lock();
  }

  template<typename M>
  void
  unlock(M m)
  {
    (mtx.*m)();
  }
};

template<umax_t Sz = concurrent_thread_stack_size, typename Tr = void_thread<Sz>>
  requires(micron::is_same_v<Tr, void_thread<Sz>>)
class __concurrent_arena
{
  umax_t counter;
  umax_t add_counter;

  // Construct exactly the live prefix. A failed constructor leaves its
  // slot inactive and destruction visits only the preceding entries.
  union {
    thread_t<Tr> threads[concurrent_threads];
  };

  static_assert(sizeof(threads) == sizeof(micron::iarray<thread_t<Tr>, concurrent_threads>));
  static_assert(alignof(decltype(threads)) == alignof(micron::iarray<thread_t<Tr>, concurrent_threads>));
  addr_t *__stacks[concurrent_threads]{};      // arena owns the worker stacks. void_thread::__release() nulls
                                               // its own copy of stack_addr, so the arena must remember them
                                               // here to actually munmap at teardown (else every stack leaks).
  mutable micron::mutex mtx;

  static usize
  __mapping_size()
  {
#if defined(__micron_sanitize_tsan) && !defined(__micron_freestanding)
    // TSan's pthread interceptor needs more than 128 KiB above the guard.
    const usize minimum = auto_thread_stack_size + micthread::__guard_size();
    return Sz < minimum ? minimum : Sz;
#elif defined(__micron_arch_arm64) && !defined(__micron_freestanding)
    const usize minimum = 131072 + micthread::__guard_size();
    return Sz < minimum ? minimum : Sz;
#else
    return Sz;
#endif
  }

  void
  __free_stack(umax_t idx)
  {
    if ( __stacks[idx] == nullptr ) return;
    int r = micron::try_unmap(__stacks[idx], __mapping_size());
    __stacks[idx] = nullptr;
    if ( r < 0 ) {
      micron::exc<except::memory_error>("micron concurrent_arena::__free_stack(): failed to unmap thread stack");
    }
  }

  bool
  __verify_domain(const thread_t<Tr> *ptr) const
  {
    for ( usize i = 0; i < counter; ++i )
      if ( &threads[i] == ptr ) return true;
    return false;
  }

  template<typename... Args>
  auto &
  __create(Args &&...args)
  {
    micron::lock_guard l(mtx);
    if ( counter >= concurrent_threads ) micron::exc<except::thread_error>("micron concurrent_arena::create(): arena is full");
    const auto size = __mapping_size();
    auto *stack = micron::addrmap(size);
    if ( !stack || micron::mmap_failed(stack) )
      micron::exc<except::thread_error>("micron concurrent_arena::create(): failed to allocate stack");
    __owned_stack_rollback rollback{ stack, size };
    auto attrs = micron::__thread_attr_with_stack(posix::getpid(), posix::sched_other, stack, size);
    auto *worker = new (&threads[counter]) thread_t<Tr>{ cpu_t<true>{}, micron::move(attrs), micron::forward<Args>(args)... };
    __stacks[counter] = stack;
    rollback.armed = false;
    const auto index = static_cast<u32>(counter++);
    sstring<16> name = "c/" + int_to_string_stack<u32, char, 12>(index);
    micthread::set_name(worker->thread.native_handle(), name.c_str());
    return *worker;
  }

public:
  using type = thread_t<Tr>;
  using thread_class = Tr;

  ~__concurrent_arena() { __reset(); }

  __concurrent_arena(void) : counter{ 0 }, add_counter{ 0 } { }

  __concurrent_arena(const __concurrent_arena &) = delete;
  __concurrent_arena(__concurrent_arena &&) = delete;
  __concurrent_arena &operator=(const __concurrent_arena &) = delete;
  __concurrent_arena &operator=(__concurrent_arena &&) = delete;

  template<typename Func, typename... Args>
    requires(micron::is_invocable_v<micron::decay_t<Func>, micron::decay_t<Args> &...>)
  auto &
  create(Func f, Args &&...args)
  {
    return __create(micron::move(f), micron::forward<Args>(args)...);
  }

  auto &
  create(void)
  {
    return __create();
  }

  void clean(void) = delete;
  void force_clean(void) = delete;

  template<typename Fn, typename... Args>
    requires(micron::is_invocable_v<micron::decay_t<Fn>, micron::decay_t<Args> &...>)
  auto &
  add(Fn &&fn, Args &&...args)
  {
    thread_t<Tr> *slot;
    {
      micron::lock_guard l(mtx);
      if ( !counter ) micron::exc<except::thread_error>("micron concurrent_arena::add(): empty arena");
      slot = &threads[add_counter];
      slot->thread.payload.reserve();
      if ( ++add_counter == counter ) add_counter = 0;
    }
    // A full queue may have to wait for a worker which itself needs mtx.
    slot->thread.payload.publish(micron::forward<Fn>(fn), micron::forward<Args>(args)...);
    return static_cast<const thread_t<Tr> &>(*slot);
  }

  bool
  __current_worker() const
  {
    if ( !micron::__micron_thread_alive_word ) return false;
    micron::lock_guard l(mtx);
    for ( usize i = 0; i < counter; ++i )
      if ( __thread_owns(&threads[i].thread.payload) ) return true;
    return false;
  }

  void
  stop_all(void)
  {
    micron::lock_guard l(mtx);
    for ( usize i = 0; i < counter; ++i ) threads[i].thread.stop();
  }

  i32
  join_all(void)
  {
    usize n;
    {
      micron::lock_guard l(mtx);
      n = counter;
      for ( usize i = 0; i < n; ++i )
        if ( __thread_owns(&threads[i].thread.payload) ) return error::deadlock;
      for ( usize i = 0; i < n; ++i ) threads[i].thread.stop();
    }
    for ( usize i = 0; i < n; ) {
      {
        micron::lock_guard l(mtx);
        if ( i >= counter ) return 0;
        const int r = threads[i].thread.try_join();
        if ( !r ) {
          ++i;
          continue;
        }
        if ( r != error::busy ) return r;
      }
      __cpu_pause();
    }
    return 0;
  }

  // Ordinary join keeps the borrowed stacks mapped. Explicit pool shutdown
  // and arena destruction retire the slots and their mappings together.
  void
  __reset()
  {
    if ( join_all() != 0 ) micron::exc<except::thread_error>("micron concurrent_arena: cannot join worker");
    micron::lock_guard l(mtx);
    while ( counter ) {
      const auto i = --counter;
      threads[i].~type();
      __free_stack(i);
    }
    add_counter = 0;
  }

  usize
  count() const
  {
    micron::lock_guard l(mtx);
    return counter;
  }

  ivector<const thread_t<Tr> *>
  list() const
  {
    micron::lock_guard l(mtx);
    ivector<const thread_t<Tr> *> r(0);
    for ( umax_t i = 0; i < counter; ++i ) r = r.push_back(&threads[i]);
    return r;
  }

  void
  lower_priority(thread_t<Tr> &rf, const int n = 1)
  {
    micron::lock_guard l(mtx);
    if ( !__verify_domain(&rf) ) micron::exc<except::thread_error>("micron arena::lower_priority(): invalid thread");
    __adjust_priority(rf.thread.thread_id(), n);
  }

  void
  increase_priority(thread_t<Tr> &rf, const int n = 1)
  {
    micron::lock_guard l(mtx);
    if ( !__verify_domain(&rf) ) micron::exc<except::thread_error>("micron arena::increase_priority(): invalid thread");
    __adjust_priority(rf.thread.thread_id(), -static_cast<i64>(n));
    // NOTE: can't go below 0 without scheduling privileges
  }

  // check if arena controls thread
  bool
  contains(const thread_t<Tr> &t) const
  {
    micron::lock_guard l(mtx);
    return __verify_domain(&t);
  }

  bool
  contains(const unsigned long pid) const
  {
    if ( !pid ) return false;
    micron::lock_guard l(mtx);
    for ( u64 i = 0; i < counter; ++i )
      if ( __match_tid(threads[i].thread.native_handle(), pid) ) return true;
    return false;
  }

  posix::rusage_t
  stats(const unsigned long pid) const
  {
    if ( !pid ) return {};
    micron::lock_guard l(mtx);
    for ( u64 i = 0; i < counter; ++i )
      if ( __match_tid(threads[i].thread.native_handle(), pid) ) return threads[i].thread.stats();
    return posix::rusage_t{};
  }

  posix::rusage_t
  stats(const thread_t<Tr> &t) const
  {
    micron::lock_guard l(mtx);
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::stats(): invalid thread");
    return t.stats();
  }

  // Persistent workers do not expose the per-thread cancellation API.
  auto sleep(thread_t<Tr> &) = delete;
  auto awaken(thread_t<Tr> &) = delete;
  void throttle(thread_t<Tr> &) = delete;
  auto cancel(thread_t<Tr> &) = delete;

  auto
  await(thread_t<Tr> &t)
  {
    if ( !contains(t) || __thread_owns(&t.thread.payload) ) micron::exc<except::thread_error>("micron arena::await(): invalid worker");
    while ( t.thread.is_working() ) __cpu_pause();
  }

  auto
  lock()
  {
    return mtx.lock();
  }

  template<typename M>
  void
  unlock(M m)
  {
    (mtx.*m)();
  }
};

};      // namespace arena
};      // namespace micron

#endif      // __micron_arch_wasm32
