//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bsd/sys/ioctl.hpp"

#include "../../types.hpp"

namespace micron
{
namespace posix
{
using tcflag_t = unsigned int;
using cc_t = unsigned char;
using speed_t = unsigned int;

struct termios_t {
  tcflag_t c_iflag; /* input mode flags */
  tcflag_t c_oflag; /* output mode flags */
  tcflag_t c_cflag; /* control mode flags */
  tcflag_t c_lflag; /* local mode flags */
  cc_t c_cc[20];
  speed_t c_ispeed; /* input speed */
  speed_t c_ospeed; /* output speed */
};

constexpr static const u64 TCSANOW = 0;
constexpr static const u64 TCSADRAIN = 1;
constexpr static const u64 TCSAFLUSH = 2;

static_assert(sizeof(termios_t) == 44);

inline constexpr u32 VEOF = 0;
inline constexpr u32 VEOL = 1;
inline constexpr u32 VEOL2 = 2;
inline constexpr u32 VERASE = 3;
inline constexpr u32 VWERASE = 4;
inline constexpr u32 VKILL = 5;
inline constexpr u32 VREPRINT = 6;
inline constexpr u32 VERASE2 = 7;
inline constexpr u32 VINTR = 8;
inline constexpr u32 VQUIT = 9;
inline constexpr u32 VSUSP = 10;
inline constexpr u32 VDSUSP = 11;
inline constexpr u32 VSTART = 12;
inline constexpr u32 VSTOP = 13;
inline constexpr u32 VLNEXT = 14;
inline constexpr u32 VDISCARD = 15;
inline constexpr u32 VMIN = 16;
inline constexpr u32 VTIME = 17;
inline constexpr u32 VSTATUS = 18;
inline constexpr u32 NCCS = 20;
inline constexpr u32 IGNBRK = 0x00000001;
inline constexpr u32 BRKINT = 0x00000002;
inline constexpr u32 IGNPAR = 0x00000004;
inline constexpr u32 PARMRK = 0x00000008;
inline constexpr u32 INPCK = 0x00000010;
inline constexpr u32 ISTRIP = 0x00000020;
inline constexpr u32 INLCR = 0x00000040;
inline constexpr u32 IGNCR = 0x00000080;
inline constexpr u32 ICRNL = 0x00000100;
inline constexpr u32 IXON = 0x00000200;
inline constexpr u32 IXOFF = 0x00000400;
inline constexpr u32 IXANY = 0x00000800;
inline constexpr u32 IMAXBEL = 0x00002000;
inline constexpr u32 IUTF8 = 0x00004000;
inline constexpr u32 OPOST = 0x00000001;
inline constexpr u32 ONLCR = 0x00000002;
inline constexpr u32 TABDLY = 0x00000004;
inline constexpr u32 TAB0 = 0x00000000;
inline constexpr u32 TAB3 = 0x00000004;
inline constexpr u32 ONOEOT = 0x00000008;
inline constexpr u32 OCRNL = 0x00000010;
inline constexpr u32 ONOCR = 0x00000020;
inline constexpr u32 ONLRET = 0x00000040;
inline constexpr u32 CIGNORE = 0x00000001;
inline constexpr u32 CSIZE = 0x00000300;
inline constexpr u32 CS5 = 0x00000000;
inline constexpr u32 CS6 = 0x00000100;
inline constexpr u32 CS7 = 0x00000200;
inline constexpr u32 CS8 = 0x00000300;
inline constexpr u32 CSTOPB = 0x00000400;
inline constexpr u32 CREAD = 0x00000800;
inline constexpr u32 PARENB = 0x00001000;
inline constexpr u32 PARODD = 0x00002000;
inline constexpr u32 HUPCL = 0x00004000;
inline constexpr u32 CLOCAL = 0x00008000;
inline constexpr u32 CCTS_OFLOW = 0x00010000;
inline constexpr u32 CRTS_IFLOW = 0x00020000;
inline constexpr u32 CDTR_IFLOW = 0x00040000;
inline constexpr u32 CDSR_OFLOW = 0x00080000;
inline constexpr u32 CCAR_OFLOW = 0x00100000;
inline constexpr u32 CNO_RTSDTR = 0x00200000;
inline constexpr u32 ECHOKE = 0x00000001;
inline constexpr u32 ECHOE = 0x00000002;
inline constexpr u32 ECHOK = 0x00000004;
inline constexpr u32 ECHO = 0x00000008;
inline constexpr u32 ECHONL = 0x00000010;
inline constexpr u32 ECHOPRT = 0x00000020;
inline constexpr u32 ECHOCTL = 0x00000040;
inline constexpr u32 ISIG = 0x00000080;
inline constexpr u32 ICANON = 0x00000100;
inline constexpr u32 ALTWERASE = 0x00000200;
inline constexpr u32 IEXTEN = 0x00000400;
inline constexpr u32 EXTPROC = 0x00000800;
inline constexpr u32 TOSTOP = 0x00400000;
inline constexpr u32 FLUSHO = 0x00800000;
inline constexpr u32 NOKERNINFO = 0x02000000;
inline constexpr u32 PENDIN = 0x20000000;
inline constexpr u32 NOFLSH = 0x80000000;
inline constexpr u32 B0 = 0;
inline constexpr u32 B50 = 50;
inline constexpr u32 B75 = 75;
inline constexpr u32 B110 = 110;
inline constexpr u32 B134 = 134;
inline constexpr u32 B150 = 150;
inline constexpr u32 B200 = 200;
inline constexpr u32 B300 = 300;
inline constexpr u32 B600 = 600;
inline constexpr u32 B1200 = 1200;
inline constexpr u32 B1800 = 1800;
inline constexpr u32 B2400 = 2400;
inline constexpr u32 B4800 = 4800;
inline constexpr u32 B9600 = 9600;
inline constexpr u32 B19200 = 19200;
inline constexpr u32 B38400 = 38400;
inline constexpr u32 B7200 = 7200;
inline constexpr u32 B14400 = 14400;
inline constexpr u32 B28800 = 28800;
inline constexpr u32 B57600 = 57600;
inline constexpr u32 B76800 = 76800;
inline constexpr u32 B115200 = 115200;
inline constexpr u32 B230400 = 230400;
inline constexpr u32 B460800 = 460800;
inline constexpr u32 B500000 = 500000;
inline constexpr u32 B921600 = 921600;
inline constexpr u32 EXTA = 19200;
inline constexpr u32 EXTB = 38400;

static_assert(__builtin_offsetof(termios_t, c_cc) == 16);
static_assert(__builtin_offsetof(termios_t, c_ispeed) == 36 && __builtin_offsetof(termios_t, c_ospeed) == 40);
static_assert(io_get_size(tiocgeta) == sizeof(termios_t) && io_get_size(tiocseta) == sizeof(termios_t));

template<int Fd = 1>
int
terminal_setattr(const termios_t &buf)
{
  return posix::ioctl(Fd, tiocseta, &buf);
}

template<int Fd = 1>
int
terminal_getattr(termios_t &buf)
{
  termios_t tmp{};
  if ( i32 r = posix::ioctl(Fd, tiocgeta, &tmp); r < 0 ) return r;
  buf = tmp;
  return 0;
}
};      // namespace posix

};      // namespace micron
