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

#include "metadata.hpp"

#include "../../../mem.hpp"
#include "../../../memory/cmemory.hpp"
#include "../../../simd/types.hpp"
#include "../../../type_traits.hpp"
#include "../../../types.hpp"

namespace abc
{

//^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
//  __tlsf_list: O(1) two level segregated fit
// our buddy list greatly underperformed on lots of small tiny allocations
// this has been implemented to alleviate that pressure and speed up performance for general purpose code
// all ops are o(1)
//
//  block layout (within __hdr_offset of 32b, reused for compat across systems):
//    offset 0:  total block size in bytes (incl header)
//    offset 4:  __block_alloc / __block_free / __block_tombstone
//    offset 8:  previous physical block
//    offset 16: free-list link
//    offset 24: free-list link
//    offset 32: meta

template<typename T, i64 Min, i32 Mx = 64>
  requires(micron::is_trivially_constructible_v<T> and micron::is_trivially_destructible_v<T> and (bool)((Min & (Min - 1)) == 0))
struct __tlsf_list {

  static constexpr usize __block_align = __hdr_offset;         // 32
  static constexpr usize __min_block = __block_align * 2;      // 64
  static constexpr i32 __sl_log2 = 4;
  static constexpr i32 __sl_count = 1 << __sl_log2;                 // 16
  static constexpr i32 __fl_shift = 6;                              // log2(64)
  static constexpr i32 __fl_count = 26;                             // indices 0..25
  static constexpr i32 __list_count = __fl_count * __sl_count;      // 416
  static constexpr i32 __temporal_ring = 2;

  static_assert(__block_align >= 32, "header must fit in __hdr_offset");
  static_assert((1ULL << __fl_shift) == __min_block, "__fl_shift must equal log2(__min_block)");
  static_assert(__fl_count <= 32, "__fl_count must fit in u32 bitmap");
  static_assert(Mx <= 64, "Mx must be <= 64");

  struct tlsf_hdr {
    u32 bsize;
    i32 flags;
    tlsf_hdr *prev_phys;

    union {
      tlsf_hdr *next_free;
      usize requested;      // Live redzoned blocks end at the trailing canary.
    };

    tlsf_hdr *prev_free;
  };

  static_assert(sizeof(tlsf_hdr) <= __hdr_offset, "tlsf_hdr must fit in __hdr_offset bytes");

  byte *base;        // pool start (= start sentinel address)
  usize total;       // data-region size between sentinels
  i32 fl_count;      // runtime FL levels used
  usize allocated_bytes;
  usize tombstoned_bytes;
  u32 fl_bitmap;                                                 // first-level bitmap
  u32 sl_bitmap[__fl_count];                                     // second-level bitmaps
  tlsf_hdr *heads[__list_count];                                 // free-list heads  [fi * __sl_count + si]
  tlsf_hdr *temporal_active[__list_count][__temporal_ring];      // N active temporal blocks per class (rotated)
  u8 temporal_rotor[__list_count];                               // next slot to insert/return for class i

  __attribute__((always_inline)) static inline usize
  align_up(usize v, usize a) noexcept
  {
    return (v + a - 1) & ~(a - 1);
  }

  // floor(log2(v)),  v must be > 0
  __attribute__((always_inline)) static inline i32
  fls64(usize v) noexcept
  {
    return 63 - __builtin_clzll(v);
  }

  __attribute__((always_inline)) static inline i32
  idx(i32 fi, i32 si) noexcept
  {
    return fi * __sl_count + si;
  }

  __attribute__((always_inline)) static inline void
  mapping_insert(usize size, i32 &fi, i32 &si) noexcept
  {
    i32 fl = fls64(size);
    fi = fl - __fl_shift;
    i32 shift = fl - __sl_log2;
    si = (i32)((size >> shift) & (__sl_count - 1));
  }

  __attribute__((always_inline)) static inline void
  mapping_search(usize size, i32 &fi, i32 &si) noexcept
  {
    i32 fl = fls64(size);
    i32 shift = fl - __sl_log2;
    size += ((usize)1 << shift) - 1;
    fl = fls64(size);
    fi = fl - __fl_shift;
    shift = fl - __sl_log2;
    si = (i32)((size >> shift) & (__sl_count - 1));
  }

  __attribute__((always_inline)) inline tlsf_hdr *
  next_phys(tlsf_hdr *b) const noexcept
  {
    return micron::ptr_cast<tlsf_hdr *>(reinterpret_cast<byte *>(b) + (usize)b->bsize);
  }

