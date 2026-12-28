# Testing Micron

Run Duck from the checkout root. [INSTALL](../INSTALL) covers the compiler, external headers
and bootstrap. A quick local check builds the hosted example and the Linux CRT, then runs the
smoke tests.

```sh
bin/duck batch duckfiles/build.duck
bin/duck batch duckfiles/test.duck
```

Run `python3 scripts/check_arch_guards.py` to check for direct compiler guards.
The compile matrices include `tests/compiletests/kernel_version.cpp`, which
checks the target macros and the public kernel name and type.

For one test, pass both local include roots and the test support directory. For freestanding
tests also pass `-k --start ./start` or `-ke --start ./start`.

```sh
bin/duck test tests/rigor/vector.cpp -O2 --no-lto -i . -i src -i tests --timeout 120
bin/duck splat duckfiles/cross.duck
```

Run `python3 scripts/check_allocator_doctor.py` on hosted amd64 with GCC, or add `--clang`.
It builds the Doctor fixtures with `ABCMALLOC_DOCTOR_HELP` and frame pointers, checks the
diagnostic text and exit status, and verifies that intentional hardware faults still deliver
`SIGSEGV`. Core dumps are disabled for the probes.

The [allocator baseline](../benches/results/malloc_impl_baseline.csv) records the one-million-pair
rows from `benches/abcmalloc_hot_bench.cpp` on an Intel Core i7-5960X with GCC 16.2.1. Each row
reports the median of five passes after warmup. Build with `bin/duck build benches/abcmalloc_hot_bench.cpp
--perf --fp --no-ssp --no-lto --std c++23 -i . -i src` and add `--def MICRON_MALLOC_IMPL_LEGACY`
for abcmalloc.

## Choosing a suite

The table gives the file stem for `bin/duck batch duckfiles/<stem>.duck`. The suite-local
`.duck` links point to the same files. Build products go under `bin/`.

| File stem | Purpose |
| --- | --- |
| `test`, `smoke` | Short C++23 checks in `tests/smoke/`. Both entry points run the same suite. |
| `core`, `io`, `pointers` | Linux, threading, file I/O, allocation and ownership checks. |
| `object_formats` | Mach-O, universal images, PE, COFF, BigObj and import libraries on amd64, i386, ARM and AArch64. |
| `elf` | ELF files, extended numbering, native ABI, TLS and dynamic linking. Build the shared library fixtures listed in the recipe first. |
| `linux`, `process`, `process_cross` | Linux files, polling, procfs, process management, signals and timers. The process fixtures use the host shell and core utilities. |
| `threads`, `thread_stacks`, `thread_stacks_cross` | Worker lifecycle, launch failures, TLS isolation and destruction, stack pressure and reuse on all four targets. |
| `sync` | All 18 original synchronization suites in hosted and freestanding builds. Tests that assert exceptions use `-ke`. |
| `thread_sync`, `thread_sync_cross` | Worker cancellation, arena shutdown, publication, waits and lifetime regressions. Native runs include ASan/UBSan and TSan. The cross suite runs i386 and both ARM targets with both thread backends. |
| `coro` | All coroutine suites on amd64, i386, ARMv7 and AArch64. Extra amd64 runs exercise a small submission ring, staged submission and ring timers. |
| `coro_checks` | Clang with the local CRT. Covers exception delivery with `-ke`, a four-slot deque, global signalling, timer shutdown, channels and waiter lifetimes. |
| `coro_warnings` | Generate coroutine and executor objects with Duck `-w` using GCC and Clang on amd64, i386, ARMv7 and AArch64. Check the build log for compiler diagnostics. |
| `algorithms`, `algorithm_cross`, `lz`, `fuzz_algo` | Eager and lazy ranges, sorting, selection and seeded comparisons against oracles. |
| `fuzz` | Fixed-seed cases from `tests/fuzz/`. The aggregate generator needs GCC with C++26 reflection. |
| `maps`, `vectors`, `strings`, `queues`, `hash` | Container and hashing suites. |
| `maps_checks` | Map aliases, duplicate keys, Swiss probe limits and retained snapshots on all four targets. Includes lifetime checks under ASan/UBSan, scalar GCC and the freestanding exception runtime. |
| `maps_bench` | Build the 58 map workloads for individual or aggregate profiling. |
| `math`, `math_portable`, `graph` | Numerical, portable math and graph tests. |
| `malloc_impl` | Verify default, explicit Fibonacci and legacy selection, Fibonacci page splitting and coalescing, legacy sheets, 32-worker reallocations and remote frees, frozen grants and resize accounting. |
| `abcmalloc`, `allocator_types` | Exercise the shared ABC allocation API, hardening, adapter policies, cross-thread resize and allocator fuzzing. |
| `memory_checks` | Checked operations, ownership, alignment, allocator boundaries and mapping offsets on four targets. |
| `memory`, `simd` | Native and target-specific memory and vector checks. Some rows use QEMU. |
| `simd_intrinsics` | Compile the SIMD umbrella and packet operations with GCC and Clang on all four targets. Use `scripts/check_simd_intrinsics.sh --arch i386` for one target. |
| `simd_matrix`, `simd_regressions` | GCC and Clang packet, scan and boundary checks. AVX-512 rows build without running. |
| `simd_bench` | Build native amd64 and i386 counter runs plus ARM CPU-time runs. |
| `simd_focus` | Run protected-page, ASCII and quake tests across four targets. Build focused comparisons for long, short, unaligned and early-exit inputs. |
| `sanitize` | Hosted Clang and GCC AddressSanitizer and UndefinedBehaviorSanitizer runs. |
| `tls` | CRT and worker TLS, static PIE, descriptor reuse, attachment lifetime and clone stack checks. |
| `freestanding`, `cross` | Linux entry shapes and TLS, including GCC and Clang on amd64, i386, ARMv7-A and AArch64. |
| `compile` | Native GCC and Clang object generation for `tests/compiletests/`. |
| `verify_compile_gcc`, `verify_compile_clang` | Large compiler matrices. Allow time and disk space for thousands of invocations. |
| `wasm`, `verify_compile_wasm` | Node.js runtime and Clang WebAssembly build checks. |
| `examples`, `benches` | Build example and benchmark binaries. Run benchmarks separately on a suitable CPU. |
| `rigor`, `stress` | Longer runs. Check [platform and resource notes](rigor/FAILING.md) before a directory sweep. |

