//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/algorithm.hpp"

constexpr bool
algorithm_ranges(int base)
{
  int a[6]{}, out[8]{};
  micron::iota(a, a + 6, base);
  if ( micron::inclusive_scan(a, a + 6, out) != out + 6 || out[5] != 6 * base + 15 ) return false;
  if ( micron::adjacent_difference(out, out + 6, out) != out + 6 || out[5] != a[5] ) return false;
  if ( micron::exclusive_scan(a, a + 6, out, 0) != out + 6 || out[5] != 5 * base + 10 ) return false;
  const auto bounds = micron::equal_range(a, a + 6, base + 3);
  if ( bounds.a != a + 3 || bounds.b != a + 4 || !micron::binary_search(a, a + 6, base + 4) ) return false;
  const int b[] = { base + 3, base + 6 };
  if ( micron::set_union(a, a + 6, b, b + 2, out) != out + 7 || !micron::includes(out, out + 7, b, b + 2) ) return false;
  if ( micron::set_intersection(a, a + 6, b, b + 2, out) != out + 1 || out[0] != base + 3 ) return false;
  if ( micron::set_difference(a, a + 6, b, b + 2, out) != out + 5 || out[3] != base + 4 ) return false;
  if ( micron::set_symmetric_difference(a, a + 6, b, b + 2, out) != out + 6 || out[5] != base + 6 ) return false;
  if ( !micron::lexicographical_compare(a, a + 6, b, b + 2) ) return false;
  if ( !micron::next_permutation(a, a + 6) || !micron::prev_permutation(a, a + 6) ) return false;
  if ( micron::search_n(a, a + 6, 1, base + 2) != a + 2 ) return false;
  int seen = 0;
  micron::for_each(a, a + 6, [&](int x) { seen += x; });
  if ( seen != 6 * base + 15 || micron::for_each_n(a, 0, [](int &) { }) != a ) return false;
  auto even = [](int x) { return x % 2 == 0; };
  auto positions = micron::partition_copy(a, a + 6, out, out + 4, even);
  if ( positions.a != out + 3 || positions.b != out + 7 ) return false;
  if ( micron::partition(a, a + 6, even) != a + 3 || !micron::is_partitioned(a, a + 6, even) ) return false;
  return micron::accumulate(a, a + 6, 0) == 6 * base + 15;
}

static_assert(algorithm_ranges(-1));

int
main()
{
  volatile int base = 13;
  return algorithm_ranges(base) ? 1 : 6;
}
