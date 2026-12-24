# Testing Micron

Run Duck from the checkout root. [INSTALL](../INSTALL) covers the compiler, external headers
and bootstrap. A quick local check builds the hosted example and the Linux CRT, then runs the
smoke tests.

```sh
bin/duck batch duckfiles/build.duck
bin/duck batch duckfiles/test.duck
```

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
| `core`, `io`, `pointers` | Linux, threading, file I/O, allocation and ownership checks. |
| `algorithms`, `lz`, `fuzz_algo` | Eager and lazy ranges, sorting, selection and seeded comparisons against oracles. |
| `fuzz` | Fixed-seed cases from `tests/fuzz/`. The aggregate generator needs GCC with C++26 reflection. |
| `maps`, `vectors`, `strings`, `queues`, `hash` | Container and hashing suites. |
| `math`, `math_portable`, `graph` | Numerical, portable math and graph tests. |
| `memory_checks` | Checked operations, ownership, alignment, allocator boundaries and mapping offsets on four targets. |
| `memory`, `simd` | Native and target-specific memory and vector checks. Some rows use QEMU. |
| `sanitize` | Hosted Clang and GCC AddressSanitizer and UndefinedBehaviorSanitizer runs. |
| `tls` | CRT and worker TLS, static PIE, descriptor reuse, attachment lifetime and clone stack checks. |
| `freestanding`, `cross` | Linux entry shapes and TLS, including GCC and Clang on amd64, i386, ARMv7-A and AArch64. |
| `compile` | Native GCC and Clang object generation for `tests/compiletests/`. |
| `verify_compile_gcc`, `verify_compile_clang` | Large compiler matrices. Allow time and disk space for thousands of invocations. |
| `wasm`, `verify_compile_wasm` | Node.js runtime and Clang WebAssembly build checks. |
| `examples`, `benches` | Build example and benchmark binaries. Run benchmarks separately on a suitable CPU. |
| `rigor`, `stress` | Longer runs. Check [platform and resource notes](rigor/FAILING.md) before a directory sweep. |

For a native loader comparison, run `bash tests/build/hosted_tls.sh`. This fixture creates two
shared libraries with distinct ELF load addresses and checks TLS isolation and unmapping. It
uses the host compiler and GNU linker directly for the shared libraries. Set `CXX=clang++` or
`CXXFLAGS=-m32` to select another host configuration.

Cross execution needs the matching Linux toolchain and QEMU user-mode emulator. Hosted i386
requires multilib. Check individual manifests for ISA and environment requirements. Use
`bin/duck splat` to inspect the commands without compiling or executing a test.

## Reading the result

Duck returns zero when its batch succeeds. For a test *binary*, 1 means pass, 6 means a
Snowball requirement failed, 0 means the pass sentinel was missing, and 124 means a timeout.
A signal is a failure. Snowball prints a separate SKIP line for a missing environment feature,
so read the test log even on a passing run.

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
