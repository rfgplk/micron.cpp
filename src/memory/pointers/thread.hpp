//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../mutex/locks.hpp"
#include "bits.hpp"

namespace micron
{
// shared_pointer implementation for use in threading
// Copy the owner before borrowing a pointer or reference across a concurrent assignment.
template<class Type> class thread_pointer
{
  shared_handler<Type> *control;
  mutable micron::mutex mtx;

  static shared_handler<Type> *
  __make_control(Type *p)
  {
    if ( !p ) return nullptr;
#if !defined(__micron_freestanding) || defined(__micron_eh)
    try {
      return __alloc::__impl_alloc(p, count_t{ 1 });
    } catch ( ... ) {
      __delete(p);
      throw;
    }
#else
    return __alloc::__impl_alloc(p, count_t{ 1 });
#endif
  }

  static void
  __release(shared_handler<Type> *old) noexcept
  {
    if ( old && --old->refs == 0 ) {
      __delete(old->pnt);
      __alloc::__impl_dealloc(old);
    }
  }

  // Snapshot the incoming owner first. Never run a user destructor under a pointer lock.
  void
  __replace(shared_handler<Type> *incoming) noexcept
  {
    shared_handler<Type> *old;
    {
      micron::lock_guard lock(mtx);
      old = micron::exchange(control, incoming);
    }
    __release(old);
  }

  template<bool Move, typename Owner>
  thread_pointer &
  __assign(Owner &other) noexcept
  {
    if ( this == &other ) return *this;
    shared_handler<Type> *old;
    {
      // Serialize opposite assignments in the same address order.
      const bool first = reinterpret_cast<uintptr_t>(this) < reinterpret_cast<uintptr_t>(&other);
      micron::lock_guard lock_first(first ? mtx : other.mtx);
      micron::lock_guard lock_second(first ? other.mtx : mtx);
      old = micron::exchange(control, other.control);
      if constexpr ( Move )
        other.control = nullptr;
      else if ( control )
        ++control->refs;
    }
    __release(old);
    return *this;
  }

public:
  using pointer_type = owning_pointer_tag;
  using category_type = pointer_tag;
  using mutability_type = mutable_tag;
  using value_type = Type;
  using element_type = Type;

  using __alloc = __internal_pointer_alloc<shared_handler<Type>>;

  ~thread_pointer() { __release(control); }

  thread_pointer() : control(nullptr) { }

  template<is_nullptr V> thread_pointer(V) : control(nullptr) { }

  explicit thread_pointer(Type *p) : control(__make_control(p)) { }

  thread_pointer(const thread_pointer &t)
  {
    micron::lock_guard lock(t.mtx);
    control = t.control;
    if ( control ) ++control->refs;
  }

  thread_pointer(thread_pointer &t)
  {
    micron::lock_guard lock(t.mtx);
    control = t.control;
    if ( control ) ++control->refs;
  }

  thread_pointer(thread_pointer &&t) noexcept
  {
    micron::lock_guard lock(t.mtx);
    control = t.control;
    t.control = nullptr;
  }

  template<class... Args> explicit thread_pointer(Args &&...args)
  {
    control = __make_control(__new<Type>(micron::forward<Args>(args)...));
  }

  thread_pointer &
  operator=(thread_pointer &&o) noexcept
  {
    return __assign<true>(o);
  }

  thread_pointer &
  operator=(const thread_pointer &o) noexcept
  {
    return __assign<false>(o);
  }

  thread_pointer &
  operator=(const Type &obj) noexcept
  {
    __replace(__make_control(__new<Type>(obj)));
    return *this;
  }

  thread_pointer &
  operator=(Type &&obj) noexcept
  {
    __replace(__make_control(__new<Type>(micron::move(obj))));
    return *this;
  }

  thread_pointer &
  operator=(Type *&&t) noexcept
  {
    Type *incoming = micron::exchange(t, nullptr);
    if ( incoming != get() ) __replace(__make_control(incoming));
    return *this;
  }

  thread_pointer &
  operator=(Type *&t) noexcept
  {
    return (*this = micron::move(t));
  }

  template<is_nullptr V>
  thread_pointer &
  operator=(V) noexcept
  {
    __replace(nullptr);
    return *this;
  }

  Type *
  operator()() noexcept
  {
    micron::lock_guard lock(mtx);
    return control ? control->pnt : nullptr;
  }

  const Type *
  operator()() const noexcept
  {
    micron::lock_guard lock(mtx);
    return control ? control->pnt : nullptr;
  }

  Type *
  operator->() noexcept
  {
    micron::lock_guard lock(mtx);
    return control ? control->pnt : nullptr;
  }

  const Type *
  operator->() const noexcept
  {
    micron::lock_guard lock(mtx);
    return control ? control->pnt : nullptr;
  }

  Type &
  operator*()
  {
    micron::lock_guard lock(mtx);
    if ( !control ) exc<except::memory_error>("thread_pointer operator*(): internal_pointer was null");
    return *control->pnt;
  }

  const Type &
  operator*() const
  {
    micron::lock_guard lock(mtx);
    if ( !control ) exc<except::memory_error>("thread_pointer operator*(): internal_pointer was null");
    return *control->pnt;
  }

  Type *
  get()
  {
    micron::lock_guard lock(mtx);
    return control ? control->pnt : nullptr;
  }

  const Type *
  get() const
  {
    micron::lock_guard lock(mtx);
    return control ? control->pnt : nullptr;
  }

  bool
  operator!() const noexcept
  {
    micron::lock_guard lock(mtx);
    return control == nullptr;
  }

  constexpr explicit
  operator bool() const noexcept
  {
    micron::lock_guard lock(mtx);
    return control ? control->refs.get(memory_order_relaxed) : 0;
  }

  usize
  refs() const noexcept
  {
    micron::lock_guard lock(mtx);
    return control ? control->refs.get(memory_order_relaxed) : 0;
  }
};

};      // namespace micron
