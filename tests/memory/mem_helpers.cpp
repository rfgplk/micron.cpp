//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/memory/actions.hpp"

// Hosted sanitizer headers can subsequently install the one-argument alloca macro.
namespace
{
bool
stack_array()
{
  int *stack = alloca(1 + 3, int);
  stack[3] = 25;
  return stack[3] == 25;
}
}      // namespace

#include "../../src/allocator.hpp"
#include "../../src/memory/addr.hpp"
#include "../../src/memory/cmemory/__unroll_memcpy.hpp"
#include "../../src/memory/compare.hpp"
#include "../../src/memory/fresh.hpp"
#include "../../src/memory/persist.hpp"
#include "../../src/memory/pointers/free.hpp"

namespace
{
constexpr bool
byte_operations()
{
  u32 words[] = { 0x11111111u, 0x22222222u, 0x33333333u };
  byte bytes[12]{};
  micron::cbyteset<5>(words, 0x44);
  micron::experimental::constexpr_bytecpy(bytes, words, 12);
  for ( usize i = 0; i < 12; ++i )
    if ( bytes[i] != (i < 5 ? 0x44 : i < 8 ? 0x22 : 0x33) ) return false;

  for ( usize i = 0; i < 12; ++i ) bytes[i] = static_cast<byte>(i + 1);
  micron::constexpr_bytecpy(words, bytes, 11);
  micron::constexpr_bytemove(words + 1, words, 7);
  micron::constexpr_bytecpy(bytes, words, 12);
  for ( usize i = 0; i < 11; ++i )
    if ( bytes[i] != (i < 4 ? i + 1 : i - 3) ) return false;
  if ( bytes[11] != 0x33 ) return false;
  micron::constexpr_rbytemove(words[0], words[1], 7);
  micron::constexpr_bytecpy(bytes, words, 12);
  for ( usize i = 0; i < 7; ++i )
    if ( bytes[i] != i + 1 ) return false;
  if ( bytes[7] != 4 ) return false;

  const u16 src[] = { 5, 6, 7 };
  u16 dst[3]{};
  if ( micron::compare_n<u16>(dst, src, usize{ 3 }) >= 0 ) return false;
  micron::constexpr_memmove(dst, src, 3);
  if ( micron::compare_range(dst, dst + 3, src) || micron::compare_range(dst, src, 3) ) return false;
  micron::constexpr_rmemmove(words[0], src[0], 3);
  for ( usize i = 0; i < 3; ++i )
    if ( words[i] != src[i] || dst[i] != src[i] ) return false;
  return true;
}

static_assert(byte_operations());

struct item {
  int value;
  void operator&() const = delete;
};

constexpr bool
equal_item(const item *a, const item *b)
{
  return a->value == b->value;
}

template<typename T> struct view {
  using pointer = T *;
  using iterator = T *;
  using const_iterator = const T *;
  using value_type = T;
  using reference = T &;
  using size_type = usize;
  T *base;
  usize count;

  T *
  data()
  {
    return base;
  }

  const T *
  data() const
  {
    return base;
  }

  T *
  begin()
  {
    return base;
  }

  T *
  end()
  {
    return base + count;
  }

  const T *
  begin() const
  {
    return base;
  }

  const T *
  end() const
  {
    return base + count;
  }

  const T *
  cbegin() const
  {
    return base;
  }

  const T *
  cend() const
  {
    return base + count;
  }

  T &
  operator[](usize i)
  {
    return base[i];
  }

  usize
  size() const
  {
    return count;
  }
};

bool
bounded_transfers()
{
  int from[] = { 2, 4, 6, 8 };
  int to[] = { 0, 0, -1, -2 };
  view<int> src{ from, 4 }, dest{ to, 2 }, empty{ nullptr, 0 };
  const auto &read = src;
  auto transfer = [&](auto fn) {
    to[0] = to[1] = 0;
    fn();
    return to[0] == 2 && to[1] == 4 && to[2] == -1 && to[3] == -2;
  };
  if ( !transfer([&] { micron::fresh_shallow_copy(dest, read); }) ) return false;
  if ( !transfer([&] { micron::fresh_shallow_copy(dest, src); }) ) return false;
  if ( !transfer([&] { micron::fresh_shallow_move(dest, src); }) ) return false;
  if ( !transfer([&] { micron::fresh_copy(dest, src); }) ) return false;
  if ( !transfer([&] { micron::fresh_copy(dest, read); }) ) return false;
  if ( !transfer([&] { micron::fresh_copy_assign(dest, src); }) ) return false;
  if ( !transfer([&] { micron::fresh_copy_assign(dest, read); }) ) return false;
  if ( !transfer([&] { micron::fresh_move(dest, src); }) ) return false;
  if ( !transfer([&] { micron::fresh_move_assign(dest, src); }) ) return false;
  micron::fresh_copy(empty, read);
  micron::fresh_move_assign(src, src);
  return !micron::compare_n(src, dest, 4) && micron::compare_range(src, dest) == 2 && !micron::compare_range(empty, empty)
         && !micron::compare_n(empty, src, 1);
}

struct tracked {
  static inline int alive{};
  int value;

  explicit tracked(int v) : value(v) { ++alive; }

