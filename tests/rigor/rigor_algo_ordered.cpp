//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/algorithm.hpp"
#include "../../src/vector.hpp"
#include "../support/algo_rigor.hpp"

using sb::end_test_case;
using sb::require;
using sb::require_false;
using sb::require_true;
using sb::test_case;

static bool
ordered_trial(mtest::prng &rng, unsigned trial)
{
  const bool desc = trial & 1;
  auto comp = [desc](int x, int y) { return desc ? x > y : x < y; };
  int a[36], b[36], expected[4][72], got[4][73];
  int na = 0, nb = 0, sizes[4]{};
  bool subset = true;
  for ( int i = 0; i < 9; ++i ) {
    const int key = desc ? 4 - i : i - 4;
    const int x = trial % 13 ? static_cast<int>(rng.next() % 5) : 0;
    const int y = trial % 17 ? static_cast<int>(rng.next() % 5) : 0;
    for ( int k = 0; k < x; ++k ) a[na++] = key;
    for ( int k = 0; k < y; ++k ) b[nb++] = key;
    if ( x < y ) subset = false;
    const int counts[] = { x > y ? x : y, x < y ? x : y, x > y ? x - y : 0, x < y ? y - x : x - y };
    for ( int j = 0; j < 4; ++j )
      for ( int k = 0; k < counts[j]; ++k ) expected[j][sizes[j]++] = key;
  }

  for ( int key = -5; key <= 5; ++key ) {
    int lo = 0;
    while ( lo < na && comp(a[lo], key) ) ++lo;
    int hi = lo;
    while ( hi < na && a[hi] == key ) ++hi;
    unsigned calls = 0;
    auto before = [&](int x) {
      ++calls;
      return comp(x, key);
    };
    if ( micron::partition_point(a, a + na, before) != a + lo || calls > 6 ) return false;
    if ( !micron::is_partitioned(a, a + na, before) ) return false;
    if ( micron::lower_bound(a, a + na, key, comp) != a + lo || micron::upper_bound(a, a + na, key, comp) != a + hi ) return false;
    if ( micron::binary_search(a, a + na, key, comp) != (hi > lo) ) return false;
    const auto range = micron::equal_range(a, a + na, key, comp);
    if ( range.a != a + lo || range.b != a + hi ) return false;
  }

  int mismatch = 0;
  while ( mismatch < na && mismatch < nb && a[mismatch] == b[mismatch] ) ++mismatch;
  const bool lex = mismatch == na ? na < nb : mismatch < nb && comp(a[mismatch], b[mismatch]);
  if ( micron::lexicographical_compare(a, a + na, b, b + nb, comp) != lex ) return false;
  if ( micron::includes(a, a + na, b, b + nb, comp) != subset ) return false;

  for ( auto &row : got )
    for ( auto &v : row ) v = 99;
  int *ends[] = { micron::set_union(a, a + na, b, b + nb, got[0], comp), micron::set_intersection(a, a + na, b, b + nb, got[1], comp),
                  micron::set_difference(a, a + na, b, b + nb, got[2], comp),
                  micron::set_symmetric_difference(a, a + na, b, b + nb, got[3], comp) };
  for ( int j = 0; j < 4; ++j ) {
    if ( ends[j] != got[j] + sizes[j] ) return false;
    for ( int i = 0; i < 73; ++i )
      if ( got[j][i] != (i < sizes[j] ? expected[j][i] : 99) ) return false;
  }
  return true;
}

