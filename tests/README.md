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
Select the index explicitly. Long names and driver strings retain the first
255 bytes followed by a NUL. The existing synchronous `compute_plan` keeps
its four-buffer interface and boolean results.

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

For custom source, include `-cl-kernel-arg-info` in the build options to
let the wrapper check buffer, local-memory and by-value arguments before
their first binding. The GPU plans request this information automatically
and retry without it if the compiler rejects the option. When metadata is
unavailable, the first successful binding establishes the argument kind.
Match the kernel signature yourself, including signedness, vector widths
and storage types. A scalar and a memory handle can have the same size.
`kernel::release_buffers()` preserves scalar and local arguments.
`kernel::release_arguments()` requires a fresh binding of every slot and
returns the whole dynamic local-memory budget for reuse.

For a real ICD with Micron startup, run the following from the Micron root.
Use the same definition for the startup and application translation units.

```sh
chef stats
chef build --wait app.cpp -k --start ./start -i . --std c++23 --lib OpenCL --def MICRON_USE_LOADER_TLS=1 -O2 --no-lto -o bin/app
RUSTICL_ENABLE=radeonsi chef batch --wait duckfiles/opencl_freestanding.duck
```

This configuration uses a freestanding C++ host with a dynamic ELF interpreter.
The standalone Duck in this checkout defines `MICRON_USE_LOADER_TLS=1`
automatically for dynamic freestanding OpenCL links. Keep the explicit
definition in recipes shared with other versions of Duck or Chef.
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
Mutable and multi-device command-buffer lookups also check the revision of
the base command-buffer extension. The two ICD 2.0 dispatch commands require
a reported 2.x revision of `cl_khr_icd`.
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
i386 multilib. Install the libva development headers to include Intel VA-API
sharing declarations. Run the following commands. The first command verifies the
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

### Checking an NVIDIA, Intel or AMD GPU on Linux

The host uses the Linux OpenCL loader. The built-in kernels are compiled
from OpenCL C 1.2 source on the selected device. Use the vendor's OpenCL
driver or a compatible Mesa driver and check `clinfo -l`. A CPU device can
pass the ordinary device tests. The following recipes require a GPU and
print its name. Run them separately for each driver on a multi-GPU machine.

```sh
for suite in opencl_gpu gpu gpu_math gpu_extensions gpu_parallel; do
  bin/duck batch "duckfiles/$suite.duck" || exit 1
done
```

With the Linux ocl-icd loader, set `OCL_ICD_VENDORS` to the desired ICD
file under `/etc/OpenCL/vendors/` before running the loop. Use the file
installed on that system. For Mesa's Radeon driver also set
`RUSTICL_ENABLE=radeonsi` when needed. The algorithm suites use the first
available GPU with a compiler. The loader's index can change when a driver
is added or removed.

The default plan width is 128. Choose a power of two from 2 through 256
that fits the work-group and local-memory limits of the device and kernel.
Check `dev.info().limits.fp64` before using double precision. Some kernels
also use 64-bit integers and 32-bit atomics, which can be optional on
embedded profiles. Native device binaries are specific to a device and
driver. Offline SPIR64 LLVM bitcode, SPIR-V and vendor binaries are
different formats. Use source builds for the portable path.

### GPU algorithms

Include [parallel/gpu/algo.hpp](../src/parallel/gpu/algo.hpp) for resident
buffers or [algorithm/gpu/algorithm.hpp](../src/algorithm/gpu/algorithm.hpp)
for contiguous host containers. Both use the selected device and return the
OpenCL status. The host interface accepts Micron vectors, aggregate arrays and
raw slices over existing storage. Size the output before calling. The workspace
queues uploads, reuses staging buffers and returns after the result is available.
It waits for every submitted upload even on an early exit and propagates upload
errors. Scalar results can refer to an input element. Keep counts outside the
reserved output prefix for compaction, partition and multiset operations.
The host wrappers return `cl::copy_overlap` before submission if these overlap.
A host `quickselect` result may refer to the kth element or to storage outside
the array.

```cpp
#include <micron/algorithm/gpu/algorithm.hpp>

namespace host = micron::gpu;

i32 squares(micron::cl::device &dev, u64 &total)
{
  host::workspace<u32> ws(dev);
  micron::aggregate_array<u32, 3> input{2, 3, 4}, output{};
  if (i32 e = host::transform<"x * x">(ws, input, output)) return e;
  return host::sum(ws, output, total);
}
```

For a pipeline, keep intermediates on the device. The following version
uploads three values once and downloads only the 64-bit total of 29.

