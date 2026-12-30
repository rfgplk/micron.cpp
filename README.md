<img align="left" style="width:300px" src="https://github.com/user-attachments/assets/87b82b93-b3bf-43bf-86f2-c90a9256e888" alt="micron_barebones_logo_default" width="300"/> 

<div align="left">

### the micron core library 🦅 <img src="https://img.shields.io/badge/indev-green">

#### a core library implementation (& redesign) of libc and the C++ Standard Library

**micron** is a header-only C++23 implementation of core library facilities for Linux kernel modules,
bare-metal boards and hosted tests. It provides containers, algorithms, memory management and a
compile-time interface to the target environment.

</div>

![Linux](https://img.shields.io/badge/Linux-FCC624?logo=linux&logoColor=black)
![Version](https://img.shields.io/badge/version-1.12.1.0-green)
![C++23+](https://img.shields.io/badge/C%2B%2B-23%2B-blue.svg)
[![Boost License](https://img.shields.io/badge/License-Boost_1_0-lightblue.svg)](LICENSE_1_0.txt)

------

<br/>

<br/>


> [!WARNING]
> This branch is the **barebones** variant. Its primary targets are Linux kernel modules and bare-metal images. A hosted Linux backend is also available.
>
> For the full Linux userspace library, see [`master`](https://github.com/rfgplk/micron.cpp/tree/master). The FreeBSD implementation lives on [`bsd`](https://github.com/rfgplk/micron.cpp/tree/bsd).

## Features

- Header-only C++23-compatible library code; Duck currently defaults to `-std=c++26`.
- No libc, STL, or third-party runtime dependency in micron itself.
- One compile-time operating-system seam: `micron::port`.
- A scalar SIMD tier for targets where vector registers are unavailable.
- Hosted BLAS and FFT routines, including Hartley transforms and FFTW and FFTPACK half-complex layouts.
- A small barebones allocator, `micron::bb`, for kernel and metal builds.
- Direct support for amd64, i386, ARMv7-A, AArch64, ARMv7-M Cortex-M subtargets and an experimental RV64GC target on QEMU virt.
- The Duck build tool for GCC and Clang, with compile matrices and target-specific recipes.

## Target profiles

The backend is selected at compile time. `MICRON_PORT_KERNEL` and `MICRON_PORT_METAL` are mutually exclusive. Ordinary native builds use Linux userspace. WebAssembly selects its host interface from the compiler target.

| Profile | Build form | Port backend | Allocator | Output |
| --- | --- | --- | --- | --- |
| Linux userspace | ordinary Duck build | Linux syscalls | `abcmalloc` by default | executable |
| Linux kernel | `duck ... --kernel` or the example kbuild | kernel symbols | `micron::bb` | relocatable module object |
| Bare metal | `duck ... --metal` or `examples/metal/Makefile` | board hooks | `micron::bb` | linked image |
| WebAssembly | `bin/duck ... --wasm32` | wasm host imports | `wasmalloc` | wasm32 module |

`<micron/version.hpp>` reports `MICRON_KERNEL_TYPE` and `MICRON_KERNEL_NAME` for the selected target.
Linux userspace and kernel modules report `kernel_linux` and `"Linux"`. Bare metal and WebAssembly
report `kernel_none` and `"none"`, even when the cross compiler targets Linux.

`--kernel` and `--metal` are not `duck run` targets: the former is linked by kbuild, while the latter needs a board or boot-loader environment. Use the workflows documented below.

Kernel and metal builds define `MICRON_NO_SIMD`, `MICRON_NO_FP`, and `MICRON_NO_TLS`.
They do not use floating-point/vector registers or ELF TLS. The generic implementation is selected
by capability, not merely by CPU architecture.

### WebAssembly browser profiles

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

## Math in Micron 1.12.1

Use these routines on targets with floating point enabled. The kernel and metal profiles disable floating point by default.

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

Run the hosted comparison from a Linux amd64 checkout with Chef, GCC, Python 3, Git, CMake, taskset and optionally perf. The fetch script stages pinned AOCL-LibM and fdlibm builds in `bin/`. Only the benchmark links those libraries.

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

## Quick start

### Build Duck

Duck is micron's no-build-file compiler driver. It drives GCC, Clang, or NASM directly; the recipes
are stored in `tools/src/`.

```sh
sh scripts/bootstap_duck.sh
bin/duck batch duckfiles/build.duck
bin/duck batch duckfiles/test.duck
```

Use a full Git checkout. Bootstrap provisions the external files and builds the Linux driver
against a temporary copy of hosted headers from Git history. Target builds use this branch's
headers. See [INSTALL](INSTALL) for toolchains and [tests/README.md](tests/README.md) for the
kernel, metal and cross-target checks.

### Run a hosted example

```sh
bin/duck run examples/concepts.cpp -i . -i src -O2 -o bin/examples
```

The source examples include headers through the repository's `src/` tree. For a program outside the
repository, use the public include shape and add the repository root as an include path:

```cpp
#include <micron/print.hpp>
#include <micron/vector.hpp>

int main()
{
  micron::vector<int> values{ 4, 1, 3, 2 };
  micron::println("size=", values.size(), " first=", values[0]);
  return 0;
}
```

From a clone, the `micron -> src` symlink makes `<micron/...>` resolve with `-i .`:

```sh
bin/duck run my_program.cpp -i . -i ./src -O2 -o bin/my_program
```

Use focused headers whenever possible. `std.hpp` supplies foundational types, allocation hooks,
errors, and configuration; it is not a whole-library mega-header.

### Install headers or the freestanding CRT

If an installed header tree is needed:

```sh
sudo python3 scripts/install_local.py /usr/local/include/micronbb
sudo python3 scripts/install_externals.py /usr/local/include/external
```

`install_local.py` copies headers directly into the destination directory; configure the compiler's
include path to match that layout. The script's default destination is `/usr/include/micronbb`.

Freestanding entry code is installed separately:

```sh
sudo python3 scripts/install_start.py
```

`install_start.py` defaults to `/usr/src/mc_start_bb`. A checkout can use `--start ./start` instead;
when using the repository's `<micron/...>` includes, also pass `-i . -i ./src`.

## GPU/OpenCL

This branch has no OpenCL backend. Its target profiles do not load a system OpenCL runtime or a GPU driver.
For GPU work, build the host program from the `linux`, `bsd` (FreeBSD) or `netbsd` branch on the corresponding operating system.
Follow the GPU/OpenCL instructions in that checkout. No GPU is supported on barebones.

## OS layer: `micron::port`

`micron::port` is the only public layer that names the operating environment. Depend on the narrow
facet you need instead of including the umbrella `port/port.hpp` everywhere.

| Header | Main facilities |
| --- | --- |
| `port/panic.hpp` | `write_diag`, `flush_diag`, `halt`, `halt_local` |
| `port/pages.hpp` | page allocation, reserve/commit/decommit, protection, heap extent, readability |
| `port/yield.hpp` | `yield`, `cpu_relax` |
| `port/clock.hpp` | monotonic/realtime clocks, frequency, sleeping |
| `port/ident.hpp` | process, execution, CPU, and liveness identifiers |
| `port/wait.hpp` | `wait`, `wake`, and the Linux futex hook |
| `port/rawmap.hpp` | raw emergency mappings for facilities such as exception support |
| `port/irq.hpp` | interrupt save/restore; a no-op in Linux userspace |

For example:

```cpp
#include <micron/port/clock.hpp>
#include <micron/port/pages.hpp>
#include <micron/print.hpp>

int main()
{
  const auto before = micron::port::mono_ticks();
  auto block = micron::port::page_alloc(micron::port::page_size);

  micron::println("page_size=", micron::port::page_size,
                  " readable=", micron::port::addr_readable(block.ptr));

  micron::port::page_free(block);
  micron::println("elapsed=", micron::port::mono_ticks() - before, " ns");
  return 0;
}
```

The Linux backend issues syscalls. The kernel backend calls the kernel's exported facilities. The
metal backend calls weak board hooks in `start/metal/mc_mport.cpp`; a real board replaces those
hooks with UART, halt, clock, and optional memory implementations.

## Printing and formatting

`src/print.hpp` is the universal diagnostic printer. It does not open descriptors or depend on a
stream layer.

```cpp
#include <micron/print.hpp>

micron::print("without newline");
micron::println(" value=", 42, " ok=", true);
micron::printn("same line: ", 1, ' ', 2, '\n');
```

`micron::io::print`, `micron::io::println`, and `micron::io::printn` remain valid aliases for
existing callers. For a caller-owned destination, use `printk(sink, value)` with a sink implementing
`put()` and `flush()`.

## Allocators and restricted targets

Hosted Linux normally uses `abcmalloc`. Kernel and metal builds automatically select the generated
barebones allocator and expose it as `micron::bb`; the compatibility `abc` namespace is mapped to
that allocator where older keep-set headers still name it.

To exercise the barebones allocator in a hosted test:

```sh
bin/duck test tests/rigor/bb_allocator.cpp -i . -i src -i tests --timeout 300 -O2 \
  --def MICRON_BAREBONES_ALLOC --def MICRON_NO_ZZZ_HASH -o bin/bb-test
```

For metal, the heap must be supplied explicitly. The examples use `MICRON_BB_PORT_POOL`; boards
with a static or linker-provided pool can use the corresponding `MICRON_BB_STATIC_POOL` or
`MICRON_BB_LINKER_POOL` configuration.

The most important target gates are:

| Define/flag | Meaning |
| --- | --- |
| `--kernel` | Linux kernel-module code generation; produces a raw object for kbuild |
| `--metal` | Bare-metal image code generation and link; requires a heap pool |
| `-k` | Freestanding, no C++ exceptions or RTTI |
| `-ke` / `--eh` | Freestanding build with micron's exception trampoline |
| `MICRON_NO_SIMD` | Force scalar SIMD backends |
| `MICRON_NO_FP` | Promise that hardware floating point is unavailable |
| `MICRON_NO_TLS` | Remove ELF TLS requirements |
| `MICRON_ALLOW_GENERIC_ARCH` | Opt into the scalar generic arch tier for an unrecognised target |

Do not infer target capability from `__AVX2__` or from the CPU architecture alone. Code that needs
vector registers must follow micron's capability macros and remain valid through the generic tier.

## Architecture Support

| Target | Duck options | ISA or board |
| --- | --- | --- |
| amd64 | `--x86` | x86-64 with SSE2 as the baseline |
| i386 | `--i386` | 32-bit x86 |
| ARMv7-A | `--arm` | Hard-float NEON in user space |
| AArch64 | `--arm64` or `--aarch64` | ARMv8-A |
| ARMv7-M | `--metal --cortex-m <cpu>` | Cortex-M3 and Cortex-M4 |
| riscv64 | `--metal --riscv64` | Experimental RV64GC machine mode on QEMU virt, integer LP64, one active hart |

## Compiler Support

Micron supports only GCC and Clang (LLVM). Its C++23 headers use GNU-style inline assembly, atomic builtins and compiler type traits. The estimated minimum versions are **GCC 15** and **Clang 21**. The RV64 demo booted with GCC 15.3 and Clang 21.1 on QEMU.

### x86 ISA selection

Use `--isa` to select the instruction set.

```sh
bin/duck compile examples/simd.cpp -i . -i src --x86 --isa base -O2
bin/duck compile examples/simd.cpp -i . -i src --x86 --isa v2 -O2
bin/duck compile examples/simd.cpp -i . -i src --x86 --isa v3 -O2
bin/duck compile examples/simd.cpp -i . -i src --x86 --isa v4 -O2
```

`base` is x86-64 with SSE2, `v2` adds the x86-64-v2 instructions, `v3` adds AVX2/BMI/FMA, and
`v4` adds AVX-512. The default is `native`; use `base` for a portable x86-64 build or a board
image that must not inherit the build host's ISA.

## Building a Linux kernel module

The complete example lives in [`examples/kernel_module`](examples/kernel_module). It separates
Linux's C-only module glue from the C++ micron payload:

- `mod_main.c` owns `module_init`, `module_exit`, and Linux module metadata;
- `mod_demo.cpp` uses micron containers, sorting, hashing, strings, printing, and `port`;
- `Kbuild` supplies the no-FPU, no-TLS, no-exceptions configuration;
- `mc_kport.c` and `mc_libgcc.cpp` provide the target support objects.

Requirements are the running kernel's development headers and a kernel configuration that permits
loading the module. Build and inspect it with:

```sh
make -C examples/kernel_module
make -C examples/kernel_module check
```

To load the demonstration module on a test machine:

```sh
make -C examples/kernel_module load
make -C examples/kernel_module unload
```

Loading requires the appropriate privileges and may be blocked by Secure Boot or module-signing
policy. The demo reports its checks through `dmesg`; a failure returns a negative errno and refuses
module initialization.

For a standalone object rather than the complete kbuild flow, Duck's kernel recipe is:

```sh
bin/duck compile my_module.cpp -i . -i src --x86 --kernel -o bin/kernel
```

This is an object build, not an executable. Kbuild must supply the final module link and Linux
module metadata.

## Building and booting bare metal

The maintained QEMU board examples are in [`examples/metal`](examples/metal). The Makefile builds
the board port separately, links it with `metal_demo.cpp`, checks the image, boots it, and grades
the serial output.

```sh
make -C examples/metal ARCH=i386 run
```

Other configured targets are:

```sh
make -C examples/metal ARCH=amd64 run
make -C examples/metal ARCH=arm32 run
make -C examples/metal ARCH=arm64 run
make -C examples/metal ARCH=riscv64 all run
make -C examples/metal ARCH=stm32 MCU=cortex-m4 run
```

`ARCH=stm32` also supports `MCU=cortex-m3` and the matching QEMU machine. Build and gate all
configured images with:

```sh
make -C examples/metal all-images
```

The metal demo deliberately exercises more than startup: constructors, vectors, sorting, a hash
map, strings, the heap extent, address readability, and diagnostic printing. A successful boot
prints `ALL CHECKS PASSED`. The QEMU board port supplies the UART and halt behavior; real hardware
replaces those hooks in a board-specific file.

The amd64 `METAL_ENTRY=lm` form is for a loader that has already entered long mode:

```sh
make -C examples/metal ARCH=amd64 METAL_ENTRY=lm image
```

It is a linkable image shape, but the repository's QEMU flow does not boot it because no loader in
the tree hands over in that state.

## Design rules and limitations

- Linux is the supported hosted and kernel operating system. Bare metal uses its own board port;
  it is not a portable POSIX layer.
- `max_t` results use the micron convention: non-negative values are successful byte/count results;
  negative values are `-errno` failures. Configuration/setup failures may use micron exceptions.
- The library is not a drop-in implementation of `std`; matching facilities may have different
  ownership, error, allocation, and iterator contracts.
- Header-only does not mean every header is valid in every target profile. Floating-point APIs,
  vector APIs, TLS-dependent code, and facilities requiring an operating-system service must be
  selected only where the target provides them.
- Keep the compiler's target flags consistent with the board or kernel ABI. In particular, do not
  build a metal image with `-march=native` unless the image is guaranteed to run on that same CPU.

`ISSUES.md` records known defects and unsupported combinations. They are maintainer-facing references;
this README is the user-facing starting point.

## License

The micron library is distributed under the [Boost Software License 1.0](LICENSE_1_0.txt). The
`abcmalloc` allocator retains its MIT license; the generated barebones allocator follows its
upstream license and synchronization rules.
