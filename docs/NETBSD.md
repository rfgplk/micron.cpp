# Micron on NetBSD

The `netbsd` worktree targets little-endian NetBSD 11.1 on i386 with SSE2, amd64 and AArch64.
It retains the `src/bsd/` include paths and the BSD test manifests. Keep the
worktree's CRT, headers and generated binaries together. The `bsd` branch
continues to target FreeBSD and `master` targets Linux.

Include `<micron/version.hpp>` to read `MICRON_KERNEL_TYPE` and
`MICRON_KERNEL_NAME`. An accidental Linux or FreeBSD target fails at compile
time. Run `python3 scripts/check_arch_guards.py` to check the source tree
for direct uses of compiler guards outside the architecture headers.

The GCC 12.5 shipped on NetBSD 11.1 can compile the standalone
kernel and compiler probes. It lacks C++23 features required by the rest
of Micron. Use Clang for the cross builds below. For native Duck builds
with `--gcc`, point `MICRON_GXX` at a GCC 15 or newer C++ driver and
`MICRON_GCC` at the matching C driver.

## Build with Chef

Use a full checkout, Python 3.10 or later, Chef with its Duck recipes, Clang
with both target backends and LLD. Run the following in the checkout root.

```sh
chef help
python3 scripts/provision_externals.py
python3 scripts/cross_netbsd.py i386 tests/rigor/netbsd.cpp
python3 scripts/cross_netbsd.py amd64 tests/rigor/netbsd.cpp
python3 scripts/cross_netbsd.py aarch64 tests/rigor/netbsd.cpp
```

These commands create `bin/i386/netbsd`, `bin/amd64/netbsd` and `bin/aarch64/netbsd`. The default
is a static freestanding C++23 executable with the local CRT. It needs no
target sysroot. Use `--eh` for exceptions or select an alternate entry with
`--direct` or `--mx`. For one source, `-o` names the executable. For a suite
it names the output directory.

The helper submits builds to Chef and sets Clang's target, linker and sysroot
for those jobs. A suite expands [bsd_audit.duck](../duckfiles/bsd_audit.duck)
and its nested batches into a parallel Chef build. Test execution stays in the
guest. The two lists record the names and timeouts from the recipes.

## Prepare a cross sysroot and test bundle

Use a separate directory for each architecture. This example uses the release
ISOs and `isoinfo` on a Linux build host. For i386 set `arch=i386` and
`port=i386`. For AArch64 set `arch=aarch64` and
`port=evbarm-aarch64`.

```sh
set -eu
arch=amd64
port=amd64
iso="/code/OS/NetBSD-11.1-$port.iso"
work=$(mktemp -d)
sysroot="$work/sysroot"
mkdir "$sysroot"
for set in base comp etc; do
    isoinfo -R -i "$iso" -x "/$port/binary/sets/$set.tar.xz" > "$work/$set.tar.xz"
done
for set in base comp; do
    tar -xJf "$work/$set.tar.xz" -C "$sysroot"
done
python3 scripts/check_syscall_tables.py "$sysroot/usr/include/sys/syscall.h"
python3 scripts/check_netbsd_abi.py --target "$arch" --sysroot "$sysroot"
python3 scripts/cross_netbsd.py "$arch" --suite -o "$work/suite"
python3 scripts/cross_netbsd.py "$arch" --suite --hosted --sysroot "$sysroot" -o "$work/suite"
tar -cf "$work/tests.tar" README.md tests/smoke tests/support scripts/run_netbsd.sh -C "$work" suite
```

The ABI check compares target constants and layouts using Clang's LLVM IR.
The hosted suite uses the base-system startup objects, libstdc++ and libpthread.
On a matching installed system, extract `tests.tar` into an empty writable
directory and run the test command below there.

```sh
ulimit -d unlimited
ulimit -c 0
sh scripts/run_netbsd.sh suite/freestanding.list suite/hosted.list
```

Snowball returns 1 for a pass and 6 for a failed assertion. The runner checks
each listed executable and returns 0 only when all pass. Run from the directory
containing `README.md` and `tests/` so relative fixtures resolve.

