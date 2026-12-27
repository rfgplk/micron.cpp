// Distributed under the MIT License.
// See LICENSE for details.
#pragma once

#include "fib_gate.hpp"
#include "fib_runs.hpp"
#include "harden.hpp"
#include "mpsc_free.hpp"
#include "oom.hpp"
#include "sheet_header.hpp"
#include "stats.hpp"
#include "../../../atomic/intrin.hpp"
#include "../../../bits.hpp"
#include "../../../errno.hpp"
#include "../../../math/arith.hpp"
#include "../../../memory/placement_new.hpp"

namespace abc
{

inline constexpr usize __remote_tombstone_size = ~usize{};

class __arena
{
public:
  __fib_gate __gate;

private:
  using chunk = micron::__chunk<byte>;
  static constexpr unsigned idle_poll_interval = __fib_pointer_inbox ? 16 : 8;
  u8 remote_polls{ 1 }, remote_delay{};

  struct last_slot {
    byte *ptr{};
    __fib_run *run{};
    u8 *live{};
    __fib_interval requests{};
    u32 capacity{};
    u8 slot{};
    bool available{};

    void
    bind(byte *p, __fib_run &r, unsigned i, __fib_interval sizes, bool released) noexcept
    {
      // a live byte alone cannot account for trimming or temporal reuse
      if ( ABC_FIB_CACHE_LIMITS || r.trim || r.temporal ) {
        *this = {};
        return;
      }
      *this = { p, &r, &r.live[i], sizes, r.capacity, u8(i), released };
    }
  } hot{};

  static constexpr unsigned class_count = __fib_classes_by_size.count;
  u32 active_classes{};
  u8 last_magazine{};

  __fib_window *windows{}, *standby{};
  __fib_window *ranks[__fib_rank_count]{};
  usize inventory[__fib_rank_count]{};
  unsigned rank_mask{};
  unsigned next_layout{ __fib_provisioned ? 3u : 0u };

  [[gnu::always_inline]] bool
  parked_full(const __fib_run &r) const noexcept
  {
#if ABC_FIB_CACHE_LIMITS
    return parked_count[r.rank] >= __fib_cache_limits[r.tier];
#else
    return parked_count[r.rank] == 256;
#endif
  }

  u16 parked_count[__fib_rank_count]{};
  __fib_run *active[class_count]{}, *vacant[class_count]{};
  __fib_run *parked[__fib_rank_count]{}, *quarantined[__fib_rank_count]{};
  __fib_direct *large{}, *idle_direct{}, *retired_direct{}, *direct_cache[sizeof(usize) * 8]{};
  __fib_window *idle_window{};
  __fib_region spare{};
  chunk last_temporal[__fib_classes + __fib_rank_count + 1]{};
  usize window_count{}, free_pages{}, mapped_bytes{}, tier_bytes[5]{};
  static constexpr usize initial_windows = __fib_bytes_per_worker ? 1 + (__fib_bytes_per_worker - 1) / (__fib_units * __fib_unit) : 1;
  static constexpr usize retain_budget = __fib_retain_bytes;
  usize retained_bytes{};
  bool provisioned{}, populate_write{ true }, temporal_used{};
  unsigned hint_class{ 1 };
  usize hint_filled{};
  unsigned cadence{};

  struct run_hint {
    uintptr_t tag{};      // zero marks an empty hint
    __fib_run *run{};
  };

  static constexpr unsigned hint_count = __fib_hint_count;
  alignas(64) run_hint hints[hint_count]{};

  static unsigned
  hint_index(uintptr_t page) noexcept
  {
    // mix in the window address since provisioned runs often start at the same offset
    const auto window = page / (__sheet_align / __fib_unit);
    return (page ^ window) & (hint_count - 1);
  }

  void
  remember_hint(byte *p, __fib_run *r) noexcept
  {
    const auto page = reinterpret_cast<uintptr_t>(p) / __fib_unit;
    hints[hint_index(page)] = { page + 1, r };
  }

  __fib_magazine<__fib_run_batch> recent[class_count]{};
  static constexpr bool hot_enabled
      = !__default_enforce_provenance && !__fib_doctor && !__default_collect_stats && __default_per_class_free_cache
        && !__default_persistent_mode && !__default_launder && !__default_redzone && !__default_zero_on_alloc && !__default_zero_on_free
        && !__default_poison_on_free && !__default_full_on_free && !__default_sanitize && !__default_oom_enable;
  // Keep explicit provisioning and tier limits tied to the requested class.
  static constexpr bool bitmap_reuse
      = hot_enabled && __fib_bitmap_reuse && !__fib_has_class_demand && !ABC_FIB_SHEET_LIMITS && !ABC_FIB_CACHE_LIMITS;
  static constexpr usize window_limit = initial_windows + 8 + (hot_enabled ? retain_budget / (__fib_units * __fib_unit) : 0);
  __mpsc_free_queue<__fib_inbox_size, __fib_pointer_inbox> inbox{};
  micron::atomic_token<usize> pending{ 0 };
  micron::atomic_flag overflow_lock{};
  __fib_deferred *overflow_head{}, *overflow_tail{};

  template<class T>
  static T *
  metadata() noexcept
  {
    auto *p = __fib_map_metadata<T>();
    return p ? new (p) T{} : nullptr;
  }

  void
  drop_spare() noexcept
  {
    if ( spare.base ) {
      __fib_unback(spare);
      spare = {};
    }
  }

  static void
  account(usize &counter, usize value) noexcept
  {
    micron::atom::store(&counter, value, micron::atomic_release);
  }

  void
  sync_ranks(__fib_window &w, unsigned previous, unsigned current) noexcept
  {
    for ( unsigned changed = previous ^ current; changed; changed &= changed - 1 ) {
      const auto i = micron::countr_zero(changed);
      if ( current & (1u << i) ) {
        w.next_rank[i] = ranks[i];
        if ( ranks[i] ) ranks[i]->prev_rank[i] = &w;
        ranks[i] = &w;
        rank_mask |= 1u << i;
      } else {
        auto *prev = w.prev_rank[i], *next = w.next_rank[i];
        if ( prev )
          prev->next_rank[i] = next;
        else
          ranks[i] = next;
        if ( next ) next->prev_rank[i] = prev;
        w.next_rank[i] = w.prev_rank[i] = nullptr;
        if ( !ranks[i] ) rank_mask &= ~(1u << i);
      }
    }
  }

