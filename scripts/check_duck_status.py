#!/usr/bin/env python3
# Copyright (c) 2026 David Lucius Severus. Boost Software License 1.0.
"""Stop a compiler blocked on a FIFO, leaving a passing test in the output path."""

import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time

BIN = Path(__file__).resolve().parents[1] / "bin"
DUCK = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else BIN / "duck"
FLAGS = ["hold.cpp", "--no-lto", "-o", "out", "stale"]


def interrupt(work, args, expected, sig=signal.SIGKILL):
    proc = subprocess.Popen([DUCK, *args], cwd=work, env=dict(os.environ, HOME=str(work)),
                            start_new_session=True, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    try:
        for _ in range(500):
            children = subprocess.run(["pgrep", "-P", str(proc.pid), "^(clang.*|g[+][+].*)$"],
                                      capture_output=True, text=True)
            ids = children.stdout.split()
            if ids:
                os.kill(int(ids[0]), sig)
                break
            time.sleep(0.01)
        else:
            raise AssertionError(f"no compiler child for {args}")
        proc.wait(timeout=10)
    finally:
        # a compiler helper can still be waiting on the fifo
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        output = proc.communicate(timeout=10)[0]
    assert proc.returncode == expected and str(128 + sig) in output, (args, proc.returncode, output)
    assert "ran-stale" not in output and "1 of 1 targets built" not in output, output


with tempfile.TemporaryDirectory(dir=BIN) as root:
    work = Path(root)
    os.mkfifo(work / "hold.cpp")
    (work / "out").mkdir()
    stale = work / "out/stale"
    stale.write_text("#!/bin/sh\necho ran-stale\nexit 1\n")
    stale.chmod(0o700)
    (work / "batch.duck").write_text("build " + " ".join(FLAGS) + "\n")
    for mode in ("build", "debug", "doctor", "run"):
        interrupt(work, [mode, *FLAGS], 137)
    for mode in ("build parallel", "compile", "link", "test", "test parallel"):
        interrupt(work, [*mode.split(), *FLAGS], 1)
    interrupt(work, ["batch", "batch.duck"], 143, signal.SIGTERM)
    interrupt(work, ["batch", "parallel", "batch.duck"], 1)
    print("ok  signal exits fail builds and skip stale targets")
