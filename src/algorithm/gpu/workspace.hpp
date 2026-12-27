//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../parallel/gpu/engine.hpp"

namespace micron::gpu
{
namespace __par = micron::parallel::gpu;
using __par::element;
using __par::predicate;

template<class C, class T>
concept __input = requires(const C &c) {
  static_cast<const T *>(c.begin());
  static_cast<usize>(c.size());
};

template<class C, class T>
concept __output = __input<C, T> && requires(C &c) { static_cast<T *>(c.begin()); };

// NOTE: keep caller storage live through early exits including a failed kernel build
struct __uploads {
  cl::event first, second;

  ~__uploads()
  {
    if ( second.valid() )
      (void)second.wait();
    else if ( first.valid() )
      (void)first.wait();
  }
};

// NOTE: staging storage grows on demand and is reused across calls
template<element T, usize W = 128> class workspace
{
  using buffer = __par::buffer<T>;

public:
  __par::plan<T, W> work;
  buffer x, y, z;

  explicit workspace(cl::device &dev) noexcept : work(dev) { }

  void
  reset() noexcept
  {
    work.reset();
    x.reset();
    y.reset();
    z.reset();
  }

  [[nodiscard]] i32
  reserve(buffer &b, usize n) noexcept
  {
    if ( i32 err = work.check(n) ) return err;
    if ( n <= b.size() ) return 0;
    b.reset();
    return b.allocate(work.device(), n);
  }

  template<__input<T> C>
  [[nodiscard]] i32
  __upload(buffer &b, const C &c, cl::event &done) noexcept
  {
    if ( !c.size() ) return 0;
    if ( !c.begin() ) return cl::invalid_value;
    if ( i32 err = reserve(b, c.size()) ) return err;
    return work.device().write_async(done, b.storage(), c.begin(), c.size() * sizeof(T));
  }

  template<__output<T> C>
  [[nodiscard]] i32
  download(const buffer &b, C &c, usize n) noexcept
  {
    if ( !n ) return 0;
    if ( n > c.size() ) return cl::invalid_value;
    return b.read(work.device(), c.begin(), n);
  }

  template<bool Upload = true, __output<T> C, class Fn>
  [[nodiscard]] i32
  __apply(C &c, Fn fn) noexcept
  {
    const usize n = c.size();
    if ( !n ) return 0;
    if ( !c.begin() ) return cl::invalid_value;
    __uploads pending;
    if constexpr ( Upload ) {
      if ( i32 err = __upload(x, c, pending.first) ) return err;
    } else if ( i32 err = reserve(x, n) )
      return err;
    if ( i32 err = fn(work, x, n) ) return err;
    return download(x, c, n);
  }

  template<__input<T> C, __output<T> O, class Fn>
  [[nodiscard]] i32
  __map(const C &c, O &out, Fn fn, usize extra = 0) noexcept
  {
    const usize n = c.size();
    if ( n > __par::max_count || n + extra > out.size() || ((n + extra) && !out.begin()) ) return cl::invalid_value;
    __uploads pending;
    if ( i32 err = __upload(x, c, pending.first) ) return err;
    if ( i32 err = reserve(y, n + extra) ) return err;
    if ( i32 err = fn(work, x, y, n) ) return err;
    return download(y, out, n + extra);
  }

  // NOTE: overlapping prefixes need only one upload even for nonreflexive comparisons
  template<bool SameSize = true, __input<T> C, __input<T> D, class Fn>
  [[nodiscard]] i32
  __pair(const C &a, const D &b, Fn fn) noexcept
  {
    if constexpr ( SameSize )
      if ( a.size() != b.size() ) return cl::invalid_value;
    __uploads pending;
    if ( static_cast<const T *>(a.begin()) == static_cast<const T *>(b.begin()) ) {
      if ( a.size() >= b.size() ) {
        if ( i32 e = __upload(x, a, pending.first) ) return e;
      } else if ( i32 e = __upload(x, b, pending.first) )
        return e;
      return fn(x, x);
    }
    if ( i32 e = __upload(x, a, pending.first) ) return e;
    if ( i32 e = __upload(y, b, pending.second) ) return e;
    return fn(x, y);
  }
};
}      // namespace micron::gpu