  bool
  prepare_window(usize pages, u8 minimum_rank = 0) noexcept
  {
    if ( !standby ) {
      auto *w = idle_window;
      if ( w )
        idle_window = w->next;
      else
        w = __fib_map_metadata<__fib_window>();
      if ( !w ) [[unlikely]]
        return false;
      while ( __fib_layouts[next_layout].max_rank < minimum_rank ) ++next_layout;
      new (w) __fib_window(next_layout);
      w->trim = !__default_persistent_mode && window_count >= initial_windows + 8;
      const usize bytes = usize(__fib_layouts[w->layout].pages) * __fib_unit;
      if constexpr ( hot_enabled && retain_budget )
        if ( w->trim && bytes == __fib_units * __fib_unit && bytes <= retain_budget - retained_bytes ) {
          w->retained = true;
          w->trim = false;
        }
      if ( hot_enabled && spare.base && spare.bytes == bytes ) {
        static_cast<__fib_region &>(*w) = spare;
        spare = {};
        w->touched = bytes / __fib_unit;
      } else if ( !__fib_back(*w, this, bytes, false) ) [[unlikely]] {
        w->next = idle_window;
        idle_window = w;
        return false;
      }
      standby = w;
    }
    auto &w = *standby;
    const usize units = w.bytes / __fib_unit;
    const usize end = micron::min(units, w.touched + pages);
#if !defined(__micron_os_bsd)
    const usize offset = w.touched * __fib_unit, length = (end - w.touched) * __fib_unit;
    if ( populate_write && length >= 4 * __system_pagesize && !(offset % __system_pagesize) ) {
      const auto status = micron::madvise(micron::ptr_cast<addr_t *>(w.base + offset), length, micron::madv_populate_write);
      if ( !status )
        w.touched = end;
      else if ( status == -micron::error::out_of_memory )
        return false;
      else
        populate_write = false;
    }
#endif
    for ( ; w.touched < end; ++w.touched ) static_cast<volatile byte *>(w.base)[w.touched * __fib_unit] = 0;
    if ( w.touched < units ) return true;
    w.tree.init(w.layout);
    if ( !__fib_publish(w, true) ) [[unlikely]] {
      __fib_publish(w, false);
      __fib_unback(w);
      w.next = idle_window;
      idle_window = &w;
      standby = nullptr;
      return false;
    }
    w.next = windows;
    if ( windows ) windows->prev = &w;
    windows = &w;
    w.tree.track(inventory);
    sync_ranks(w, 0, w.tree.mask);
    ++window_count;
    if constexpr ( hot_enabled && retain_budget )
      if ( w.retained ) retained_bytes += w.bytes;
    account(free_pages, free_pages + units);
    if ( next_layout < 3 ) ++next_layout;
    account(mapped_bytes, mapped_bytes + w.bytes);
    standby = nullptr;
    return true;
  }

  void
  unlink_run(__fib_run &r) noexcept
  {
    if ( !r.listed ) return;
    if ( r.prev )
      r.prev->next = r.next;
    else
      active[r.magazine] = r.next;
    if ( r.next ) r.next->prev = r.prev;
    if constexpr ( bitmap_reuse )
      if ( !active[r.magazine] ) active_classes &= ~(1u << r.magazine);
    r.prev = r.next = nullptr;
    r.listed = false;
  }

  void
  list_run(__fib_run &r) noexcept
  {
    r.next = active[r.magazine];
    if ( r.next ) r.next->prev = &r;
    active[r.magazine] = &r;
    if constexpr ( bitmap_reuse ) active_classes |= 1u << r.magazine;
    r.listed = true;
  }

  bool
  can_reclaim(const __fib_window &w, unsigned first, unsigned end) const noexcept
  {
    for ( unsigned i = first; i < end; ++i ) {
      const auto &r = w.runs[i];
      if ( !r.node ) continue;
      if ( r.temporal || r.retired || quarantined[r.rank] == &r ) return false;
      if constexpr ( __fib_provisioned )
        if ( __fib_class_demand[r.cls] ) return false;
      // NOTE: used includes cached slots
      // a remote free stays live until the owner drains it
      if ( r.used )
        for ( unsigned slot = 0; slot < r.slots; ++slot )
          if ( r.has(slot) ) return false;
    }
    return true;
  }

  bool
  reclaim_subtree(__fib_window &w, u8 rank) noexcept
  {
    const auto &layout = __fib_layouts[w.layout];
    for ( unsigned i = 0; i < layout.count; ++i ) {
      unsigned id = layout.roots[i];
      // preorder puts all 2n minus 1 nodes of an n page subtree next to each other
      const auto root_end = id + 2 * __fib_topology.sizes[__fib_topology.nodes[id].rank] - 1;
      while ( id < root_end ) {
        const auto node = __fib_topology.nodes[id];
        const auto units = __fib_topology.sizes[node.rank];
        const auto state = w.tree.state[id];
        if ( state == __fib_tree::split && node.rank > rank ) {
          ++id;
          continue;
        }
        const unsigned end = node.start + units;
        if ( node.rank >= rank && (state == __fib_tree::split || state == __fib_tree::occupied) && can_reclaim(w, node.start, end) ) {
          evict<false>(w, node.start, end);
          for ( unsigned page = node.start; page < end; ++page )
            if ( auto &r = w.runs[page]; r.node ) release_run(r, false);
          return true;
        }
        id += 2 * units - 1;
      }
    }
    return false;
  }

  bool
  reclaim_for(u8 rank) noexcept
  {
    unsigned links = 8, candidates = 2;
    for ( auto *w = windows; w && links && candidates; w = w->next, --links ) {
      if ( w->frozen || w->trim || !w->runs_in_use || __fib_layouts[w->layout].max_rank < rank ) continue;
      --candidates;
      if ( !can_reclaim(*w, 0, __fib_layouts[w->layout].pages) ) {
        if constexpr ( __fib_subtree_reclaim )
          if ( reclaim_subtree(*w, rank) ) return true;
        continue;
      }
      evict(*w);
      for ( unsigned i = 0; i < __fib_layouts[w->layout].pages; ++i )
        if ( auto &r = w->runs[i]; r.node ) release_run(r, false);
      return true;
    }
    return false;
  }

#if ABC_FIB_SHEET_LIMITS
  // NOTE: at the tier limit only windows already charged to that tier may supply a run
  bool
  limited_window(u8 tier, u8 rank, __fib_window *&choice) noexcept
  {
    unsigned count = 0;
    for ( auto *w = windows; w; w = w->next ) {
      for ( unsigned page = 0; page < __fib_layouts[w->layout].pages; ++page ) {
        const auto &r = w->runs[page];
        if ( !r.node || r.tier != tier ) continue;
        ++count;
        if ( !w->frozen && (w->tree.mask & (~0u << rank)) ) choice = w;
        break;
      }
    }
    return count >= __fib_sheet_limits[tier];
  }
#endif

  __fib_run *
  reserve_run(u8 rank, [[maybe_unused]] u8 tier) noexcept
  {
#if ABC_FIB_SHEET_LIMITS
    __fib_window *choice = nullptr;
    if ( limited_window(tier, rank, choice) ) return choice ? take_run(*choice, rank) : nullptr;
#endif
    unsigned possible = rank_mask & (~0u << rank);
    if ( !possible ) {
      // keep one grant per rank so alternating sizes can reuse both
      // a larger cached block can also satisfy this rank
      for ( unsigned i = rank; i < __fib_rank_count; ++i ) {
        if ( parked_count[i] < 2 ) continue;
        auto *victim = parked[i]->next;
        parked[i]->next = victim->next;
        --parked_count[i];
        victim->parked = false;
        release_run(*victim);
        possible = rank_mask & (~0u << rank);
        break;
      }
      if constexpr ( hot_enabled )
        if ( !possible && __fib_topology.sizes[rank] > 8 && reclaim_for(rank) ) possible = rank_mask & (~0u << rank);
    }
    while ( !possible ) {
      if ( !prepare_window(__fib_units, rank) ) [[unlikely]]
        return nullptr;
      possible = rank_mask & (~0u << rank);
    }
    return take_run(*ranks[micron::countr_zero(possible)], rank);
  }

  [[gnu::always_inline]] __fib_run *
  take_run(__fib_window &w, u8 rank) noexcept
  {
    unsigned before = w.tree.mask;
    const u16 id = w.tree.take(rank);
    sync_ranks(w, before, w.tree.mask);
    const auto at = __fib_topology.nodes[id].start;
    const auto units = __fib_topology.sizes[rank];
    auto &r = w.runs[at];
    r = {};
    r.window = &w;
    r.trim = w.trim;
    r.node = id;
    r.rank = rank;
    r.address = w.base + usize(at) * __fib_unit;
    ++w.runs_in_use;
    w.pages_in_use += units;
    account(free_pages, free_pages - units);
    if constexpr ( !__default_persistent_mode )
      if ( provisioned ) advance_window(w, rank, units);
    return &r;
  }