static bool
partition_trial(mtest::prng &rng, int n)
{
  int a[129], yes[130], no[130];
  int ny = 0, nn = 0, calls = 0, counts[17]{};
  const int limit = static_cast<int>(rng.next() % 19) - 1;
  for ( int i = 0; i < n; ++i ) a[i] = static_cast<int>(rng.next() % 17);
  auto pred = [&](int x) {
    ++calls;
    return x < limit;
  };
  auto ends = micron::partition_copy(a, a + n, yes, no, pred);
  if ( calls != n ) return false;
  micron::for_each(a, a + n, [&](int x) { ++counts[x]; });
  for ( int i = 0; i < n; ++i ) {
    const int v = a[i] < limit ? yes[ny++] : no[nn++];
    if ( v != a[i] ) return false;
  }
  if ( ends.a != yes + ny || ends.b != no + nn ) return false;
  const auto pos = micron::partition(a, a + n, pred);
  if ( calls != 2 * n || pos != a + ny ) return false;
  for ( int i = 0; i < n; ++i ) {
    if ( (a[i] < limit) != (i < ny) || !counts[a[i]]-- ) return false;
  }
  if ( micron::for_each_n(a, n, [](int &v) { v = -1; }) != a + n ) return false;
  for ( int i = 0; i < n; ++i )
    if ( a[i] != -1 ) return false;
  return true;
}

static bool
scan_trial(mtest::prng &rng, int n)
{
  int a[130], b[130];
  micron::iota(a, a + n, -11);
  for ( int i = 0; i < n; ++i ) {
    if ( a[i] != i - 11 ) return false;
    a[i] = b[i] = static_cast<int>(rng.next() % 201) - 100;
  }
  b[n] = 999;
  if ( micron::inclusive_scan(b, b + n, b) != b + n ) return false;
  int total = 0;
  for ( int i = 0; i < n; ++i ) {
    total += a[i];
    if ( b[i] != total ) return false;
  }
  if ( micron::adjacent_difference(b, b + n, b) != b + n ) return false;
  for ( int i = 0; i < n; ++i )
    if ( b[i] != a[i] ) return false;
  const auto sub = [](int x, int y) { return x - y; };
  if ( micron::exclusive_scan(b, b + n, b, 41, sub) != b + n ) return false;
  total = 41;
  for ( int i = 0; i < n; ++i ) {
    if ( b[i] != total ) return false;
    total -= a[i];
  }
  if ( micron::inclusive_scan(a, a + n, b, sub, 41) != b + n ) return false;
  total = 41;
  for ( int i = 0; i < n; ++i ) {
    total -= a[i];
    if ( b[i] != total ) return false;
  }
  return b[n] == 999;
}

