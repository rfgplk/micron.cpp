# NetBSD startup

Link one matching entry stub. NetBSD supplies a pointer to `ps_strings` in
`ebx` on i386, `rbx` on amd64 and `x2` on AArch64. Each stub extracts argc, argv and envp,
locates auxv after the environment terminator and calls the C++ entry on a
16-byte aligned stack. Preserve the `.note.netbsd.ident` note for NetBSD 11.1.

The normal entry initializes stack bounds, auxv and TLS before constructors.
The direct entry skips global constructors and the normal shutdown sequence.
MX uses the descriptor in `src/attach/mx_entry.hpp`. Continuations enter the
runtime supplied by the host. Freestanding worker stacks and TLS remain live
until `_lwp_wait` confirms that the worker has exited.

Use the matching `start/` with `--start ./start -i . -i src`. The branch's
installed CRT lives in `/usr/local/libexec/micron`.