  __attribute__((always_inline)) inline void
  fl_insert(tlsf_hdr *block) noexcept
  {
    i32 fi, si;
    mapping_insert((usize)block->bsize, fi, si);
    i32 i = idx(fi, si);

    tlsf_hdr *head = heads[i];
    block->next_free = head;
    block->prev_free = nullptr;
    if ( head ) head->prev_free = block;
    heads[i] = block;

    block->flags = __block_free;
    fl_bitmap |= (1u << fi);
    sl_bitmap[fi] |= (1u << si);
  }

  __attribute__((always_inline)) inline void
  fl_remove(tlsf_hdr *block) noexcept
  {
    i32 fi, si;
    mapping_insert((usize)block->bsize, fi, si);
    i32 i = idx(fi, si);

    tlsf_hdr *prev = block->prev_free;
    tlsf_hdr *next = block->next_free;
    if ( prev )
      prev->next_free = next;
    else
      heads[i] = next;

    if ( next ) next->prev_free = prev;

    if ( !heads[i] ) {
      sl_bitmap[fi] &= ~(1u << si);
      if ( !sl_bitmap[fi] ) fl_bitmap &= ~(1u << fi);
    }
  }

  __attribute__((always_inline)) inline tlsf_hdr *
  find_free(usize needed) noexcept
  {
    i32 fi, si;
    mapping_search(needed, fi, si);
    if ( fi >= fl_count ) return nullptr;

    u32 sl_map = sl_bitmap[fi] & (~0u << si);
    if ( !sl_map ) {

      u32 fl_map = fl_bitmap & (~0u << (fi + 1));
      if ( !fl_map ) return nullptr;
      fi = __builtin_ctz(fl_map);
      sl_map = sl_bitmap[fi];
    }
    si = __builtin_ctz(sl_map);

    const i32 i = idx(fi, si);
    tlsf_hdr *block = heads[i];
    tlsf_hdr *next = block->next_free;
    heads[i] = next;
    if ( next ) {
      next->prev_free = nullptr;
    } else {
      const u32 new_sl = sl_bitmap[fi] & ~(1u << si);
      sl_bitmap[fi] = new_sl;
      if ( new_sl == 0 ) fl_bitmap &= ~(1u << fi);
    }
    return block;
  }

  __attribute__((always_inline)) inline void
  try_split(tlsf_hdr *block, usize needed) noexcept
  {
    usize remain = (usize)block->bsize - needed;
    if ( remain < __min_block ) return;

    block->bsize = (u32)needed;

    tlsf_hdr *rem = micron::ptr_cast<tlsf_hdr *>(reinterpret_cast<byte *>(block) + needed);
    rem->bsize = (u32)remain;
    rem->prev_phys = block;

    tlsf_hdr *after = next_phys(rem);
    after->prev_phys = rem;

    fl_insert(rem);
  }

  __attribute__((always_inline)) inline void
  coalesce_and_free(tlsf_hdr *block) noexcept
  {
    bool merged = false;
    // forward merge
    tlsf_hdr *next = next_phys(block);
    if ( next->flags == __block_free ) {
      fl_remove(next);
      block->bsize = (u32)((usize)block->bsize + (usize)next->bsize);
      merged = true;
    }

    // backward merge
    tlsf_hdr *prev = block->prev_phys;
    if ( prev && prev->flags == __block_free ) {
      fl_remove(prev);
      prev->bsize = (u32)((usize)prev->bsize + (usize)block->bsize);
      // The merged-away header no longer represents a live block start.
      block->flags = __block_free;
      block = prev;
      merged = true;
    }

    if ( merged ) next_phys(block)->prev_phys = block;
    fl_insert(block);
  }

  void
  __impl_zero_arrays() noexcept
  {
    fl_bitmap = 0;
    for ( i32 i = 0; i < __fl_count; ++i ) sl_bitmap[i] = 0;
    for ( i32 i = 0; i < __list_count; ++i ) {
      heads[i] = nullptr;
      for ( i32 r = 0; r < __temporal_ring; ++r ) temporal_active[i][r] = nullptr;
      temporal_rotor[i] = 0;
    }
  }

