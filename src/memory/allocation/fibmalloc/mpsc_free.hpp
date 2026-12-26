// Copyright (c) 2025 David Lucius Severus
//
// Permission is hereby granted, free of charge, to any person obtaining
// a copy of this software and associated documentation files (the
// "Software"), to deal in the Software without restriction, including
// without limitation the rights to use, copy, modify, merge, publish,
// distribute, sublicense, and/or sell copies of the Software, and to
// permit persons to whom the Software is furnished to do so, subject to
// the following conditions:
//
// The above copyright notice and this permission notice shall be
// included in all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
// EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
// NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
// LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
// OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
// WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

// sized records use the same cell tags as the vyukov queue in micron
// WARNING: pulling in the queue itself would recurse into the allocator

#pragma once

#include "../../../atomic/atomic.hpp"
#include "../../../atomic/intrin.hpp"
#include "../../../bits/__backoff.hpp"
#include "../../../bits/__pause.hpp"
#include "../../../memory/cache.hpp"
#include "../../../type_traits.hpp"
#include "../../../types.hpp"

namespace abc
{

struct __mpsc_free_payload {
  byte *ptr;
  usize size;
};

template<usize N, bool PointersOnly = false>
  requires(N >= 2 and (N & (N - 1)) == 0)
class __mpsc_free_queue
{

  friend struct __fib_detail_builder;
  friend struct __ins_probe;

  static constexpr u64 __cache_line = micron::cache_line_size();
  static constexpr usize __capacity = N;
  static constexpr usize __mask = N - 1;

  struct alignas(__cache_line) __sized_cell {
    micron::atomic_token<usize> seq;
    __mpsc_free_payload payload;
  };

  using __cell = micron::conditional_t<PointersOnly, micron::atomic_token<byte *>, __sized_cell>;
  alignas(__cache_line) __cell __cells[__capacity];
  // a stalled producer must lose the compare exchange even after a full turn of the cell tag
  alignas(__cache_line) micron::atomic_token<u64> __tail;
  // Keep the last observed head on the producers' line. A stale value only underestimates space.
  usize __cached_head{};
  alignas(__cache_line) usize __head;

public:
  __mpsc_free_queue() noexcept : __tail(0), __head(0)
  {
    if constexpr ( !PointersOnly )
      for ( usize i = 0; i < __capacity; ++i ) __cells[i].seq.store(i, micron::memory_order_relaxed);
  }

  __mpsc_free_queue(const __mpsc_free_queue &) = delete;
  __mpsc_free_queue(__mpsc_free_queue &&) = delete;
  __mpsc_free_queue &operator=(const __mpsc_free_queue &) = delete;
  __mpsc_free_queue &operator=(__mpsc_free_queue &&) = delete;

  static constexpr usize
  capacity() noexcept
  {
    return __capacity;
  }

  [[gnu::always_inline]] inline bool
  ready_at(usize distance) const noexcept
  {
    // only the consumer moves head and pop acquires the payload
    const usize pos = micron::atom::load(&__head, micron::atomic_relaxed) + distance;
    if constexpr ( PointersOnly )
      return distance < __capacity && __cells[pos & __mask].get(micron::memory_order_relaxed);
    else
      return __cells[pos & __mask].seq.get(micron::memory_order_relaxed) == pos + 1u;
  }

  [[gnu::always_inline]] inline bool
  maybe_nonempty() const noexcept
  {
    return ready_at(0);
  }

  [[gnu::always_inline]] inline bool
  push(byte *p, usize sz) noexcept
  {
    if constexpr ( PointersOnly ) {
      // retirement needs the spill bitmap even when there is room in the ring
      if ( !p || sz == ~usize{} ) return false;
    }
    auto tail = __tail.get(micron::memory_order_relaxed);
    unsigned backoff = 1u;
    for ( ;; ) {
      __cell &c = __cells[tail & __mask];
      if constexpr ( PointersOnly ) {
        // WARNING: a null cell may already be reserved by a delayed producer
        // only the consumer's release of head makes the cell reusable
        if ( tail - micron::atom::load(&__cached_head, micron::atomic_acquire) >= __capacity ) [[unlikely]] {
          const auto head = micron::atom::load(&__head, micron::atomic_acquire);
          if ( tail - head >= __capacity ) return false;
          // Other producers can reuse cells only after observing the consumer's release.
          micron::atom::store(&__cached_head, head, micron::atomic_release);
        }
        if ( __tail.compare_exchange_weak(tail, tail + 1u, micron::memory_order_relaxed, micron::memory_order_relaxed) ) {
          c.store(p, micron::memory_order_release);
          return true;
        }
      } else {
        const usize seq = c.seq.get(micron::memory_order_acquire);
        // compare at the tag width so a full ring stays full across wraparound
        const usize diff = seq - static_cast<usize>(tail);
        if ( diff == 0 ) {
          if ( __tail.compare_exchange_weak(tail, tail + 1u, micron::memory_order_relaxed, micron::memory_order_relaxed) ) {
            c.payload.ptr = p;
            c.payload.size = sz;
            c.seq.store(seq + 1u, micron::memory_order_release);
            return true;
          }
        } else if ( diff > (~usize{} >> 1) ) [[unlikely]] {
          return false;
        }
      }
      backoff = micron::__spin_backoff(backoff);
      tail = __tail.get(micron::memory_order_relaxed);
    }
  }

  [[gnu::always_inline]] inline bool
  pop(__mpsc_free_payload &out) noexcept
  {
    const usize head = micron::atom::load(&__head, micron::atomic_relaxed);
    __cell &c = __cells[head & __mask];
    if constexpr ( PointersOnly ) {
      auto *ptr = c.get(micron::memory_order_acquire);
      if ( !ptr ) return false;
      out = { ptr, 0 };
      c.store(nullptr, micron::memory_order_relaxed);
      micron::atom::store(&__head, head + 1u, micron::atomic_release);
    } else {
      const usize seq = c.seq.get(micron::memory_order_acquire);
      if ( seq != head + 1u ) return false;
      out = c.payload;
      c.seq.store(head + __capacity, micron::memory_order_release);
      micron::atom::store(&__head, head + 1u, micron::atomic_relaxed);
    }
    return true;
  }

  // wait for all earlier reservations before invalidating or regranting a live address
  // a later producer can finish before the first one publishes
  template<typename Fn>
  void
  drain_snapshot(Fn &&fn) noexcept
  {
    const usize end = usize(__tail.get(micron::memory_order_acquire));
    __mpsc_free_payload m;
    while ( micron::atom::load(&__head, micron::atomic_relaxed) != end ) {
      while ( !pop(m) ) __cpu_pause();
      fn(m.ptr, m.size);
    }
  }

  template<typename Fn>
  [[gnu::always_inline]] inline u32
  drain(Fn &&fn) noexcept
  {
    u32 n = 0;
    __mpsc_free_payload p;
    while ( pop(p) ) {
      fn(p.ptr, p.size);
      ++n;
    }
    return n;
  }
};

};      // namespace abc
