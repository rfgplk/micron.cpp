// Distributed under the MIT License.
// See LICENSE for details.
#pragma once

#include "config.hpp"
#include "../../../bits.hpp"
#include "../../../memory/actions.hpp"
#if ABC_FIB_SIMD
#include "../../../memory/cmemory/memcpy.hpp"
#endif

namespace abc
{

inline constexpr usize __fib_unit = 4096;
inline constexpr usize __fib_window_bytes = __sheet_align;
inline constexpr usize __fib_units = (__fib_window_bytes - __fib_guard) / __fib_unit;
inline constexpr u16 __fib_nil = 0;
static_assert(__fib_window_bytes > __fib_guard && __fib_units <= 512);

struct __fib_node {
  u16 start, parent, child, sibling;
  u8 rank;
};

struct __fib_shape {
  u16 sizes[16]{ 1, 2 };
  u16 roots[16]{};
  __fib_node nodes[2 * __fib_units + 1]{};
  u16 count{}, root_count{};
  u8 max_rank{};

  consteval u16
  build(u16 start, u8 rank, u16 parent)
  {
    const u16 id = ++count;
    nodes[id] = { start, parent, 0, 0, rank };
    if ( rank != 0 ) {
      const auto left = build(start, rank - 1, id);
      const auto right = build(start + sizes[rank - 1], rank == 1 ? 0 : rank - 2, id);
      nodes[id].child = left;
      nodes[left].sibling = right;
      nodes[right].sibling = left;
    }
    return id;
  }

  consteval __fib_shape()
  {
    for ( u8 i = 2; i < 16; ++i ) sizes[i] = sizes[i - 1] + sizes[i - 2];
    u16 at = 0;
    for ( u8 i = 16; i--; ) {
      if ( sizes[i] > __fib_units - at ) continue;
      if ( !root_count ) max_rank = i;
      roots[root_count++] = build(at, i, 0);
      at += sizes[i];
    }
  }
};

inline constexpr __fib_shape __fib_topology{};
static_assert(__fib_topology.count == 2 * __fib_units - __fib_topology.root_count);
static_assert(__fib_topology.max_rank <= 12);
inline constexpr usize __fib_rank_count = __fib_topology.max_rank + 1;

// a full subtree of n pages has 2n minus 1 nodes
// preorder lets us skip the left subtree in one step
inline constexpr u16
__fib_right(u16 id, unsigned rank) noexcept
{
  return static_cast<u16>(id + 2 * __fib_topology.sizes[rank - 1]);
}

static_assert([] {
  for ( u16 id = 1; id <= __fib_topology.count; ++id ) {
    const auto &node = __fib_topology.nodes[id];
    if ( !node.rank ) continue;
    const auto right = __fib_right(id, node.rank);
    if ( node.child != id + 1 || __fib_topology.nodes[node.child].sibling != right || __fib_topology.nodes[right].sibling != node.child )
      return false;
  }
  return true;
}());

// use a prefix of the same tree for the smaller startup windows
struct __fib_layout {
  // fit the rank index into the unused root slots
  // NOTE: the inspector depends on the offsets and stride of this layout
  u16 roots[15]{}, mask{}, heads[16]{}, count{}, pages{};
  u8 max_rank{};

  consteval void
  cover(u16 id)
  {
    const auto node = __fib_topology.nodes[id];
    if ( node.start >= pages ) return;
    if ( node.start + __fib_topology.sizes[node.rank] <= pages ) {
      roots[count++] = id;
      heads[node.rank] = id;
      mask |= 1u << node.rank;
      if ( node.rank > max_rank ) max_rank = node.rank;
      return;
    }
    cover(node.child);
    cover(__fib_topology.nodes[node.child].sibling);
  }

  consteval __fib_layout(usize bytes)
  {
    const usize native_window = micron::min(__fib_window_bytes, micron::max(bytes, __system_pagesize * 2));
    pages = static_cast<u16>((native_window - __fib_guard) / __fib_unit);
    for ( unsigned i = 0; i < __fib_topology.root_count; ++i ) cover(__fib_topology.roots[i]);
  }
};

inline constexpr __fib_layout __fib_layouts[]{ 65536, 262144, 1048576, __fib_window_bytes };

// greedy splitting gives us at most one root per rank
// the initial free lists therefore need no links
static_assert([] {
  for ( const auto &layout : __fib_layouts ) {
    if ( micron::popcount(layout.mask) != layout.count ) return false;
    unsigned covered = 0;
    for ( unsigned i = 0; i < layout.count; ++i ) {
      const auto &root = __fib_topology.nodes[layout.roots[i]];
      if ( root.start != covered ) return false;
      covered += __fib_topology.sizes[root.rank];
    }
    if ( covered != layout.pages ) return false;
  }
  return true;
}());

// number of grants at each rank after splitting a single root
inline constexpr auto __fib_yields = [] {
  struct table {
    u16 entries[__fib_rank_count][__fib_rank_count]{};
  } result;
  for ( unsigned root = 0; root <= __fib_topology.max_rank; ++root ) {
    result.entries[root][root] = 1;
    for ( unsigned target = 0; target < root; ++target )
      result.entries[root][target] = result.entries[root - 1][target] + result.entries[root == 1 ? 0 : root - 2][target];
  }
  return result;
}();

struct __fib_tree {
  struct link {
    u16 next, prev;
  };

