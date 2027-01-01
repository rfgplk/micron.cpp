#  Copyright (c) 2026- David Lucius Severus
#
#  Distributed under the Boost Software License, Version 1.0.
#  See accompanying file LICENSE_1_0.txt or copy at
#  http://www.boost.org/LICENSE_1_0.txt
"""Compare two microbenchmark builds on a pinned Linux CPU."""
import argparse
import csv
import os
from pathlib import Path
from statistics import median
import subprocess
import sys


CORE = ("cycles", "instructions", "branches", "branch-misses")
HASWELL = (
    ("idq_uops_not_delivered.core", "uops_retired.retire_slots", "resource_stalls.any"),
    ("uops_executed_port.port_0", "uops_executed_port.port_1", "uops_executed_port.port_6"),
)

PRESSURE = (
    ("uops_issued.any", "int_misc.recovery_cycles", "resource_stalls.rs"),
    ("uops_executed_port.port_2", "uops_executed_port.port_3", "uops_executed_port.port_4"),
    ("uops_executed_port.port_5", "resource_stalls.rob", "resource_stalls.sb"),
    ("mem_uops_retired.all_loads",),
    ("mem_uops_retired.all_stores",),
)


def benchmark_rows(result):
    # NOTE: barebones prints on the diagnostic stream alongside semicolon delimited perf counters
    stream = result.stdout or result.stderr
    return list(csv.DictReader(line for line in stream.splitlines() if ";" not in line))


def sample(binary, case, events):
    group = "{" + ",".join(event + ":u" for event in events) + "}"
    command = ["perf", "stat", "-x", ";", "-e", group, "--", str(binary), case]
    # short samples can finish before a busy pmu schedules the group
    for _ in range(5):
        result = subprocess.run(command, env=dict(os.environ, LC_ALL="C"), capture_output=True, text=True)
        if result.returncode or "<not counted>" not in result.stderr:
            break
    if result.returncode:
        raise RuntimeError(f"{binary} {case} failed with {result.returncode} {result.stderr}")
    rows = benchmark_rows(result)
    if len(rows) != 1 or rows[0]["case"] != case:
        raise ValueError(f"unexpected benchmark output {result.stdout or result.stderr}")
    row = rows[0]
    items = int(row["items_per_sample"]) * 9
    counts = {}
    for fields in csv.reader(result.stderr.splitlines(), delimiter=";"):
        if len(fields) >= 3:
            event = fields[2].split(":")[0]
            if event in events and fields[0].isdigit():
                counts[event] = int(fields[0]) / items
    if len(counts) != len(events):
        raise ValueError(f"missing perf counters {result.stderr}")
    return {"ps_per_item": int(row["ps_per_item"]), **counts}, (items, row["checksum"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("--cpu", type=int, default=min(os.sched_getaffinity(0)))
    parser.add_argument("--rounds", type=int, default=5)
    parser.add_argument("--case", action="append")
    parser.add_argument("--haswell", action="store_true", help="also measure Haswell pressure events")
    parser.add_argument("--pressure", action="store_true", help="measure Haswell pipeline, port and memory events")
    args = parser.parse_args()
    if args.rounds < 1 or args.cpu not in os.sched_getaffinity(0):
        parser.error("select an available cpu and at least one round")
    os.sched_setaffinity(0, {args.cpu})
    builds = [("before", args.before.resolve()), ("after", args.after.resolve())]
    cases = args.case
    if not cases:
        listing = subprocess.run([builds[0][1]], text=True, capture_output=True, check=True)
        cases = [row["case"] for row in benchmark_rows(listing)]
        if not cases:
            raise ValueError("benchmark did not list any cases")
    groups = [CORE]
    if args.haswell or args.pressure:
        groups = [(*CORE, "arith.divider_uops"), *HASWELL]
    if args.pressure:
        groups.extend(PRESSURE)
    columns = ["ps_per_item", *(event for group in groups for event in group)]
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["case", "build", *columns, "checksum"])
    for case in cases:
        samples = {build: {key: [] for key in columns} for build, _ in builds}
        reference = None
        for index in range(args.rounds):
            for group in groups:
                for build, binary in builds[::1 if index % 2 == 0 else -1]:
                    metrics, check = sample(binary, case, group)
                    if reference is not None and check != reference:
                        raise ValueError(f"{case} item count or checksum changed from {reference} to {check}")
                    reference = check
                    for key, value in metrics.items():
                        samples[build][key].append(value)
        for build, data in samples.items():
            writer.writerow([case, build, *(round(median(data[key]), 4) for key in columns), reference[1]])
        sys.stdout.flush()


if __name__ == "__main__":
    main()
