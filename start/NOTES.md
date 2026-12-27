# FreeBSD startup

Link exactly one matching entry stub. On i386 the stack starts with argc and
argv. On amd64 and AArch64 the kernel supplies the initial argument block in
rdi and x0 respectively. Each stub extracts argc and argv, aligns
the stack and transfers control to its C++ entry. The CRT in `start.cpp`
emits the FreeBSD ABI tag for the compiler target.

The normal entry initializes stack bounds, auxv and TLS before constructors.
The direct entry skips global constructors and the normal shutdown sequence.
MX uses the descriptor in `src/attach/mx_entry.hpp`. Continuations enter the
runtime supplied by the host. Worker stacks and TLS remain live until the
kernel has signalled completion of thr_exit.

Use the matching `start/` with `--start ./start -i . -i src`. The branch's
installed CRT lives in `/usr/local/libexec/micron`.
