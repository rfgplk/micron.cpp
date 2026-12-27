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

Run `chef batch --wait duckfiles/array_storage.duck` for array storage and
sanitizer checks, then `bin/benches/arrays_bench` for the benchmarks. The
[aggregate array baseline](../benches/results/aggregate_array_baseline.csv)
records indexed sums and copies of 64 and 1024 `i32` elements on an Intel Core
i7-5960X with GCC 16.2.1. The benchmark pins CPU 0 and reports the median of
five measurements after four warmup repetitions.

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
| `linux`, `process`, `process_cross` | Linux files, polling, procfs, process management, signals and timers. The process fixtures use the host shell and core utilities. |
| `threads`, `thread_stacks`, `thread_stacks_cross` | Worker lifecycle, launch failures, TLS isolation and destruction, stack pressure and reuse on all four targets. |
| `sync` | All 18 original synchronization suites in hosted and freestanding builds. Tests that assert exceptions use `-ke`. |
| `thread_sync`, `thread_sync_cross` | Worker cancellation, arena shutdown, publication, waits and lifetime regressions. Native runs include ASan/UBSan and TSan. The cross suite runs i386 and both ARM targets with both thread backends. |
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

## OpenCL compute

The [Linux host binding](../src/opencl/registry.hpp) follows the
[Khronos OpenCL 3.1.3 registry](https://github.com/KhronosGroup/OpenCL-Docs/blob/v3.1.3/xml/cl.xml).
It includes 115 core commands from 1.0 through 3.1, 138 extension commands and
159 extension records. A command declaration describes the ABI. Check the loader,
device version, optional features and extension list before using it. The library
headers build without the OpenCL SDK.

Include `<micron/opencl.hpp>` for `micron::cl` or `<micron/opencl/registry.hpp>`
for the raw ABI alone. The older `<micron/gfx/opencl.hpp>` header forwards to
the new interface for existing RAM clients. OpenCL and Vulkan share the
compute types in `micron::gfx`. Rebuild clients after the storage change.
Adapter names, vendor strings, driver versions and device versions now use
`micron::aggregate_array` storage. Its natural alignment keeps the original
field sizes and preserves partial grid initialization. For example,
`compute_grid{1, 4, 16}` describes one 16-byte buffer. Pass `.data()` when a C
API needs a string pointer.

The following example uses the OpenCL 1.2 device wrapper with a Linux ICD loader
and a device that can compile OpenCL C. Call
`micron::cl::query_device(index, info)` to check the adapter name, GPU flag,
compiler, memory, work-group limits, fp16, fp64 and packed or unpacked integer dot
support. Enumeration follows loader order, up to 32 platforms with 32 devices each.
Select the index explicitly. The existing synchronous `compute_plan` keeps its
four-buffer interface and boolean results.

The device operations return zero on success and a negative OpenCL status on error.
This example runs two kernels on the same allocation. Both enqueues precede
the blocking read.

```cpp
#include <micron/opencl.hpp>
#include <micron/parallel/device.hpp>

namespace cl = micron::cl;

i32 apply(u32 index, u32 (&values)[64])
{
  cl::device dev;
  cl::program code;
  micron::parallel::device_buffer<cl::device, u32> x;
  micron::parallel::device_sequence<cl::device, 2> work;
  constexpr char source[] = R"(
    kernel void mc_add(global uint *x, uint n) { x[get_global_id(0)] += n; }
    kernel void mc_mul(global uint *x, uint n) { x[get_global_id(0)] *= n; }
  )";
  constexpr micron::cl::compute_range grid{ 1, { 64 }, { 4 } };
  if ( i32 e = dev.open(index) ) return e;
  if ( i32 e = dev.build(code, source) ) return e;
  if ( i32 e = x.allocate(dev, 64) ) return e;
  if ( i32 e = work.append(dev, code, "mc_add", grid, x.storage(), 3u) ) return e;
  if ( i32 e = work.append(dev, code, "mc_mul", grid, x.storage(), 2u) ) return e;
  if ( i32 e = x.write(dev, values, 64) ) return e;
  if ( i32 e = work.enqueue(dev) ) return e;
  return x.read(dev, values, 64);
}
```

Keep the device, buffers and sequence alive across calls to reuse setup.
A sequence owns its kernels and retains bound buffers. Its template parameters
give the device type, exact step count and maximum arguments per kernel (default 16).
Use `set(step, index, value)` to update a binding. Match the kernel's argument order,
scalar widths and buffer layouts. Pass `gfx::local_memory{bytes}` for local storage.
Use one to three global and local sizes, with a whole number of groups on each axis.
A failed enqueue can leave earlier commands in flight. Serialize access to a device
and its mutable bindings. Use `finish()` to drain the queue.

Typed buffer counts and offsets are in elements. Raw buffer operations use bytes.
`write` and `read` block. `copy`, `fill` and `enqueue` queue work in order.
For `write_async` or `read_async`, keep the host memory alive and untouched until
completion. Wait on the returned event or finish the queue before reusing that
memory. Reset an event before passing it as an output again. Releasing an event
does not wait. With `open(index, true)`, `duration_ns` reports a completed command's
device time. A sequence event covers the final kernel.

After a build failure, call `code.build_log(nullptr, 0, &bytes)` to size the log,
then `code.build_log(text, bytes)` and `code.reset()` before rebuilding. Device
statistics accumulate allocations, bytes and dispatches until reset. The blocking
call count covers synchronous transfers and explicit queue finishes. Separate
event waits and driver-internal allocations are outside these counters.

### Compilation and freestanding startup

Chef compiles the host C++ and links the OpenCL loader. The kernel string stays
in the executable as data. Both `device::build` and `compute_plan::prepare`
pass source to `clCreateProgramWithSource`. The selected driver's
[`clBuildProgram`](https://registry.khronos.org/OpenCL/specs/unified/html/OpenCL_API.html#clBuildProgram)
runs synchronously. Pass `"-cl-std=CL1.2"` as the third argument to
`device::build` to choose that language version. A null option string uses the
driver defaults. Create kernels once, set arguments and enqueue each NDRange
on the device queue. Replay reuses the built program.

For a real ICD with Micron startup, run the following from the Micron root.
Use the same definition for the startup and application translation units.

```sh
chef stats
chef build --wait app.cpp -k --start ./start -i . --std c++23 --lib OpenCL --def MICRON_USE_LOADER_TLS=1 -O2 --no-lto -o bin/app
RUSTICL_ENABLE=radeonsi chef batch --wait duckfiles/opencl_freestanding.duck
```

This configuration uses a freestanding C++ host with a dynamic ELF interpreter.
The system ICD brings in libc and vendor drivers. By default Micron installs its
own thread pointer. Replacing the interpreter's TLS can crash a shared library
as early as device enumeration. `MICRON_USE_LOADER_TLS` preserves the
interpreter's main-thread TLS when Linux supplies a nonzero `AT_BASE`.
Keep ICD calls, including object destruction, on the main thread. Micron-created
workers still receive only the executable TLS template. Micron controls process
exit, so release driver resources before returning from `main`. This mode is
incompatible with `MICRON_ENABLE_ATTACH`. Static executables keep Micron's TLS
setup. A fully static application must supply the OpenCL entry points it uses.
The loader fixture below supplies its own.

For a device-specific binary, first call `code.binary(nullptr, 0, &bytes)`,
then `code.binary(data, bytes)` with a caller-owned `u8` buffer.
Use `dev.build_binary(other, data, bytes)` to load it for a compatible device
and driver. Keep the original build options or pass null to reuse them.
The application owns any cache and should rebuild from source when the driver
rejects an old binary. For a supported intermediate language, pass the bytes
and either `cl::api::clCreateProgramWithIL` or the resolved KHR entry point to
`dev.build_il`. Both paths still call `clBuildProgram`.

### Raw commands and extensions

Use `cl::api` for raw calls and types, `cl::api::value` for lowercase constants
and `cl::api::extensions` for registry names and revisions. Host vectors such
as `cl::api::cl_float3` expose `.s[]` and use four lanes of storage for a
three-component vector. The native device, context, queue and object handles
are borrowed. Keep the owning wrappers alive, leave reference counts alone
and change tracked kernel arguments through `set`.

The following lookup works with a device opened as `dev`. Include
`<micron/vector/vector.hpp>` for this storage choice.

```cpp
cl::extensions names;
usize bytes{};
if ( i32 e = names.load(dev.native_device(), nullptr, 0, &bytes) ) return e;
micron::vector<char, micron::allocator_serial<>, false> storage(bytes, char{});
if ( i32 e = names.load(dev.native_device(), storage.data(), bytes) ) return e;
auto create_il = names.resolve(cl::api::clCreateProgramWithILKHR);
```

Keep the storage unchanged until the last lookup. `device_supports` and
`platform_supports` check whole tokens, including vendor names outside the
registry. This also covers the embedded profile feature strings
`cles_khr_int64` and `cles_khr_2d_image_array_writes`. `device_revision` and
`platform_revision` return zero for unknown revisions.

`resolve` and `resolve_platform` check their respective advertisements and use
the selected platform's function lookup. A null result means the call is
unavailable. Provisional commands require the pinned revision and the
stable command-buffer interface requires a reported 1.x revision.
`clSetKernelArgDevicePointerEXT` requires a 1.x revision of at least 1.0.2.
This avoids calling earlier incompatible signatures. Interop declarations use opaque
foreign handles. Loader and layer exports may require their own provider.

### Verification

From the Micron root run the loader checks and the live driver checks separately.

```sh
chef stats
chef batch --wait duckfiles/opencl_loader.duck
chef batch --wait duckfiles/opencl_device.duck
RUSTICL_ENABLE=radeonsi chef batch --wait duckfiles/opencl_gpu.duck
```

The loader fixture needs no OpenCL installation. It exercises allocation failures,
cleanup, extension lookup, incompatible revisions and replay on amd64, i386,
ARMv7 and AArch64. Its freestanding allocation check isolates sequence replay
from the driver's own allocations.

The live recipe requires at least one usable adapter and intentionally builds
an invalid program to test the compiler log. It checks device allocation and
transfer counts, reloads a program binary and passes a vector argument. It
also checks the raw image API on devices with image support and executes a
small SPIR-V kernel on 64-bit devices advertising `cl_khr_il_program`. The GPU
recipe requires a GPU flag. The environment setting above enables Mesa's
Radeon driver on this host. Check the printed adapter names on other systems.

For the optional host ABI comparison, install the OpenCL 3.1 C headers and
i386 multilib, then run the following commands. The first command verifies the
registry digest and the generated header, then writes the SDK assertions into
`bin/`. Omit `--download` for an existing `references/opencl/cl.xml`. To regenerate
the binding after a deliberate update, omit `--check`.

```sh
python3 tools/gen_opencl.py --download --check --sdk-test
chef batch --wait duckfiles/opencl_sdk.duck
```

GCC and Clang compare signatures, scalar and vector layout, record members and
constant types and values with the installed SDK. Extension comparisons cover
the declarations present in that SDK. Device conformance testing uses the
[Khronos CTS](https://github.com/KhronosGroup/OpenCL-CTS).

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
