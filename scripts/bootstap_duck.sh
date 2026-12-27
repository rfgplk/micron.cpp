#!/bin/sh

set -eu

if [ ! -f external/x86/x86.h ] || [ ! -f external/arm/arm.h ] || [ ! -f external/bbench/bench.hpp ]; then
  python3 scripts/provision_externals.py
fi

duck_cxx=${CXX:-/usr/pkg/bin/clang++}
mkdir -p bin
duck_build_output=$(mktemp bin/.duck.XXXXXXXX)
trap 'rm -f "$duck_build_output"' EXIT HUP INT TERM

set --
if [ "$(uname -m)" = i386 ]; then
  set -- -march=pentium4
fi
case "$duck_cxx" in
*clang++*)
  "$duck_cxx" "$@" -std=c++23 -O3 -ffast-math -Wall -Wextra -Wpedantic \
    -Wno-variadic-macros -Wno-inline -fstack-protector-strong -fstack-clash-protection \
    -fstrict-overflow -fdiagnostics-color=always tools/src/main.cc -lm -lpthread -lgcc_s \
    -I. -I./src -L./libs/ -o "$duck_build_output"
  ;;
*)
  "$duck_cxx" "$@" -std=c++23 -Ofast -fmodulo-sched -fmodulo-sched-allow-regmoves \
    -fgcse-sm -fgcse-las -Wall -Wextra -Wpedantic -Wno-variadic-macros -Wno-inline \
    -fstack-protector-strong -fstack-clash-protection -fstrict-overflow -fext-numeric-literals \
    -flto=8 -fdiagnostics-color=always -fconcepts-diagnostics-depth=2 tools/src/main.cc -lm \
    -lpthread -I. -I./src -L./libs/ -o "$duck_build_output"
  ;;
esac
mv -f "$duck_build_output" bin/duck
