#pragma once

#include <micron/linux/process/exec.hpp>

#include <micron/chrono.hpp>

#include <micron/io/console.hpp>

#include <micron/linux/std.hpp>
#include <micron/std.hpp>

#include "../recipes/gnu/config.hh"

#include "../recipes/gnu/batch.hh"
#include "../recipes/gnu/qemu.hh"

template <typename T = void>
__attribute__((noreturn)) void
build_and_run(const recipes::gnu::config_t &conf)
  requires(recipes::__using_gnu)
{
  duck::tint(mc::color::blue);
  mc::consoled("Building ");
  duck::tint(mc::color::green);
  mc::consoled(conf.target);
  duck::tint(mc::color::blue);
  mc::consoled(" into ");
  duck::tint(mc::color::green);
  mc::console(conf.target_out);
  duck::tint(mc::color::yellow);
  auto start = mc::now();
  int r = 0;
  {
    auto command = recipes::gnu::batch(conf);
    mc::console("with command: ", command);
    duck::tint(mc::color::reset);
    r = recipes::gnu::verdict_of(recipes::gnu::execute_batch<mc::exec_wait>(conf, command));
  };
  auto end = mc::now();
  duck::tint(mc::color::yellow);
  if ( end - start > 1000 )
    mc::console("Compilation took: ", (end - start) / 1000, " seconds");
  else
    mc::console("Compilation took: ", (end - start), " milliseconds");

  // don't run bin if compilation failed, avoids invoking prior compiled version if it exists

  if ( r != 0 ) {
    mc::console("Compilation failed with error code: ", r);
    duck::tint(mc::color::reset);
    mc::proc_exit(r);
  }
  duck::tint(mc::color::reset);
  mc::console("Running: ", conf.target_out);
  if ( conf.arch == recipes::gnu::__arch::wasm32 ) {
    if ( !recipes::gnu::target_runnable(conf) ) duck::error("missing WASM runner: ", recipes::gnu::__missing_for(conf));
    const auto result = recipes::gnu::run_target_timed(conf);
    mc::proc_exit(recipes::gnu::verdict_of(result.status));
  }
  mc::rexecute(conf.target_out);
}
