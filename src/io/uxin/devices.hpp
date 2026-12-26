//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../io/os/iosys.hpp"
#include "../../bsd/sys/event_codes.hpp"
#include "../../bsd/sys/ioctl.hpp"

#include "../bits.hpp"

#include "../../string/format.hpp"
#include "../../string/unistring.hpp"
#include "../../vector/fvector.hpp"
#include "../../vector/vector.hpp"
#include "../filesystem.hpp"
#include "../fsys.hpp"

namespace micron
{
namespace uxin
{

inline bool
__has_key_code(const u64 (&keys)[16], i32 code)
{
  return code >= 0 && code < 1024 && (keys[code / 64] & (1ULL << (code % 64)));
}

inline bool
__has_alnum_keys(const u64 (&keys)[16])
{
  constexpr byte alnum[] = {
    key_1, key_2, key_3, key_4, key_5, key_6, key_7, key_8, key_9, key_0, key_q, key_w, key_e, key_r, key_T, key_y, key_u, key_i,
    key_o, key_p, key_a, key_s, key_d, key_f, key_g, key_h, key_j, key_k, key_l, key_z, key_x, key_c, key_v, key_b, key_n, key_m,
  };
  constexpr usize n_alnum = sizeof(alnum) / sizeof(alnum[0]);

  usize count = 0;
  for ( usize i = 0; i < n_alnum; ++i )
    if ( __has_key_code(keys, alnum[i]) ) ++count;
  return count >= 30;
}

enum class type_t : char { unknown, keyboard, mouse, touchpad, touchscreen, joystick, tablet, pointing_stick };

struct device_t {
  ustr8 i_path;
  ustr8 path;
  ustr8 name;
  ustr8 phys;
  type_t type = type_t::unknown;
  io::fd_t bound_fd{ -1 };

  device_t() = default;

  device_t(ustr8 ip, ustr8 p, ustr8 n, ustr8 ph, type_t t, io::fd_t fd)
      : i_path(micron::move(ip)), path(micron::move(p)), name(micron::move(n)), phys(micron::move(ph)), type(t), bound_fd(fd)
  {
  }

  ~device_t()
  {
    if ( bound_fd.open() ) posix::close(bound_fd.fd);
  }

  device_t(const device_t &) = delete;
  device_t &operator=(const device_t &) = delete;

  device_t(device_t &&o) noexcept
      : i_path(micron::move(o.i_path)), path(micron::move(o.path)), name(micron::move(o.name)), phys(micron::move(o.phys)), type(o.type),
        bound_fd(o.bound_fd)
  {
    o.bound_fd = io::fd_t{ -1 };
  }

