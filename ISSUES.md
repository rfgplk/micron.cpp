# Known Issues

## Hashing

- **An SSE2 build and an AVX2 build do not produce the same hash values.** `default_hash_128`/`_64` are
  `zzz128`/`zzz` where zzz exists and fall back to `murmur128`/`rapidhash` below AVX2. Fine for
  in-memory containers; **not** for anything persisted or sent over a wire. `-DMICRON_NO_ZZZ_HASH`
  forces the ISA-free defaults everywhere so the values agree across tiers.
- `hashes::xxhash64` accepts unaligned `src` (fixed 2026-08-04). It used to throw `library_error`;
  it now goes through the `__load32`/`__load64` memcpy punning helpers in `hash/__load.hpp` like the
  other kernels. Byte-identical output — the `tests/hash/hash_vectors` known-answer vectors are the gate.

## Containers

- **`immutable_map::erase` can lose unrelated keys after a rotation.** On
  `96fc126`, the following snapshot reports size 3 but visits only keys 1 and
  3. The source still contains all four keys. The equality result computed
  before `__move_red_right` can refer to a different node after rotation.
  The expected keys in the result are 1, 2 and 4.

  ```cpp
  micron::immutable_map<u64, u64> source;
  for ( auto k : { 3, 2, 4, 1 } ) source = source.insert(k, k);
  auto result = source.erase(3);
  ```

  **convector -- locks, then leaks the handle out** in `T &operator[]`, `at`, `front`, `back`, both
  `slice<T> operator[]` forms and `into_bytes()`. `at_n(iterator)`

- **`convector`'s `fast_mutex` shares a cache line with the metadata it guards**
- **`ivector::insert()` cannot insert at the end.**
- **`clear()` is O(n) even for a trivially destructible element type, by design.**
- **a zero-length `micron::vector` is formal UB**

## Known-failing tests

[`tests/rigor/FAILING.md`](tests/rigor/FAILING.md) records historical results. Run an
individual suite on the current checkout before relying on an old verdict.

## Building / optimizations
- micron and libstdc++/glibc **can** coexist in one TU, but it isn't recommended. You may hit conflict issues, although most have been pruned
- `src/__special/compare` hosted build uses libstdc++'s real `<compare>` rather than declaring the comparison categories itself. `<compare>` is not a leaf; libstdc++'s `<bits/stl_iterator.h>` uses it for `three_way_comparable_with`; freestanding self-hosts
- under `-Ofast`/`-ffast-math` + LTO, `micron::numeric_limits<F>::max()` / `-max()` / `infinity()` can constant-fold to 0/-0 when used as a sentinel
- `[[gnu::flatten]]` transitively inlines all fns and blows up LTO compile time
- **ASan still cannot see container out-of-bounds**, only double-free/UAF
  `allocator_types/serial_allocator.hpp:32` rounds every request through
  `to_granularity<page_size>` (`policies.hpp:27`), containers issue `malloc(4096)` and an overflow past the logical end never reaches a redzone. Needs either a
  sanitizer-time granularity of 1 or `__asan_poison_memory_region`
- **`duck` rejects a multi-token flag string passed as one argv entry**
- certain heavy abc tests need `vm.overcommit_memory=0|1` otherwise they'll fail at RUNTIME with `critical_error` (mmap refused)

## Bugs / Limitations you should know
- **`micron::print` does not special-case wide strings.**
- **`external/bbench` can only be built against the working tree with `-i .`.**
- **`io::printk` cannot print a pointer-to-volatile.**
- **`micron::hashes::z64` and `zz64` are weak. Neither is a default.**
- **`hopscotch_map::begin()`/`end()` iterate the raw slot array**
- **`micron::list` / `micron::doublelist` `begin()`/`end()` are not an iteration pair.**
- **`micron::function`'s move ctor / move-assign / `swap` are unconditionally `noexcept`**
- **`micron::function<void(Args...)>` rejects a target that returns non-`void`.**
- **`micron::lazy` rejects lvalues, and `__impl::__thunk` is not assignable.**
- **`src/closures.hpp` closes `namespace micron` at line 22**
- **`micron::function::target<G>()` tags types by the address of a function-local `static const int`**
- `src/regex/regex.hpp`: large bounded intervals (`a{50,99}`) overflow, falsly triggers no match
- `src/regex/regex.hpp`: `cmatch<>` local scratch is O(maxi*maxslots) (~27KB stack for nested-group patterns); _very_ heavy comptime for large patterns
- base move-assign does NOT free the destination's old buffer: `src/memory/allocation/core_resource.hpp` (`operator=(&&)`) delegate without `free()`; `resource_types/mutable_resource.hpp` copy-assign likewise. Microns containers free themselves by design, but be careful
- `micron::alloc<T>(bytes)` returns RAW memory; doesn't perform default init
- **`MICRON_ABCMALLOC_STD` is ON by default**
  **`from_chars` is strict and consumes the whole range, no leading or trailing whitespace**
- **there are now two `%g` semantics in the (d2g_buffered) and (to_general), they don't yield the same results**
- width-32 abcmalloc: the buddy needs a sheet strictly exceeding `2 * n` to serve `n`, so a request
  at `__alloc_limit` (64 MB) carves 128 MB + 256 KB from a 1 GB VA reservation, roughly 7 such
  sheets before `__va_carve` falls through to a plain `sys_allocator` mmap. Over `__alloc_limit` is
  a hard `abort_state()` (`sys_exit(11)`).
