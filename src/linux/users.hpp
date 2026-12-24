//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../errno.hpp"
#include "../linux/sys/fcntl.hpp"
#include "../linux/sys/system.hpp"

namespace micron
{
inline bool
is_root(void)
{
  // NOTE: only a surface level check, root may not have a UID of 0
  return (posix::getuid() == 0 or posix::geteuid() == 0);
}

namespace posix
{

struct passwd_t {
  char pw_name[64];
  char pw_passwd[32];
  uid_t pw_uid;
  gid_t pw_gid;
  char pw_gecos[128];
  char pw_dir[128];
  char pw_shell[64];
};

struct group_t {
  char gr_name[64];
  char gr_passwd[32];
  gid_t gr_gid;
  char gr_members[256];
};

namespace __impl
{
inline void
__field_copy(char *dst, usize cap, const char *s, const char *e)
{
  if ( !cap ) return;
  usize n = (e > s) ? static_cast<usize>(e - s) : 0;
  if ( n >= cap ) n = cap - 1;
  for ( usize i = 0; i < n; ++i ) dst[i] = s[i];
  dst[n] = '\0';
}

inline i64
__parse_long(const char *s, const char *e)
{
  if ( s >= e || *s < '0' || *s > '9' ) return -1;
  u64 v = 0;
  for ( ; s < e; ++s ) {
    if ( *s < '0' || *s > '9' ) return -1;
    v = v * 10 + static_cast<u64>(*s - '0');
    if ( v > 0xFFFFFFFFULL ) return -1;      // beyond the 32-bit uid/gid range
  }
  return static_cast<i64>(v);
}

template<int MaxF>
inline int
__split_fields(const char *p, const char *e, const char *(&fs)[MaxF], const char *(&fe)[MaxF])
{
  int n = 0;
  while ( n < MaxF ) {
    fs[n] = p;
    while ( p < e && *p != ':' ) ++p;
    fe[n++] = p;
    if ( p == e ) return n;
    ++p;
  }
  return 0;      // too many fields
}

inline long
__slurp(const char *path, char *buf, usize cap)
{
  if ( !buf || !cap ) return -error::invalid_arg;
  i32 fd = static_cast<i32>(micron::syscall(SYS_openat, at_fdcwd, path, o_rdonly | o_cloexec, 0));
  if ( fd < 0 ) return fd;
  long total = 0;
  while ( static_cast<usize>(total) < cap - 1 ) {
    long r = micron::syscall(SYS_read, fd, buf + total, cap - 1 - static_cast<usize>(total));
    if ( r < 0 ) {
      if ( r == -static_cast<long>(error::interrupted) ) continue;      // retry EINTR (was treated as EOF)
      micron::syscall(SYS_close, fd);
      return r;
    }
    if ( r == 0 ) break;      // EOF
    total += r;
  }
  micron::syscall(SYS_close, fd);
  buf[total] = '\0';
  return total;
}

// These records are fixed-size. Skip a line that cannot be represented,
// and continue scanning even when the file is larger than a thread stack.
template<typename Match>
inline bool
__read_accounts(const char *path, Match match)
{
  const auto fd = static_cast<i32>(micron::syscall(SYS_openat, at_fdcwd, path, o_rdonly | o_cloexec, 0));
  if ( fd < 0 ) return false;
  char input[4096], line[1024];
  usize size = 0;
  bool skip = false, found = false;
  while ( !found ) {
    const auto count = micron::syscall(SYS_read, fd, input, sizeof(input));
    if ( count == -error::interrupted ) continue;
    if ( count <= 0 ) {
      if ( count == 0 && !skip && size ) found = match(line, line + size);
      break;
    }
    for ( usize i = 0; i < static_cast<usize>(count); ++i ) {
      if ( input[i] == '\n' ) {
        if ( !skip && size && match(line, line + size) ) {
          found = true;
          break;
        }
        size = 0;
        skip = false;
      } else if ( !input[i] || size == sizeof(line) ) {
        skip = true;
      } else if ( !skip ) {
        line[size++] = input[i];
      }
    }
  }
  micron::syscall(SYS_close, fd);
  return found;
}

inline bool
__key_matches_name(const char *fs, const char *fe, const char *name_key)
{
  if ( !name_key ) return false;
  usize kl = 0;
  while ( name_key[kl] ) ++kl;
  if ( static_cast<usize>(fe - fs) != kl ) return false;
  for ( usize i = 0; i < kl; ++i )
    if ( fs[i] != name_key[i] ) return false;
  return true;
}
};      // namespace __impl

inline bool
__lookup_passwd(bool by_uid, uid_t uid_key, const char *name_key, passwd_t &out)
{
  if ( !by_uid && (!name_key || !name_key[0]) ) return false;
  return __impl::__read_accounts("/etc/passwd", [&](const char *p, const char *end) {
    const char *fs[7], *fe[7];
    const int count = __impl::__split_fields<7>(p, end, fs, fe);
    if ( count < 7 || fs[0] == fe[0] ) return false;
    const i64 uid = __impl::__parse_long(fs[2], fe[2]);
    if ( uid < 0 ) return false;
    const i64 gid = __impl::__parse_long(fs[3], fe[3]);
    if ( gid < 0 ) return false;
    if ( by_uid ? static_cast<uid_t>(uid) != uid_key : !__impl::__key_matches_name(fs[0], fe[0], name_key) ) return false;
    if ( static_cast<usize>(fe[0] - fs[0]) >= sizeof(out.pw_name) ) return false;
    if ( static_cast<usize>(fe[1] - fs[1]) >= sizeof(out.pw_passwd) ) return false;
    if ( static_cast<usize>(fe[4] - fs[4]) >= sizeof(out.pw_gecos) ) return false;
    if ( static_cast<usize>(fe[5] - fs[5]) >= sizeof(out.pw_dir) ) return false;
    if ( static_cast<usize>(fe[6] - fs[6]) >= sizeof(out.pw_shell) ) return false;
    __impl::__field_copy(out.pw_name, sizeof(out.pw_name), fs[0], fe[0]);
    __impl::__field_copy(out.pw_passwd, sizeof(out.pw_passwd), fs[1], fe[1]);
    out.pw_uid = static_cast<uid_t>(uid);
    out.pw_gid = static_cast<gid_t>(gid);
    __impl::__field_copy(out.pw_gecos, sizeof(out.pw_gecos), fs[4], fe[4]);
    __impl::__field_copy(out.pw_dir, sizeof(out.pw_dir), fs[5], fe[5]);
    __impl::__field_copy(out.pw_shell, sizeof(out.pw_shell), fs[6], fe[6]);
    return true;
  });
}

inline bool
getpwuid(uid_t uid, passwd_t &out)
{
  return __lookup_passwd(true, uid, nullptr, out);
}

inline bool
getpwnam(const char *name, passwd_t &out)
{
  return __lookup_passwd(false, 0, name, out);
}

inline bool
__lookup_group(bool by_gid, gid_t gid_key, const char *name_key, group_t &out)
{
  if ( !by_gid && (!name_key || !name_key[0]) ) return false;
  return __impl::__read_accounts("/etc/group", [&](const char *p, const char *end) {
    const char *fs[4], *fe[4];
    const int count = __impl::__split_fields<4>(p, end, fs, fe);
    if ( count < 3 || fs[0] == fe[0] ) return false;
    if ( count == 3 ) fs[3] = fe[3] = end;
    const i64 gid = __impl::__parse_long(fs[2], fe[2]);
    if ( gid < 0 ) return false;
    if ( by_gid ? static_cast<gid_t>(gid) != gid_key : !__impl::__key_matches_name(fs[0], fe[0], name_key) ) return false;
    if ( static_cast<usize>(fe[0] - fs[0]) >= sizeof(out.gr_name) ) return false;
    if ( static_cast<usize>(fe[1] - fs[1]) >= sizeof(out.gr_passwd) ) return false;
    if ( static_cast<usize>(fe[3] - fs[3]) >= sizeof(out.gr_members) ) return false;
    __impl::__field_copy(out.gr_name, sizeof(out.gr_name), fs[0], fe[0]);
    __impl::__field_copy(out.gr_passwd, sizeof(out.gr_passwd), fs[1], fe[1]);
    out.gr_gid = static_cast<gid_t>(gid);
    __impl::__field_copy(out.gr_members, sizeof(out.gr_members), fs[3], fe[3]);
    return true;
  });
}

inline bool
getgrgid(gid_t gid, group_t &out)
{
  return __lookup_group(true, gid, nullptr, out);
}

inline bool
getgrnam(const char *name, group_t &out)
{
  return __lookup_group(false, 0, name, out);
}

};      // namespace posix
};      // namespace micron
