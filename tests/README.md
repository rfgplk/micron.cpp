# Testing Micron

For Chef cross builds and guest execution, see [NetBSD checks](#netbsd-checks). Run native Duck commands from the checkout root. [INSTALL](../INSTALL) covers the compiler, external headers
and bootstrap. A quick local check builds the hosted example and the NetBSD CRT, then runs the
smoke and native ABI tests.

```sh
bin/duck batch duckfiles/build.duck
bin/duck batch duckfiles/test.duck
bin/duck batch duckfiles/bsd.duck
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
| `core`, `io`, `pointers` | NetBSD, threading, file I/O, allocation and ownership checks. |
| `bsd` | Native syscall ABI, files, kqueue, processes, clocks, thread startup, synchronization, TLS, EH, MX, coroutine I/O and hosted ELF lookup. |
| `process`, `process_cross` | Process management, signals and timers. Fixtures use the host shell and core utilities. Run the separate process-limit test as an unprivileged user. |
| `threads`, `thread_stacks`, `thread_stacks_cross` | Worker lifecycle, launch failures, TLS isolation and destruction, stack pressure and reuse on NetBSD. |
| `sync` | All 18 original synchronization suites in hosted and freestanding builds. Tests that assert exceptions use `-ke`. |
| `thread_sync`, `thread_sync_cross` | Worker cancellation, arena shutdown, publication, waits and lifetime regressions. Native runs include ASan/UBSan and TSan. Cross builds target AArch64. |
| `coro` | Native coroutine suites including kqueue readiness, repeated and abandoned reads, nested fiber transfers and task lifetimes. |
| `coro_checks` | Clang with the local CRT. Covers exception delivery with `-ke`, a four-slot deque, global signalling, timer shutdown, channels and waiter lifetimes. Included in `bsd_audit`. |
| `coro_warnings` | Generate coroutine and executor objects with the native Clang freestanding profile and Duck `-w`. Check the build log for compiler diagnostics. |
| `algorithms`, `algorithm_cross`, `lz`, `fuzz_algo` | Eager and lazy ranges, sorting, selection and seeded comparisons against oracles. |
| `fuzz` | Fixed-seed cases from `tests/fuzz/`. The aggregate generator needs GCC with C++26 reflection. |
| `maps`, `vectors`, `strings`, `queues`, `hash` | Container and hashing suites. |
| `maps_checks` | Map aliases, duplicate keys, Swiss probe limits and retained snapshots on NetBSD. Includes lifetime checks under ASan/UBSan, scalar GCC and the freestanding exception runtime. |
| `maps_bench` | Build the 58 map workloads for individual or aggregate profiling. |
| `math`, `math_portable`, `graph` | Numerical, portable math and graph tests. |
| `malloc_impl` | Verify default, explicit Fibonacci and legacy selection, Fibonacci page splitting and coalescing, legacy sheets, 32-worker reallocations and remote frees, frozen grants and resize accounting. |
| `abcmalloc`, `allocator_types` | Exercise the shared ABC allocation API, hardening, adapter policies, cross-thread resize and allocator fuzzing. |
| `memory_checks` | Checked operations, ownership, alignment, allocator boundaries and mapping offsets on four targets. |
| `memory`, `simd` | Native and target-specific memory and vector checks. Some rows use QEMU. |
| `simd_intrinsics` | Compile the SIMD umbrella and packet operations with GCC and Clang on NetBSD. Use `scripts/check_simd_intrinsics.sh --arch i386` for one target. |
| `simd_matrix`, `simd_regressions` | GCC and Clang packet, scan and boundary checks. AVX-512 rows build without running. |
| `simd_bench` | Build amd64 and AArch64 benchmarks. |
| `simd_focus` | Run protected-page, ASCII and quake tests on amd64 and AArch64. Build focused comparisons for long, short, unaligned and early-exit inputs. |
| `sanitize` | Hosted Clang and GCC AddressSanitizer and UndefinedBehaviorSanitizer runs. |
| `tls` | CRT and worker TLS, static PIE, descriptor reuse, attachment lifetime and worker stack checks. |
| `freestanding`, `cross` | NetBSD entry shapes and TLS for i386, amd64 and AArch64. |
| `compile` | Native GCC and Clang object generation for `tests/compiletests/`. |
| `verify_compile_gcc` (amd64), `verify_compile_gcc_arm64`, `verify_compile_clang` | Large compiler matrices. Allow time and disk space for thousands of invocations. |
| `wasm`, `verify_compile_wasm` | Node.js runtime and Clang WebAssembly build checks. |
| `examples`, `benches` | Build example and benchmark binaries. Run benchmarks separately on a suitable CPU. |
| `rigor`, `stress` | Longer runs. Check [platform and resource notes](rigor/FAILING.md) before a directory sweep. |

For a longer TLS run, append `--def MICRON_STACK_ROUNDS=32` to an individual
`thread_stack_tls.cpp` command. Each round creates four simultaneous workers per
supported stack size from 64 KiB to 4 MiB. Hosted AArch64 workers exercise the
same stack sizes, TLS initialization and destructor checks as x86.

The concurrency matrix uses the local CRT for both freestanding modes. A failed
`status_thread::start` with `-error::op_not_supported` is the hosted contract. Hosted
worker tests use the pthread-backed owners. The queued inlet stress suite retains its
progress watchdog and allows 1,200 seconds overall on oversubscribed hosts. Cancellation tests use the exit path for each backend. See [the TSan limitation](../ISSUES.md#worker-lifecycle).

## NetBSD checks

The [NetBSD guide](../docs/NETBSD.md) covers the ISO sets, toolchain and QEMU
commands. Choose `i386`, `amd64` or `aarch64` and a matching sysroot. With an
AArch64 sysroot on a cross host, run

```sh
python3 scripts/check_syscall_tables.py "$sysroot/usr/include/sys/syscall.h"
python3 scripts/check_netbsd_abi.py --target aarch64 --sysroot "$sysroot"
python3 scripts/cross_netbsd.py aarch64 --suite
python3 scripts/cross_netbsd.py aarch64 --suite --hosted --sysroot "$sysroot"
```

Transfer `bin/aarch64`, `scripts/run_netbsd.sh`, `tests/smoke`, `tests/support` and
`README.md` together. From that directory on NetBSD run

```sh
sh scripts/run_netbsd.sh bin/aarch64/freestanding.list bin/aarch64/hosted.list
```

For native builds run `bin/duck batch duckfiles/bsd_audit.duck`. Both procedures
cover the smoke suite, native ABI, processes, threading, asynchronous I/O, ELF
loading and both include orders for libc and libstdc++.

For dynamic loader fixtures run `sh tests/support/dl/build.sh` first. The non-PIE host
regression needs a dynamic symbol table and must run as an executable with zero load bias.

```sh
clang++ -std=c++23 -I. -Isrc -O2 -rdynamic -Wl,-no-pie tests/build/host_dso_bias.cpp -o bin/host_dso_bias -lpthread
bin/host_dso_bias
```

The native GCC profile defaults to the system compiler. Set `MICRON_GXX`
and `MICRON_GCC` to the paths of the GCC 15 or newer C++ and C drivers
on NetBSD 11.1. Use `verify_compile_gcc.duck`
on amd64, `verify_compile_gcc_arm64.duck` on AArch64 and `verify_compile_clang.duck`
for both targets. Check cross compiler, sanitizer,
ISA and package requirements before running the larger manifests. Use `bin/duck splat`
to inspect commands. The checked-in benchmark results and the pinned bbench executable
come from the original host environment. Collect new baselines on the target machine.

## OpenCL compute

Start with [GPU/OpenCL](../README.md#gpuopencl) for installation and a small program.
The host interface lives in [`opencl.hpp`](../src/opencl.hpp). The existing
`gfx/opencl.hpp` interface uses the same implementation. Rebuild consumers
of `compute_adapter` after updating. Its name, vendor and version fields now
use `aggregate_array` with natural alignment. Use `.data()` to pass them to C.

Run these from the root of a provisioned checkout.

```sh
bin/duck batch duckfiles/opencl_loader.duck
sh scripts/check_opencl_tls.sh
bin/duck batch duckfiles/opencl_device.duck
bin/duck batch duckfiles/opencl_freestanding.duck
```

The first suite supplies its own OpenCL entry points and needs no driver.
The startup script checks both `-k` and `-ke` against the real loader. It checks
for a message from `main` because the runtime linker can also exit with status 1.
The device suite compiles and dispatches kernels on each available OpenCL 1.2
or newer device with a compiler. It also checks the build log of a deliberately
invalid kernel. A compiler diagnostic during that check is expected.
The freestanding suite checks static TLS reinitialization, opens the system loader with
the Micron CRT, then runs the device tests in a dynamically linked executable.
Look for `opencl loader preserved main thread tls` and the adapter count.
The standalone TLS check works even if the loader has no device.

For a hardware run, use the following suites.

```sh
bin/duck batch duckfiles/opencl_gpu.duck
bin/duck batch duckfiles/gpu.duck
bin/duck batch duckfiles/gpu_math.duck
bin/duck batch duckfiles/gpu_parallel.duck
bin/duck batch duckfiles/gpu_extensions.duck
```

The hardware tests require a device reporting the OpenCL GPU type. The
corresponding `gpu*_device.duck` suites also accept CPU implementations
and include sanitizer builds that need the target Clang runtime libraries.
For a single algorithm without sanitizers, run

```sh
bin/duck test tests/rigor/gpu_elementwise.cpp -i . --std c++23 --opencl -O2 --no-lto -o bin/gpu
```

With a dynamic `-k` or `-ke` link, Duck uses the runtime linker's main-thread
TLS for `--opencl` and `--lib OpenCL`. Keep driver calls on that thread.
Micron workers only receive the executable TLS template. The static and
hosted startup paths do not need this option. Use `bin/duck splat build`
to inspect the compiler flags before porting a command to another build tool.

The optional SDK check needs recent Khronos OpenCL 3.1 headers, Python,
and clang-format. The first command downloads and verifies the registry,
checks the generated binding and writes the comparison file under `bin/`.

```sh
python3 tools/gen_opencl.py --download --check --sdk-test
bin/duck batch duckfiles/opencl_sdk.duck
```

The [array storage](../duckfiles/array_storage.duck) and
[mixed integer](../duckfiles/mixed_i8.duck) suites cover the shared host
changes. Use the `gpu*_bench.duck` manifests for local measurements.
Checked-in results come from the original Linux system.

## Vulkan and OpenCL compute

The device test needs both loaders and a working device for each API. It checks buffer
bounds and compares 64 dispatches against CPU results on each adapter. Run it from
the checkout root with the NetBSD graphics libraries available to the loader.

```sh
glslc -O tests/rigor/device_compute.comp -o bin/device_compute.spv
bin/duck batch duckfiles/device_compute.duck
python3 scripts/bench_device_compute.py
```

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

## Object readers

Run `bin/duck batch duckfiles/object_formats.duck` on the native target.
The `elf` suite also checks native relocations and symbol resolution.
The `elf_read32` test reads the native `libutil` and checks a 32-bit copy when
available. On a 64-bit system, pass the path to a matching 32-bit `libutil`
as the first argument to exercise both classes without installing multilib.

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
