//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bits/__abc_mt.hpp"

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../except.hpp"
#include "../bsd/process/sched.hpp"
#include "../bsd/process/system.hpp"
#include "../bsd/sys/sched.hpp"
#include "../bsd/sys/system.hpp"
#include "../memory/actions.hpp"
#include "../syscall.hpp"

namespace micron
{

enum class schedulers : u32 {
  fifo = posix::sched_fifo,
  roundrobin = posix::sched_rr,
  normal = posix::sched_other,
  none = 0xFFFFFFFFu      // explicit out-of-range sentinel (was implicitly 4 == SCHED_ISO, a real policy)
};

inline schedulers
get_scheduler(void)
{
  auto r = posix::get_scheduler(0);
  if ( r < 0 ) exc<except::system_error>("micron::scheduling unable to get scheduler");
  return static_cast<schedulers>(r);
}

class scheduler_t
{
  schedulers sched;             // for convenience
  sched_attr properties{};      // zero-init: a swallowed/partial get must never surface indeterminate bytes

public:
  ~scheduler_t() = default;

  scheduler_t(pid_t pid)
  {
    if ( posix::get_attrs(pid, properties, 0) < 0 ) exc<except::system_error>("micron::scheduler_t unable to get scheduling attributes");
    sched = static_cast<schedulers>(properties.sched_policy);
  }

  scheduler_t(const scheduler_t &o) : sched(o.sched), properties(o.properties) { }

  scheduler_t(scheduler_t &&o) : sched(o.sched), properties(micron::move(o.properties))
  {
    o.sched = schedulers::none;
    o.properties = sched_attr{};
  }

  scheduler_t &
  operator=(const scheduler_t &o)
  {
    sched = o.sched;
    properties = o.properties;
    return *this;
  }

  scheduler_t &
  operator=(scheduler_t &&o)
  {
    if ( this == &o ) return *this;
    sched = o.sched;
    properties = micron::move(o.properties);
    o.sched = schedulers::none;
    o.properties = sched_attr{};
    return *this;
  }

  auto
  get_scheduler(void)
  {
    return sched;
  }

  auto
  get_priority(void) -> u64
  {
    if ( is_scheduled() )
      return (u64)properties.sched_nice;
    else if ( is_realtime() )
      return properties.sched_priority;
    return 0;
  }

  void
  set_scheduler(const schedulers s)
  {
    sched = s;      // keep the cached policy in sync so is_*()/get_priority() reflect it
    properties = {};
    properties.size = sizeof(struct sched_attr);
    properties.sched_policy = static_cast<u32>(s);
    properties.sched_flag = 0;
    if ( is_realtime(s) ) properties.sched_priority = 99;
  }

  void
  load_scheduler(const pid_t pid)
  {
    if ( sched == schedulers::none )
      exc<except::system_error>("micron::scheduler_t::load_scheduler(): no policy set (moved-from / uninitialized)");
    if ( posix::set_attrs(pid, properties, 0x00) < 0 ) exc<except::system_error>("micron::scheduling unable to set scheduler");
  }

  static bool
  is_realtime(const schedulers s)
  {
    if ( s == schedulers::fifo or s == schedulers::roundrobin ) return true;
    return false;
  }

  static bool
  is_scheduled(const schedulers s)
  {
    if ( s == schedulers::normal ) return true;
    return false;
  }


  bool
  is_realtime(void) const
  {
    if ( sched == schedulers::fifo or sched == schedulers::roundrobin ) return true;
    return false;
  }

  bool
  is_scheduled(void) const
  {
    if ( sched == schedulers::normal ) return true;
    return false;
  }

};

};      // namespace micron
