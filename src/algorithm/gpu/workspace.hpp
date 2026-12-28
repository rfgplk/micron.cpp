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
  requires is_convertible_v<decltype(c.begin()), const T *>;
  requires is_integral_v<remove_cvref_t<decltype(c.size())>> && sizeof(c.size()) <= sizeof(usize);
};

template<class C, class T>
concept __output = __input<C, T> && requires(C &c) { requires is_convertible_v<decltype(c.begin()), T *>; };

// NOTE: a negative signed capacity must not promote to a large unsigned output range
template<class C>
[[nodiscard]] bool
__has_output(C &c, usize n) noexcept
{
  const auto capacity = c.size();
  if constexpr ( is_signed_v<decltype(capacity)> )
    if ( capacity < 0 ) return false;
  return n <= static_cast<usize>(capacity) && (!n || c.begin());
}

// NOTE: keep caller storage live through early exits including a failed kernel build
template<class Event> struct __pending_uploads {
  Event first, second;

  [[nodiscard]] i32
  finish(i32 status = 0) noexcept
  {
    auto drain = [&](Event &done) {
      if ( !done.valid() ) return;
      const i32 e = done.wait();
      done.reset();
      if ( !status ) status = e;
    };
    drain(first);
    drain(second);
    return status;
  }

  ~__pending_uploads() { (void)finish(); }
};

using __uploads = __pending_uploads<cl::event>;

// NOTE: compare byte offsets without ordering pointers into unrelated allocations
template<element T, class R>
[[nodiscard]] bool
__overlap(const T *out, usize n, R &result) noexcept
{
  if ( !n ) return false;
  const usize start = reinterpret_cast<usize>(out), addr = reinterpret_cast<usize>(&result);
  return addr < start ? start - addr < sizeof(R) : (addr - start) / sizeof(T) < n;
}

// NOTE: staging storage grows on demand and is reused across calls
template<element T, usize W = 128>
  requires __par::__valid_width<W>
class workspace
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
  reserve(buffer &b, usize n, usize extra = 0) noexcept
  {
    if ( i32 err = work.check(n) ) return err;
    // NOTE: scanl stores its seed in addition to the logical input count
    if ( extra > 1 || n + extra > usize(-1) / sizeof(T) ) return cl::invalid_value;
    n += extra;
    if ( n <= b.size() ) return 0;
    b.reset();
    return b.allocate(work.device(), n);
  }

  template<__input<T> C>
  [[nodiscard]] i32
  __upload(buffer &b, const C &c, cl::event &done) noexcept
  {
    const usize n = c.size();
    if ( !n ) return 0;
    if ( n > __par::max_count || !c.begin() ) return cl::invalid_value;
    if ( i32 err = reserve(b, n) ) return err;
    return work.device().write_async(done, b.storage(), c.begin(), n * sizeof(T));
  }

  template<__output<T> C>
  [[nodiscard]] i32
  download(const buffer &b, C &c, usize n) noexcept
  {
    if ( !n ) return 0;
    if ( !__has_output(c, n) ) return cl::invalid_value;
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
    if ( i32 err = pending.finish(fn(work, x, n)) ) return err;
    return download(x, c, n);
  }

  template<__input<T> C, __output<T> O, class Fn>
  [[nodiscard]] i32
  __map(const C &c, O &out, Fn fn, usize extra = 0) noexcept
  {
    const usize n = c.size();
    if ( extra > 1 || n > __par::max_count || !__has_output(out, n + extra) ) return cl::invalid_value;
    __uploads pending;
    if ( i32 err = __upload(x, c, pending.first) ) return err;
    if ( i32 err = reserve(y, n, extra) ) return pending.finish(err);
    if ( i32 err = pending.finish(fn(work, x, y, n)) ) return err;
    return download(y, out, n + extra);
  }

  // NOTE: overlapping prefixes need only one upload even for nonreflexive comparisons
  template<bool SameSize = true, __input<T> C, __input<T> D, class Fn>
  [[nodiscard]] i32
  __pair(const C &a, const D &b, Fn fn) noexcept
  {
    const usize n = a.size(), m = b.size();
    if ( n > __par::max_count || m > __par::max_count || (SameSize && n != m) ) return cl::invalid_value;
    __uploads pending;
    if ( static_cast<const T *>(a.begin()) == static_cast<const T *>(b.begin()) ) {
      if ( n >= m ) {
        if ( i32 e = __upload(x, a, pending.first) ) return e;
      } else if ( i32 e = __upload(x, b, pending.first) )
        return e;
      return pending.finish(fn(x, x));
    }
    if ( i32 e = __upload(x, a, pending.first) ) return e;
    if ( i32 e = __upload(y, b, pending.second) ) return pending.finish(e);
    return pending.finish(fn(x, y));
  }

  // NOTE: results can refer to an input even when a query completes without a kernel
  template<__input<T> C, class R, class Fn>
  [[nodiscard]] i32
  __query(const C &in, R &result, Fn fn) noexcept
  {
    R staged{};
    __uploads pending;
    if ( i32 e = __upload(x, in, pending.first) ) return e;
    if ( i32 e = pending.finish(fn(staged)) ) return e;
    result = staged;
    return 0;
  }

  template<bool SameSize = true, __input<T> C, __input<T> D, class R, class Fn>
  [[nodiscard]] i32
  __query_pair(const C &a, const D &b, R &result, Fn fn) noexcept
  {
    R staged{};
    if ( i32 e = __pair<SameSize>(a, b, [&](auto &left, auto &right) { return fn(left, right, staged); }) ) return e;
    result = staged;
    return 0;
  }
};
}      // namespace micron::gpu
