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

- **Legacy abcmalloc can crash in the aligned allocation stress test.** On amd64 with GCC 16.2
  and `-O2`, the power-of-two alignment matrix in `tests/rigor/abcmalloc_stress.cpp` reaches
  `abc::__tlsf_list::deallocate` through `abc::aligned_free` and receives SIGSEGV. Reproduced on
  `365ab8b4` before the allocator switch and with `--def MICRON_MALLOC_IMPL_LEGACY` afterwards.
  The same test completes with the default fibmalloc.

- **Legacy abcmalloc may report a stale block as present.** The 32-worker handoff workload
  on `365ab8b4` and the legacy backend returned true for some original addresses after all
  remote frees drained. Allocation counts and bytes balance. The legacy test checks those
  counters each round. Fibmalloc checks every address.

## Building / optimizations
- micron and libstdc++/glibc **can** coexist in one TU, but it isn't recommended. You may hit conflict issues, although most have been pruned
- `src/__special/compare` hosted build uses libstdc++'s real `<compare>` rather than declaring the comparison categories itself. `<compare>` is not a leaf; libstdc++'s `<bits/stl_iterator.h>` uses it for `three_way_comparable_with`; freestanding self-hosts
- under `-Ofast`/`-ffast-math` + LTO, `micron::numeric_limits<F>::max()` / `-max()` / `infinity()` can constant-fold to 0/-0 when used as a sentinel
- `[[gnu::flatten]]` transitively inlines all fns and blows up LTO compile time
- `-DMICRON_ABCMALLOC_DISABLE_STD` **does not build**
- **ASan still cannot see container out-of-bounds**, only double-free/UAF
  `allocator_types/serial_allocator.hpp:32` rounds every request through
  `to_granularity<page_size>` (`policies.hpp:27`), containers issue `malloc(4096)` and an overflow past the logical end never reaches a redzone. Needs either a
  sanitizer-time granularity of 1 or `__asan_poison_memory_region`
- **`duck` rejects a multi-token flag string passed as one argv entry**
- certain heavy abc tests need `vm.overcommit_memory=0|1` otherwise they'll fail at RUNTIME with `critical_error` (mmap refused)

## Bugs / Limitations you should know
- **`external/bbench` can only be built against the working tree with `-i .`.**
- **`micron::buffer` is accepted by `io::coro::read_file` but cannot be grown
- **`io::printk` cannot print a pointer-to-volatile.**
- **`micron::hashes::z64` and `zz64` are weak. Neither is a default.**
- **micron is single-TU BY DESIGN.**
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
- io: cached `st_size` not invalidated after writes
- io: termios struct layout is kernel-ABI dependent; not fully cross platform
- io: global stdout/stderr buffers have no thread-safety locks whatsoever
- io: dir-open does exists/is_dir checks before `open(O_DIRECTORY)`
- io arm64: `io::path`/`io::dir` directory-open throws `io_error` under qemu-aarch64
- LSan (and other sanitizers) may report a benign ~8 KB "leak" from the `make_global` stdout/stderr stream process-lifetime allocs
- `tests/coro/t_aio_inline` is **load-sensitive and flaky in batch runs**
- width-32 abcmalloc: the buddy needs a sheet strictly exceeding `2 * n` to serve `n`, so a request
  at `__alloc_limit` (64 MB) carves 128 MB + 256 KB from a 1 GB VA reservation, roughly 7 such
  sheets before `__va_carve` falls through to a plain `sys_allocator` mmap. Over `__alloc_limit` is
  a hard `abort_state()` (`sys_exit(11)`), not a `nullptr`, and it bypasses the io flush, so a
  buffered `println` trail vanishes with it.
- freestanding: a `thread_local`'s destructor drops silently once a thread holds more than
  `MICRON_TDTOR_CAP` (default 128) of them. The Itanium ABI gives the construction site no way to
  react to a failed `__cxa_thread_atexit`, so the registration is counted in
  `micron::__tdtor_dropped` and otherwise lost. Raise the cap if you need more; it costs
  `cap * 2 * sizeof(void*)` of `.tbss` per thread.
- freestanding: nothing joins `__global_threadpool` at process exit, so a pool worker's
  `thread_local`s are never destroyed

## Worker lifecycle

- `terminate()` requests a cooperative stop. If a running worker misses its
  one-second checkpoint budget, the call returns `-error::timed_out` and the
  owner retains the join handle. The stop stays pending. Destruction, `cancel()`
  and `force_clean()` can still wait indefinitely for an uncooperative worker.
- A cancellation checkpoint releases launch captures and runs Micron exit hooks.
  Its raw per-thread exit bypasses automatic-object unwinding and hosted pthread
  key and C++ TLS destructors. Return normally when those destructors must run.
  TSan can hang while joining a raw exit. Its ordinary arena and publication tests
  run separately. The cancellation regressions run hosted, under ASan/UBSan and on
  the freestanding CRT.
- Hosted arenas instrumented with TSan reserve at least 256 KiB above the guard
  for each worker. The default 128 KiB mapping left 126,976 usable bytes on a
  4 KiB-page host where the runtime requested 137,408. Borrowed stacks retain
  their supplied extents.
- `end_concurrent_pools()` drains accepted work and releases the worker mappings.
  A worker submitting to its own full queue runs the job inline. Cyclic waits
  across workers can still deadlock. Native owners do not implement detached
  execution.
