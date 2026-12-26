# FreeBSD startup

Link exactly one entry stub for amd64 or AArch64. The kernel supplies the
initial argument block in rdi or x0. Each stub extracts argc and argv, aligns
the stack and transfers control to its C++ entry. Keep the FreeBSD ABI tag
when linking a freestanding image.

The normal entry initializes stack bounds, auxv and TLS before constructors.
The direct entry skips global constructors and the normal shutdown sequence.
MX uses the descriptor in `src/attach/mx_entry.hpp`. Continuations enter the
runtime supplied by the host. Worker stacks and TLS remain live until the
kernel has signalled completion of thr_exit.

Use the matching `start/` with `--start ./start -i . -i src`. The branch's
installed CRT lives in `/usr/local/libexec/micron`.
