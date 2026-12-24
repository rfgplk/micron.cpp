# High-level Linux APIs in Micron

This review covers the Linux userspace layer on `master`, with priority given to process
lifetime, child I/O and memory ownership on amd64, i386, ARMv7-A and AArch64. Networking
belongs to libjkr and is outside this review. The names in the recommendations below are
proposals. They do not describe new exports.

## What callers can use today

[`<micron/proc.hpp>`](../src/proc.hpp) exposes the [process builder and move-only
child](../src/linux/process/child.hpp). A caller can supply individual arguments, override
or clear the environment, choose a working directory, start a session, apply limits,
redirect descriptors, pipe each standard stream and merge stderr into stdout. `launch`
returns `option<child, spawn_error>`. The first alternative contains the child.
`spawn_or_throw` is available for callers that prefer setup exceptions.

`child::wait`, `try_wait`, `wait_and_collect`, `terminate` and `kill` manage one child.
`communicate` polls the pipes while writing input and collecting output. For a child with large piped output, use `communicate` or read the pipes before
calling `child::wait`. The consuming `wait_for()` step drains piped output and discards
it before returning the status. It takes no duration. Repeated collection preserves the
status only. A destructor closes the pipes and can collect a child that has already exited. A running child may outlive that
destructor, so applications responsible for reaping should retain the child until they wait.

The lower layers already supply [poll and epoll](../src/linux/poll.hpp),
[timer descriptors](../src/linux/process/timer.hpp), [signal sets and handlers](../src/linux/process/signals.hpp),
[resource and child snapshots](../src/linux/process/resource.hpp), [descriptor ownership
and directory iteration](../src/linux/io/ext.hpp), and [file operations](../src/linux/io/sys.hpp).
The main opportunities are in how callers combine these facilities.

## Recommended additions in priority order

### 1. Stable process handles and explicit reaping

