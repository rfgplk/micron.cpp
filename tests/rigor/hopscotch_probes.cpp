//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/maps/hopscotch.hpp"
#include "../snowball/snowball.hpp"

namespace
{
u64
home_of(u64 h, usize mask)
{
  h = (h ^ (h >> 30)) * 0xbf58476d1ce4e5b9ull;
  h = (h ^ (h >> 27)) * 0x94d049bb133111ebull;
  return (h ^ (h >> 31)) & mask;
}

template<usize N>
void
collisions(u64 (&hashes)[N], usize home, usize slots)
{
  usize n = 0;
  for ( u64 k = 1; n < N && k < 1000000; ++k )
    if ( home_of(k, slots - 1) == home ) hashes[n++] = k;
  sb::require(n == N);
}

template<usize MH>
void
window(usize from_end)
{
  micron::hopscotch_map<u64, u64, MH> map(4096);
  const usize slots = map.__slot_count();
  const usize home = slots - from_end;
  u64 keys[MH + 2]{};
  collisions(keys, home, slots);
  u64 *values[MH + 1]{};
  for ( usize i = 0; i <= MH; ++i ) values[i] = map.insert_asis(keys[i], i + 1);
  sb::require(map.__slot_count() == slots && map.size() == MH + 1);
  const auto &view = map;
  for ( usize i = 0; i <= MH; ++i ) sb::require(view.find_hash(keys[i]) == values[i] && *values[i] == i + 1);
  sb::require(!map.find_hash(0) && !map.erase_hash(0));
  sb::require(!map.find_hash(keys[MH + 1]) && !map.erase_hash(keys[MH + 1]));
  for ( usize i = 0; i < MH; ++i ) sb::require(map.erase_hash(keys[i]));
  sb::require(map.size() == 1 && map.find_hash(keys[MH]) == values[MH]);
  sb::require(map.insert_asis(keys[MH], 1234) == values[MH] && *values[MH] == MH + 1);
  sb::require(map.erase_hash(keys[MH]) && map.empty());
  sb::require(map.insert_asis(keys[MH + 1], 77) == values[0]);
  auto moved = micron::move(map);
  sb::require(!map.find_hash(keys[MH + 1]) && !map.erase_hash(keys[MH + 1]));
  sb::require(moved.find_hash(keys[MH + 1]) == values[0] && *values[0] == 77);
}

struct tracked_hash {
  u64 value;
  static inline usize count = 0;
  static inline u64 seen[16]{};

  tracked_hash(u64 v = 0) : value(v) { }

  operator u64() const { return value; }

  bool
  operator==(u64 other) const
  {
    if ( count < 16 ) seen[count] = value;
    ++count;
    return value == other;
  }
};

struct tracked_node {
  tracked_hash key;
  u64 value;

  void
  clear()
  {
    key = 0;
    value = 0;
  }
};

void
trace(usize from_end)
{
  micron::hopscotch_map<u64, u64, 7, tracked_node> map(4096);
  u64 keys[4]{};
  collisions(keys, map.__slot_count() - from_end, map.__slot_count());
  map.insert_asis(keys[0], 1);
  map.insert_asis(keys[1], 2);
  auto *last = map.insert_asis(keys[2], 3);
  sb::require(map.erase_hash(keys[1]));
  for ( usize i = 0; i < 4; ++i ) {
    tracked_hash::count = 0;
    if ( i == 0 ) sb::require(map.find_hash(keys[2]) == last);
    if ( i == 1 ) sb::require(map.insert_asis(keys[2], 4) == last);
    if ( i == 2 ) sb::require(!map.find_hash(keys[3]));
    if ( i == 3 ) sb::require(map.erase_hash(keys[2]));
    sb::require(tracked_hash::count == (i == 2 ? 8u : 3u));
    sb::require(tracked_hash::seen[0] == keys[0] && tracked_hash::seen[1] == 0 && tracked_hash::seen[2] == keys[2]);
    for ( usize j = 3; j < tracked_hash::count; ++j ) sb::require(tracked_hash::seen[j] == 0);
  }
}
}      // namespace

int
main()
{
  sb::test_case("hopscotch visits the last allowed slot across erased entries");
  window<0>(1);
  window<1>(2);
  window<7>(1);
  for ( usize n = 1; n <= 35; ++n ) window<32>(n);
  sb::end_test_case();

  sb::test_case("hopscotch preserves custom node comparison order");
  trace(1);
  trace(10);
  sb::end_test_case();
  return 1;
}
