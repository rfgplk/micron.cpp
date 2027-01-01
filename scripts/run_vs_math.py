#!/usr/bin/env python3
"""Compare math throughput on identical seeded inputs, with optional per-kernel perf stat."""
# copyright since 2024 david lucius severus
# distributed under the boost software license version one point zero
import argparse
from contextlib import nullcontext
import ctypes
import json
import os
from pathlib import Path
import statistics
import subprocess as sp
import sys

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / "bin"
OPS = "sin cos tan asin acos atan atan2 sinh cosh tanh asinh acosh atanh exp exp2 exp10 expm1 log log2 log10 log1p pow".split()
ROOTS = "sqrt rsqrt cbrt root4 root5 root_variable".split()
OPS += ROOTS
PACKED = ["sqrt", "rsqrt", "cbrt", "root4", "root5", "log", "log2", "log10", "log1p"]
QUICK = set("sin cos tan asin acos atan sinh cosh tanh exp exp2 log log2".split())
DOMAINS = {"asin": (-1, 1), "acos": (-1, 1), "atanh": (-0.999, 0.999), "acosh": (1, 9),
           "log1p": (-0.99, 8), "pow": (0.25, 4), **{op: (0.125, 8) for op in ("log", "log2", "log10", *ROOTS)},
           "cbrt": (-8, 8)}
LIBS = {"aocl": "alm", "fdlibm": "fdlibm"}
BUILDER = os.getenv("DUCK", "chef")
COMMON = ["--std", "c++23", "--perf", "--fp", "--no-ssp", "--no-lto", "-f"]
try:
    libm = ctypes.CDLL("libm.so.6")
    HAS_ROOTN = all(hasattr(libm, op) for op in ("rootn", "rootnf", "rsqrt", "rsqrtf"))
except OSError:
    HAS_ROOTN = False


def executable(impl, lanes, precision):
    suffix = "_f64" if precision == "f64" else ""
    return f"math_{impl}" + (f"{suffix}_x{lanes}" if lanes > 1 else "")


def build(impl, baseline, lanes, precision):
    headers = baseline if impl == "before" else ROOT
    flags = ["-i", headers, "-i", headers / "src"]
    if lanes > 1:
        flags += ["--def", f"VS_PACKED={lanes}"]
        if precision == "f64":
            flags += ["--def", "VS_F64"]
    if impl == "before" and not (headers / "src/math/bits/root.hpp").exists():
        flags += ["--def", "VS_LEGACY"]
    if impl == "quick":
        flags += ["--def", "VS_QUICK"]
    elif impl in ("aocl", "fdlibm", "libm"):
        flags += ["--def", "VS_EXTERNAL"]
        if impl == "libm" and HAS_ROOTN:
            flags += ["--def", "VS_ROOTN"]
        if impl in LIBS:
            if not (BIN / f"lib{LIBS[impl]}.so").exists():
                sys.exit(f"run scripts/fetch_vs_math.py {impl} first")
            flags += ["--def", f"VS_{impl.upper()}", "-l", "bin", "--lib", LIBS[impl]]
    sp.run([BUILDER, "build", "benches/math_vs.cpp", executable(impl, lanes, precision), *COMMON, *flags, "--lib", "m", "-o", "bin"],
           cwd=ROOT, check=True, stdout=sys.stderr)


def assembly():
    BIN.mkdir(exist_ok=True)
    for arch, isa in (("haswell", "v3"), ("znver4", "v4")):
        path = BIN / f"functions_{arch}.cpp"
        code = [f'#pragma GCC target("arch={arch}","tune={arch}")', '#include <micron/math/quick.hpp>',
                '#include <micron/math/bits/pow.hpp>', '#include <micron/math/sqrt.hpp>']
        for op in OPS:
            group = ("trig" if op in OPS[:7] else "hyp" if op in OPS[7:13] else
                     "exp" if op.startswith("exp") else "log" if op.startswith("log") else "pow")
            for typ, width in (("float", 32), ("double", 64)):
                prefix = 'extern "C" [[gnu::flatten]]'
                binary = op in ("atan2", "pow")
                args = f'{typ} x' + (f', {typ} y' if binary else '')
                values = "x, y" if binary else "x"
                if op.startswith("root"):
                    if op == "root_variable":
                        args += ", int n"
                    degree = "n" if op == "root_variable" else op[-1]
                    expr = f"micron::math::nth_root(x, {degree})"
                else:
                    if op in ROOTS:
                        group = "sqrt"
                    expr = f"micron::math::mkbits::{group}_ns::{op}({values})"
                code.append(f'{prefix} {typ} {op}{width}({args}) {{ return {expr}; }}')
                if op == "rsqrt":
                    code.append(f'{prefix} {typ} fast{width}({typ} x) '
                                f'{{ return micron::math::mkbits::sqrt_ns::rsqrt(x, micron::math::policy::fast); }}')
                if op in QUICK:
                    code.append(f'{prefix} {typ} quick_{op}{width}({args}) '
                                f'{{ return micron::math::quick_{op}(x); }}')
                    code.append(f'{prefix} void batch_{op}{width}(const {typ} *x, {typ} *y) '
                                f'{{ micron::math::quick_{op}(x, y, 1024); }}')
        code.append('#include <micron/math/mk.hpp>')
        for op in ("sin", "cos", "tan", *PACKED):
            for width in ((32, 64) if op in PACKED else (32,)):
                for size in (128, 256):
                    vector = f'micron::simd::{"f" if width == 32 else "d"}{size}'
                    expr = f"nth_root(x, {op[-1]})" if op.startswith("root") else f"{op}(x)"
                    code.append(f'extern "C" [[gnu::flatten]] {vector} {op}{width}x{size // width}({vector} x) '
                                f'{{ return micron::math::mk::{expr}; }}')
        path.write_text("\n".join(code) + "\n")
        sp.run([BUILDER, "build", "--asm", path, "--isa", isa, *COMMON, "-i", ".", "-i", "src", "-o", "bin"],
               cwd=ROOT, check=True, stdout=sys.stderr)


