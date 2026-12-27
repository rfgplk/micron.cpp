#!/usr/bin/env python3
"""Import the pinned fibmalloc headers from a sibling checkout."""

import argparse
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parent.parent
DEST = ROOT / "src/memory/allocation/fibmalloc"
REVISION = "ebe5bca076be3e47c568fcb831b36adeab1295db"
INCLUDE = re.compile(rb'^(\s*#\s*include\s*)<micron/([^>]+)>', re.MULTILINE)


# NOTE: adapt signed bit counts and checked slot indices to the allocator types
CONVERSIONS = {
    "arena.hpp": (
        (b"unsigned source = micron::countr_zero(bits);",
         b"unsigned source = unsigned(micron::countr_zero(bits));"),
        (b"r->capacity = usize(cls) * 32;", b"r->capacity = u32(cls) * 32;"),
        (b"return micron::log2_floor(size);", b"return unsigned(micron::log2_floor(size));"),
        (b"slot >= 0 && r->has(slot) ? (r->cls ? r->lengths.get(slot,",
         b"slot >= 0 && r->has(unsigned(slot)) ? (r->cls ? r->lengths.get(unsigned(slot),"),
        (b"i < 0 || !r->has(i)", b"i < 0 || !r->has(unsigned(i))"),
        (b"slot = i;", b"slot = unsigned(i);"),
        (b"slot >= 0 && r.has(slot)", b"slot >= 0 && r.has(unsigned(slot))"),
        (b"slot < 0 || !r->has(slot)", b"slot < 0 || !r->has(unsigned(slot))"),
        (b"unsigned bit = micron::countr_zero(d->ready[word]);",
         b"unsigned bit = unsigned(micron::countr_zero(d->ready[word]));"),
    ),
    "fib_tree.hpp": (
        (b"unsigned source = micron::countr_zero(eligible);",
         b"unsigned source = unsigned(micron::countr_zero(eligible));"),
    ),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--upstream", type=Path, default=ROOT.parent / "fibmalloc")
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--write", action="store_true")
    action.add_argument("--check", action="store_true")
    args = parser.parse_args()

    def git(*command):
        return subprocess.check_output(["git", "-C", args.upstream, *command])

    files = {"LICENSE": git("show", f"{REVISION}:LICENSE").rstrip(b"\n") + b"\n"}
    for name in git("ls-tree", "--name-only", f"{REVISION}:src").decode().splitlines():
        # Micron provides its own umbrella, including the implementation selector.
        if name.endswith(".hpp") and name != "cmalloc.hpp":
            original = git("show", f"{REVISION}:src/{name}")
            for before, after in CONVERSIONS.get(name, ()):
                if before not in original:
                    raise ValueError(f"{name} no longer contains {before!r}")
                original = original.replace(before, after)
            files[name] = INCLUDE.sub(rb'\1"../../../\2"', original)

    if args.write:
        DEST.mkdir(exist_ok=True)
        for name, content in files.items():
            (DEST / name).write_bytes(content)
    wrong = [name for name, content in files.items()
             if not (DEST / name).is_file() or (DEST / name).read_bytes() != content]
    wrong.extend(p.name for p in DEST.glob("*.hpp") if p.name not in files)
    if wrong:
        print("fibmalloc snapshot differs:", ", ".join(sorted(wrong)))
        return 1
    print(f"fibmalloc: verified {len(files) - 1} headers at {REVISION}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
