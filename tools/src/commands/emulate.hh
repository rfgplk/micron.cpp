#pragma once

#include <micron/linux/process/exec.hpp>

#include <micron/chrono.hpp>

#include <micron/io/console.hpp>

#include <micron/linux/std.hpp>
#include <micron/std.hpp>

#include "../recipes/gnu/config.hh"

#include "../recipes/gnu/batch.hh"
#include "../recipes/gnu/qemu.hh"

// build a single source then run it under user-mode qemu
template<typename T = void>
int
build_and_emulate(const recipes::gnu::config_t &conf)
  requires(recipes::__using_gnu)
{
  if ( !recipes::gnu::needs_emulation(conf) )
    duck::error("emulate needs a cross target: pass --arm, --arm64 or --riscv64 (a native binary should use `duck run`)");
  if ( !recipes::gnu::target_runnable(conf) ) {
    duck::tint(mc::color::red);
    mc::console("Cannot emulate: missing ", recipes::gnu::__missing_for(conf));
    duck::tint(mc::color::reset);
    mc::abort();
  }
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
    return r;
  }
  duck::tint(mc::color::reset);
  mc::console("Emulating: ", conf.target_out);
  auto status = recipes::gnu::run_target<mc::exec_wait>(conf);
  const int rc = recipes::gnu::verdict_of(status.status);
  mc::console("[ ", conf.target_out, " returned: ", rc, " ]");
  return rc;
}
