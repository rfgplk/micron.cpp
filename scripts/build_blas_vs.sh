#!/usr/bin/env bash
# copyright since 2024 david lucius severus
# distributed under the boost software license version one point zero
# see the accompanying license file
set -euo pipefail

blis=${BLIS_SRC:-/code/Git/blis}
openblas=${OPENBLAS_SRC:-/code/Git/OpenBLAS}
jobs=${JOBS:-6}
work=$(mktemp -d "${TMPDIR:-/var/tmp}/micron-blas.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
export TMPDIR="$work"

# build the two archives outside the source checkouts
snapshot() {
    mkdir "$work/$1"
    git -C "$2" log -1 --format="$1 %H"
    git -C "$2" archive HEAD | tar -xf - -C "$work/$1"
}

adapter() {
    bin/duck build benches/versus/v_blas_cblas.cpp --std c++23 --perf --fp --no-ssp --no-lto \
        -i . -i "$2" -l "$3" --lib "$1" -o "$work"
    mv "$work/v_blas_cblas" "bin/benches/v_blas_$1"
}

snapshot blis "$blis"
snapshot openblas "$openblas"
bin/duck batch duckfiles/blas_vs.duck
(cd "$work/blis" && ./configure --enable-cblas --disable-threading --disable-shared haswell && make -j"$jobs")
adapter blis "$work/blis/include/haswell" "$work/blis/lib/haswell"
make -C "$work/openblas" -j"$jobs" libs TARGET=HASWELL USE_THREAD=0 NO_AFFINITY=1 NO_SHARED=1 \
    NO_LAPACK=1 NOFORTRAN=1 BUILD_SINGLE=1 BUILD_DOUBLE=1
adapter openblas "$work/openblas" "$work/openblas"
