//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bits/__abc_mt.hpp"      // autofires MICRON_ABC_MT; must precede abcmalloc

#include "../memory/actions.hpp"
#include "../new.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// uninitialized aligned storage

namespace micron
{
namespace coro
{

// NOTE: defer alignment checks to the allocation body because a coroutine lambda is incomplete during overload resolution
template<class... Ts>
constexpr usize
__frame_alignment(usize __n = 0) noexcept
{
  // NOTE: gcc and clang round frame sizes to a multiple of the strongest stored type alignment
  // NOTE: a hidden local follows the resume and destroy pointers so its alignment is smaller than the frame
  usize __align = __n & (usize{ 0 } - __n);
  if ( __align == __n ) __align >>= 1;
  if ( __align < 64 ) __align = 64;
  (
      [&]() {
        if constexpr ( micron::is_object_v<Ts> && requires { sizeof(Ts); } )
          if ( alignof(Ts) > __align ) __align = alignof(Ts);
      }(),
      ...);
  return __align;
}

template<class T> class manual_lifetime
{
  union {
    T __val;
  };

public:
  manual_lifetime() noexcept { }

  ~manual_lifetime() noexcept { }      // trivial: caller controls T's lifetime

  manual_lifetime(const manual_lifetime &) = delete;
  manual_lifetime &operator=(const manual_lifetime &) = delete;

  template<class... A>
  T *
  construct(A &&...__a) noexcept(micron::is_nothrow_constructible_v<T, A...>)
  {
    return ::new (const_cast<void *>(static_cast<const volatile void *>(__builtin_addressof(__val)))) T(micron::forward<A>(__a)...);
  }

  void
  destroy() noexcept
  {
    __val.~T();
  }

  T &
  get() & noexcept
  {
    return __val;
  }

  const T &
  get() const & noexcept
  {
    return __val;
  }

  T &&
  get() && noexcept
  {
    return micron::move(__val);
  }

  T *
  ptr() noexcept
  {
    return __builtin_addressof(__val);
  }

  T *
  operator->() noexcept
  {
    return __builtin_addressof(__val);
  }
};

template<> class manual_lifetime<void>
{
public:
  manual_lifetime() noexcept { }

  void
  construct() noexcept
  {
  }

  void
  destroy() noexcept
  {
  }

  void
  get() const noexcept
  {
  }
};

};      // namespace coro
};      // namespace micron
