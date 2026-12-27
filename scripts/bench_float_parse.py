"""Measure paired float workloads and conversion kernels with perf stat."""
import argparse
import csv
import os
from pathlib import Path
from statistics import median
import subprocess
import sys


CASES = {
    "float_parse": [prefix + kind + width
                    for width in ("64", "32")
                    for kind in ("short", "long", "mixed", "exp", "tail")
                    for prefix in ("", "prefix_")],
    "float_kernels": (
        "scan_short scan_long parse_short parse_long digits8 digits16 point16 "
        "clinger64 scale64 eisel64 clinger32 scale32 eisel32 decimal64 decimal32 write32 write64"
    ).split(),
}
EVENTS = ("cycles", "instructions", "branches", "branch-misses")


def run(binary, name, cpu):
    command = ["taskset", "-c", str(cpu), "perf", "stat", "-x", ";", "-e",
               ",".join(event + ":u" for event in EVENTS), "--", str(binary), name]
    result = subprocess.run(command, env=dict(os.environ, LC_ALL="C"), capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(f"{binary} {name} failed with {result.returncode} {result.stderr}")
    rows = list(csv.DictReader(result.stdout.splitlines()))
    if len(rows) != 1 or rows[0]["case"] != name:
        raise ValueError(f"unexpected benchmark output {result.stdout}")
    row = rows[0]
    calls = int(row["calls_per_sample"]) * 9
    counts = {}
    for fields in csv.reader(result.stderr.splitlines(), delimiter=";"):
        if len(fields) >= 3:
            event = fields[2].split(":")[0]
            if event in EVENTS:
                counts[event] = int(fields[0]) / calls
    if set(counts) != set(EVENTS):
        raise ValueError(f"missing perf counters {result.stderr}")
    return (int(row["ps_per_call"]), *(counts[key] for key in EVENTS)), (calls, int(row["checksum"]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("--cpu", type=int, default=min(os.sched_getaffinity(0)))
    parser.add_argument("--rounds", type=int, default=7)
    parser.add_argument("--case", choices=sum(CASES.values(), []), action="append")
    args = parser.parse_args()
    if args.rounds < 1 or args.cpu not in os.sched_getaffinity(0):
        parser.error("select an available cpu and at least one round")
    builds = [("before", args.before), ("after", args.after)]
    data = {}
    checks = {}
    for index in range(args.rounds):
        for binary, cases in CASES.items():
            for case in cases:
                if args.case and case not in args.case:
                    continue
                for build, path in builds[::1 if index % 2 == 0 else -1]:
                    metrics, check = run(path / binary, case, args.cpu)
                    if checks.setdefault(case, check) != check:
                        raise ValueError(f"{case} call count or checksum changed")
                    data.setdefault((case, build), []).append(metrics)
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(("case", "build", "ps_per_call", "cycles", "instructions", "branches", "branch_misses", "checksum"))
    for (case, build), samples in data.items():
        writer.writerow((case, build, *(round(median(items), 3) for items in zip(*samples)), checks[case][1]))


if __name__ == "__main__":
    main()