  void
  __impl_init_memory(byte *_ptr, usize _len)
  {
    uintptr_t p = (uintptr_t)_ptr;
    uintptr_t r = align_up(p, __block_align);
    usize adjust = r - p;
    if ( _len <= adjust ) goto fail;
    {
      byte *aligned = (byte *)r;
      usize usable = _len - adjust;
      usable = (usable / __block_align) * __block_align;

      // need start-sentinel + at least __min_block + end-sentinel
      if ( usable < 2 * __block_align + __min_block ) goto fail;

      // reject pools > 4 GiB
      usize data = usable - 2 * __block_align;
      if ( data > (usize)0xFFFFFFFFu ) goto fail;

      base = aligned;
      total = data;

      i32 fl = fls64(total);
      fl_count = fl - __fl_shift + 1;
      if ( fl_count > __fl_count ) fl_count = __fl_count;
      if ( fl_count < 1 ) fl_count = 1;

      __impl_zero_arrays();

      tlsf_hdr *ss = micron::ptr_cast<tlsf_hdr *>(base);
      ss->bsize = (u32)__block_align;
      ss->flags = __block_alloc;
      ss->prev_phys = nullptr;
      ss->next_free = nullptr;
      ss->prev_free = nullptr;

      tlsf_hdr *es = micron::ptr_cast<tlsf_hdr *>(base + __block_align + total);
      es->bsize = (u32)__block_align;
      es->flags = __block_alloc;
      es->prev_phys = nullptr;
      es->next_free = nullptr;
      es->prev_free = nullptr;

      tlsf_hdr *blk = micron::ptr_cast<tlsf_hdr *>(base + __block_align);
      blk->bsize = (u32)total;
      blk->flags = __block_free;
      blk->prev_phys = ss;

      es->prev_phys = blk;

      fl_insert(blk);
      return;
    }
  fail:
    base = nullptr;
    total = 0;
    fl_count = 0;
  }

  ~__tlsf_list() noexcept = default;
  __tlsf_list(void) = delete;

  __tlsf_list(const T &mem) noexcept : base(nullptr), total(0), fl_count(0), allocated_bytes(0), tombstoned_bytes(0), fl_bitmap(0)
  {
    __impl_zero_arrays();
    if ( mem.zero() or mem.len < (usize)Min ) micron::abort();
    __impl_init_memory(mem.ptr, mem.len);
  }

  __tlsf_list(const T &mem, u8 *) noexcept : __tlsf_list(mem) { }

  __tlsf_list(const __tlsf_list &) = delete;

  __tlsf_list(__tlsf_list &&o)
      : base(o.base), total(o.total), fl_count(o.fl_count), allocated_bytes(o.allocated_bytes), tombstoned_bytes(o.tombstoned_bytes),
        fl_bitmap(o.fl_bitmap)
  {
    o.base = nullptr;
    o.total = 0;
    o.fl_count = 0;
    o.allocated_bytes = 0;
    o.tombstoned_bytes = 0;
    o.fl_bitmap = 0;

    for ( i32 i = 0; i < __fl_count; ++i ) {
      sl_bitmap[i] = o.sl_bitmap[i];
      o.sl_bitmap[i] = 0;
    }
    for ( i32 i = 0; i < __list_count; ++i ) {
      heads[i] = o.heads[i];
      o.heads[i] = nullptr;
      for ( i32 r = 0; r < __temporal_ring; ++r ) {
        temporal_active[i][r] = o.temporal_active[i][r];
        o.temporal_active[i][r] = nullptr;
      }
      temporal_rotor[i] = o.temporal_rotor[i];
      o.temporal_rotor[i] = 0;
    }
  }

  __tlsf_list &operator=(const __tlsf_list &) = delete;

  __tlsf_list &
  operator=(__tlsf_list &&o)
  {
    base = o.base;
    total = o.total;
    fl_count = o.fl_count;
    allocated_bytes = o.allocated_bytes;
    tombstoned_bytes = o.tombstoned_bytes;
    fl_bitmap = o.fl_bitmap;

    o.base = nullptr;
    o.total = 0;
    o.fl_count = 0;
    o.allocated_bytes = 0;
    o.tombstoned_bytes = 0;
    o.fl_bitmap = 0;

    for ( i32 i = 0; i < __fl_count; ++i ) {
      sl_bitmap[i] = o.sl_bitmap[i];
      o.sl_bitmap[i] = 0;
    }
    for ( i32 i = 0; i < __list_count; ++i ) {
      heads[i] = o.heads[i];
      o.heads[i] = nullptr;
      for ( i32 r = 0; r < __temporal_ring; ++r ) {
        temporal_active[i][r] = o.temporal_active[i][r];
        o.temporal_active[i][r] = nullptr;
      }
      temporal_rotor[i] = o.temporal_rotor[i];
      o.temporal_rotor[i] = 0;
    }
    return *this;
  }

