#!/usr/bin/env python3
# Distributed under the Boost Software License, Version 1.0.
"""Keep compiler and target detection in the two architecture headers."""

from pathlib import Path
import re
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
DETECTION = {"src/bits/__arch.hpp", "src/bits/__compilers.hpp"}
SOURCE = {"", ".h", ".hh", ".hpp", ".inc", ".c", ".cc", ".cpp", ".cxx", ".s", ".S"}
# allocator options and compatibility probes for declarations in foreign headers
LOCAL = {
    "__ABC_AMD64", "__ABC_EMBED", "__ABC_ENTERPRISE", "__BB_KERNEL", "__BB_SMALL", "__BB_TINY",
    "__ARM_NEON_H", "__IMMINTRIN_H", "__MM_MALLOC_H_INCLUDED", "__COMPILED_WITH_GLIBC",
    "__THROW", "__THROWNL", "____sigset_t_defined", "__attribute_deprecated__",
    "__nonnull", "__restrict", "__mc_libgcc_sym",
}
# the port interfaces are shared with c and the native allocator is generated upstream
FILE_GUARDS = {
    "src/port/backends/__kport_abi.hpp": {"__cplusplus"},
    "src/port/backends/__mport_abi.hpp": {"__cplusplus"},
    "src/memory/allocation/bbmalloc/config.hpp": {"__OPTIMIZE_SIZE__", "__cpp_exceptions"},
}
CONDITION = re.compile(r"^[ \t]*#[ \t]*(?:if|elif)(?:n?def)?\b((?:\\\n|[^\n])*)", re.M)
IDENTIFIER = re.compile(r"\b(?:__\w+|_M_\w+|_MSC_\w+|_WIN\w+|_ILP32|_LP64)\b")


def violations(source):
    for match in CONDITION.finditer(source):
        expression = match[1].split("//", 1)[0]
        expression = re.sub(r"__micron_has_builtin\(\s*__builtin_\w+\s*\)", "", expression)
        for name in IDENTIFIER.findall(expression):
            if name not in LOCAL and not name.startswith(("__micron", "__MICRON")):
                yield source.count("\n", 0, match.start()) + 1, name


def main():
    files = subprocess.check_output(
        ["git", "ls-files", "-z", "src", "start", "tests", "examples", "tools", "benches"],
        cwd=ROOT, text=True,
    )
    checked = failed = 0
    for name in files.rstrip("\0").split("\0"):
        path = ROOT / name
        if name in DETECTION or path.suffix not in SOURCE or not path.is_file():
            continue
        checked += 1
        for line, macro in violations(path.read_text(errors="replace")):
            if macro in FILE_GUARDS.get(name, ()):
                continue
            print(f"{name}:{line} use a guard from bits/__arch.hpp for {macro}", file=sys.stderr)
            failed += 1
    print(f"{checked} source files checked, {failed} direct compiler guards")
    return int(bool(failed))


if __name__ == "__main__":
    sys.exit(main())
