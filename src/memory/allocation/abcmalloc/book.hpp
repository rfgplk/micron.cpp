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

#include "../../../except.hpp"
#include "../../../memory/addr.hpp"
#include "../../../types.hpp"
#include "../../mman.hpp"
#include "../kmemory.hpp"
#include "cache_list.hpp"
#include "config.hpp"
#include "free_list.hpp"
#include "hooks.hpp"
#include "sheet_header.hpp"

namespace abc
{

// calling it a sheet to avoid conf. with system pages
template<u64 Sz> class sheet
{
public:
  constexpr static const u64 __size_class = Sz;      // needed for tomb_for<> dispatch
private:
  using stack_page_list = __buddy_list<micron::__chunk<byte>, __size_class, 64>;
  micron::__chunk<byte> __kernel_memory;
  stack_page_list __book;
  usize __guard_offset;

  // the out of process inspector has to cross these three; see abcmalloc/inspect.hpp
  friend struct __ins_probe;

  // when a new malloc happens insert it into the book

  inline __attribute__((always_inline)) void
  __impl_release(void) noexcept
  {
    if ( !__kernel_memory.zero() ) {
      __sheet_unregister(__kernel_memory.ptr, __kernel_memory.len);
      __release_kernel_chunk(__kernel_memory);
      __kernel_memory.ptr = nullptr;
      __kernel_memory.len = 0;
    }
  }

public:
  ~sheet() noexcept { __impl_release(); };

  sheet(void) = delete;

  sheet(__arena *owner, const micron::__chunk<byte> &mem) : __kernel_memory(mem), __book(mem), __guard_offset(0)
  {
    __sheet_register(owner, mem.ptr, mem.len);
  }

  // for guard pages
  sheet(__arena *owner, const micron::__chunk<byte> &mem, usize offset)
      : __kernel_memory(mem), __book(micron::__chunk<byte>{ mem.ptr, mem.len - offset }), __guard_offset(offset)
  {
    __sheet_register(owner, mem.ptr, mem.len);
  }

  sheet(const sheet &) = delete;

  sheet(sheet &&o) : __kernel_memory(micron::move(o.__kernel_memory)), __book(micron::move(o.__book)), __guard_offset(o.__guard_offset)
  {
    o.__guard_offset = 0;
  }

  sheet &operator=(const sheet &) = delete;

  sheet &
  operator=(sheet &&o)
  {
    __kernel_memory = micron::move(o.__kernel_memory);
    __book = micron::move(o.__book);
    __guard_offset = o.__guard_offset;
    o.__guard_offset = 0;
    return *this;
  }

  bool
  freeze(void)
  {
    if ( micron::mprotect(__kernel_memory.ptr, allocated(), micron::prot_read) != 0 ) {
      return false;
    }
    return true;
  }

  bool
  freeze(int prot)
  {
    if ( micron::mprotect(__kernel_memory.ptr, allocated(), prot) != 0 ) {
      return false;
    }
    return true;
  }

  void
  release(void)
  {
    __impl_release();
  }

  bool
  empty(void) const noexcept
  {
    return __kernel_memory.zero();
  }

  // request to allocate mem of sz, fail silently (return nullptr)
  micron::__chunk<byte>
  mark(usize mem_sz)
  {
    if ( empty() ) return { nullptr, 0 };
    micron::__chunk<byte> _p = __book.allocate(mem_sz);
    if ( _p.zero() or _p.invalid() ) return { nullptr, 0 };
    return _p;
  }

  // allows marking at existing location
  micron::__chunk<byte>
  temporal_mark(usize mem_sz)
  {
    if ( empty() ) return { nullptr, 0 };
    micron::__chunk<byte> _p = __book.temporal_allocate(mem_sz);
    if ( _p.zero() or _p.invalid() ) return { nullptr, 0 };
    return _p;
  }

  // request to allocate mem of sz, fail loudly, force quote
  micron::__chunk<byte>
  try_mark(usize mem_sz)
  {
    if ( empty() ) micron::abort();
    micron::__chunk<byte> _p = __book.allocate(mem_sz);

    if ( _p.zero() or _p.invalid() ) return { micron::numeric_limits<byte *>::max(), 0xFF };
    return _p;
  }

  // request to deallocate mem of sz
  bool
  try_unmark(micron::__chunk<byte> _p)
  {
    if ( empty() ) micron::abort();
    if ( _p.zero() ) micron::abort();
    auto r = __book.deallocate(_p);
    if ( r == __flag_out_of_space ) return false;
    if ( r == __flag_invalid or r == __flag_failure ) return false;
    return true;
  }

  bool
  try_tombstone(micron::__chunk<byte> _p)
  {
    if ( empty() ) micron::abort();
    if ( _p.zero() ) micron::abort();
    auto r = __book.tombstone(_p);
    if ( r == __flag_out_of_space ) return false;
    if ( r == __flag_invalid or r == __flag_failure ) return false;
    return true;
  }

  bool
  try_unmark_no_size(byte *_p)
  {
    if ( empty() ) micron::abort();
    if ( _p == nullptr ) micron::abort();
    __book.deallocate(_p);
    return true;
  }

  // deprecated technically
  bool
  try_tombstone_no_size(byte *_p)
  {
    if ( empty() ) micron::abort();
    if ( _p == nullptr ) micron::abort();
    __book.tombstone(_p);
    return true;
  }

  bool
  find(byte *_p)
  {
    if ( _p == nullptr ) return false;
    if ( empty() ) micron::abort();
    if ( _p == nullptr ) micron::abort();
    return __book.is_allocated(_p) && !__book.is_tombstoned(_p);
  }

  // header-read fast path used by the per-class free cache
  usize
  block_size_of(byte *ptr) const
  {
    return __book.block_size(ptr);
  }

  // true iff ptr is a live (allocated, in-range) block start
  bool
  is_block_allocated(byte *ptr) const
  {
    // and !ts
    return __book.is_allocated(ptr) && !__book.is_tombstoned(ptr);
  }

  void
  __forget_temporal() noexcept
  {
    __builtin_memset(__book.active, 0, sizeof(__book.active));
  }

  bool
  is_temporal_block(byte *ptr)
  {
    return __book.is_temporal(ptr);
  }

  usize
  available() const
  {
    if ( empty() ) return 0;
    return __book.available();
  }

  usize
  total() const
  {
    if ( empty() ) return 0;
    return __book.__total();
  }

  // to be used in loops where sheet is always allocd
  usize
  ftotal() const
  {
    return __book.__total();
  }

  usize
  used() const
  {
    return __book.used();
  }

  usize
  tombstoned() const
  {
    return __book.tombstoned();
  }

  usize
  allocated() const
  {
    return __kernel_memory.len - __guard_offset;
  }

  addr_t *
  addr() const
  {
    return micron::ptr_cast<addr_t *>(__kernel_memory.ptr);
  }

  addr_t *
  addr_end() const
  {
    return micron::ptr_cast<addr_t *>(__kernel_memory.ptr + __kernel_memory.len - __guard_offset);
  }

  bool
  is_at(addr_t *_addr) const
  {
    if ( _addr >= addr() and _addr < addr_end() ) return true;
    return false;
  }

  void
  reset(void)
  {
    __impl_release();
  }

#if defined(ABCMALLOC_DOCTOR_HELP)
  template<class V>
  void
  __doctor_walk(V &v)
  {
    __book.__doctor_walk(v);
  }
#endif
};

template<u64 Sz>
sheet<Sz>
make_sheet(__arena *owner, usize req_size)
{
  return sheet<Sz>(owner, __get_kernel_chunk<micron::__chunk<byte>>(req_size));
}

// tslf cache sheets
// implemented to alleviate pressures for small allocations

template<u64 Sz> class tlsf_sheet
{
public:
  constexpr static const u64 __size_class = Sz;      // exposed for tomb_for<> dispatch
private:
  using stack_page_list = __tlsf_list<micron::__chunk<byte>, __size_class, 64>;
  micron::__chunk<byte> __kernel_memory;
  stack_page_list __book;
  usize __guard_offset;

  // the out of process inspector has to cross these three; see abcmalloc/inspect.hpp
  friend struct __ins_probe;

  inline __attribute__((always_inline)) void
  __impl_release(void)
  {
    if ( !__kernel_memory.zero() ) {
      __sheet_unregister(__kernel_memory.ptr, __kernel_memory.len);
      __release_kernel_chunk(__kernel_memory);
      __kernel_memory.ptr = nullptr;
      __kernel_memory.len = 0;
    }
  }

public:
  ~tlsf_sheet() { __impl_release(); };

  tlsf_sheet(void) = delete;

  tlsf_sheet(__arena *owner, const micron::__chunk<byte> &mem) : __kernel_memory(mem), __book(mem), __guard_offset(0)
  {
    __sheet_register(owner, mem.ptr, mem.len);
  }

  tlsf_sheet(__arena *owner, const micron::__chunk<byte> &mem, usize offset)
      : __kernel_memory(mem), __book(micron::__chunk<byte>{ mem.ptr, mem.len - offset }), __guard_offset(offset)
  {
    __sheet_register(owner, mem.ptr, mem.len);
  }

  tlsf_sheet(const tlsf_sheet &) = delete;

  tlsf_sheet(tlsf_sheet &&o)
      : __kernel_memory(micron::move(o.__kernel_memory)), __book(micron::move(o.__book)), __guard_offset(o.__guard_offset)
  {
    o.__guard_offset = 0;
  }

  tlsf_sheet &operator=(const tlsf_sheet &) = delete;

  tlsf_sheet &
  operator=(tlsf_sheet &&o)
  {
    __kernel_memory = micron::move(o.__kernel_memory);
    __book = micron::move(o.__book);
    __guard_offset = o.__guard_offset;
    o.__guard_offset = 0;
    return *this;
  }

  bool
  freeze(void)
  {
    if ( micron::mprotect(__kernel_memory.ptr, allocated(), micron::prot_read) != 0 ) return false;
    return true;
  }

  bool
  freeze(int prot)
  {
    if ( micron::mprotect(__kernel_memory.ptr, allocated(), prot) != 0 ) return false;
    return true;
  }

  void
  release(void)
  {
    __impl_release();
  }

  bool
  empty(void) const noexcept
  {
    return __kernel_memory.zero();
  }

  micron::__chunk<byte>
  mark(usize mem_sz)
  {
    if ( empty() ) return { nullptr, 0 };
    micron::__chunk<byte> _p = __book.allocate(mem_sz);
    if ( _p.zero() or _p.invalid() ) return { nullptr, 0 };
    return _p;
  }

  micron::__chunk<byte>
  temporal_mark(usize mem_sz)
  {
    if ( empty() ) return { nullptr, 0 };
    micron::__chunk<byte> _p = __book.temporal_allocate(mem_sz);
    if ( _p.zero() or _p.invalid() ) return { nullptr, 0 };
    return _p;
  }

  micron::__chunk<byte>
  try_mark(usize mem_sz)
  {
    if ( empty() ) micron::abort();
    micron::__chunk<byte> _p = __book.allocate(mem_sz);
    if ( _p.zero() or _p.invalid() ) return { micron::numeric_limits<byte *>::max(), 0xFF };
    return _p;
  }

  bool
  try_unmark(micron::__chunk<byte> _p)
  {
    if ( empty() ) micron::abort();
    if ( _p.zero() ) micron::abort();
    auto r = __book.deallocate(_p);
    if ( r == __flag_out_of_space ) return false;
    if ( r == __flag_invalid or r == __flag_failure ) return false;
    return true;
  }

  bool
  try_tombstone(micron::__chunk<byte> _p)
  {
    if ( empty() ) micron::abort();
    if ( _p.zero() ) micron::abort();
    auto r = __book.tombstone(_p);
    if ( r == __flag_out_of_space ) return false;
    if ( r == __flag_invalid or r == __flag_failure ) return false;
    return true;
  }

  bool
  try_unmark_no_size(byte *_p)
  {
    if ( empty() ) micron::abort();
    if ( _p == nullptr ) micron::abort();
    __book.deallocate(_p);
    return true;
  }

  bool
  try_tombstone_no_size(byte *_p)
  {
    if ( empty() ) micron::abort();
    if ( _p == nullptr ) micron::abort();
    __book.tombstone(_p);
    return true;
  }

  bool
  find(byte *_p)
  {
    if ( _p == nullptr ) return false;
    if ( empty() ) micron::abort();
    if ( _p == nullptr ) micron::abort();
    return __book.is_allocated(_p) && !__book.is_tombstoned(_p);
  }

  usize
  available() const
  {
    return empty() ? 0 : __book.available();
  }

  usize
  total() const
  {
    return empty() ? 0 : __book.__total();
  }

  usize
  ftotal() const
  {
    return __book.__total();
  }

  usize
  used() const
  {
    return __book.used();
  }

  usize
  tombstoned() const
  {
    return __book.tombstoned();
  }

  usize
  allocated() const
  {
    return __kernel_memory.len - __guard_offset;
  }

  static auto *
  __header(byte *block) noexcept
  {
    return micron::ptr_cast<typename stack_page_list::tlsf_hdr *>(block - __hdr_offset);
  }

  usize
  block_size_of(byte *ptr) const
  {
    return __book.block_size(ptr);
  }

  // true iff ptr is a live (allocated, in-range) block start
  bool
  is_block_allocated(byte *ptr) const
  {
    // and !ts
    return __book.is_allocated(ptr) && !__book.is_tombstoned(ptr);
  }

  void
  __forget_temporal() noexcept
  {
    __builtin_memset(__book.temporal_active, 0, sizeof(__book.temporal_active));
  }

  bool
  is_temporal_block(byte *ptr)
  {
    return __book.is_temporal(ptr);
  }

  addr_t *
  addr() const
  {
    return micron::ptr_cast<addr_t *>(__kernel_memory.ptr);
  }

  addr_t *
  addr_end() const
  {
    return micron::ptr_cast<addr_t *>(__kernel_memory.ptr + __kernel_memory.len - __guard_offset);
  }

  bool
  is_at(addr_t *_addr) const
  {
    if ( _addr >= addr() and _addr < addr_end() ) return true;
    return false;
  }

  void
  reset(void)
  {
    __impl_release();
  }

#if defined(ABCMALLOC_DOCTOR_HELP)
  template<class V>
  void
  __doctor_walk(V &v)
  {
    __book.__doctor_walk(v);
  }
#endif
};

template<u64 Sz>
tlsf_sheet<Sz>
make_tlsf_sheet(__arena *owner, usize req_size)
{
  return tlsf_sheet<Sz>(owner, __get_kernel_chunk<micron::__chunk<byte>>(req_size));
}

};      // namespace abc