  device_t &
  operator=(device_t &&o) noexcept
  {
    if ( this == &o ) return *this;
    if ( bound_fd.open() ) posix::close(bound_fd.fd);
    i_path = micron::move(o.i_path);
    path = micron::move(o.path);
    name = micron::move(o.name);
    phys = micron::move(o.phys);
    type = o.type;
    bound_fd = o.bound_fd;
    o.bound_fd = io::fd_t{ -1 };
    return *this;
  }
};

inline bool
is_loaded(const device_t &dev)
{
  return !(dev.i_path.empty() or dev.path.empty());
}

inline bool
is_bound(const device_t &dev)
{
  return dev.bound_fd.open();
}

inline vector<device_t>
get_devices()
{
  micron::vector<device_t> vc;
  micron::fvector<io::path_t> ps;
  if ( io::path("/dev/input").try_all(ps) < 0 ) return vc;
  for ( auto &n : ps ) {
    if ( n.size() <= 5 || n[0] != 'e' || n[1] != 'v' || n[2] != 'e' || n[3] != 'n' || n[4] != 't' ) continue;
    usize digit = 5;
    while ( digit < n.size() && n[digit] >= '0' && n[digit] <= '9' ) ++digit;
    if ( digit != n.size() ) continue;
    micron::ustr8 path = "/dev/input/" + n;
    const i32 fd = posix::open(path.c_str(), posix::o_rdonly | posix::o_nonblock | posix::o_cloexec);
    if ( fd < 0 ) continue;
    u64 ev = 0, prop = 0, keybuf[16]{};
    char name[256]{}, phys[256]{};
    if ( posix::ioctl(fd, posix::io_read_command<u64>('E', 0x20), &ev) < 0
         || posix::ioctl(fd, posix::io_read_command<u64>('E', 0x09), &prop) < 0
         || ((ev & (1ULL << ev_key)) && posix::ioctl(fd, posix::io_read_command<decltype(keybuf)>('E', 0x20 + ev_key), keybuf) < 0) ) {
      posix::close(fd);
      continue;
    }
    posix::ioctl(fd, posix::io_read_command<decltype(name)>('E', 0x06), name);
    posix::ioctl(fd, posix::io_read_command<decltype(phys)>('E', 0x07), phys);
    name[255] = phys[255] = 0;
    posix::close(fd);

    // capability bits (EV_*)
    const bool has_key = ev & (i64(1) << ev_key);
    const bool has_rel = ev & (i64(1) << ev_rel);
    const bool has_rep = ev & (i64(1) << ev_rep);
    const bool has_abs = ev & (i64(1) << ev_abs);
    // input properties (INPUT_PROP_*)
    const bool p_direct = prop & (i64(1) << input_prop_direct);
    const bool p_stick = prop & (i64(1) << input_prop_pointing_stick);
    // tool / button signatures (BTN_*)
    const bool k_pen = __has_key_code(keybuf, btn_tool_pen);
    const bool k_stylus = __has_key_code(keybuf, btn_stylus);
    const bool k_finger = __has_key_code(keybuf, btn_tool_finger);
    const bool k_joy = __has_key_code(keybuf, btn_joystick);
    const bool k_pad = __has_key_code(keybuf, btn_gamepad);

    // classify by capability
    // WARNING: full keyboard and a relative pointer (REL axes + buttons) must be decided
    // before the abs branch, certain gaming mice & combo receivers expose an EV_ABS axis
    type_t type = type_t::unknown;
    if ( has_key && has_rep && __has_alnum_keys(keybuf) ) {
      type = type_t::keyboard;
    } else if ( has_rel && has_key ) {
      type = p_stick ? type_t::pointing_stick : type_t::mouse;
    } else if ( has_abs ) {
      if ( k_pen || k_stylus )
        type = type_t::tablet;      // pen digitizer (BTN_TOOL_PEN/STYLUS)
      else if ( p_direct )
        type = type_t::touchscreen;      // coords map onto a screen (INPUT_PROP_DIRECT)
      else if ( k_finger )
        type = type_t::touchpad;      // indirect finger pad (BTN_TOOL_FINGER)
      else if ( k_joy || k_pad )
        type = type_t::joystick;      // stick / gamepad (BTN_TRIGGER/BTN_GAMEPAD)
    }
    if ( type == type_t::unknown ) continue;      // power / lid / audio / WMI / etc: correctly ignored

    vc.emplace_back(path, path, micron::ustr8(name), micron::ustr8(phys), type, io::fd_t{ -1 });
  }
  return vc;
}

// start reading from device
// Opening an input device requires read permission on its devfs node.
inline int
nonblock_bind_device(device_t &dev)
{
  if ( dev.i_path.empty() ) return -error::invalid_arg;
  int fd = static_cast<int>(posix::open(dev.i_path.c_str(), posix::o_nonblock | posix::o_cloexec | posix::o_rdonly));
  if ( fd < 0 ) return fd;
  if ( dev.bound_fd.open() ) posix::close(dev.bound_fd.fd);      // don't leak a prior binding
  dev.bound_fd = fd;
  return fd;
}

inline int
bind_device(device_t &dev)
{
  if ( dev.i_path.empty() ) return -error::invalid_arg;
  int fd = static_cast<int>(posix::open(dev.i_path.c_str(), posix::o_cloexec | posix::o_rdonly));
  if ( fd < 0 ) return fd;
  if ( dev.bound_fd.open() ) posix::close(dev.bound_fd.fd);      // don't leak a prior binding
  dev.bound_fd = fd;

  return fd;
}

inline void
unbind_device(device_t &dev)
{
  // iff the fd is actually open
  if ( dev.bound_fd.open() ) posix::close(dev.bound_fd.fd);
  dev.bound_fd = -1;
}
};      // namespace uxin
};      // namespace micron
