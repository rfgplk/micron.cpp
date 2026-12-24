#!/bin/sh

set -eu

if [ ! -f external/x86/x86.h ] || [ ! -f external/arm/arm.h ] || [ ! -f external/bbench/bench.hpp ]; then
  python3 scripts/provision_externals.py
fi

duck_cxx=${CXX:-/usr/bin/g++}
mkdir -p bin
duck_build_output=$(mktemp bin/.duck.XXXXXXXX)
duck_host=$(mktemp -d bin/.duck-host.XXXXXXXX)
trap 'rm -f "$duck_build_output"; rm -rf "$duck_host"' EXIT HUP INT TERM

# Duck runs on Linux and uses the full process and file APIs. Only the driver
# needs these headers. Target builds use this checkout's port and allocator.
host_revision=488a900d6e3fe055a9206716d5b5e89ed0e1510f
if ! git cat-file -e "$host_revision:src/io/io.hpp" 2>/dev/null; then
  echo "Missing Duck host headers. Run git fetch --depth=1 origin $host_revision and retry." >&2
  exit 1
fi
git archive "$host_revision" src micron | tar -x -C "$duck_host"
ln -s ../../external "$duck_host/external"

case "$duck_cxx" in
*clang++*)
  "$duck_cxx" -std=c++23 -O3 -ffast-math -march=native -m64 -Wall -Wextra -Wpedantic \
    -Wno-variadic-macros -Wno-inline -fstack-protector-strong -fstack-clash-protection \
    -fstrict-overflow -flto=thin -fdiagnostics-color=always tools/src/main.cc -lm -lpthread \
    -I"$duck_host" -I"$duck_host/src" -L./libs/ -o "$duck_build_output"
  ;;
*)
  "$duck_cxx" -std=c++23 -Ofast -march=native -fmodulo-sched -fmodulo-sched-allow-regmoves \
    -fgcse-sm -fgcse-las -m64 -Wall -Wextra -Wpedantic -Wno-variadic-macros -Wno-inline \
    -fstack-protector-strong -fstack-clash-protection -fstrict-overflow -fext-numeric-literals \
    -flto=8 -fdiagnostics-color=always -fconcepts-diagnostics-depth=2 tools/src/main.cc -lm \
    -lpthread -I"$duck_host" -I"$duck_host/src" -L./libs/ -o "$duck_build_output"
  ;;
esac
mv -f "$duck_build_output" bin/duck
