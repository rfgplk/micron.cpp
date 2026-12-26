//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bsd/io/sys.hpp"
#include "../../bsd/process/environ.hpp"
#include "../../memory/cstring.hpp"
#include "../../memory/mman.hpp"
#include "../../memory/mmap_bits.hpp"
#include "../../types.hpp"

namespace micron
{
namespace gfx
{
namespace platform
{

enum class backend_tag_t : u8 {
  none = 0,
  x11 = 1,
  wayland = 2,
};

namespace __env
{

inline bool
__nonempty(const char *s) noexcept
{
  return s && s[0] != 0;
}

};      // namespace __env

inline const char *
env(const char *key) noexcept
{
  return micron::env_get(key);
}

inline backend_tag_t
select_backend() noexcept
{
  const char *session = env("XDG_SESSION_TYPE");
  const char *wl = env("WAYLAND_DISPLAY");
  const char *xdpy = env("DISPLAY");

  if ( session && micron::strcmp(session, "wayland") == 0 && __env::__nonempty(wl) ) return backend_tag_t::wayland;
  if ( session && micron::strcmp(session, "x11") == 0 && __env::__nonempty(xdpy) ) return backend_tag_t::x11;

  if ( __env::__nonempty(wl) ) return backend_tag_t::wayland;
  if ( __env::__nonempty(xdpy) ) return backend_tag_t::x11;
  return backend_tag_t::none;
}

inline const char *
backend_name(backend_tag_t t) noexcept
{
  switch ( t ) {
  case backend_tag_t::x11:
    return "x11";
  case backend_tag_t::wayland:
    return "wayland";
  case backend_tag_t::none:
  default:
    return "none";
  }
}

};      // namespace platform
};      // namespace gfx
};      // namespace micron
