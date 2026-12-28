//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../concepts.hpp"
#include "../string/strings.hpp"
#include "../sum.hpp"

#include "cached_file.hpp"
#include "file.hpp"
#include "ftw.hpp"
#include "paths.hpp"
#include "realpath.hpp"

// ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
// filesystem free functions

namespace micron
{
// fsys namespace deprecated
namespace io
{

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// existence / type / permission queries

inline posix::node_types
file_type(const io::path_t &p)
{
  stat_t st{};
  return posix::get_type(p.c_str(), st);
}

inline posix::off64_t
file_size(const io::path_t &p)
{
  stat_t st{};
  if ( posix::stat(p.c_str(), st) != 0 ) return -1;
  return st.st_size;
}

inline time64_t
mtime(const io::path_t &p)
{
  stat_t st{};
  if ( posix::stat(p.c_str(), st) != 0 ) return 0;
  return st.st_mtime;
}

inline time64_t
atime(const io::path_t &p)
{
  stat_t st{};
  if ( posix::stat(p.c_str(), st) != 0 ) return 0;
  return st.st_atime;
}

inline time64_t
ctime(const io::path_t &p)
{
  stat_t st{};
  if ( posix::stat(p.c_str(), st) != 0 ) return 0;
  return st.st_ctime;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// handle openers
inline io::file
open_file(const io::path_t &p, const io::modes m = io::modes::read, const open_opts &opts = {})
{
  i32 fd = static_cast<i32>(posix::open(p.c_str(), compose_open_flags(m, opts), opts.perms));
  const bool __chk = (m != io::modes::append && m != io::modes::create && m != io::modes::readwritecreate);
  if ( fd >= 0 && __chk ) {
    stat_t st{};
    if ( i32 e = static_cast<i32>(posix::fstat(fd_t{ fd }, st)); e != 0 ) [[unlikely]] {
      posix::close(fd);
      return io::file(fd_t{ e }, p.c_str());
    }
    if ( !(posix::__impl::stat_is_reg(st) || posix::__impl::stat_is_chr(st)) ) [[unlikely]] {
      posix::close(fd);
      return io::file(fd_t{ posix::__impl::stat_is_dir(st) ? -error::is_a_dir : -error::invalid_arg }, p.c_str());
    }
  }
  return io::file(fd_t{ fd }, p.c_str());
}

inline io::file
create_file(const io::path_t &p, u32 mode = posix::mode_file)
{
  i32 fd = static_cast<i32>(
      posix::openat(posix::at_fdcwd, p.c_str(), posix::o_wronly | posix::o_create | posix::o_excl | posix::o_cloexec, mode));
  return io::file(fd_t{ fd }, p.c_str());
}

inline max_t
make(const io::path_t &p, u32 mode = posix::mode_file)
{
  io::file f = create_file(p, mode);
  return f.valid() ? 0 : f.raw_fd();
}

inline io::file
tmpfile(const io::path_t &dir)
{
  const int dfd = posix::open(dir.c_str(), posix::o_directory | posix::o_rdonly | posix::o_cloexec);
  if ( dfd < 0 ) return io::file(fd_t{ dfd }, dir.c_str());
  const int fd = posix::__anonymous_file(dfd);
  posix::close(dfd);
  return io::file(fd_t{ fd }, dir.c_str());
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// whole file value io
template<typename T>
max_t
__read_whole(io::file &f, T &target)
{
  stat_t st{};
  if ( const i32 e = posix::fstat(f.fd(), st); e < 0 ) return e;
  constexpr usize width = sizeof(typename T::value_type);
  constexpr usize terminator = is_string<T> ? 1 : 0;
  constexpr bool growable = requires(T &t, usize n) { t.reserve(n); t.set_size(n); };
  if ( st.st_size < 0 || static_cast<u64>(st.st_size) > ~usize{} - terminator * width ) return -error::file_too_big;
  const usize bytes = static_cast<usize>(st.st_size);
  if ( bytes % width ) return -error::invalid_arg;

  const auto store = [&](usize count) {
    if constexpr ( requires { target.set_size(count); } ) target.set_size(count);
    else if constexpr ( requires { target._buf_set_length(count); } ) target._buf_set_length(count);
  };
  const auto prepare = [&](usize count) {
    if constexpr ( growable ) target.reserve(count + terminator);
    if constexpr ( requires { target.max_size(); } ) return count + terminator <= target.max_size();
    else return count <= target.size();
  };
  if ( bytes ) {
    if ( !prepare(bytes / width) ) return -error::file_too_big;
    const max_t got = posix::read_all(f.fd(), target.data(), bytes);
    store(got > 0 ? static_cast<usize>(got) / width : 0);
    if ( got > 0 && static_cast<usize>(got) % width ) return -error::io_error;
    return got;
  }

  // procfs and similar files can report st_size == 0 even with data.
  store(0);
  usize total = 0;
  byte chunk[4096];
  for ( ;; ) {
    const max_t n = posix::read(f.fd(), chunk, sizeof(chunk));
    if ( n == -error::interrupted ) continue;
    if ( n < 0 ) return n;
    if ( !n ) return total % width ? -error::io_error : static_cast<max_t>(total);
    if ( static_cast<usize>(n) > ~usize{} - total ) return -error::file_too_big;
    const usize next = total + static_cast<usize>(n);
    const usize count = next / width + (next % width != 0);
    if ( count > ~usize{} / width - terminator || !prepare(count) ) return -error::file_too_big;
    micron::bytecpy(reinterpret_cast<byte *>(target.data()) + total, chunk, static_cast<usize>(n));
    total = next;
    store(count);
  }
}

template<typename T = micron::string>
  requires((is_string<T> || is_contiguous_container<T>) && sizeof(typename T::value_type) == 1)
micron::option<T, io::error_t>
read_file(const io::path_t &p)
{
  io::file f = open_file(p, io::modes::read);
  if ( !f.valid() ) return micron::option<T, io::error_t>{ io::error_t(f.raw_fd()) };
  T out{};
  if ( const max_t n = __read_whole(f, out); n < 0 )
    return micron::option<T, io::error_t>{ io::error_t(static_cast<i32>(n)) };
  return micron::option<T, io::error_t>{ micron::move(out) };
}

template<typename T>
  requires((is_string<T> || is_contiguous_container<T>) && sizeof(typename T::value_type) == 1)
max_t
read_file(const io::path_t &p, T &target)
{
  io::file f = open_file(p, io::modes::read);
  if ( !f.valid() ) return f.raw_fd();
  return __read_whole(f, target);
}

// create/truncate p and write c through the universal marshalling tiers
template<typename C>
max_t
write_file(const io::path_t &p, const C &c)
{
  i32 fd = static_cast<i32>(
      posix::openat(posix::at_fdcwd, p.c_str(), posix::o_wronly | posix::o_create | posix::o_trunc | posix::o_cloexec, posix::mode_file));
  if ( fd < 0 ) [[unlikely]]
    return fd;
  io::file f(fd_t{ fd }, p.c_str());
  max_t n = f.write(c);
  if ( n < 0 ) return n;
  if ( const max_t e = f.flush(); e < 0 ) return e;
  if ( const max_t e = f.try_close(); e < 0 ) return e;
  return n;
}

template<typename C>
max_t
append_file(const io::path_t &p, const C &c)
{
  i32 fd = static_cast<i32>(
      posix::openat(posix::at_fdcwd, p.c_str(), posix::o_wronly | posix::o_create | posix::o_append | posix::o_cloexec, posix::mode_file));
  if ( fd < 0 ) [[unlikely]]
    return fd;
  io::file f(fd_t{ fd }, p.c_str());
  max_t n = f.write(c);
  if ( n < 0 ) return n;
  if ( const max_t e = f.flush(); e < 0 ) return e;
  if ( const max_t e = f.try_close(); e < 0 ) return e;
  return n;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// mutations
inline max_t
rename(const io::path_t &from, const io::path_t &to)
{
  return posix::rename(from.c_str(), to.c_str());
}

inline max_t
unlink(const io::path_t &p)
{
  return posix::unlink(p.c_str());
}

inline max_t
remove(const io::path_t &p)
{
  return posix::unlink(p.c_str());
}

inline max_t
mkdir(const io::path_t &p, u32 mode = posix::mode_dir)
{
  return posix::mkdir(p.c_str(), mode);
}

inline max_t
mkdir_p(const io::path_t &p, u32 mode = posix::mode_dir)
{
  return posix::mkdir_p(p.c_str(), mode);
}

inline max_t
rmdir(const io::path_t &p)
{
  return posix::rmdir(p.c_str());
}

inline max_t
symlink(const io::path_t &target, const io::path_t &linkpath)
{
  return posix::symlink(target.c_str(), linkpath.c_str());
}

inline max_t
hardlink(const io::path_t &oldpath, const io::path_t &newpath)
{
  return posix::link(oldpath.c_str(), newpath.c_str());
}

inline io::path_t
readlink(const io::path_t &p)
{
  char buf[posix::path_max];
  max_t n = posix::readlink(p.c_str(), buf, sizeof(buf));
  if ( n < 0 || static_cast<usize>(n) >= sizeof(buf) ) return io::path_t();
  buf[n] = '\0';
  return io::path_t(buf);
}

inline max_t
chmod(const io::path_t &p, const io::bsd_permissions &perms)
{
  return posix::chmod(p.c_str(), perms.full_mode());
}

inline max_t
chown(const io::path_t &p, posix::uid_t uid, posix::gid_t gid)
{
  return posix::chown(p.c_str(), uid, gid);
}

inline max_t
lchown(const io::path_t &p, posix::uid_t uid, posix::gid_t gid)
{
  return posix::lchown(p.c_str(), uid, gid);
}

inline max_t
touch(const io::path_t &p)
{
  if ( !posix::exists(p.c_str()) ) {
    i32 fd = static_cast<i32>(
        posix::openat(posix::at_fdcwd, p.c_str(), posix::o_wronly | posix::o_create | posix::o_cloexec, posix::mode_file));
    if ( fd < 0 ) return fd;
    posix::close(fd);
    return 0;
  }
  return posix::utimensat(posix::at_fdcwd, p.c_str(), nullptr, 0);
}

// FreeBSD sendfile handles sockets. For regular files its wrapper repeats copy_file_range.
inline max_t
copy(const io::path_t &from, const io::path_t &to)
{
  posix::auto_fd src{ posix::open(from.c_str(), posix::o_rdonly | posix::o_cloexec | posix::o_largefile) };
  if ( !src ) return src.raw();
  stat_t st{}, dst_st{};
  if ( const i32 r = posix::fstat(src.fd, st); r < 0 ) return r;
  if ( posix::__impl::stat_is_dir(st) ) return -error::is_a_dir;
  // Compare opened descriptors before truncating, including hard links and symlinks.
  posix::auto_fd dst{ posix::open(to.c_str(), posix::o_wronly | posix::o_create | posix::o_cloexec | posix::o_largefile, st.st_mode & 0777u) };
  if ( !dst ) return dst.raw();
  if ( const i32 r = posix::fstat(dst.fd, dst_st); r < 0 ) return r;
  if ( posix::is_same_file(st, dst_st) ) return -error::invalid_arg;
  if ( posix::__impl::stat_is_reg(dst_st) ) {
    if ( const i32 r = posix::ftruncate(dst.fd, 0); r < 0 ) return r;
  }

  max_t total = 0;
  bool cfr_ok = posix::__impl::stat_is_reg(st) && posix::__impl::stat_is_reg(dst_st);
  bool sf_ok = posix::__impl::stat_is_reg(st) && !posix::__impl::stat_is_reg(dst_st);
  for ( ;; ) {
    max_t n = -1;
    if ( cfr_ok ) {
      n = posix::copy_file_range(src.fd, nullptr, dst.fd, nullptr, 1u << 20, 0u);
      if ( n < 0 && (-n == error::cross_device_link || -n == error::invalid_arg || -n == error::bad_syscall || -n == error::op_not_supported) ) {
        cfr_ok = false;
        continue;
      }
    } else if ( sf_ok ) {
      n = posix::sendfile(dst.fd, src.fd, nullptr, 1u << 20);
      if ( n < 0 && (-n == error::invalid_arg || -n == error::bad_syscall || -n == error::op_not_supported) ) {
        sf_ok = false;
        continue;
      }
    } else {
      byte buf[65536];
      n = posix::read(src.fd, buf, sizeof(buf));
      if ( n > 0 ) {
        const max_t written = posix::write_all(dst.fd, static_cast<const byte *>(buf), static_cast<usize>(n));
        if ( written < 0 ) return written;
        if ( written != n ) return -error::io_error;
      }
    }
    if ( n == -error::interrupted ) continue;
    if ( n < 0 ) return n;
    if ( !n ) {
      if ( (cfr_ok || sf_ok) && (!total || total < st.st_size) ) {
        cfr_ok = sf_ok = false;
        continue;
      }
      break;
    }
    if ( n > __INTMAX_MAX__ - total ) return -error::overflow;
    total += n;
  }
  if ( max_t e = posix::fsync(dst.raw()); e < 0 ) return e;
  if ( max_t e = posix::close(dst.release().fd); e < 0 ) return e;
  return total;
}

// on EXDEV falls back to copy + unlink
inline max_t
move(const io::path_t &from, const io::path_t &to)
{
  max_t r = rename(from, to);
  if ( r == 0 || -r != error::cross_device_link ) return r;
  stat_t st{};
  if ( const i32 e = posix::lstat(from.c_str(), st); e < 0 ) return e;
  if ( !posix::__impl::stat_is_reg(st) || posix::is_symlink(to.c_str()) ) return r;
  const max_t c = copy(from, to);
  if ( c < 0 ) return c;
  if ( c < st.st_size ) return -error::io_error;
  return unlink(from);
}

template<typename... P>
max_t
copy_list(const io::path_t &from, P &&...to)
{
  max_t total = 0;
  max_t rs[] = { copy(from, static_cast<P &&>(to))... };
  for ( max_t r : rs ) {
    if ( r < 0 ) return r;
    total += r;
  }
  return total;
}

inline micron::option<io::path_t, io::error_t>
resolve(const io::path_t &p)
{
  io::path_t out;
  const max_t n = __realpath_into(p.c_str(), out.data(), out.max_size());
  if ( n < 0 ) return micron::option<io::path_t, io::error_t>{ io::error_t(static_cast<i32>(n)) };
  out.set_size(static_cast<usize>(n));
  return micron::option<io::path_t, io::error_t>{ micron::move(out) };
}

};      // namespace io

};      // namespace micron
