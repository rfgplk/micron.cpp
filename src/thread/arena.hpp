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
#include "../linux/sys/system.hpp"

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
    if ( micthread::get_name(thread.native_handle(), n.data(), 32) != 0 ) n = "couldn't get name";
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

  addr_t *
  __create_stack(void) const
  {
    addr_t *fstack = micron::addrmap(Sz);
    if ( micron::mmap_failed(fstack) ) micron::exc<except::thread_error>("micron arena::__create_stack(): failed to allocate stack");
    return fstack;
  }

  bool
  __verify_domain(thread_t<Tr> *ptr)
  {
    if ( ptr < reinterpret_cast<thread_t<Tr> *>(&threads) or ptr > &threads.top() ) return false;
    return true;
  }

public:
  using type = thread_t<Tr>;
  using thread_class = Tr;

  ~__default_arena()
  {
    // forcing stops
    join_all(500);
    // force_clean();
  }

  __default_arena(void) : threads() { }

  __default_arena(const __default_arena &) = delete;
  __default_arena(__default_arena &&) = delete;
  __default_arena &operator=(const __default_arena &) = delete;
  __default_arena &operator=(__default_arena &&) = delete;

  // thread creation functions
  // Create a new thread automatically, without any config. Uses generally standard best practices config options
  template<typename Func, typename... Args>
    requires(micron::is_invocable_v<Func, Args...>)
  auto &
  create(Func f, Args &&...args)
  {
    micron::lock_guard l(mtx);
    // safety check
    if ( threads.full_or_overflowed() ) [[unlikely]]
      micron::exc<except::thread_error>("micron arena::create(): Arena is full or corrupted");
    addr_t *stack_ptr = __create_stack();
    thread_attr_t attrs = micron::__thread_attr_with_stack(posix::getpid(), posix::sched_other, stack_ptr, Sz);
    threads.emplace(cpu_t<true>(), micron::move(attrs), f, micron::forward<Args>(args)...);
    sstring<16> thread_name = "arena/" + int_to_string_stack<u32, char, 12>(static_cast<u32>(threads.size()));
    thread_name[15] = 0x0;
    micthread::set_name(threads.top().thread.native_handle(), thread_name.c_str());
    return threads.top();
  }

  // Create a new thread at a specific core/unit
  template<typename Func, typename... Args>
    requires(micron::is_invocable_v<Func, Args...>)
  auto &
  create_at(usize n, Func f, Args &&...args)
  {
    micron::lock_guard l(mtx);
    if ( threads.full_or_overflowed() ) [[unlikely]]
      micron::exc<except::thread_error>("micron arena::create(): Arena is full or corrupted");
    cpu_t<true> c;
    c.clear();
    c.set_core(n);
    addr_t *stack_ptr = __create_stack();

    thread_attr_t attrs = micron::__thread_attr_with_stack(posix::getpid(), posix::sched_other, stack_ptr, Sz);
    threads.emplace(c, micron::move(attrs), f, micron::forward<Args>(args)...);
    sstring<16> thread_name = "arena/" + int_to_string_stack<u32, char, 12>(static_cast<u32>(threads.size()));
    thread_name[15] = 0x0;
    micthread::set_name(threads.top().thread.native_handle(), thread_name.c_str());

    posix::sched_setaffinity(threads.top().thread.thread_id(), sizeof(c.get()), c.get());      // best-effort
    return threads.top();
  }

  template<typename Func, typename... Args>
    requires(micron::is_invocable_v<Func, Args...>)
  auto &
  create_realtime_at(usize n, Func f, Args &&...args)
  {
    micron::lock_guard l(mtx);
    if ( threads.full_or_overflowed() ) [[unlikely]]
      micron::exc<except::thread_error>("micron arena::create(): Arena is full or corrupted");
    cpu_t<true> c;
    c.clear();
    c.set_core(n);
    addr_t *stack_ptr = __create_stack();

    thread_attr_t attrs = micron::__thread_attr_with_stack(posix::getpid(), posix::sched_fifo, stack_ptr, Sz, 1);
    threads.emplace(c, micron::move(attrs), f, micron::forward<Args>(args)...);
    sstring<16> thread_name = "arena/" + int_to_string_stack<u32, char, 12>(static_cast<u32>(threads.size()));
    thread_name[15] = 0x0;
    micthread::set_name(threads.top().thread.native_handle(), thread_name.c_str());

    posix::sched_setaffinity(threads.top().thread.thread_id(), sizeof(c.get()), c.get());      // best-effort
    {
      posix::sched_param __sp{};
      __sp.sched_priority = 1;
      posix::sched_setscheduler(threads.top().thread.thread_id(), posix::sched_fifo, __sp);      // best-effort (needs CAP_SYS_NICE)
    }
    return threads.top();
  }

  // Create a new thread at a specific core that is currently more free than the rest
  template<typename Func, typename... Args>
    requires(micron::is_invocable_v<Func, Args...>)
  auto &
  create_burden(Func f, Args &&...args)
  {
    micron::lock_guard l(mtx);
    if ( threads.full_or_overflowed() ) [[unlikely]]
      micron::exc<except::thread_error>("micron arena::create(): Arena is full or corrupted");
    fvector<i32> cores(cpu_count());

    cpu_t<true> c;
    for ( u64 i = 0; i < threads.size(); ++i ) {
      c.clear();
      posix::sched_getaffinity(threads[i].thread.thread_id(), sizeof(c.get()), c.get());
      for ( u64 k = 0; k < cores.size(); ++k )
        if ( c[k] ) cores[k]++;
    }

    fvector<i32>::const_iterator smallest = min_at(cores);
    if ( smallest != cores.cbegin() ) {
      c.clear();
      c.set_core(smallest - cores.cbegin());
      goto start_thread;
    }
    c.clear();
    c.set_core(0);
  start_thread:
    addr_t *stack_ptr = __create_stack();
    thread_attr_t attrs = micron::__thread_attr_with_stack(posix::getpid(), posix::sched_other, stack_ptr, Sz);
    threads.emplace(c, micron::move(attrs), f, micron::forward<Args>(args)...);
    sstring<16> thread_name = "arena/" + int_to_string_stack<u32, char, 12>(static_cast<u32>(threads.size()));
    thread_name[15] = 0x0;
    micthread::set_name(threads.top().thread.native_handle(), thread_name.c_str());
    posix::sched_setaffinity(threads.top().thread.thread_id(), sizeof(c.get()), c.get());      // best-effort
    return threads.top();
  }

  template<typename Func, typename... Args>
    requires(micron::is_invocable_v<Func, Args...>)
  auto &
  create_burden_realtime(Func f, Args &&...args)
  {
    micron::lock_guard l(mtx);
    if ( threads.full_or_overflowed() ) [[unlikely]]
      micron::exc<except::thread_error>("micron arena::create(): Arena is full or corrupted");
    fvector<i32> cores(cpu_count());

    cpu_t<true> c;
    for ( u64 i = 0; i < threads.size(); ++i ) {
      c.clear();
      posix::sched_getaffinity(threads[i].thread.thread_id(), sizeof(c.get()), c.get());
      for ( u64 k = 0; k < cores.size(); ++k )
        if ( c[k] ) cores[k]++;
    }

    fvector<i32>::const_iterator smallest = min_at(cores);
    if ( smallest != cores.cbegin() ) {
      c.clear();
      c.set_core(smallest - cores.cbegin());
      goto start_thread;
    }
    c.clear();
    c.set_core(0);
  start_thread:
    addr_t *stack_ptr = __create_stack();
    thread_attr_t attrs = micron::__thread_attr_with_stack(posix::getpid(), posix::sched_fifo, stack_ptr, Sz, 1);
    threads.emplace(c, micron::move(attrs), f, micron::forward<Args>(args)...);
    sstring<16> thread_name = "arena/" + int_to_string_stack<u32, char, 12>(static_cast<u32>(threads.size()));
    thread_name[15] = 0x0;
    micthread::set_name(threads.top().thread.native_handle(), thread_name.c_str());
    posix::sched_setaffinity(threads.top().thread.thread_id(), sizeof(c.get()), c.get());      // best-effort
    {
      posix::sched_param __sp{};
      __sp.sched_priority = 1;
      posix::sched_setscheduler(threads.top().thread.thread_id(), posix::sched_fifo, __sp);      // best-effort (needs CAP_SYS_NICE)
    }
    return threads.top();
  }

  // cleanup functions
  void
  clean(void)
  {
    micron::lock_guard l(mtx);
    int r = 0;
    // NOTE: think about checking if thread is alive first before try_joining, although i believe the end result is the
    // same
    while ( !threads.empty() ) {
      // the thread might be busy, in which case stall until it ends operation
      if ( r = solo::try_join(threads.top().thread); r == error::busy ) {
        __cpu_pause();
        continue;
      } else if ( r == error::invalid_arg ) {
        micron::abort();
      }
      threads.pop();
    }
  }

  void
  force_clean(void)
  {
    micron::lock_guard l(mtx);
    int r = 0;
    while ( !threads.empty() ) {
      // the thread might be busy, in which case stall until it ends operation
      if ( r = solo::try_join(threads.top().thread); r == error::busy ) {
        solo::terminate(threads.top().thread);
      } else if ( r == error::invalid_arg ) {
        micron::abort();
      } else if ( r == 0 or r == error::no_process ) {
      }
      threads.pop();
    }
  }

  // NOTE: retries technically isn't forever, but it works
  i32
  join_all(u64 retries = numeric_limits<u64>::max())
  {
    micron::lock_guard l(mtx);
    int r = 0;
    while ( !threads.empty() ) {
      if ( threads.top().thread.alive() ) {
      retry_join:
        if ( r = solo::try_join(threads.top().thread); r == error::busy ) {
          cpu_pause<10000>();      // 10 us
          if ( --retries != 0 )
            goto retry_join;
          else
            goto force_join;
        } else if ( r == error::invalid_arg ) {
          micron::exc<except::thread_error>("micron arena::join_all(): invalid argument");
        } else if ( r == error::deadlock ) {
          micron::exc<except::thread_error>("micron arena::join_all(): deadlock occured");
          return r;
        } else if ( r == 0 or r == error::no_process ) {
          threads.pop();
        } else
          micron::exc<except::thread_error>("micron arena::join_all(): something went wrong");

      } else {
      force_join:
        solo::join(threads.top().thread);
        threads.pop();
      }
    }
    return 0;
  }

  i32
  join(pthread_t pid, u64 retries = numeric_limits<u64>::max())
  {
    // don't pop
    micron::lock_guard l(mtx);
    for ( u64 i = 0; i < threads.size(); ++i ) {
      if ( threads[i].thread.native_handle() != pid ) continue;
      int r = 0;
      do {
        r = solo::try_join(threads[i].thread);
        if ( r == error::busy ) {
          __cpu_pause();
          if ( retries == 0 ) return r;
          --retries;
          continue;
        }
        if ( r == error::invalid_arg ) return r;
        if ( r == 0 or r == error::no_process ) return 0;
      } while ( r == error::busy );
      return r;
    }
    return 0;
  }

  usize
  count() const
  {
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
    micron::set_priority(rf.priority + n, rf.thread.thread_id());
  }

  void
  increase_priority(thread_t<Tr> &rf, const int n = 1)
  {
    micron::lock_guard l(mtx);
    if ( !__verify_domain(&rf) ) micron::exc<except::thread_error>("micron arena::increase_priority(): invalid thread");
    micron::set_priority(rf.priority - n, rf.thread.thread_id());
    // NOTE: can't go below 0 without root or CAP_SYS_NICE
  }

  void
  move_thread(thread_t<Tr> &rf, const int to_core)
  {
    micron::lock_guard l(mtx);

    if ( !__verify_domain(&rf) ) micron::exc<except::thread_error>("micron arena::move_thread(): invalid thread");
    rf.cpu_mask.clear();
    rf.cpu_mask.set_core(to_core);
    posix::sched_setaffinity(rf.thread_id(), sizeof(rf.get()), rf.get());
  }

  // check if arena controls thread
  bool
  contains(const thread_t<Tr> &t) const
  {
    micron::lock_guard l(mtx);
    for ( u64 i = 0; i < threads.size(); ++i )
      if ( threads[i].thread.native_handle() == t.native_handle() ) return true;
    return false;
  }

  bool
  contains(const pthread_t pid) const
  {
    micron::lock_guard l(mtx);
    for ( u64 i = 0; i < threads.size(); ++i )
      if ( threads[i].thread.native_handle() == pid ) return true;
    return false;
  }

  posix::rusage_t
  stats(const pthread_t pid) const
  {
    micron::lock_guard l(mtx);
    for ( u64 i = 0; i < threads.size(); ++i )
      if ( threads[i].thread.native_handle() == pid ) return threads[i].thread.stats();
    return posix::rusage_t{};
  }

  posix::rusage_t
  stats(const thread_t<Tr> &t) const
  {
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::move_thread(): invalid thread");
    return t.stats();
  }

  auto
  sleep(thread_t<Tr> &t)
  {
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::move_thread(): invalid thread");
    return t().sleep();
  }

  auto
  awaken(thread_t<Tr> &t)
  {
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::move_thread(): invalid thread");
    return t().awaken();
  }

  void
  throttle(thread_t<Tr> &t)
  {
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::move_thread(): invalid thread");
    t().sleep_second();
  }

  auto
  cancel(thread_t<Tr> &t)
  {
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::move_thread(): invalid thread");
    t().cancel();
  }

  // WARNING: if a thread dies unexpectedly, and/or you kill/cancel it before it completes naturally, this WILL stall
  // forever. that is by design
  auto
  await(thread_t<Tr> &t)
  {
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::move_thread(): invalid thread");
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
  micron::iarray<thread_t<Tr>, concurrent_threads> threads;
  addr_t *__stacks[concurrent_threads]{};      // arena owns the worker stacks. void_thread::__release() nulls
                                               // its own copy of stack_addr, so the arena must remember them
                                               // here to actually munmap at teardown (else every stack leaks).
  mutable micron::mutex mtx;

  // The AArch64 GNU pthread backend requires 128 KiB above the guard.
#if defined(__micron_arch_arm64) && !defined(__micron_freestanding)
  static constexpr usize __mapping_size = Sz < 131072 + __micron_page_size_default ? 131072 + __micron_page_size_default : Sz;
#else
  static constexpr usize __mapping_size = Sz;
#endif

  addr_t *
  __create_stack(void) const
  {
    addr_t *fstack = micron::addrmap(__mapping_size);
    if ( micron::mmap_failed(fstack) )
      micron::exc<except::thread_error>("micron concurrent_arena::__create_stack(): failed to allocate stack");
    return fstack;
  }

  void
  __free_stack(umax_t idx)
  {
    if ( __stacks[idx] == nullptr ) return;
    int r = micron::try_unmap(__stacks[idx], __mapping_size);
    __stacks[idx] = nullptr;
    if ( r < 0 ) {
      micron::exc<except::memory_error>("micron concurrent_arena::__free_stack(): failed to unmap thread stack");
    }
  }

  bool
  __verify_domain(thread_t<Tr> *ptr)
  {
    if ( ptr < reinterpret_cast<thread_t<Tr> *>(&threads) or ptr > &threads.top() ) return false;
    return true;
  }

public:
  using type = thread_t<Tr>;
  using thread_class = Tr;

  ~__concurrent_arena()
  {
    stop_all();
    join_all();
    umax_t n = 0;
    {
      // NOTE: important so we don't race/lock accidentally
      micron::lock_guard l(mtx);
      n = counter;
    }
    for ( umax_t i = 0; i < n; ++i ) __free_stack(i);
  }

  __concurrent_arena(void) : counter{ 0 }, add_counter{ 0 }, threads() { }

  __concurrent_arena(const __concurrent_arena &) = delete;
  __concurrent_arena(__concurrent_arena &&) = delete;
  __concurrent_arena &operator=(const __concurrent_arena &) = delete;
  __concurrent_arena &operator=(__concurrent_arena &&) = delete;

  // thread creation functions
  template<typename Func, typename... Args>
    requires(micron::is_invocable_v<Func, Args...>)
  auto &
  create(Func f, Args &&...args)
  {
    micron::lock_guard l(mtx);
    if ( counter >= concurrent_threads ) micron::exc<except::thread_error>("micron concurrent_arena::create(): too many created threads");
    addr_t *stack_ptr = __create_stack();
    __owned_stack_rollback rollback{ stack_ptr, __mapping_size };
    thread_attr_t attrs = micron::__thread_attr_with_stack(posix::getpid(), posix::sched_other, stack_ptr, __mapping_size);
    // WARNING: important, make sure no temporaries are created
    auto __cn = cpu_t<true>();
    new (&threads.mut(counter)) thread_t<Tr>{ micron::move(__cn), micron::move(attrs), f, micron::forward<Args>(args)... };
    __stacks[counter] = stack_ptr;
    rollback.armed = false;
    sstring<16> thread_name = "c/" + int_to_string_stack<u32, char, 12>(static_cast<u32>(counter));
    thread_name[15] = 0x0;
    micthread::set_name(threads.mut(counter).thread.native_handle(), thread_name.c_str());
    return threads.mut(counter++);
  }

  auto &
  create(void)
  {
    micron::lock_guard l(mtx);
    if ( counter >= concurrent_threads ) micron::exc<except::thread_error>("micron concurrent_arena::create(): too many created threads");
    addr_t *stack_ptr = __create_stack();
    __owned_stack_rollback rollback{ stack_ptr, __mapping_size };
    thread_attr_t attrs = micron::__thread_attr_with_stack(posix::getpid(), posix::sched_other, stack_ptr, __mapping_size);
    // WARNING: important, make sure no temporaries are created
    auto __cn = cpu_t<true>();
    new (&threads.mut(static_cast<usize>(counter))) thread_t<Tr>{ micron::move(__cn), micron::move(attrs) };
    __stacks[counter] = stack_ptr;
    rollback.armed = false;
    sstring<16> thread_name = "c/" + int_to_string_stack<u32, char, 12>(static_cast<u32>(counter));
    thread_name[15] = 0x0;
    micthread::set_name(threads.mut(static_cast<usize>(counter)).thread.native_handle(), thread_name.c_str());
    return threads.mut(static_cast<usize>(counter++));
  }

  void clean(void) = delete;
  void force_clean(void) = delete;

  template<typename Fn, typename... Args>
    requires(micron::is_invocable_v<Fn, Args...>)
  auto &
  add(Fn &&fn, Args &&...args)
  {
    micron::lock_guard l(mtx);
    if ( !counter ) micron::exc<except::thread_error>("micron concurrent_arena::add(): empty arena");
    threads.mut(static_cast<usize>(add_counter)).thread[micron::forward<Fn &&>(fn), micron::forward<Args &&>(args)...];
    umax_t __ot = add_counter;
    if ( ++add_counter >= counter ) add_counter = 0;
    return threads[static_cast<usize>(__ot)];
  }

  void
  stop_all(void)
  {
    micron::lock_guard l(mtx);
    for ( umax_t i = 0; i < counter; ++i ) {
      threads.mut(i).thread.stop();
    }
  }

  // NOTE: retries technically isn't forever, but it works
  i32
  join_all(void)
  {
    micron::lock_guard l(mtx);
    for ( umax_t i = 0; i < counter; ++i ) {
      solo::join(threads.mut(i).thread);
    }
    return 0;
  }

  usize
  count() const
  {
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
    micron::set_priority(rf.priority + n, rf.thread.thread_id());
  }

  void
  increase_priority(thread_t<Tr> &rf, const int n = 1)
  {
    micron::lock_guard l(mtx);
    if ( !__verify_domain(&rf) ) micron::exc<except::thread_error>("micron arena::increase_priority(): invalid thread");
    micron::set_priority(rf.priority - n, rf.thread.thread_id());
    // NOTE: can't go below 0 without root or CAP_SYS_NICE
  }

  // check if arena controls thread
  bool
  contains(const thread_t<Tr> &t) const
  {
    micron::lock_guard l(mtx);
    for ( u64 i = 0; i < threads.size(); ++i )
      if ( threads[i].thread.native_handle() == t.native_handle() ) return true;
    return false;
  }

  bool
  contains(const pthread_t pid) const
  {
    micron::lock_guard l(mtx);
    for ( u64 i = 0; i < threads.size(); ++i )
      if ( threads[i].thread.native_handle() == pid ) return true;
    return false;
  }

  posix::rusage_t
  stats(const pthread_t pid) const
  {
    micron::lock_guard l(mtx);
    for ( u64 i = 0; i < threads.size(); ++i )
      if ( threads[i].thread.native_handle() == pid ) return threads[i].thread.stats();
    return posix::rusage_t{};
  }

  posix::rusage_t
  stats(const thread_t<Tr> &t) const
  {
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::move_thread(): invalid thread");
    return t.stats();
  }

  auto
  sleep(thread_t<Tr> &t)
  {
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::move_thread(): invalid thread");
    return t().sleep();
  }

  auto
  awaken(thread_t<Tr> &t)
  {
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::move_thread(): invalid thread");
    return t().awaken();
  }

  void
  throttle(thread_t<Tr> &t)
  {
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::move_thread(): invalid thread");
    t().sleep_second();
  }

  auto
  cancel(thread_t<Tr> &t)
  {
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::move_thread(): invalid thread");
    t().cancel();
  }

  // WARNING: if a thread dies unexpectedly, and/or you kill/cancel it before it completes naturally, this WILL stall
  // forever. that is by design
  auto
  await(thread_t<Tr> &t)
  {
    if ( !__verify_domain(&t) ) micron::exc<except::thread_error>("micron arena::move_thread(): invalid thread");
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

};      // namespace arena
};      // namespace micron

#endif      // __micron_arch_wasm32
