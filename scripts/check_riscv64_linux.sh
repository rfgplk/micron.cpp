#!/bin/sh
#  Copyright (c) 2026- David Lucius Severus
#  Distributed under the Boost Software License, Version 1.0.
set -efu

if [ "$#" -lt 1 ]; then
  echo "usage: $0 Linux-Image [--all | static-micron-test ...]" >&2
  exit 2
fi
kernel=$(realpath "$1")
shift
if [ "$#" -eq 0 ]; then
  set -- bin/run-gcc/riscv64 bin/run-clang/riscv64
elif [ "$1" = --all ]; then
  set -- $(awk '$1 == "test" {sub(/^.*\//, "", $2); sub(/\.cpp$/, "", $2); print $NF "/" $2}' duckfiles/riscv64.duck)
fi
[ "$#" -gt 0 ] && [ "$#" -le 999 ] || exit 2
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/root/proc" "$tmp/root/dev" "$tmp/root/tmp"
# NOTE: linux io bounds needs a directory with several distinct entries
mkdir -p "$tmp/root/tests/smoke"
for name in array.cpp fold.cpp memset.cpp substr.cpp; do
  touch "$tmp/root/tests/smoke/$name"
done
bin/duck build tests/build/riscv64_init.cpp init --riscv64 -k --direct --std c++23 --start ./start -i . -i src -Oz --gc -o "$tmp/root"
i=0
for test in "$@"; do
  i=$((i + 1))
  name=$(printf 'test%03d' "$i")
  echo "guest /$name runs $test"
  cp "$test" "$tmp/root/$name"
  chmod +x "$tmp/root/$name"
done
(cd "$tmp/root" && find . -print | cpio --quiet -o -H newc > "$tmp/init.cpio")
gzip "$tmp/init.cpio"
timeout 180 qemu-system-riscv64 -M virt -cpu rv64,v=false -smp 2 -m 512 -bios default \
  -nographic -monitor none -nic none -no-reboot -kernel "$kernel" -initrd "$tmp/init.cpio.gz" \
  -append "console=ttyS0 rdinit=/init panic=1 -- $i" > "$tmp/serial" 2>&1 || {
    cat "$tmp/serial"
    exit 1
  }
cat "$tmp/serial"
grep -q '^micron guest passed' "$tmp/serial"