  static void
  publish_run(__fib_run &r) noexcept
  {
    // WARNING: readers can use the slot geometry as soon as start is visible
    const auto at = __fib_topology.nodes[r.node].start;
    const unsigned end = at + __fib_topology.sizes[r.rank];
    for ( unsigned i = at; i < end; ++i ) micron::atom::store(&r.window->start[i], u16(at + 1), micron::atomic_release);
  }

  void
  advance_window(const __fib_window &w, u8 rank, usize units) noexcept
  {
    const usize next = __fib_layouts[standby ? standby->layout : next_layout].pages;
    usize supply = 0;
    for ( unsigned bits = rank_mask & (~0u << rank); bits; bits &= bits - 1 ) {
      const unsigned source = unsigned(micron::countr_zero(bits));
      supply += inventory[source] * __fib_yields.entries[source][rank];
      if ( !standby && supply > next / units ) return;
    }
    if ( !standby && supply > 2 && usize(w.pages_in_use) * 4 < w.bytes / __fib_unit ) return;
    const usize remaining = next - (standby ? standby->touched : 0);
    // spread the first writes over the grants left at this rank
    // reserve_run finishes the window if we run out early
    const usize batch = micron::min(usize{ 64 }, micron::max(usize{ 2 }, (remaining + supply) / (supply + 1)));
    prepare_window(batch);
  }

  [[gnu::always_inline]] void
  untrack_window(__fib_window &w) noexcept
  {
    w.tree.track(nullptr);
    sync_ranks(w, w.tree.mask, 0);
    account(free_pages, free_pages - (w.bytes / __fib_unit - w.pages_in_use));
  }

  void
  discard_window(__fib_window &w, bool recycle = false) noexcept
  {
    __fib_publish(w, false);
    if ( !w.frozen ) untrack_window(w);
    if ( w.prev )
      w.prev->next = w.next;
    else
      windows = w.next;
    if ( w.next ) w.next->prev = w.prev;
    // only trim may keep the backing
    // leave the guard in place while the window has no owner
    if ( hot_enabled && recycle && w.trim && !w.frozen && !spare.base && w.bytes == __fib_units * __fib_unit )
      spare = w;
    else
      __fib_unback(w);
    --window_count;
    if constexpr ( hot_enabled && retain_budget )
      if ( w.retained ) retained_bytes -= w.bytes;
    account(mapped_bytes, mapped_bytes - w.bytes);
    w.next = idle_window;
    idle_window = &w;
  }

  void
  release_run(__fib_run &r, bool discard_idle = true) noexcept
  {
    auto &w = *r.window;
    const auto node = __fib_topology.nodes[r.node];
    const auto units = __fib_topology.sizes[node.rank];
    if constexpr ( hot_enabled ) {
      // a small slot can start on any page of the run
      // a whole grant only needs a hint on its first page
      const auto first = reinterpret_cast<uintptr_t>(w.base) / __fib_unit + node.start;
      const unsigned pages = r.cls ? units : 1;
      for ( unsigned i = 0; i < pages; ++i ) {
        auto &hint = hints[hint_index(first + i)];
        if ( hint.run == &r ) hint = {};
      }
    }
    if ( hot.run == &r ) hot = {};
    if ( r.cls && vacant[r.magazine] == &r ) vacant[r.magazine] = nullptr;
    if ( r.listed ) unlink_run(r);
    for ( unsigned i = node.start; i < unsigned(node.start) + units; ++i ) micron::atom::store(&w.start[i], u16(0), micron::atomic_release);
    const auto before = w.tree.mask;
    w.tree.release(r.node);
    if ( !w.frozen ) {
      sync_ranks(w, before, w.tree.mask);
      account(free_pages, free_pages + units);
    }
    w.pages_in_use -= units;
    --w.runs_in_use;
    account(tier_bytes[r.tier], tier_bytes[r.tier] - usize(units) * __fib_unit);
    r.node = 0;
    if ( discard_idle && !w.runs_in_use && (w.frozen || window_count > window_limit) ) discard_window(w, true);
  }

  __fib_run *
  new_small(u8 cls) noexcept
  {
    static_assert((__fib_classes - 1) * 32 + __fib_head + __fib_rz + 31 <= 65535);
    const u16 stride = static_cast<u16>(((static_cast<usize>(cls) * 32 + __fib_head + __fib_rz + 31) / 32) * 32);
    const usize goal = cls > 16 ? 16 : 8;
    const usize pages = micron::min((stride * goal + __fib_unit - 1) / __fib_unit, usize(__fib_topology.sizes[__fib_topology.max_rank]));
    auto *r = reserve_run(__fib_ranks.entries[pages], __fib_tier(usize(cls) * 32 - 1));
    if ( !r ) return nullptr;
    const usize bytes = usize(__fib_topology.sizes[__fib_topology.nodes[r->node].rank]) * __fib_unit;
    r->cls = cls;
    r->magazine = __fib_classes_by_size.entries[cls - 1].magazine;
    r->stride = stride;
    r->multiplier = __fib_slot_multiplier(stride);
    r->slots = static_cast<u16>(micron::min(usize{ 128 }, bytes / stride));
    r->vacant_bits[0] = r->allowed(0);
    r->vacant_bits[1] = r->allowed(1);
    r->capacity = u32(cls) * 32;
    r->address += __fib_head;
    r->tier = __fib_tier(r->capacity - 1);
    publish_run(*r);
    account(tier_bytes[r->tier], tier_bytes[r->tier] + bytes);
    list_run(*r);
    if constexpr ( hot_enabled )
      for ( usize offset = 0; offset < bytes; offset += __fib_unit ) remember_hint(r->address + offset, r);
    return r;
  }

  // cached slots and whole grants stay charged to used with the live byte clear
  [[gnu::noinline]] void
  spill_hot() noexcept
  {
    auto item = hot;
    hot = {};
    auto &r = *item.run;
    if ( r.cls )
      store_slot(item.ptr, r, item.slot);
    else {
      r.used = 0;
      if ( parked_full(r) )
        release_run(r);
      else
        park(r);
    }
  }

  [[gnu::noinline]] void
  vacate_slot(__fib_run &r, unsigned slot) noexcept
  {
    r.vacant_bits[slot / 64] |= u64{ 1 } << (slot % 64);
    if ( !--r.used && !r.retired ) {
      if ( vacant[r.magazine] && vacant[r.magazine] != &r ) {
        release_run(r);
        return;
      }
      vacant[r.magazine] = &r;
    }
    if ( !r.listed ) list_run(r);
  }

  [[gnu::always_inline]] bool
  cache_slot(byte *p, __fib_run &r, unsigned slot) noexcept
  {
    if ( r.set(slot, false) ) purge(*r.window);
    // A rotating set of equal-sized objects can use the same fast path as a single object.
    else if ( !ABC_FIB_CACHE_LIMITS && r.magazine == last_magazine && !hot.available && !r.trim ) [[unlikely]]
      hot.bind(p, r, slot, __fib_classes_by_size.requests[r.cls - 1], true);
    else
      store_slot(p, r, slot);
    return true;
  }

  [[gnu::always_inline]] void
  store_slot(byte *p, __fib_run &r, unsigned slot) noexcept
  {
    if ( !recent[r.magazine].put(p, r, slot) ) vacate_slot(r, slot);
  }

