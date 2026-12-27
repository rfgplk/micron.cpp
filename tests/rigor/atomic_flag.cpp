//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_ABC_MT 1      // spawns threads/coroutines; abcmalloc's -k gate must be MT (bits/__abc_mt.hpp)

#include "../../src/atomic/atomic.hpp"
#include "../../src/atomic/flag.hpp"
#include "../../src/std.hpp"

#include "../snowball/snowball.hpp"

#include "../../src/linux/sys/time.hpp"      // micron::nanosleep
#include "../support/mt.hpp"                 // mtest::parallel (micron auto_thread; NOT <thread>/<atomic>)

using sb::check;
using sb::end_test_case;
using sb::require;
using sb::require_false;
using sb::require_true;
using sb::test_case;

int
main(void)
{
  using namespace micron;
  sb::print("=== ATOMIC_FLAG TESTS ===");

  test_case("default construction reads false");
  {
    atomic_flag f;
    require_false(f.test());
  }
  end_test_case();

  test_case("test_and_set returns false on first call, true on second");
  {
    atomic_flag f;
    require_false(f.test_and_set());
    require_true(f.test_and_set());
  }
  end_test_case();

  test_case("clear() resets to false");
  {
    atomic_flag f;
    f.test_and_set();
    require_true(f.test());
    f.clear();
    require_false(f.test());
  }
  end_test_case();

  test_case("test with each memory order executes");
  {
    atomic_flag f;
    f.test_and_set();
    require_true(f.test(memory_order::seq_cst));
    require_true(f.test(memory_order::acquire));
    require_true(f.test(memory_order::relaxed));
  }
  end_test_case();

  test_case("clear with each memory order executes");
  {
    atomic_flag f;
    f.test_and_set();
    f.clear(memory_order::release);
    require_false(f.test());
    f.test_and_set();
    f.clear(memory_order::seq_cst);
    require_false(f.test());
  }
  end_test_case();

  test_case("two-thread mutual exclusion via test_and_set/clear");
  {
    atomic_flag lock;
    int counter = 0;
    constexpr int kT = 2, kIters = 50000;
    mtest::parallel(kT, [&](int) {
      for ( int j = 0; j < kIters; ++j ) {
        while ( lock.test_and_set() ) {
        }
        ++counter;
        lock.clear();
      }
    });
    require(counter == kT * kIters);
  }
  end_test_case();

  test_case("wait(old) returns after another thread clears");
  {
    atomic_flag f;
    f.test_and_set();
    atomic_token<bool> waiter_done{ false };
    auto waiter = micron::solo::spawn([&]() {
      f.wait(true);
      waiter_done.store(true);
    });
    // give waiter time to enter the spin
    timespec_t nap{ 0, 20 * 1000 * 1000 };      // 20 ms
    micron::nanosleep(nap);
    require_false(waiter_done.get());
    f.clear();
    micron::solo::join(waiter);
    require_true(waiter_done.get());
  }
  end_test_case();

  test_case("4 producers race on test_and_set; exactly one wins per epoch");
  {
    constexpr int kT = 4;
    constexpr int kEpochs = 100;
    atomic_flag gate;
    atomic_token<int> winner_count{ 0 };
    atomic_token<int> finished{ 0 };
    atomic_token<int> epoch{ -1 };

    micron::__thread_pointer<micron::auto_thread<>> th[kT];
    for ( int t = 0; t < kT; ++t ) {
      th[t] = micron::solo::spawn([&]() {
        for ( int e = 0; e < kEpochs; ++e ) {
          while ( epoch.get(memory_order_acquire) != e ) {
          }
          if ( !gate.test_and_set() ) winner_count.fetch_add(1, memory_order_relaxed);
          // NOTE: finish the attempt before the driver can clear the gate
          finished.fetch_add(1, memory_order_acq_rel);
        }
      });
    }

    for ( int e = 0; e < kEpochs; ++e ) {
      gate.clear();
      winner_count.store(0, memory_order_relaxed);
      finished.store(0, memory_order_relaxed);
      epoch.store(e, memory_order_release);
      while ( finished.get(memory_order_acquire) < kT ) {
      }
      require(winner_count.get() == 1);
    }
    for ( int t = 0; t < kT; ++t ) micron::solo::join(th[t]);
  }
  end_test_case();

  sb::print("=== ALL ATOMIC_FLAG TESTS PASSED ===");
  return 1;
}
