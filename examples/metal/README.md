# micron on bare metal

`mc::vector`, `mc::hopscotch_map`, `mc::string`, sort, hash and `println` — running on a machine
with no operating system. 

```sh
make                # build the i386 image and run the object gate
make run            # boot it under qemu and grade the result
make ARCH=arm64 run # ... and any of i386 amd64 arm32 arm64 riscv64 stm32
make all-images     # build + gate all six
```

## Architecture Support

The demo boots on i386, amd64, ARMv7-A, AArch64, STM32 Cortex-M and RV64GC under QEMU.

## Compiler Support

The demo supports only GCC and Clang (LLVM). It uses GNU-style inline assembly and compiler attributes for ELF sections and weak symbols. The estimated minimum versions are **GCC 15** and **Clang 21**.

## RV64GC on QEMU virt

Bootstrap Duck from this checkout and run these commands from `examples/metal`.

```sh
make ARCH=riscv64 all run
make ARCH=riscv64 DUCK_ARCH="--riscv64 --minsize --clang" all run
```

These builds require the RISC-V GNU binutils for image checks and `qemu-system-riscv64` for execution. GCC uses the `riscv64-linux-gnu` cross driver. Clang uses the bare-metal ELF target and LLD. Duck uses the integer subset `rv64imac_zicsr`, LP64 and the medany code model. The image has no OS runtime, floating-point, vector or TLS dependency.

The board starts in machine mode at `0x80000000` with `-bios none`. Only hart zero runs the application. The other hart parks before touching the stack. The linker bounds the image, 64 KiB stack and heap to the first 4 MiB of RAM. The demo gives the fixed allocator a 1 MiB pool. The [QEMU virt memory map](https://github.com/qemu/qemu/blob/master/hw/riscv/virt.c) supplies the UART, machine timer and test finisher. Replace those hooks and the linker layout before booting a physical board.

The image check rejects an unexpected reset address, executable writable segments, floating-point or vector ISA attributes, syscalls, TLS and unresolved symbols. The boot test checks nested interrupt masking, constructors, allocator-backed containers and serial output. It requires `ALL CHECKS PASSED` and a zero QEMU exit code.

Example output for the default i386 build with an 8 MiB pool. The RV64 demo uses 1 MiB from the board page allocator.

```
micron-metal: image entered, no OS underneath
micron-metal: port::page_size=64 has_paging=false
micron-metal: pool total=15593472 free=15593472
micron-metal: .init_array ran=true
micron-metal: vector n=4096 sorted=true sum=204590517 min=22 max=99985
micron-metal: map n=2048 sum=6288384 expected=6288384 ok=true
micron-metal: string len=652 head_ok=true ok=true
micron-metal: addr_readable stack=true static=true heap=true null_rejected=true
micron-metal: pool free after=7204864 (was 15593472)
micron-metal: ALL CHECKS PASSED
