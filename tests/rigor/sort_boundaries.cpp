//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/array/array.hpp"
#include "../../src/slice.hpp"
#include "../../src/sort/sorts.hpp"
#include "../../src/vector/vector.hpp"
#include "../snowball/snowball.hpp"

namespace
{
template<typename T> struct record {
  T key;
  usize ordinal;
  record() = delete;

  record(T k, usize i) : key(k), ordinal(i) { }
};

struct keys_view: mc::raw_slice<int> {
  using size_type = usize;

  int *
  data()
  {
    return ptr;
  }
};

template<typename T, typename Sort>
void
stable_order(const T *keys, usize n, Sort sort)
{
  mc::vector<record<T>> rows;
  for ( usize i = 0; i < n; ++i ) rows.emplace_back(keys[i], i);
  sort(rows, [](const auto &row) { return row.key; });
  sb::require(rows.size() == n);
  for ( usize i = 0; i < n; ++i ) {
    sb::require(rows[i].ordinal < n);
    sb::require(rows[i].key == keys[rows[i].ordinal]);
    if ( i ) {
      sb::require(rows[i - 1].key <= rows[i].key);
      if ( rows[i - 1].key == rows[i].key ) sb::require(rows[i - 1].ordinal < rows[i].ordinal);
    }
  }
}
}      // namespace

int
main()
{
  sb::test_case("partial sort clamps an oversized unsigned limit before narrowing it");
  mc::array<int, 5> a{ 3, 5, 1, 4, 2 };
  mc::sort::partial_sort(a, ~usize{ 0 });
  for ( usize i = 0; i < a.size(); ++i ) sb::require(a[i] == static_cast<int>(i + 1));
  mc::sort::partial_sort(a, ~usize{ 0 }, [](int x, int y) { return x > y; });
  for ( usize i = 0; i < a.size(); ++i ) sb::require(a[i] == static_cast<int>(a.size() - i));
  sb::end_test_case();

  sb::test_case("selection handles out-of-range ranks and empty input");
  mc::sort::nth_element(a, ~usize{ 0 });
  for ( usize i = 0; i < a.size(); ++i ) sb::require(a[i] == static_cast<int>(a.size() - i));
  sb::require(mc::sort::quickselect(a, ~usize{ 0 }) == 5);
#if defined(__micron_exceptions)
  mc::vector<int> empty;
  bool rejected = false;
  try {
    (void)mc::sort::quickselect(empty, 0);
  } catch ( const mc::except::library_error & ) {
    rejected = true;
  }
  sb::require(rejected);
#endif
  sb::end_test_case();

  sb::test_case("radix preserves the complete key and the order of tied records");
  const auto radix = [](auto &rows, auto key) { mc::sort::radix(rows, key); };
  const auto counting = [](auto &rows, auto key) { mc::sort::counting(rows, key); };
  const auto floating = [](auto &rows, auto key) { mc::sort::fradix(rows, key); };
  const int small[]{ 3, -1, 0, -1, 3, -2 };
  stable_order(small, 6, counting);
  stable_order(small, 6, radix);
  const double doubles[]{ 3.25, -5.0, 3.25, -5.0, 0, 0.125 };
  stable_order(doubles, 6, floating);
  const long double extended[]{ 3.25L, -5.0L, 3.25L, -5.0L, 0, 0.125L };
  stable_order(extended, 6, floating);
#if defined(__micron_has_int128)
  constexpr i128 high = i128{ 1 } << 99;
  const i128 wide[]{ high, -high, 0, -high, high, 0 };
  stable_order(wide, 6, radix);
  stable_order(wide, 6, counting);
  mc::vector<i128> v{ 7, high, -high, 0, 9 };
  mc::sort::radix<mc::vector<i128>>(v.begin() + 1, v.end() - 1);
  sb::require(v[0] == 7 && v[1] == -high && v[2] == 0 && v[3] == high && v[4] == 9);
#endif
  sb::end_test_case();

  sb::test_case("sorting a view never scatters into its own input");
  u32 state = 0x658db87a;
  for ( usize n = 0; n < 128; ++n ) {
    int work[128], expected[128], original[128];
    keys_view view{ { work, n } };
    for ( usize i = 0; i < n; ++i ) {
      state ^= state << 13;
      state ^= state >> 17;
      state ^= state << 5;
      const int v = original[i] = work[i] = static_cast<int>(state % 19) - 9;
      usize j = i;
      while ( j && v < expected[j - 1] ) {
        expected[j] = expected[j - 1];
        --j;
      }
      expected[j] = v;
    }
    mc::sort::counting(view);
    for ( usize i = 0; i < n; ++i ) {
      sb::require(work[i] == expected[i]);
      work[i] = original[i];
    }
    mc::sort::radix(view);
    for ( usize i = 0; i < n; ++i ) sb::require(work[i] == expected[i]);
  }
  sb::end_test_case();

  sb::test_case("uniform keys need linear partition work");
  mc::vector<int> equal(4096, 11);
  usize comparisons = 0;
  auto less = [&](int x, int y) {
    ++comparisons;
    return x < y;
  };
  mc::sort::quick(equal, less);
  sb::require(comparisons < 4 * equal.size());
  comparisons = 0;
  sb::require(mc::sort::quickselect(equal, 2000, less) == 11);
  sb::require(comparisons < 4 * equal.size());
  sb::end_test_case();
  return 1;
}
