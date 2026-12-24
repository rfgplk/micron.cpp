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

#include "../type_traits.hpp"
#include "../types.hpp"

#include "../attributes.hpp"
#include "../config.hpp"

#include "arena.hpp"
#include "thread.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// thread pools
//
// available as freestanding (via micthread)

namespace micron
{

using standard_arena = arena::__default_arena<micron::thread_stack_size, micron::group_thread<>>;
using concurrent_arena = arena::__concurrent_arena<>;

inline standard_arena *__global_threadpool = nullptr;
inline concurrent_arena *__global_parallelpool = nullptr;

// Pool storage survives process teardown. Explicit shutdown drains work and
// releases owned stacks without changing pointers still visible to callers.
inline micron::mutex __pool_lifecycle;

inline concurrent_arena *
__parallel_pool() noexcept
{
  return __atomic_load_n(&__global_parallelpool, __ATOMIC_ACQUIRE);
}

gconstructor_ inline void
__make_threadarena(void)
{
  micron::lock_guard l(__pool_lifecycle);
  if ( __global_threadpool ) return;
  alignas(standard_arena) static unsigned char storage[sizeof(standard_arena)];
  __global_threadpool = new (static_cast<void *>(storage)) standard_arena();
}

extern "C" inline __attribute__((used)) void
__boot_threadpool(void)
{
  __make_threadarena();
}

gdestructor_ inline void
__destroy_threadarena(void)
{
}

#if defined(__micron_enable_concurrency_at_startup_var)
__attribute__((constructor))
#endif
inline void
__make_parallelarena(void)
{
  if ( auto *pool = __parallel_pool(); pool && pool->__current_worker() ) return;
  micron::lock_guard l(__pool_lifecycle);
  alignas(concurrent_arena) static unsigned char storage[sizeof(concurrent_arena)];
  auto *pool = __parallel_pool();
  if ( !pool ) pool = new (static_cast<void *>(storage)) concurrent_arena();
  if ( pool->count() ) return;
  const auto cores = cpu_count();
  const auto workers = cores < concurrent_threads ? cores : concurrent_threads;

  struct __rollback {
    concurrent_arena *pool;

    ~__rollback()
    {
      if ( pool ) pool->__reset();
    }
  } rollback{ pool };

  for ( unsigned i = 0; i < workers; ++i ) pool->create();
  rollback.pool = nullptr;
  __atomic_store_n(&__global_parallelpool, pool, __ATOMIC_RELEASE);
}

#if defined(__micron_enable_concurrency_at_startup_var)
__attribute__((destructor))
#endif
inline void
__destroy_parallelarena(void)
{
}

inline void
start_concurrent_pools(void)
{
  __make_parallelarena();
}

inline void
end_concurrent_pools(void)
{
  if ( auto *pool = __parallel_pool(); pool && pool->__current_worker() )
    micron::exc<except::thread_error>("micron pool: worker cannot join its own pool");
  micron::lock_guard l(__pool_lifecycle);
  if ( auto *pool = __parallel_pool() ) pool->__reset();
}

};      // namespace micron

#endif      // __micron_arch_wasm32