int
main()
{
  using vec = micron::vector<int>;
  test_case("move-only swap, empty reductions and equality-only patterns");
  {
    struct token {
      int id = 0;
      token() = default;
      token(const token &) = delete;
      token(token &&) noexcept = default;
      token &operator=(token &&) noexcept = default;
    };

    token a[2], b[2];
    a[0].id = 1;
    b[1].id = 2;
    micron::swap(a, b);
    require_true(a[1].id == 2 && b[0].id == 1);
    micron::swap(a[1], b[0]);
    require_true(a[1].id == 1 && b[0].id == 2);
    vec empty;
    require_true(micron::mean<int>(empty) == 0 && micron::geomean(empty) == 0 && micron::harmonicmean(empty) == 0);

    struct symbol {
      int id;
      bool operator==(const symbol &) const = default;
    };

    symbol hay[320]{}, needle[257]{};
    hay[0].id = 1;
    require_true(micron::search(hay, hay + 320, needle, needle + 257) == hay + 1);
    require_true(micron::find_end(hay, hay + 320, needle, needle + 257) == hay + 63);
  }
  end_test_case();

  test_case("ordered ranges against multiset frequencies and linear bounds");
  {
    mtest::prng rng(0x44c813e5u);
    for ( unsigned i = 0; i < 4096; ++i ) require_true(ordered_trial(rng, i));
    vec a{ -1, 0, 0, 2 };
    const vec &c = a;
    require_true(micron::equal_range(c, 0).a == c.begin() + 1);
    require_true(micron::equal_range(a, 0).b == a.begin() + 3);
    require_true(micron::binary_search(c, 2));
    require_true(micron::upper_bound(c, -1) == c.begin() + 1);
    require_true(micron::lower_bound(a, 42) == a.end());
    require_true(micron::partition_point(c, [](int x) { return x < 2; }) == c.end() - 1);
    require_false(micron::is_partitioned(c, [](int x) { return x == 0; }));
  }
  end_test_case();

  test_case("partition copy preserves order and in-place partition preserves multiplicity");
  {
    mtest::prng rng(0x5137d10cu);
    for ( int i = 0; i < 4096; ++i ) require_true(partition_trial(rng, i % 130));
    vec a{ -1, 0, 1, 2 };
    micron::for_each(a, [](int &x) { x += 2; });
    const auto &c = a;
    int total = 0;
    micron::for_each(c, [&](int x) { total += x; });
    require(total, 10);
  }
  end_test_case();

  test_case("permutations visit all 12 distinct words in both directions and wrap");
  {
    vec a{ 1, 1, 2, 3 };
    auto number = [&] { return 1000 * a[0] + 100 * a[1] + 10 * a[2] + a[3]; };
    int ascending[12]{};
    for ( int i = 0; i < 12; ++i ) {
      ascending[i] = number();
      if ( i ) require_true(ascending[i - 1] < ascending[i]);
      require_true(micron::next_permutation(a) == (i < 11));
    }
    require(number(), 1123);
    require_false(micron::prev_permutation(a));
    for ( int i = 11; i >= 0; --i ) {
      require(number(), ascending[i]);
      require_true(micron::prev_permutation(a) == (i > 0));
    }
    require(number(), 3211);
    require_true(micron::next_permutation(a, [](int x, int y) { return x > y; }));
    require(number(), 3121);
    require_false(micron::next_permutation(a.begin(), a.begin()));
    require_false(micron::prev_permutation(a.begin(), a.begin() + 1));
  }
  end_test_case();

  test_case("numeric ranges preserve in-place inputs and output bounds");
  {
    mtest::prng rng(0x957bf4au);
    for ( int i = 0; i < 4096; ++i ) require_true(scan_trial(rng, i % 130));
    vec a(7);
    micron::iota(a, -2);
    require(a[6], 4);
    require(micron::fold<int, long, long>(a.begin(), a.end(), 0L, [](long x, const long *y) { return x + *y; }, 3), -3L);
  }
  end_test_case();

  test_case("ragged columns, cut endpoints, bounded heaps and empty rotations");
  {
    micron::vector<vec> rows;
    require_true(micron::melt(rows).size() == 0);
    rows.push_back(vec{ 1, 2 });
    rows.push_back(vec{});
    rows.push_back(vec{ 3, 4, 5 });
    auto flat = micron::melt(rows);
    const int values[] = { 1, 3, 2, 4, 5 };
    const int indices[] = { 0, 2, 0, 2, 2 };
    require_true(flat.size() == 5);
    for ( int i = 0; i < 5; ++i ) {
      require(flat[i][0], values[i]);
      require(flat[i][1], indices[i]);
    }
    vec v{ -5, 1, 2, 4, 6, 7 };
    auto bins = micron::cut(v, vec{ 0, 1, 4, 6 });
    int expected[] = { 0, 0, 1, 1, 2, 3 };
    for ( int i = 0; i < 6; ++i ) require(bins[i], expected[i]);
    for ( int x : micron::cut(v, vec{}) ) require(x, 0);
    require_true(micron::cycle_rotate(v.begin(), v.end(), v.end()) == v.begin());
    micron::make_heap(v, 4);
    require(v[0], 4);
    require(v[4], 6);
    micron::make_heap(v, 99);
    require_true(micron::is_heap(v));
    micron::pop_heap(v, 99);
    require(v[5], 7);
    micron::push_heap(v, 99);
    require_true(micron::is_heap(v));
    micron::sort_heap(v);
    require(v[0], -5);
    require(v[5], 7);
  }
  end_test_case();
  return 1;
}
