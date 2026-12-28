#!/usr/bin/env python3
"""Restore Micron's pinned external files without overwriting local copies."""

from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
# This revision contains the freestanding changes to nanoflags and bbench.
REVISION = "b0a8e79867e2974f406c44ce04318a7e9d2af65b"


def main():
    listing = subprocess.run(
        ["git", "ls-tree", "-r", REVISION, "--", "external", "tools/bbench", "tools/vk.xml"],
        cwd=ROOT, capture_output=True, text=True,
    )
    if listing.returncode or not listing.stdout:
        sys.exit(f"Missing Micron's pinned external files. Run git fetch --depth=1 origin {REVISION} and retry.")

    for entry in listing.stdout.splitlines():
        metadata, name = entry.split("\t")
        mode, kind, oid = metadata.split()
        if kind != "blob" or mode not in ("100644", "100755"):
            sys.exit(f"Unexpected file type for {name}")
        dest = ROOT / name
        if dest.exists():
            continue
        dest.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=dest.parent) as temp:
            subprocess.run(["git", "cat-file", "blob", oid], cwd=ROOT, stdout=temp, check=True)
            source = Path(temp.name)
            if name == "external/x86/processor.h":
                source.write_bytes(source.read_bytes().replace(b"micron/linux/sys/time.hpp", b"micron/bsd/sys/time.hpp"))
            if name == "external/bbench/clock.hpp":
                source.write_bytes(source.read_bytes().replace(b"if ( laps.empty() ) return -1.0f;",
                                                               b"if ( laps.empty() ) return -1.0;"))
            if name == "external/arm/parser.h":
                source.write_bytes(source.read_bytes().replace(b"topology_set_cpu(j);",
                                                               b"topology_set_cpu((unsigned long)j);"))
            source.chmod(int(mode, 8) & 0o777)
            dest.hardlink_to(source)
            print(f"Restored {name}")


if __name__ == "__main__":
    main()
