// Distributed under the MIT License.
// See LICENSE for details.
#pragma once

#if defined(MICRON_ABC_INSPECT_DETAILS)
#include "inspect.hpp"

#include "doctor.hpp"
#include "external.hpp"

#define MICRON_ABC_INSPECT_LIFETIMES 1

namespace abc
{
namespace inspection
{
inline constexpr u32 detail_magic = 0x44424946u;      // fibd
inline constexpr u16 detail_version = 1;
inline constexpr u64 free_lists = 1, redzones = 2, ledger = 4, history = 8, pending = 16, quiescence = 32, frozen_sheets = 64;

// NOTE: append fields to preserve offsets and gate optional groups by feature
struct alignas(8) detail_descriptor {
  u32 magic = detail_magic;
  u16 version = detail_version, size = sizeof(detail_descriptor);
  u64 features = free_lists | frozen_sheets;
  u32 pointer_bytes, roots_size, arena_size, arena_busy, arena_requested, overflow_owner;
  u32 region_frozen, region_outside, window_prev, window_live, window_trim, run_tier, run_dead, run_vacant, run_parked;
  u32 tree_links, link_size, link_next, link_prev, rank_count, layout_size, layout_pages;
  u32 redzone_size, redzone_byte, run_requested;
  u32 remote_cells, remote_capacity, remote_cell_size, remote_seq, remote_payload, remote_payload_ptr, remote_payload_size;
  u32 remote_head, remote_tail, remote_tail_bytes, remote_pending, remote_busy, remote_overflow;
  u32 deferred_next, deferred_base, deferred_stride, deferred_ready, deferred_retire, deferred_claimed, claimed_bytes;
  u32 external_next, external_high_water, external_ranges, range_size, range_base, range_length, range_provenance;
  u32 doctor_busy, doctor_slots, doctor_cap, doctor_mask, doctor_occupied, doctor_live, doctor_freed, doctor_events, doctor_event_total;
  u32 doctor_corruption, doctor_remote, doctor_record_losses, doctor_event_losses, doctor_canary, doctor_canary_byte, bt_depth,
      event_capacity;
  u32 record_size, record_key, record_requested, record_granted, record_owner, record_state, record_flags, record_alloc_op, record_free_op;
  u32 record_alloc_tid, record_free_tid, record_alloc_bt, record_free_bt, record_shadow, record_free_len;
  u32 event_size, event_op, event_key, event_length, event_tid, event_kind, event_bt;
};

struct detail_roots {
  __fib_inspect_addr owners, external_pages, external_lock, stats, doctor;
};
}      // namespace inspection

__micron_diagnostic_push
__micron_diagnostic_ignored("-Winvalid-offsetof")
struct __fib_detail_builder {
  static constexpr inspection::detail_descriptor
  make() noexcept
  {
    inspection::detail_descriptor d{};
    d.pointer_bytes = sizeof(void *);
    d.roots_size = sizeof(inspection::detail_roots);
    d.arena_size = sizeof(__arena);
    d.overflow_owner = __builtin_offsetof(__arena_node, owner);
    d.region_frozen = __builtin_offsetof(__fib_region, frozen);
    d.region_outside = __builtin_offsetof(__fib_region, outside);
    d.window_prev = __builtin_offsetof(__fib_window, prev);
    d.window_live = __builtin_offsetof(__fib_window, live_objects);
    d.window_trim = __builtin_offsetof(__fib_window, trim);
    d.run_tier = __builtin_offsetof(__fib_run, tier);
    d.run_dead = __builtin_offsetof(__fib_run, dead);
    d.run_vacant = __builtin_offsetof(__fib_run, vacant_bits);
    d.run_parked = __builtin_offsetof(__fib_run, parked);
    d.tree_links = __builtin_offsetof(__fib_tree, links);
    d.link_size = sizeof(__fib_tree::link);
    d.link_next = __builtin_offsetof(__fib_tree::link, next);
    d.link_prev = __builtin_offsetof(__fib_tree::link, prev);
    d.rank_count = __fib_rank_count;
    d.layout_size = sizeof(__fib_layout);
    d.layout_pages = __builtin_offsetof(__fib_layout, pages);
    if constexpr ( __default_redzone ) {
      d.features |= inspection::redzones;
      d.redzone_size = __fib_rz;
      d.redzone_byte = __default_redzone_byte;
      d.run_requested = __builtin_offsetof(__fib_run, lengths);
    }
    if constexpr ( __default_multithread_safe ) {
      using queue = decltype(__arena::inbox);
      using cell = queue::__cell;
      d.features |= inspection::pending | inspection::quiescence;
      d.arena_busy = __builtin_offsetof(__arena, __gate.active);
      d.arena_requested = __builtin_offsetof(__arena, __gate.requested);
      d.remote_cells = __builtin_offsetof(__arena, inbox.__cells);
      d.remote_capacity = queue::capacity();
      d.remote_cell_size = sizeof(cell);
      d.remote_seq = __builtin_offsetof(cell, seq);
      d.remote_payload = __builtin_offsetof(cell, payload);
      d.remote_payload_ptr = __builtin_offsetof(__mpsc_free_payload, ptr);
      d.remote_payload_size = __builtin_offsetof(__mpsc_free_payload, size);
      d.remote_head = __builtin_offsetof(__arena, inbox.__head);
      d.remote_tail = __builtin_offsetof(__arena, inbox.__tail);
      d.remote_tail_bytes = sizeof(queue::__tail);
      d.remote_pending = __builtin_offsetof(__arena, pending);
      d.remote_busy = __builtin_offsetof(__arena, overflow_lock);
      d.remote_overflow = __builtin_offsetof(__arena, overflow_head);
      d.deferred_next = __builtin_offsetof(__fib_deferred, next);
      d.deferred_base = __builtin_offsetof(__fib_deferred, base);
      d.deferred_stride = __builtin_offsetof(__fib_deferred, stride);
      d.deferred_ready = __builtin_offsetof(__fib_deferred, ready);
      d.deferred_retire = __builtin_offsetof(__fib_deferred, retire);
      d.deferred_claimed = __builtin_offsetof(__fib_deferred, claimed);
      d.claimed_bytes = sizeof(__fib_deferred::claimed) > 1 ? sizeof(usize) : 0;
    }
    d.external_next = __builtin_offsetof(__external_page, next);
    d.external_high_water = __builtin_offsetof(__external_page, high_water);
    d.external_ranges = __builtin_offsetof(__external_page, ranges);
    d.range_size = sizeof(__external_range);
    d.range_base = __builtin_offsetof(__external_range, base);
    d.range_length = __builtin_offsetof(__external_range, len);
    d.range_provenance = __builtin_offsetof(__external_range, provenance);
#if defined(ABCMALLOC_DOCTOR_HELP)
    d.features |= inspection::ledger;
    d.doctor_busy = __builtin_offsetof(doctor::__doctor_state, lock);
    d.doctor_slots = __builtin_offsetof(doctor::__doctor_state, slots);
    d.doctor_cap = __builtin_offsetof(doctor::__doctor_state, cap);
    d.doctor_mask = __builtin_offsetof(doctor::__doctor_state, mask);
    d.doctor_occupied = __builtin_offsetof(doctor::__doctor_state, occupied);
    d.doctor_live = __builtin_offsetof(doctor::__doctor_state, n_live);
    d.doctor_freed = __builtin_offsetof(doctor::__doctor_state, n_freed);
    d.doctor_events = __builtin_offsetof(doctor::__doctor_state, ev);
    d.doctor_event_total = __builtin_offsetof(doctor::__doctor_state, ev_total);
    d.doctor_corruption = __builtin_offsetof(doctor::__doctor_state, corruption_events);
    d.doctor_remote = __builtin_offsetof(doctor::__doctor_state, remote_free_events);
    d.record_key = __builtin_offsetof(doctor::__rec, key);
    d.record_requested = __builtin_offsetof(doctor::__rec, req_size);
    d.record_granted = __builtin_offsetof(doctor::__rec, blk_size);
    d.record_owner = __builtin_offsetof(doctor::__rec, owner);
    d.record_state = __builtin_offsetof(doctor::__rec, state);
    d.record_flags = __builtin_offsetof(doctor::__rec, flags);
    d.record_alloc_op = __builtin_offsetof(doctor::__rec, alloc_op);
    d.record_free_op = __builtin_offsetof(doctor::__rec, free_op);
    d.record_alloc_tid = __builtin_offsetof(doctor::__rec, alloc_tid);
    d.record_free_tid = __builtin_offsetof(doctor::__rec, free_tid);
    d.record_alloc_bt = __builtin_offsetof(doctor::__rec, alloc_bt);
    d.record_shadow = __builtin_offsetof(doctor::__rec, hdr_shadow);
    d.record_free_len = __builtin_offsetof(doctor::__rec, free_len);
    d.event_op = __builtin_offsetof(doctor::__event, op);
    d.event_key = __builtin_offsetof(doctor::__event, key);
    d.event_length = __builtin_offsetof(doctor::__event, size);
    d.event_tid = __builtin_offsetof(doctor::__event, tid);
    d.event_kind = __builtin_offsetof(doctor::__event, kind);
    d.record_size = sizeof(doctor::__rec);
    d.event_size = sizeof(doctor::__event);
    d.bt_depth = doctor::__doctor_bt_depth;
    d.event_capacity = doctor::__doctor_event_ring_cap;
    d.doctor_canary = __default_doctor_canary;
    d.doctor_canary_byte = __default_doctor_canary_byte;
#if defined(MICRON_ABC_INSPECT_HISTORY)
    d.features |= inspection::history;
    d.doctor_record_losses = __builtin_offsetof(doctor::__doctor_state, record_losses);
    d.doctor_event_losses = __builtin_offsetof(doctor::__doctor_state, event_losses);
    d.record_free_bt = __builtin_offsetof(doctor::__rec, free_bt);
    d.event_bt = __builtin_offsetof(doctor::__event, bt);
#endif
#endif
    return d;
  }
};

__micron_diagnostic_pop

    [[gnu::used, gnu::retain, gnu::section(".micron.fibmalloc.details")]] inline constinit const inspection::detail_descriptor __fib_details
    = __fib_detail_builder::make();
[[gnu::used, gnu::retain,
  gnu::section(".micron.fibmalloc.details.roots")]] inline constinit const inspection::detail_roots __fib_detail_roots{
  { __arena_owner },
  { &__external_pages },
  { &__external_lock },
  { __default_collect_stats ? &__stats : nullptr },
#if defined(ABCMALLOC_DOCTOR_HELP)
  { &doctor::__dr }
#else
  { nullptr }
#endif
};
}      // namespace abc
#endif
