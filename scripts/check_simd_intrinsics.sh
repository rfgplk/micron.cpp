#!/usr/bin/env bash
#  Copyright (c) 2024- David Lucius Severus
#  Distributed under the Boost Software License, Version 1.0.
set -eu

usage() {
  echo "Usage: $0 [--arch amd64|i386|arm64|arm32|all] [SRC.cpp]"
  echo 'Compile the SIMD probe or a custom translation unit with GCC and Clang.'
}

arch=all
src=
while (( $# )); do
  case "$1" in
    --arch) (( $# > 1 )) || { usage >&2; exit 2; }; arch=$2; shift ;;
    --arch=*) arch=${1#*=} ;;
    -h|--help) usage; exit 0 ;;
    -*) usage >&2; exit 2 ;;
    *) [[ -z $src && -f $1 ]] || { usage >&2; exit 2; }
       src=$(realpath -- "$1") ;;
  esac
  shift
done

cd "$(dirname "${BASH_SOURCE[0]}")/.."
duck=${DUCK:-bin/duck}
if [[ -z ${DUCK:-} && ! -x $duck ]]; then duck=duck; fi
manifest=duckfiles/simd_intrinsics.duck
if [[ $arch == all && -z $src ]]; then
  exec "$duck" batch "$manifest"
fi

# Each output directory ends in its target name.
count=0
fail=0
while read -r -a row; do
  [[ ${row[0]:-} == compile ]] || continue
  [[ $arch == all || ${row[-1]##*/} == "$arch" ]] || continue
  if [[ -n $src ]]; then row[1]=$src; fi
  count=$((count + 1))
  "$duck" "${row[@]}" || fail=1
done < "$manifest"
(( count )) || { usage >&2; exit 2; }
exit "$fail"
