#!/usr/bin/env python3
# copyright since 2024 david lucius severus
# distributed under the boost software license version one point zero
# see the accompanying license file
"""Check BLAS adapters and compare repeated calls on one Linux CPU."""
import argparse
import array
import csv
from functools import lru_cache
import math
import os
from pathlib import Path
import socket
from statistics import median
import subprocess
import sys


L1 = ("dot", "dot2", "axpy", "scal", "asum", "copy", "iamax", "nrm2")
L2 = ("gemv_n", "gemv_t", "ger", "symv", "trsv")
REDUCTIONS = ("dot", "dot2", "asum", "iamax", "nrm2")
COMMON = ("cycles", "instructions", "ref-cycles", "cpu_clk_unhalted.one_thread_active")
GROUPS = (
    ("idq_uops_not_delivered.core", "int_misc.recovery_cycles"),
    ("uops_issued.any", "uops_retired.retire_slots"),
    ("cycle_activity.stalls_l1d_pending", "branch-misses"),
)
DETAIL = (
    ("uops_executed_port.port_0", "uops_executed_port.port_1"),
    ("uops_executed_port.port_2", "uops_executed_port.port_3"),
    ("idq.dsb_uops", "idq.mite_uops"),
    ("lsd.uops", "icache.ifetch_stall"),
)


def cases(precision):
    for op in L1:
        sizes = (16, 128, 1024, 4096, 65536, 4194304) if op in ("dot", "dot2", "nrm2") else (16, 1024, 65536, 4194304)
        for n in sizes:
            if op == "dot2" and n > 65536:
                continue
            yield op, 1, n, 1
    for op in L2:
        for n in (32, 128, 512, 1024):
            yield op, n, n, 1
    for op in ("gemv_n", "gemv_t", "ger"):
        yield op, 513, 127, 1
    for n in (8, 16, 24, 31, 32, 33, 48, 64, 96, 120, 128, 192, 248, 255, 256, 257, 288, 512, 768):
        yield "nn", n, n, n
    for shape in ((256, 256, 1), (256, 256, 4), (256, 256, 8), (1, 512, 512), (512, 1, 512),
                  (32, 512, 256), (512, 32, 256), (72, 256, 256), (6 if precision == "f64" else 8, 8, 256)):
        yield "nn", *shape
    for op in ("nt", "tn", "tt", "beta", "col"):
        for n in ((32, 96, 128, 192, 256, 512) if op in ("tn", "tt") and precision == "f32" else (32, 128, 512)):
            yield op, n, n, n
        yield op, 73, 129, 65
    for op in ("syrk", "syr2k", "symm", "trmm", "trsm"):
        for n in (32, 128, 256):
            yield op, n, n, n


def programs(case, precision):
    op, m, n, k = case
    jobs = {name: (name, op, precision) for name in ("micron", "blis", "openblas")}
    if op == "nrm2":
        jobs["fast"] = "micron", "nrm2_fast", precision
    if op == "gemv_t":
        jobs["axpy_rows"] = "micron", "gemv_axpy", precision
    if op == "col":
        jobs["swap_views"] = "micron", "col_swap", precision
    if op == "nn":
        if m == n and n in (32, 128, 256, 512):
            jobs["native"] = "micron", "nn", "double" if precision == "f64" else "float"
        if (m == n and n in (16, 32, 48, 64, 120, 128, 192, 248, 256, 257, 512)) or k == 1:
            jobs["row"] = "micron", "row", precision
            jobs["workspace"] = "micron", "workspace", precision
        if m == n and n in (16, 32, 48, 64, 120, 128, 192, 248, 256):
            jobs["blocked"] = "micron", "blocked", precision
        if k == 256 and (m, n) in ((72, 256), (6, 8), (8, 8)):
            jobs["blocked"] = "micron", "blocked", precision
            jobs["prepacked"] = "micron", "prepacked", precision
    return {key: [f"bin/benches/v_blas_{lib}", name, kind, str(m), str(n), str(k)]
            for key, (lib, name, kind) in jobs.items()}


@lru_cache(maxsize=None)
def reductions(n, stride):
    # integer numerators are exact for the seeded binary fractions
    state = 0x7d36c109

    def draw():
        nonlocal state
        for _ in range(n):
            state = (state * 1664525 + 1013904223) & 0xffffffff
            yield (state >> 22) - 512
            if stride == 2:
                state = (state * 1664525 + 1013904223) & 0xffffffff

    x = array.array("h", draw())
    return {"dot": sum(a * b for a, b in zip(x, draw())) / 2**20,
            "asum": sum(map(abs, x)) / 1024,
            "iamax": x.index(max(x, key=abs)),
            "nrm2": math.sqrt(sum(a * a for a in x)) / 1024}