For a longer TLS run, append `--def MICRON_STACK_ROUNDS=32` to an individual
`thread_stack_tls.cpp` command. Each round creates four simultaneous workers per
supported stack size from 64 KiB to 4 MiB. On hosted AArch64 the suite checks that the
GNU pthread backend rejects stacks below its minimum and releases the mapping.

The concurrency matrix uses the local CRT for both freestanding modes. A failed
`status_thread::start` with `-error::op_not_supported` is the hosted contract. Hosted
worker tests use the pthread-backed owners. The queued inlet stress suite retains its
progress watchdog and allows 1,200 seconds overall on oversubscribed hosts. Cancellation
tests use a raw per-thread exit. See [the TSan limitation](../ISSUES.md#worker-lifecycle).

The [map results](../benches/results/maps_workloads.json) give CPU time per operation
and whole-process hardware counters for each family. After building `maps_bench.duck`,
omit the family argument to exercise all ten. The supported names are `robin`, `conmap`,
`stack_swiss`, `heap_swiss`, `hopscotch`, `rb_map`, `btree`, `immutable`, `itable` and
`pmap`. Pin both binaries to the same available CPU when comparing revisions.

```sh
bin/maps-bench/maps_workloads
taskset -c 10 perf stat -r 5 -e cycles:u,instructions:u,branches:u,branch-misses:u bin/maps-bench/maps_workloads robin
```

The [BLAS comparison](../benches/results/blas_vs.md) covers levels 1 through 3,
GEMM dispatch, packing and Haswell pipeline counters. On AVX2 and FMA hosts,
build the three adapters from the checkout root and check their outputs with

```sh
scripts/build_blas_vs.sh
python3 scripts/compare_blas.py --check
```

For SIMD hardware counters, run the following after building `simd_bench.duck`.

```sh
perf stat -r 5 -e cycles:u,instructions:u,branches:u,branch-misses:u bin/benches/simd/stat/simd_bench
bin/benches/simd/gcc/simd_bench
```

The `MICRON_SIMD_BENCH_STAT` build disables nested counters. The ordinary build prints
per-workload counts per 1,000 calls. The [SIMD results](../benches/results/simd_baseline.json)
and [i386 results](../benches/results/simd_i386.json) report per-call values. ARM
timings measure host CPU time under QEMU. Use real ARM hardware for deployment estimates.

For [focused before and after results](../benches/results/simd_focus.json), build
`duckfiles/simd_focus.duck` and run each binary pinned to the same CPU. The normal
build measures cycles per 1,000 calls internally. The stat build runs the same cases
without opening nested events. The ASCII round trip counts two passes as one call.

```sh
taskset -c 11 bin/benches/simd_focus/gcc/simd_bench
taskset -c 11 perf stat -r 5 -e cycles:u,instructions:u,branches:u,branch-misses:u bin/benches/simd_focus/stat/simd_bench
taskset -c 11 qemu-arm-static bin/benches/simd_focus/arm32/simd_bench
taskset -c 11 qemu-aarch64-static bin/benches/simd_focus/arm64/simd_bench
```

For a native loader comparison, run `bash tests/build/hosted_tls.sh`. This fixture creates two
shared libraries with distinct ELF load addresses and checks TLS isolation and unmapping. It
uses the host compiler and GNU linker directly for the shared libraries. Set `CXX=clang++` or
`CXXFLAGS=-m32` to select another host configuration.

Cross execution needs the matching Linux toolchain and QEMU user-mode emulator. Hosted i386
requires multilib. Check individual manifests for ISA and environment requirements. Use
`bin/duck splat` to inspect the commands without compiling or executing a test.

## Object readers

Run `chef batch --wait duckfiles/object_formats.duck` for the four target builds.
The tests construct the file bytes in memory and require no macOS or Windows runtime.
Use `scripts/fetch_object_specs.sh` to refresh the format references in `references/`.

Include `<micron/macho.hpp>` or `<micron/winpe.hpp>` and pass a
`micron::object_file::view{data, size}` over the file bytes. Keep the input and
the parsed image alive while using borrowed names or payloads. The readers return
`micron::option<T, const char *>`. The second alternative explains a parse failure.

* `micron::macho::open_image` reads a thin image. For universal files, enumerate
  `micron::macho::architectures` and call `micron::macho::open_slice` with the
  original view and the selected architecture.
* `micron::winpe::open_image` reads a PE image or COFF object. For a library,
  call `micron::winpe::open_archive` and pass each non-special member's
  `bytes` to `open_image`.

Build the in-memory benchmark with
`chef build --wait benches/object_read.cpp -k --start ./start --std c++23 --perf --fp --no-ssp --no-lto -i . -o bin/benches`.
Run `bin/benches/object_read` for sizes, repetition counts, checksums and nine CPU
time samples in nanoseconds per batch. Fixture preparation precedes timing.

## Vulkan ray queries

The default smoke suite checks the packed 64-byte instance on the host. The
[`vk_gfx` manifest](../duckfiles/vk_gfx.duck) also runs a fake loader across all 64
combinations of extension advertisements and feature bits, including missing dependencies.

For a live check, compile the small compute shader with `glslc` and run the C++26 test.
It embeds the resulting SPIR-V, so subsequent runs of the binary need only a Vulkan driver.

```sh
glslc --target-env=vulkan1.2 -O tests/smoke/vk_ray_query.comp -o bin/vk_ray_query.spv
bin/duck batch duckfiles/vk_ray_query.duck
```

The test uses no window. On each eligible adapter, it creates a triangle, opens a second
logical device without ray queries and then builds the acceleration structures on the first
device. One ray must return the expected instance ID and the other must miss. A run with
no eligible device prints a skip.

The generated bindings use the local registry restored by `scripts/provision_externals.py`.
Run `python3 tools/vk_xml_gen/gen_vk.py` and format its eight output files with `clang-format`
after changing the extension list.

## String checks

The [string suite](../duckfiles/strings.duck) includes four focused checks.
Use `chef batch --wait duckfiles/strings.duck` on a shared build host.

| Test | What it checks |
|---|---|
| [Storage](rigor/string_invariants.cpp) | A moving allocator forces relocation during self-append and full-buffer writes. Checked heap strings keep all the written elements and grow for the terminator. |
| [Edits](rigor/string_edits.cpp) | Scalar reference loops check searches, transforms and nonoverlapping edits. Dense removal covers all 65,536 masks of a 16-byte block. |
| [Formatting](rigor/string_fields.cpp) | Strings and byte views retain all their bytes, including embedded zeros. Precision and bounded output buffers still limit the result. |
| [Mixed text](rigor/string_porcelain.cpp) | Fixed seeds exercise right splits and tab expansion against independent byte loops. The suite also checks which argument types the overloads accept. |

`fast_clear()` resets only the length. Callers that need a zeroed buffer must clear it themselves.

The byte-oriented helpers in `micron::format` follow Python's `bytes` conventions for
removing one exact prefix or suffix and expanding tabs. For example, `remove_prefix("ababX", "ab")`
returns `"abX"`. Tab stops default to eight columns and restart at CR or LF.
`rsplit_to("a::b::", "::", 1)` keeps the trailing empty field and returns `["a::b", ""]`.
The separator must be nonempty. For empty input Micron keeps its existing empty result,
where Python's explicit-separator split produces one empty field.

See the [string benchmarks](../benches/micro/README.rst#string-editing-and-search) for the
input distributions, counter commands and timing baselines.

## Coroutine checks

Rebuild Duck with `sh scripts/bootstap_duck.sh` after a toolchain recipe change.
Run `bin/duck batch duckfiles/coro_checks.duck` for the focused regressions. Use
`bin/duck batch duckfiles/coro.duck` for the full matrix. Linux QEMU user mode can
skip live ring cases. Check the test output for skips and run those binaries under
a kernel with `io_uring` enabled, on hardware or in a full-system guest.
`t_aio_handoff` and `t_engine_io` also exercise failure paths without a live ring.

`t_fpenv` changes the rounding mode across nested fiber switches. Define
`MICRON_FIBER_FPENV` consistently across translation units when fibers need
separate floating point environments. The default assumes a shared environment.
`t_executor` keeps borrowed frames alive through shutdown and checks that every
submission completes once. `t_engine_timer` checks abandoned sleeps and the
lifetime of workers waiting on nested operations.

## Reading the result

Duck returns zero when its batch succeeds. For a test *binary*, 1 means pass, 6 means a
Snowball requirement failed, 0 means the pass sentinel was missing, and 124 means a timeout.
A signal is a failure. Snowball prints a separate SKIP line for a missing environment feature,
so read the test log even on a passing run. Rebuild Duck after updating the checkout.
Its graded sanitizer runs set the diagnostic exit code to 97 to avoid confusing a
sanitizer failure with the success sentinel.

## Coroutine frame checks

Rebuild all translation units together after updating the coroutine headers.
The task promise and synchronization objects contain state shared by multiple
workers. Their layouts can change between revisions.

`t_tasks_results` checks the addresses of aligned parameters and local objects
before and after suspension, including generator yields. Keep alignment on the
type of a value that survives suspension. GCC 16.2 can lose declaration-only
alignment on a local byte array when it assigns offsets in a coroutine frame.
For example, use `struct alignas(256) buffer { unsigned char bytes[256]; };`
and declare a local `buffer`. The allocator cannot move a field within a frame.

## Placing tests

* Use `smoke/` for short checks with a concrete assertion and `fuzz/` for fixed-seed randomized
  cases. Put deterministic regression cases and larger oracle sweeps in `rigor/`.
* Keep shared fixtures in `support/`. Use the existing `snowball/` harness in place.
* Put compile-only gates in `compiletests/` only if they work across the full compiler matrix.
  Special flags, entry points and link fixtures belong in `build/`.
* Keep interactive and print-only demonstrations in `core/manual_*.cpp` out of graded runs.
  Dedicated suites, comparisons and stress tests retain their own directories.
* Add commands to the corresponding [Duck manifest](../duckfiles/). Give graded tests a
  timeout and use distinct output paths for incompatible builds. Check all manifests with
  `python3 scripts/check_duckfiles.py`.
