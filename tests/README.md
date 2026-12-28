# Testing Micron

Run Duck from the checkout root. [INSTALL](../INSTALL) covers the compiler, external headers
and bootstrap. A quick local check builds the hosted example and the Linux CRT, then runs the
smoke tests.

```sh
bin/duck batch duckfiles/build.duck
bin/duck batch duckfiles/test.duck
```

Run `python3 scripts/check_arch_guards.py` to check for direct compiler guards.
The two C ABI headers keep their C++ linkage checks, and the generated bbmalloc
configuration keeps its upstream optimization and exception checks.
The compile matrices use `tests/compiletests/kernel_version.cpp` to check the
target macros and public kernel name and type for Linux, bare metal and WebAssembly.

For one test, pass both local include roots and the test support directory. For freestanding
tests also pass `-k --start ./start` or `-ke --start ./start`.

```sh
bin/duck test tests/rigor/vector.cpp -O2 --no-lto -i . -i src -i tests --timeout 120
bin/duck splat duckfiles/cross.duck
```

## Choosing a suite

The table gives the file stem for `bin/duck batch duckfiles/<stem>.duck`. The suite-local
`.duck` links point to the same files. Build products go under `bin/`.

| File stem | Purpose |
| --- | --- |
| `test`, `smoke` | Short C++23 checks in `tests/smoke/`. Both entry points run the same suite. |
| `verify_compile_barebones` | Scalar, kernel and metal code generation, allocator tests and image links. Run sequentially because link steps reuse board objects. |
| `core`, `io`, `locks`, `pointers` | Hosted mapping and string checks, container printing, locks and ownership. |
| `algorithms`, `algorithm_cross`, `lz`, `fuzz_algo` | Eager and lazy ranges, sorting, selection and seeded comparisons against oracles. |
| `fuzz` | Fixed-seed cases from `tests/fuzz/`. The aggregate generator needs GCC with C++26 reflection. |
| `maps`, `vectors`, `strings`, `queues`, `hash` | Container and hashing suites. |
| `maps_checks` | Map aliases, duplicate keys, Swiss probe limits and retained snapshots on all four targets. Includes lifetime checks under ASan/UBSan, scalar GCC and the freestanding exception runtime. |
| `maps_bench` | Build the 58 map workloads for individual or aggregate profiling. |
| `math`, `math_portable`, `math_defects`, `statistics`, `graph` | Numerical, portable math and graph tests. |
| `memory_checks` | Checked operations, ownership, alignment, allocator boundaries and mapping offsets on four targets. |
| `memory`, `simd` | Native and target-specific memory and vector checks. Some rows use QEMU. |
| `simd_intrinsics` | Compile the SIMD umbrella and packet operations with GCC and Clang on all four targets. Use `scripts/check_simd_intrinsics.sh --arch i386` for one target. |
| `simd_matrix`, `simd_regressions` | GCC and Clang packet, scan and boundary checks. AVX-512 rows build without running. |
| `simd_bench` | Build thread CPU time and external counter variants. |
| `simd_focus` | Run protected-page, ASCII and quake tests across four targets. Build focused comparisons for long, short, unaligned and early-exit inputs. |
| `sanitize` | Hosted Clang and GCC AddressSanitizer and UndefinedBehaviorSanitizer runs. |
| `tls` | CRT startup, TLS layout, bounds and reinitialization. |
| `freestanding`, `cross` | Linux entry shapes and TLS, including GCC and Clang on amd64, i386, ARMv7-A and AArch64. |
| `compile` | Native GCC and Clang object generation for `tests/compiletests/`. |
| `verify_compile_gcc`, `verify_compile_clang` | Large compiler matrices. Allow time and disk space for thousands of invocations. |
| `wasm`, `verify_compile_wasm` | Node.js runtime and Clang WebAssembly build checks. |
| `examples`, `benches` | Build example and benchmark binaries. Run benchmarks separately on a suitable CPU. |
| `rigor`, `stress` | Longer runs. The stress manifest builds manual vector workloads. Check [platform and resource notes](rigor/FAILING.md) before a directory sweep. |

