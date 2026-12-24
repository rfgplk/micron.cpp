//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_ABC_MT 1

#include "../../src/memory/pointers/hazard.hpp"
#include "../../src/pointer.hpp"
#include "../../src/sync/yield.hpp"
#include "../../src/thread/thread.hpp"
#include "../../src/thread/thread_types/auto_thread.hpp"

#include "../snowball/snowball.hpp"

namespace
{
struct item {
  static inline int alive = 0;
  int value;

  explicit item(int v = 0) : value(v) { ++alive; }

  item(const item &other) : value(other.value) { ++alive; }

  ~item() { --alive; }
};

template<template<typename> class Owner> struct link {
  Owner<link> next;
  int value;

  explicit link(int v) : value(v) { }
};

template<template<typename> class Owner>
void
move_child()
{
  using node = link<Owner>;
  Owner<node> head(1);
  head->next = Owner<node>(2);
  head = micron::move(head->next);
  sb::require(head->value, 2);
}

micron::thread_pointer<int> left;
micron::thread_pointer<int> right;
micron::atomic_token<int> ready{ 0 };

void
assign_repeatedly(int direction)
{
  ready.fetch_add(1, micron::memory_order_release);
  while ( ready.get(micron::memory_order_acquire) != 2 ) micron::yield();
  for ( int i = 0; i < 8192; ++i ) {
    if ( direction )
      left = right;
    else
      right = left;
  }
}
}      // namespace

int
main()
{
  sb::test_case("assign from a child while releasing its parent");
  {
    move_child<micron::unique_pointer>();
    move_child<micron::shared_pointer>();
    move_child<micron::thread_pointer>();
    using node = link<micron::shared_pointer>;
    micron::shared_pointer<node> head(1);
    head->next = micron::shared_pointer<node>(2);
    head = head->next;
    sb::require(head->value, 2);
    sb::require(head.refs(), usize{ 1 });
  }
  sb::end_test_case();

  sb::test_case("same-address reset and transfer preserve the live object");
  {
    micron::ptr<item> a(7);
    sb::require_true(micron::voidify(a) == a.get());
    a.reset(a.get());
    item *p = a.get();
    a = p;
    sb::require_true(!p && a->value == 7);
    micron::atom_ptr<item> b(8);
    b.reset(b.get());
    micron::atom_ptr_arr<item> data(3);
    data.reset(data.get());
    micron::atom_ptr_arr<item> dest;
    dest = micron::move(data);
    sb::require_true(!data && dest);
    sb::require(item::alive, 5);
  }
  sb::require(item::alive, 0);
  sb::end_test_case();

  sb::test_case("manual pointers clear once, transfer ownership and release arrays");
  {
    micron::fptr<item> ptr(3);
    ptr.clear();
    sb::require_true(!ptr);
    ptr.clear();
    micron::fptr<item[]> data(3);
    data[2].value = 9;
    const auto &view = data;
    sb::require(view[2].value, 9);
    item *released = view.release();
    sb::require_true(!data);
    delete[] released;
    micron::fptr<item> owner(7);
    auto shared = owner.convert<micron::sptr<item>>();
    sb::require_true(!owner && shared->value == 7);
  }
  sb::require(item::alive, 0);
  sb::end_test_case();

  sb::test_case("hazard protection fails closed at capacity and recovers on reuse");
  {
    int a = 1, b = 2;
    micron::atomic<int *> source(&a);
    micron::hazard_pointer guard;
    {
      micron::hazard_pointer rest[micron::__max_hazard_threads - 1];
      micron::hazard_pointer extra;
      sb::require_true(extra.protect(source) == nullptr);
      int *p = &a;
      sb::require_true(!extra.try_protect(p, source) && !p);
    }
    int *p = &b;
    sb::require_true(!guard.try_protect(p, source) && p == &a);
    sb::require_true(guard.try_protect(p, source));
    guard.reset_protection(p);
    sb::require_true(guard.empty());
    auto owned = micron::make_hazard<item>(4);
    auto moved = micron::move(owned);
    sb::require_true(owned.empty() && !moved.empty());
    sb::require(item::alive, 1);
  }
  sb::require(item::alive, 0);
  sb::end_test_case();

  sb::test_case("thread pointer self-value assignment keeps its constructor input alive");
  {
    micron::thread_pointer<item> value(5);
    value = *value;
    sb::require(value->value, 5);
    sb::require(item::alive, 1);
  }
  sb::require(item::alive, 0);
  sb::end_test_case();

  sb::test_case("opposite thread pointer assignments finish and preserve both owners");
  {
    left = 1;
    right = 2;
    auto first = micron::solo::spawn<micron::auto_thread<>>(assign_repeatedly, 0);
    auto second = micron::solo::spawn<micron::auto_thread<>>(assign_repeatedly, 1);
    micron::solo::join(first);
    micron::solo::join(second);
    sb::require_true(left.get() == right.get());
    sb::require(left.refs(), usize{ 2 });
    left = nullptr;
    right = nullptr;
  }
  sb::end_test_case();
  return 1;
}
