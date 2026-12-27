# RISC-V port and validation plan

The first target is embedded RV64. Maintain the standalone board image on `barebones` and the three OS runtimes on their respective development branches. Keep the CPU baseline independent of workstation features.

| Checkout branch | Runtime | First validation target |
| --- | --- | --- |
| `barebones` | Machine mode, integer LP64, one active hart | QEMU virt with two harts and no firmware |
| `micron-riscv` | Linux, static LP64D | GCC and Clang on QEMU user mode and a full Linux kernel |
| `micron-riscv-bsd` | FreeBSD, static LP64D | FreeBSD 15.2 riscv64 guest |
| `micron-riscv-netbsd` | NetBSD, static LP64D | NetBSD 11.99.11 riscv64 guest |

Use headers, startup files and tests from the same checkout. The OS port targets little-endian RV64GC and uses 16-byte stack alignment, a 64-bit pointer and binary128 `long double`. The [RISC-V ELF psABI](https://riscv-non-isa.github.io/riscv-elf-psabi-doc/) governs register preservation, local-exec TLS and the calling convention. The scalar implementation does not require the [optional vector extension](https://docs.riscv.org/reference/isa/v20260120/unpriv/v-st-ext.html).

## Compiler Support

The estimated C++23 minimum is **GCC 15 or Clang 21**. These are source estimates. Individual targets, linker versions, LTO and optional C++26 features can have higher requirements. Use `--std c++23 --no-lto` to reproduce the older compiler checks.

| Compiler | RV64 result |
| --- | --- |
| GCC 14.2 | Rejects the `bf16` literal and lacks type traits including `__is_pointer` and `__is_invocable`. |
| GCC 15.3 | Built all 48 compile tests. The Linux runtime and standalone board demo passed on QEMU. |
| Clang 17 and 18 | Lack `__reference_converts_from_temporary` in `src/type_traits.hpp`. |
| Clang 19 and 20 | Reject the lambda in `is_monad` and discarded throws with `-fno-exceptions`. |
| Clang 21.1 | Built all 48 compile tests. The Linux runtime and board demo passed on QEMU. Both BSD runtimes linked with LLD 23. |
| GCC 16.2 and Clang 23.1 | Passed the full Linux runtime matrix. The BSD guest tests used Clang 23.1 and LLD 23. |

The builtin check scanned Micron and Chef sources and preprocessed 70 Linux RV64 translation units. It compared the resulting names with `__has_builtin` for GCC 14 through 16 and Clang 17 through 23. Both baseline compilers provide `__builtin_bit_cast`, `__builtin_dynamic_object_size`, overflow checks and `__atomic_*` operations. [GCC 15 type traits](https://github.com/gcc-mirror/gcc/blob/releases/gcc-15/gcc/cp/cp-trait.def) and [Clang C++23 support](https://clang.llvm.org/cxx_status.html#cxx23) explain why checking only the language version misses dependencies.

Some builtins are optional. GCC takes the shift fallback for rotates. Clang uses the fallback for `__builtin_assoc_barrier`. The `micron::is_within_lifetime` helper requires `__builtin_is_within_lifetime`, available in the tested Clang 20 through 23 releases and absent in GCC 14 through 16. The function compile test checks both availability and constant evaluation. The client and daemon in Chef also linked on amd64 with GCC 15.3 and Clang 21.1.

## Build on Linux

Install the RISC-V Linux GCC cross driver, Clang, LLD and `qemu-riscv64-static`. Bootstrap the local Duck driver and point it at the matching CRT.

```sh
sh scripts/bootstap_duck.sh
bin/duck test tests/build/riscv64.cpp --riscv64 --gcc -k --std c++23 -O2 --start ./start -i . -i src -i tests --timeout 90
bin/duck test tests/build/riscv64_direct.cpp --riscv64 --clang -k --direct --std c++23 -Oz --gc --start ./start -i . -i src -i tests --timeout 90
bin/duck batch duckfiles/riscv64.duck
bash scripts/check_duck_parse.sh
python3 scripts/check_syscall_tables.py
```

The batch compiles every source in `tests/compiletests` to real objects with each compiler and runs both startup modes plus allocator, vector, threading, synchronization and math suites. Micron tests return 1 for success. Duck converts that sentinel into a successful test result. Inspect the resulting ELF with `readelf -hlA` and `nm -u`. Expect a static executable, no interpreter, no unresolved symbols and no V requirement.

Both compilers use `-ffreestanding` and link without libc, libstdc++, pthreads or a target sysroot. Clang gives `main` C++ linkage in this mode. LLD reads `start/main_riscv64.ld` to resolve the CRT entry for zero, two or three arguments. An explicit C linkage entry also works. Direct startup initializes the stack and TLS and skips constructors.

## Full-system checks

After the Duck batch, boot the same test executables on a Linux kernel with initramfs, procfs and a serial console. The runner needs `qemu-system-riscv64`, OpenSBI, `cpio` and `gzip`. Set `IMAGE` to an uncompressed riscv64 Linux kernel. The [Debian 13 installer kernel](https://deb.debian.org/debian/dists/trixie/main/installer-riscv64/current/images/netboot/debian-installer/riscv64/linux) was used for this check.

```sh
sh scripts/check_riscv64_linux.sh "$IMAGE" --all
sh scripts/check_riscv64_linux.sh "$IMAGE" bin/run-gcc/sync_futex bin/run-clang/math_blas1
```

With no test arguments the runner checks both runtime binaries. It creates a temporary initramfs, starts a two-hart guest with 512 MiB of RAM and V disabled, and grades each child by its exit status. The serial log identifies each binary by number. An unexpected exit, signal or timeout fails the run.

For FreeBSD and NetBSD, follow the cross-build commands in the corresponding README. The tested guest disks were the FreeBSD 15.2 UFS raw image and the NetBSD 11.99.11 riscv64 image. Decompress each into a scratch file. Set `DISK` to the raw file and `UBOOT` to the [QEMU RISC-V S-mode U-Boot](https://docs.u-boot.org/en/latest/board/emulation/qemu-riscv.html) binary. Use a disposable snapshot and a writable guest directory for the tests.

```sh
qemu-system-riscv64 -M virt -cpu rv64,v=false -smp 2 -m 1024 -nographic -nic none \
  -bios default -kernel "$UBOOT" -device virtio-blk-device,drive=drive0 \
  -drive "if=none,id=drive0,file=$DISK,format=raw,snapshot=on"
```

## Validation record

- All 42 Linux cases passed under QEMU user mode and again on Linux 6.12.117 in QEMU 11.1.4. The matrix includes the small-memory profile. Each compiler built 48 compile-test objects. The four-worker atomic flag test passed 50 consecutive user-mode runs per compiler.
- FreeBSD 15.2 and NetBSD 11.99.11 passed the runtime, direct-start, TLS bounds, atomic flag and OS-specific ABI tests on the supplied guest disks.
- The standalone image on `barebones` passed the QEMU virt demo and ELF checks with both compilers. The board example uses a 1 MiB allocator pool, a 64 KiB stack and a 4 MiB memory layout. Hardware validation remains open.

## Implementation checkpoints

1. **Dispatch and arithmetic.** `src/bits/__arch.hpp` selects RV64, the scalar SIMD implementations and hardware scalar FMA. Check 32-bit and 64-bit lock-free atomics, integer bit scans, scalar square roots and unaligned memory operations. Keep RVV intrinsics deferred.
2. **Linux ABI.** `src/linux/sys/syscall_riscv64.hpp` passes the number in `a7`, up to six arguments in `a0` through `a5` and returns signed results in `a0`. AArch64 and RV64 share the generic 64-bit table. RV64 adds hardware probe and instruction-cache flush at 258 and 259. Check [Linux syscall assignments](https://github.com/torvalds/linux/blob/master/scripts/syscall.tbl), file metadata, signals and the clone argument order when updating the ABI.
3. **Runtime.** Initialize `gp` before relaxation can use it, install `tp` at the TLS image, then start workers with independent TLS. Exercise both the kernel and QEMU user mode because syscall availability differs. The fiber switch preserves integer and FP callee-saved registers, stack, return address and FP control state.
4. **Memory budget.** The OS profile sets `MICRON_ABC_VA_RESERVE_SIZE` to 256 MiB unless the application specifies it. This bounds the virtual window on small address spaces. It does not allocate that much physical RAM up front. Set overrides consistently in every translation unit including startup. Make allocator implementation changes in the sibling `fibmalloc` development tree and vendor them only after upstream tests pass.
5. **Tooling.** Duck and Chef accept `--riscv64 -k` for Linux. Use the BSD cross scripts in the corresponding trees. Run their ABI tests on the matching guest kernels. On `barebones`, use the separate `examples/metal` instructions and boot test.

## Next milestones

- Choose a physical RV64 board. On `barebones`, replace the virtual board memory map, reset assumptions, timer and diagnostic hooks. Measure image size, stack high-water mark, heap use and interrupt latency against that board's RAM and flash limits. Validate reset and trap reporting on hardware before expanding to additional boards.
- On OS targets, repeat the runtime and ABI suites on hardware, including long-running contention, signal delivery and low-memory tests. Keep the full-system guest checks as regression gates.
- Evaluate RVV only after the scalar baseline has measurements and a board with V is available. Preserve identical public behavior and a scalar build.

This first port excludes RV32, hosted builds, exception unwinding, MX, attach, PIE and sanitizers. The ELF reader supports ordinary RV64 RELA records. Dynamic TLS relocations and a complete dynamic loader are outside the current validation scope.