## Kernel and bare-metal checks

Run the following from the checkout root. The module build checks the ELF sections without
loading the module. The board example checks the image and grades the serial output under QEMU.

```sh
python3 scripts/check_crt_relocatable.py
python3 scripts/check_syscall_reach.py
sh scripts/check_kernel_object.sh bin/duck
sh tests/build/metal_two_tu_link.sh
make -C examples/kernel_module
make -C examples/metal ARCH=amd64 check run
```

Other board targets are `i386`, `arm32`, `arm64` and `stm32`. See the [board guide](../examples/metal/README.md)
and [kernel example](../examples/kernel_module/README.md) for toolchain details.

## Measurements

The [map results](../benches/results/maps_workloads.json) give CPU time per operation
and whole-process hardware counters for each family. After building `maps_bench.duck`,
omit the family argument to exercise all ten. The supported names are `robin`, `conmap`,
`stack_swiss`, `heap_swiss`, `hopscotch`, `rb_map`, `btree`, `immutable`, `itable` and
`pmap`. Pin both binaries to the same available CPU when comparing revisions.

```sh
bin/maps-bench/maps_workloads
taskset -c 10 perf stat -r 5 -e cycles:u,instructions:u,branches:u,branch-misses:u bin/maps-bench/maps_workloads robin
```

For SIMD hardware counters, run the following after building `simd_bench.duck`.

```sh
perf stat -r 5 -e cycles:u,instructions:u,branches:u,branch-misses:u bin/benches/simd/stat/simd_bench
bin/benches/simd/gcc/simd_bench
```

The `MICRON_SIMD_BENCH_STAT` build leaves timing to the external profiler. The ordinary
build prints thread CPU nanoseconds per 1,000 calls. The [SIMD results](../benches/results/simd_baseline.json)
and [i386 results](../benches/results/simd_i386.json) report per-call values. ARM
timings measure host CPU time under QEMU. Use real ARM hardware for deployment estimates.

For [focused before and after results](../benches/results/simd_focus.json), build
`duckfiles/simd_focus.duck` and run each binary pinned to the same CPU. The normal
build measures thread CPU time per 1,000 calls internally. The stat build runs the same cases
without opening nested events. The ASCII round trip counts two passes as one call.

```sh
taskset -c 11 bin/benches/simd_focus/gcc/simd_bench
taskset -c 11 perf stat -r 5 -e cycles:u,instructions:u,branches:u,branch-misses:u bin/benches/simd_focus/stat/simd_bench
taskset -c 11 qemu-arm-static bin/benches/simd_focus/arm32/simd_bench
taskset -c 11 qemu-aarch64-static bin/benches/simd_focus/arm64/simd_bench
```

Cross execution needs the matching Linux toolchain and QEMU user-mode emulator. Hosted i386
requires multilib. Check individual manifests for ISA and environment requirements. Use
`bin/duck splat` to inspect the commands without compiling or executing a test.

## Object readers

Run `bin/duck batch duckfiles/object_formats.duck` for the four target builds.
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
`bin/duck build benches/object_read.cpp -k --start ./start --std c++23 --perf --fp --no-ssp --no-lto -i . -o bin/benches`.
Run `bin/benches/object_read` for sizes, repetition counts, checksums and nine CPU
time samples in nanoseconds per batch. Fixture preparation precedes timing.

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

## Reading the result

Duck returns zero when its batch succeeds. For a test *binary*, 1 means pass, 6 means a
Snowball requirement failed, 0 means the pass sentinel was missing, and 124 means a timeout.
A signal is a failure. Snowball prints a separate SKIP line for a missing environment feature,
so read the test log even on a passing run. Rebuild Duck after updating the checkout.
Its graded sanitizer runs set the diagnostic exit code to 97 to avoid confusing a
sanitizer failure with the success sentinel.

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
