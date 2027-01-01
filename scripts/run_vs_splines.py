#  Copyright (c) 2026- David Lucius Severus
#
#  Distributed under the Boost Software License, Version 1.0.
#  See accompanying file LICENSE_1_0.txt or copy at
#  http://www.boost.org/LICENSE_1_0.txt
"""Time the same double precision splines on one Linux CPU."""
import argparse
import csv
import ctypes.util
import math
import os
from pathlib import Path
from statistics import median
import subprocess
import sys
import tempfile


def build(implementation, directory, args):
    binary = directory / implementation
    command = [args.cxx, "-O3", "-std=c++23", f"-march={args.arch}", "benches/splines_vs.cpp", "-o", str(binary)]
    if implementation in ("micron", "before"):
        tree = args.baseline if implementation == "before" else Path(".")
        command.extend(["-I", str(tree), "-I", str(tree / "src")])
    else:
        command.append(f"-DVS_{implementation.upper()}")
        if implementation == "eigen":
            command.extend(["-I", args.eigen])
        if implementation == "gsl":
            for lib in ("gsl", "gslcblas"):
                soname = ctypes.util.find_library(lib)
                command.append(f"-l:{soname}" if soname else f"-l{lib}")
    subprocess.run(command, check=True)
    return binary


def run(binary, passes):
    data = subprocess.check_output([binary, str(passes)], text=True)
    for family, method, order, cost, *samples in csv.reader(data.splitlines()):
        yield (family, method, order), float(cost), list(map(float, samples))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cpu", type=int, default=min(os.sched_getaffinity(0)))
    parser.add_argument("--passes", type=int, default=128)
    parser.add_argument("--repeat", type=int, default=9)
    parser.add_argument("--cxx", default=os.environ.get("CXX", "g++"))
    parser.add_argument("--arch", default="native")
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--eigen", default="/usr/include/eigen3")
    parser.add_argument("--impl", choices=["boost", "eigen", "gsl"], action="append")
    args = parser.parse_args()
    if args.passes < 2 or args.repeat < 1 or args.cpu not in os.sched_getaffinity(0):
        parser.error("select an available cpu, at least two passes and a positive repeat count")
    names = list(dict.fromkeys(args.impl or ["boost", "eigen", "gsl"]))
    if args.baseline:
        names.append("before")
    names.append("micron")
    with tempfile.TemporaryDirectory() as tmp:
        programs = {name: build(name, Path(tmp), args) for name in names}
        os.sched_setaffinity(0, {args.cpu})
        references = {}
        errors = {}
        results = {}
        for name, program in programs.items():
            for case, _, values in run(program, 1):
                family, method, order = case
                if len(values) != 2048 or not all(map(math.isfinite, values)):
                    raise ValueError(f"{name} produced invalid samples for {case}")
                key = family, order
                if name not in ("micron", "before"):
                    references[key] = name, values
                if key not in references:
                    continue
                reference, other = references[key]
                error = max(abs(a - b) for a, b in zip(values, other, strict=True))
                if error > 1e-12:
                    raise ValueError(f"{name} differs from {reference} by {error} for {case}")
                errors[name, case] = reference, error
                results[name, case] = []
        for i in range(args.repeat):
            for name in names[::1 if i % 2 == 0 else -1]:
                for case, ns, _ in run(programs[name], args.passes):
                    if (name, case) in results:
                        results[name, case].append(ns)
        writer = csv.writer(sys.stdout, lineterminator="\n")
        writer.writerow(["family", "order", "library", "method", "ns_per_query", "reference", "max_abs_difference"])
        for name, case in sorted(results, key=lambda k: (k[1][0], k[1][2], k[0], k[1][1])):
            family, method, order = case
            samples = results[name, case]
            if len(samples) != args.repeat:
                raise ValueError(f"missing measurement for {name} {case}")
            writer.writerow([family, order, name, method, round(median(samples), 4), *errors[name, case]])


if __name__ == "__main__":
    main()
