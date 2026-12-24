//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/linux/io/ext.hpp"
#include "../../src/linux/sys/statfs.hpp"
#include "../../src/memory/mman.hpp"

namespace mc = micron;
namespace px = micron::posix;

static void
fd_path(char (&path)[32], int fd)
{
  unsigned end = 14;
  do {
    path[end++] = static_cast<char>('0' + fd % 10);
    fd /= 10;
  } while ( fd );
  path[end] = 0;
  for ( unsigned i = 14, j = end - 1; i < j; ++i, --j ) {
    const char tmp = path[i];
    path[i] = path[j];
    path[j] = tmp;
  }
}

int
main()
{
  px::dir_handle a("tests/smoke"), b("tests/smoke");
  if ( !a || !b ) return 6;
  auto first = a.next();
  if ( first.at_end() ) return 6;
  a.rewind();
  if ( a.next().d_name != first.d_name || b.next().d_name != first.d_name ) return 6;
  unsigned count = 1;
  for ( ;; ) {
    auto x = a.next(), y = b.next();
    if ( x.at_end() != y.at_end() || x.d_name != y.d_name || x.i_no != y.i_no ) return 6;
    if ( x.at_end() ) break;
    if ( ++count > 10000 ) return 6;
  }
  if ( count < 4 ) return 6;
  a.rewind();
  px::readdir_ctx ctx{};
  for ( unsigned i = 0; i < count; ++i )
    if ( px::readdir_r(a.fd, ctx).at_end() ) return 6;
  if ( !px::readdir_r(a.fd, ctx).at_end() ) return 6;
  const px::__linux_kernel_dirent64 *entry = nullptr;
  if ( px::__dirent64_validate(nullptr, 0, 32, entry) || px::__dirent64_validate(ctx.buf, 1, 32, entry) ) return 6;
  if ( px::__dirent64_validate(ctx.buf, ~usize(1), ~usize(0), entry) ) return 6;
  px::statfs_t fs{};
  if ( px::fstatfs(a.fd.fd, fs) || !fs.f_bsize ) return 6;

  char over[px::path_max + 1]{};
  for ( usize i = 0; i < px::path_max; ++i ) over[i] = 'a';
  if ( px::mkdir_p(over) != -ENAMETOOLONG || px::mkdir_p(nullptr) != -EFAULT || px::mkdir_p("") != -ENOENT ) return 6;
  if ( px::mkdir_p("tests/smoke/") != 0 || px::mkdir_p("tests/smoke/array.cpp") != -EEXIST ) return 6;

  px::auto_fd src{ mc::memfd_create("source", 0) }, dst{ mc::memfd_create("target", 0) };
  if ( !src || !dst ) return 6;
  char source[32] = "/proc/self/fd/", dest[32] = "/proc/self/fd/";
  fd_path(source, src.raw());
  fd_path(dest, dst.raw());
  const char *input = "abcdef";
  if ( px::write_all(src.fd, input, 3) != 3 || px::write_all(dst.fd, input, 6) != 6 ) return 6;
  if ( px::copy_file(source, source) != -EINVAL || px::file_size(src.fd) != 3 ) return 6;
  if ( px::copy_file(source, dest) || px::seek_to(dst.fd, 0) != 0 ) return 6;
  char got[7]{};
  if ( px::read_all(dst.fd, got, 6) != 3 || got[0] != 'a' || got[1] != 'b' || got[2] != 'c' ) return 6;

  mc::timeval_t times[2] = { { 1, 0 }, { 2, 1'000'000 } };
  if ( px::utimes(dest, times) != -EINVAL || px::lutimes(dest, times) != -EINVAL ) return 6;
  times[1].tv_usec = -1;
  if ( px::futimesat(px::at_fdcwd, dest, times) != -EINVAL ) return 6;
  times[1].tv_usec = 999'999;
  if ( px::utimes(dest, times) ) return 6;
  if ( px::fchmodat(px::at_fdcwd, dest, 0600, 0) ) return 6;
  const int err = px::fchmodat(px::fd_t{ px::at_fdcwd }, dest, 0600, 0x40000000);
  if ( err != -EINVAL && err != -ENOSYS ) return 6;
  return 1;
}