```cpp
#include <micron/parallel/gpu/algo.hpp>

namespace gpu = micron::parallel::gpu;

i32 resident_squares(micron::cl::device &dev, u64 &total)
{
  gpu::plan<u32> work(dev);
  gpu::buffer<u32> values;
  const u32 input[]{2, 3, 4};
  if (i32 e = values.allocate(dev, 3)) return e;
  if (i32 e = values.write(dev, input, 3)) return e;
  if (i32 e = gpu::for_each<"x * x">(work, values, 3)) return e;
  return gpu::sum(work, values, 3, total);
}
```

Open the device before constructing the plan or workspace. Use one per
submitting thread. Keep it across calls for lazy program compilation, cached
kernels and shared scratch. Use `reset()` to release the cached resources before
reusing it with a reopened device. After a compiler failure use
`work.build_log(buf, sizeof(buf))` or `ws.work.build_log`. Resident range
operations enqueue on the in-order queue. Read a buffer or call `dev.finish()`
to wait. Scalar queries and compaction read back the result before returning.
When a plan needs a new scratch buffer of at most 16 bytes, it tries
`dev.allocate_host(buffer, bytes)` for host-accessible read-write storage
and falls back to ordinary device allocation. It reuses larger existing
buffers without reallocating.

Both layers support `i32`, `u32`, `i64`, `u64`, `float` and `double`, including
Micron's corresponding floating types. Double kernels require fp64. A plan's
second template argument is the power-of-two group width from 2 through 256,
default 128. It must fit the device and kernel limits. Lengths are in elements
up to `gpu::max_count` (2³¹ − 1). The resident `set_n`, `zero_n` and `swap_n`
use bytes, as in the CPU parallel memory header.

Allocate device buffers in the same context as the plan. Nonempty inputs
need kernel read access, outputs need write access and in-place operations
and intermediates need both. Access checks return `cl::invalid_operation`
for incompatible flags and `cl::invalid_context` for foreign storage.
Use `plan.read`, `plan.write` and `plan.update` for the corresponding checks
on custom operations. The plan releases its kernel argument references after
each launch. Queued work retains the buffers it uses until completion.

| Family | Contract |
|---|---|
| `generate`, `transform`, `for_each` | Pass a trusted OpenCL C expression as a fixed string template argument. It can use the index `i`, element type `T`, and optional scalar parameters `a` and `b` (default zero). Unary maps add `x` and binary maps add `x` and `y`. For example, `gpu::transform<"a*x+y">(work, x, y, out, n, 3)` fuses a multiply and add into one dispatch. Keep expressions pure and element-local. Avoid undefined behavior such as signed overflow in custom expressions. |
| Arithmetic, math and movement | Named functions update the input in place. Floating math uses OpenCL built-ins. Integer arithmetic wraps at element width. Integer division by zero and negative integer exponents return an error. Shifts zero vacated elements. Rotations wrap. |
| `sum`, `reduce`, `inner_product`, means and extrema | Integer accumulators use signed or unsigned 64-bit results modulo 2⁶⁴. Floating reductions use the input precision and a parallel tree order. Arithmetic means use two-word integer totals for 64-bit inputs. Floating means track the binary exponent separately so intermediate sums or reciprocals can exceed the input range. Use `reduction::sum` or `reduction::product` with an explicit seed. Geometric and harmonic means use floating inputs. Use nonnegative inputs for the logarithmic geometric mean. Empty unseeded results are zero. |
| Search, counts and comparisons | Indices are zero based. A miss returns the input length. Extrema select the first tie. Floating predicates distinguish subnormal values even when the device flushes them to zero during arithmetic. Signed zeros compare equal. NaNs compare unequal in predicates and sort last in `is_sorted`. `find_if`, `count_if`, quantifiers and filters take a template `predicate` of `eq`, `ne`, `lt`, `le`, `gt` or `ge` and a runtime comparison value. Host binary maps, dot products and mismatch require equal lengths. |
| Scans and differences | Inclusive and exclusive sums produce N values. `scanl` also emits the seed at index zero and needs N + 1 slots even on empty input. In-place prefixes and adjacent differences are supported. Floating additive scans use compensated tile summaries. Rounding can differ from a sequential scan. |
| `filter`, `where` and `unique` | Reserve N output slots. Only the stable prefix of the returned length is written. Unique collapses adjacent equal values. Resident input and output buffers must be distinct. |
| `sort`, `stable` and `merge` | Ascending stable merge sort preserves signed-zero ties and places NaNs last. Two-range merge requires sorted inputs and a distinct resident destination large enough for both. |

