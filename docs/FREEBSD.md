# FreeBSD port

The `bsd` worktree contains the native FreeBSD port. Keep it separate from
the Linux checkout, including the ignored `bin/` and `external/` directories.
Use [INSTALL](../INSTALL) to provision, build and test. FreeBSD 14.5 was tested
on i386 with SSE2 and amd64. FreeBSD 15.2 was tested on amd64 and AArch64.
The i386 ABI uses 32-bit pointers and time values with 64-bit file offsets.
Use a compiler target matching the guest release. The cross helper defaults
to 14.5 on i386 and 15.2 elsewhere.

```sh
python3 scripts/cross_freebsd.py i386 tests/rigor/freebsd.cpp
python3 scripts/cross_freebsd.py amd64 --release 14.5 tests/rigor/freebsd.cpp
```

On 14.5, `pidfd_open` and `renameat2` with nonzero flags return
`-error::op_not_supported`. A zero-flags rename uses `renameat`.

## Kernel boundary

Include `<micron/syscall.hpp>` for the raw interface and `<micron/bsd/...>`
for the native wrappers. The wrappers define their own ABI types and constants.
Mixing the two branches' headers or passing structures from the old ABI can
silently change field offsets, flag meanings and request numbers.

```cpp
#include <micron/syscall.hpp>
#include <micron/errno.hpp>

long send_message(int fd)
{
  constexpr char message[] = "hello\n";
  long n;
  do {
    n = micron::syscall(SYS_write, fd, message, sizeof(message) - 1);
  } while (n == -micron::error::interrupted);
  return n;
}
```

The raw function accepts up to eight arguments. On i386 the syscall
number goes in eax and the arguments follow the return address on the stack.
Pass file offsets as 64-bit values, including zero. The `lseek` wrapper
combines edx and eax to preserve the full offset. On amd64 the seventh
and eighth arguments follow the reserved return slot on the user stack.
On AArch64 the arguments occupy x0 through x7 and the number goes in x8.
The assembly consumes the carry flag and returns the first result or a
negative FreeBSD errno.
A raw call leaves micron's thread-local errno alone. Use the wrapper for
calls with special return conventions, such as `clock_nanosleep`.

The number table in `src/bits/__syscall_codes.hpp` follows the release
headers. Compare against each release when updating the ABI.

```sh
python3 scripts/check_syscall_tables.py /usr/include/sys/syscall.h
```

The [ABI checker](../scripts/check_freebsd_abi.py) compares independent C and
freestanding C++ translation units. It reads constants from Clang's target IR,
so neither a guest executable nor a link step is needed. It checks the widths,
signedness and alignment of native types, selected field offsets and sizes,
matching macro values, ioctl encodings and wait-status decoding. The C probe
needs the full FreeBSD include tree. On a FreeBSD host omit the target and
sysroot options to check the native headers.

```sh
python3 scripts/check_freebsd_abi.py --target i386 --sysroot "$I386_SYSROOT"
python3 scripts/check_freebsd_abi.py --target amd64 --sysroot "$AMD64_SYSROOT"
python3 scripts/check_freebsd_abi.py --target aarch64 --sysroot "$AARCH64_SYSROOT"
```

## Interfaces

| Area | FreeBSD implementation |
| --- | --- |
| Startup | FreeBSD ELF branding, native argument vector, auxiliary vector, stack bounds, TLS, constructors and teardown in `start/` |
| Virtual memory | Native mmap, mprotect, madvise, mincore and shared memory. The allocators use the same mapping layer as the loader. |
| Processes | fork, execve, wait4, process descriptors, native signal masks and actions, resource limits and process affinity |
| System information | sysctl for CPU, memory, process records, per-process mappings and auxiliary vectors. No procfs mount is required. |
| Threads | thr_new, thr_self, thr_exit and kernel exit notification for the freestanding backend. Hosted builds use pthreads through libthr. Word waits and wakeups use _umtx_op. |
| Descriptors | FreeBSD open flags, fcntl, stat, statfs, directory records, pipes, Unix sockets, poll, kqueue, extattr, terminal and disk controls |
| Time | Native clock IDs, clock_gettime, nanosleep, timers and timezone file reads |
| Security | `<micron/sec.hpp>` exposes Capsicum capability mode and descriptor rights. Applications choose their own rights and pre-open resources. |
| ELF | [Host and module loading](DYNAMIC_HOST.md) includes non-PIE load bias, the VM map and auxiliary library filters. |

