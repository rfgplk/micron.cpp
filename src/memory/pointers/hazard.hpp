//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../atomic/atomic.hpp"
#include "../../memory/actions.hpp"
#include "../../numerics.hpp"
#include "bits.hpp"

namespace micron
{

struct hazard_entry {
  atomic<void *> ptr = nullptr;
  atomic<bool> occupied = false;
};

constexpr static const usize __max_hazard_threads = 256;
inline hazard_entry __hazard_table[__max_hazard_threads];

// Only make_hazard owns an object. Keep it separate from the published address,
// which can be reset or replaced while the handle remains alive.
struct __hazard_owner {
  void *object;
  void (*destroy)(void *);
};
inline __hazard_owner __hazard_owners[__max_hazard_threads]{};

inline __attribute__((always_inline)) usize
__emplace_hazard(void)
{
  for ( usize i = 0; i < __max_hazard_threads; ++i ) {
    bool _f = false;
    if ( __hazard_table[i].occupied.compare_exchange_strong(_f, true, memory_order::acquire) ) {
      __hazard_table[i].ptr.__store(0, memory_order::relaxed);
      return i;
    }
  }
  return numeric_limits<usize>::max();
};

inline __attribute__((always_inline)) void
__pop_hazard(usize _id) noexcept
{
  __hazard_table[_id].ptr.__store(nullptr, memory_order::release);
  auto &owner = __hazard_owners[_id];
  if ( owner.object ) {
    owner.destroy(owner.object);
    owner = {};
  }
  __hazard_table[_id].occupied.__store(false, memory_order::release);
}

class hazard_pointer
{
  template<typename Type, typename... Args> friend hazard_pointer make_hazard(Args &&...args);

  using pointer_type = threaded_pointer_tag;
  using category_type = pointer_tag;
  using mutability_type = mutable_tag;
  using value_type = void;
  static constexpr usize _end = numeric_limits<usize>::max();
  usize _id = _end;

  template<typename T>
  inline __attribute__((always_inline)) void
  __update_seqcst(T *_ptr)
  {
    if ( _id == _end ) _id = __emplace_hazard();
    if ( _id != _end ) [[likely]]
      __hazard_table[_id].ptr.__store(const_cast<void *>(static_cast<const volatile void *>(_ptr)), memory_order::seq_cst);
  }

  inline void
  __impl_delete(void) noexcept
  {
    if ( _id != _end ) {
      __pop_hazard(_id);
      _id = _end;
    }
  }

public:
  ~hazard_pointer() { __impl_delete(); }

  hazard_pointer(void) noexcept : _id(__emplace_hazard()) { }

  // all in one go
  template<typename T> hazard_pointer(const atomic<T *> &src) : _id(__emplace_hazard()) { protect(src); }

  hazard_pointer(hazard_pointer &&o) noexcept : _id(exchange(o._id, _end)) { }

  hazard_pointer &
  operator=(hazard_pointer &&o) noexcept
  {
    if ( this != &o ) {
      __impl_delete();
      _id = exchange(o._id, _end);
    }
    return *this;
  }

  bool
  empty() const noexcept
  {
    return (_id == _end) or (__hazard_table[_id].ptr.__get(memory_order::acquire) == nullptr);
  }

  template<class T>
  T *
  protect(const atomic<T *> &src) noexcept
  {
    for ( ;; ) {
      T *ptr = src.__get(memory_order::acquire);
      __update_seqcst(ptr);
      if ( _id == _end ) return nullptr;
      if ( ptr == src.__get(memory_order::seq_cst) ) return ptr;
    }
  }

  template<class T>
  bool
  try_protect(T *&ptr, const atomic<T *> &src) noexcept
  {
    __update_seqcst(ptr);
    if ( _id == _end ) {
      ptr = nullptr;
      return false;
    }
    T *current = src.__get(memory_order::seq_cst);
    if ( ptr == current ) return true;
    __hazard_table[_id].ptr.__store(nullptr, memory_order::release);
    ptr = current;
    return false;
  }

  template<class T>
  void
  reset_protection(const T *ptr) noexcept
  {
    if ( _id == _end ) return;
    void *expected = static_cast<void *>(const_cast<T *>(ptr));
    __hazard_table[_id].ptr.compare_exchange_strong(expected, static_cast<void *>(nullptr), memory_order::acq_rel, memory_order::acquire);
  }

  void
  reset_protection(nullptr_t = nullptr) noexcept
  {
    if ( _id == _end ) return;
    __hazard_table[_id].ptr.__store(0, memory_order::release);
  }
};

template<typename Type, typename... Args>
hazard_pointer
make_hazard(Args &&...args)
{
  hazard_pointer result;
  if ( result._id == hazard_pointer::_end ) exc<except::memory_error>("make_hazard: no free slot");
  Type *p = __internal_pointer_alloc<Type>::__impl_alloc(micron::forward<Args>(args)...);
  __hazard_owners[result._id] = { const_cast<void *>(static_cast<const volatile void *>(p)),
                                  [](void *ptr) { __delete(static_cast<Type *>(ptr)); } };
  result.__update_seqcst(p);
  return result;
}

};      // namespace micron