  [[gnu::always_inline]] chunk
  take_slot(__fib_run *r, usize requested = 0) noexcept
  {
    if ( vacant[r->magazine] == r ) vacant[r->magazine] = nullptr;
    unsigned word = 0;
    auto bits = r->unused(0);
    if ( !bits ) {
      word = 1;
      bits = r->unused(1);
    }
    const unsigned slot = unsigned(micron::countr_zero(bits)) + 64 * word;
    const auto rest = bits & (bits - 1);
    if constexpr ( hot_enabled )
      recent[r->magazine].refill(*r, word, rest);
    else
      r->vacant_bits[word] = rest;
    // A batch refill can move the entire remainder out of the run.
    const auto left = hot_enabled && __fib_run_batch ? r->unused(word) : rest;
    r->lengths.put(slot, requested);
    r->set(slot, true);
    ++r->used;
    if ( !left && (word || !r->unused(1)) ) unlink_run(*r);
    auto *p = r->address + usize(slot) * r->stride;
    if constexpr ( hot_enabled ) last_magazine = r->magazine;
    return { p, r->lengths.get(slot, r->capacity) };
  }

  [[gnu::always_inline]] chunk
  small(usize n) noexcept
  {
    // Temporal allocation can enter here without passing through push.
    if constexpr ( hot_enabled )
      if ( hot.available ) spill_hot();
    const auto entry = __fib_classes_by_size.entries[(n - 1) / 32];
    auto *r = active[entry.magazine];
    if ( !r ) r = new_small(entry.cls);
    return r ? take_slot(r, n) : chunk{};
  }

  [[gnu::always_inline]] chunk
  take_parked(__fib_run &r, u8 rank) noexcept
  {
    parked[rank] = r.next;
    --parked_count[rank];
    r.next = nullptr;
    r.parked = false;
    r.set(0, true);
    r.used = 1;
    if constexpr ( hot_enabled ) {
      if ( hot.available ) spill_hot();
      hot.bind(r.address, r, 0, __fib_pages_by_rank.requests[rank], false);
    }
    return { r.address, r.capacity };
  }

  void
  park(__fib_run &r) noexcept
  {
    const auto rank = r.rank;
    r.next = parked[rank];
    parked[rank] = &r;
    ++parked_count[rank];
    r.parked = true;
  }

  [[gnu::always_inline]] bool
  cache_whole(__fib_run &r) noexcept
  {
    if ( r.tier > 3 || parked_full(r) ) return false;
    if ( r.set(0, false) )
      purge(*r.window);
    else {
      r.used = 0;
      park(r);
    }
    return true;
  }

  chunk
  whole(u8 rank, usize size) noexcept
  {
    if ( auto *r = parked[rank] ) return take_parked(*r, rank);
    auto *r = reserve_run(rank, __fib_tier(size));
    if ( !r ) return {};
    const usize bytes = usize(__fib_topology.sizes[rank]) * __fib_unit;
    r->capacity = static_cast<u32>(bytes - __fib_diagnostic);
    r->slots = 1;
    r->multiplier = 1;
    r->tier = __fib_tier(size);
    account(tier_bytes[r->tier], tier_bytes[r->tier] + bytes);
    r->set(0, true);
    r->used = 1;
    publish_run(*r);
    if constexpr ( hot_enabled ) {
      if ( hot.available ) spill_hot();
      hot.bind(r->address, *r, 0, __fib_pages_by_rank.requests[rank], false);
      remember_hint(r->address, r);
    }
    return { r->address, r->capacity };
  }

  static unsigned
  bin(usize size) noexcept
  {
    return unsigned(micron::log2_floor(size));
  }

  [[gnu::noinline]] void
  drop_direct(__fib_direct &d) noexcept
  {
    __fib_publish(d, false);
    if ( d.prev )
      d.prev->next = d.next;
    else
      large = d.next;
    if ( d.next ) d.next->prev = d.prev;
    account(mapped_bytes, mapped_bytes - d.bytes);
    account(tier_bytes[4], tier_bytes[4] - d.bytes);
    __fib_unback(d);
    d.next = idle_direct;
    idle_direct = &d;
  }

  chunk
  dedicated(usize size) noexcept
  {
    if ( !size ) return {};      // log2_floor(0) is -1
    const auto index = bin(size);
    if constexpr ( hot_enabled && __default_multithread_safe ) {
      // A shallow inbox needs only one pop. Draining two same-bin frees would evict the first mapping.
      if ( !direct_cache[index] && (inbox.maybe_nonempty() || pending.get(micron::memory_order_relaxed)) ) drain_inbox<2>();
    }
    auto *d = direct_cache[index];
    if ( d ) {
      direct_cache[index] = nullptr;
      if ( d->capacity >= size ) {
        micron::atom::store(&d->live, true, micron::atomic_release);
        return { d->base, d->capacity };
      }
      drop_direct(*d);
    }
#if ABC_FIB_SHEET_LIMITS
    unsigned mappings = 0;
    for ( auto *entry = large; entry; entry = entry->next ) ++mappings;
    if ( mappings >= __fib_sheet_limits[4] ) return {};
#endif
    const usize step = micron::max(__system_pagesize, micron::min(__sheet_align, (usize{ 1 } << index) / 16));
    const auto padded = micron::math::arith::checked::add(size, step - 1 + __fib_diagnostic);
    if ( padded.overflow ) [[unlikely]]
      return {};
    const usize bytes = padded.value & ~(step - 1);
    if ( idle_direct ) {
      d = idle_direct;
      idle_direct = d->next;
      *d = {};
    } else
      d = metadata<__fib_direct>();
    if ( !d ) [[unlikely]]
      return {};
    d->capacity = bytes - __fib_diagnostic;
    d->cache_bin = index;
    d->live = true;
    if ( !__fib_back(*d, this, bytes, true) || !__fib_publish(*d, true) ) [[unlikely]] {
      if ( d->base ) {
        __fib_publish(*d, false);
        __fib_unback(*d);
      }
      d->next = idle_direct;
      idle_direct = d;
      return {};
    }
    d->next = large;
    if ( large ) large->prev = d;
    large = d;
    account(mapped_bytes, mapped_bytes + bytes);
    account(tier_bytes[4], tier_bytes[4] + bytes);
    return { d->base, d->capacity };
  }

  static __fib_run *
  run_at(__fib_region *r, const void *p) noexcept
  {
    auto *w = static_cast<__fib_window *>(r);
    const usize page = (reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(w->base)) / __fib_unit;
    const u16 first = micron::atom::load(&w->start[page], micron::atomic_acquire);
    return first ? &w->runs[first - 1] : nullptr;
  }

  static usize
  extent(__fib_region *range, const void *p) noexcept
  {
    if ( range->direct ) {
      auto *d = static_cast<__fib_direct *>(range);
      return p == d->base && micron::atom::load(&d->live, micron::atomic_acquire) ? d->capacity : 0;
    }
    auto *r = run_at(range, p);
    if ( !r ) return 0;
    const int slot = r->index(p);
    return slot >= 0 && r->has(unsigned(slot)) ? (r->cls ? r->lengths.get(unsigned(slot), r->capacity) : usize(r->capacity)) : 0;
  }

  unsigned
  temporal_key(usize n) const noexcept
  {
    if ( n < __fib_unit ) return __fib_classes_by_size.entries[(n - 1) / 32].cls;
    return __fib_classes
           + (n <= __fib_direct_limit - __fib_diagnostic ? __fib_ranks.entries[(n + __fib_diagnostic + __fib_unit - 1) / __fib_unit]
                                                         : __fib_rank_count);
  }

  bool
  set_temporal(byte *p, bool enabled) noexcept
  {
    auto *range = __fib_lookup(p);
    if ( !range ) return false;
    if ( range->direct )
      static_cast<__fib_direct *>(range)->temporal = enabled;
    else {
      auto *run = run_at(range, p);
      if ( !run ) return false;
      if ( enabled && hot.run == run ) hot = {};
      run->temporal = enabled;
    }
    return true;
  }