def events():
    info = Path("/proc/cpuinfo").read_text().split("\n\n")[0]
    cpu = {k.strip(): v.strip() for line in info.splitlines() if ":" in line for k, v in [line.split(":", 1)]}
    groups = [["instructions", "branches", "branch-misses", "cache-references", "cache-misses"]]
    if cpu.get("vendor_id") == "GenuineIntel" and cpu.get("cpu family") == "6" and cpu.get("model") in {"60", "63", "69", "70"}:
        groups += [["idq_uops_not_delivered.core", "uops_issued.any", "int_misc.recovery_cycles", "resource_stalls.any"],
                   ["L1-dcache-load-misses", "icache.misses", "l2_rqsts.miss"],
                   ["l1d.replacement", "l2_trans.rfo", "mem_load_uops_l3_hit_retired.xsnp_hitm"],
                   *[[f"uops_executed_port.port_{j}" for j in range(i, i + 4)] for i in (0, 4)]]
    return groups


def profile(command, env, n, timeout):
    counters = {}
    for group in events():
        # NOTE: count only warmed passes and normalize each port against cycles in the same pass
        # NOTE: a short pass can end before the kernel schedules a multiplexed counter
        for attempt in range(4):
            factor = 1 << attempt
            loop = [*command[:-3], str(int(command[-3]) * factor), *command[-2:]]
            ctl, send = os.pipe()
            recv, ack = os.pipe()
            try:
                cmd = ["perf", "stat", "-D", "-1", "--control", f"fd:{ctl},{ack}", "--no-big-num", "-x", ";",
                       "-e", ",".join(key + ":u" for key in ["cycles", *group]), "--", *loop]
                result = sp.run(cmd, env=dict(env, VS_CTL=str(send), VS_ACK=str(recv)), pass_fds=(ctl, send, recv, ack),
                                text=True, capture_output=True, timeout=timeout)
            finally:
                for fd in (ctl, send, recv, ack):
                    os.close(fd)
            counts = {}
            for line in result.stderr.splitlines():
                fields = line.split(";")
                if len(fields) >= 5 and fields[0].isdigit():
                    counts[fields[2].removesuffix(":u")] = int(fields[0])
            if result.returncode or (counts.get("cycles") and all(key in counts for key in group)):
                break
            if "<not counted>" not in result.stderr:
                break
        if result.returncode or not counts.get("cycles") or any(key not in counts for key in group):
            raise RuntimeError(f"perf stat failed for {command[3:6]}\n{result.stderr}")
        operations = n * factor
        cycles = counts["cycles"]
        counters.setdefault("cycles_per_op", cycles / operations)
        for key in group:
            counters[key + "_per_op"] = counts[key] / operations
        if "instructions" in counts:
            counters["ipc"] = counts["instructions"] / cycles
        if "uops_issued.any" in counts:
            fe = counts["idq_uops_not_delivered.core"] / (4 * cycles)
            be = 1 - fe - counts["uops_issued.any"] / (4 * cycles) - counts["int_misc.recovery_cycles"] / cycles
            counters.update(frontend_pct=100 * fe, backend_pct=100 * be)
        for key in group:
            if key.startswith("uops_executed_port"):
                counters[f"p{key[-1]}_per_cycle"] = counts[key] / cycles
    return counters


