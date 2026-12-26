#!/usr/bin/env python3
# Copyright (c) 2026 David Lucius Severus. Boost Software License 1.0.
"""Check local inputs and ask Duck to expand every manifest without building."""

from pathlib import Path
import os
import platform
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
SUITES = Path("duckfiles")


def check_line(line):
    tokens = line.split()
    if not tokens or line.startswith("#"):
        return
    inputs = [Path(t) for t in tokens if t.startswith(("benches/", "examples/", "tests/", "duckfiles/"))]
    if not inputs or not all(p.exists() and p.resolve().is_relative_to(ROOT) for p in inputs):
        raise ValueError(f"missing or invalid input in {line}")
    if tokens[0] == "batch":
        if not all(p.parent == SUITES and p.suffix == ".duck" for p in inputs):
            raise ValueError("use a manifest under duckfiles/")
        return
    if tokens[0] == "test" and ("--timeout" not in tokens or int(tokens[tokens.index("--timeout") + 1]) <= 0):
        raise ValueError("test needs a positive timeout")
    options = list(zip(tokens, tokens[1:]))
    if ("-i", ".") not in options:
        raise ValueError("missing local include root")
    if set(tokens) & {"-k", "-ke", "--wasm32"} and not any(
        flag == "--start" and Path(value) == Path("start") for flag, value in options
    ):
        raise ValueError("missing local start directory")
    output = Path(tokens[tokens.index("-o") + 1])
    if not output.is_relative_to("bin") or ".." in output.parts:
        raise ValueError(f"unexpected output directory {output}")


def main():
    os.chdir(ROOT)
    duck = os.environ.get("DUCK", "bin/duck" if Path("bin/duck").is_file() else "duck")
    suites = sorted(SUITES.glob("*.duck"))
    if not suites:
        sys.exit("no Duck manifests found")
    targets = {p.resolve() for p in suites}
    for link in Path("tests").rglob("*.duck"):
        if not link.is_symlink() or link.resolve() not in targets:
            sys.exit(f"{link} must point to a manifest in {SUITES}")
    for path in suites:
        for i, line in enumerate(path.read_text().splitlines(), 1):
            try:
                check_line(line)
            except (ValueError, IndexError) as error:
                sys.exit(f"{path}:{i} {error}")
        native_arm = platform.machine() in ("arm64", "aarch64")
        if path.name == ("verify_compile_gcc.duck" if native_arm else "verify_compile_gcc_arm64.duck"):
            continue  # inputs checked above, GCC driver is native-only
        result = subprocess.run([duck, "splat", str(path)], stdout=subprocess.PIPE)
        if result.returncode or not result.stdout.strip():
            sys.stderr.buffer.write(result.stdout[-2000:])
            sys.exit(f"Duck could not expand {path}")
    print(f"Checked {len(suites)} Duck manifests. No builds or tests executed.")


if __name__ == "__main__":
    main()