  void
  forget_temporal(chunk &last) noexcept
  {
    set_temporal(last.ptr, false);
    last = {};
  }

  [[gnu::always_inline]] void
  quarantine_run(__fib_run &r) noexcept
  {
    auto *previous = quarantined[r.rank];
    quarantined[r.rank] = &r;
    if ( previous ) release_run(*previous);
  }

  bool
  release(byte *p, usize claimed, bool retire, bool remote = false, __fib_region *range = nullptr) noexcept
  {
    if ( !range ) range = __fib_lookup(p);
    if ( !range || range->owner != this ) return false;
    __fib_run *r = nullptr;
    unsigned slot = 0;
    usize size;
    if ( range->direct ) {
      auto &d = *static_cast<__fib_direct *>(range);
      if ( p != d.base || !d.live ) return false;
      size = d.capacity;
    } else {
      r = run_at(range, p);
      if ( !r ) return false;
      const int i = r->index(p);
      if ( i < 0 || !r->has(unsigned(i)) ) return false;
      slot = unsigned(i);
      size = r->cls ? r->lengths.get(slot, r->capacity) : usize(r->capacity);
      if constexpr ( __default_redzone && !__fib_doctor ) {
        if ( r->cls && !verify_redzone(p, size) ) return fail_state();
      }
    }
    ABC_DOCTOR(if ( !doctor::check_release(p, size, r && r->cls ? 1 : 2, remote) ) return true;)
    if ( p == hot.ptr ) hot = {};
    const usize scrub = claimed && claimed < size ? claimed : size;
    if ( !range->frozen ) {
      poison_on_free(p, scrub);
      full_on_free(p, scrub);
      zero_on_free(p, scrub);
    }
    collect_stats<stat_type::dealloc>();
    collect_stats<stat_type::total_memory_freed>(size);
    ABC_DOCTOR(if ( !remote ) {
      if ( retire )
        doctor::record_tombstone(p, claimed);
      else
        doctor::record_free(p, claimed);
    })
    static_cast<void>(remote);
    if ( range->direct ) {
      auto &d = *static_cast<__fib_direct *>(range);
      micron::atom::store(&d.live, false, micron::atomic_release);
      if ( d.temporal && last_temporal[__fib_classes + __fib_rank_count].ptr == p ) last_temporal[__fib_classes + __fib_rank_count] = {};
      d.temporal = false;
      if constexpr ( __default_persistent_mode ) return true;
      if ( retire && !d.frozen ) {
        if ( retired_direct ) drop_direct(*retired_direct);
        retired_direct = &d;
        return true;
      }
      if ( d.frozen || size > (128u << 20) ) {
        drop_direct(d);
        return true;
      }
      const auto i = d.cache_bin;
      if ( direct_cache[i] ) drop_direct(*direct_cache[i]);
      direct_cache[i] = &d;
      return true;
    }
    auto &w = *r->window;
    const auto node = __fib_topology.nodes[r->node];
    if ( r->temporal ) {
      const auto key = r->cls ? unsigned(r->cls) : unsigned(__fib_classes + node.rank);
      if ( last_temporal[key].ptr == p ) {
        last_temporal[key] = {};
        r->temporal = false;
      }
    }
    if ( r->set(slot, false) ) {
      purge(w);
      return true;
    }
    --r->used;
    if ( r->cls ) {
      if ( !retire && !__default_persistent_mode ) r->vacant_bits[slot / 64] |= u64{ 1 } << (slot % 64);
      if ( retire || __default_persistent_mode ) {
        r->dead[slot / 64] |= u64{ 1 } << (slot % 64);
        ++r->retired;
      }
      if ( r->retired == r->slots && !__default_persistent_mode && !w.frozen ) {
        quarantine_run(*r);
        return true;
      }
      if ( !r->used && (w.frozen || (!r->retired && vacant[r->magazine] && vacant[r->magazine] != r)) ) {
        release_run(*r);
        return true;
      }
      if ( !r->used && !r->retired ) vacant[r->magazine] = r;
      if ( !r->listed && !w.frozen && r->used + r->retired < r->slots ) list_run(*r);
      return true;
    }
    if constexpr ( __default_persistent_mode ) return true;
    if ( !retire && !w.frozen && __default_per_class_free_cache && !__default_launder && r->tier <= 3 ) {
      if ( parked_full(*r) ) {
        release_run(*r);
        return true;
      }
      park(*r);
      return true;
    }
    const bool quarantine = retire || (r->tier == 3 && __tombstone_large) || (r->tier == 4 && __tombstone_huge);
    if ( quarantine && !w.frozen ) {
      quarantine_run(*r);
      return true;
    }
    release_run(*r);
    return true;
  }

  [[gnu::noinline]] chunk
  allocate(usize n) noexcept
  {
    if ( !n ) return {};
    if ( check_constraint(n) ) return {};
    if ( check_oom() ) abort_state();
    if ( !provisioned && !boot() ) [[unlikely]]
      return {};
    if ( standby && !(++cadence & 31) ) prepare_window(8);
    chunk c;
    if ( n < __fib_unit )
      c = small(n);
    else if ( n <= __fib_direct_limit - __fib_diagnostic )
      c = whole(__fib_ranks.entries[(n + __fib_diagnostic + __fib_unit - 1) / __fib_unit], n);
    else
      c = dedicated(n);
    if ( !c.ptr ) [[unlikely]]
      return {};
    sanitize_on_alloc(c.ptr, c.len);
    zero_on_alloc(c.ptr, c.len);
    if constexpr ( __default_redzone )
      if ( n < __fib_unit ) write_redzone(c.ptr, c.len);
    if constexpr ( __fib_diagnostic != 0 ) {
      auto *h = n < __fib_unit ? get_block_header(c.ptr) : micron::ptr_cast<block_header *>(c.ptr + c.len);
      h->order = n < __fib_unit ? static_cast<i32>(c.len + __hdr_offset) : static_cast<i32>(bin(c.len / __fib_unit + 1));
      h->flags = __block_alloc;
    }
    collect_stats<stat_type::alloc>();
    collect_stats<stat_type::total_memory_req>(n);
    collect_stats<stat_type::total_memory_throughput>(c.len);
    ABC_DOCTOR(doctor::record_alloc(c.ptr, n);)
    return c;
  }

public:
  __arena() = default;
  __arena(const __arena &) = delete;
  __arena &operator=(const __arena &) = delete;
  __arena(__arena &&) = delete;
  __arena &operator=(__arena &&) = delete;

  ~__arena()
  {
    while ( __remote_drain() ) {
    }
    while ( windows ) discard_window(*windows);
    __release_spare();
    while ( large ) drop_direct(*large);
    if ( standby ) {
      __fib_unback(*standby);
      __fib_unmap_metadata(standby);
    }
    while ( idle_window ) {
      auto *w = idle_window;
      idle_window = w->next;
      __fib_unmap_metadata(w);
    }
    while ( idle_direct ) {
      auto *d = idle_direct;
      idle_direct = d->next;
      __fib_unmap_metadata(d);
    }
  }

  void
  __release_spare() noexcept
  {
    if constexpr ( hot_enabled ) {
      __fib_gate::owner access{ __gate };
      drop_spare();
    }
  }

  void
  __adopt_worker() noexcept
  {
    // WARNING: callers may still hold grants from the last worker
    // only that worker may borrow the same temporal address again
    if ( temporal_used ) {
      __fib_gate::owner access{ __gate };
      for ( auto &last : last_temporal )
        if ( last.ptr ) forget_temporal(last);
      temporal_used = false;
    }
    __maybe_drain();
  }

