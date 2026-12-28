//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bits/__abc_mt.hpp"      // autofires MICRON_ABC_MT; must precede abcmalloc

#include "../__special/coroutine"

#include "../concepts.hpp"
#include "../memory/actions.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

#include "coro_core.hpp"
#include "frame.hpp"
#include "task.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// fork/join (continuation stealing)

namespace micron
{
namespace coro
{

namespace __impl
{

template<class F> struct __args_by_value: micron::true_type { };

template<class R, class... P> struct __args_by_value<R (*)(P...)>: micron::bool_constant<(... && !micron::is_reference<P>::value)> { };

template<class R, class... P>
struct __args_by_value<R (*)(P...) noexcept>: micron::bool_constant<(... && !micron::is_reference<P>::value)> { };

template<class M> struct __mfn_byval: micron::true_type { };

template<class R, class C, class... P>
struct __mfn_byval<R (C::*)(P...)>: micron::bool_constant<(... && !micron::is_reference<P>::value)> { };

template<class R, class C, class... P>
struct __mfn_byval<R (C::*)(P...) const>: micron::bool_constant<(... && !micron::is_reference<P>::value)> { };

template<class R, class C, class... P>
struct __mfn_byval<R (C::*)(P...) noexcept>: micron::bool_constant<(... && !micron::is_reference<P>::value)> { };

template<class R, class C, class... P>
struct __mfn_byval<R (C::*)(P...) const noexcept>: micron::bool_constant<(... && !micron::is_reference<P>::value)> { };

template<class F>
consteval bool
__fork_args_ok()
{
  using D = micron::decay_t<F>;
  if constexpr ( requires { &D::operator(); } )
    return __mfn_byval<decltype(&D::operator())>::value;
  else
    return __args_by_value<D>::value;
}

struct __no_slot { };

template<class I, class T>
inline constexpr bool __matches_slot
    = micron::is_same_v<I, __no_slot> || micron::is_same_v<I, eventual<T>> || (micron::is_same_v<I, T> && !micron::is_void_v<T>);

// NOTE: coroutine call operators can borrow their closure until the child frame is destroyed
template<class Maker> struct __owner: __fork_owner {
  Maker __make;

  explicit __owner(Maker &&__m) : __make(micron::move(__m))
  {
    __drop = [](__fork_owner *__p) noexcept { delete static_cast<__owner *>(__p); };
  }

  static void *
  operator new(usize __n) noexcept
  {
    return micron::fiber::__frame_alloc_aligned(__n, alignof(__owner));
  }

  static void
  operator delete(void *__p, usize __n) noexcept
  {
    micron::fiber::__frame_free(__p, __n);
  }
};

template<class T, bool Keep, class Maker>
task<T>
__make_child(__frame_base *__par, Maker &__make)
{
  if constexpr ( Keep ) {
    auto *__hold = new __owner<Maker>(micron::move(__make));
    if ( !__hold ) return {};
    __hold->__sibling = __par->__child_head;
    __par->__child_head = __hold;
    return __hold->__make();
  } else {
    return __make();
  }
}

template<class T, bool Keep, class Maker>
typename task<T>::__handle
__prepare(__frame_base *__par, Maker &__make, void *__dst, u8 __mode, const char *&__error) noexcept
{
  if ( !__dst && __mode != __rm_discard ) [[unlikely]] {
    __error = "micron::task: null result destination";
    return {};
  }
#if !defined(__micron_freestanding) || defined(__micron_eh)
  try {
#endif
    task<T> __child = __make_child<T, Keep>(__par, __make);
    if ( !__child.valid() ) [[unlikely]] {
      __error = "micron::task: failed to construct child";
    } else {
      auto &__cb = __child.handle().promise();
      if ( !__child.done() ) [[likely]] {
        if ( !__cb.__cancel ) __cb.__cancel = __par->__cancel;
        __cb.__ret = __dst;
        __cb.__ret_mode = __mode;
        return __child.release();
      }
      // NOTE: a task already at final suspend has a result but cannot be resumed
      if ( __cb.__state != 1 ) {
        __error = __cb.__err;
      } else if constexpr ( micron::is_void_v<T> ) {
        if ( __mode == __rm_eventual ) static_cast<eventual<void> *>(__dst)->__set();
      } else if constexpr ( micron::is_constructible_v<T, T &&> ) {
        __cb.__deliver(__dst, __mode, micron::move(__cb.__val).get());
      } else if ( __mode != __rm_discard ) {
        __error = "micron::task: completed result is not movable";
      }
    }
#if !defined(__micron_freestanding) || defined(__micron_eh)
  } catch ( ... ) {
    __error = "micron::task: child construction or delivery threw";
  }
#endif
  if ( __error && __mode == __rm_eventual ) static_cast<eventual<T> *>(__dst)->__set_error(__error);
  return {};
}
};      // namespace __impl

template<class T, class Maker, bool Keep = false> struct __fork_awaitable {
  void *__dst;      // eventual<T>* | T* | nullptr, interpreted per __mode
  u8 __mode;
  Maker __make;      // () -> task<T>

  bool
  await_ready() const noexcept
  {
    return false;
  }

  template<class P>
  std::coroutine_handle<>
  await_suspend(std::coroutine_handle<P> __parent) noexcept
  {
    __frame_base *__par = &__parent.promise();
    const char *__msg = nullptr;
    auto __ch = __impl::__prepare<T, Keep>(__par, __make, __dst, __mode, __msg);
    if ( !__ch ) [[unlikely]] {
      if ( __msg ) __par->__record_error(__msg);
      return __task_impl::__transfer(__parent, __parent);
    }
    auto &__cb = __ch.promise();
    __cb.__parent = __par;
    __cb.__sibling = __par->__child_head;      // link into the parent's reclaim list (owns the frame)
    __par->__child_head = &__cb;

    worker *__w = current_worker();
    __par->__pushed_kind = __frame_base::__kind_fork;                          // tag before the release-publish
    bool __published = (__w != nullptr) && __w->deque.push_bottom(__par);      // publish the parent continuation
    if ( __published ) {
      __notify_work();      // wake a parked worker if any (cheap when all busy)
    } else {
      __cb.__cont = __parent;
    }
    return __task_impl::__transfer(__parent, __ch);
  }

  void
  await_resume() noexcept
  {
  }
};

template<class T, class Maker> struct __call_awaitable {
  void *__dst;      // eventual<T>* | T* | nullptr, interpreted per __mode
  u8 __mode;
  Maker __make;      // () -> task<T>
  typename task<T>::__handle __h{};
  const char *__error = nullptr;

  ~__call_awaitable()
  {
    if ( __h ) __h.destroy();
  }

  bool
  await_ready() const noexcept
  {
    return false;
  }

  template<class P>
  std::coroutine_handle<>
  await_suspend(std::coroutine_handle<P> __parent) noexcept
  {
    __h = __impl::__prepare<T, false>(&__parent.promise(), __make, __dst, __mode, __error);
    if ( !__h ) return __task_impl::__transfer(__parent, __parent);
    __h.promise().__cont = __parent;
    return __task_impl::__transfer(__parent, __h);
  }

  void
  await_resume()
  {
    if ( __error ) [[unlikely]]
      __raise_eventual(__error);
    if ( __h && __h.promise().__state == 2 ) [[unlikely]]
      __raise_eventual(__h.promise().__err);
  }
};

// WARNING: a forked callable must take its arguments by value
namespace __impl
{
template<class> struct __is_eventual: micron::false_type { };

template<class T> struct __is_eventual<eventual<T>>: micron::true_type { };

template<class Fn, class I = __no_slot> struct __fork_binder {
  void *__dst;
  u8 __mode;
  Fn __fn;

  template<class... Args>
  [[nodiscard]] auto
  operator()(Args &&...__args)
  {
    static_assert(__impl::__fork_args_ok<Fn>(),
                  "micron::fork: a forked callable must take its arguments by value; a reference parameter binds "
                  "to the awaitable-owned argument copy and dangles when the continuation is stolen");
    using T = coro::__task_value_t<decltype(__fn(micron::forward<Args>(__args)...))>;
    static_assert(__matches_slot<I, T>, "micron::fork: result destination must match the child task type");
    auto __make
        = [__f = micron::move(__fn), ... __a = micron::forward<Args>(__args)]() mutable -> task<T> { return __f(micron::move(__a)...); };
    return __fork_awaitable<T, decltype(__make), !micron::is_pointer_v<micron::decay_t<Fn>>>{ __dst, __mode, micron::move(__make) };
  }
};

template<class Fn, class I = __no_slot> struct __call_binder {
  void *__dst;
  u8 __mode;
  Fn __fn;

  template<class... Args>
  [[nodiscard]] auto
  operator()(Args &&...__args)
  {
    static_assert(__impl::__fork_args_ok<Fn>(), "micron::call: a result-bound callable must take its arguments by value");
    using T = coro::__task_value_t<decltype(__fn(micron::forward<Args>(__args)...))>;
    static_assert(__matches_slot<I, T>, "micron::call: result destination must match the child task type");
    auto __make
        = [__f = micron::move(__fn), ... __a = micron::forward<Args>(__args)]() mutable -> task<T> { return __f(micron::move(__a)...); };
    return __call_awaitable<T, decltype(__make)>{ __dst, __mode, micron::move(__make) };
  }
};
};      // namespace __impl

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// fork: second-order spawn

// fork(eventual<T>& r, fn, args...)
// fork[&a, fn](args...) / fork(&a, fn)(..)
// fork(discard, fn)(args...)
struct __fork_fn {
  template<class T, class Fn, class... Args>
  [[nodiscard]] auto
  operator()(eventual<T> &__out, Fn &&__fn, Args &&...__args) const
  {
    static_assert(__impl::__fork_args_ok<Fn>(), "micron::fork: a forked callable must take its arguments BY VALUE");
    auto __make = [__fn = micron::forward<Fn>(__fn), ... __a = micron::forward<Args>(__args)]() mutable -> task<T> {
      return __fn(micron::move(__a)...);
    };
    return __fork_awaitable<T, decltype(__make), !micron::is_pointer_v<micron::decay_t<Fn>>>{ static_cast<void *>(&__out), __rm_eventual,
                                                                                              micron::move(__make) };
  }

