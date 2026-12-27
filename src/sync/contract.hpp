//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bits/__abc_mt.hpp"
#include "../mutex/locks/spin_lock.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

#include "../queue/lambda_queue.hpp"
#include "../queue/queue.hpp"

#include "../atomic/atomic.hpp"

#include "../chrono.hpp"
#include "pause.hpp"

#include "../thread/spawn.hpp"

namespace micron
{

// contract{} has nothing to do with cpp26 contracts other than borrowing it's name and gen. terminology (because it sounds nice).
// contracts are a high-level process synchronization system, by which you are able to (with near zero abstraction cost) make certain
// guarantees as to the state of your process. can be used either in multithreaded environments, or singlethreaded. on contract
// construction, achieved by passing in a function + args, a new contract is created, but it isn't yet signed off. once sign(contract_state)
// is called (either with void add. arg, or another function - 'the enforcing func') the contract is then being enforced. on destructor,
// or a valid trigger condition of the enforcing func, the contract runs, resulting in either having fulfilled your obligation, or a
// contract violation.

enum class contract_state : i32 { lenient, enforcing, strict, __end };

template<contract_state S, typename T> class contract;

template<contract_state S, typename T, typename Fn>
void
violation(contract<S, T> *c, Fn *fn)
{
  (void)c;
  if constexpr ( S == contract_state::lenient ) {
    (void)fn;
  } else if constexpr ( S == contract_state::enforcing ) {
    // enforcing: run the (optional) enforcing callback; if it returns true the breach is fatal -> abort; abort() is noreturn and safe to
    // call from anywhere (incl. a destructor), unlike exc<>
    if ( fn != nullptr && fn->call() ) micron::abort();
  } else if constexpr ( S == contract_state::strict ) {
    exc<except::future_error>("contract::violation(): strict enforcement, contract violation detected");
  }
}

template<typename T> using requirement_t = micron::atomic_token<T>;

template<contract_state S, typename T> class contract
{

  struct fn_base_t {
    virtual bool call() = 0;
    virtual ~fn_base_t() = default;
  };

  template<typename Fn> struct fn_t: fn_base_t {
    Fn fn;

    fn_t(Fn &&f) : fn(micron::move(f)) { }

    bool
    call() override
    {
      if constexpr ( !micron::is_same_v<micron::invoke_result_t<Fn>, void> )
        return fn();
      else
        static_assert(false, "contract function must return");
    }
  };

  enum class phase : u8 { idle, editing, running, stopping, passed, breached, reporting, reported };
  micron::atomic_token<phase> __phase;
  fduration_t __duration;
  // Enforcement runs once on the waiting or destroying thread.
  fn_base_t *__enforcing_fn;
  // the condition function determines whether the contract succeeds/is satisfied or not
  fn_base_t *__condition_fn;
  // may be added to the contract, all must evaluate to true for the contract to succeed
  micron::queue<requirement_t<T> *> __requirements;

  static bool
  __busy(phase p) noexcept
  {
    return p == phase::editing || p == phase::running || p == phase::stopping || p == phase::reporting;
  }

  phase
  __join() const
  {
    for ( ;; ) {
      const auto p = __phase.get(memory_order::acquire);
      if ( !__busy(p) ) return p;
      cpu_pause<5000>();
    }
  }

  // Reserve configuration before touching callbacks or the requirement queue.
  // Restore the previous result on failure, including when go() cannot launch.
  struct __edit {
    contract &owner;
    phase previous;
    bool started = false;
    bool installed = false;

    explicit __edit(contract &c) : owner(c), previous(c.__phase.get(memory_order::acquire))
    {
      if ( __busy(previous) || !c.__phase.compare_exchange_strong(previous, phase::editing, memory_order::acq_rel) )
        exc<except::future_error>("micron::contract is in use");
    }

    ~__edit()
    {
      if ( started ) return;
      if ( installed ) {
        delete owner.__enforcing_fn;
        owner.__enforcing_fn = nullptr;
      }
      owner.__phase.store(previous, memory_order::release);
    }

    void
    launch()
    {
      if ( !owner.__condition_fn ) exc<except::future_error>("micron::contract has no condition");
      owner.__phase.store(phase::running, memory_order::release);
      owner.__spawn_worker();
      started = true;
    }
  };

  bool
  __all_satisfied(void)
  {
    for ( requirement_t<T> *const *it = __requirements.begin(); it != __requirements.end(); ++it ) {
      requirement_t<T> *req = *it;
      if ( req == nullptr || !req->get(memory_order_acquire) ) return false;
    }
    if ( __condition_fn != nullptr && !__condition_fn->call() ) return false;
    return true;
  }

  bool
  __evaluate(fduration_t budget)
  {
    if ( __phase.get(memory_order::acquire) == phase::stopping ) return true;
    const fduration_t deadline = micron::steady_clock::now() + budget;
    const fduration_t slice = budget > 50.0 ? 50.0 : (budget < 1.0 ? budget : budget / 4.0);
    while ( !__all_satisfied() ) {
      if ( !(budget > 0) || micron::steady_clock::now() >= deadline ) return false;
      if ( __phase.get(memory_order::acquire) == phase::stopping ) break;
      sleep_duration(slice);
      if ( __phase.get(memory_order::acquire) == phase::stopping ) break;
    }
    return true;
  }

  bool
  __check(fduration_t budget) noexcept
  {
#if defined(__micron_exceptions)
    try {
      return __evaluate(budget);
    } catch ( ... ) {
      return false;
    }
#else
    return __evaluate(budget);
#endif
  }

  void
  __spawn_worker()
  {
    // A cooperative cancellation exits at a checkpoint without returning
    // through operator(). Both paths destroy the executing launch object.
    struct worker {
      contract *owner;
      bool entered = false;
      bool ok = false;

      void
      operator()() noexcept
      {
        entered = true;
        ok = owner->__check(owner->__duration);
      }

      ~worker()
      {
        if ( !entered ) return;
        // Only this worker relinquishes its reference. satisfy() merely
        // requests success while a predicate may still be executing.
        auto expected = phase::running;
        if ( !owner->__phase.compare_exchange_strong(expected, ok ? phase::passed : phase::breached, memory_order::acq_rel) )
          owner->__phase.store(phase::passed, memory_order::release);
      }
    };

    go(worker{ this });
  }

  void
  __report()
  {
    if constexpr ( S == contract_state::enforcing ) {
      auto expected = phase::breached;
      if ( !__phase.compare_exchange_strong(expected, phase::reporting, memory_order::acq_rel) ) return;

      struct __finish {
        atomic_token<phase> &state;

        ~__finish() { state.store(phase::reported, memory_order::release); }
      } finish{ __phase };

      violation(this, __enforcing_fn);
    }
  }

public:
  constexpr static contract_state State = S;

  ~contract()
  {
    auto p = __join();
    if ( p == phase::idle && __condition_fn && !__check(0) ) __phase.store(phase::breached, memory_order::release);
    __report();
    delete __enforcing_fn;
    delete __condition_fn;
  }

  contract(void) = delete;

  template<typename Fn, typename... Args>
  contract(Fn &&fn, Args &&...args)
      : __phase{ phase::idle }, __duration{ 0 }, __enforcing_fn(nullptr), __condition_fn(nullptr), __requirements{}
  {
    auto __fn = [f = micron::forward<Fn>(fn), ... a = micron::forward<Args>(args)]() mutable { return f(a...); };
    __condition_fn = new fn_t<decltype(__fn)>(micron::move(__fn));
  }

  contract(const contract &o) = delete;

  contract(contract &&o)
      : __phase{ o.__join() }, __duration{ o.__duration }, __enforcing_fn(o.__enforcing_fn), __condition_fn(o.__condition_fn),
        __requirements{ micron::move(o.__requirements) }
  {
    o.__condition_fn = nullptr;
    o.__enforcing_fn = nullptr;
    o.__phase.store(phase::idle, memory_order::release);
  };

  contract &operator=(const contract &) = delete;
  contract &operator=(contract &&o) = delete;

  void
  sign(void)
  {
    __edit edit(*this);
    edit.launch();
  }

  template<typename Fn, typename... Args>
    requires(micron::is_invocable_v<Fn, Args...>)
  void
  sign(Fn &&fn, Args &&...args)
  {
    __edit edit(*this);
    if ( __enforcing_fn != nullptr ) exc<except::future_error>("contract::sign(): already has a stored enforcing function");
    auto __fn = [f = micron::forward<Fn>(fn), ... a = micron::forward<Args>(args)]() mutable { return f(a...); };
    __enforcing_fn = new fn_t<decltype(__fn)>(micron::move(__fn));
    edit.installed = true;
    edit.launch();
  }

  void
  satisfy(void)
  {
    auto expected = phase::running;
    __phase.compare_exchange_strong(expected, phase::stopping, memory_order::acq_rel);
  }

  void
  wait(void)
  {
    if ( __join() != phase::breached ) return;
    if constexpr ( S == contract_state::strict )
      violation(this, static_cast<fn_base_t *>(nullptr));
    else
      __report();
  }

  bool
  violated(void) const
  {
    const auto p = __phase.get(memory_order::acquire);
    return p == phase::breached || p == phase::reporting || p == phase::reported;
  }

  void
  duration(fduration_t tm)
  {
    __edit edit(*this);
    __duration = tm;
  }

  template<typename Fn, typename... Args>
  void
  enforce(Fn &&fn, Args &&...args)
  {
    __edit edit(*this);
    auto __fn = [f = micron::forward<Fn>(fn), ... a = micron::forward<Args>(args)]() mutable { return f(a...); };
    auto *replacement = new fn_t<decltype(__fn)>(micron::move(__fn));
    delete __enforcing_fn;
    __enforcing_fn = replacement;
  }

  template<typename... Args>
    requires((micron::is_same_v<micron::__remove_cvref_t<Args>, requirement_t<T>> && ...))
  void
  require(Args &...args)
  {
    __edit edit(*this);
    (__requirements.push(micron::addressof(args)), ...);
  }
};
};      // namespace micron