  tracked(tracked &&other) : value(other.value)
  {
    other.value = 0;
    ++alive;
  }

  tracked(const tracked &other) : value(other.value)
  {
#if !defined(__micron_freestanding) || defined(__micron_eh)
    if ( value == 12 ) throw value;
#endif
    ++alive;
  }

  ~tracked() { --alive; }
};

bool
tracked_transfers()
{
  {
    tracked from[] = { tracked(11), tracked(12), tracked(13) };
    alignas(tracked) byte storage[2 * sizeof(tracked)]{};
    view<tracked> dest{ reinterpret_cast<tracked *>(storage), 2 }, src{ from, 3 };
#if !defined(__micron_freestanding) || defined(__micron_eh)
    try {
      micron::fresh_deep_copy(dest, src);
      return false;
    } catch ( int value ) {
      if ( value != 12 || tracked::alive != 3 ) return false;
    }
#endif
    micron::fresh_move(dest, src);
    if ( tracked::alive != 5 || dest[0].value != 11 || dest[1].value != 12 || src[2].value != 13 ) return false;
    micron::fresh_destroy_fast(dest);
    if ( tracked::alive != 3 ) return false;
  }
  return tracked::alive == 0;
}

struct template_grant {
  alignas(128) static inline byte storage[512]{};
  static inline usize alignment{};
  static inline bool released{};

  template<usize Alignment>
  static micron::chunk<byte>
  create(usize n)
  {
    released = false;
    alignment = Alignment;
    return { storage, n };
  }

  template<usize Alignment>
  static void
  destroy(byte *p)
  {
    released = p == storage && Alignment == alignment;
  }
};

struct sized_grant: template_grant {
  template<usize Alignment>
  static void
  destroy(micron::chunk<byte> c)
  {
    released = c.ptr == storage && Alignment == alignment && c.len <= sizeof(storage);
  }
};

struct runtime_grant: template_grant {
  static micron::chunk<byte>
  create(usize n, usize align)
  {
    alignment = align;
    released = false;
    return { storage, n };
  }

  static void
  destroy(byte *p)
  {
    released = p == storage;
  }
};

template<typename Grant>
bool
array_grants()
{
  u32 *first = micron::__allocator_allocate_array<Grant, u32>(8);
  first[7] = 42;
  micron::__allocator_deallocate_array<Grant>(first);
  if ( !Grant::released ) return false;
  u32 *second = micron::__allocator_allocate_array<Grant, u32>(8, 128);
  if ( reinterpret_cast<uintptr_t>(second) % 128 ) return false;
  second[7] = 43;
  micron::__allocator_deallocate_array<Grant>(second);
  return Grant::released;
}
}      // namespace

int
main()
{
  if ( !byte_operations() ) return 2;
  if ( !bounded_transfers() ) return 3;
  item a[]{ { 10 }, { 20 } }, b[]{ { 10 }, { 20 } };
  if ( !micron::compare_range(a, b, 2, equal_item) || !micron::compare_n<equal_item>(a, b, 2) ) return 4;
  if ( !micron::compare_n(a, b, 2, equal_item) || !micron::compare_range<equal_item>(a, b, 2) ) return 5;
  if ( micron::construct_at(a[1], 7) != a + 1 || micron::compare_range(a, b, 2, equal_item) ) return 6;
  if ( micron::not_null(a + 1)->value != 7 || micron::max_cast(71u) != 71 ) return 7;
  const volatile int *p = &a[1].value;
  if ( micron::voidify(p) != &a[1].value || micron::max_cast(p) != reinterpret_cast<usize>(p) ) return 8;
  auto &&ref = micron::forward_like<item &&>(a[1]);
  if ( micron::addr(ref) != a + 1 ) return 9;
  if ( !stack_array() ) return 10;

  micron::free_pointer<int> owned(9);
  micron::free_pointer<int> alias(owned);
  if ( alias.release() != owned.get() ) return 11;
  owned.clear();
  micron::free_pointer<int[]> array(usize{ 3 });
  micron::free_pointer<int[]> borrowed(array);
  if ( borrowed.release() != array.get() ) return 12;
  array.clear();

  if ( !array_grants<template_grant>() ) return 13;
  if ( !array_grants<sized_grant>() ) return 14;
  if ( !array_grants<runtime_grant>() || runtime_grant::alignment != 128 ) return 15;
  if ( !tracked_transfers() ) return 16;
  byte src[35]{}, dest[35]{};
  src[34] = 7;
  micron::experimental::__memcpy_32(dest, src, 35);
  if ( dest[34] != 7 ) return 17;
  const u16 numbers[] = { 11, 12, 13 };
  u32 wide[3]{};
  if ( !micron::smemmove<u32, const u16, 1>(wide, numbers, 3) || wide[2] != 13 ) return 18;
#if defined(MICRON_ALLOCATOR_STATS) && !defined(__micron_arch_wasm32)
  using retiring = micron::allocator_retiring<>;
  retiring::reset_stats();
  auto memory = retiring::create(91, 128);
  retiring::destroy(memory, 128);
  auto other = retiring::create<128>(91);
  retiring::destroy<128>(other);
  if ( retiring::stats().deallocations != 2 || retiring::stats().current_bytes != 0 ) return 19;
#endif
  return 1;
}
