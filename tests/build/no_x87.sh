#!/bin/sh
# distributed under the boost software license version one
set -eu
cd "$(dirname "$0")/../.."
cxx=${CXX:-clang++}
set -- "$@" -std=c++23 -march=x86-64 -ffreestanding -fno-exceptions -fno-rtti -O2 -I. -Isrc -c -o /dev/null

# math headers must work for integer code with both register files disabled
"$cxx" "$@" -mno-80387 -mno-mmx -mno-sse -x c++ - <<'CPP'
#include "src/math/sqrt.hpp"
#include "src/math/trig.hpp"

int
integer_log(int x)
{
  return micron::math::log2(x);
}
CPP

# exercise the printer with sse2 available and x87 disabled
"$cxx" "$@" -mno-80387 -DMICRON_NO_FP -include src/algorithm/algorithm.hpp tests/compiletests/echo_int128.cpp

# ordinary amd64 builds must still export the wide overloads
"$cxx" "$@" -x c++ - <<'CPP'
#include "src/math/sqrt.hpp"
#include "src/math/trig.hpp"

using namespace micron::math;
static_assert(micron::is_same_v<flong, long double>);
static_assert(micron::is_same_v<decltype(fatan2(1.0L, 2.0L)), long double>);
static_assert(micron::is_same_v<decltype(fsqrt(1.0L)), long double>);
static_assert(micron::is_same_v<decltype(ffmal(1.0L, 2.0L, 3.0L)), long double>);
static_assert(pi_t<long double>() > 3.0L);
CPP
