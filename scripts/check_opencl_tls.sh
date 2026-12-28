#!/bin/sh
#  Copyright (c) 2026- David Lucius Severus
#  Distributed under the Boost Software License, Version 1.0.
set -eu
cd "$(dirname "$0")/.."

check_tls()
{
  mode=$1
  shift
  out="bin/opencl/tls-${mode#-}"
  bin/duck build tests/build/opencl_tls.cpp "$mode" --start ./start -i . --std c++23 -O2 --no-lto -o "$out" "$@"

  # NOTE: a runtime linker error can also exit with status one
  status=0
  log=$("$out/opencl_tls" 2>&1) || status=$?
  printf '%s\n' "$log"
  if [ "$status" -ne 1 ] || ! printf '%s\n' "$log" | grep -Fq 'opencl loader preserved main thread tls'; then
    echo "OpenCL startup check failed for $mode" >&2
    exit 1
  fi
}

check_tls -k --opencl
check_tls -ke --lib OpenCL
