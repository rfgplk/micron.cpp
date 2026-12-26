//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bits.hpp"

#include "../../linux/sys/event_codes.hpp"
#include "../../linux/sys/input.hpp"
#include "../../linux/sys/ioctl.hpp"
#include "../../types.hpp"
#include "../os/iosys.hpp"

#include "../../errno.hpp"

namespace micron
{
namespace uxin
{
static_assert(sizeof(posix::uinput_setup_t) == 92 && posix::ui_dev_setup() == 0x405c5503);

inline io::fd_t
make_uinput(void)
{
  io::fd_t handle(posix::open("/dev/uinput", posix::o_nonblock | posix::o_wronly | posix::o_cloexec));
  if ( handle.has_error() ) set_errno(-handle.fd);
  return handle;
}

template<typename... Args>
  requires((micron::is_integral_v<Args> && ...))
void
set_events(const io::fd_t &handle, Args... args)
{
  if ( handle.invalid() ) return set_errno(error::bad_file_number);
  int r = 0;
  if ( (((r = posix::ioctl(handle.fd, posix::ui_set_evbit(), args)) < 0) || ...) ) set_errno(-r);
}

template<typename... Args>
  requires((micron::is_integral_v<Args> && ...))
void
set_keys(const io::fd_t &handle, Args... args)
{
  if ( handle.invalid() ) return set_errno(error::bad_file_number);
  int r = 0;
  if ( (((r = posix::ioctl(handle.fd, posix::ui_set_keybit(), args)) < 0) || ...) ) set_errno(-r);
}

inline void
start_device(const io::fd_t &handle, const posix::uinput_setup_t &usetup)
{
  if ( handle.invalid() ) return set_errno(error::bad_file_number);
  int r = posix::ioctl(handle.fd, posix::ui_dev_setup(), &usetup);
  if ( r == 0 ) r = posix::ioctl(handle.fd, posix::ui_dev_create());
  if ( r < 0 ) set_errno(-r);
}

inline void
start_device(const io::fd_t &handle, const char *name, u16 vendor, u16 product, u16 version)
{
  if ( !name ) {
    set_errno(error::invalid_arg);
    return;
  }
  posix::uinput_setup_t usetup{ .id = { .bustype = posix::bus_usb, .vendor = vendor, .product = product, .version = version },
                                .name = {},
                                .ff_effects_max = 0 };
  for ( usize i = 0; i + 1 < sizeof(usetup.name) && name[i]; ++i ) usetup.name[i] = static_cast<u8>(name[i]);
  start_device(handle, usetup);
}

};      // namespace uxin
};      // namespace micron
