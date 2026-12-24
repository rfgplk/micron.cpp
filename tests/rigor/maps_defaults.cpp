//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/map.hpp"
#include "../../src/maps.hpp"
#include "../snowball/snowball.hpp"

namespace
{
namespace mc = micron;
static_assert(mc::is_same_v<mc::map<u64, u64>, mc::robin_map<u64, u64>>);
static_assert(mc::is_same_v<mc::fast_map<u64>, mc::hopscotch_map<mc::hash64_t, u64>>);
static_assert(mc::is_same_v<mc::swiss<u64, u64, 32>, mc::stack_swiss_map<u64, u64, 32, 16>>);
static_assert(mc::is_same_v<mc::stack_swiss_map<u64, u64, 32>, mc::stack_swiss_map<u64, u64, 32, 32>>);

template<class Map>
void
replace()
{
  Map m;
  u64 *first = m.insert(7, 11);
  sb::require(first && *first == 11);
  u64 *second = m.insert(7, 23);
  sb::require(second && *second == 23 && m.size() == 1 && m.at(7) == 23);
}

template<class Map>
void
retain()
{
  Map m;
  auto first = m.insert(u64(7), u64(11));
  static_assert(mc::is_same_v<decltype(first), mc::pair<bool, u64 *>>);
  sb::require(first.a && first.b && *first.b == 11);
  auto second = m.insert(u64(7), u64(23));
  sb::require(!second.a && second.b && *second.b == 11 && m.size() == 1);
  auto updated = m.insert_or_assign(u64(7), u64(31));
  sb::require(!updated.a && updated.b && *updated.b == 31 && m.size() == 1);
}

template<class Map>
void
snapshot()
{
  const Map empty;
  const auto a = empty.insert(7, 11);
  const auto b = a.insert(7, 23);
  const auto c = b.erase(7);
  static_assert(mc::is_same_v<decltype(b), const Map>);
  sb::require(!empty.size() && !c.size());
  sb::require(a.size() == 1 && b.size() == 1 && a.at(7) == 11 && b.at(7) == 23);
}

void
probe_window()
{
  // Force a window that wraps past the last slot using the actual hash of each key.
  mc::swiss<u64, u64, 32> bounded;
  mc::stack_swiss_map<u64, u64, 32> full;
  u64 keys[17]{};
  usize n = 0;
  for ( u64 k = 1; n < 17 && k < 100000; ++k )
    if ( mc::hash<mc::hash64_t>(k) % 32 == 31 ) keys[n++] = k;
  sb::require(n == 17);
  for ( usize i = 0; i < 16; ++i ) {
    sb::require(bounded.insert(keys[i], i + 1).a);
    sb::require(full.insert(keys[i], i + 1).a);
  }
  auto overflow = bounded.insert(keys[16], 17);
  sb::require(!overflow.a && !overflow.b && bounded.size() == 16);
  sb::require(full.insert(keys[16], 17).a && full.size() == 17);
  sb::require(bounded.erase(keys[0]));
  auto again = bounded.insert(keys[15], 99);
  sb::require(!again.a && again.b && *again.b == 16);
  sb::require(bounded.insert(keys[16], 17).a && bounded.size() == 16);
}
}      // namespace

int
main()
{
  sb::test_case("robin and btree insertion replaces the mapped value");
  replace<mc::robin_map<u64, u64>>();
  replace<mc::btree_map<u64, u64>>();
  sb::end_test_case();

  sb::test_case("swiss and rb insertion retains the value until explicit assignment");
  retain<mc::stack_swiss_map<u64, u64, 32>>();
  retain<mc::heap_swiss_map<u64, u64>>();
  retain<mc::rb_map<u64, u64>>();
  probe_window();
  sb::end_test_case();

  sb::test_case("hopscotch identifies by stored hash and conmap returns insertion status");
  {
    mc::fast_map<u64> h;
    const mc::hash64_t key = 71;
    const auto hash = mc::hash<mc::hash64_t>(key);
    u64 *first = h.insert(key, 11);
    sb::require(first && *first == 11);
    u64 *duplicate = h.insert_asis(hash, 23);
    sb::require(duplicate && *duplicate == 11 && h.find_hash(hash) == duplicate && h.size() == 1);
    mc::conmap<u64, u64> c;
    static_assert(mc::is_same_v<decltype(c.insert(7, 11)), bool>);
    sb::require(c.insert(7, 11) && !c.insert(7, 23) && c.at(7) == 11);
    sb::require(!c.insert_or_assign(7, 31) && c.at(7) == 31 && c.size() == 1);
  }
  sb::end_test_case();

  sb::test_case("persistent updates replace only in the returned snapshot");
  snapshot<mc::immutable_map<u64, u64>>();
  snapshot<mc::immutable_table<u64, u64>>();
  snapshot<mc::pmap<u64, u64>>();
  sb::end_test_case();
  return 1;
}