## Signal waits and clocks

When a wait includes `SIGCONT` with the default disposition, micron installs a
temporary process-wide handler so that FreeBSD queues the signal for the waiting
thread. Waiters share the handler. The last waiter restores the original action
if the temporary handler is still installed. Coordinate concurrent calls to
`sigaction` for this signal with the waits.

`clock_t` counts 128 ticks per second. The `monotonic_raw` compatibility name
uses FreeBSD's `CLOCK_MONOTONIC_PRECISE`. It offers no guarantee of an
unadjusted hardware frequency.

## File I/O

Use the path or descriptor overload of `is_virtual_file` when possible. Those
overloads query the filesystem directly. A `stat_t` alone requires a mount
lookup, which can fail in a restricted environment. The helper treats regular
files on procfs and other pseudo-filesystems as virtual.

Anonymous memory files support growth on write and optional seals. For
`MFD_HUGETLB`, micron selects the FreeBSD shared-memory page index from
`hw.pagesizes`. The `allocator_huge` mapping uses `MAP_ALIGNED` for virtual
address alignment. The VM controls physical superpage promotion.

The `io::flash` queue stores stable FreeBSD AIO control blocks until
`aio_return` reaps them. Keep buffers and descriptors alive through completion.
The queue reports in submission order, so a slow early request can delay
later completions. Simple positional helpers and some file batches execute
synchronously.

Coroutine stream operations park on a scheduler-owned kqueue. A user event
wakes the timer thread when a worker adds a deadline. Resumption checks the
descriptor again so the kernel never needs a pointer to a coroutine frame.
The scheduler checks cancellation periodically on silent descriptors. If
a filter cannot be installed it retries on a short timer. Timeouts bound
readiness waits. They cannot interrupt an already running blocking syscall.
Regular-file, metadata and buffered copy operations can occupy a worker.
Use nonblocking descriptors for streams with competing readers or writers.

## Differences from the Linux branch

Linux-specific ring operations, pipe tee, clone flags, namespaces, keyrings,
Landlock, SELinux, seccomp policies, Linux module controls and Linux mount
interfaces have been retired. Use the native process, event and capability
interfaces where applicable. Poll and word-wait helpers preserve common
semantics. Unsupported word-wait operations return an error. Process
statistics with no corresponding kernel field remain zero. Some metadata,
extended-attribute flags and device controls have no direct translation.
The historical offline reference and benchmark baselines predate this port.

## Benchmarks

The in-tree benchmarks use `benches/_bsd_bench.hpp`. Timing-only workloads
need a clock. Process counters require the FreeBSD hwpmc module, permission
to allocate PMCs and a PMU exposing the requested events. The adapter queries
the module's assigned syscall slot at run time. It uses Intel architectural
programmable counters on amd64 and Arm PMUv3 events on AArch64. Model-specific
Intel cache and TLB events require explicit event and unit-mask selectors
via `MICRON_PMC_L1D`, `MICRON_PMC_L1D_MISS` and `MICRON_PMC_DTLB_MISS`.
Counter setup errors stop the benchmark. A virtual CPU can expose a counter
that always reads zero. Check event support before interpreting results.
The pinned external bbench executable is a historical Linux artifact.

## Validation

Run the [Duck suites](../tests/README.md) from the checkout root. The
`bsd` batch covers native ABI, files, process control, clocks, threads,
TLS, exception entry, MX, coroutine readiness and ELF lookup. The standalone
ABI test uses indirect mmap and sendfile calls to exercise stack arguments,
checks an error return, and runs an exec and wait round-trip. Tests use the
Snowball pass status of 1. Duck returns 0 for a successful batch.