Run these commands from the checkout root with Chef running. The device suite
uses the first available compiler-capable adapter and includes Clang, GCC
sanitizers and freestanding startup. The hardware suite and benchmark
specifically select a GPU. The two compiler-error probes are deliberate.
The [invariant tests](rigor/gpu_invariants.cpp) cover group widths 2 through
256 where supported. To select a CPU OpenCL runtime on Linux with the ICD
loader, set `OCL_ICD_VENDORS=/etc/OpenCL/vendors/pocl.icd` for the device
suite. Adjust the path for the installed driver. CPU OpenCL runs with
sufficient memory cover 2²⁶-element normalization and 2²⁵-term products
at group width two, plus 2²⁴ scalar matrix batches. Hardware runs retain
smaller tests of all three operations.

```sh
POCL_MAX_PTHREAD_COUNT=4 chef batch --wait duckfiles/gpu_device.duck
RUSTICL_ENABLE=radeonsi chef batch --wait duckfiles/gpu.duck
chef batch --wait duckfiles/gpu_bench.duck
RUSTICL_ENABLE=radeonsi taskset -c 0,8 bin/benches/gpu_bench > bin/gpu.json
```

The [benchmark baseline](../benches/results/gpu_baseline.json) compares
resident calls, `host.` round trips and selected `cpu.` Micron algorithms.
Each row reports wall time through completion. The first call may include
compilation and allocation. Two calls precede the 11 timed samples used for
the minimum, median and 90th percentile. Input restoration is outside the
timed interval. The final sample supplies the per-call device counters.
`batch16.` rows time 16 consecutive operations with one queue finish. Divide
by 16 for amortized latency. Driver caches, transfer costs and host scheduling
affect the results, especially on short inputs.

The `shared` cases use two views of the same input. A single upload serves
both operands. Comparisons still run on the device so NaNs keep their usual
semantics. The 16,777,219-element cases exercise multiple levels of tile sums
and an incomplete final tile. The `filter` and `where` thresholds retain
about 50% and 10% of the input. The two extreme cases retain all or none.

On 1,048,576 `u32` elements the resident transform took 0.13 ms.
Uploading two 4 MiB inputs and downloading 4 MiB of output brought the
host call to 3.51 ms. Sharing the inputs cut that to 2.41 ms.
Micron’s CPU transform took 0.84 ms. For 16 successive updates,
fusing `x*a+b` cut dispatches from 32 to 16 and reduced the batch time
from 0.93 ms to 0.60 ms.

The 16,777,219-element scan fell from 1.29 ms to 0.99 ms. Compaction
depends on selectivity. Keeping no elements cut the median from 756 µs
to 530 µs. Keeping about 10% increased it from 778 µs to 815 µs. A tile
that keeps some of its elements still needs per-lane offsets, while empty
and full tiles can skip that step.

### GPU math

