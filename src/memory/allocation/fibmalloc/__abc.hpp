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

#pragma once

#include "../../../types.hpp"

#include "../../../memory/allocation/kmemory.hpp"

#include "../../../except.hpp"
#include "../../../type_traits.hpp"

#include "malloc.hpp"

namespace abc
{

template<typename T>
  requires(micron::is_integral_v<T>)
struct __abc_allocator {
  static auto
  calloc(usize n) -> micron::__chunk<byte>
  {
    if constexpr ( __fib_sanitizer_heap ) {
      byte *ptr = reinterpret_cast<byte *>(::malloc(n));
      if ( ptr == nullptr )
        micron::exc<micron::except::critical_error>("abc_allocator::calloc(): sanitizer malloc failed to satisfy request");
      return { ptr, n };
    } else {
      auto mem = abc::fetch(n);
      if ( !mem.ptr || __is_sentinel(mem.ptr) )
        micron::exc<micron::except::critical_error>("abc_allocator::calloc(): arena failed to satisfy request");
      return mem;
    }
  };

  static T *
  alloc(usize n)
  {
    if constexpr ( __fib_sanitizer_heap ) {
      T *ptr = reinterpret_cast<T *>(::malloc(n));
      if ( ptr == nullptr )
        micron::exc<micron::except::critical_error>("abc_allocator::alloc(): sanitizer malloc failed to satisfy request");
      return ptr;
    } else {
      T *ptr = reinterpret_cast<T *>(abc::alloc(n));
      if ( ptr == nullptr || ptr == reinterpret_cast<T *>(-1) )
        micron::exc<micron::except::critical_error>("abc_allocator::alloc(): arena failed to satisfy request");
      return ptr;
    }
  };

  static auto
  allocate_aligned(usize n, usize alignment) -> micron::__chunk<byte>
  {
    if constexpr ( __fib_sanitizer_heap ) {
      usize overhead;
      usize total;
      if ( check_add_overflow(alignment - 1, sizeof(byte *), overhead) || check_add_overflow(n, overhead, total) )
        micron::exc<micron::except::critical_error>("abc_allocator::allocate_aligned(): size overflow");
      byte *raw = reinterpret_cast<byte *>(::malloc(total));
      if ( raw == nullptr ) micron::exc<micron::except::critical_error>("abc_allocator::allocate_aligned(): sanitizer malloc failed");
      const uintptr_t first = reinterpret_cast<uintptr_t>(raw) + sizeof(byte *);
      const uintptr_t aligned = (first + alignment - 1) & ~(static_cast<uintptr_t>(alignment) - 1);
      byte *result = reinterpret_cast<byte *>(aligned);
      *reinterpret_cast<byte **>(result - sizeof(byte *)) = raw;
      return { result, n };
    } else {
      micron::__chunk<byte> memory = abc::aligned_balloc(alignment, n);
      if ( memory.ptr == nullptr )
        micron::exc<micron::except::critical_error>("abc_allocator::allocate_aligned(): arena failed to satisfy request");
      return memory;
    }
  }

  static void
  dealloc(T *mem, usize len)
  {
    if ( mem == nullptr ) micron::exc<micron::except::critical_error>("abc_allocator::dealloc(): nullptr was provided");
    if constexpr ( __fib_sanitizer_heap ) {
      static_cast<void>(len);
      ::free(mem);
    } else {
      abc::dealloc(mem, len);
    }
  }

  static void
  dealloc(T *mem)
  {
    if ( mem == nullptr ) return;
    if constexpr ( __fib_sanitizer_heap ) {
      ::free(mem);
    } else {
      abc::dealloc(mem);
    }
  }

  static void
  dealloc_aligned(T *mem, usize alignment)
  {
    if ( mem == nullptr ) return;
    if constexpr ( __fib_sanitizer_heap ) {
      static_cast<void>(alignment);
      byte *raw = *reinterpret_cast<byte **>(reinterpret_cast<byte *>(mem) - sizeof(byte *));
      ::free(raw);
    } else {
      abc::aligned_dealloc(reinterpret_cast<byte *>(mem), alignment);
    }
  }
};

};      // namespace abc
