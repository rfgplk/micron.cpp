#!/usr/bin/env python3
# Distributed under the Boost Software License, Version 1.0.
"""Cross-link a freestanding FreeBSD program without a host or target sysroot."""

import argparse
import os
from pathlib import Path
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=("i386", "amd64", "aarch64"))
    parser.add_argument("--release", choices=("14.5", "15.2"), help="defaults to 14.5 on i386 and 15.2 elsewhere")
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
    target = "x86_64" if args.arch == "amd64" else args.arch
    release = args.release or ("14.5" if args.arch == "i386" else "15.2")
    if args.arch == "i386" and release != "14.5":
        parser.error("FreeBSD i386 requires --release 14.5")
    stub = "mx/start" if args.mx else "direct" if args.direct else "start"
    crt = root / "start"
    suffix = {"i386": "_i386.s", "amd64": ".s", "aarch64": "_arm64.s"}[args.arch]
    # As in Duck, Clang needs hosted main linkage even with our own CRT.
    cmd = [os.getenv("CXX", "clang++"), "--no-default-config",
           f"--target={target}-unknown-freebsd{release}", "-fuse-ld=lld",
           "-std=c++23", "-O2", "-fhosted", "-fno-builtin",
           "-D__micron_freestanding=1", "-fno-stack-protector", "-fno-pie",
           "-static", "-nostdlib", "-nostdinc", "-Wno-unused-command-line-argument",
           f"-I{root}", f"-I{root}/src", f"-I{root}/tests",
           crt / (stub + suffix), crt / "start.cpp"]
    if args.arch == "i386":
        cmd.append("-march=pentium4")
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
