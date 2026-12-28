#pragma once

#include <micron/linux/process/exec.hpp>

#include <micron/chrono.hpp>

#include <micron/io/console.hpp>

#include <micron/linux/std.hpp>
#include <micron/std.hpp>

#include "../recipes/gnu/config.hh"

#include "../recipes/gnu/batch.hh"
#include "../recipes/gnu/qemu.hh"

template<typename T = void>
int
cicd_test(const auto &cfs)
  requires(recipes::__using_gnu)
{
  using namespace recipes::gnu;

  struct test_t {
    string_type name;
    int rc;
  };

  if ( cfs.empty() ) return 0;

  // a cross target we can't build or launch here is skipped, not failed
  if ( !target_runnable(cfs[0]) ) {
    if ( cfs[0].arch == __arch::wasm32 ) {
      mc::console("WASM test failed: missing ", __missing_for(cfs[0]));
      return static_cast<int>(cfs.size());
    }
    duck::tint(mc::color::yellow);
    mc::console("Skipping ", cfs.size(), " target(s): missing ", __missing_for(cfs[0]));
    duck::tint(mc::color::reset);
    return 0;
  }

  int failed = 0;
  mc::fvector<test_t> stats;
  stats.reserve(cfs.size());
  for ( const auto &conf : cfs ) {
    duck::tint(mc::color::blue);
    mc::consoled("Building and testing: ");
    duck::tint(mc::color::green);
    mc::console(conf.target);
    duck::tint(mc::color::reset);

    {
      auto command = recipes::gnu::batch(conf);
      if ( int r = recipes::gnu::verdict_of(recipes::gnu::execute_batch<mc::exec_wait>(conf, command)); r != 0 ) {
        duck::tint(mc::color::red);
        mc::console("[ ", conf.target, " failed to compile, exit: ", r, " ]");
        duck::tint(mc::color::reset);
        ++failed;
        continue;
      }
    };
    mc::console(needs_emulation(conf) ? "Emulating: " : "Testing: ", conf.target_out);

    auto start = mc::now();
    auto status = run_target_timed<mc::exec_wait>(conf);      // --timeout <sec>, else identical to run_target
    auto end = mc::now();
    stats.emplace_back(conf.target_out, verdict_of(status.status));
    if ( end - start > 1000 )
      mc::console("Execution took: ", (end - start) / 1000, " seconds");
    else
      mc::console("Execution took: ", (end - start), " milliseconds");
  }

  for ( auto &n : stats ) {
    const bool ok = (n.rc == __snowball_pass);
    if ( !ok ) ++failed;
    duck::tint(ok ? mc::color::green : mc::color::red);
    mc::console("[ ", n.name, " returned: ", n.rc, "  ", decode_snowball(n.rc), " ]");
    duck::tint(mc::color::reset);
  }
  if ( failed != 0 ) {
    duck::tint(mc::color::red);
    mc::console(failed, " of ", cfs.size(), " test(s) FAILED");
    duck::tint(mc::color::reset);
  }
  return failed > 255 ? 255 : failed;
}