  __attribute__((always_inline)) static inline usize
  adjusted_block_size(usize user_n) noexcept
  {
    constexpr usize overhead = sizeof(micron::simd::i256) + __hdr_offset;
    constexpr usize align_mask = __block_align - 1;
    if ( user_n > micron::numeric_limits<usize>::max() - overhead - align_mask ) return 0;
    usize needed = (user_n + overhead + align_mask) & ~align_mask;
    return needed < __min_block ? __min_block : needed;
  }

  __attribute__((always_inline)) inline bool
  __clear_temporal_class(tlsf_hdr *block, usize size) noexcept
  {
    i32 fi, si;
    mapping_search(size, fi, si);
    if ( fi < 0 || fi >= fl_count ) return false;
    const i32 i = idx(fi, si);
    for ( i32 r = 0; r < __temporal_ring; ++r ) {
      if ( temporal_active[i][r] == block ) {
        temporal_active[i][r] = nullptr;
        return true;
      }
    }
    return false;
  }

  [[gnu::noinline]] void
  __clear_temporal(tlsf_hdr *block, usize size) noexcept
  {
    if ( __clear_temporal_class(block, size) ) return;
    if ( size > __min_block ) (void)__clear_temporal_class(block, size - __block_align);
  }

  T
  allocate(usize n) noexcept
  {
    if ( !base ) return { nullptr, 0 };

    usize needed = adjusted_block_size(n);
    if ( needed == 0 ) return { nullptr, 0 };

    tlsf_hdr *block = find_free(needed);
    if ( !block ) return { nullptr, 0 };

    try_split(block, needed);
    block->flags = __block_alloc;
    const usize block_size = (usize)block->bsize;
    allocated_bytes += block_size;

    return { reinterpret_cast<byte *>(block) + __hdr_offset, block_size - __hdr_offset };
  }

  T
  temporal_allocate(usize n) noexcept
  {
    if ( !base ) return { nullptr, 0 };

    usize needed = adjusted_block_size(n);
    if ( needed == 0 ) return { nullptr, 0 };

    i32 fi, si;
    mapping_search(needed, fi, si);
    if ( fi >= 0 && fi < fl_count ) {
      i32 i = idx(fi, si);
      u8 r = temporal_rotor[i] & (__temporal_ring - 1);
      tlsf_hdr *blk = temporal_active[i][r];
      if ( !blk || blk->bsize < needed ) {
        r ^= 1u;
        blk = temporal_active[i][r];
      }
      if ( blk && blk->bsize >= needed ) {
        temporal_rotor[i] = r ^ 1u;
        return { reinterpret_cast<byte *>(blk) + __hdr_offset, (usize)blk->bsize - __hdr_offset };
      }
    }

    tlsf_hdr *block = find_free(needed);
    if ( !block ) return { nullptr, 0 };

    try_split(block, needed);
    block->flags = __block_alloc | __block_temporal;
    const usize block_size = (usize)block->bsize;
    allocated_bytes += block_size;

    if ( fi >= 0 && fi < fl_count ) {
      i32 i = idx(fi, si);
      const u8 r = temporal_rotor[i];
      temporal_active[i][r] = block;
      temporal_rotor[i] = r ^ 1u;
    }

    return { reinterpret_cast<byte *>(block) + __hdr_offset, block_size - __hdr_offset };
  }

  T
  allocate_exact(usize n) noexcept
  {
    if ( !base ) return { nullptr, 0 };
    if ( n < __min_block ) return { nullptr, 0 };
    if ( (n & (n - 1)) != 0 ) return { nullptr, 0 };

    i32 fi, si;
    mapping_insert(n, fi, si);
    if ( fi < 0 || fi >= fl_count ) return { nullptr, 0 };

    i32 i = idx(fi, si);
    if ( !heads[i] ) return { nullptr, 0 };

    tlsf_hdr *block = heads[i];
    fl_remove(block);
    block->flags = __block_alloc;
    allocated_bytes += (usize)block->bsize;

    return { reinterpret_cast<byte *>(block) + __hdr_offset, (usize)block->bsize - __hdr_offset };
  }