- freestanding: a `thread_local`'s destructor drops silently once a thread holds more than
  `MICRON_TDTOR_CAP` (default 128) of them. The Itanium ABI gives the construction site no way to
  react to a failed `__cxa_thread_atexit`, so the registration is counted in
  `micron::__tdtor_dropped` and otherwise lost. Raise the cap if you need more; it costs
  `cap * 2 * sizeof(void*)` of `.tbss` per thread.

## Concurrency / locking

  - **try_lock() can answer false for the few instructions between the
  lock going free and the release letting go of the node** (measured 41 and 112 refusals in 10000
  rounds, 0 in three other runs)
- **Exceeding `MICRON_MCS_DEPTH` is loud through `lock()` and a silent unbounded livelock through
  every `try_lock`-based path.**
- **`mcs_lock` detects re-entrancy and raises; `clh_lock` cannot and self-deadlocks.** `try_lock()`
- **`shared_mutex` has no shared→exclusive upgrade, and attempting one blocks the whole lock**
- **`recursive_lock::unlock()` from a non-owner is a silent no-op.**
- **`~mcs_lock()` clears only the destroying thread's slot entry**
- `mutex/rcu.hpp` is entirely `#if 0` (`WARNING: DO NOT USE, NON FUNCTIONAL + BROKEN`);
- **The FIFO locks convoy under preemption, and `mcs_lock` worst of the three.**
- gcc emits a `-Warray-bounds` false positive for `lock_guard<M>::~lock_guard`'s member-function-pointer call when `M` is a one-byte lock with an empty `[[no_unique_address]]` member

## Platform / Arch gaps
- **A no-FP target cannot instantiate `math/`'s floating-point subsystems**
- Without hardware FMA, `src/simd/fma.hpp` uses separate multiply and add operations. The two roundings can affect the final bit.
- `src/math/simd/trig.hpp` + `src/math/quaternions/batched.hpp`: NEON f32 on ARM, but f64 only on amd64/arm64; arm32 double-precision trig/quaternion falls back to scalar

## barebones

- **The libc arm of `__internal.hpp` cannot be built.**
- **OOM policy under (K) is `exc<critical_error>` -> write-then-`BUG()`.**
- **`free_list.hpp:477-487` rejects `alignment > base_align`, and `__setup` halves `base_align`** on
  a region too small to place an aligned base.
- **`src/memory/allocation/bbmalloc/` IS GENERATED. Do not edit it.**
- **`port::page_protect` and `page_reserve/commit/decommit` are no-ops on (K).**
- **`port::thread_alive` is always `true` on (K).**
- **`exc<>` under (K) ends in `BUG()`.**
- **`MICRON_BB_PORT_GROW` and `MICRON_BB_MAX_REGIONS` are not set on bare metal.**
- **A METAL IMAGE IS ENTERED WITH THE MMU OFF, ITS MEMORY IS DEVICE-TYPE, AND UNALIGNED ACCESSES
  FAULT.**
- **`DWT_CYCCNT` is an optional debug unit and qemu's Cortex-M models do not implement it.**

## Math (vectors / matrices)

- **The matrix move ctor/assign zero the source** (`matrix/bits.hpp`); deliberate
- **`mat<T,R,C> a * b` is element-wise, not a matrix product**; deliberate
- **`int_matrix_base_avx`'s variadic ctor is unconstrained on argument type.**

## Algorithms

- **Several graph names are still delegated conveniences.**
  `boykov_kolmogorov` calls Dinic; `king_ordering` and `sloan_ordering` call reverse Cuthill-McKee;
  `minimum_degree_ordering` calls smallest-last. The community-family implementations remain the existing
  simplified variants
- Map searches stop evaluating the predicate after a match. The underlying `visit_kv` traversal still walks the remaining entries.
- **`fp::nub_by` and `fp::unique(c, eq)` are O(n^2)**
- For nonintegral patterns longer than 256 elements, `search` and `find_end` still use a skip scan with O(nm) worst-case time. Long integral patterns use two-way matching.
- The typed `copy_n`, `move_n`, `set_n`, `zero_n`, `compare_n` and `equal_n` operations count elements.
  The legacy `swap_n` and `cswap_n` functions count bytes. The fill value is a byte pattern.
- `micron::memcmp` compares element values. Use `bytecmp` for raw bytes.
- The container overload of `merge()` concatenates its inputs. This behavior is retained for existing callers.
- **A NaN differential test is meaningless under `-Ofast`.**

## Compiler hazards
- **`#pragma GCC optimize("no-fast-math", …)` does not protect an `always_inline` body, and on x86 the flag that actually rewrites your divide is not an optimize option at all.** (actual wtf?)
- **`__attribute__((naked))` does NOT suppress the stack-protector prologue.** Under `-fstack-protector-all`
  gcc prepends the canary spill *inside* a naked function:

  ```
  ldr r3, [pc, #..]   ; &__stack_chk_guard
  ldr r3, [r3]
  str r3, [sp, #4]    ; <-- ABOVE sp; a naked fn reserved no frame
  <the naked body>
  ```
- aarch64 gcc **ignores** `__attribute__((naked))` entirely and emits a prologue/epilogue anyway; both
  `__ar.hpp` and `clone.hpp` work around it by emitting the routines as file-scope `asm()` blocks
- **`-Ofast` (`-fno-signed-zeros`) merges calls fed compile-time `+0.0` / `-0.0` constants** — the
  linaro aarch64 build CSEd `double_to_string(0.0)` and `double_to_string(-0.0)` into one result, so a
  test comparing both signs saw the wrong string. Runtime values are unaffected (the converters read
  raw bits). In tests, launder constant ±0 bit patterns through a `volatile` u64/u32 first
  (`tests/rigor/rigor_format_ryu.cpp` `f64_opaque`).
