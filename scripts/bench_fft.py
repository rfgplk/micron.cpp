#!/usr/bin/env python3
"""Run FFT measurements sequentially; preserve commands, hardware and timings."""
import argparse
import csv
import json
import os
from pathlib import Path
import subprocess
import time


def capture(command, **kwargs):
    return subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, **kwargs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--cpu", type=int, default=0)
    parser.add_argument("--suite", choices=("quick", "full", "none"), default="full")
    parser.add_argument("--kernels", action="store_true", help="include the butterfly stage probes")
    parser.add_argument("--cpus", default=None, help="comma-separated CPU list for parallel cases")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    binary = str(args.binary.resolve())
    log = []
    mask = capture(["cpuset", "-g", "-p", str(os.getpid())], check=True).stdout.split(":")[-1]
    affinity = [int(cpu) for cpu in mask.split(",")]
    metadata = {"binary": binary, "cpu": args.cpu, "time": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
                "affinity": affinity}
    parallel_cpus = list(map(int, args.cpus.split(","))) if args.cpus else affinity.copy()
    if args.cpu in parallel_cpus:
        parallel_cpus.remove(args.cpu)
        parallel_cpus.insert(0, args.cpu)
    metadata["parallel_cpus"] = parallel_cpus
    metadata["processes"] = capture(["ps", "-ax", "-o", "pid,lastcpu,comm"]).stdout
    for key, command in (("cpu", ["sysctl", "hw.model", "hw.ncpu", "kern.sched.topology_spec"]),
                         ("kernel", ["uname", "-a"]), ("clang", ["clang++", "--version"]),
                         ("sha256", ["sha256", "-q", binary]), ("git", ["git", "rev-parse", "HEAD"])):
        result = capture(command)
        metadata[key] = result.stdout + result.stderr
    (args.output / "environment.json").write_text(json.dumps(metadata, indent=2) + "\n")

    def run(command, stem=None, timeout=180):
        result = capture(command, timeout=timeout)
        log.append({"argv": command, "returncode": result.returncode})
        (args.output / "commands.json").write_text(json.dumps(log, indent=2) + "\n")
        if stem:
            (args.output / (stem + ".stdout")).write_text(result.stdout)
            (args.output / (stem + ".stderr")).write_text(result.stderr)
        return result

    cases = []
    if args.suite != "none":
        lengths = [8, 16, 32, 64, 256, 1000, 1009, 1024, 4096, 16384]
        if args.suite == "full":
            lengths += [3, 5, 7, 60, 105, 125, 343, 1536, 4093, 65536, 262144, 1048576]
        for precision in ("f32", "f64"):
            cases += [("c2c", precision, n, 0, 1) for n in lengths]
            for n in ([64, 1024, 16384] if args.suite == "full" else [1024]):
                cases += [(mode, precision, n, 0, 1) for mode in
                          ("inverse", "inplace_pair", "engine", "multiply", "copy", "gather", "strided",
                           "split", "r2c", "c2r", "dct", "convolve", "plan", "workspace")]
            cases += [("batch", precision, n, 0, 1) for n in (16, 64, 1024)]
            cases += [("nd", precision, n, 0, 1) for n in (32, 128)]
            cases += [("c2c", precision, 4096, offset, 1) for offset in (1, 2, 3)]
            if args.suite == "full":
                cases += [("multiply", precision, n, off, 1) for n in (7, 31, 255, 4096, 262144) for off in (0, 1)]
        # A CPU set is used below for actual parallel work; one-CPU affinity serializes all workers.
        cases += [("parallel", "f64", n, 0, workers) for n in (1024, 16384, 262144)
                  for workers in (1, 2, 4) if workers <= len(parallel_cpus)]
    if args.kernels:
        cases += [(f"stage{radix}", precision, n, offset, 1) for radix in (2, 3, 4, 5, 7)
                  for precision in ("f32", "f64") for n in (1, 2, 3, 4, 7, 8, 15, 16, 31, 64, 128, 1024, 8192)
                  for offset in (0, 1)]
    rows = []
    for mode, precision, n, offset, workers in cases:
        cpus = str(args.cpu) if workers == 1 else ",".join(map(str, parallel_cpus[:workers]))
        command = ["cpuset", "-l", cpus, binary, mode, precision, str(n), "0", "7", str(offset), str(workers)]
        result = run(command)
        if result.returncode:
            raise RuntimeError(f"{command}: {result.stderr}\n{result.stdout}")
        data = list(csv.DictReader(result.stdout.splitlines()))
        if len(data) != 1:
            raise RuntimeError(f"Expected one CSV row: {result.stdout}")
        rows += data
    if rows:
        with (args.output / "timings.csv").open("w") as f:
            writer = csv.DictWriter(f, rows[0].keys())
            writer.writeheader()
            writer.writerows(rows)

    (args.output / "commands.json").write_text(json.dumps(log, indent=2) + "\n")


if __name__ == "__main__":
    main()
