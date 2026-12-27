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

#include "malloc.hpp"

#include "tapi.hpp"
#include "../../../type_traits.hpp"
#include "../../../types.hpp"

#if !defined(ABCMALLOC_DISABLE) && !defined(__micron_sanitizer_owns_heap)

#if !defined(__micron_freestanding)
// micron's errno macro may refer to a different TLS slot from the C caller's
#if defined(__micron_os_freebsd)
extern "C" int *__error(void);
#elif defined(__micron_os_netbsd)
extern "C" int *__errno(void);
#else
extern "C" int *__errno_location(void) noexcept;
#endif
#endif

namespace abc
{
[[gnu::always_inline]] inline void *
__c_result(void *p, int error = micron::error::out_of_memory) noexcept
{
#if !defined(__micron_freestanding)
  if ( !p ) [[unlikely]] {
#if defined(__micron_os_freebsd)
    *__error() = error;
#elif defined(__micron_os_netbsd)
    *__errno() = error;
#else
    *__errno_location() = error;
#endif
  }
#else
  static_cast<void>(error);
#endif
  return p;
}

inline constexpr usize
__c_size(usize n) noexcept
{
#if !defined(__micron_freestanding)
  if ( !n ) return 1;
#endif
  return n;
}

[[gnu::cold, gnu::noinline]] inline void *
__c_empty() noexcept
{
  return __c_result(abc::alloc(__c_size(0)));
}

inline void *
__c_aligned(usize alignment, usize size) noexcept
{
  if ( !alignment || (alignment & (alignment - 1)) ) [[unlikely]]
    return __c_result(nullptr, micron::error::invalid_arg);
  return __c_result(aligned_balloc(alignment, __c_size(size)).ptr);
}

inline int
__c_posix_memalign(void **out, usize alignment, usize size) noexcept
{
  if ( out == nullptr ) return 22;      // invalid argument
  // posix requires a power of two and a multiple of the pointer size
  if ( alignment < sizeof(void *) || (alignment & (alignment - 1)) != 0 ) return 22;
  if ( size == 0 ) {
    *out = nullptr;
    return 0;
  }
  void *mem = reinterpret_cast<void *>(abc::aligned_balloc(alignment, size).ptr);
  if ( mem == nullptr ) return 12;      // out of memory
  *out = mem;
  return 0;
}
}      // namespace abc

// weak definitions let all translation units share the same entry points
#define __MICRON_C_ALLOC_INTERPOSE __attribute__((weak, used, retain))

extern "C" __MICRON_C_ALLOC_INTERPOSE __attribute__((malloc, alloc_size(1))) void *
malloc(usize size) __fib_c_alloc_spec
{
  if ( !size ) [[unlikely]]
    return abc::__c_empty();
  return abc::__c_result(abc::alloc(size));
}

extern "C" __MICRON_C_ALLOC_INTERPOSE void *
calloc(usize num, usize size) __fib_c_alloc_spec
{
  if ( !num || !size ) return abc::__c_empty();
  return abc::__c_result(abc::calloc(num, size));
}

extern "C" __MICRON_C_ALLOC_INTERPOSE void *
realloc(void *ptr, usize size) __fib_c_alloc_spec
{
  if ( !ptr ) return abc::__c_result(abc::alloc(abc::__c_size(size)));
  if ( size == 0 ) {
    abc::free(ptr);
    return nullptr;
  }

  // only the bytes after an alignment prefix are available to the caller
  byte *const old = reinterpret_cast<byte *>(ptr);
  auto *region = abc::__fib_lookup(old);
  byte *const base = abc::__aligned_from_block(old, abc::__arena::__containing_block(region, old));
  const usize block = abc::query_size(base ? base : old);
  const usize displacement = base != nullptr ? static_cast<usize>(old - base) : 0u;
  const usize old_size = block > displacement ? block - displacement : 0u;

  // diagnostic builds need a fresh allocation record and redzone
  if constexpr ( !abc::__default_redzone && !abc::__fib_doctor )
    if ( size <= old_size && region && !region->frozen ) return ptr;

  byte *new_block = abc::alloc(size);
  if ( !new_block ) [[unlikely]]
    return abc::__c_result(nullptr);      // the old grant is still live

  const usize copy_size = old_size < size ? old_size : size;
  if ( copy_size != 0 ) micron::memcpy(new_block, old, copy_size);

  abc::dealloc(base ? base : old);

  return new_block;
}

extern "C" __MICRON_C_ALLOC_INTERPOSE void
free(void *ptr) __fib_c_alloc_spec
{
  abc::free(ptr);
}

// WARNING: interpose the aligned functions together with free
// libraries can pass any of these results straight to free
// aligned_balloc also handles sizes that are not multiples of the alignment

extern "C" __MICRON_C_ALLOC_INTERPOSE void *
aligned_alloc(usize alignment, usize size) __fib_c_alloc_spec
{
  return abc::__c_aligned(alignment, size);
}

extern "C" __MICRON_C_ALLOC_INTERPOSE int
posix_memalign(void **out, usize alignment, usize size) __fib_c_alloc_spec
{
  return abc::__c_posix_memalign(out, alignment, size);
}

extern "C" __MICRON_C_ALLOC_INTERPOSE void *
memalign(usize alignment, usize size) noexcept
{
  return abc::__c_aligned(alignment, size);
}

#if defined(__micron_os_netbsd)
#define __fib_valign_spec __fib_c_alloc_spec
#else
#define __fib_valign_spec noexcept
#endif
extern "C" __MICRON_C_ALLOC_INTERPOSE void *
valloc(usize size) __fib_valign_spec
{
  return abc::__c_aligned(abc::__system_pagesize, size);
}

extern "C" __MICRON_C_ALLOC_INTERPOSE void *
pvalloc(usize size) __fib_valign_spec
{
  constexpr usize mask = abc::__system_pagesize - 1;
  if ( size > ~usize{} - mask ) return abc::__c_result(nullptr);
  return abc::__c_aligned(abc::__system_pagesize, (abc::__c_size(size) + mask) & ~mask);
}

#undef __fib_valign_spec
#undef __MICRON_C_ALLOC_INTERPOSE
#endif