  void
  __release_worker_cache() noexcept
  {
    __fib_gate::owner access{ __gate };
    sync_remote();
    if constexpr ( hot_enabled ) {
      if constexpr ( retain_budget ) {
        for ( auto *w = windows; w; ) {
          auto *next = w->next;
          if ( w->retained && !w->frozen && can_reclaim(*w, 0, __fib_layouts[w->layout].pages) ) purge(*w, false);
          w = next;
        }
        if ( standby && standby->retained ) {
          __fib_unback(*standby);
          standby->next = idle_window;
          idle_window = standby;
          standby = nullptr;
        }
      }
      drop_spare();
    }
  }

  bool
  boot() noexcept
  {
    __fib_gate::owner access{ __gate };
    if ( provisioned ) return true;
    while ( window_count < initial_windows )
      if ( !prepare_window(__fib_units) ) return false;
    if constexpr ( __fib_has_class_demand )
      for ( ; hint_class < __fib_classes; ++hint_class ) {
        while ( hint_filled < __fib_class_demand[hint_class] ) {
          auto *run = new_small(static_cast<u8>(hint_class));
          if ( !run ) return false;
          hint_filled += micron::min(__fib_class_demand[hint_class] - hint_filled, usize(run->slots));
        }
        hint_filled = 0;
      }
    provisioned = true;
    return true;
  }

private:
  [[gnu::noinline]] chunk
  push_uncached(usize n) noexcept
  {
    if constexpr ( hot_enabled ) {
      if ( n >= __fib_unit && n <= __fib_direct_limit ) {
        const auto rank = __fib_ranks.entries[(n + __fib_unit - 1) / __fib_unit];
        if ( auto *r = parked[rank] ) return take_parked(*r, rank);
      }
    }
    return allocate(n);
  }

public:
  [[gnu::always_inline]] chunk
  push(usize n) noexcept
  {
    __fib_gate::owner access{ __gate };
    if constexpr ( __default_launder ) return launder(n);
    if constexpr ( hot_enabled ) {
      if ( hot.available && hot.requests.contains(n) ) [[likely]] {
        hot.available = false;
        micron::atom::store(hot.live, u8{ 1 }, micron::atomic_release);
        return { hot.ptr, hot.capacity };
      }
      if ( n && n < __fib_unit ) {
        if ( hot.available ) [[unlikely]]
          spill_hot();
        const auto bucket = (n - 1) / 32;
        // The first sixteen classes have no gaps between consecutive 32-byte sizes.
        const auto index = bucket < 16 ? bucket : __fib_classes_by_size.entries[bucket].magazine;
        auto &cache = recent[index];
        if ( !cache.empty() ) [[likely]] {
          const auto entry = cache.take();
          entry.run->set(entry.slot, true);
          last_magazine = u8(index);
          return { entry.ptr, entry.run->capacity };
        }
        auto *r = active[index];
        if ( !r ) {
          if constexpr ( !bitmap_reuse ) return allocate(n);
          // Match only on a miss so an exact hit needs no bit scan.
          const auto matches = active_classes & __fib_classes_by_size.compatible[bucket];
          if ( !matches ) return allocate(n);
          r = active[micron::countr_zero(matches)];
        }
        return take_slot(r);
      }
    }
    return push_uncached(n);
  }

  [[gnu::always_inline]] bool
  __hot_pop(byte *p) noexcept
  {
    if constexpr ( hot_enabled ) {
      if ( p == hot.ptr && !hot.available ) [[likely]] {
        micron::atom::store(hot.live, u8{}, micron::atomic_release);
        hot.available = true;
        return true;
      }
    }
    return false;
  }

  [[gnu::always_inline]] byte *
  __hot_base_of(byte *p) const noexcept
  {
    if constexpr ( hot_enabled )
      if ( hot.ptr && !hot.available && reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(hot.ptr) < hot.capacity )
        return hot.ptr;
    return nullptr;
  }

  [[gnu::always_inline]] bool
  __hint_pop(byte *p) noexcept
  {
    if constexpr ( hot_enabled ) {
      const auto page = reinterpret_cast<uintptr_t>(p) / __fib_unit;
      const auto &hint = hints[hint_index(page)];
      if ( hint.tag == page + 1 ) [[likely]] {
        auto &r = *hint.run;
        if ( r.temporal ) return false;
        if ( !r.cls ) return r.address == p && r.has(0) && cache_whole(r);
        const int slot = r.index(p);
        if ( slot >= 0 && r.has(unsigned(slot)) ) return cache_slot(p, r, unsigned(slot));
      }
    }
    return false;
  }

  [[gnu::noinline]] bool
  __pop_known(byte *p, usize size, __fib_region *range) noexcept
  {
    if constexpr ( hot_enabled ) {
      if ( !range->direct && !range->frozen ) {
        auto *r = run_at(range, p);
        if ( r && !r->cls && r->address == p && r->has(0) && !r->temporal ) {
          remember_hint(p, r);
          if ( cache_whole(*r) ) return true;
        }
        if ( r && r->cls && !r->temporal ) {
          const int slot = r->index(p);
          if ( slot < 0 || !r->has(unsigned(slot)) ) return false;
          remember_hint(p, r);
          return cache_slot(p, *r, unsigned(slot));
        }
      }
    }
    return release(p, size, false, false, range);
  }

  static byte *
  __containing_block(__fib_region *range, byte *p) noexcept
  {
    if ( !range ) return nullptr;
    if ( range->direct ) {
      auto *d = static_cast<__fib_direct *>(range);
      return micron::atom::load(&d->live, micron::atomic_acquire) ? d->base : nullptr;
    }
    auto *r = run_at(range, p);
    if ( !r ) return nullptr;
    usize d = reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(r->address);
    unsigned slot = 0;
    if ( r->cls ) {
      if ( d >= usize(r->stride) * r->slots ) return nullptr;
      slot = static_cast<unsigned>(d / r->stride);
      d -= usize(slot) * r->stride;
    }
    return d < r->capacity && r->has(slot) ? p - d : nullptr;
  }

  chunk
  launder(usize n) noexcept
  {
    __fib_gate::owner access{ __gate };
    if ( !n ) return {};
    if ( check_constraint(n) ) return {};
    if ( check_oom() ) abort_state();
    auto &last = last_temporal[temporal_key(n)];
    if ( last.ptr ) sync_remote();
    ABC_DOCTOR(if ( last.ptr && doctor::quarantined(last.ptr) ) forget_temporal(last);)
    if ( last.ptr && last.len >= n ) return last;
    auto next = allocate(n);
    if ( !next.ptr ) return {};
    if ( last.ptr ) forget_temporal(last);
    if ( set_temporal(next.ptr, true) ) {
      last = next;
      temporal_used = true;
    }
    return next;
  }

  bool
  pop(byte *p) noexcept
  {
    __fib_gate::owner access{ __gate };
    return !p || release(p, 0, false);
  }

  bool
  pop(chunk c) noexcept
  {
    __fib_gate::owner access{ __gate };
    return !c.ptr || release(c.ptr, c.len, false);
  }

  bool
  pop(byte *p, usize n) noexcept
  {
    return pop({ p, n });
  }

  bool
  ts_pop(byte *p) noexcept
  {
    __fib_gate::owner access{ __gate };
    return p && release(p, 0, true);
  }

  bool
  ts_pop(chunk c) noexcept
  {
    __fib_gate::owner access{ __gate };
    return c.ptr && release(c.ptr, c.len, true);
  }