  ret_flag
  tombstone(byte *ptr) noexcept
  {
    tlsf_hdr *hdr = micron::ptr_cast<tlsf_hdr *>(ptr - __hdr_offset);
    if ( !(hdr->flags & __block_alloc) ) return { __flag_invalid };

    usize bsz = (usize)hdr->bsize;
    if ( hdr->flags & __block_temporal ) __clear_temporal(hdr, bsz);
    hdr->flags = __block_tombstone;
    allocated_bytes -= bsz;
    tombstoned_bytes += bsz;

    return __flag_tombstoned;
  }

  ret_flag
  tombstone(T &node) noexcept
  {
    if ( !node.ptr or node.len == 0 ) return __flag_invalid;
    return tombstone(node.ptr);
  }

  bool
  is_tombstoned(byte *ptr) const noexcept
  {
    const tlsf_hdr *hdr = micron::ptr_cast<const tlsf_hdr *>(ptr - __hdr_offset);
    return (hdr->flags & __block_tombstone) != 0;
  }

  bool
  is_temporal(byte *ptr) noexcept
  {
    tlsf_hdr *hdr = reinterpret_cast<tlsf_hdr *>(ptr - __hdr_offset);
    return (hdr->flags & __block_temporal) != 0;
  }

  ret_flag
  deallocate(byte *ptr) noexcept
  {
    if ( !ptr || !base ) return __flag_failure;

    tlsf_hdr *block = micron::ptr_cast<tlsf_hdr *>(ptr - __hdr_offset);
    usize bsz = (usize)block->bsize;
    const i32 flags = block->flags;

    if ( flags == __block_free ) return { __flag_invalid };

    if ( flags & __block_tombstone )
      tombstoned_bytes -= bsz;
    else
      allocated_bytes -= bsz;

    if ( flags & __block_temporal ) [[unlikely]] {
      __clear_temporal(block, bsz);
    }

    coalesce_and_free(block);
    return { __flag_ok };
  }

  ret_flag
  deallocate(T &node) noexcept
  {
    if ( !node.ptr or node.len == 0 ) return __flag_invalid;
    return deallocate(node.ptr);
  }

  T
  reallocate(T node, usize new_size) noexcept
  {
    if ( !base ) return { nullptr, 0 };
    if ( !node.ptr ) return allocate(new_size);
    if ( new_size == 0 ) {
      deallocate(node);
      return { nullptr, 0 };
    }

    if ( node.len >= new_size && new_size > (node.len >> 1) ) return node;

    T nnode = allocate(new_size);
    if ( !nnode.ptr ) return { nullptr, 0 };

    usize to_copy = (node.len < nnode.len) ? node.len : nnode.len;
    micron::memcpy(nnode.ptr, node.ptr, to_copy);
    deallocate(node);
    return nnode;
  }

  usize
  available() const noexcept
  {
    if ( !base ) return 0;
    return total - allocated_bytes;
  }

  usize
  __total() const noexcept
  {
    return total;
  }

  usize
  tombstoned() const noexcept
  {
    return tombstoned_bytes;
  }

  usize
  used() const noexcept
  {
    return allocated_bytes;
  }

  usize
  block_size(byte *ptr) const noexcept
  {
    if ( !base || !ptr ) return 0;
    byte *data_lo = base + __block_align;
    byte *data_hi = base + __block_align + total;
    byte *blk = ptr - __hdr_offset;
    if ( blk < data_lo || blk >= data_hi ) return 0;
    const tlsf_hdr *hdr = micron::ptr_cast<const tlsf_hdr *>(blk);
    return (usize)hdr->bsize;
  }

  bool
  is_allocated(byte *ptr) const noexcept
  {
    if ( !ptr || !base ) return false;
    byte *data_lo = base + __block_align;
    byte *data_hi = base + __block_align + total;
    byte *blk = ptr - __hdr_offset;
    if ( blk < data_lo || blk >= data_hi ) return false;
    const tlsf_hdr *hdr = micron::ptr_cast<const tlsf_hdr *>(blk);

    return hdr->flags != __block_free;
  }

