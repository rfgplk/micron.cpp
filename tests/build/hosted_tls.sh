#!/usr/bin/env bash
# Copyright (c) 2026 David Lucius Severus. Boost Software License 1.0.
# Load one GNU TLS module through both loaders and check each uses its own module IDs.
set -euo pipefail
cd "$(dirname "$0")/../.."
mkdir -p bin
out=$(mktemp -d "$PWD/bin/hosted-tls.XXXXXX")
trap 'rm -r -- "$out"' EXIT
cxx=${CXX:-g++}
read -r -a extra <<< "${CXXFLAGS:-}"
if "$cxx" "${extra[@]}" -dM -E -x c++ /dev/null | grep -w __i386__ >/dev/null; then
  extra+=(-msse2)
fi
common=(-std=c++26 -O1 -I. -I./src "${extra[@]}" tests/build/hosted_tls.cpp)
pic=(-fPIC -shared -DMICRON_TEST_TLS_DSO)
if "$cxx" -mtls-dialect=gnu -E -x c++ /dev/null >/dev/null 2>&1; then
  pic+=(-mtls-dialect=gnu)
fi
"$cxx" "${common[@]}" "${pic[@]}" -nostdlib -fno-stack-protector -o "$out/module.so"
"$cxx" "${common[@]}" "${pic[@]}" -nostdlib -fno-stack-protector -Wl,-Ttext-segment=0x200000 -o "$out/offset.so"
"$cxx" "${common[@]}" "${pic[@]}" -DMICRON_TEST_TLS_PIC -o "$out/native.so"
"$cxx" "${common[@]}" "$out/native.so" -o "$out/host"
for file in "$out/native.so" "$out/module.so"; do
  readelf -Ws "$file" | grep -E 'UND +___?tls_get_addr(@|$)' >/dev/null
done
for module in "$out/module.so" "$out/offset.so"; do
  status=0
  timeout 30 "$out/host" "$module" || status=$?
  if [[ $status != 1 ]]; then
    echo "FAIL hosted resolver isolation ($module, exit $status)" >&2
    exit 1
  fi
done
echo "PASS hosted resolver isolation"
