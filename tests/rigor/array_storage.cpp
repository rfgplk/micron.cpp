//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/array.hpp"
#include "../../src/array/iarray.hpp"
#include "../../src/array/mdarray.hpp"

#include "../snowball/snowball.hpp"

namespace
{

struct alignas(128) packet {
  u8 bytes[128];
};

struct counted {
  static inline usize calls = 0;
  u32 value;

  counted() : value(++calls) { }
};

struct assigned {
  static inline usize calls = 0;
  u32 value;

  assigned &
  operator=(const assigned &source)
  {
    ++calls;
    value += source.value;
    return *this;
  }
};

static_assert(micron::is_trivially_copyable_v<counted> && !micron::is_trivially_constructible_v<counted>);
static_assert(!micron::is_trivially_copyable_v<assigned> && micron::is_trivially_constructible_v<assigned>);

template<typename Array>
void
check_end()
{
  Array values;
  const Array &view = values;
  sb::require_true(values.end() == values.begin() + values.size());
  sb::require_true(view.end() == view.begin() + view.size());
  sb::require_true(view.cend() == view.cbegin() + view.size());
}

template<typename T, usize N>
void
check_add()
{
  micron::carray<T, N> values;
  for ( usize i = 0; i < N; ++i ) values[i] = static_cast<T>(i);
  values += T{ 3 };
  for ( usize i = 0; i < N; ++i ) sb::require_true(values[i] == static_cast<T>(i + 3));
}

}      // namespace

int
main()
{
  sb::test_case("array iterators point one past the last element");
  check_end<micron::array<u32, 1>>();
  check_end<micron::carray<u32, 16>>();
  check_end<micron::farray<u32, 17>>();
  check_end<micron::conarray<u32, 16>>();
  check_end<micron::iarray<u32, 7>>();
  sb::end_test_case();

  sb::test_case("carray scalar addition covers full blocks and tails");
  check_add<float, 1024>();
  check_add<float, 1031>();
  check_add<double, 512>();
  check_add<double, 515>();
  sb::end_test_case();

  sb::test_case("mdarray copies all bytes into independent aligned storage");
  {
    micron::mdarray<packet, 2> source(17, 3), target(2, 2);
    for ( usize i = 0; i < source.size(); ++i ) {
      for ( usize j = 0; j < sizeof(packet); ++j ) {
        sb::require_true(source.data()[i].bytes[j] == 0);
        source.data()[i].bytes[j] = static_cast<u8>(i * 13 + j);
      }
    }
    const micron::mdarray<packet, 2> copy(source);
    target = source;
    source.clear();
    sb::require_true(copy.data() != target.data());
    const micron::mdarray<packet, 2> *copies[] = { &copy, &target };
    for ( const auto *a : copies ) {
      sb::require_true(reinterpret_cast<usize>(a->data()) % alignof(packet) == 0);
      sb::require_true(a->shape(0) == 17 && a->shape(1) == 3 && a->stride(0) == 3 && a->stride(1) == 1);
      for ( usize i = 0; i < a->size(); ++i )
        for ( usize j = 0; j < sizeof(packet); ++j ) sb::require_true(a->data()[i].bytes[j] == static_cast<u8>(i * 13 + j));
    }
  }
  sb::end_test_case();

  sb::test_case("mdarray byte copies retain nontrivial default construction");
  {
    counted::calls = 0;
    micron::mdarray<counted, 2> source(3, 5), target;
    const micron::mdarray<counted, 2> copy(source);
    target = source;
    sb::require_true(counted::calls == 45);
    for ( usize i = 0; i < source.size(); ++i ) sb::require_true(copy.data()[i].value == i + 1 && target.data()[i].value == i + 1);
  }
  sb::end_test_case();

  sb::test_case("mdarray element assignment retains initial zero values");
  {
    assigned::calls = 0;
    micron::mdarray<assigned, 2> source(3, 5), target;
    for ( usize i = 0; i < source.size(); ++i ) source.data()[i].value = i + 1;
    const micron::mdarray<assigned, 2> copy(source);
    target = source;
    sb::require_true(assigned::calls == 30);
    for ( usize i = 0; i < source.size(); ++i ) sb::require_true(copy.data()[i].value == i + 1 && target.data()[i].value == i + 1);
  }
  sb::end_test_case();
  return 1;
}