  template<class I, class Fn>
    requires(!micron::is_function_v<I>)
  [[nodiscard]] auto
  operator()(I *__ret, Fn &&__fn) const
  {
    constexpr u8 __m = __impl::__is_eventual<I>::value ? __rm_eventual : __rm_lvalue;
    return __impl::__fork_binder<micron::decay_t<Fn>, I>{ static_cast<void *>(__ret), __m, micron::forward<Fn>(__fn) };
  }

  template<class I, class Fn>
    requires(!micron::is_function_v<I>)
  [[nodiscard]] auto
  operator[](I *__ret, Fn &&__fn) const
  {
    return (*this)(__ret, micron::forward<Fn>(__fn));
  }

  template<class Fn>
  [[nodiscard]] auto
  operator()(discard_t, Fn &&__fn) const
  {
    return __impl::__fork_binder<micron::decay_t<Fn>>{ nullptr, __rm_discard, micron::forward<Fn>(__fn) };
  }

  template<class Fn>
  [[nodiscard]] auto
  operator[](discard_t, Fn &&__fn) const
  {
    return (*this)(discard, micron::forward<Fn>(__fn));
  }
};

inline constexpr __fork_fn fork{};

// call: serial async child
//
// call(fn, args...)
// call[&a, fn](args...) / call(&a, fn)(..)
// call(discard, fn)(args...)
struct __call_fn {
  template<class I, class Fn>
    requires(!micron::is_function_v<I>)
  [[nodiscard]] auto
  operator()(I *__ret, Fn &&__fn) const
  {
    constexpr u8 __m = __impl::__is_eventual<I>::value ? __rm_eventual : __rm_lvalue;
    return __impl::__call_binder<micron::decay_t<Fn>, I>{ static_cast<void *>(__ret), __m, micron::forward<Fn>(__fn) };
  }