[`pidfd_open` and `pidfd_send_signal`](../src/linux/sys/system.hpp) and
[`waitid(P_PIDFD, ...)`](../src/linux/process/wait.hpp) provide the primitives.
A move-only `process_handle` could own a pidfd, offer a borrowed descriptor for polling
and separate observation of an arbitrary process from the right to reap a child.
Acquire the handle while the child is still owned. Return an explicit availability error
when stable identity cannot be guaranteed. A caller could then move a live child to an
opt-in reaper without changing `child` layout or its nonblocking destructor.
Pidfd readiness indicates exit. Collecting the exit status is a separate wait operation.
See [pidfd_open(2)](https://man7.org/linux/man-pages/man2/pidfd_open.2.html) and
[wait(2)](https://man7.org/linux/man-pages/man2/wait.2.html).

**Acceptance checks** should cover a child that exits before registration, observation of a
non-child, moves and double waits, already-reaped children, descriptor reuse and kernels
that reject the requested operation. Every test should check the final open-descriptor count.

### 2. Deadline-aware waiting and bounded communication

Add `wait_until` and `communicate_until` using an absolute monotonic deadline. Accept
independent stdout and stderr budgets or caller-supplied sinks. A result should distinguish
EOF, partial capture, timeout, cancellation, I/O failure and the final child status.
On reaching a capture limit, continue draining or apply an explicit cancellation policy.
An undrained pipe can block the writer. Closing the final reader can deliver SIGPIPE.
See [pipe(7)](https://man7.org/linux/man-pages/man7/pipe.7.html) and
[poll(2)](https://man7.org/linux/man-pages/man2/poll.2.html).

**Acceptance checks** should combine input larger than a pipe with simultaneous output on
both streams, early closure of stdin, a grandchild holding a writer open, repeated signal
interruptions, a zero-byte budget and expiry during a partial write. Verify that timeout
preserves the original deadline and ownership of any live child.

### 3. Multi-process pipelines and launch policies

The builder redirects descriptors and can create a session. A `pipeline` could own the
intermediate pipes and child handles, close every unused pipe end, expose per-stage
statuses, and apply an explicit process-group or per-child shutdown policy. On a failed
middle stage, release all unused descriptors and reap the children already started.
Pipe creation with close-on-exec is described in
[pipe(2)](https://man7.org/linux/man-pages/man2/pipe.2.html).

[`which_into`](../src/linux/process/which.hpp) looks up a command in the caller's
environment. A separate PATH-aware launch operation should resolve using the requested
child environment and working directory, define how it treats empty and relative PATH
entries, and retain argument boundaries. Preserve the current explicit-path operation.
Arguments may contain blanks and empty strings. The kernel accepts an argument vector
and an environment vector as described in [execve(2)](https://man7.org/linux/man-pages/man2/execve.2.html).

The [process snapshot](../src/linux/process/process.hpp) uses bounded argument and
environment vectors. A separate growable builder could report how many entries or bytes
exceeded each limit. The [spawn attributes](../src/linux/sys/spawn.hpp) also expose
`posix_spawn_setcgroup`. Requesting it currently returns an unsupported-operation error.
A future cgroup launch policy should accept a borrowed descriptor and report failures
before the caller treats the child as ready.

**Acceptance checks** should include a three-stage pipeline, failed second launch,
closed descriptors 0 through 2, empty arguments, spaces in an executable path and different
PATH settings in the parent and child.

### 4. Typed signal and file event sources

The [I/O syscall wrappers](../src/linux/io/sys.hpp) expose `signalfd`, `eventfd` and
`inotify_*`. A pollable `signal_source` could own its descriptor, decode complete records
and pair it with a scoped thread signal mask. Document the mask required on other
threads and restore the caller's prior mask on failure. See
[signalfd(2)](https://man7.org/linux/man-pages/man2/signalfd.2.html).

A timer callback dispatcher could consume timer descriptors using the same event loop.
The current [timer constants](../src/linux/sys/time.hpp) include `sigev_thread`, but
Micron does not supply the userspace callback dispatcher for that mode.

A `directory_watch` could own watch IDs, validate each variable-length record before
exposing a borrowed name, pair rename cookies where possible and surface queue overflow
as an explicit rescan request. A rename pair can span reads. See
[inotify(7)](https://man7.org/linux/man-pages/man7/inotify.7.html).

**Acceptance checks** should cover partial batches, invalid record lengths, overflow,
watch removal and re-registration, nonblocking empty reads, nested signal masks and moves
while registered with an [epoll handle](../src/linux/poll.hpp).

### 5. Directory-relative file access and replacement

`openat2` and its resolution flags already exist. A directory owner could carry a
resolution policy across open, stat and traversal and return an owned descriptor or a
specific error. Never silently weaken the requested policy on an unsupported kernel.
See [openat2(2)](https://man7.org/linux/man-pages/man2/openat2.2.html).
A separate replacement operation could stage changes in the destination directory,
check the write and close results, then rename and optionally sync the directory.
`copy_file` checks source and destination identity but an I/O failure can still leave
a partially written destination. Callers need an explicit choice of publication semantics.

**Acceptance checks** should include a hard-linked destination, short writes, path length
limits, unsupported resolution flags, interrupted transfers and cleanup after a failed rename.

### 6. Resource snapshots with explicit availability

[`read_process_capacity`, `for_each_child` and `read_proc_status`](../src/linux/process/resource.hpp)
already cover host memory, cgroup limits, child discovery and process status.
A snapshot type could associate a monotonic timestamp, stable process identity and
field-level availability with these readings. Separate capacity from current use, and
limits from event counters. Keep byte counts 64-bit on 32-bit builds. A missing procfs
entry, an unlimited cgroup value and a measured zero need distinct representations.

**Acceptance checks** should cover a process exiting between samples, a missing procfs
mount, a child in a nested cgroup, large memory values and a changing CPU quota. Use
fixed input records for parser tests so ordinary builds need no privileged setup.

## Compatibility and validation

Prefer additive header-only functions, move-only owners, borrowed views with documented
lifetimes and explicit `option<T, E>` construction results. Preserve signed byte counts
with negative errno for I/O. Keep new state outside existing public layouts. Avoid
implicitly starting reaper threads or changing process-wide signal dispositions.

From the repository root, run the focused suites with the locally bootstrapped Duck.

```sh
bin/duck batch duckfiles/process.duck
bin/duck batch duckfiles/process_cross.duck
bin/duck batch duckfiles/linux.duck
bin/duck batch duckfiles/tls.duck
```

The [process](../tests/rigor/process_runtime.cpp) and [syscall](../tests/rigor/process_syscalls.cpp)
cases exercise launch, wait status, signals, timers and resource handling.
The [poll](../tests/rigor/poll_bounds.cpp), [file](../tests/rigor/linux_io_bounds.cpp)
and [system](../tests/rigor/linux_system.cpp) tests cover event capacity, empty descriptor
sets, interleaved directory offsets, self-copy, time conversion, wide file locks and
bounded parsing. The ABI checks follow the contracts for
[epoll_wait](https://man7.org/linux/man-pages/man2/epoll_wait.2.html),
[getdents64](https://man7.org/linux/man-pages/man2/getdents.2.html),
[sendfile](https://man7.org/linux/man-pages/man2/sendfile.2.html) and
[record locking](https://man7.org/linux/man-pages/man2/fcntl_locking.2.html).

These tests exercise existing behavior and the fixes in this review. The acceptance
checks above are proposed for future work. QEMU user mode translates Linux syscalls
through the host kernel. Physical ARM kernels, every kernel version, privileged features
and every scheduling interleaving remain outside these results.
