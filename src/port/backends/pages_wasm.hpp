//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../memory/allocation/wasmalloc/wasmalloc.hpp"
#include "../../memory/mmap_bits.hpp"

namespace micron::port
{
inline constexpr usize page_size = __micron_wasm_page_size;
inline constexpr usize large_page_size = page_size;
inline constexpr bool has_paging = false;

struct page_span {
  addr_t *ptr;
  usize len;

  bool
  failed() const noexcept
  {
    return ptr == nullptr;
  }
};

inline page_span
page_alloc(usize n, bool = false) noexcept
{
  if ( !n || n > ~usize(0) - (page_size - 1) ) return {};
  const usize bytes = (n + page_size - 1) & ~(page_size - 1);
  auto *ptr = static_cast<addr_t *>(wasmalloc::aligned_alloc(page_size, bytes));
  return { ptr, ptr ? bytes : 0 };
}

inline void
page_free(page_span s) noexcept
{
  if ( s.ptr ) wasmalloc::aligned_free(s.ptr, page_size);
}

// Linear memory cannot reserve inaccessible ranges or change page permissions.
inline page_span page_reserve(usize) noexcept { return {}; }
inline bool page_commit(addr_t *, usize) noexcept { return false; }
inline void page_decommit(addr_t *, usize) noexcept { }
inline bool page_protect(addr_t *, usize, int) noexcept { return false; }
inline void page_discard(addr_t *, usize) noexcept { }

struct heap_size {
  usize total;
  usize free;
};

inline heap_size
heap_extent() noexcept
{
  const auto bytes = wasm::linear_memory_bytes();
  return { bytes > ~usize(0) ? ~usize(0) : static_cast<usize>(bytes), 0 };
}

inline bool
addr_readable(const void *p) noexcept
{
  return p && reinterpret_cast<uintptr_t>(p) < wasm::linear_memory_bytes();
}
}      // namespace micron::port
