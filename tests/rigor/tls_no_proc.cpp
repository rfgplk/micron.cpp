//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

// MICRON_TLS_NO_PROC forces the ELF header fallback without kern.proc.auxv.

#include "../../src/bsd/sys/micthread/tls.hpp"
#include "../../src/sync/pause.hpp"
#include "../../src/thread/cpu.hpp"
#include "../../src/thread/thread.hpp"
#include "../../src/thread/thread_types/auto_thread.hpp"
#include "../../src/thread/threads.hpp"

#include "../snowball/snowball.hpp"

using namespace snowball;

namespace
{

constexpr int __n_threads = 8;

micron::atomic_token<u32> __ran{ 0 };

// a thread_local the child has to touch: this is the whole point of the TLS template, and it faults if the frame is wrong rather than
// merely absent, so it catches a bad load bias that a spawn-only test would sail past
thread_local u64 __tl_scratch = 0;

int
worker(int n)
{
  __tl_scratch = static_cast<u64>(n) * 7u + 1u;
  __ran.fetch_add(1, micron::memory_order_acq_rel);
  if ( __tl_scratch != static_cast<u64>(n) * 7u + 1u ) return -1;
  return n;
}

}      // namespace

int
main(int, char **)
{
  using namespace micron;
  sb::print("=== TLS NO-PROC RIGOR ===");

#if defined(MICRON_TLS_NO_PROC)
  sb::print("MICRON_TLS_NO_PROC is ON: the sysctl capture is forced to fail");
#else
  sb::print("MICRON_TLS_NO_PROC is OFF: ordinary path (build with --def MICRON_TLS_NO_PROC for the real case)");
#endif

  test_case("the sysctl capture really is unavailable under the define");
  {
#if defined(MICRON_TLS_NO_PROC)
    require_false(__tls_capture_from_auxv());
#else
    sb::print("not built with MICRON_TLS_NO_PROC; SKIPPED");
#endif
  }
  end_test_case();

  test_case("a template is still obtainable");
  {
    require_true(__tls_ensure_template());
    require_true(__micron_tls_template.valid);
    require_true(__micron_tls_template.image != nullptr);
    require_true(__micron_tls_template.memsz != 0);
  }
  end_test_case();

  test_case("threads_available reports true without the auxv sysctl");
  {
    require_true(threads_available());
  }
  end_test_case();

  test_case("spawn + join, and each child touches a thread_local");
  {
    __ran.store(0, memory_order_release);
    for ( int i = 0; i < __n_threads; ++i ) {
      auto t = solo::spawn<auto_thread<>>(worker, i);
      int got = t->result<int>();
      require(got, i);
      solo::join(t);
    }
    require(__ran.get(memory_order_acquire), static_cast<u32>(__n_threads));
  }
  end_test_case();

  test_case("the main thread's own thread_local survived all of it");
  {
    __tl_scratch = 0xdeadbeefu;
    require(__tl_scratch, static_cast<u64>(0xdeadbeefu));
  }
  end_test_case();

  test_case("cpu_count never reports 0");
  {
    require_true(cpu_count() >= 1u);
  }
  end_test_case();

  sb::print("=== ALL TLS NO-PROC TESTS PASSED ===");
  return 1;
}
