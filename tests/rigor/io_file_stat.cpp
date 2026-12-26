//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../snowball/snowball.hpp"
#include <micron/io/cached_file.hpp>
#include <micron/linux/process/signals.hpp>

namespace io = micron::io;
namespace px = micron::posix;

static micron::sstr<96>
temp_name(const char *prefix)
{
  micron::sstr<96> name(prefix);
  u32 pid = static_cast<u32>(px::getpid());
  do {
    name.push_back(static_cast<char>('0' + pid % 10));
    pid /= 10;
  } while ( pid );
  return name;
}

static void
partial_progress(io::file &f)
{
  px::rlimit_t saved{};
  sb::require(px::getrlimit(px::limits::file_size, saved), 0);
  auto limit = saved;
  limit.rlim_cur = 7;
  sb::require(micron::ignore(micron::signal::file_limit), 0);
  sb::require(px::setrlimit(px::limits::file_size, limit), 0);
  sb::require(f.clear(), 0);
  f.rewind();
  sb::require(f.size(), 0);
  sb::require(f.write("0123456789"), 7);
  sb::require(f.size(), 7);
  sb::require(f.clear(), 0);
  f.rewind();
  sb::require(f.size(), 0);
  sb::require(f.write_all("0123456789", 10), -micron::error::file_too_big);
  sb::require(f.size(), 7);
  sb::require(px::setrlimit(px::limits::file_size, saved), 0);
  sb::require(micron::restore_default(micron::signal::file_limit), 0);
}

int
main()
{
  const auto name = temp_name("/tmp/micron_io_stat_");
  const auto other = temp_name("/tmp/micron_io_other_");
  const auto alias = temp_name("/tmp/micron_io_link_");
  const char *raw = "0123456789abcdefg";
  const micron::string data(raw);

  io::file f(name, io::rwc);
  sb::require(f.size(), 0);
  sb::require(f.pwrite(raw, 17, 467), 17);
  sb::require(f.size(), 484);
  sb::require(f.tell(), 0);
  char bytes[17]{};
  sb::require(f.pread(bytes, sizeof(bytes), 467), 17);
  for ( usize i = 0; i < sizeof(bytes); ++i ) sb::require(bytes[i], raw[i]);
  sb::require(f.pwrite(data, 17, 500), 17);
  sb::require(f.size(), 517);
  sb::require(f.pwrite(data, 3, 5), 3);
  sb::require(micron::is_zero(&f.sd), true);
  sb::require(f.size(), 517);
  sb::require(f.pwrite(raw, 0, 900), 0);
  sb::require(f.pwrite(raw, 1, -1) < 0, true);
  sb::require(micron::is_zero(&f.sd), false);
  sb::require(f.size(), 517);

  // The upper offset word must reach the kernel even on ILP32.
  constexpr px::off64_t far = (1LL << 32) + 467;
  sb::require(f.pwrite(raw, 17, far), 17);
  sb::require(f.size(), far + 17);
  sb::require(f.reopen(io::rw), true);
  sb::require(f.size(), far + 17);
  sb::require(f.pread(bytes, sizeof(bytes), far), 17);
  sb::require(f.seek_end(-__INT64_MAX__ - 1), -micron::error::overflow);
  sb::require(f.tell(), 0);
  sb::require(f.clear(), 0);
  sb::require(f.size(), 0);

  io::os_file &base = f;
  sb::require(base.write(data), 17);
  sb::require(f.size(), 17);
  sb::require(base.write(raw, 3), 3);
  sb::require(f.size(), 20);
  sb::require(base.write_all(data), 17);
  sb::require(f.size(), 37);
  sb::require(base.write_all(raw, 3), 3);
  sb::require(f.size(), 40);
  base << "abc";
  sb::require(f.size(), 43);
  sb::require(f.write("xyz"), 3);
  sb::require(f.size(), 46);
  sb::require(f.link_count(), 1u);
  sb::require(f.link(alias), 0);
  sb::require(f.link_count(), 2u);
  sb::require(f.unlink(), 0);
  sb::require(f.link_count(), 1u);
  sb::require(f.is_same_as(alias), true);
  sb::require(px::unlink(alias.c_str()), 0);

  io::file dst(other, io::rwc);
  sb::require(dst.unlink(), 0);
  f.rewind();
  sb::require(dst.size(), 0);
  sb::require(f.copy_to(dst, 5), 5);
  sb::require(dst.size(), 5);
  sb::require(dst.copy_from(f.fd(), 3), 3);
  sb::require(dst.size(), 8);
  sb::require(f.copy_range_to(dst, 2, 0, 100), 2);
  sb::require(dst.size(), 102);
  sb::require(dst.tell(), 8);
#if defined(__micron_os_linux)
  i32 pipefd[2]{};
  sb::require(px::pipe(pipefd), 0);
  sb::require(px::write(pipefd[1], raw, 3), 3);
  sb::require(dst.seek_end(), 102);
  sb::require(dst.splice_from(pipefd[0], 3), 3);
  sb::require(dst.size(), 105);
  px::close(pipefd[0]);
  px::close(pipefd[1]);
#endif
  dst.close();
  sb::require(dst.stat(), -micron::error::bad_fd);
  sb::require(dst.is_regular(), false);
  partial_progress(f);
  return 1;
}
