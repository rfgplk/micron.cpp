#!/usr/bin/env python3
"""check all fft bins then time the hosted adapters on one linux cpu"""
import argparse
import array
import csv
import math
import os
from pathlib import Path
from statistics import median
import subprocess
import sys


LENGTHS = {
    "c2c": (16, 32, 64, 256, 512, 1000, 1009, 1024, 4096, 16384, 65536),
    "inverse": (1009, 1024),
    "square": (32, 128),
    "r2c": (257, 1000, 1024, 4096),
    "c2r": (257, 1000, 1024, 4096),
    **{op: (127, 1024) for op in ("dct1", "dct2", "dct3", "dct4", "dst1", "dst2", "dst3", "dst4")},
    **{op: (127, 1024) for op in ("dht", "fftw_hc", "fftw_inv", "fftpack_hc", "fftpack_inv")},
    "dht2d": (32, 128),
}

# keep each group within the available haswell counters
GROUPS = (
    ("cycles", "instructions", "idq_uops_not_delivered.core", "uops_issued.any", "uops_retired.retire_slots"),
    ("cycles", "resource_stalls.any", "resource_stalls.rs", "cycle_activity.stalls_l1d_pending"),
    ("cycles", "branches", "branch-misses", "uops_executed_port.port_5"),
    ("cycles", "ld_blocks.store_forward"),
)
PROBES = (("c2c", "f64", 1024), ("c2c", "f32", 4096), ("square", "f64", 128), ("c2c", "f64", 1009),
          ("r2c", "f64", 1024), ("c2r", "f32", 4096), ("c2r", "f64", 1000),
          ("dct4", "f64", 1024), ("dht", "f64", 1024),
          ("fftw_hc", "f64", 1024), ("fftpack_inv", "f64", 1024))


def commands(case, baseline):
    op, precision, n = case
    programs = {}
    # the original driver covers complex and real transforms and types ii through iv
    if baseline and op not in ("dht", "dht2d", "dct1", "dst1") and not op.startswith(("fftw_", "fftpack_")):
        programs["before"] = baseline
    for name in ("micron", "pocket", "fftw"):
        if name == "pocket" and op.startswith("fftw_"):
            continue
        if name == "fftw" and (op == "dht2d" or op.startswith("fftpack_")):
            continue
        programs[name] = Path("bin/fft/bench") / ("v_fft_" + name)
    return {name: [str(path.resolve()), op, precision, str(n)] for name, path in programs.items()}


def validate(case, programs):
    op, precision, n = case
    count = n * n if op in ("square", "dht2d") else n
    if op in ("c2c", "inverse", "square"):
        count *= 2
    elif op == "r2c":
        count = 2 * (n // 2 + 1)
    results = {}
    for name, command in programs.items():
        data = subprocess.check_output(command + ["0"])
        values = array.array("d" if precision == "f64" else "f", data)
        if len(values) != count or not all(map(math.isfinite, values)):
            raise ValueError(f"{case} {name} has malformed or nonfinite output")
        results[name] = values
    reference = results.get("fftw", results.get("pocket"))
    scale = max(map(abs, reference))
    errors = {name: max(abs(x - y) for x, y in zip(actual, reference)) / scale
              for name, actual in results.items()}
    if max(errors.values()) > (2e-12 if precision == "f64" else 2e-5):
        raise ValueError(f"{case} relative infinity norm errors {errors}")
    return errors


def measure(command, samples):
    lines = subprocess.check_output(command + [str(samples)], text=True).splitlines()
    if len(lines) != samples:
        raise ValueError(f"{command} returned an unexpected sample count")
    return [int(ns) / int(n) for n, ns in csv.reader(lines)]


def counters(command, group, iterations):
    events = "{" + ",".join(name + ":u" for name in group) + "}"
    run = subprocess.run(["perf", "stat", "-x,", "-e", events, "--", *command, "1", str(iterations)],
                         text=True, capture_output=True, check=True)
    records = {row[2].split(":")[0]: row for row in csv.reader(run.stderr.splitlines()) if len(row) >= 5}
    for event in group:
        row = records.get(event)
        if not row or not row[0].isdigit() or float(row[4]) < 99:
            raise RuntimeError(f"unavailable or multiplexed counter {event}\n{run.stderr}")
    return [int(records[event][0]) for event in group]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path, help="saved unmodified v_fft_micron executable")
    parser.add_argument("--cpu", type=int, default=min(os.sched_getaffinity(0)))
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--samples", type=int, default=7)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--perf", action="store_true", help="report raw Haswell perf stat groups instead of timings")
    mode.add_argument("--check", action="store_true", help="check numerical agreement without timing")
    args = parser.parse_args()
    if not 1 <= args.samples <= 1000 or args.rounds < 1:
        parser.error("positive rounds and 1..1000 samples required")
    os.sched_setaffinity(0, {args.cpu})
    os.environ["LC_ALL"] = "C"
    writer = csv.writer(sys.stdout, lineterminator="\n")
    cases = [(op, prec, n) for op, sizes in LENGTHS.items() for n in sizes for prec in ("f32", "f64")]
    if args.perf:
        cases = PROBES
        writer.writerow(["op", "precision", "n", "program", "round", "iterations", "group", "event", "count"])
    else:
        writer.writerow(["op", "precision", "n", "program", "relative_linf", "median_ns", "samples_ns"])
    for case in cases:
        programs = commands(case, args.baseline)
        errors = validate(case, programs)
        results = {name: [] for name in programs}
        order = list(programs)
        for r in range(0 if args.check else args.rounds):
            for name in order:
                cmd = programs[name]
                if args.perf:
                    iters = max(100, round(100_000_000 / median(measure(cmd, 3))))
                    for i, group in enumerate(GROUPS):
                        for event, total in zip(group, counters(cmd, group, iters)):
                            writer.writerow([*case, name, r, iters, i, event, total])
                else:
                    results[name].extend(measure(cmd, args.samples))
            order = order[1:] + order[:1]
        if not args.perf:
            for name, times in results.items():
                writer.writerow([*case, name, f"{errors[name]:.4g}", f"{median(times):.2f}" if times else "",
                                 " ".join(f"{t:.2f}" for t in times)])
        sys.stdout.flush()


if __name__ == "__main__":
    main()
