//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/linux/io/sys.hpp"
#include "../../src/linux/sys/stat.hpp"
#include "../../src/string/conversions/chars.hpp"
#include "../snowball/snowball.hpp"

[[gnu::noinline]] i32
rename_within(i32 directory, const char *from, const char *to) noexcept
{
  return micron::posix::renameat(directory, from, directory, to);
}

i32
main()
{
  using namespace micron::posix;
  sb::test_case("renameat passes the same directory descriptor in both syscall arguments");
  constexpr char prefix[] = "/tmp/micron-rename-";
  char path[64]{};
  for ( usize i = 0; i < sizeof(prefix) - 1; ++i ) path[i] = prefix[i];
  const usize base = sizeof(prefix) - 1;
  const usize length = micron::to_chars(path + base, sizeof(path) - base - 1, u64(micron::syscall(SYS_getpid)));
  sb::require(length && mkdir(path, 0700) == 0);
  const i32 directory = openat(at_fdcwd, path, o_rdonly | o_directory | o_cloexec, 0);
  sb::require(directory >= 0);
  const i32 state = openat(directory, "before", o_create | o_excl | o_wronly | o_cloexec, 0600);
  constexpr char value[] = "rename contents";
  sb::require(state >= 0 && write(state, value, sizeof(value)) == max_t(sizeof(value)) && close(state) == 0);

  const i32 renamed = rename_within(directory, "before", "after");
  const i32 old = openat(directory, "before", o_rdonly | o_cloexec, 0);
  const i32 current = openat(directory, "after", o_rdonly | o_cloexec, 0);
  char payload[sizeof(value)]{};
  const auto bytes = current >= 0 ? read(current, payload, sizeof(payload)) : -1;
  if ( old >= 0 ) close(old);
  if ( current >= 0 ) close(current);
  unlinkat(directory, "before", 0);
  unlinkat(directory, "after", 0);
  close(directory);
  rmdir(path);
  sb::require(renamed == 0 && old == -micron::error::no_entry && bytes == max_t(sizeof(value)));
  for ( usize i = 0; i < sizeof(value); ++i ) sb::require(payload[i] == value[i]);
  sb::end_test_case();
  return 1;
}