def measure(args, op, precision, active):
    lo, hi = DOMAINS.get(op, (-8, 8))
    libs = os.pathsep.join(filter(None, (str(BIN), os.getenv("LD_LIBRARY_PATH"))))
    env = dict(os.environ, LD_LIBRARY_PATH=libs, LC_ALL="C")
    rows = {}
    commands = {}
    for impl in active:
        binary, target = ("quick", "batch_" + op) if impl == "quick_batch" else (impl, op)
        commands[impl] = ["taskset", "-c", str(args.cpu), BIN / executable(binary, args.lanes, precision), target, precision, str(lo), str(hi)]

    # NOTE: alternate the order to distribute changes in core frequency and sibling load
    for lap in range(args.repeat):
        for impl in active if lap % 2 == 0 else reversed(active):
            data = sp.check_output([*commands[impl], str(args.passes), "1", "0"], env=env, text=True, timeout=args.timeout)
            count, ulp, scaled, checksum, elapsed = data.split()
            n = args.passes * int(count)
            if int(elapsed) <= 0 or (impl.startswith("quick") and float(scaled) > 1e-5):
                raise RuntimeError(f"invalid result for {impl} {op} {precision}: {data}")
            row = rows.setdefault(impl, dict(benchmark="math", op=op, precision=precision, impl=impl, n=n, inputs=int(count),
                                             domain=[lo, hi], cpu=args.cpu, samples=[], max_ulp=int(ulp),
                                             max_scaled_error=float(scaled), checksum=float(checksum)))
            if row["checksum"] != float(checksum):
                raise RuntimeError(f"inconsistent checksum for {impl} {op} {precision}")
            row["samples"].append(int(elapsed) / n)

    for impl, row in rows.items():
        if args.lanes > 1:
            row["lanes"] = args.lanes
        if op.startswith("root"):
            if impl == "micron" or (impl == "before" and not args.legacy):
                row["method"] = "nth_root"
            elif impl == "aocl" and args.lanes > 1:
                row["method"] = "powx(x, 1/n)"
            else:
                row["method"] = "rootn" if impl == "libm" and HAS_ROOTN and args.lanes == 1 else "pow(x, 1/n)"
        elif op == "rsqrt":
            row["method"] = "1/sqrt" if impl in LIBS or (impl == "libm" and not HAS_ROOTN) else "rsqrt"
        row["ns_per_op"] = statistics.median(row["samples"])
        if args.perf and impl in ("micron", "quick", "quick_batch", "before"):
            passes = max(args.passes, 4096)
            row["perf"] = profile([*commands[impl], str(passes), "1", "1"], env, passes * row["inputs"], args.timeout)
    return list(rows.values())


def label_for(row):
    return row["op"] + "." + row["precision"] + (f'x{row["lanes"]}' if "lanes" in row else "")


def table(rows, stream):
    keys = ["op", "impl", "N", "ns/op", "speedup", "max ulp", "max scaled"]
    with_perf = any("perf" in r for r in rows)
    if with_perf:
        keys += ["cy/op", "ipc", "fe %", "be %", "L1D miss/M", "LL miss/M", "HITM/M"]
    methods = any("method" in r for r in rows)
    if methods:
        keys.append("method")
    cells = []
    for r in rows:
        line = [label_for(r), r["impl"], str(r["n"]), f'{r["ns_per_op"]:.3f}',
                f'{r["speedup"]:.2f}x', str(r["max_ulp"]), f'{r["max_scaled_error"]:.2e}']
        if with_perf:
            p = r.get("perf", {})
            for key in ("cycles_per_op", "ipc", "frontend_pct", "backend_pct", "L1-dcache-load-misses_per_op",
                        "cache-misses_per_op", "mem_load_uops_l3_hit_retired.xsnp_hitm_per_op"):
                line.append("-" if key not in p else f'{p[key] * (1e6 if key.endswith("_per_op") and key != "cycles_per_op" else 1):.2f}')
        if methods:
            line.append(r.get("method", "-"))
        cells.append(line)
    widths = [max(14 if i < 2 else 10, max(map(len, col)) + 2) for i, col in enumerate(zip(keys, *cells))]
    reference = rows[0]["relative_to"] if len({r["relative_to"] for r in rows}) == 1 else "first available implementation per operation"
    print(f'\n[math throughput, speedup over {reference}]', file=stream)
    for i, line in enumerate([keys, *cells]):
        print("".join(s.ljust(w) if j < 2 else s.rjust(w) for j, (s, w) in enumerate(zip(line, widths))), file=stream)
        if i == 0:
            print("-" * sum(widths), file=stream)
    ports = [r for r in rows if "p0_per_cycle" in r.get("perf", {})]
    if ports:
        print("\n[haswell port uops per cycle and cache events per million operations]", file=stream)
        print(f'{"op":<14}{"impl":<14}' + "".join(f"{p:>7}" for p in range(8)) +
              f'{"L1I miss":>12}{"L2 miss":>12}{"L1D repl":>12}{"L2 RFO":>12}', file=stream)
        for row in ports:
            p = row["perf"]
            label = label_for(row)
            cycles = "".join(f'{p[f"p{i}_per_cycle"]:7.3f}' for i in range(8))
            cache = "".join(f'{p[k + "_per_op"] * 1e6:12.2f}'
                            for k in ("icache.misses", "l2_rqsts.miss", "l1d.replacement", "l2_trans.rfo"))
            print(f'{label:<14}{row["impl"]:<14}{cycles}{cache}', file=stream)


