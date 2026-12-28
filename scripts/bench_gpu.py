#!/usr/bin/env python3
#  Copyright (c) 2024- David Lucius Severus
#
#  Distributed under the Boost Software License, Version 1.0.
#  See accompanying file LICENSE_1_0.txt or copy at
#  http://www.boost.org/LICENSE_1_0.txt
"""Compare two Duck builds of the same GPU benchmark harness on one adapter."""
import argparse
import json
from pathlib import Path
from statistics import median
import subprocess


def run(binary, cpus, raw):
    with raw.open("w") as out, raw.with_suffix(".log").open("w") as log:
        command = ["schedctl", "-A", cpus] if cpus else []
        subprocess.run([*command, binary], stdout=out, stderr=log, check=True, timeout=600)
    data = json.loads(raw.read_text())
    rows = data.pop("rows")
    columns = data["columns"]
    first = columns.index("first_ns")
    alloc = columns.index("allocations")
    if not rows or len(set(tuple(row[:first]) for row in rows)) != len(rows):
        raise ValueError(f"{raw} has empty or repeated measurements")
    for row in rows:
        cold, low, mid, high = row[first:first + 4]
        if len(row) != len(columns) or not (cold > 0 and 0 < low <= mid <= high) or row[alloc]:
            raise ValueError(f"{raw} has invalid timings or warmed allocations in {row}")
    return data, rows


def combine(runs, first):
    result = []
    for group in zip(*runs, strict=True):
        key = group[0][:first]
        counters = group[0][first + 4:]
        if any(row[:first] != key or row[first + 4:] != counters for row in group):
            raise ValueError(f"cases or counters changed between runs for {key}")
        times = [median(row[i] for row in group) for i in range(first, first + 4)]
        result.append(key + times + counters)
    return result


def save(path, header, rows):
    with path.open("w") as out:
        out.write(json.dumps(header, separators=(",", ":"))[:-1] + ',\n"rows":[\n')
        out.write(",\n".join(json.dumps(row, separators=(",", ":")) for row in rows))
        out.write("\n]}\n")


def compare(suite, args, results):
    dirs = {"before": args.before, "after": args.after}
    runs = {side: [] for side in dirs}
    header = None
    for i in range(args.runs):
        for side in reversed(dirs) if i % 2 else dirs:
            print(f"{suite} {i + 1}/{args.runs} {side}", flush=True)
            data, rows = run(dirs[side] / f"{suite}_bench", args.cpus,
                             args.output / f"{suite}.{side}.{i + 1}.json")
            if header is not None and data != header:
                raise ValueError("device, driver or benchmark configuration changed")
            header = data
            runs[side].append(rows)
    first = header["columns"].index("first_ns")
    before = combine(runs["before"], first)
    after = combine(runs["after"], first)
    for i, (old, new) in enumerate(zip(before, after, strict=True)):
        if old[:first] != new[:first]:
            raise ValueError(f"benchmark cases differ for {old[:first]} and {new[:first]}")
        shape = new[2:5] if suite == "gpu_math" else [None, new[2], None]
        a, b = old[first + 2], new[first + 2]
        old_times = [run[i][first + 2] for run in runs["before"]]
        new_times = [run[i][first + 2] for run in runs["after"]]
        wins = sum(y < x for x, y in zip(old_times, new_times, strict=True))
        results.append([suite, *new[:2], *shape, a, b, round(100 * (b / a - 1), 2), wins,
                        min(old_times), max(old_times), min(new_times), max(new_times)])
    header.update(runs=args.runs, cpus=args.cpus)
    save(args.output / f"{suite}_baseline.json", header, after)
    return {key: value for key, value in header.items() if key != "columns"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", type=Path, required=True)
    parser.add_argument("--after", type=Path, default=Path("bin/benches"))
    parser.add_argument("--cpus", help="optional CPU list")
    parser.add_argument("--runs", type=int, default=7)
    parser.add_argument("--output", type=Path, default=Path("bin/gpu_sweep"))
    args = parser.parse_args()
    if args.runs < 1 or args.runs % 2 != 1:
        parser.error("--runs must be positive and odd")
    if args.before.resolve() == args.after.resolve():
        parser.error("provide separate before and after builds")
    args.output.mkdir(parents=True, exist_ok=True)
    results = []
    header = compare("gpu", args, results)
    if compare("gpu_math", args, results) != header:
        raise ValueError("device, driver or benchmark configuration changed between suites")
    header["columns"] = ["suite", "operation", "type", "m", "n", "k",
                         "before_median_ns", "after_median_ns", "change_pct", "faster_pairs",
                         "before_low_ns", "before_high_ns", "after_low_ns", "after_high_ns"]
    save(args.output / "gpu_sweep.json", header, results)


if __name__ == "__main__":
    main()