## Boot the release ISOs in QEMU

For a disposable guest, prepare a read-only virtio disk with the base system
and suite. The example unpacks a tar archive onto a tmpfs inside the guest.

```sh
mkdir -p "$work/root/tmp"
for set in base etc; do
    tar -xJf "$work/$set.tar.xz" -C "$work/root"
done
tar -xf "$work/tests.tar" -C "$work/root/tmp"
tar -cf "$work/transfer" -C "$work/root" .
```

For i386 and amd64, use the boot menu to select a serial console and single-user mode
or use the installer shell on the graphical console.

```sh
qemu-system-x86_64 -accel kvm -cpu host -smp 2 -m 4096 -nic none \
    -serial stdio -boot d -cdrom "$iso" \
    -drive "file=$work/transfer,if=virtio,format=raw,readonly=on"
```

For AArch64, use the AArch64 ISO and matching bundle. Adjust the EDK II firmware
path to the host. Exit the installer to its shell.

```sh
qemu-system-aarch64 -machine virt,gic-version=3 -cpu cortex-a72 -smp 2 -m 4096 \
    -bios /usr/share/edk2/aarch64/QEMU_EFI.fd -nographic -nic none \
    -device virtio-scsi-pci -device scsi-cd,drive=cd,bootindex=1 \
    -drive "if=none,id=cd,file=$iso,format=raw,media=cdrom,readonly=on" \
    -drive "file=$work/transfer,if=virtio,format=raw,readonly=on"
```

In the guest check the console for the virtio disk name. These machines used
`ld0` on i386 and amd64 and `ld4` on AArch64. Mount a tmpfs on `/tmp` with
`mount -t tmpfs tmpfs /tmp` if the installer has not already done so.
Set `disk` accordingly and unpack the bundle.

```sh
disk=ld0
mkdir /tmp/root
cd /tmp/root
tar xpf "/dev/r$disk"
(cd dev && sh MAKEDEV std)
chroot . /bin/sh
export PATH=/bin:/sbin:/usr/bin:/usr/sbin
cd /tmp
uname -a
ulimit -c 0
ulimit -d unlimited
sh scripts/run_netbsd.sh suite/freestanding.list suite/hosted.list
```

For the high-offset mapping test, tmpfs may charge the full 4 GiB hole and
return `ENOSPC`. The test still checks 64-bit seek and read offsets and maps
a shorter file in that case. Run `memory_boundaries` with a writable FFS
working directory to exercise the sparse mapping above 4 GiB.

## Native interfaces and limits

| Area | NetBSD implementation |
| --- | --- |
| Entry | The CRT reads `ps_strings`, initializes auxv and TLS and emits `.note.netbsd.ident`. See [startup](../start/NOTES.md). |
| Kernel calls | All three stubs convert carry and errno into negative errors. On i386 the syscall number goes in eax and arguments follow the stack return address. The 64-bit mmap offset follows a padding word. Use `lseek` for the full edx and eax result. |
| Threads | Freestanding workers use `_lwp_create`, a native context and `_lwp_wait` before stack reuse. Hosted workers use pthreads. Word waits use `__futex`. |
| Processes | Process records and memory maps come from sysctl. Signal actions include a native return trampoline. |
| Files | Native flags, stat, statvfs, directory entries, kqueue, AIO and local sockets. File transfers use a buffered fallback where needed. |
| Time | Native clock IDs and timers. TZif parsing extends recurring month rules within the caller's transition capacity. |
| ELF | [Host lookup and module lifecycle](DYNAMIC_HOST.md) use the process VM map and target ELF structures. |

Capsicum, process descriptors, inotify compatibility, `nmount` and the FreeBSD
quota interface have no implementation here. Unsupported operations report
errors. Use native kqueue for file events. The hardware counter backend in
the BSD benchmark harness is unavailable. Monotonic timing and page fault
counts remain available. No physical input devices or graphics drivers were
required for the guest checks.
