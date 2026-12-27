#!/bin/sh
#  Copyright (c) 2026- David Lucius Severus
#  Distributed under the Boost Software License, Version 1.0.

set -eu
if [ "$#" -eq 0 ]; then
    echo "usage: sh scripts/run_netbsd.sh <suite.list> ..." >&2
    exit 2
fi
report=$(mktemp)
trap 'rm -f "$report"' EXIT
passed=0
total=0
for suite do
    dir=$(dirname "$suite")
    while read -r limit name; do
        total=$((total + 1))
        status=0
        timeout -k 3 "$limit" "$dir/$name" </dev/null >"$report" 2>&1 || status=$?
        if [ "$status" -eq 1 ]; then
            passed=$((passed + 1))
            echo "PASS $name"
        else
            echo "FAIL $name (exit $status)" >&2
            cat "$report" >&2
        fi
    done < "$suite"
done
echo "$passed of $total passed"
[ "$passed" -eq "$total" ] && [ "$total" -gt 0 ]
