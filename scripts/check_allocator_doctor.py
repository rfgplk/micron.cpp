#!/usr/bin/env python3
# Copyright (c) 2026 David Lucius Severus. Boost Software License 1.0.
"""Run the hosted fibmalloc Doctor probes, including intentional fatal faults."""

import argparse
from pathlib import Path
import resource
import signal
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--clang", action="store_true")
    compiler = "clang" if parser.parse_args().clang else "gcc"
    dest = Path("bin/malloc/doctor") / compiler
    subprocess.run(
        ["bin/duck", "build", "tests/doctor", "--" + compiler, "--std", "c++23",
         "-O2", "--fp", "--no-lto", "--def", "ABCMALLOC_DOCTOR_HELP",
         "-i", ".", "-i", "src", "-i", "tests", "-o", str(dest)],
        cwd=ROOT, check=True,
    )
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))

    def probe(name, arg, expected, *messages, clean=False):
        cmd = [str(dest / name)] + ([arg] if arg else [])
        run = subprocess.run(cmd, cwd=ROOT, timeout=30, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, text=True, errors="replace")
        output = run.stdout
        if (run.returncode != expected or "fibmalloc[doctor]" not in output
                or any(message not in output for message in messages)
                or (clean and ("FAULT" in output or "ANOMALY" in output))):
            raise SystemExit(f"{cmd} returned {run.returncode}, expected {expected} and {messages}\n{output}")
        print("PASS", *cmd)

    probe("selftests", "", 0, "PASS: doctor self-tests", clean=True)
    probe("dtor_order", "", 1, "ALL TESTS PASSED", "anomalies=0", clean=True)
    probe("faults", "", 0, "process-exit leak report", clean=True)
    probe("faults", "double", 0, "FAULT: double free")
    probe("faults", "foreign", 0, "FAULT: unrecognised free")
    probe("faults", "wrongsize", 11, "FAULT: wrong-sized free")
    probe("faults", "corrupt", 0, "slack canary clobbered")
    probe("doctor_mode", "", 0, "FAULT: double free", "FAULT: unrecognised free")
    probe("overflow", "", 0, "slack canary clobbered", "block metadata header INVALID")
    probe("structdump", "", 0, "block metadata header INVALID", "leaks: live tracked pointers")
    for name, arg in [("structdump", "hw"), ("wild", "guard"), ("wild", "null"), ("wild", "noncanon")]:
        mask = ["USR1 USR2"] if name == "wild" else []
        probe(name, arg, -signal.SIGSEGV, "FAULT (hardware): SIGSEGV", *mask)


if __name__ == "__main__":
    main()
