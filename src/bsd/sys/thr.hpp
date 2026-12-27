//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#pragma once

#include "../../bits/__abc_mt.hpp"

#include "../../bits/__arch.hpp"      // __micron_arch_*, __micron_no_ssp
#include "../../cmalloc.hpp"
#include "../../errno.hpp"
#include "../../kernel.hpp"
#include "../../type_traits.hpp"
#include "../__includes.hpp"

#include "sched.hpp"

#include "signal.hpp"
#include "system.hpp"

#include "types.hpp"
#include "../../exit.hpp"

namespace micron::posix
{
struct thr_param {
  void (*start_func)(void *);
  void *arg;
  void *stack_base;
  usize stack_size;
  void *tls_base;
  usize tls_size;
  long *child_tid;
  long *parent_tid;
  int flags;
  void *rtp;
  void *spare[3];
};
// preserve the signal mask and machine selectors returned by getcontext
struct __lwp_context {
  u32 flags;
#if defined(__micron_arch_amd64)
  byte __prefix[52];
  uintptr_t regs[26], tls;
  byte __rest[512];
#elif defined(__micron_arch_x86)
  byte __prefix[32];
  uintptr_t regs[19];
  byte __fp[644];
  uintptr_t tls;
  byte __rest[16];
#else
  byte __prefix[60];
  uintptr_t regs[34], tls;
  byte __rest[600];
#endif
};
#if defined(__micron_arch_amd64)
static_assert(sizeof(__lwp_context) == 784 && __builtin_offsetof(__lwp_context, regs) == 56);
#elif defined(__micron_arch_x86)
static_assert(sizeof(__lwp_context) == 776 && __builtin_offsetof(__lwp_context, tls) == 756);
#else
static_assert(sizeof(__lwp_context) == 944 && __builtin_offsetof(__lwp_context, regs) == 64);
#endif

inline int
thr_new(thr_param &param) noexcept
{
  const auto base = reinterpret_cast<uintptr_t>(param.stack_base);
  if ( !param.start_func || !base || !param.tls_base || param.stack_size < 4096 || param.stack_size > ~uintptr_t(0) - base )
    return -error::invalid_arg;
  if ( param.flags || param.rtp ) return -error::op_not_supported;
  alignas(16) __lwp_context ctx{};
  const auto result = micron::syscall(SYS_getcontext, &ctx);
  if ( result < 0 ) return static_cast<int>(result);
  ctx.flags = 0x80005;
  ctx.tls = reinterpret_cast<uintptr_t>(param.tls_base);
  const auto top = (base + param.stack_size) & ~uintptr_t(15);
#if defined(__micron_arch_x86)
  // preserve the segment selectors and enter with an aligned caller stack
  ctx.regs[6] = 0;
  ctx.regs[14] = reinterpret_cast<uintptr_t>(param.start_func);
  ctx.regs[17] = top - 20;
  *reinterpret_cast<uintptr_t *>(top - 20) = 0;
  *reinterpret_cast<void **>(top - 16) = param.arg;
#elif defined(__micron_arch_amd64)
  ctx.regs[0] = reinterpret_cast<uintptr_t>(param.arg);
  ctx.regs[12] = 0;
  ctx.regs[21] = reinterpret_cast<uintptr_t>(param.start_func);
  ctx.regs[24] = top - 8;
  *reinterpret_cast<uintptr_t *>(top - 8) = 0;
#else
  ctx.regs[0] = reinterpret_cast<uintptr_t>(param.arg);
  ctx.regs[29] = ctx.regs[30] = 0;
  ctx.regs[31] = top;
  ctx.regs[32] = reinterpret_cast<uintptr_t>(param.start_func);
#endif
  int id = 0;
  const auto r = micron::syscall(SYS__lwp_create, &ctx, 0, &id);
  if ( r < 0 ) return static_cast<int>(r);
  if ( param.parent_tid ) *param.parent_tid = id;
  if ( param.child_tid ) *param.child_tid = id;
  return 0;
}

struct __thr_start {
  int (*entry)(void *);
  void *arg;
  long *done;
};

[[noreturn]] inline void
__thr_entry(void *arg)
{
  const auto start = *static_cast<__thr_start *>(arg);
  __micron_join_word = start.done;
  const int result = start.entry(start.arg);
  micron::__thr_exit(result);
}

inline pid_t
__thr_spawn(int (*entry)(void *), void *arg, void *stack, usize size, unsigned long tls, long *done)
{
  if ( !entry || !stack || !tls || !done || size < 16384 ) return -error::invalid_arg;
  // Keep the launch record below the child's usable stack. It lives until join.
  const auto low = reinterpret_cast<uintptr_t>(stack);
  if ( size > ~uintptr_t(0) - low ) return -error::invalid_arg;
  const auto at = (low + 15) & ~uintptr_t(15);
  auto *record = reinterpret_cast<__thr_start *>(at);
  *record = { entry, arg, done };
  const auto base = at + 32;
  long tid = 0;
  thr_param param{};
  param.start_func = __thr_entry;
  param.arg = record;
  param.stack_base = reinterpret_cast<void *>(base);
  param.stack_size = size - (base - low);
  param.tls_base = reinterpret_cast<void *>(tls);
  param.parent_tid = &tid;
  *done = 0;
  const auto r = thr_new(param);
  if ( r < 0 ) return r;
  // an exiting worker may have already published the negative id
  long expected = 0;
  __atomic_compare_exchange_n(done, &expected, tid, false, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
  return static_cast<pid_t>(tid);
}

  template<auto Fn, typename... Args> struct __thr_payload {
    void *args[sizeof...(Args) ? sizeof...(Args) : 1];

    template<typename... Values>
    static __thr_payload *
    make(Values &&...values)
    {
      // Only publish fully constructed copies. A later copy can throw.
      auto *p = new __thr_payload{};

      struct rollback {
        __thr_payload *payload;

        ~rollback()
        {
          if ( payload ) __thr_payload::destroy(payload);
        }
      } guard{ p };

      if constexpr ( sizeof...(Args) ) {
        usize i = 0;
        ((p->args[i++] = new Args(static_cast<Values &&>(values))), ...);
      }
      guard.payload = nullptr;
      return p;
    }

    static int
    thunk(void *p)
    {
      auto *self = static_cast<__thr_payload *>(p);
      int rc = __invoke(self, micron::make_index_sequence<sizeof...(Args)>{});
      destroy(self);
      return rc;
    }

    static void
    destroy(__thr_payload *self)
    {
      __cleanup(self, micron::make_index_sequence<sizeof...(Args)>{});
      delete self;
    }

  private:
    template<usize... I>
    static int
    __invoke(__thr_payload *self, micron::index_sequence<I...>)
    {
      using ret_t = decltype(Fn(static_cast<Args &&>(*static_cast<Args *>(self->args[I]))...));
      if constexpr ( micron::is_same_v<ret_t, int> )
        return Fn(static_cast<Args &&>(*static_cast<Args *>(self->args[I]))...);
      else {
        Fn(static_cast<Args &&>(*static_cast<Args *>(self->args[I]))...);
        return 0;
      }
    }

    template<usize... I>
    static void
    __cleanup([[maybe_unused]] __thr_payload *self, micron::index_sequence<I...>)
    {
      (delete static_cast<Args *>(self->args[I]), ...);
    }
  };

}      // namespace micron::posix