def validate(case, precision, jobs, strict):
    op, m, n, k = case
    if op in REDUCTIONS:
        count = 1
    elif op in L1 or op in ("gemv_t", "symv", "trsv"):
        count = n
    else:
        count = m if op == "gemv_n" else m * n
    fmt = "d" if precision == "f64" else "f"
    reference = None
    if op in REDUCTIONS:
        reference = [reductions(n, 2 if op == "dot2" else 1)["dot" if op == "dot2" else op]]
    errors = {}
    for name in dict.fromkeys(["openblas", *jobs]):
        values = array.array(fmt, subprocess.check_output(jobs[name] + ["0"], timeout=60))
        if len(values) != count or not all(map(math.isfinite, values)):
            raise ValueError(f"{case} {precision} {name} has malformed or nonfinite output")
        if reference is None:
            reference = values
        err = 0.0 if values == reference else max(abs(a - b) for a, b in zip(values, reference)) / (max(map(abs, reference)) or 1)
        errors[name] = err
        tolerance = 5e-12 if precision == "f64" else 5e-5
        if op in ("iamax", "copy"):
            tolerance = 0
        if err > tolerance:
            message = f"{case} {precision} {name} relative error {err:.6g}"
            if (not strict and case == ("nrm2", 1, 4194304, 1) and precision == "f32"
                    and name == "baseline" and err < 0.0015):
                print("accuracy warning", message, file=sys.stderr)
            else:
                raise ValueError(message)
    return errors


def flops(case):
    op, m, n, k = case
    if op in L1:
        return 2 * n if op in ("dot", "dot2", "axpy") else n if op == "scal" else 0
    if op in L2:
        return m * n if op == "trsv" else 2 * m * n
    if op in ("syrk", "syr2k"):
        return n * (n + 1) * k * (2 if op == "syr2k" else 1)
    if op in ("trsm", "trmm"):
        return m * m * n
    return 2 * m * n * k


def perf_stat(cmd, events, **kwargs):
    group = "{" + ",".join(e + ":u" for e in events) + "}"
    run = subprocess.run(["perf", "stat", "-x,", "-e", group, *cmd], capture_output=True, timeout=60, text=True, **kwargs)
    rows = {r[2].split(":")[0]: r for r in csv.reader(run.stderr.splitlines()) if len(r) >= 5}
    if run.returncode or any(e not in rows or not rows[e][0].isdigit() or float(rows[e][4]) < 99.9 for e in events):
        raise RuntimeError(f"failed command or missing or multiplexed events {cmd}\n{run.stderr}")
    return run.stdout, {e: int(rows[e][0]) for e in events}


def measure(cmd, samples, group):
    cmd = [*cmd, str(samples)]
    counts = {}
    if group:
        ctl, worker = socket.socketpair()
        with ctl, worker:
            fd = ctl.fileno()
            out, counts = perf_stat(["-D", "-1", f"--control=fd:{fd},{fd}", "--", *cmd, str(worker.fileno())],
                                    COMMON + group, pass_fds=(fd, worker.fileno()))
    else:
        out = subprocess.check_output(cmd, text=True, timeout=60)
    pairs = [tuple(map(int, row)) for row in csv.reader(out.splitlines())]
    if len(pairs) != samples or any(r <= 0 or t <= 0 for r, t in pairs):
        raise ValueError(f"invalid samples {cmd}")
    return [t / r for r, t in pairs], sum(r for r, t in pairs), counts


