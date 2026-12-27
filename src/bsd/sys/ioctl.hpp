//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../syscall.hpp"
#include "../../type_traits.hpp"
#include "../../types.hpp"

namespace micron
{
namespace posix
{
template<typename T>
constexpr auto
__ioctl_arg(T v)
{
  if constexpr ( micron::is_pointer_v<T> )
    return v;
  else
    return static_cast<unsigned long>(v);
}

template<typename... Args>
int
ioctl(i32 fd, Args... ops)
{
  return static_cast<int>(micron::syscall(SYS_ioctl, fd, __ioctl_arg(ops)...));
}

constexpr static const u32 __ioc_nrbits = 8;
constexpr static const u32 __ioc_typebits = 8;
constexpr static const u32 __ioc_sizebits = 13;
constexpr static const u32 __ioc_dirbits = 3;

constexpr static const u64 __ioc_nrmask = ((1 << __ioc_nrbits) - 1);
constexpr static const u64 __ioc_typemask = ((1 << __ioc_typebits) - 1);
constexpr static const u64 __ioc_sizemask = ((1 << __ioc_sizebits) - 1);
constexpr static const u64 __ioc_dirmask = ((1 << __ioc_dirbits) - 1);

constexpr static const u32 __ioc_nrshift = 0;
constexpr static const u64 __ioc_typeshift = (__ioc_nrshift + __ioc_nrbits);
constexpr static const u64 __ioc_sizeshift = (__ioc_typeshift + __ioc_typebits);
constexpr static const u64 __ioc_dirshift = (__ioc_sizeshift + __ioc_sizebits);

constexpr static const u64 __ioc_none = 1;
constexpr static const u64 __ioc_write = 4;
constexpr static const u64 __ioc_read = 2;

template<typename T>
consteval usize
__sizeof_type()
{
  return sizeof(T);
}

// NOTE: shadowing
consteval u64
io_request(u64 __dir, u64 type, u64 nr, u64 size)
{
  return (((__dir) << __ioc_dirshift) | ((type) << __ioc_typeshift) | ((nr) << __ioc_nrshift) | (((size) & __ioc_sizemask) << __ioc_sizeshift));
}

consteval u64
io_default_command(u64 type, u64 nr)
{
  return io_request(__ioc_none, type, nr, 0);
}

template<typename T>
consteval u64
io_read_command(u64 type, u64 nr)
{
  return io_request(__ioc_read, type, nr, __sizeof_type<T>());
}

template<typename T>
consteval u64
io_write_command(u64 type, u64 nr)
{
  return io_request(__ioc_write, type, nr, __sizeof_type<T>());
}

template<typename T>
consteval u64
io_readwrite_command(u64 type, u64 nr)
{
  return io_request(__ioc_write | __ioc_read, type, nr, __sizeof_type<T>());
}

template<typename T>
consteval u64
io_read_bad_command(u64 type, u64 nr)
{
  return io_request(__ioc_read, type, nr, __sizeof_type<T>());
}

template<typename T>
consteval u64
io_write_bad_command(u64 type, u64 nr)
{
  return io_request(__ioc_write, type, nr, __sizeof_type<T>());
}

template<typename T>
consteval u64
io_readwrite_bad_command(u64 type, u64 nr)
{
  return io_request(__ioc_read | __ioc_write, type, nr, __sizeof_type<T>());
}

consteval u64
io_get_dir(u64 nr)
{
  return (((nr) >> __ioc_dirshift) & __ioc_dirmask);
}

consteval u64
io_get_type(u64 nr)
{
  return (((nr) >> __ioc_typeshift) & __ioc_typemask);
}

consteval u64
io_get_nr(u64 nr)
{
  return (((nr) >> __ioc_nrshift) & __ioc_nrmask);
}

consteval u64
io_get_size(u64 nr)
{
  return (((nr) >> __ioc_sizeshift) & __ioc_sizemask);
}

constexpr static const u64 ioc_in = (__ioc_write << __ioc_dirshift);
constexpr static const u64 ioc_out = (__ioc_read << __ioc_dirshift);
constexpr static const u64 ioc_inout = ((__ioc_write | __ioc_read) << __ioc_dirshift);
constexpr static const u64 iocsize_mask = (__ioc_sizemask << __ioc_sizeshift);
constexpr static const u64 iocsize_shift = (__ioc_sizeshift);

struct shm_largepage_conf {
  int psind, alloc_policy, pad[10];
};
inline constexpr u64 fiosshmlpgcnf = io_write_command<shm_largepage_conf>('f', 100);
inline constexpr u64 fiogshmlpgcnf = io_read_command<shm_largepage_conf>('f', 101);

inline constexpr u64 tiocexcl = io_request(__ioc_none, 't', 13, 0);
inline constexpr u64 tiocnxcl = io_request(__ioc_none, 't', 14, 0);
inline constexpr u64 tiocgptn = io_request(__ioc_read, 't', 15, 4);
inline constexpr u64 tiocflush = io_request(__ioc_write, 't', 16, 4);
inline constexpr u64 tiocgeta = io_request(__ioc_read, 't', 19, 44);
inline constexpr u64 tiocseta = io_request(__ioc_write, 't', 20, 44);
inline constexpr u64 tiocsetaw = io_request(__ioc_write, 't', 21, 44);
inline constexpr u64 tiocsetaf = io_request(__ioc_write, 't', 22, 44);
inline constexpr u64 tiocgetd = io_request(__ioc_read, 't', 26, 4);
inline constexpr u64 tiocsetd = io_request(__ioc_write, 't', 27, 4);
inline constexpr u64 tiocptmaster = io_request(__ioc_none, 't', 28, 0);
inline constexpr u64 tiocgdrainwait = io_request(__ioc_read, 't', 86, 4);
inline constexpr u64 tiocsdrainwait = io_request(__ioc_write, 't', 87, 4);
inline constexpr u64 tioctimestamp = io_request(__ioc_read, 't', 89, 2 * sizeof(long));
inline constexpr u64 tiocdrain = io_request(__ioc_none, 't', 94, 0);
inline constexpr u64 tiocext = io_request(__ioc_write, 't', 96, 4);
inline constexpr u64 tiocsctty = io_request(__ioc_none, 't', 97, 0);
inline constexpr u64 tioccons = io_request(__ioc_write, 't', 98, 4);
inline constexpr u64 tiocgsid = io_request(__ioc_read, 't', 99, 4);
inline constexpr u64 tiocstat = io_request(__ioc_none, 't', 101, 0);
inline constexpr u64 tiocucntl = io_request(__ioc_write, 't', 102, 4);
inline constexpr u64 tiocswinsz = io_request(__ioc_write, 't', 103, 8);
inline constexpr u64 tiocgwinsz = io_request(__ioc_read, 't', 104, 8);
inline constexpr u64 tiocmget = io_request(__ioc_read, 't', 106, 4);
inline constexpr u64 tiocmbic = io_request(__ioc_write, 't', 107, 4);
inline constexpr u64 tiocmbis = io_request(__ioc_write, 't', 108, 4);
inline constexpr u64 tiocmset = io_request(__ioc_write, 't', 109, 4);
inline constexpr u64 tiocstart = io_request(__ioc_none, 't', 110, 0);
inline constexpr u64 tiocstop = io_request(__ioc_none, 't', 111, 0);
inline constexpr u64 tiocpkt = io_request(__ioc_write, 't', 112, 4);
inline constexpr u64 tiocnotty = io_request(__ioc_none, 't', 113, 0);
inline constexpr u64 tiocsti = io_request(__ioc_write, 't', 114, 1);
inline constexpr u64 tiocoutq = io_request(__ioc_read, 't', 115, 4);
inline constexpr u64 tiocspgrp = io_request(__ioc_write, 't', 118, 4);
inline constexpr u64 tiocgpgrp = io_request(__ioc_read, 't', 119, 4);
inline constexpr u64 tioccdtr = io_request(__ioc_none, 't', 120, 0);
inline constexpr u64 tiocsdtr = io_request(__ioc_none, 't', 121, 0);
inline constexpr u64 tioccbrk = io_request(__ioc_none, 't', 122, 0);
inline constexpr u64 tiocsbrk = io_request(__ioc_none, 't', 123, 0);
inline constexpr u64 fioclex = io_request(__ioc_none, 'f', 1, 0);
inline constexpr u64 fionclex = io_request(__ioc_none, 'f', 2, 0);
inline constexpr u64 fionread = io_request(__ioc_read, 'f', 127, 4);
inline constexpr u64 fionbio = io_request(__ioc_write, 'f', 126, 4);
inline constexpr u64 fioasync = io_request(__ioc_write, 'f', 125, 4);
inline constexpr u64 fiosetown = io_request(__ioc_write, 'f', 124, 4);
inline constexpr u64 fiogetown = io_request(__ioc_read, 'f', 123, 4);
inline constexpr u64 fiodtype = io_request(__ioc_read, 'f', 122, 4);
inline constexpr u64 fiogetlba = io_request(__ioc_read, 'f', 121, 4);
inline constexpr u64 fionwrite = io_request(__ioc_read, 'f', 119, 4);
inline constexpr u64 fionspace = io_request(__ioc_read, 'f', 118, 4);
inline constexpr u64 fioseekdata = io_request(__ioc_write | __ioc_read, 'f', 97, 8);
inline constexpr u64 fioseekhole = io_request(__ioc_write | __ioc_read, 'f', 98, 8);

inline constexpr u64 tcgets = tiocgeta, tcsets = tiocseta, tcsetsw = tiocsetaw, tcsetsf = tiocsetaf;
static_assert(tcgets == 0x402c7413 && tiocgwinsz == 0x40087468);

inline bool
isatty(i32 fd) noexcept
{
  alignas(8) unsigned char __t[64];
  return micron::posix::ioctl(fd, tcgets, &__t[0]) >= 0;
}
};      // namespace posix
}      // namespace micron
