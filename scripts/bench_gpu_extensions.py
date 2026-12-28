#!/usr/bin/env python3
#  Copyright (c) 2024- David Lucius Severus
#
#  Distributed under the Boost Software License, Version 1.0.
#  See accompanying file LICENSE_1_0.txt or copy at
#  http://www.boost.org/LICENSE_1_0.txt
"""Measure the OpenCL extensions built by Duck on one adapter."""
import argparse
from pathlib import Path

from bench_gpu import combine, run, save


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binaries", type=Path, default=Path("bin/benches"))
    parser.add_argument("--cpus", help="optional CPU list")
    parser.add_argument("--runs", type=int, default=3)
    parser.add_argument("--suite", choices=["gpu_extensions", "gpu_parallel"], default="gpu_extensions")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.runs < 1 or args.runs % 2 != 1:
        parser.error("--runs must be positive and odd")
    if args.output is None:
        args.output = Path("bin") / args.suite / "results"
    args.output.mkdir(parents=True, exist_ok=True)
    header = None
    results = []
    recipe = Path(__file__).resolve().parents[1] / "duckfiles" / f"{args.suite}_bench.duck"
    for line in recipe.read_text().splitlines():
        if not line.startswith("build "):
            continue
        binary = Path(line.split()[1]).stem
        suite = binary.removeprefix("gpu_").removesuffix("_bench")
        runs = []
        for i in range(args.runs):
            print(f"{suite} {i + 1}/{args.runs}", flush=True)
            data, rows = run(args.binaries / binary, args.cpus, args.output / f"{suite}.{i + 1}.json")
            if header is not None and data != header:
                raise ValueError(f"{suite} changed device, driver or benchmark configuration")
            header = data
            runs.append(rows)
        first = header["columns"].index("first_ns")
        results.extend([suite, *row] for row in combine(runs, first))
    if not results:
        raise ValueError("no benchmark suites in the Duck recipe")
    header.update(runs=args.runs, cpus=args.cpus, columns=["suite", *header["columns"]])
    save(args.output / f"{args.suite}_baseline.json", header, results)


if __name__ == "__main__":
    main()
