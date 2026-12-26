// Distributed under the MIT License.
// See LICENSE for details.
#pragma once
#include "tapi.hpp"
#include "../../../version.hpp"

namespace abc
{
inline constexpr u32 abc_inspect_magic = 0x49424946u;      // fibi
inline constexpr u16 abc_inspect_version = 2;

struct abc_tier_desc {
  u32 off_count, class_size;
};

struct alignas(8) __fib_inspect_addr {
  const void *ptr;
};

static_assert(sizeof(__fib_inspect_addr) == 8);

struct alignas(8) abc_inspect_desc {
  u32 magic;
  u16 version, abi;
  u32 size, n_tiers, unit, window_bytes, guard_bytes, node_count;
  u32 pointer_bytes, pool_slots, region_size, window_size, direct_size, run_size, shape_node_size;
  u32 off_windows, off_large, off_region_base, off_region_size, off_owner, off_window_next, off_layout;
  u32 off_tree, off_first_unit, off_runs, off_tree_heads, off_tree_mask, off_node_states;
  u32 off_direct_next, off_direct_live, off_direct_capacity, off_run_node, off_class, off_used, off_live, off_capacity, off_address,
      off_stride, off_slots;
  u32 off_overflow_next, off_overflow_arena, live_slot_bytes, roots_size;
  abc_tier_desc tiers[5];
};

struct __fib_inspect_roots {
  __fib_inspect_addr arena_pool, arena_count, overflow, topology, region_table, layouts, va_base;
};

// NOTE: the inspector reads the native layout emitted by this compiler
__micron_diagnostic_push
__micron_diagnostic_ignored("-Winvalid-offsetof")
struct __fib_inspect_builder {
  static constexpr abc_inspect_desc
  make() noexcept
  {
    return { abc_inspect_magic,
             abc_inspect_version,
             MICRON_ABI,
             sizeof(abc_inspect_desc),
             5,
             __fib_unit,
             __fib_window_bytes,
             __fib_guard,
             __fib_topology.count,
             sizeof(void *),
             __max_arenas,
             sizeof(__fib_region),
             sizeof(__fib_window),
             sizeof(__fib_direct),
             sizeof(__fib_run),
             sizeof(__fib_node),
             __builtin_offsetof(__arena, windows),
             __builtin_offsetof(__arena, large),
             __builtin_offsetof(__fib_region, base),
             __builtin_offsetof(__fib_region, bytes),
             __builtin_offsetof(__fib_region, owner),
             __builtin_offsetof(__fib_window, next),
             __builtin_offsetof(__fib_window, layout),
             __builtin_offsetof(__fib_window, tree),
             __builtin_offsetof(__fib_window, start),
             __builtin_offsetof(__fib_window, runs),
             __builtin_offsetof(__fib_tree, heads),
             __builtin_offsetof(__fib_tree, mask),
             __builtin_offsetof(__fib_tree, state),
             __builtin_offsetof(__fib_direct, next),
             __builtin_offsetof(__fib_direct, live),
             __builtin_offsetof(__fib_direct, capacity),
             __builtin_offsetof(__fib_run, node),
             __builtin_offsetof(__fib_run, cls),
             __builtin_offsetof(__fib_run, used),
             __builtin_offsetof(__fib_run, live),
             __builtin_offsetof(__fib_run, capacity),
             __builtin_offsetof(__fib_run, address),
             __builtin_offsetof(__fib_run, stride),
             __builtin_offsetof(__fib_run, slots),
             __builtin_offsetof(__arena_node, next),
             __builtin_offsetof(__arena_node, arena),
             sizeof(__fib_run::live[0]),
             sizeof(__fib_inspect_roots),
             { { __builtin_offsetof(__fib_run, used), __class_precise },
               { __builtin_offsetof(__fib_run, used), __class_small },
               { __builtin_offsetof(__fib_run, used), __class_medium },
               { __builtin_offsetof(__fib_run, used), __class_large },
               { __builtin_offsetof(__fib_run, used), __class_huge } } };
  }
};

__micron_diagnostic_pop

namespace __ins
{
inline constexpr auto __self = __fib_inspect_builder::make();

constexpr bool
valid(const abc_inspect_desc &d) noexcept
{
  return d.magic == abc_inspect_magic && d.version == abc_inspect_version && d.abi == MICRON_ABI && d.size == sizeof(d)
         && d.live_slot_bytes == 1 && d.roots_size == sizeof(__fib_inspect_roots);
}

static_assert(valid(__self));
}      // namespace __ins

constexpr bool
abc_inspect_valid(const abc_inspect_desc *d) noexcept
{
  return d && __ins::valid(*d);
}

[[gnu::used, gnu::retain, gnu::section(".micron.fibmalloc")]] inline constinit const abc_inspect_desc __abc_inspect = __ins::__self;
// keep loader relocations in the roots so the geometry stays read only
[[gnu::used, gnu::retain, gnu::section(".micron.fibmalloc.roots")]] inline constinit const __fib_inspect_roots __fib_roots{
  { __arena_pool }, { &__arena_pool_next }, { &__overflow_head }, { &__fib_topology }, { __fib_regions }, { __fib_layouts }, { &__va_base }
};
}      // namespace abc

#if defined(MICRON_ABC_INSPECT_DETAILS)
#include "inspect_detail.hpp"
#endif
