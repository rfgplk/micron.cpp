#pragma once

#include "linux/process/exec.hpp"

#include "chrono.hpp"

#include "io/console.hpp"

#include "linux/std.hpp"
#include "std.hpp"

#include "../recipe.hh"

#include "verify.hh"

template<bool Wait = mc::exec_wait>
  requires(recipes::__using_gnu)
mc::status_t
build(const recipes::gnu::config_t &conf)
{
  // if ( conf.check_compileability and !verify_compileability(0, conf.target) ) {
  //   mc::console("No changes to any source files; nothing to build!");
  //   mc::console("Hint: run duck with the -f flag to ignore modified checks (duck checks mtime)");
  //   return 1;
  // }
  mc::set_color(mc::color::blue);
  mc::consoled("Building ");
  mc::set_color(mc::color::green);
  mc::consoled(conf.target);
  mc::set_color(mc::color::blue);
  mc::consoled(" into ");
  mc::set_color(mc::color::green);
  mc::console(conf.target_out);
  mc::set_color(mc::color::yellow);
  auto start = mc::now();

  mc::status_t status;
  {
    auto command = recipes::gnu::batch(conf);
    mc::console("with command: ", command);
    mc::set_color(mc::color::reset);
    status = recipes::gnu::execute_batch<Wait>(conf, command);
  };
  if constexpr ( Wait == mc::exec_continue ) return status;
  auto end = mc::now();
  if ( int rc = recipes::gnu::verdict_of(status); rc != 0 ) {
    mc::set_color(mc::color::red);
    mc::console("[ FAILED ", conf.target, " exit: ", rc, " ]");
  }
  mc::set_color(mc::color::yellow);
  if ( end - start > 1000 )
    mc::console("Compilation took: ", (end - start) / 1000, " seconds");
  else
    mc::console("Compilation took: ", (end - start), " milliseconds");
  mc::set_color(mc::color::reset);
  return status;
}

inline void
recipe_debug(recipes::gnu::config_t &conf)
{
  conf.mode = recipes::gnu::__opt_modes::debug;
  conf.warnings = true;
  conf.opt_mode = gcc::opt_flags::flags::optimize_debug;
}

template<typename T = void>
int
build_debug(recipes::gnu::config_t &conf)
  requires(recipes::__using_gnu)
{
  recipe_debug(conf);
  mc::set_color(mc::color::blue);
  mc::consoled("Building in debug mode ");
  mc::set_color(mc::color::green);
  mc::consoled(conf.target);
  mc::set_color(mc::color::blue);
  mc::consoled(" into ");
  mc::set_color(mc::color::green);
  mc::console(conf.target_out);
  mc::set_color(mc::color::yellow);
  auto start = mc::now();

  mc::status_t status;
  {
    auto command = recipes::gnu::batch(conf);
    mc::console("with command: ", command);
    mc::set_color(mc::color::reset);
    status = recipes::gnu::execute_batch<mc::exec_wait>(conf, command);
  };
  auto end = mc::now();
  if ( int rc = recipes::gnu::verdict_of(status); rc != 0 ) {
    mc::set_color(mc::color::red);
    mc::console("[ FAILED ", conf.target, " exit: ", rc, " ]");
  }
  mc::set_color(mc::color::yellow);
  if ( end - start > 1000 )
    mc::console("Compilation took: ", (end - start) / 1000, " seconds");
  else
    mc::console("Compilation took: ", (end - start), " milliseconds");
  mc::set_color(mc::color::reset);
  return recipes::gnu::verdict_of(status);
}