These headers use the [GPU algorithm plan](#gpu-algorithms) and Micron's
OpenCL 1.2 queue. Include just the modules you use. Each function returns an
OpenCL status. The resident operations enqueue work on the selected device.
Read a result or call `dev.finish()` before timing completion. The scalar
queries, CSR upload and host matrix calls wait for their results.

| Header under `src/math` | Namespace under `micron::math` | Operations |
|---|---|---|
| [blas/gpu/blas.hpp](../src/math/blas/gpu/blas.hpp) | `blas::gpu` | `scal`, `axpy`, `axpby`, `dot`, `asum`, scaled `nrm2`, `gemv<Transpose>`, `ger` and `gemm` |
| [gemm/gpu/gemm.hpp](../src/math/gemm/gpu/gemm.hpp) | `gemm::gpu` | Tiled `gemm<TransA, TransB>` with independent transpose flags and partial tiles |
| [matrix/gpu/matrix.hpp](../src/math/matrix/gpu/matrix.hpp) | `matrix::gpu` | `add`, `subtract`, `hadamard` and tiled `transpose` |
| [matrix/gpu/host.hpp](../src/math/matrix/gpu/host.hpp) | `matrix::gpu` | Host overloads of the matrix operations and `matmul<TransA, TransB>` for `mat`, `dynmat` and `row_view` |
| [linalg/gpu/ops.hpp](../src/math/linalg/gpu/ops.hpp) | `linalg::gpu` | `outer`, `lerp`, `hadamard`, `transpose` and row-wise `normalize`, `project`, `reflect` |
| [sparse/gpu/product.hpp](../src/math/sparse/gpu/product.hpp) | `sparse::gpu` | `device_csr<T>`, `spmv` and `spmm` with dense right-hand sides |

Use real 32-bit or 64-bit floating-point values. The device needs fp64 for
double kernels. Dense views borrow a device buffer and take the physical row
count, column count and optional leading dimension in elements. The default
stride is the column count. The span through the final element must fit the
buffer and `parallel::gpu::max_count`. Vector inputs use unit stride. Allocate
the output before calling. The host workspace reuses its staging buffers and
preserves the gaps in padded rows.

The first example multiplies host matrices. The second takes two resident
inputs and an output buffer of at least eight floats. The two kernels share
the queue and the product stays on the device.

```cpp
#include <micron/math/blas/gpu/blas.hpp>
#include <micron/math/linalg/gpu/ops.hpp>
#include <micron/math/matrix/dynmat.hpp>
#include <micron/math/matrix/gpu/host.hpp>

namespace mx = micron::math::matrix::gpu;
namespace la = micron::math::linalg::gpu;

i32 product(mx::workspace<float> &ws)
{
  micron::math::dynmat<float> a(2, 3, 1), b(3, 4, 2), c(2, 4, 0);
  return mx::matmul(ws, a, b, c);
}

i32 unit_rows(mx::plan<float> &p, mx::buffer<float> &a,
              mx::buffer<float> &b, mx::buffer<float> &c)
{
  mx::view left(a, 2, 3), right(b, 3, 4), out(c, 2, 4);
  if (i32 e = micron::math::blas::gpu::gemm(p, left, right, out)) return e;
  return la::normalize(p, out, out);
}
```

- GEMM computes `C = alpha * op(A) * op(B) + beta * C`. The transpose
  flags default to false, alpha to one and beta to zero. GEMV, SpMV and
  SpMM use the same coefficient convention. For products with zero beta the
  previous output values are unnecessary. `axpy`, `axpby` and `axpby_batched`
  skip zero-weight terms, even for NaN operands. A zero `scal` factor clears
  the vector. Long products use bounded partial sums and may reserve scratch
  and submit additional reductions. Floating-point reduction order
  and fused arithmetic can change the last bits relative to CPU results.
- Use distinct resident outputs for transpose, outer products and dense or
  sparse matrix products. Elementwise and row-wise operations support
  in-place output with matching dimensions and stride. Normalization scales
  finite inputs before squaring and preserves zero rows. Project onto a
  nonzero direction and supply unit normals for reflection. Projection
  rescales directions before squaring. `lerp` preserves both endpoints and
  handles opposite-sign inputs without forming an overflowing difference.
- Create a `sparse::gpu::device_csr<T>` and call `upload(plan, host)` with
  a `sparse::csr<T, u32>`. Upload validates offsets and column bounds.
  Rows may be empty, unsorted or contain repeated columns. Reuse the
  uploaded matrix with `spmv(plan, matrix, x, y)` or
  `spmm(plan, matrix, x_view, y_view)`. Upload again after editing the host
  matrix. Use `reset()` to release the device buffers.

Run the hardware tests, device tests and pinned benchmark with Chef running.

```sh
RUSTICL_ENABLE=radeonsi chef batch --wait duckfiles/gpu_math.duck
POCL_MAX_PTHREAD_COUNT=4 chef batch --wait duckfiles/gpu_math_device.duck
chef batch --wait duckfiles/gpu_math_bench.duck
RUSTICL_ENABLE=radeonsi taskset -c 0,8 bin/benches/gpu_math_bench > bin/gpu_math.json
```

The [math baseline](../benches/results/gpu_math_baseline.json) reports
first-call time and 11 warmed samples after two initial calls. Each row
includes dispatches, transfers, allocations and blocking device calls for
the last sample. The `ops` column gives a nominal arithmetic count, with a
multiply-add counted as two operations. GEMM multiplies M × K by K × N.
For SpMM, K is the sparse column count and N the number of dense columns.
`sparse.upload` measures validation and transfer of the CSR arrays.
`sparse.spmv.roundtrip` reuses that matrix and includes both vector transfers.
The `batch16.` rows time 16 dispatches and one finish. The 31-column
sparse case includes two padding elements per row and a partial vector
at the right edge.

For 1024 × 1024 single-precision matrices, resident GEMM without
transposes went from 0.78 ms to 0.68 ms. The optimized host call took
3.95 ms including transfers. Micron’s CPU implementation took 110.44 ms.
At 64 × 64 the CPU took 9.76 µs and the resident GPU call took
123.91 µs. For the padded 31-column sparse product, the median went
from 0.40 ms to 0.23 ms.

### OpenCL compute extensions

Include [math/compute/gpu.hpp](../src/math/compute/gpu.hpp) for the complete
GPU API, or [math/compute/device.hpp](../src/math/compute/device.hpp) for
shared buffer, plan and view types. The CPU graph remains available through
`math/compute.hpp`. These GPU operations use explicit OpenCL queues.
`compute::gpu::batch_view(data, count, rows, cols, ld, stride)` borrows a
buffer. The last two arguments default to `cols` and `rows * ld` and count
elements. Batches must be disjoint. A batched vector has one row.
Use the same layout for an in-place operation. A nonzero beta on matrix
products requires a readable and writable destination. A zero beta permits
a write-only destination.

| Header under `src/math` | Operations and layout |
|---|---|
| [blas/gpu/level3.hpp](../src/math/blas/gpu/level3.hpp) | Real `syrk`, `syr2k`, `symm`, `trmm`, `trsm` with Micron BLAS transpose, side, triangle and diagonal tags. Triangular operations overwrite B. |
| [blas/gpu/batched.hpp](../src/math/blas/gpu/batched.hpp) | `gemm_batched`, `ger_batched`, `axpby_batched` and one device result per `dot_batched` input pair. |
| [blas/gpu/mixed.hpp](../src/math/blas/gpu/mixed.hpp) | `gemm_row` widens FP16, BF16 or real inputs to the plan type. `gemm_i8_row` accepts signed zero points and checks the worst-case accumulator bound for i32 or i64. Use single-batch views for both. `quantize_i8` rounds ties to even before adding the zero point. |
| [linalg/gpu/spd.hpp](../src/math/linalg/gpu/spd.hpp) | `chol`, `chol_solve`, `inv_sympd`, `log_det_sympd`. Factorization reads the lower triangle. Check the returned `spd` flag before using the factor. A failed factorization leaves the inverse output untouched. |
| [sparse/gpu/product.hpp](../src/math/sparse/gpu/product.hpp) | `device_csc<T>` accepts `csc<T, u32>`. `spmv_transposed` uses its uploaded columns. `spmv` and `spmm` cache a row representation on first use, preserving the original column order and duplicate order. `spgemm` produces another device CSC with sorted row indices. Call `download` for a host copy. |
| [fft/gpu/fft.hpp](../src/math/fft/gpu/fft.hpp) | Reuse an `fft::gpu::workspace<T>` for 1-D `transform`, `ifft`, `rfft` and `irfft`. Real transforms use `n/2 + 1` complex bins per batch. Non-power-of-two lengths use Bluestein convolution. The padded length times the batch count must fit `max_count`. |
| [fft/gpu/convolution.hpp](../src/math/fft/gpu/convolution.hpp) | Prepare a real kernel once with a CPU convolution descriptor. Reuse `execute` for full, same, valid or circular convolution and correlation. |
| [activation/gpu/activation.hpp](../src/math/activation/gpu/activation.hpp) | Scalar activations over resident buffers, including exact and approximate GELU, SiLU, Mish, sigmoid and a fused column bias plus GELU. |
| [quants/gpu/tensors.hpp](../src/math/quants/gpu/tensors.hpp) | Batched arithmetic, row sums, means, maxima, softmax, log-softmax and layer normalization. The buffer overload of `softmax` normalizes one flat range. |
| [statistics/gpu/statistics.hpp](../src/math/statistics/gpu/statistics.hpp) | `central_moments` and `moments` return Micron's sample and paired statistics with variance, covariance and correlation methods. Empty or nonfinite samples have count zero. `histogram` and `bincount` write u64 device counts. |
| [integrate/gpu/samples.hpp](../src/math/integrate/gpu/samples.hpp) | Trapezoid and Simpson totals and cumulative integrals on regular or irregular samples. Cumulative output may reuse an input. |
| [splines/gpu/batch.hpp](../src/math/splines/gpu/batch.hpp) | Upload a nearest, linear, cubic or degree 1–16 B-spline snapshot. Evaluate device queries and cubic derivatives. Upload again when coefficients change. |

`chol`, `inv_sympd` and `log_det_sympd` accept a final nonnegative finite
relative tolerance. Each finite pivot must exceed the tolerance times the
absolute original diagonal entry. The default is four times machine epsilon.
This helps reject small positive residuals from rounding on singular inputs.
Very ill-conditioned positive definite matrices may also fail this test.
Pass zero to test only for strictly positive finite computed pivots.
The flag describes numerical success and does not certify exact rank.
On failure, discard the factor. The log determinant returns zero and the
inverse operation leaves its destination untouched.

`row_max` retains a leading NaN and ignores later NaNs. Softmax and
log-softmax propagate any NaN to the whole row. Positive infinities
share the mass equally. Negative infinities receive zero probability and
negative infinite log probability, including rows of only negative
infinities. Row means and layer normalization use power-of-two scaling.
For finite endpoints, histogram bins use half-open intervals.

Call `reset()` on FFT workspaces and convolution plans after reopening the
device. This discards cached device data. Prepare convolution kernels again
before use. The FFT workspace checks the requested mode and direction.

The factorization status, scalar queries, uploads and downloads synchronize
with the queue. Sparse multiplication reads the structural count before
reserving its output and enqueuing the numeric pass. Its scratch space
includes two u32 values per 32-row block of each output column plus scan
storage. Shapes that exceed the index or scratch limit return an error.
Finish the queue before measuring any work enqueued after a status read.

```cpp
#include <micron/math/compute/gpu.hpp>

namespace cg = micron::math::compute::gpu;

i32 scores(cg::plan<float> &p, cg::buffer<float> &x, cg::buffer<float> &weights,
           cg::buffer<float> &bias, cg::buffer<float> &out)
{
  cg::view a(x, 32, 256), b(weights, 256, 64), c(out, 32, 64);
  if (i32 e = micron::math::blas::gpu::gemm(p, a, b, c)) return e;
  if (i32 e = micron::math::activation::gpu::bias_gelu(p, out, bias, out, 32, 64)) return e;
  cg::batch_view rows(out, 1, 32, 64);
  return micron::math::quants::gpu::softmax(p, rows, rows);
}
```

[parallel/gpu/algo.hpp](../src/parallel/gpu/algo.hpp) includes four more
families of resident algorithms.

* [Reductions](../src/parallel/gpu/reduce.hpp) accept trusted compile-time
  OpenCL expressions. For example, `transform_reduce<"x*x", "a+b">(p, x, n, 0, out)`
  writes a sum of squares to a host scalar or a one-element device buffer.
  The combine operation must be associative. The tree preserves input order.
  Built-in `binary_op` values are `add`, `multiply`, `minimum`, `maximum`,
  `bit_and`, `bit_or` and `bit_xor`. The bitwise forms require integers.
  Floating `minimum` and `maximum` prefer numbers over NaNs, distinguish
  subnormal values and keep the first tie, including signed zeros.
  Integer add and multiply wrap at element width, including the simple
  string expressions `"a+b"` and `"a*b"`. Custom expressions and projections
  must avoid undefined behavior.
* [Scans](../src/parallel/gpu/scans.hpp) accept the same combine expressions.
  Segmented scans restart with the initial value at index zero and at each
  nonzero u32 head flag. Both ordinary and segmented scans accept `binary_op`.
* [Ordered operations](../src/parallel/gpu/ordered.hpp) handle batches of
  lower and upper bounds, equal ranges and membership queries over sorted
  data. Stable `partition_copy` takes two disjoint full-size outputs and
  returns the selected count on the host or device.
* [Sorts](../src/parallel/gpu/sorts.hpp) include integer radix, stable
  `radix_by_key` with u32 payloads and adaptive counting sort. Counting
  reads the range and falls back to radix for sparse keys. Integer radix
  projections can use a different width or signedness from their input up to
  64 bits.

Run the hardware and CPU OpenCL tests with Chef. The benchmark runner
uses the binaries from the Chef recipe, pins each run to the selected CPUs
and checks that the device and counters stay consistent.

```sh
RUSTICL_ENABLE=radeonsi chef batch --wait duckfiles/gpu_extensions.duck
POCL_MAX_PTHREAD_COUNT=4 chef batch --wait duckfiles/gpu_extensions_device.duck
chef batch parallel --wait --nice 1 duckfiles/gpu_extensions_bench.duck
RUSTICL_ENABLE=radeonsi python3 scripts/bench_gpu_extensions.py --cpus 0,7,8,15
```

The [extension baseline](../benches/results/gpu_extensions_baseline.json)
takes the median of three runs of each benchmark. Each run records the
first call, performs a second warm-up and times eleven more calls. Each
row reports minimum, median and p90 wall times in nanoseconds, plus
device dispatches, transfers, fills, allocations and blocking calls.
`m`, `n` and `k` describe each suite's workload. For example, the FFT rows
give batches, length and filter length. Sparse product rows give rows,
columns and entries per input column. An `ops` value of zero means that
no nominal operation count was assigned. Rows prefixed with `cpu.` time
host references.

The following Radeon RX 7600 XT measurements compare development builds
immediately before and after individual changes. Each entry is the median
of the warmed medians in alternating runs. All times are in microseconds.
The baseline above is a separate sweep of the combined build.

| Workload | Paired runs | Before | After |
|---|---:|---:|---:|
| Triangular solve, 1024 × 1024 | 5 | 22,755 | 3,104 |
| Cholesky, 512 × 512 | 5 | 4,473 | 2,574 |
| SPD solve, 64 × 64 | 5 | 149 | 177 |
| 16,384 products of 8 × 8 matrices | 5 | 386 | 121 |
| Signed int8 GEMM, 1024 × 1024, i64 accumulation | 3 | 8,603 | 3,851 |
| Complex FFT, 16 batches of 16,384 | 6 | 216 | 174 |
| Convolution, same batch, 127 taps | 6 | 637 | 383 |
| B-spline, 1,048,576 queries | 6 | 374 | 187 |
| Cumulative Simpson, 1,048,576 samples | 6 | 200 | 179 |
| Softmax, 131,072 rows of 8 | 3 | 918 | 184 |
| Softmax, one row of 1,048,576 | 3 | 10,849 | 166 |
| Sum of squares, 8,388,608 values, device output | 5 | 156 | 208 |
| Segmented sum, 1,048,576 values, heads every 17 | 5 | 332 | 191 |
| Lower bound, 1,048,576 random queries and values | 5 | 2,804 | 2,198 |
| Radix sort, 1,048,576 full-width u32 values | 5 | 1,554 | 1,266 |

The longer final reduction saved a launch for small partial arrays but
slowed the largest unary reduction. At that size a separate square and sum
took 514 µs. For full-width random u32 keys the existing merge sort took
786 µs. Counting sort was faster for dense 8-bit keys. Use the first-call
column when kernels run only once, especially for the separate central
and paired moment programs.

### GPU ordered ranges and selection

Use [parallel/gpu/algo.hpp](../src/parallel/gpu/algo.hpp) for device buffers.
The [host wrappers](../src/algorithm/gpu/algorithm.hpp) accept Micron containers
through a reusable `micron::gpu::workspace<T>`. Both interfaces return an OpenCL
status. They are also available through `math/compute/gpu.hpp`.

| Operation | Contract |
|---|---|
| `set_union`, `set_symmetric_difference` | Provide a disjoint output of at least `na + nb` elements. |
| `set_intersection`, `set_difference` | Reserve `min(na, nb)` and `na` elements respectively. Only the returned prefix is written. |
| `includes`, `lexicographical_compare` | Return a host boolean. Inclusion checks multiplicity. Lexicographical comparison also accepts unsorted ranges. |
| `merge_by_key` | Supply two sorted key buffers with matching u32 tag buffers. The two outputs must be disjoint from each other and the inputs. Equal keys from the left precede equal keys from the right. |
| `partition<P>` | Keep both sides stable, either in place or in a separate full-size output. Return the number satisfying `P`. |
| `partition_point<P>`, `is_partitioned<P>` | The first finds the split in a partitioned range. The second checks the precondition and returns a host boolean. |
| `next_permutation`, `prev_permutation` | Mutate in place. A false result means the range wrapped around or had fewer than two elements. |
| `partial_sort_copy`, `top_k` | Write the smallest k in ascending order or the largest k in descending order. Use separate input and output buffers. |
| `partial_sort`, `nth_element`, `quickselect` | Work in place. The first sorts the smallest k. The others position the zero-based kth element and `quickselect` also reads it back. The remaining elements stay in the array. |

Multiset inputs must be ascending. The four set operations require the combined
length to fit `gpu::max_count` and the scratch size in bytes to fit `usize`.
The comparison order matches stable GPU sort,
including equal signed zeros, preserved subnormal bits and NaNs last. Matching
occurrences come from the left. Set and partition counts take either a host
`usize` or a separate one-element `buffer<u32>`. Permutations similarly accept
a host `bool` or a device flag. Device results avoid a blocking read.
Selection counts can range from zero to n inclusive. An index must be below n.

```cpp
#include <micron/parallel/gpu/algo.hpp>

namespace gpu = micron::parallel::gpu;

i32
common(gpu::plan<u32> &p, const gpu::buffer<u32> &a, const gpu::buffer<u32> &b,
       gpu::buffer<u32> &out, gpu::buffer<u32> &count, usize na, usize nb)
{
  return gpu::set_intersection(p, a, b, out, na, nb, count);
}
```

The [multiset tests](rigor/gpu_sets.cpp) compare against Micron's CPU algorithms,
including duplicate runs across workgroups. The [selection tests](rigor/gpu_select.cpp)
check the exact bits of the selected values and the full output permutation.
The [permutation tests](rigor/gpu_permutation.cpp) cover short and long suffixes,
wraparound and pivots that cross group boundaries.

```sh
RUSTICL_ENABLE=radeonsi chef batch --wait duckfiles/gpu_parallel.duck
POCL_MAX_PTHREAD_COUNT=4 chef batch --wait duckfiles/gpu_parallel_device.duck
chef batch parallel --wait --nice 1 duckfiles/gpu_parallel_bench.duck
RUSTICL_ENABLE=radeonsi python3 scripts/bench_gpu_extensions.py --suite gpu_parallel --cpus 0,7,8,15
```

The [parallel baseline](../benches/results/gpu_parallel_baseline.json) covers
382 cases with the same three-run protocol as the extension sweep. For sets,
`m` and `n` are input lengths and `k` is the duplicate run length. Selection uses
`m` input elements and keeps `k`. The host rows include transfers.

These separate measurements use five alternating runs of each development
build on the Radeon RX 7600 XT. All entries use 1,048,576 u32 elements per
input and report the median of the warmed medians in microseconds.

| Workload | Initial | Optimized |
|---|---:|---:|
| Tagged merge, distinct keys | 462 | 372 |
| Union, runs of 4,096 equal keys | 790 | 468 |
| Intersection, distinct keys | 577 | 373 |
| Difference, distinct keys | 579 | 387 |
| Symmetric difference, runs of 4,096 | 790 | 512 |
| Largest 17, device output | 311 | 240 |
| Smallest 17, device output | 303 | 230 |
| In-place partial sort, 131,072 values retained | 967 | 771 |
| Next permutation, full reversal | 5,319 | 185 |
| Next permutation, short suffix | 104 | 154 |

Four positions share a merge search. This reduces the set sweep from five
dispatches to three at this size. Small selections retain candidates per
tile, reducing top-17 from twelve dispatches to four. Large permutations use
separate pivot and reversal passes. That improves full reversals and costs
an additional 50 µs for the short suffix in this test.

### Comparing GPU builds

The [paired measurements](../benches/results/gpu_sweep.json) compare the
same two benchmark programs built against revision `822a13a0` and the
optimized headers. Each of seven pairs runs both versions on the Radeon
RX 7600 XT with CPU affinity set to `0,7,8,15`. The order reverses after
each pair. The [runner](../scripts/bench_gpu.py) checks adapter and driver
identity, case order, timing bounds and per-build device counters. It
rejects any allocation during the final warmed call.

The JSON baselines give the median of each timing column across the seven
optimized runs. The comparison uses the per-run medians. Negative
`change_pct` means less time. `faster_pairs` counts pairs in which the
optimized build finished sooner. The low and high columns bound the
per-run medians. For range algorithms, `n` is the element count. CPU
rows are controls. The machine was shared, so check the spread and the
pair count when interpreting differences.

For example, the median wall time for normalization of 65,536 × 16
matrices rose from 160 µs to 241 µs. Both builds use the same
`mc_packed` kernel for that shape. A separate check on the same adapter
alternated the two programs for 256 pairs on one profiling queue after
16 warmups each. OpenCL events gave the same median device time of
131.12 µs for both builds. The wall time includes queue and host delays.

To repeat the comparison, run these commands from the checkout root with
Chef running. Choose a CPU set available on the measurement host. The
runner keeps raw samples and driver logs under `bin/gpu_sweep`.

```sh
mkdir -p bin/gpu_ref
git archive 822a13a0 src micron | tar -x -C bin/gpu_ref
cat duckfiles/gpu_bench.duck duckfiles/gpu_math_bench.duck > bin/gpu_compare.duck
sed 's@-i \. @-i bin/gpu_ref @; s@bin/benches@bin/gpu_before@' \
  duckfiles/gpu_bench.duck duckfiles/gpu_math_bench.duck >> bin/gpu_compare.duck
chef batch parallel --wait --nice 1 bin/gpu_compare.duck
RUSTICL_ENABLE=radeonsi python3 scripts/bench_gpu.py --before bin/gpu_before --cpus 0,7,8,15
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
