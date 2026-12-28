#pragma once

#include <micron/linux/process/exec.hpp>

#include <micron/chrono.hpp>

#include <micron/io/console.hpp>

#include <micron/linux/std.hpp>
#include <micron/std.hpp>

#include "../recipe.hh"

#include "verify.hh"

inline string_type
build_command(const recipes::gnu::config_t &conf)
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
  auto command = recipes::gnu::batch(conf);
  mc::console("with command: ", command);
  duck::tint(mc::color::reset);
  return command;
}

template<bool Wait = mc::exec_wait>
  requires(recipes::__using_gnu)
mc::status_t
build(const recipes::gnu::config_t &conf)
{
  auto start = mc::now();
  auto command = build_command(conf);
  auto status = recipes::gnu::execute_batch<Wait>(conf, command);
  if constexpr ( Wait == mc::exec_continue ) return status;
  auto end = mc::now();
  if ( const int rc = recipes::gnu::verdict_of(status); rc != 0 ) {
    duck::tint(mc::color::red);
    mc::console("[ FAILED ", conf.target, " exit: ", rc, " ]");
  }
  duck::tint(mc::color::yellow);
  if ( end - start > 1000 )
    mc::console("Compilation took: ", (end - start) / 1000, " seconds");
  else
    mc::console("Compilation took: ", (end - start), " milliseconds");
  duck::tint(mc::color::reset);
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
  duck::tint(mc::color::blue);
  mc::consoled("Building in debug mode ");
  duck::tint(mc::color::green);
  mc::consoled(conf.target);
  duck::tint(mc::color::blue);
  mc::consoled(" into ");
  duck::tint(mc::color::green);
  mc::console(conf.target_out);
  duck::tint(mc::color::yellow);
  auto start = mc::now();

  mc::status_t status;
  {
    auto command = recipes::gnu::batch(conf);
    mc::console("with command: ", command);
    duck::tint(mc::color::reset);
    status = recipes::gnu::execute_batch<mc::exec_wait>(conf, command);
  };
  auto end = mc::now();
  if ( int rc = recipes::gnu::verdict_of(status); rc != 0 ) {
    duck::tint(mc::color::red);
    mc::console("[ FAILED ", conf.target, " exit: ", rc, " ]");
  }
  duck::tint(mc::color::yellow);
  if ( end - start > 1000 )
    mc::console("Compilation took: ", (end - start) / 1000, " seconds");
  else
    mc::console("Compilation took: ", (end - start), " milliseconds");
  duck::tint(mc::color::reset);
  return recipes::gnu::verdict_of(status);
}