def supported(args, op, impl, precision):
    if args.lanes == 1:
        return not impl.startswith("quick") or op in QUICK
    if impl == "before" and args.legacy and op in ("cbrt", "root4", "root5", "log1p"):
        return False
    if impl in ("micron", "before"):
        return op in PACKED or (precision == "f32" and op in ("sin", "cos", "tan"))
    if impl == "libm":
        return op in ("cbrt", "root4", "root5", "log", "log2", "log10", "log1p")
    if impl == "aocl" and op in PACKED:
        if precision == "f64" and args.lanes == 4:
            return op in ("sqrt", "rsqrt", "root4", "root5", "log", "log2")
        return op != "log1p" or args.lanes * int(precision[1:]) == 128
    return False


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ops", nargs="*", help="operations to compare (default all)")
    parser.add_argument("--impl", action="append", choices=["micron", "quick", "quick_batch", "aocl", "fdlibm", "libm"])
    parser.add_argument("--lanes", type=int, choices=[1, 2, 4, 8], default=1,
                        help="compare per lane at f32x4 or f32x8 and f64x2 or f64x4")
    parser.add_argument("--baseline", type=Path, help="another micron checkout to build as the reference")
    parser.add_argument("--precision", choices=["f32", "f64"], action="append")
    parser.add_argument("--cpu", type=int, default=min(os.sched_getaffinity(0)))
    parser.add_argument("--passes", type=int, default=512)
    parser.add_argument("--repeat", type=int, default=7)
    parser.add_argument("--timeout", type=int, default=120)
    parser.add_argument("--no-build", action="store_true")
    parser.add_argument("--perf", action="store_true", help="collect Linux perf stat for micron including quick and baseline")
    parser.add_argument("--asm", action="store_true", help="emit Haswell and Zen 4 assembly in bin and exit")
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--json", action="store_true", help="emit JSON Lines")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.asm:
        assembly()
        return
    if args.list:
        print(*OPS, sep="\n")
        return
    if set(args.ops) - set(OPS) or args.cpu not in os.sched_getaffinity(0) or not (
            1 <= args.repeat <= 101 and 0 < args.passes < 2**31 and args.timeout > 0):
        parser.error("invalid operation, cpu, repeat count, pass count or timeout")
    if args.lanes > 1:
        args.precision = args.precision or (["f64"] if args.lanes == 2 else ["f32"])
        if any(args.lanes * int(p[1:]) not in (128, 256) for p in args.precision):
            parser.error("choose a 128 or 256 bit vector")
        if set(args.impl or []) - {"micron", "aocl", "libm"}:
            parser.error("packed comparisons support micron, aocl and libmvec")
        args.impl = args.impl or ["micron"]
    impls = list(dict.fromkeys(args.impl)) if args.impl else ["micron", "quick", "quick_batch", "aocl", "fdlibm", "libm"]
    if args.baseline:
        args.baseline = args.baseline.resolve()
        if not (args.baseline / "micron/math/trig.hpp").is_file():
            parser.error("invalid baseline checkout")
        impls = ["before", *impls]
    args.legacy = args.baseline and not (args.baseline / "src/math/bits/root.hpp").exists()
    jobs = []
    targets = {}
    for precision in args.precision or ("f64", "f32"):
        for op in args.ops or OPS:
            active = [impl for impl in impls if supported(args, op, impl, precision)]
            if not active and not args.ops:
                continue
            if not active:
                parser.error(f"no implementation of {op} selected")
            jobs.append((op, precision, active))
            for impl in active:
                target = "quick" if impl == "quick_batch" else impl
                targets[executable(target, args.lanes, precision)] = target, precision
    if not args.no_build:
        for target, precision in targets.values():
            build(target, args.baseline, args.lanes, precision)

    rows = []
    with (args.output.open("w") if args.output else nullcontext(sys.stdout)) as stream:
        for op, precision, active in jobs:
            group = measure(args, op, precision, active)
            for row in group:
                row.update(relative_to=active[0], speedup=group[0]["ns_per_op"] / row["ns_per_op"])
                if args.json:
                    print(json.dumps(row, allow_nan=False), file=stream, flush=True)
            rows.extend(group)
        if not args.json:
            table(rows, stream)


if __name__ == "__main__":
    main()
