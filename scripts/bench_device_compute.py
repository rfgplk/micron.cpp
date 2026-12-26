#!/usr/bin/env python3
#  Copyright (c) 2024- David Lucius Severus
#
#  Distributed under the Boost Software License, Version 1.0.
#  See accompanying file LICENSE_1_0.txt or copy at
#  http://www.boost.org/LICENSE_1_0.txt
"""Time the verified dispatches in the device compute test."""
import argparse
import json
from pathlib import Path
import re
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--save", type=Path)
parser.add_argument("--json", action="store_true")
args = parser.parse_args()
test = subprocess.run(["bin/device_compute"], capture_output=True, text=True, timeout=120)
if test.returncode != 1:
    raise SystemExit(test.stderr or "device verification failed")
clean = re.sub(r"\x1b\[[0-9;]*m", "", test.stdout)
rows = []
for api, name, ns in re.findall(r"(vulkan|opencl) (.+) (\d+)$", clean, re.M):
    rows.append(dict(api=api, adapter=name, calls=64, elements=1024, ns=int(ns), ns_per_op=int(ns)/64))
if {r["api"] for r in rows} != {"vulkan", "opencl"}:
    raise SystemExit("missing compute results")
width = max(7, *(len(r["adapter"]) for r in rows))
table = f"{'api':<8}  {'adapter':<{width}}  {'calls':>8}  {'ns/op':>14}\n"
for r in rows:
    table += f"{r['api']:<8}  {r['adapter']:<{width}}  {r['calls']:8}  {r['ns_per_op']:14.3f}\n"
doc = json.dumps(dict(records=rows), indent=2) + "\n"
if args.save:
    args.save.with_suffix(".bbench").write_text(table)
    args.save.with_suffix(".json").write_text(doc)
print(doc if args.json else table, end="")