  link links[2 * __fib_units + 1]{};
  u16 heads[16]{};
  u16 mask{};

  enum : u8 { inactive, available, split, occupied };

  u8 state[2 * __fib_units + 1]{};
  usize *inventory{};

  __fib_tree() = default;
  __fib_tree(const __fib_tree &) = delete;
  __fib_tree &operator=(const __fib_tree &) = delete;
  __fib_tree(__fib_tree &&) = delete;
  __fib_tree &operator=(__fib_tree &&) = delete;

  void
  track(usize *bins) noexcept
  {
    if ( bins == inventory ) return;
    for ( unsigned bits = mask; bits; bits &= bits - 1 ) {
      const auto rank = micron::countr_zero(bits);
      usize count = 0;
      for ( auto id = heads[rank]; id; id = links[id].next ) ++count;
      if ( inventory ) inventory[rank] -= count;
      if ( bins ) bins[rank] += count;
    }
    inventory = bins;
  }

private:
  [[gnu::always_inline]] void
  insert(u16 id, unsigned rank) noexcept
  {
    const u16 next = heads[rank];
    links[id] = { next, 0 };
    if ( next ) links[next].prev = id;
    heads[rank] = id;
    mask |= 1u << rank;
    if ( inventory ) ++inventory[rank];
    state[id] = available;
  }

  [[gnu::always_inline]] void
  remove_head(unsigned rank, u16 next) noexcept
  {
    heads[rank] = next;
    if ( next )
      links[next].prev = 0;
    else
      mask &= static_cast<u16>(~(1u << rank));
    if ( inventory ) --inventory[rank];
  }

  [[gnu::always_inline]] void
  erase_buddy(u16 id) noexcept
  {
    const auto [next, prev] = links[id];
    const unsigned rank = __fib_topology.nodes[id].rank;
    if ( prev ) {
      links[prev].next = next;
      if ( next ) links[next].prev = prev;
      if ( inventory ) --inventory[rank];
    } else
      remove_head(rank, next);
    state[id] = inactive;
  }

public:
  // NOTE: the tree must already be zeroed
  // sse2 and neon copy the rank index in two loads
  void
  init(unsigned shape = 3) noexcept
  {
    const auto &layout = __fib_layouts[shape];
#if ABC_FIB_SIMD
    micron::memcpy(heads, layout.heads, sizeof(heads) / sizeof(*heads));
#else
    for ( unsigned i = 0; i < __fib_rank_count; ++i ) heads[i] = layout.heads[i];
#endif
    mask = layout.mask;
    for ( unsigned bits = mask; bits; bits &= bits - 1 ) {
      const auto rank = micron::countr_zero(bits);
      state[heads[rank]] = available;
      if ( inventory ) ++inventory[rank];
    }
  }

  [[gnu::always_inline, gnu::flatten]] u16
  take(u8 rank) noexcept
  {
    if ( rank > __fib_topology.max_rank ) [[unlikely]]
      return __fib_nil;
    const unsigned eligible = mask & (~0u << rank);
    if ( !eligible ) return __fib_nil;
    unsigned source = unsigned(micron::countr_zero(eligible));
    u16 id = heads[source];
    remove_head(source, links[id].next);

    while ( source != rank ) {
      state[id] = split;
      const u16 left = id + 1, right = __fib_right(id, source);
      const unsigned left_rank = source - 1;
      const unsigned right_rank = source == 1 ? 0 : source - 2;
      // take the smaller child first including the right leaf at rank one
      const bool go_right = right_rank >= rank;
      insert(go_right ? left : right, go_right ? left_rank : right_rank);
      id = go_right ? right : left;
      source = go_right ? right_rank : left_rank;
    }
    state[id] = occupied;
    return id;
  }

  [[gnu::always_inline, gnu::flatten]] void
  release(u16 id) noexcept
  {
    for ( ;; ) {
      const auto &node = __fib_topology.nodes[id];
      // leave the sentinel and siblings beyond the prefix inactive
      if ( state[node.sibling] != available ) {
        insert(id, node.rank);
        return;
      }
      erase_buddy(node.sibling);
      state[id] = inactive;
      id = node.parent;
    }
  }
};

inline constexpr auto __fib_ranks = [] {
  struct table {
    u8 entries[__fib_units + 1]{};
  } result;
  u8 rank = 0;
  for ( usize n = 1; n <= __fib_units; ++n ) {
    if ( n > __fib_topology.sizes[rank] ) ++rank;
    result.entries[n] = rank;
  }
  return result;
}();

}      // namespace abc
