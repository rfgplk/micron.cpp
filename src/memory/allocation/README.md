# Allocation

## Choosing a native allocator

`<micron/cmalloc.hpp>` selects one implementation for the `abc` API, the weak C allocation functions,
global C++ allocation and Micron containers. Native builds use [fibmalloc](fibmalloc/) by default.

| Compiler flag | Duck option | Implementation |
| --- | --- | --- |
| None | None | fibmalloc |
| `-DMICRON_MALLOC_IMPL_FIB` | `--def MICRON_MALLOC_IMPL_FIB` | fibmalloc |
| `-DMICRON_MALLOC_IMPL_LEGACY` | `--def MICRON_MALLOC_IMPL_LEGACY` | [abcmalloc](abcmalloc/) |

Defining both selectors is a compile error. Rebuild all translation units and shared libraries with
the same selection and configuration. Each allocator owns its own pointers and metadata.
WebAssembly keeps wasmalloc. Heap-owning sanitizers and `ABCMALLOC_DISABLE` retain control of the
C and global C++ allocation functions. `MICRON_ABCMALLOC_DISABLE_STD` still suppresses the bundled
native headers for external providers.

Fibmalloc uses Fibonacci page runs and per-worker caches. A cross-thread release can remain visible
until the owner processes its queue. Its ELF inspection descriptor is `.micron.fibmalloc` (FIBI v2).
Select the legacy allocator for tools that require `.micron.abcmalloc` (ABCI v1).

For allocation tracing, keep the executable's symbols and build every translation unit with
`--def MICRON_MEMTRACE`. This preserves calls to native allocator entry points, including
the worker path used by `abc::fetch<T>()`, and emits a `.micron.memtrace` marker.

Use `--def ABCMALLOC_DOCTOR_HELP --fp` with Duck to enable the allocation ledger, heap sweeps
and fault diagnostics. Run `python3 scripts/check_allocator_doctor.py` from the checkout root to
exercise the default allocator's diagnostics, or add `--clang` for the Clang build.

The [import script](../../../scripts/sync_fibmalloc.py) pins the upstream revision. Run
`python3 scripts/sync_fibmalloc.py --check` with a sibling fibmalloc checkout to verify the headers.
Use `--upstream <path>` for another checkout and `--write` to refresh the snapshot. The import
rewrites Micron includes to relative paths and leaves out the standalone umbrella.
It reapplies the FreeBSD changes from merge `b8756e92` before checking or writing the
headers. Keep that merge and its second parent available in the local Git history.

## Allocator types

Include `<micron/allocator.hpp>` for the allocator family, `allocator_traits`, and arena resources. Allocators expose byte chunks;
container boundaries perform checked element-to-byte arithmetic. `allocator_traits<A>` normalizes the canonical
`allocate`/`resize`/`deallocate` surface and the legacy `create`/`grow`/`destroy` surface. An allocator that reports more usable bytes than
requested must expose `allocation_extent(bytes, alignment)`: it reapplies the allocator's monotonic, idempotent sizing rule without
allocating. Owned resources use that rule to recover the exact byte chunk from element capacity without storing another word in every
container.

The ordinary heap allocators (`allocator_serial`, `allocator_small`, `allocator_constrained`, and `allocator_exact`) use the selected allocator's native block alignment directly through 32 bytes in a normal build. Larger alignments carry one pointer-sized recovery prefix. `MICRON_ALLOCATOR_CHECKS` adds adapter postcondition checks for trusted built-ins; custom allocators are checked without the macro.

## Explicit arenas

A local arena can own upstream blocks:

```cpp
micron::arena_resource<micron::allocator_exact<>> scratch{64 * 1024};
auto checkpoint = scratch.mark();
auto bytes = scratch.allocate<64>(4096);
// construct and use objects in bytes.ptr
scratch.rewind(checkpoint); // object lifetime is the caller's responsibility
scratch.release();
```

A caller-owned span is strict by default and is never freed:

```cpp
alignas(64) byte storage[4096];
micron::arena_resource<> local{{storage, sizeof(storage)}};
auto memory = local.allocate<32>(128);
// exhaustion throws; release() only rewinds storage
```

Pass `arena_overflow::upstream` to let an external-span arena add owned blocks. `reset()` retains every block; `release()` frees owned blocks and rewinds the external span. Resetting or rewinding while live objects refer to discarded storage is caller-owned undefined behavior.

Containers require a resource with static storage duration because their allocator parameter is a type:

```cpp
inline micron::arena_resource<> application_arena{256 * 1024};
using application_allocator = micron::arena_allocator<application_arena>;

micron::vector<u64, application_allocator> values;
```

`arena_sync::thread_confined` is the lock-free default. Use `arena_sync::shared` when several threads allocate from one resource; it serializes bumps with a TTAS lock. `allocator_monotonic` remains a separate, static tagged allocator.

## Explicit mapping and heap modes

- `fixed_map_allocator::create_at(address, bytes)` uses anonymous read/write `MAP_FIXED_NOREPLACE`. The address must be page aligned. It fails if the range is occupied and never substitutes another address or replaces an existing mapping.
- `allocator_immutable::create` creates a dedicated writable mapping. `allocator_immutable::seal(block)` makes only that mapping read-only; destroy it with the same allocator.
- `allocator_temporal::launder` may return an address that aliases an earlier temporal result. It intentionally has no `create` method and cannot be selected as a container allocator.
- `allocator_retiring` tombstones storage on destruction. `allocator_persistent` is available only when the whole translation unit is built with `MICRON_ABC_PERSISTENT`.
- `abc::freeze_sheet(pointer)` preserves the old sheet-wide freeze operation. With fibmalloc the entire window or dedicated mapping becomes read-only. A window can contain several size classes. Quiesce users of all grants in a region before calling `abc::relinquish`, which invalidates the entire region. The compatibility name `abc::freeze` has the same hazard.
- `abc::mark_at` and `abc::unmark_at` register and unregister caller-owned ranges for provenance queries. They never map, free, or unmap the range. Duplicate and overlapping registrations are rejected.

Dedicated fixed, guarded, huge, secure, and immutable mappings participate in external provenance. `abc::within` accepts an interior address; `abc::is_present` and `abc::query_size` require the registered base.

`MICRON_ALLOCATOR_STATS` enables `allocator_stats_snapshot` counters on explicit arenas and instrumented allocator types. `MICRON_ABC_STATS` independently enables the selected allocator's process-wide `abc::stats()` counters. Both are compiled out by default; inspect the `enabled` field before treating an all-zero snapshot as a clean run.
