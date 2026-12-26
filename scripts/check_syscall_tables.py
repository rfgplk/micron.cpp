#!/usr/bin/env python3
# Distributed under the Boost Software License, Version 1.0.
"""Compare micron's native table with one or more FreeBSD sys/syscall.h files."""

import argparse
from pathlib import Path
import re

TABLE = Path(__file__).resolve().parents[1] / "src/bits/__syscall_codes.hpp"


def entries(path, pattern):
    values = {}
    for name, value in re.findall(pattern, path.read_text(), re.MULTILINE):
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
    table = entries(TABLE, r"^inline constexpr __nr_t (SYS_\w+) = (\w+);$")
    failed = False
    for header in args.headers:
        expected = entries(header, r"^#define\s+(SYS_\w+)\s+(\w+)")
        for name in sorted(table.keys() | expected.keys()):
            mismatch = table.get(name) != expected.get(name)
            if args.verbose or mismatch:
                print(name, "micron", table.get(name), "FreeBSD", expected.get(name))
            failed |= mismatch
        print(header, len(expected), "definitions checked")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
