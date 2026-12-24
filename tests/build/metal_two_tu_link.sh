#!/bin/sh
# A board and its application can both instantiate containers. Their allocation
# operators must coalesce into exactly one weak definition per signature.
# Run from the checkout root with sh tests/build/metal_two_tu_link.sh.
set -eu

CXX=${CXX:-g++}
OUT=${OUT:-bin/two_tu}
mkdir -p "$OUT"

FLAGS="-std=c++26 -O1 -I./src -I. -ffreestanding -nostdlib -nostdlib++ -fno-exceptions -fno-rtti
       -fno-stack-protector -fno-threadsafe-statics -fno-use-cxa-atexit -fno-common
       -fno-asynchronous-unwind-tables -fno-pie -mno-sse -mno-mmx -mno-80387 -mno-3dnow
       -mno-red-zone -DMICRON_PORT_METAL -DMICRON_NO_SIMD -DMICRON_NO_FP -DMICRON_NO_TLS
       -DMICRON_BB_PORT_POOL=1048576"

# the widest reach a board could plausibly have: containers, the printer, strings, hashing, sorting
cat > "$OUT/tu_a.cpp" <<'EOF'
#include <micron/maps.hpp>
#include <micron/print.hpp>
#include <micron/sort/sort.hpp>
#include <micron/strings.hpp>
#include <micron/vector.hpp>
extern "C" unsigned long tu_b_go(void);
extern "C" unsigned long tu_a_go(void)
{
  micron::vector<u32> v;
  v.push_back(1);
  micron::hopscotch_map<u64, u64> m;
  m[1] = 2;
  micron::string s{ "a" };
  s += "b";
  // odr-use the two that were broken, by name
  const byte b[4] = { 1, 2, 3, 4 };
  const char *t = "xy";
  return v.size() + m.size() + s.size() + micron::hash64(b, 4, 7)
         + static_cast<unsigned long>(micron::format::find(t, t + 2, 'y') != nullptr) + tu_b_go();
}
EOF
sed -e 's/tu_a_go/tu_c_go/; s/extern "C" unsigned long tu_b_go(void);//; s/+ tu_b_go()//' \
    -e 's/tu_c_go/tu_b_go/' "$OUT/tu_a.cpp" > "$OUT/tu_b.cpp"

# shellcheck disable=SC2086
$CXX $FLAGS -c "$OUT/tu_a.cpp" -o "$OUT/tu_a.o"
# shellcheck disable=SC2086
$CXX $FLAGS -c "$OUT/tu_b.cpp" -o "$OUT/tu_b.o"

# shellcheck disable=SC2086
$CXX $FLAGS -r -o "$OUT/joined.o" "$OUT/tu_a.o" "$OUT/tu_b.o"
got=$(nm -C --defined-only "$OUT/joined.o" | sed -nE 's/^[[:xdigit:]]+ W (operator (new|delete).*\(.*\))$/\1/p' | LC_ALL=C sort)

want=$(cat <<'EOF'
operator delete(void*)
operator delete(void*, std::align_val_t)
operator delete(void*, unsigned long)
operator delete(void*, unsigned long, std::align_val_t)
operator delete[](void*)
operator delete[](void*, std::align_val_t)
operator delete[](void*, unsigned long)
operator delete[](void*, unsigned long, std::align_val_t)
operator new(unsigned long)
operator new(unsigned long, std::align_val_t)
operator new[](unsigned long)
operator new[](unsigned long, std::align_val_t)
EOF
)
want=$(printf '%s\n' "$want" | LC_ALL=C sort -u)

if [ "$got" = "$want" ]; then
  echo "  ok    the two objects link with all 12 weak replacement operators"
  exit 0
fi

echo "  FAIL  the linked replacement operators changed" >&2
echo "  --- extra weak definitions ---" >&2
printf '%s\n' "$got" > "$OUT/got.txt"; printf '%s\n' "$want" > "$OUT/want.txt"
LC_ALL=C comm -23 "$OUT/got.txt" "$OUT/want.txt" | sed 's/^/          /' >&2
echo "  --- missing weak definitions ---" >&2
LC_ALL=C comm -13 "$OUT/got.txt" "$OUT/want.txt" | sed 's/^/          /' >&2
exit 1
