// Distributed under the MIT License.
// See LICENSE for details.
#pragma once

#if defined(ABCMALLOC_DOCTOR_HELP)
#include "arena.hpp"

namespace abc
{
extern thread_local __arena *__tls_arena;

// NOTE: doctor disables magazines so every slot must be live, retired or vacant
inline bool
__doctor_run_valid(const __fib_window &w, const __fib_run &r, u16 id, unsigned &live) noexcept
{
  const auto node = __fib_topology.nodes[id];
  const usize bytes = usize(__fib_topology.sizes[node.rank]) * __fib_unit;
  if ( r.window != &w || r.node != id || r.rank != node.rank || r.cls >= __fib_classes || r.tier >= 5
       || r.address != w.base + usize(node.start) * __fib_unit + (r.cls ? __fib_head : 0) )
    return false;
  if ( !r.cls ) {
    live = r.live[0];
    return r.slots == 1 && !r.stride && r.capacity == bytes - __fib_diagnostic && live <= 1 && !(live && r.parked);
  }
  const usize stride = ((usize(r.cls) * 32 + __fib_head + __fib_rz + 31) / 32) * 32;
  if ( r.stride != stride || r.capacity != usize(r.cls) * 32 || r.multiplier != __fib_slot_multiplier(r.stride)
       || r.slots != micron::min(usize{ 128 }, bytes / stride) || !r.slots )
    return false;
  unsigned retired = 0;
  for ( unsigned word = 0; word < 2; ++word ) {
    u64 bits = 0;
    for ( unsigned i = word * 64; i < r.slots && i < (word + 1) * 64; ++i ) {
      if ( r.live[i] > 1 ) return false;
      if ( !r.live[i] ) continue;
      const auto length = r.lengths.get(i, r.capacity);
      if ( !length || length > r.capacity ) return false;
      bits |= u64{ 1 } << (i % 64);
    }
    const auto dead = r.dead[word], vacant = r.vacant_bits[word];
    if ( (dead & vacant) || (bits & (dead | vacant)) || (bits | dead | vacant) != r.allowed(word) ) return false;
    live += micron::popcount(bits);
    retired += micron::popcount(dead);
  }
  return retired == r.retired && r.listed == (!w.frozen && live + retired < r.slots);
}

// walk the immutable layout and check each occupied leaf against the page index
template<class C>
bool
__arena::__doctor_check_struct(C &ctx) noexcept
{
  if ( this != __tls_arena ) return false;
  ++ctx.arenas;
  bool rebuild = false;
  usize bins[__fib_rank_count]{}, members[__fib_rank_count]{}, visited = 0, mapped = 0, unused = 0;
  __fib_direct *prior = nullptr;
  for ( auto *d = large; d; prior = d, d = d->next ) {
    ++ctx.sheets;
    if ( d->prev != prior || d->owner != this || !d->direct || __fib_lookup(d->base) != d || d->bytes < __fib_unit || d->bytes % __fib_unit
         || d->capacity != d->bytes - __fib_diagnostic || mapped > mapped_bytes || d->bytes > mapped_bytes - mapped ) {
      ctx.note("fib dedicated mapping geometry or owner mismatch", d);
      return false;
    }
    mapped += d->bytes;
    ctx.blocks += d->live;
  }
  __fib_window *prev = nullptr;
  for ( auto *w = windows; w; prev = w, w = w->next ) {
    ++ctx.sheets;
    if ( ++visited > window_count || w->prev != prev || w->layout >= 4 || w->owner != this || w->direct || __fib_lookup(w->base) != w
         || w->bytes != usize(__fib_layouts[w->layout].pages) * __fib_unit ) {
      ctx.note("fib window geometry or owner mismatch", w);
      return false;
    }
    mapped += w->bytes;
    const auto &layout = __fib_layouts[w->layout];
    auto &tree = w->tree;
    bool seen[2 * __fib_units + 1]{};
    unsigned runs = 0, pages = 0, objects = 0, mask = 0;
    for ( unsigned i = 0; i < layout.count; ++i ) {
      u16 id = layout.roots[i];
      const unsigned end = id + 2 * __fib_topology.sizes[__fib_topology.nodes[id].rank] - 1;
      while ( id < end ) {
        seen[id] = true;
        const auto node = __fib_topology.nodes[id];
        const unsigned units = __fib_topology.sizes[node.rank];
        if ( tree.state[id] == __fib_tree::split && node.rank ) {
          ++id;
          continue;
        }
        const bool occupied = tree.state[id] == __fib_tree::occupied;
        if ( !occupied && tree.state[id] != __fib_tree::available ) {
          ctx.note("fib invalid tree partition", w);
          return false;
        }
        for ( unsigned j = node.start; j < node.start + units; ++j ) {
          if ( w->start[j] != (occupied ? node.start + 1 : 0) || w->runs[j].node != (occupied && j == node.start ? id : 0) ) {
            ctx.note("fib page index disagrees with tree", w);
            return false;
          }
        }
        if ( occupied ) {
          auto &r = w->runs[node.start];
          unsigned live = 0;
          if ( !__doctor_run_valid(*w, r, id, live) ) {
            ctx.note("fib run geometry or slot partition is inconsistent", &r);
            return false;
          }
          if ( live != r.used ) {
            ctx.note("fib run live count mismatch", &r);
            rebuild = true;
          }
          ctx.blocks += live;
          objects += live;
          ++runs;
          pages += units;
        } else {
          if ( !w->frozen ) unused += units;
          mask |= 1u << node.rank;
          if ( !w->frozen ) ++bins[node.rank];
        }
        id = static_cast<u16>(id + 2 * units - 1);
      }
    }
    if ( runs != w->runs_in_use || pages != w->pages_in_use || (w->trim && objects != w->live_objects) ) {
      ctx.note("fib window totals disagree with tree", w);
      return false;
    }
    for ( unsigned id = 0; id <= __fib_topology.count; ++id )
      if ( !seen[id] && tree.state[id] != __fib_tree::inactive ) {
        ctx.note("fib active node outside partition", w);
        return false;
      }
    bool bad = tree.mask != mask || tree.inventory != (w->frozen ? nullptr : inventory);
    for ( unsigned rank = 0; rank < __fib_rank_count; ++rank ) {
      if ( !w->frozen && (mask & (1u << rank)) ) ++members[rank];
      u16 back = 0;
      for ( u16 id = tree.heads[rank]; id; id = tree.links[id].next ) {
        if ( id > __fib_topology.count || !seen[id] || tree.state[id] != __fib_tree::available || __fib_topology.nodes[id].rank != rank
             || tree.links[id].prev != back ) {
          bad = true;
          break;
        }
        ++ctx.freelist_nodes;
        seen[id] = false;
        back = id;
      }
    }
    for ( unsigned id = 1; id <= __fib_topology.count; ++id )
      if ( seen[id] && tree.state[id] == __fib_tree::available ) bad = true;
    if ( bad ) {
      ctx.note("fib rank free list is inconsistent", w);
      rebuild = true;
    }
  }
  if ( visited != window_count || mapped != mapped_bytes || unused != free_pages ) {
    ctx.note("fib mapped bytes, free pages or window count mismatch", this);
    return false;
  }
  for ( unsigned rank = 0; rank < __fib_rank_count; ++rank ) {
    // WARNING: confirm membership in the window chain before following a rank pointer
    auto *entry = ranks[rank];
    prev = nullptr;
    while ( entry && members[rank] ) {
      auto *known = windows;
      while ( known && known != entry ) known = known->next;
      if ( !known || known->frozen || !(known->tree.mask & (1u << rank)) || known->prev_rank[rank] != prev ) break;
      prev = known;
      entry = known->next_rank[rank];
      --members[rank];
    }
    if ( entry || members[rank] || bins[rank] != inventory[rank] || bool(bins[rank]) != bool(rank_mask & (1u << rank)) ) {
      ctx.note("fib free rank inventory mismatch", this);
      rebuild = true;
    }
  }
  if ( rebuild && ctx.repair ) {
    // WARNING: rebuild from verified partitions without following the old rank links
    rank_mask = 0;
    for ( unsigned rank = 0; rank < __fib_rank_count; ++rank ) {
      ranks[rank] = nullptr;
      inventory[rank] = bins[rank];
    }
    for ( auto *w = windows; w; w = w->next ) {
      auto &tree = w->tree;
      tree.inventory = w->frozen ? nullptr : inventory;
      tree.mask = 0;
      for ( unsigned rank = 0; rank < __fib_rank_count; ++rank ) {
        tree.heads[rank] = 0;
        w->next_rank[rank] = w->prev_rank[rank] = nullptr;
      }
      for ( u16 id = 1; id <= __fib_topology.count; ++id ) {
        const auto node = __fib_topology.nodes[id];
        if ( tree.state[id] == __fib_tree::available ) {
          auto &head = tree.heads[node.rank];
          tree.links[id] = { head, 0 };
          if ( head ) tree.links[head].prev = id;
          head = id;
          tree.mask |= 1u << node.rank;
        } else if ( tree.state[id] == __fib_tree::occupied ) {
          auto &r = w->runs[node.start];
          unsigned live = 0;
          for ( unsigned slot = 0; slot < r.slots; ++slot ) live += r.has(slot);
          r.used = static_cast<u16>(live);
        }
      }
      if ( !w->frozen ) sync_ranks(*w, 0, tree.mask);
    }
    ctx.did_repair("fib rebuilt free ranks and run counts from verified partitions", this);
  }
  return true;
}
}      // namespace abc
#endif
