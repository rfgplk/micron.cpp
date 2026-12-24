//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "bits.hpp"

namespace micron
{

// A global pointer, equivalent to a unique ptr with a few select differences
// a global pointer is meant to exist for the entire duration of the binary execution, within global scope. as such it
// does not reclaim memory on destruction
template<class Type> class __global_pointer: private __internal_pointer_alloc<Type>
{
  Type *internal_pointer;

public:
  using pointer_type = owning_pointer_tag;
  using category_type = pointer_tag;
  using mutability_type = mutable_tag;
  using value_type = Type;
  using element_type = Type;

  using __alloc = __internal_pointer_alloc<Type>;

  ~__global_pointer() { /*nothing*/ };

  __global_pointer(void) noexcept : internal_pointer((__lsan_pause{}, __alloc::__impl_alloc())) { };

  template<typename V>
    requires micron::is_null_pointer_v<V>
  constexpr __global_pointer(V) noexcept : internal_pointer(nullptr){};

  __global_pointer(Type *&raw_ptr) noexcept : internal_pointer(raw_ptr) { raw_ptr = nullptr; };

  template<class... Args>
    requires(sizeof...(Args) > 0)
  __global_pointer(Args &&...args) : internal_pointer((__lsan_pause{}, __alloc::__impl_alloc(micron::forward<Args>(args)...))){};

  __global_pointer(__global_pointer &&p) noexcept : internal_pointer(p.internal_pointer) { p.internal_pointer = nullptr; };

  __global_pointer(const __global_pointer &p) = delete;

  __global_pointer &
  operator=(__global_pointer &&t) noexcept
  {
    if ( this != __builtin_addressof(t) ) {
      Type *incoming = t.release();
      __alloc::__impl_dealloc(micron::exchange(internal_pointer, incoming));
    }
    return *this;
  };

  __global_pointer &operator=(const __global_pointer &) = delete;

  __global_pointer &
  operator=(Type *&t) noexcept
  {
    Type *incoming = t;
    t = nullptr;
    if ( incoming != internal_pointer ) __alloc::__impl_dealloc(micron::exchange(internal_pointer, incoming));
    return *this;
  };

  template<is_pointer_class O>
  bool
  operator==(const O &o) const noexcept
  {
    return internal_pointer == o.get();
  }

  template<is_pointer_class O>
  bool
  operator>(const O &o) const noexcept
  {
    return internal_pointer > o.get();
  }

  template<is_pointer_class O>
  bool
  operator<(const O &o) const noexcept
  {
    return internal_pointer < o.get();
  }

  template<is_pointer_class O>
  bool
  operator<=(const O &o) const noexcept
  {
    return internal_pointer <= o.get();
  }

  template<is_pointer_class O>
  bool
  operator>=(const O &o) const noexcept
  {
    return internal_pointer >= o.get();
  }

  bool
  operator!(void) const noexcept
  {
    return internal_pointer == nullptr;
  };

  Type *
  operator->()
  {
    if ( internal_pointer != nullptr )
      return internal_pointer;
    else
      exc<except::memory_error>("__global_pointer operator->(): internal_pointer was null");
  }

  const Type *
  operator->() const
  {
    if ( internal_pointer != nullptr )
      return internal_pointer;
    else
      exc<except::memory_error>("__global_pointer operator->(): internal_pointer was null");
  }

  Type &
  operator*()
  {
    if ( internal_pointer != nullptr )
      return *internal_pointer;
    else
      exc<except::memory_error>("__global_pointer operator*(): internal_pointer was null");
  };

  const Type &
  operator*() const
  {
    if ( internal_pointer != nullptr )
      return *internal_pointer;
    else
      exc<except::memory_error>("__global_pointer operator*(): internal_pointer was null");
  };

  constexpr explicit
  operator bool() const noexcept
  {
    return internal_pointer != nullptr;
  }

  inline Type *
  release() noexcept
  {
    auto *temp = internal_pointer;
    internal_pointer = nullptr;
    return temp;
  };

  Type *
  get() const noexcept
  {
    return internal_pointer;
  }

  inline void
  clear()
  {
    __alloc::__impl_dealloc(release());
  };
};

template<class Type> class __global_pointer<Type[]>: private __internal_pointer_arralloc<Type>
{
  Type *internal_pointer;

public:
  using pointer_type = owning_pointer_tag;
  using category_type = pointer_tag;
  using mutability_type = mutable_tag;
  using value_type = Type;
  using element_type = Type;

  using __alloc = __internal_pointer_arralloc<Type>;

  ~__global_pointer() { /*nothing*/ };
  __global_pointer(void) = delete;

  template<typename... Args>
    requires(sizeof...(Args) > 0)
  __global_pointer(Args &&...args) : internal_pointer((__lsan_pause{}, __alloc::__impl_alloc(micron::forward<Args>(args)...))){};

  __global_pointer(Type *&raw_ptr) noexcept : internal_pointer(raw_ptr) { raw_ptr = nullptr; };

  __global_pointer(__global_pointer &&p) noexcept : internal_pointer(p.internal_pointer) { p.internal_pointer = nullptr; };

  __global_pointer(const __global_pointer &p) = delete;
  __global_pointer(__global_pointer &p) = delete;
  __global_pointer &operator=(const __global_pointer &) = delete;

  __global_pointer &
  operator=(__global_pointer &&t) noexcept
  {
    if ( this != __builtin_addressof(t) ) {
      Type *incoming = t.release();
      __alloc::__impl_dealloc(micron::exchange(internal_pointer, incoming));
    }
    return *this;
  };

  Type &
  operator[](const usize n)
  {
    if ( internal_pointer != nullptr )
      return internal_pointer[n];
    else
      exc<except::memory_error>("__global_pointer[] operator[](): internal_pointer was null");
  };

  const Type &
  operator[](const usize n) const
  {
    if ( internal_pointer != nullptr )
      return internal_pointer[n];
    else
      exc<except::memory_error>("__global_pointer[] operator[](): internal_pointer was null");
  };

  __global_pointer &
  operator=(Type *&t) noexcept
  {
    Type *incoming = t;
    t = nullptr;
    if ( incoming != internal_pointer ) __alloc::__impl_dealloc(micron::exchange(internal_pointer, incoming));
    return *this;
  };

  const Type *
  operator()() const noexcept
  {
    return internal_pointer;
  }

  const Type *
  operator&() const noexcept
  {
    return internal_pointer;
  }

  constexpr explicit
  operator bool() const noexcept
  {
    return internal_pointer != nullptr;
  }

  bool
  operator!(void) const noexcept
  {
    return internal_pointer == nullptr;
  };

  inline Type *
  release() noexcept
  {
    auto *temp = internal_pointer;
    internal_pointer = nullptr;
    return temp;
  };

  Type *
  get() const noexcept
  {
    return internal_pointer;
  }

  inline void
  clear()
  {
    __alloc::__impl_dealloc(release());
  };

  Type &
  operator*()
  {
    if ( internal_pointer != nullptr )
      return *internal_pointer;
    else
      exc<except::memory_error>("__global_pointer[] operator*(): internal_pointer was null");
  };

  const Type &
  operator*() const
  {
    if ( internal_pointer != nullptr )
      return *internal_pointer;
    else
      exc<except::memory_error>("__global_pointer[] operator*(): internal_pointer was null");
  };

  Type *
  operator->()
  {
    if ( internal_pointer != nullptr )
      return internal_pointer;
    else
      exc<except::memory_error>("__global_pointer[] operator->(): internal_pointer was null");
  };

  const Type *
  operator->() const
  {
    if ( internal_pointer != nullptr )
      return internal_pointer;
    else
      exc<except::memory_error>("__global_pointer[] operator->(): internal_pointer was null");
  };
};

};      // namespace micron
