#!/usr/bin/env python3
# Distributed under the Boost Software License, Version 1.0.
"""Compare micron's native table with one or more FreeBSD sys/syscall.h files."""

import argparse
from pathlib import Path
import re
import subprocess

TABLE = Path(__file__).resolve().parents[1] / "src/bits/__syscall_codes.hpp"


def entries(path, pattern, source=None):
    values = {}
    for name, value in re.findall(pattern, source if source is not None else path.read_text(), re.MULTILINE):
        if name in values:
            raise ValueError(f"{path} duplicates {name}")
        values[name] = value
    if not values:
        raise ValueError(f"{path} has no syscall definitions")
    return values


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("headers", type=Path, nargs="*", default=[Path("/usr/include/sys/syscall.h")])
    parser.add_argument("-v", "--verbose", action="store_true")
    args = parser.parse_args()
    failed = False
    for header in args.headers:
        expected = entries(header, r"^#define\s+(SYS_\w+)\s+(\w+)")
        # the exit alias distinguishes the two supported syscall tables
        release = "15.2" if "SYS__exit" in expected else "14.5"
        source = subprocess.check_output(["clang", "--no-default-config", f"--target=x86_64-unknown-freebsd{release}",
                                          "-std=c++23", "-E", "-P", "-Wno-pragma-once-outside-header", "-x", "c++", TABLE], text=True)
        table = entries(TABLE, r"^inline constexpr __nr_t (SYS_\w+) = (\w+);$", source)
        for name in sorted(table.keys() | expected.keys()):
            mismatch = table.get(name) != expected.get(name)
            if args.verbose or mismatch:
                print(name, "micron", table.get(name), "FreeBSD", expected.get(name))
            failed |= mismatch
        print(header, len(expected), "definitions checked")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
