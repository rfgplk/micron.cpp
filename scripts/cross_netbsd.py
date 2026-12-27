#!/usr/bin/env python3
# Distributed under the Boost Software License, Version 1.0.
"""Build NetBSD executables with Chef, Clang and LLD from the checkout root."""

import argparse
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
ARCHES = {"i386": ("i386", ["--i386", "--isa", "base"]),
          "amd64": ("x86_64", ["--x86", "--isa", "base"]), "aarch64": ("aarch64", ["--arm64"])}


def test_lines(path):
    for line in path.read_text().splitlines():
        words = shlex.split(line, comments=True)
        if not words:
            continue
        if words[0] == "batch":
            yield from test_lines(ROOT / words[1])
        elif words[0] == "test":
            yield words[1:]
        else:
            raise ValueError(f"unknown command in {path}  {line}")


def suite_commands(hosted, arch, directory):
    seen = set()
    for words in test_lines(ROOT / "duckfiles/bsd_audit.duck"):
        if hosted == ("-k" in words or "-ke" in words):
            continue
        limit = int(words[words.index("--timeout") + 1])
        for opt in ("--timeout", "-o"):
            if opt in words:
                i = words.index(opt)
                del words[i:i + 2]
        if "--clang" not in words:
            words.append("--clang")
        if tuple(words) not in seen:
            seen.add(tuple(words))
            source = ROOT / words[0]
            if source.is_dir():
                names = [p.stem for p in sorted(source.glob("*.cpp"))]
            else:
                names = [source.stem if words[1].startswith("-") else words[1]]
            yield ["build", *arch, *words, "-o", str(directory)], names, limit


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=ARCHES)
    parser.add_argument("source", nargs="?", type=Path)
    parser.add_argument("-o", type=Path, help="output executable or suite directory")
    parser.add_argument("--suite", action="store_true", help="build the selected part of the BSD regression suite")
    parser.add_argument("--hosted", action="store_true", help="link against the target base system")
    parser.add_argument("--sysroot", type=Path, help="NetBSD base and comp sets for hosted builds")
    parser.add_argument("--eh", action="store_true")
    entry = parser.add_mutually_exclusive_group()
    entry.add_argument("--direct", action="store_true")
    entry.add_argument("--mx", action="store_true")
    args = parser.parse_args()
    if args.suite == bool(args.source):
        parser.error("choose a source file or --suite")
    if (args.suite or args.hosted) and (args.eh or args.direct or args.mx):
        parser.error("entry options require one freestanding source file")
    linker = shutil.which("ld.lld")
    if not linker:
        parser.error("ld.lld is required")
    cpu, arch = ARCHES[args.arch]
    root = args.sysroot.resolve() if args.sysroot else Path("/")
    # chef uses the installed duck recipes; append the netbsd target after their host defaults
    overrides = [f"+--target={cpu}-unknown-netbsd11.1", f"+--ld-path={linker}", f"+--sysroot={root}",
                 "+-Wno-unused-command-line-argument"]
    if args.arch == "i386":
        overrides.append("+-march=pentium4")
    if args.hosted:
        if not (root / "usr/lib/crt0.o").is_file() or not (root / "usr/include/g++").is_dir():
            parser.error("--hosted needs --sysroot with the NetBSD base and comp sets")
        overrides.extend([f"+-L{root}/usr/lib", f"+-B{root}/usr/lib/", f"+-isystem{root}/usr/include/g++",
                          "+-stdlib=libstdc++", "+-lpthread", "+-lgcc_s"])
    else:
        overrides.extend(["x-lgcc", "+-nostdinc", "+-fno-pie"])
    env = dict(os.environ, CCC_OVERRIDE_OPTIONS="# " + " ".join(overrides))
    chef = ["chef", "--no-color"]
    output = args.o.resolve() if args.o else ROOT / "bin" / args.arch
    if args.suite:
        output.mkdir(parents=True, exist_ok=True)
        commands = []
        tests = {}
        for command, names, limit in suite_commands(args.hosted, arch, output):
            commands.append(command)
            for name in names:
                if name in tests:
                    parser.error(f"duplicate output name {name}")
                tests[name] = limit
        manifest = output / ("hosted.list" if args.hosted else "freestanding.list")
        manifest.unlink(missing_ok=True)
        with tempfile.TemporaryDirectory() as work:
            batch = Path(work) / "netbsd.duck"
            batch.write_text("".join(" ".join(line) + "\n" for line in commands))
            subprocess.run([*chef, "batch", "parallel", batch], cwd=ROOT, env=env, check=True)
        for name in tests:
            if not (output / name).is_file():
                parser.error(f"missing test executable {name}")
        manifest.write_text("".join(f"{limit} {name}\n" for name, limit in tests.items()))
    else:
        if not args.o:
            output = output / args.source.stem
        output.parent.mkdir(parents=True, exist_ok=True)
        opts = ["--clang", "--std", "c++23", *arch, "--no-lto", "-O2", "-i", ".", "-i", "src", "-i", "tests"]
        if not args.hosted:
            opts.extend(["-ke" if args.eh else "-k", "-s", "--start", "./start"])
            if args.direct:
                opts.append("--direct")
            if args.mx:
                opts.append("--mx")
        subprocess.run([*chef, "build", *opts, args.source.resolve(), output.name, "-o", output.parent],
                       cwd=ROOT, env=env, check=True)


if __name__ == "__main__":
    main()