  usize
  allocated_size(byte *ptr) const noexcept
  {
    if ( !is_allocated(ptr) ) return 0;
    return block_size(ptr);
  }

#if defined(ABCMALLOC_DOCTOR_HELP)
  // deep corruption walk
  template<class V>
  void
  __doctor_walk(V &v)
  {
    if ( !base ) return;
    byte *data_lo = base + __block_align;
    byte *es_addr = base + __block_align + total;

    // sentinels
    tlsf_hdr *ss = reinterpret_cast<tlsf_hdr *>(base);
    if ( ss->bsize != (u32)__block_align || ss->flags != __block_alloc ) v.note("tlsf: start sentinel corrupt", base);
    tlsf_hdr *es = reinterpret_cast<tlsf_hdr *>(es_addr);
    if ( es->bsize != (u32)__block_align || es->flags != __block_alloc ) v.note("tlsf: end sentinel corrupt", es_addr);

    // physical block chain via next_phys
    tlsf_hdr *cur = reinterpret_cast<tlsf_hdr *>(data_lo);
    tlsf_hdr *prev = ss;
    usize guard = 0;
    const usize maxg = (total / __min_block) + 8;
    while ( reinterpret_cast<byte *>(cur) < es_addr && guard++ < maxg ) {
      byte *cb = reinterpret_cast<byte *>(cur);
      ++v.blocks;
      u32 bs = cur->bsize;
      if ( bs == 0 || (bs & (__block_align - 1)) != 0 ) {
        v.note("tlsf: block bsize zero or misaligned", cb);
        break;
      }
      if ( cb + bs > es_addr ) {
        v.note("tlsf: block extends past data region", cb);
        break;
      }
      const bool flags_known = (cur->flags == __block_free || cur->flags == __block_alloc || cur->flags == __block_tombstone
                                || cur->flags == (__block_alloc | __block_temporal));
      if ( !flags_known ) v.note("tlsf: block flags not a valid block_flags", cb);
      if ( cur->prev_phys != prev ) {
        v.note("tlsf: prev_phys back-link mismatch", cb);
        if ( v.repair ) {
          cur->prev_phys = prev;
          v.did_repair("tlsf: fixed prev_phys back-link", cb);
        }
      }
      tlsf_hdr *nx = next_phys(cur);
      if ( cur->flags == __block_free && reinterpret_cast<byte *>(nx) < es_addr && nx->flags == __block_free )
        v.note("tlsf: adjacent free blocks (missed coalescing)", cb);
      prev = cur;
      cur = nx;
    }
    if ( guard >= maxg )
      v.note("tlsf: physical walk overran (corrupt bsize chain)", base);
    else if ( es->prev_phys != prev )
      v.note("tlsf: end sentinel prev_phys != last block", es_addr);

    for ( i32 fi = 0; fi < __fl_count; ++fi ) {
      u32 want_sl = 0;
      for ( i32 si = 0; si < __sl_count; ++si )
        if ( heads[idx(fi, si)] != nullptr ) want_sl |= (1u << si);
      if ( sl_bitmap[fi] != want_sl ) {
        if ( v.repair ) {
          sl_bitmap[fi] = want_sl;
          v.did_repair("tlsf: recomputed sl_bitmap from heads", base);
        } else
          v.note("tlsf: sl_bitmap disagrees with heads[]", base);
      }
    }
    u32 want_fl = 0;
    for ( i32 fi = 0; fi < __fl_count; ++fi )
      if ( sl_bitmap[fi] ) want_fl |= (1u << fi);
    if ( fl_bitmap != want_fl ) {
      if ( v.repair ) {
        fl_bitmap = want_fl;
        v.did_repair("tlsf: recomputed fl_bitmap from sl_bitmap", base);
      } else
        v.note("tlsf: fl_bitmap disagrees with sl_bitmap", base);
    }

    for ( i32 i = 0; i < __list_count; ++i ) {
      tlsf_hdr *n = heads[i];
      tlsf_hdr *pr = nullptr;
      usize gc = 0;
      while ( n && gc++ < maxg ) {
        ++v.freelist_nodes;
        byte *nb = reinterpret_cast<byte *>(n);
        if ( nb < data_lo || nb >= es_addr ) {
          v.note("tlsf: free-list node out of bounds", n);
          if ( v.repair ) {
            if ( pr )
              pr->next_free = nullptr;
            else
              heads[i] = nullptr;
            v.did_repair("tlsf: truncated free-list at bad node", n);
          }
          break;
        }
        if ( n->flags != __block_free ) v.note("tlsf: free-list node not flagged free", n);
        if ( n->prev_free != pr ) {
          v.note("tlsf: free-list prev_free back-link mismatch", n);
          if ( v.repair ) {
            n->prev_free = pr;
            v.did_repair("tlsf: fixed prev_free back-link", n);
          }
        }
        pr = n;
        n = n->next_free;
      }
      if ( gc >= maxg ) v.note("tlsf: free-list cycle / overrun", base);
    }
  }
#endif
};

};      // namespace abc