  bool
  ts_pop(byte *p, usize n) noexcept
  {
    return ts_pop({ p, n });
  }

  usize
  __size_of_alloc(addr_t *p) const noexcept
  {
    auto *r = __fib_lookup(p);
    return r && r->owner == this ? extent(r, p) : 0;
  }

  usize
  __shared_size_of_alloc(addr_t *p) const noexcept
  {
    return __size_of_alloc(p);
  }

  bool
  present(addr_t *p) const noexcept
  {
    return __size_of_alloc(p) != 0;
  }

  bool
  is_valid_block(addr_t *p) const noexcept
  {
    return present(p);
  }

  bool
  has_provenance(const addr_t *p) const noexcept
  {
    auto *r = __fib_lookup(p);
    return r && r->owner == this;
  }

  usize
  total_usage() const noexcept
  {
    return micron::atom::load(&mapped_bytes, micron::atomic_acquire);
  }

  template<u64 Sz>
  usize
  total_usage_of_class() const noexcept
  {
    constexpr u64 classes[]{ __class_precise, __class_small, __class_medium, __class_large, __class_huge };
    for ( unsigned i = 0; i < 5; ++i )
      if ( Sz == classes[i] ) return micron::atom::load(tier_bytes + i, micron::atomic_acquire);
    return 0;
  }

  usize
  __available_buffer() const noexcept
  {
    return micron::atom::load(&free_pages, micron::atomic_acquire) * __fib_unit;
  }

  byte *
  resize(byte *p, usize n, usize keep = ~usize{}) noexcept
  {
    __fib_gate::owner access{ __gate };
    if ( !p ) return push(n).ptr;
    auto *range = __fib_lookup(p);
    if ( !range || range->owner != this ) return nullptr;
    const usize old = extent(range, p);
    if ( !old ) return nullptr;
    if ( !n ) {
      pop(p);
      return nullptr;
    }
    ABC_DOCTOR(if ( doctor::quarantined(p) ) return nullptr;)
    if ( n <= old && !range->frozen ) {
      if constexpr ( __default_redzone ) {
        if ( !range->direct )
          if ( auto *r = run_at(range, p); r && r->cls ) {
            if ( !verify_redzone(p, old) ) {
              fail_state();
              return nullptr;
            }
            r->lengths.put(unsigned(r->index(p)), n);
            ABC_DOCTOR(get_block_header(p)->order = static_cast<i32>(n + __hdr_offset);)
            if ( r->temporal && last_temporal[r->cls].ptr == p ) last_temporal[r->cls].len = n;
            write_redzone(p, n);
            collect_stats<stat_type::total_memory_freed>(old - n);
          }
      }
      ABC_DOCTOR(doctor::record_realloc(p, n);) return p;
    }
    auto fresh = push(n);
    if ( !fresh.ptr ) [[unlikely]]
      return nullptr;
    micron::memcpy(fresh.ptr, p, micron::min(keep, old, n));
    pop(p);
    return fresh.ptr;
  }

  template<bool Whole = true>
  void
  evict(__fib_window &w, unsigned first = 0, unsigned end = 0) noexcept
  {
    if constexpr ( Whole ) end = __fib_layouts[w.layout].pages;
    const auto inside = [&](const __fib_run *r) {
      return r->window == &w && (Whole || unsigned(__fib_topology.nodes[r->node].start - first) < end - first);
    };
    if ( hot.run && inside(hot.run) ) {
      if ( hot.available ) {
        --hot.run->used;
        if ( hot.run->cls ) hot.run->vacant_bits[hot.slot / 64] |= u64{ 1 } << (hot.slot % 64);
      }
      hot = {};
    }
    // release_run clears the page hints as it reclaims each run
    if constexpr ( hot_enabled && Whole )
      for ( auto &hint : hints ) hint = {};
    for ( auto &m : recent ) m.evict(inside);
    for ( unsigned page = first; page < end; ++page )
      if ( auto &r = w.runs[page]; r.node ) {
        if ( r.listed ) unlink_run(r);
        auto rank = __fib_topology.nodes[r.node].rank;
        if ( r.parked ) {
          auto **link = &parked[rank];
          while ( *link != &r ) link = &(*link)->next;
          *link = r.next;
          r.next = nullptr;
          r.parked = false;
          --parked_count[rank];
        }
        if ( r.cls && vacant[r.magazine] == &r ) vacant[r.magazine] = nullptr;
        if ( quarantined[rank] == &r ) quarantined[rank] = nullptr;
      }
    if constexpr ( Whole )
      for ( auto &entry : last_temporal )
        if ( reinterpret_cast<uintptr_t>(entry.ptr) - reinterpret_cast<uintptr_t>(w.base) < w.bytes ) entry = {};
  }

  bool
  freeze(byte *p) noexcept
  {
    __fib_gate::exclusive access{ __gate };
    if ( !access ) return false;
    auto *r = __fib_lookup(p);
    if ( !r || r->owner != this || !extent(r, p) ) return false;
    if ( r->frozen ) return true;
    if ( micron::mprotect(r->base, r->bytes, micron::prot_read) != 0 ) return false;
    if ( r->direct ) {
      auto &last = last_temporal[__fib_classes + __fib_rank_count];
      if ( last.ptr == p ) forget_temporal(last);
    } else {
      auto &w = *static_cast<__fib_window *>(r);
      evict(w);
      untrack_window(w);
    }
    r->frozen = true;
    if ( !r->direct && !__default_persistent_mode ) {
      auto &w = *static_cast<__fib_window *>(r);
      for ( unsigned page = 0; page < __fib_layouts[w.layout].pages; ++page )
        if ( auto &run = w.runs[page]; run.node && !run.used ) release_run(run);
    }
    return true;
  }

  bool
  freeze(chunk c) noexcept
  {
    return freeze(c.ptr);
  }

  bool
  freeze(byte *p, usize) noexcept
  {
    return freeze(p);
  }

  void
  reset_page(byte *p) noexcept
  {
    __fib_gate::exclusive access{ __gate };
    if ( !access ) {
      fail_state();
      return;
    }
    if constexpr ( __default_persistent_mode ) {
      fail_state();
      return;
    }
    sync_remote();
    auto *r = __fib_lookup(p);
    if ( !r || r->owner != this ) return;
    ABC_DOCTOR(doctor::forget_region(r->base, r->bytes);)
    if ( r->direct ) {
      auto &d = *static_cast<__fib_direct *>(r);
      for ( auto &entry : direct_cache )
        if ( entry == &d ) entry = nullptr;
      if ( retired_direct == &d ) retired_direct = nullptr;
      if ( last_temporal[__fib_classes + __fib_rank_count].ptr == d.base ) last_temporal[__fib_classes + __fib_rank_count] = {};
      drop_direct(d);
      return;
    }
    auto &w = *static_cast<__fib_window *>(r);
    purge(w, false);
  }

  void
  purge(__fib_window &w, bool recycle = true) noexcept
  {
    evict(w);
    for ( unsigned page = 0; page < __fib_layouts[w.layout].pages; ++page )
      if ( auto &run = w.runs[page]; run.node )
        account(tier_bytes[run.tier], tier_bytes[run.tier] - usize(__fib_topology.sizes[__fib_topology.nodes[run.node].rank]) * __fib_unit);
    discard_window(w, recycle);
  }