- A custom `broken_promise` message survives through a catch by reference.
  The public exception remains a non-owning pointer. Copy the text before
  leaving the handler if it must remain available.

## Small worker stacks

The old README reported intermittent failures with `group_thread<512 * 1024>` at
`-O2`. The original lifecycle test passed ten hosted runs and ten freestanding runs
at that size before the targeted changes. The precise trigger for that historical
report remains unknown. These separate failures were reproduced and fixed.

* A 160 KiB launch argument passed by const reference still generated a 163,888-byte
  GCC worker trampoline and crashed on a 128 KiB stack. Binding the callback to the
  launch box reduced that frame to 48 bytes in the same amd64 probe. A callback that
  itself takes a large argument by value can still require another copy.
* The aligned matrix packing helper placed a 512 KiB double panel in static TLS.
  A hosted worker with a 512 KiB stack failed at creation with `EINVAL`, even when its
  callback did no matrix work. Panels now use an aligned workspace allocated on demand.
* A caller-supplied stack could be smaller or larger than the thread template size.
  Launch, reporting and unmapping now use the supplied extent. Borrowed workers return
  their guard page to the caller on join. Checking readiness leaves the join available.

The size in the attributes describes the whole mapping, including the low guard.
Supply a page-aligned mapping to `group_thread`. The launcher requires room for a guard
and at least 16 KiB, and the host runtime can require more. The AArch64 GNU toolchain
requires [128 KiB of usable stack](https://codebrowser.dev/glibc/glibc/sysdeps/unix/sysv/linux/aarch64/bits/pthread_stack_min.h.html).
The concurrent arena reserves space for the guard in that configuration. For applications
that define large TLS objects, check the ELF `PT_TLS` size and budget for runtime data,
local variables, recursion and signal frames. See [pthread_attr_setstack](https://man7.org/linux/man-pages/man3/pthread_attr_setstack.3.html)
and [caller-managed guards](https://man7.org/linux/man-pages/man3/pthread_attr_setguardsize.3.html).

Run `bin/duck batch duckfiles/thread_stacks.duck` or
`bin/duck batch duckfiles/thread_stacks_cross.duck`. The tests cover mapping ownership,
launch failure, repeated joins, stack pressure, TLS isolation, destructors and matrix kernels.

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
- Without hardware FMA, `src/simd/fma.hpp` uses separate multiply and add operations. The two roundings can affect the final bit.
- `src/math/simd/trig.hpp` + `src/math/quaternions/batched.hpp`: NEON f32 on ARM, but f64 only on amd64/arm64; arm32 double-precision trig/quaternion falls back to scalar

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

## chrono

- **Timeout-carrying syscalls with no wrapper**, `semtimedop`, `mq_timedsend`/`mq_timedreceive`, `io_pgetevents`, `recvmmsg`, `pselect6`, and a
  *timed* `rt_sigtimedwait`
- **`i386: ftime = 35` is exposed as if usable.**
- **A dlopened module's C++ static destructors do not run.**
- **`handle_t::open_path` runs a module's initializers over `best_effort` relocations.**
  `__legacy_opts` (`src/linux/elf/elf.hpp:120`) is `{ best_effort, run_init = true, ... }` and
  `__load_module_from_path` does *not* load `DT_NEEDED`. So opening any module with an import that
  `__resolve_across_loaded` cannot satisfy leaves the slot unbound and then calls the constructor
  through it -- `handle_t::open_path("/usr/lib64/libibverbs/librxe-rdmav59.so")` SIGSEGVs the host
  process. Reproduced against unmodified `src/`; unrelated to `count_dynsyms`.
- **`micron::dso`/`elf::handle_t` are best-effort.**
- **`dynamic_error()` is a fixed 192-byte thread_local buffer.**
- **`dl_iterate_phdr` reports host modules with a null `dlpi_phdr`.**
- **micron's `r_debug` chain is its own, and a hosted gdb will not find it.**
- **The host-module snapshot is invalidated entirely on every unmap.**
- **Only executable mappings become host modules.**
- **`resolve_dependency` is guarded via `AT_SECURE`.**
- **Static TLS relocations are refused** -- and `unsupported` is fatal in *every* mode.
- **The `*_name` tables have no entry for several things for now.**
- **`micron::user_hz` is a hardcoded `constexpr 100`** (`linux/process/resource.hpp:362`).
- **`posix::sysconf` has only `_SC_CLK_TCK` and `_SC_PAGESIZE` implemented**
- **The vDSO fast path resolves nothing under qemu-user.**
- **`chrono::core_hz()` is only as stable as the rig.**
- **armv7-a reads no cycle counter by default.**
- **`chrono/tz.hpp` reads TZif v2/v3 only.**
- **Offsets render to minute resolution.**

## src/sec

- **`posix::cap_last_cap` is a compile-time constant** (`linux/sys/capabilities.hpp:71`, = 40)
- **`sec::chroot_to` is escapable from inside a user namespace.** The child holds CAP_SYS_CHROOT at
  the filesystem stage (3), and it is not dropped until the caps stage (9); use `pivot_to` externally
- **io_uring voids the seccomp half of any file policy.**
- **`__impl::__rel_put_old` is purely lexical**
