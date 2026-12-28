#pragma once

#include <micron/linux/process/exec.hpp>

#include <micron/chrono.hpp>

#include <micron/io/console.hpp>

#include <micron/linux/std.hpp>
#include <micron/std.hpp>

// NOTE: process-level parallelism only
#include <micron/linux/sys/sysfs.hpp>

#include "../recipes/gnu/config.hh"
#include "../recipes/gnu/qemu.hh"

#include "build.hh"

template<typename T = void>
u32
parallel_jobs(const auto &cfs)
  requires(recipes::__using_gnu)
{
  u32 jobs = 0;
  for ( const auto &conf : cfs )
    if ( conf.jobs ) {
      jobs = conf.jobs;
      break;
    }
  if ( !jobs ) jobs = static_cast<u32>(mc::posix::sysfs::cpu::online_count());
  return jobs ? jobs : 1;
}

template<typename F>
mc::vector<mc::status_t>
run_parallel(usize count, u32 jobs, F &&spawn_at)
  requires(recipes::__using_gnu)
{
  mc::vector<mc::status_t> stats;
  stats.reserve(count);
  usize next = 0;
  usize running = 0;
  auto fill = [&]() {
    while ( running < jobs and next < count ) {
      stats.push_back(spawn_at(next++));
      ++running;
    }
  };
  fill();
  while ( running > 0 ) {
    int wstat = 0;
    auto pid = mc::wait(&wstat);
    if ( pid <= 0 ) {
      // a missing wait status must fail even when grading snowball tests
      stats.resize(count);
      for ( auto &s : stats )
        if ( s.pid >= 0 ) s.status = mc::w_exitcode(127, 0);
      break;
    }
    for ( auto &s : stats )
      if ( s.pid == pid ) {
        s.status = wstat;
        s.pid = -pid;      // mark reaped so a recycled pid can't double-match
        --running;
        break;
      }
    fill();
  }
  return stats;
}

inline mc::vector<mc::status_t> (*parallel_dispatch)(const mc::vector<recipes::gnu::config_t> &, u32) = nullptr;

template<typename T = void>
int
build_parallel(auto &cfs)
  requires(recipes::__using_gnu)
{
  if ( cfs.empty() ) return 0;
  const u32 jobs = parallel_jobs(cfs);
  duck::tint(mc::color::blue);
  mc::consoled("Building ");
  duck::tint(mc::color::green);
  mc::consoled(cfs.size());
  duck::tint(mc::color::blue);
  mc::consoled(" targets in parallel with ");
  duck::tint(mc::color::green);
  mc::consoled(jobs);
  duck::tint(mc::color::blue);
  mc::console(" jobs");
  duck::tint(mc::color::reset);
  auto start = mc::now();

  auto stats = parallel_dispatch ? parallel_dispatch(cfs, jobs)
                                 : run_parallel(cfs.size(), jobs, [&](usize i) { return build<mc::exec_continue>(cfs[i]); });

  auto end = mc::now();
  int failed = 0;
  for ( usize i = 0; i < cfs.size(); i++ ) {
    if ( int r = recipes::gnu::verdict_of(stats[i].status); r != 0 ) {
      ++failed;
      duck::tint(mc::color::red);
      mc::console("[ FAILED ", cfs[i].target, " exit: ", r, " ]");
    }
  }
  duck::tint(failed ? mc::color::red : mc::color::green);
  mc::consoled(cfs.size() - static_cast<usize>(failed), " of ", cfs.size(), " targets built; ");
  duck::tint(mc::color::yellow);
  if ( end - start > 1000 )
    mc::console("compilation took: ", (end - start) / 1000, " seconds");
  else
    mc::console("compilation took: ", (end - start), " milliseconds");
  duck::tint(mc::color::reset);
  return failed ? 1 : 0;
}

template<typename T = void>
int
cicd_test_parallel(const auto &cfs)
  requires(recipes::__using_gnu)
{
  using namespace recipes::gnu;
  if ( cfs.empty() ) return 0;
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
  const u32 jobs = parallel_jobs(cfs);
  duck::tint(mc::color::blue);
  mc::consoled("Building and testing ");
  duck::tint(mc::color::green);
  mc::consoled(cfs.size());
  duck::tint(mc::color::blue);
  mc::consoled(" targets in parallel with ");
  duck::tint(mc::color::green);
  mc::consoled(jobs);
  duck::tint(mc::color::blue);
  mc::console(" jobs");
  duck::tint(mc::color::reset);

  auto built = parallel_dispatch ? parallel_dispatch(cfs, jobs) : run_parallel(cfs.size(), jobs, [&](usize i) { return build<mc::exec_continue>(cfs[i]); });

  int failed = 0;
  mc::vector<usize> runnable;
  for ( usize i = 0; i < cfs.size(); i++ ) {
    if ( int r = verdict_of(built[i]); r != 0 ) {
      duck::tint(mc::color::red);
      mc::console("[ ", cfs[i].target, " failed to compile, exit: ", r, " ]");
      duck::tint(mc::color::reset);
      ++failed;
    } else
      runnable.push_back(i);
  }

  auto start = mc::now();
  auto ran = run_parallel(runnable.size(), jobs, [&](usize i) { return run_target<mc::exec_continue>(cfs[runnable[i]]); });
  auto end = mc::now();

  for ( usize i = 0; i < runnable.size(); i++ ) {
    const int rc = verdict_of(ran[i].status);
    const bool ok = (rc == __snowball_pass);
    if ( !ok ) ++failed;
    duck::tint(ok ? mc::color::green : mc::color::red);
    mc::console("[ ", cfs[runnable[i]].target_out, " returned: ", rc, "  ", decode_snowball(rc), " ]");
    duck::tint(mc::color::reset);
  }
  duck::tint(mc::color::yellow);
  if ( end - start > 1000 )
    mc::console("Execution took: ", (end - start) / 1000, " seconds");
  else
    mc::console("Execution took: ", (end - start), " milliseconds");
  duck::tint(mc::color::reset);
  if ( failed != 0 ) {
    duck::tint(mc::color::red);
    mc::console(failed, " of ", cfs.size(), " test(s) FAILED");
    duck::tint(mc::color::reset);
  }
  return failed > 255 ? 255 : failed;
}