  bool
  __remote_push(byte *p, usize size, __fib_region *range = nullptr) noexcept
  {
    if constexpr ( !__default_multithread_safe ) return false;
    if ( inbox.push(p, size) ) [[likely]]
      return true;
    if ( !range ) range = __fib_lookup(p);
    if ( !range || range->owner != this ) return false;
    __fib_deferred *d;
    unsigned slot = 0;
    byte *base = p;
    u16 stride = 0;
    if ( range->direct ) {
      auto *direct = static_cast<__fib_direct *>(range);
      if ( p != direct->base || !micron::atom::load(&direct->live, micron::atomic_acquire) ) return false;
      d = &direct->deferred;
    } else {
      auto *r = run_at(range, p);
      if ( !r ) return false;
      int i = r->index(p);
      if ( i < 0 || !r->has(unsigned(i)) ) return false;
      slot = unsigned(i);
      d = &r->deferred;
      base = r->address;
      stride = r->stride;
    }
    micron::free_guard<> guard{ &overflow_lock };
    unsigned word = slot / 64;
    const auto bit = u64{ 1 } << (slot % 64);
    if ( d->ready[word] & bit ) return false;
    if ( !(d->ready[0] | d->ready[1]) ) {
      if ( overflow_tail )
        overflow_tail->next = d;
      else
        overflow_head = d;
      overflow_tail = d;
      d->base = base;
      d->stride = stride;
      d->next = nullptr;
    }
    d->ready[word] |= bit;
    if ( size == __remote_tombstone_size ) d->retire[word] |= bit;
    d->claimed.put(slot, size);
    // NOTE: overflow_lock serializes writers while readers only sample the count
    pending.store(pending.get(micron::memory_order_relaxed) + 1, micron::memory_order_release);
    return true;
  }

  void
  consume(__mpsc_free_payload m) noexcept
  {
    const bool retire = m.size == __remote_tombstone_size;
    if constexpr ( hot_enabled ) {
      if ( !retire ) {
        if ( __hot_pop(m.ptr) || __hint_pop(m.ptr) ) return;
        auto *range = __fib_lookup(m.ptr);
        if ( range && range->owner == this ) __pop_known(m.ptr, m.size, range);
        return;
      }
    }
    release(m.ptr, retire ? 0 : m.size, retire, true);
  }

  u32
  __remote_drain() noexcept
  {
    if constexpr ( !__default_multithread_safe ) return 0;
    return drain_remote<64>();
  }

private:
  // hold overflow_lock until the descriptor is off the list
  __mpsc_free_payload
  pop_overflow() noexcept
  {
    auto *d = overflow_head;
    const unsigned word = d->ready[0] ? 0 : 1;
    const unsigned bit = unsigned(micron::countr_zero(d->ready[word]));
    const u64 mask = u64{ 1 } << bit;
    const unsigned slot = word * 64 + bit;
    __mpsc_free_payload m
        = { d->base + usize(slot) * d->stride, (d->retire[word] & mask) ? __remote_tombstone_size : d->claimed.get(slot) };
    d->ready[word] &= ~mask;
    d->retire[word] &= ~mask;
    if ( !(d->ready[0] | d->ready[1]) ) {
      overflow_head = d->next;
      if ( !overflow_head ) overflow_tail = nullptr;
      d->next = nullptr;
    }
    return m;
  }

  void
  sync_remote() noexcept
  {
    if constexpr ( __default_multithread_safe ) {
      inbox.drain_snapshot([&](byte *p, usize size) { consume({ p, size }); });
      if ( pending.get(micron::memory_order_acquire) ) {
        // take a snapshot for handoff and before reusing a temporal address or resetting a window
        // new spills can wait for the next drain
        micron::free_guard<> guard{ &overflow_lock };
        while ( overflow_head ) consume(pop_overflow());
        pending.store(0, micron::memory_order_release);
      }
    }
  }

  template<u32 Budget>
  [[gnu::noinline]] u32
  drain_remote() noexcept
  {
    __fib_gate::owner access{ __gate };
    return drain_inbox<Budget>();
  }

  template<u32 Budget = 64>
  u32
  drain_inbox() noexcept
  {
    static_assert(Budget >= 2 && Budget <= 64);
    u32 count = 0;
    __mpsc_free_payload m;
    // leave room for overflow even when producers keep the ring full
    if ( pending.get(micron::memory_order_acquire) ) {
      __mpsc_free_payload saved[Budget / 2];
      {
        micron::free_guard<> guard{ &overflow_lock };
        while ( count < Budget / 2 && overflow_head ) {
          saved[count++] = pop_overflow();
        }
        pending.store(pending.get(micron::memory_order_relaxed) - count, micron::memory_order_release);
      }
      for ( unsigned i = 0; i < count; ++i ) {
        m = saved[i];
        consume(m);
      }
    }
    u32 limit = Budget;
    if constexpr ( Budget == 2 ) {
      // Service two entries once the backlog exceeds eight, even after a longer idle interval.
      if ( !count && !inbox.ready_at(8) ) limit = 1;
    }
    while ( count < limit && inbox.pop(m) ) {
      consume(m);
      ++count;
    }
    return count;
  }

  [[gnu::noinline]] void
  poll_inbox() noexcept
  {
    if constexpr ( __fib_pointer_inbox ) remote_delay = 0;
    const auto spilled = pending.get(micron::memory_order_relaxed);
    if ( spilled >= 8 ) {
      // share the lock across several spills when the backlog grows
      drain_remote<4>();
      remote_polls = 2;
    } else if ( inbox.maybe_nonempty() || spilled ) {
      if ( __fib_pointer_inbox && !spilled && inbox.ready_at(16) ) {
        remote_delay = static_cast<u8>(drain_remote<4>());
        remote_polls = 4;
      } else {
        drain_remote<2>();
        remote_polls = 1;
      }
    } else
      remote_polls = idle_poll_interval;
  }

public:
  [[gnu::always_inline]] void
  __posted_remote() noexcept
  {
    if constexpr ( __fib_pointer_inbox && hot_enabled ) {
      // a handoff and its replacement use two lookups, an allocation alone uses one
      if ( remote_delay ) {
        --remote_delay;
        ++remote_polls;
      }
    }
  }

  [[gnu::always_inline]] void
  __poll_remote() noexcept
  {
    if constexpr ( !hot_enabled )
      __maybe_drain();
    else if constexpr ( __default_multithread_safe ) {
      if ( !--remote_polls ) [[unlikely]]
        poll_inbox();
    }
  }

  void
  __maybe_drain() noexcept
  {
    if constexpr ( __default_multithread_safe )
      if ( inbox.maybe_nonempty() || pending.get(micron::memory_order_relaxed) ) [[unlikely]] {
        if constexpr ( __default_zero_on_free || __default_poison_on_free || __default_full_on_free ) {
          // a bounded drain can leave the last block unscrubbed when the queue spills
          __fib_gate::owner access{ __gate };
          sync_remote();
        } else
          __remote_drain();
      }
  }

#if defined(ABCMALLOC_DOCTOR_HELP)
  int
  __doctor_tier_kind(addr_t *p) const noexcept
  {
    auto *r = __fib_lookup(p);
    if ( !r || r->owner != this ) return 0;
    if ( r->direct ) return 2;
    auto *run = run_at(r, p);
    return run ? (run->cls ? 1 : 2) : 0;
  }

  bool
  __is_cached(byte *p) const noexcept
  {
    auto *r = __fib_lookup(p);
    if ( !r || r->owner != this ) return false;
    if ( r->direct ) return !static_cast<__fib_direct *>(r)->live;
    auto *run = run_at(r, p);
    return run && run->parked;
  }

  template<class C> bool __doctor_check_struct(C &ctx) noexcept;
#endif
  friend struct __fib_detail_builder;
  friend struct __fib_inspect_builder;
};
}      // namespace abc

#if defined(ABCMALLOC_DOCTOR_HELP)
#include "fib_doctor.hpp"
#endif