def metrics(events):
    # normalize each simultaneous counter group before combining passes
    def ratio(event, denominator="cycles"):
        return median(c[event] / c[denominator] for c in events if event in c)

    fe = ratio(GROUPS[0][0]) / 4
    retired = ratio(GROUPS[1][1]) / 4
    issued, slots = GROUPS[1]
    waste = median((c[issued] - c[slots]) / (4 * c["cycles"]) for c in events if issued in c)
    bad = waste + ratio(GROUPS[0][1])
    be = 1 - fe - retired - bad
    values = [ratio("cycles", "calls"), ratio("instructions"), fe, be, retired, bad,
              ratio(GROUPS[2][0]), 1000 * ratio("branch-misses", "instructions"), min(c["solo"] for c in events)]
    if any(DETAIL[0][0] in c for c in events):
        values.extend(ratio(e) for pair in DETAIL for e in pair)
    return [round(x, 5) for x in values]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cpu", type=int, default=min(os.sched_getaffinity(0)))
    parser.add_argument("--samples", type=int, default=3)
    parser.add_argument("--rounds", type=int, help="defaults to one counter rotation or three timing rounds")
    parser.add_argument("--ops", nargs="+", choices=sorted({case[0] for case in cases("f64")}))
    parser.add_argument("--precision", choices=("f32", "f64"))
    parser.add_argument("--strict", action="store_true", help="also enforce the long single precision norm tolerance on old baselines")
    other = parser.add_mutually_exclusive_group()
    other.add_argument("--candidate", help="also check and measure a second build of the Micron adapter")
    other.add_argument("--baseline", help="compare with a pre-fix Micron adapter and warn for its known long norm error")
    parser.add_argument("--min-solo", type=float, default=0, help="minimum fraction with idle SMT sibling per perf group")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--perf", action="store_true", help="rotate three Haswell counter groups")
    mode.add_argument("--pipeline", action="store_true", help="extend perf with Haswell execution ports and instruction supply")
    mode.add_argument("--check", action="store_true", help="validate only")
    args = parser.parse_args()
    groups = GROUPS + DETAIL if args.pipeline else GROUPS
    args.perf = args.perf or args.pipeline
    if args.rounds is None:
        args.rounds = len(groups)
    if not 1 <= args.samples <= 1000 or args.rounds < 1 or args.perf and args.rounds % len(groups):
        parser.error(f"use positive rounds (multiples of {len(groups)} with counters) and 1..1000 samples")
    if not 0 <= args.min_solo <= 1 or args.min_solo and not args.perf:
        parser.error("--min-solo requires counters and a fraction in [0,1]")
    os.sched_setaffinity(0, {args.cpu})
    os.environ.update(LC_ALL="C", BLIS_NUM_THREADS="1", OPENBLAS_NUM_THREADS="1", OMP_NUM_THREADS="1")
    if args.perf:
        if Path("/sys/devices/cpu/caps/pmu_name").read_text().strip() != "haswell":
            parser.error("the perf groups require a Haswell PMU")
        _, ticks = perf_stat(["--", "bin/benches/v_blas_micron", "dot", "f64", "1", "1024", "1", "2"],
                             ("ref-cycles", "cpu_clk_unhalted.ref_xclk"))
        factor = round(ticks["ref-cycles"] / ticks["cpu_clk_unhalted.ref_xclk"])
    writer = csv.writer(sys.stdout, lineterminator="\n")
    header = ["op", "precision", "m", "n", "k", "program", "relative_linf"]
    if not args.check:
        header += ["median_cpu_ns", "mad_pct", "gflops"]
    if args.perf:
        header += ["cycles", "ipc", "frontend", "backend", "retiring", "bad_spec", "l1d_pending", "branch_mpki", "min_solo"]
        if args.pipeline:
            header += ["port0", "port1", "port2", "port3", "dsb_uops_per_cycle", "mite_uops_per_cycle",
                       "lsd_uops_per_cycle", "ifetch_stall"]
        header.append("retries")
    writer.writerow(header)
    for precision in ([args.precision] if args.precision else ("f64", "f32")):
        for case in cases(precision):
            op, m, n, k = case
            if args.ops and op not in args.ops:
                continue
            jobs = programs(case, precision)
            if args.candidate:
                jobs["candidate"] = [args.candidate, *jobs["micron"][1:]]
            if args.baseline:
                jobs["baseline"] = [args.baseline, *jobs["micron"][1:]]
            errors = validate(case, precision, jobs, args.strict)
            times = {name: [] for name in jobs}
            events = {name: [] for name in jobs}
            retries = dict.fromkeys(jobs, 0)
            order = list(jobs)
            for r in range(0 if args.check else args.rounds):
                for name in order:
                    group = groups[r % len(groups)] if args.perf else None
                    for attempt in range(50):
                        ns, calls, counts = measure(jobs[name], args.samples, group)
                        if args.perf:
                            solo = counts[COMMON[-1]] * factor / counts["ref-cycles"]
                            if solo < args.min_solo:
                                retries[name] += 1
                                continue
                            events[name].append(dict(counts, calls=calls, solo=solo))
                        times[name].extend(ns)
                        break
                    else:
                        raise RuntimeError(f"busy sibling on cpu {args.cpu} for {case} {name}")
                order = order[1:] + order[:1]
            for name in jobs:
                row = [op, precision, m, n, k, name, f"{errors[name]:.6g}"]
                if not args.check:
                    t = median(times[name])
                    mad = median(abs(v - t) for v in times[name])
                    row += [round(t, 3), round(100 * mad / t, 2), round(flops(case) / t, 4) if flops(case) else ""]
                if args.perf:
                    row += metrics(events[name]) + [retries[name]]
                writer.writerow(row)
            sys.stdout.flush()


if __name__ == "__main__":
    main()