  template<class I, class Fn>
    requires(!micron::is_function_v<I>)
  [[nodiscard]] auto
  operator[](I *__ret, Fn &&__fn) const
  {
    return (*this)(__ret, micron::forward<Fn>(__fn));
  }

  template<class Fn>
  [[nodiscard]] auto
  operator()(discard_t, Fn &&__fn) const
  {
    return __impl::__call_binder<micron::decay_t<Fn>>{ nullptr, __rm_discard, micron::forward<Fn>(__fn) };
  }

  template<class Fn>
  [[nodiscard]] auto
  operator[](discard_t, Fn &&__fn) const
  {
    return (*this)(discard, micron::forward<Fn>(__fn));
  }

  template<class Fn, class... Args>
  [[nodiscard]] auto
  operator()(Fn &&__fn, Args &&...__args) const
  {
    return micron::forward<Fn>(__fn)(micron::forward<Args>(__args)...);
  }
};

inline constexpr __call_fn call{};

struct __join_awaitable {
  __frame_base *__self = nullptr;

  bool
  await_ready() const noexcept
  {
    return false;
  }

  template<class P>
  std::coroutine_handle<>
  await_suspend(std::coroutine_handle<P> __h) noexcept
  {
    __self = &__h.promise();
    return __task_impl::__transfer(__h, __join_suspend(__self));
  }

  void
  await_resume()
  {
    if ( __self != nullptr ) {
      __join_resume(__self);
      if ( const char *__e = __self->__take_error() ) [[unlikely]]
        __raise_eventual(__e);
    }
  }
};

struct __join_tag {
  __join_awaitable
  operator co_await() const noexcept
  {
    return {};
  }
};

inline constexpr __join_tag join{};

};      // namespace coro
};      // namespace micron
