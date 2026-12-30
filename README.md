<img align="left" style="width:300px" src="https://github.com/user-attachments/assets/ec1e9ded-e1e4-4387-ad38-2eb90163ba66" alt="micron_bsglogo_default" width="300"/> 

<div align="left">

### the micron core library 🦅 <img src="https://img.shields.io/badge/indev-green">

#### a core library implementation (& redesign) of libc and the C++ Standard Library

**micron** is a header-only C++23 core library providing algorithms, containers, iterators, functions, and OS interfaces. Native programs built from this branch (`bsd`) run on **FreeBSD only**.
*micron* aims to replace the STL entirely, down to the allocator, threading primitives and startup code.

</div>

[![FreeBSD](https://img.shields.io/badge/FreeBSD-14.5%20%7C%2015.2-AB2B28?logo=freebsd&logoColor=white)](docs/FREEBSD.md)
[![bsd branch](https://img.shields.io/badge/branch-bsd-blue)](https://github.com/rfgplk/micron.cpp/tree/bsd)
![Version](https://img.shields.io/badge/version-1.12.1.0-green)
[![License](https://img.shields.io/badge/License-Boost_1.0-lightblue.svg)](https://www.boost.org/LICENSE_1_0.txt)
[![C++23](https://img.shields.io/badge/C++-23-blue.svg)](https://en.cppreference.com/w/cpp/23)


------

<br/>

<br/>

> [!NOTE]
> the [`bsd` branch](https://github.com/rfgplk/micron.cpp/tree/bsd) targets FreeBSD 14.5 on **i386** and **amd64**, and 15.2 on **amd64** and **AArch64**.
>
> the baremetal *micron* implementation lives on the [`barebones` branch](https://github.com/rfgplk/micron.cpp/tree/barebones).

#### Features
  - a templated C++ standard library implementation, designed from the **ground up** in C++23
  - a self-contained, freestanding runtime with its own startup code, allocator and threads
  - direct access to the FreeBSD syscall API on **i386**, **amd64** and **AArch64**
  - algorithmic functions designed around pure functional semantics where applicable
  - cache-aware algorithms and compile-time SIMD selection
  - asynchronous file I/O with FreeBSD AIO and coroutine scheduling with `kqueue`

> [!IMPORTANT]
> For this branch, start with the [FreeBSD guide](docs/FREEBSD.md).
> The [offline reference](docs/reference/index.html) predates the fork and includes obsolete OS interfaces.

##### Using the Library

Include the headers you need from `src/`. Keep `external/` alongside it for the CPU and SIMD dispatch headers. On FreeBSD, multithreaded code can use the **hosted** default that links the system `pthread` library or micron's freestanding backend. See *Threading & Concurrency* below. For examples, check out the `examples/` directory.

##### Math in Micron 1.12.1

The regular trig, inverse trig, hyperbolic, exponential, logarithmic and power functions keep their existing APIs. WebAssembly has scalar and SIMD128 builds. The internal `ksin_f64` and `kcos_f64` kernels remain available for angles already reduced to the central quadrant. Both are deprecated. New code can include `<micron/math/mk.hpp>` and call `micron::math::sincos` on the original angle.

The [single precision follow-up](benches/results/trig_f32.json) compares regular f32 operations with the first 1.12.1 build at `cd9424cc`. On Haswell, scalar sine, cosine and tangent ran 1.53×, 1.39× and 1.93× faster respectively on inputs from −8 to 8 radians. The AVX2 and FMA kernels ran 1.58× to 2.00× faster per lane. The report also includes WebAssembly measurements, hardware counters and instruction counts for Haswell and Zen 4.

For every finite f32 bit pattern, the native scalar results stayed within one ULP of the system double precision result rounded to f32 in round-to-nearest mode. Paired sine and cosine matched separate calls bit for bit. The portable tests check directly rounded reference values around zeros, poles and reduction boundaries at compile time and runtime.

For approximate results, include `<micron/math/quick.hpp>`. The `micron::math::quick_` functions accept `float` and `double` as well as `f32` and `f64`. Available suffixes are `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `sinh`, `cosh`, `tanh`, `exp`, `exp2`, `log` and `log2`. Array calls accept identical or disjoint ranges.

```cpp
#include <micron/math/quick.hpp>

int main()
{
  double angle = micron::math::quick_atan(0.75);
  float samples[] = { 0.25f, 0.5f, 1.0f };
  micron::math::quick_sin(samples, samples, 3);
  return angle > 0 && samples[0] > 0 ? 0 : 1;
}
```

On the [initial Haswell run](benches/results/math_vs_haswell.json), regular throughput improved by a median 2.08× over 1.12.0 across 22 operations and two precisions. The quick scalar median was 3.12× over 1.12.0, with eight cases below 3×. For 1,024 inputs the quick arrays ran 3.33× to 19.30× faster per element than the regular scalar functions in that run. The largest sampled quick error was 3.58 parts per million using `abs(result - reference) / max(1, abs(reference))`. This measures absolute error near zero. Use regular functions when small relative errors near zeros or poles matter. The comments above each overload compare throughput with the 1.12.0 scalar baseline on the benchmark inputs.

Use the matching Linux amd64 checkout for the hosted comparison with Chef, GCC, Python 3, Git, CMake, taskset and optionally perf. The fetch script stages pinned AOCL-LibM and fdlibm builds in `bin/`. Only the benchmark links those libraries.

```sh
chef batch duckfiles/math_transcendentals.duck
scripts/fetch_vs_math.py
scripts/run_vs_math.py sin cos tan --perf
scripts/run_vs_math.py --lanes 4 --perf
scripts/run_vs_math.py --lanes 8 --perf
scripts/run_vs_math.py --perf --json --output bin/math.jsonl
scripts/run_vs_math.py --asm
```

The `--lanes` runs measure packed f32 sine, cosine and tangent per element on AVX2 and FMA hardware. To repeat the entire finite scalar sweep, run `chef batch duckfiles/math_transcendentals_extended.duck` followed by `bin/math-extended/math_trig_f32_sweep --all`. Without `--all`, the test samples every exponent and checks both signs of the three floats nearest each positive multiple of half pi below 2²⁰. The test returns 1 for success and 6 for failure.

Use `--baseline PATH` for another Micron checkout or `--impl micron --impl quick --impl quick_batch` to skip external libraries. Speedups use the first implementation in each group. The JSON Lines output includes the input ranges, repeated timings, error and optional counters. Each perf run counts warmed passes. On Haswell the tables include estimated front-end and back-end stalls, per-port execution, cache misses and replacements. Requests for ownership and hits on modified peer lines indicate coherence traffic. They cannot count every invalidation. Concurrent work on a sibling thread can affect these estimates.

The assembly command emits `bin/functions_haswell.s` and `bin/functions_znver4.s`. The [native results](benches/results/math_vs_haswell.json) include instruction counts for each target. Only Haswell was timed on hardware. The [WebAssembly results](benches/results/wasm_transcendentals.json) include build and Node commands for the scalar and SIMD128 checks. Use `chef batch duckfiles/math_transcendentals_extended.duck` for additional Linux math suites or `chef batch duckfiles/math_transcendentals_cross.duck` with the cross toolchains, QEMU and Node.

##### Installation

Clone the `bsd` branch via SSH or HTTPS.

```sh
git clone --branch bsd git@github.com:rfgplk/micron.cpp.git
# or
git clone --branch bsd https://github.com/rfgplk/micron.cpp.git
```

On FreeBSD, use Clang 21 or newer, Git and Python 3.10 or later. If the base compiler is older, follow the compiler setup under [GPU/OpenCL](#gpuopencl) before building Duck. Run `python3 scripts/provision_externals.py` from the repository root to restore the matching architecture headers and tools from Git history.

###### the Duck build tool

Duck reads the build and test commands in [duckfiles/](duckfiles/). From the repository root, build Duck and run the local checks.

```sh
sh scripts/bootstap_duck.sh
bin/duck batch duckfiles/build.duck
bin/duck batch duckfiles/test.duck
bin/duck batch duckfiles/bsd.duck
```

The default tests run the short smoke suite. The [FreeBSD suite](duckfiles/bsd.duck) exercises native syscalls, threads, process control and I/O. Use `bin/duck splat duckfiles/build.duck` to see the compiler commands.

###### i386, amd64 / x86_64 and AArch64 / arm64

Add the checkout root to the include path and use `#include <micron/...>` through the `micron` symlink. To install the headers system-wide under `/usr/local/include/`, run `python3 scripts/install_local.py` as root. See [INSTALL](INSTALL) for the full procedure.

###### WebAssembly (`wasm32`)

Pass `--wasm32` to `duck` to build freestanding `wasm32-unknown-unknown` modules with Clang and LLD. Run the runtime smoke test from the repository root with Node.js installed.

```bash
bin/duck test tests/wasm/runtime.cpp --wasm32 --std c++23 --start start -i . -i src -O2
```

In a browser, serve [host.mjs](src/bits/wasm/host.mjs) and [worker.mjs](src/bits/wasm/worker.mjs)
together as ES modules. The browser loads the Wasm binary directly. Duck's command-line runner
and test tools use Node.js.

| Host options | Duck build | Execution |
| --- | --- | --- |
| `{}` | `--wasm32` | Synchronous calls on the caller's thread. |
| `{dedicatedWorker: true}` | `--wasm32` | One module worker with private memory. No cross-origin isolation required. |
| `{threads: true, poolSize: 2}` | `--wasm32 --wasm-threads` | One primary worker and two pool workers. Requires shared memory and cross-origin isolation. |

Use `await createMicron("/app.wasm", {dedicatedWorker: true})` for a single build. To ship
multiple builds, list them in preference order. Add `--wasm-simd128` or `-ke` to individual
builds as needed. The host skips unavailable worker profiles and tries the next build on a
WebAssembly compilation error. Fetch, link and startup failures propagate to the caller.

```js
import {createMicronFromVariants} from "/src/bits/wasm/host.mjs";

const runtime = await createMicronFromVariants([
  {source: "/app-threads.wasm", threads: true, poolSize: 2},
  {source: "/app.wasm", dedicatedWorker: true},
  {source: "/app.wasm"}
]);
try {
  const status = await runtime.runMain();
  await runtime.shutdown();
  console.log(status);
} catch (error) {
  await runtime.terminate();
  throw error;
}
```

Both worker profiles return promises for `runMain`, `call`, `shutdown` and `terminate`.
The dedicated worker copies bytes with `await runtime.readMemory(offset, length)` and
`await runtime.writeMemory(offset, uint8Array)`. Local and threaded instances expose
`memory` and `view(offset, length)`. Refresh views after growth. Only the threaded build
supports blocking sleeps and C++ threads. Join threads before shutdown. Forced termination
can interrupt cleanup.

For application imports, supply a synchronous `hostImports(memory)` factory locally. In either
worker profile, pass `workerImports: new URL("./imports.mjs", import.meta.url)`. Each worker
loads that module's named `hostImports` export. The factory returns namespaces of synchronous
functions, for example `{app: {value: () => 42}}`. Worker code has no access to the page DOM.

For a threaded page, serve `Cross-Origin-Opener-Policy: same-origin` and
`Cross-Origin-Embedder-Policy: require-corp` over HTTPS or localhost. On memory-constrained
devices, match `initialPages` and `maximumPages` to Duck's `--wasm-initial-memory` and
`--wasm-max-memory` in bytes (65,536 bytes per page). The defaults are 16 MiB initial and
512 MiB maximum. Budget for each worker stack (`--wasm-stack-size`) and TLS. Freeing C++
objects permits reuse within the instance. Linear memory retains its peak size.

To check the host, run the following from the repository root with Node.js, Playwright and
its Chromium, Firefox and WebKit binaries available. Set `MICRON_PLAYWRIGHT_MODULE` to
Playwright's `index.mjs` if it lives outside `bin/wasm-tools/node_modules/playwright`.
The browser suite serves isolated and ordinary pages on loopback.

```sh
python3 tests/wasm/suite.py --select host_probe,runtime_lifecycle,runtime_cancel,fuzz_chrono
node tests/wasm/browser.mjs --engines=chromium,firefox,webkit
```

See the [WebAssembly reference](docs/reference/modules/wasm.html) for the host ABI.

###### Freestanding builds

Duck defaults to Clang. Use `-k` for freestanding FreeBSD, `-ke` to include exception handling,
and `-s` for a static executable. Duck looks for the CRT in `--start`, then `$MICRON_START`,
then `/usr/local/libexec/micron`.

```sh
bin/duck build examples/array.cpp --std c++23 -k -s --start ./start -i . -i src
bin/duck batch duckfiles/freestanding.duck
```

###### GPU/OpenCL

Include [`<micron/opencl.hpp>`](src/opencl.hpp) for device access or [`<micron/parallel/gpu/elementwise.hpp>`](src/parallel/gpu/elementwise.hpp) for elementwise operations.
You need an OpenCL 1.2 or newer device with an OpenCL C compiler. The program links to `libOpenCL` (the loader). The loader finds the installed drivers, and the selected driver compiles the kernels at run time.

1. Install the loader and `clinfo`. Run the `pkg` commands as root if you do not use `sudo`. On FreeBSD 14.5 use Clang 21 from ports. If the base compiler is Clang 21 or newer, you can skip the `llvm21` installation and the three exports.

   ```sh
   sudo pkg install ocl-icd clinfo
   sudo pkg install llvm21
   export MICRON_CLANGXX=/usr/local/llvm21/bin/clang++
   export MICRON_CLANG=/usr/local/llvm21/bin/clang
   export CXX="$MICRON_CLANGXX"
   ```

   Use the same shell for the remaining commands. Install a native OpenCL driver for your GPU. These examples assume a working graphics driver on amd64.

   - For AMD Radeon with the [Mesa Rusticl port](https://github.com/freebsd/freebsd-ports/tree/main/graphics/mesa-devel), run `sudo pkg install mesa-devel` and `export RUSTICL_ENABLE=radeonsi`.
   - For Intel GPUs supported by [Intel Compute Runtime](https://github.com/freebsd/freebsd-ports/tree/main/lang/intel-compute-runtime), run `pkg search intel-compute-runtime` and install the listed package, for example `sudo pkg install intel-compute-runtime-llvm22`.
   - For a CPU test, run `sudo pkg install pocl`.

2. Run `clinfo -l`. Check for a device name under the driver. A platform with no devices cannot run kernels. Duck searches `/usr/local/lib` for the loader. From the repository root, build Duck and run the device test.

   ```sh
   python3 scripts/provision_externals.py
   sh scripts/bootstap_duck.sh
   bin/duck batch duckfiles/opencl_device.duck
   ```

   Run `bin/duck batch duckfiles/opencl_gpu.duck` to require a device reported as a GPU.

3. Save the following as `gpu_add.cpp` in the repository root. It selects the first available GPU with a compiler, copies four integers to it, adds 10 to each and reads the result back.

   ```cpp
   #include <micron/io/console.hpp>
   #include <micron/parallel/gpu/elementwise.hpp>

   namespace cl = micron::cl;
   namespace gpu = micron::parallel::gpu;

   int main()
   {
     cl::device_info info{};
     u32 index = 0;
     for (;; ++index) {
       if (cl::query_device(index, info)) return 1;
       if (info.adapter.gpu && info.available && info.compiler && info.supports_1_2()) break;
     }
     cl::device dev;
     if (dev.open(index)) return 2;
     gpu::plan<u32> plan(dev);
     gpu::buffer<u32> data;
     u32 values[] = {1, 2, 3, 4};
     if (data.allocate(dev, 4) || data.write(dev, values, 4)) return 3;
     if (gpu::add(plan, data, 4, 10u) || data.read(dev, values, 4)) return 4;
     micron::console(info.adapter.name.data(), " ", values[0], " ", values[1],
                     " ", values[2], " ", values[3]);
     return 0;
   }
   ```

4. Build and run the program. The `--opencl` flag links the loader.

   ```sh
   bin/duck build gpu_add.cpp -i . --std c++23 --opencl -O2 --no-lto -o bin
   ./bin/gpu_add
   ```

   The program prints the device name followed by `11 12 13 14`. Exit code 1 means device selection failed. On a CPU-only machine, remove `info.adapter.gpu &&` from the selection condition and rebuild.

**Tested on FreeBSD.** FreeBSD 14.5 amd64 ran the OpenCL suites on a CPU using PoCL. The loader and TLS checks also ran on i386. The FreeBSD guest loaded the Mesa Rusticl and Intel driver libraries without a GPU attached. No AMD, Intel or NVIDIA GPU was tested on FreeBSD. A GPU needs a native FreeBSD OpenCL driver that exposes it to the loader.

See [INSTALL](INSTALL) for the compiler command without Duck and [the OpenCL tests](tests/README.md#opencl-compute) for more examples.

###### Compiler Support

Micron supports only GCC and Clang (LLVM). Its C++23 headers use GNU-style inline assembly, atomic builtins and compiler type traits. The estimated minimum versions are **GCC 15** and **Clang 21**.

Select GCC with `--gcc`. The [Clang compile matrix](duckfiles/verify_compile_clang.duck) covers amd64 and AArch64. GCC has separate native matrices for [amd64](duckfiles/verify_compile_gcc.duck) and [AArch64](duckfiles/verify_compile_gcc_arm64.duck).

To cross-link static FreeBSD executables with Clang and LLD, run the following from the
provisioned checkout. Run each binary on the corresponding FreeBSD machine or full-system guest.

```sh
python3 scripts/cross_freebsd.py i386 tests/rigor/freebsd.cpp
python3 scripts/cross_freebsd.py amd64 tests/rigor/freebsd.cpp
python3 scripts/cross_freebsd.py amd64 --release 14.5 tests/rigor/freebsd.cpp -o bin/amd64.14.freebsd
python3 scripts/cross_freebsd.py aarch64 tests/rigor/freebsd.cpp
```

###### x86 ISA levels

micron's x86 floor is **SSE2**, it runs on any amd64 CPU, back to 2003.
Tiers are natively dispatched via `duck --isa`:

```bash
bin/duck compile tests/compiletests/ --raw-obj -i . -i src -i tests --x86 --isa base    # -march=x86-64      SSE2                  any x86-64 (2003+)
bin/duck compile tests/compiletests/ --raw-obj -i . -i src -i tests --x86 --isa v2      # -march=x86-64-v2   +SSE4.2, POPCNT       Nehalem  (2008+)
bin/duck compile tests/compiletests/ --raw-obj -i . -i src -i tests --x86 --isa v3      # -march=x86-64-v3   +AVX2, BMI1/2, FMA    Haswell  (2013+)
bin/duck compile tests/compiletests/ --raw-obj -i . -i src -i tests --x86 --isa v4      # -march=x86-64-v4   +AVX-512              Skylake-X (2017+)
bin/duck compile tests/compiletests/ --raw-obj -i . -i src -i tests --x86               # -march=native (default) -- whatever this box is
```

The invariant is that **no function emits an instruction its build flags did not authorize**, so an
`--isa base` binary contains no AVX/AVX2/BMI/SSE4 instructions at all and genuinely executes on a
pre-AVX2 core.

##### Philosophy

**All core library code adheres to the following design principles**:
- in all instances where functional equivalence exists between *micron* and the STL, or any third-party library, *micron* must demonstrate superior performance
- in all conceivable scenarios, this code grants the developer absolute control, both of execution and compilation
- functionality must be preserved with any arbitrary data type
- in all instances, *micron* must maintain seamless interoperability with the STL and any other library offering equivalent functionality
- in all cases, performance always takes precedence over safety, with the developer assuming full responsibility for code validity and security
- all functions follow a strict side effect free formulation (pure functions)

in short:
- the written code, in its explicit form, stands as the ultimate arbiter of truth, unyielding and devoid of ambiguity, embodying the essence of how code should perform.

###### Is micron entirely self-sufficient?

The freestanding path uses micron headers, the micron CRT and the FreeBSD kernel ABI.
Hosted builds use the system startup and pthread runtime. Duck is a separate build tool.

###### Architecture Support

| Support | Architectures | Status |
|------|---------------|--------|
| 🟢 **Tested** | `i386` (SSE2) | FreeBSD 14.5 under QEMU. |
| 🟢 **Full** | `amd64` / `x86_64` | Tested on FreeBSD 14.5 and 15.2. |
| 🟢 **Full** | `arm64` / `aarch64` | Fully supported and tested on FreeBSD 15.2. |
| 🟡 **Experimental** | `riscv64` | Freestanding RV64GC FreeBSD on the separate `micron-riscv-bsd` branch. |

> [!IMPORTANT]
> Native OS support on `bsd` is specific to **FreeBSD** and uses its syscall ABI and kernel conventions. The separate WebAssembly backend runs through micron's JavaScript host.

> [!NOTE]
> Why no Windows / macOS support?
> Sadly Windows doesn't actually ship (or have the concept) of a stable syscall ABI and targetting the Win32 API would defeat the purpose of this library (having an unbroken provenance from the kernel up). A macOS port might (?) eventually be released, but since I don't own a Mac machine I don't have a reliable way of actually testing it.

##### Threading & Concurrency

On FreeBSD, the `__micron_freestanding` macro selects between two threading backends for the *same source API*.

- **Hosted (default)** Threads use the system POSIX `pthread` implementation, FreeBSD's `libthr`.
- **Freestanding** *micron* creates workers with `thr_new`, sets up thread-local storage and waits for the kernel to confirm thread exit before reusing a worker's stack.

The synchronization layer uses `_umtx_op` to put threads to sleep and wake them when a shared value changes.

##### Reflection (C++26)

micron implements the C++26 static reflection facility ([P2996]) natively -- **including `std::meta` itself**.

- **`meta.hpp`** -- `micron::meta`, implementation of `[meta.reflection]`.
- **`reflect.hpp`**

```cpp
struct packet { u32 id; f64 weight; };

static_assert(mc::reflect::field_count<packet> == 2);

packet p{ 7, 2.5 };
mc::reflect::for_each_field(p, [](auto name, auto &value) {
  mc::io::println(name.data(), " = ", value);       // id = 7
});                                                 // weight = 2.5
```

Reflection is reimplemented fully in-tree and carries **no libstdc++ dependency and works freestanding**.

To build it you need to pass `-freflection` + `-std=c++26`, have at least gcc 16+ and define `MICRON_REFLECTION`.

> [!IMPORTANT]
> If a translation unit wants libstdc++'s real containers *and* reflection, include the libstdc++ headers **first**: micron then detects libstdc++ and defers to its `<meta>`.

###### Worker stack sizing

`group_thread` uses the caller's mapping size, including a low guard page. The default
is 512 KiB. See [small worker stacks](ISSUES.md#small-worker-stacks) for TLS and platform
limits and the [threading suites](tests/README.md#choosing-a-suite) for regression checks.

##### Code Coverage & Validation

See the [test guide](tests/README.md) for smoke, deterministic fuzz, sanitizer, runtime and
cross-compiler suites. For a single test, run
`bin/duck test tests/rigor/vector.cpp -i . -i src -i tests --timeout 120`. Duck grades an
executable exit code of 1 as a pass and returns 0 when the suite succeeds.

###### Conformance with the STL

*micron* currently provides numerous containers and functions which have existing implementations in the C++ Standard Library. Although *most* of these functions do generallyhave the same interfaces and functionality, there are minute core differences (in certain cases, significant ones) which you must be aware of. Do not assume all containers are functionally identical to the STL, because they are not.
 
##### Libraries

All headers live under `src/` and may be included directly. Each top-level module exposes an umbrella header (e.g. `array.hpp`, `vector.hpp`, `math.hpp`) that re-exports its submodule, and a matching directory containing the individual implementations. The following list groups the modules by purpose:

###### Containers and data structures
- **`array/`** -- fixed-size, constexpr, immutable, persistent, frozen, contiguous and bisecting array variants
- **`vector/`** -- growable contiguous sequences (`vector`, `ivector`, `fvector`, `pvector`, `svector`, `convector`, `circle_vector`)
- **`string/`** -- string types and views (`sstring`, `istring`, `rope`, `unistring`, `string_view`), formatting and numeric conversions
- **`maps/`** -- open-addressing and tree-backed hash maps (`robin`, `hopscotch`, `swiss`, `b_map`, `immutable`, `itable`)
- **`trees/`** -- tree containers (B-tree, red-black, radix)
- **`heap/`** -- heap and priority structures (binary, binomial, fibonacci, quake, bloom filter, heapq)
- **`queue/`** -- FIFO queues (`queue`, `conqueue`, `iqueue`, `lambda_queue`, `spsc_queue`)
- **`stacks/`** -- LIFO stacks (`stack`, `fstack`, `istack`, `sstack`, `constack`, `cactus`)
- **[`bsd/`](src/bsd/)** implements [FreeBSD services](docs/FREEBSD.md), including process control, descriptors, sysctl, timers and Capsicum.
- **`bsd/elf/`** and **`bsd/dynamic.hpp`** implement ELF inspection and dynamic loading.
- **`hash/`** -- hash function family (`zzz`, `xxhash`, `fnv`, `murmur`, `crc`, `bernstein`, `fib`, `checksum`).
- **`sort/`** -- sorting algorithms (quick, merge, heap, radix, bitonic, comb, counting, insertion, bubble, stable, selection)
- **[`algorithm.hpp`](src/algorithm.hpp)** covers eager range algorithms, ordered search, partitions, scans, set operations and permutations. Functional variants live in `algorithm/fp.hpp`.
- **`algorithm/lazy/`** (`micron::lz`) -- the lazy counterpart to `fp`
- **[`simd.hpp`](src/simd.hpp)** exposes packet arithmetic, reductions, sorting networks, memory operations and forward and reverse scans. The backends select x86 or ARM instructions at compile time.

###### Graphics and GPU
- **`gfx/`** -- fundamental graphics layer
- **`gfx/gl`** -- openGL graphics stack
- **[`gfx/vk`](src/gfx/vk.hpp)** covers Vulkan graphics, compute and optional ray queries.
- **[`opencl.hpp`](src/opencl.hpp)** provides device queries, programs, buffers and queues for [GPU/OpenCL](#gpuopencl).

###### Memory
- **`memory/`** -- allocation, addressing, lifetime, and pointer machinery; the home of micron's memory stack
- **`memory/cmemory/`** -- vectorized `memcpy`/`memmove`/`memset`/`memcmp`/`memchr` routines
- **[`memory/allocation/`](src/memory/allocation/README.md)** -- allocators, explicit arenas, memory resources, kernel-side allocation, and the default Fibonacci allocator (`fibmalloc`). Define `MICRON_MALLOC_IMPL_LEGACY` to use `abcmalloc` or `MICRON_MALLOC_IMPL_FIB` to select `fibmalloc` explicitly.
- **`memory/pointers/`** -- smart-pointer family (`unique`, `shared`, `weak`, `atomic`, `hazard`, `sentinel`, `global`, `thread`, `void`)

###### Numerics and compute
- **`math/`** -- arithmetic, trigonometry, logarithms, square roots, activations, special functions, branchless helpers and dispatch
- **`math/statistics.hpp`** -- ranks, mode, geometric and harmonic means, covariance, correlation and least-squares regression
- **`math/distributions.hpp`**, **`math/discrete_distributions.hpp`**, **`math/inference.hpp`** -- normal, lognormal, exponential, Weibull, binomial and Poisson probabilities and quantiles, one-sample z tests and confidence intervals
- **`math/decimal.hpp`**, **`math/round_decimal.hpp`** -- exact and rounded decimal output, fixed precision, grouping and decimal grid rounding
- **`math/blas/`** -- BLAS levels 1–3 with extensions and tag-based dispatch
- **`math/fft/`** -- planned arbitrary-length real/complex FFTs, FFTW and FFTPACK half-complex layouts, Hartley transforms, DCT/DST, multidimensional layouts, convolution, and explicit executors
- **`math/arbint/`** -- arbitrary precision integer support and associated utilities
- **`math/linalg/`** -- linear algebra (decompositions, polynomials, Householder, pseudoinverse, Schur)
- **`math/matrix/`** -- fixed- and dynamic-shape matrices with packed and viewed forms
- **`math/graph/`** -- packed/stable adjacency, edge-list, CSR, dense and bit graphs; conversions, certificates, and serial algorithms
- **`math/compute.hpp`** -- opt-in static-shape computation DAG with reusable storage, tensor aliases, persistent state and zero-copy sharing
- **`math/quants/`** -- vectors, tensors, quaternions and dynamic vector quantities
- **`math/quaternions/`** -- quaternion algebra, Euler conversions, rotations, kinematics, interpolation
- **`math/integrate/`** -- numerical integration (quadrature, Romberg, Simpson, Gauss, Monte Carlo, derivatives)
- **`math/splines/`** -- interpolation primitives (linear, cubic, monotone-cubic, B-spline, ND curves, smoothing)
- **`math/manifolds/`** -- differential-geometry primitives (embedded manifolds, Lie groups, tangent spaces, metrics)
- **`math/rng/`** -- random-number engines, distributions, hardware sources, Ziggurat sampler
- **`math/simd/`** -- SIMD-accelerated transcendentals (`exp`, `log`, `sqrt`, `trig`, manipulation)
- **`math/__asm/`** -- hand-written x86 assembly kernels (rsqrt/sqrt/divps for SSE and AVX, hardware RNG)

###### Concurrency

These modules build under both the hosted (`pthread`) and the freestanding backend; see *Threading & Concurrency* above.

- **`thread/`** -- thread primitives, pools, arenas, scheduling, CPU pinning, callbacks and thread-type variants
- **`mutex/`** -- mutex / lock implementations (`spin`, `queue`, `recursive`, `unique`, `guard`, `auto`), barriers, RCU, once-flags, tokens
- **`atomic/`** -- atomic operations, atomic flags and low-level intrinsics
- **`sync/`** -- synchronization primitives (`futex`, `future`/`promise`, `latch`, `semaphore`, `channel`, `async`, `defer`, `expect`, `inlet`, `invoke`, `pause`, `until`, `when`, `yield`, `contract`)
- **`parallel/`** -- parallel-execution helpers (`for`, `pipeline`, `poll`)
- **`tasks/`** -- lightweight task abstraction

###### OS and I/O
- **`io/`** -- high-level I/O: files, filesystems (incl. concurrent), paths, pipes, streams, formatting, console, serial, stdin/stdout/stderr, FTW, real-path resolution, **flash** file queues backed by FreeBSD AIO
- **`io/graph.hpp`** -- opt-in edge-list, adjacency-list, Matrix Market, DIMACS, and versioned binary graph I/O
- **`io/os/`** -- POSIX I/O wrappers (block, dir, file, terminal, volatile, iosys)
- **`io/term/`** -- ANSI terminal helpers
- **`io/uxin/`** -- input-device layer (event devices, key mapping, polling, virtual devices, Wayland reader)

###### Internal
- **`bits/`** -- compile-time architecture, container, exception and syscall-code dispatch headers
- **`asm/`** -- `_start` entry stub and C-side bootstrap
- **`__special/`** -- compiler-required STL replacements (`initializer_list`, `index_sequence`, `meta`, and a transitional `pthread` shim
- **`meta.hpp` / `reflect.hpp`** -- C++26 static reflection
- **`std.hpp`** -- single mega-header that pulls in the whole library


#### License
Licensed under the Boost Software License, except for the MIT-licensed `abcmalloc` and [`fibmalloc`](src/memory/allocation/fibmalloc/LICENSE) allocators
