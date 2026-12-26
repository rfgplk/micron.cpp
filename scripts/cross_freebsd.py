#!/usr/bin/env python3
# Distributed under the Boost Software License, Version 1.0.
"""Cross-link a freestanding FreeBSD program without a host or target sysroot."""

import argparse
import os
from pathlib import Path
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=("amd64", "aarch64"))
    parser.add_argument("sources", nargs="+", type=Path)
    parser.add_argument("-o", type=Path)
    parser.add_argument("--eh", action="store_true")
    entry = parser.add_mutually_exclusive_group()
    entry.add_argument("--direct", action="store_true")
    entry.add_argument("--mx", action="store_true")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.o or root / "bin" / f"{args.arch}.{args.sources[0].stem}"
    out.parent.mkdir(parents=True, exist_ok=True)
    target = "x86_64" if args.arch == "amd64" else "aarch64"
    stub = "mx/start" if args.mx else "direct" if args.direct else "start"
    crt = root / "start"
    suffix = "_arm64.s" if args.arch == "aarch64" else ".s"
    # As in Duck, Clang needs hosted main linkage even with our own CRT.
    cmd = [os.getenv("CXX", "clang++"), "--no-default-config",
           f"--target={target}-unknown-freebsd15.2", "-fuse-ld=lld",
           "-std=c++23", "-O2", "-fhosted", "-fno-builtin",
           "-D__micron_freestanding=1", "-fno-stack-protector", "-fno-pie",
           "-static", "-nostdlib", "-nostdinc", "-Wno-unused-command-line-argument",
           f"-I{root}", f"-I{root}/src", f"-I{root}/tests",
           crt / (stub + suffix), crt / "start.cpp"]
    if args.arch == "aarch64":
        cmd.append("-mno-outline-atomics")
    if args.mx:
        cmd.append("-DMICRON_MX_START")
    if args.eh:
        cmd.extend(["-D__micron_eh", "-fexceptions", "-frtti",
                    "-fasynchronous-unwind-tables", "-Wl,--eh-frame-hdr", crt / "eh_runtime.cpp"])
    else:
        cmd.extend(["-fno-exceptions", "-fno-rtti"])
    subprocess.run([*cmd, *args.sources, "-o", out], check=True)


if __name__ == "__main__":
    main()
