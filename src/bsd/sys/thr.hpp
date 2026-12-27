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
static_assert(sizeof(thr_param) == 13 * sizeof(long));

inline int
thr_new(thr_param &param) noexcept
{
  return static_cast<int>(micron::syscall(SYS_thr_new, &param, sizeof(param)));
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
  return r < 0 ? r : static_cast<pid_t>(tid);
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
