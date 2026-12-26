#pragma once

#include "../../errno.hpp"
#include "../../kernel.hpp"
#include "../../syscall.hpp"
#include "../../types.hpp"
#include "signal.hpp"

namespace micron
{

namespace posix
{

using nfds_t = unsigned long int;

constexpr i32 poll_in = 0x001;
constexpr i32 poll_pri = 0x002;
constexpr i32 poll_out = 0x004;
constexpr i32 poll_error = 0x008;
constexpr i32 poll_hangup = 0x010;
constexpr i32 poll_invalid = 0x020;
constexpr i32 poll_read_normal = 0x040;
constexpr i32 poll_read_prio = 0x080;
constexpr i32 poll_write_normal = 4;
constexpr i32 poll_write_prio = 0x100;
constexpr i32 poll_msg = 0x400;
constexpr i32 poll_remove = 0x1000;
constexpr i32 poll_read_hangup = 0x4000;

struct pollfd {
  i32 fd;
  i16 events;
  i16 revents;
};

inline int
__poll_array(pollfd *pfd, nfds_t nfds, int timeout)
{
  if ( nfds > static_cast<u32>(-1) ) return -EINVAL;
  return static_cast<int>(micron::syscall(SYS_poll, pfd, nfds, timeout));
}

inline int
poll(pollfd &pfd, nfds_t nfds, int timeout)
{
  return __poll_array(&pfd, nfds, timeout);
}

inline int
ppoll(pollfd &pfd, nfds_t nfds, int timeout, sigset_t &ss)
{
  if ( nfds > static_cast<u32>(-1) ) return -EINVAL;
  constexpr auto __nr_ppoll = SYS_ppoll;
  if ( timeout < 0 ) return static_cast<int>(micron::syscall(__nr_ppoll, &pfd, nfds, nullptr, &ss));
  timespec_t __ts{};
  __ts.tv_sec = timeout / 1000;
  __ts.tv_nsec = static_cast<decltype(__ts.tv_nsec)>(timeout % 1000) * 1000000;
  return static_cast<int>(micron::syscall(__nr_ppoll, &pfd, nfds, &__ts, &ss));
}

struct kevent_t {
  uintptr_t ident;
  i16 filter;
  u16 flags;
  u32 fflags;
  i64 data;
  void *udata;
  u64 ext[4];
};
static_assert(sizeof(kevent_t) == 64);

inline constexpr i16 evfilt_read = -1;
inline constexpr i16 evfilt_write = -2;
inline constexpr i16 evfilt_aio = -3;
inline constexpr i16 evfilt_vnode = -4;
inline constexpr i16 evfilt_proc = -5;
inline constexpr i16 evfilt_signal = -6;
inline constexpr i16 evfilt_timer = -7;
inline constexpr i16 evfilt_procdesc = -8;
inline constexpr i16 evfilt_fs = -9;
inline constexpr i16 evfilt_lio = -10;
inline constexpr i16 evfilt_user = -11;
inline constexpr i16 evfilt_sendfile = -12;
inline constexpr i16 evfilt_empty = -13;
inline constexpr i16 evfilt_jail = -14;
inline constexpr i16 evfilt_jaildesc = -15;
inline constexpr u32 ev_add = 0x0001;
inline constexpr u32 ev_delete = 0x0002;
inline constexpr u32 ev_enable = 0x0004;
inline constexpr u32 ev_disable = 0x0008;
inline constexpr u32 ev_forceoneshot = 0x0100;
inline constexpr u32 ev_keepudata = 0x0200;
inline constexpr u32 ev_oneshot = 0x0010;
inline constexpr u32 ev_clear = 0x0020;
inline constexpr u32 ev_receipt = 0x0040;
inline constexpr u32 ev_dispatch = 0x0080;
inline constexpr u32 ev_sysflags = 0xF000;
inline constexpr u32 ev_drop = 0x1000;
inline constexpr u32 ev_flag1 = 0x2000;
inline constexpr u32 ev_flag2 = 0x4000;
inline constexpr u32 ev_eof = 0x8000;
inline constexpr u32 ev_error = 0x4000;
inline constexpr u32 note_ffnop = 0x00000000;
inline constexpr u32 note_ffand = 0x40000000;
inline constexpr u32 note_ffor = 0x80000000;
inline constexpr u32 note_ffcopy = 0xc0000000;
inline constexpr u32 note_ffctrlmask = 0xc0000000;
inline constexpr u32 note_fflagsmask = 0x00ffffff;
inline constexpr u32 note_trigger = 0x01000000;
inline constexpr u32 note_lowat = 0x0001;
inline constexpr u32 note_file_poll = 0x0002;
inline constexpr u32 note_delete = 0x0001;
inline constexpr u32 note_write = 0x0002;
inline constexpr u32 note_extend = 0x0004;
inline constexpr u32 note_attrib = 0x0008;
inline constexpr u32 note_link = 0x0010;
inline constexpr u32 note_rename = 0x0020;
inline constexpr u32 note_revoke = 0x0040;
inline constexpr u32 note_open = 0x0080;
inline constexpr u32 note_close = 0x0100;
inline constexpr u32 note_close_write = 0x0200;
inline constexpr u32 note_read = 0x0400;
inline constexpr u32 note_exit = 0x80000000;
inline constexpr u32 note_fork = 0x40000000;
inline constexpr u32 note_exec = 0x20000000;
inline constexpr u32 note_pdsigchld = 0x10000000;
inline constexpr u32 note_signal = 0x08000000;
inline constexpr u32 note_reap = 0x04000000;
inline constexpr u32 note_pctrlmask = 0xfc000000;
inline constexpr u32 note_pdatamask = 0x000fffff;
inline constexpr u32 note_track = 0x00000001;
inline constexpr u32 note_trackerr = 0x00000002;
inline constexpr u32 note_child = 0x00000004;
inline constexpr u32 note_jail_child = 0x80000000;
inline constexpr u32 note_jail_set = 0x40000000;
inline constexpr u32 note_jail_attach = 0x20000000;
inline constexpr u32 note_jail_remove = 0x10000000;
inline constexpr u32 note_jail_multi = 0x08000000;
inline constexpr u32 note_jail_ctrlmask = 0xf0000000;
inline constexpr u32 note_seconds = 0x00000001;
inline constexpr u32 note_mseconds = 0x00000002;
inline constexpr u32 note_useconds = 0x00000004;
inline constexpr u32 note_nseconds = 0x00000008;
inline constexpr u32 note_abstime = 0x00000010;

inline int
kqueue() noexcept
{
  return static_cast<int>(micron::syscall(SYS_kqueue));
}

inline int
kevent(int fd, const kevent_t *changes, int count, kevent_t *events, int capacity, const timespec_t *timeout = nullptr) noexcept
{
  return static_cast<int>(micron::syscall(SYS_kevent, fd, changes, count, events, capacity, timeout));
}
}      // namespace posix
}      // namespace micron
