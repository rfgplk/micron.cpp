//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include <micron/linux/sys/signal.hpp>
#include <micron/linux/sys/system.hpp>
#include <micron/syscall.hpp>

namespace
{
bool
run(char *path)
{
  const auto pid = micron::syscall(SYS_clone, micron::posix::sig_chld, nullptr, nullptr, nullptr, nullptr);
  if ( pid < 0 ) return false;
  if ( !pid ) {
    char *args[]{ path, nullptr };
    micron::syscall(SYS_execve, path, args, nullptr);
    micron::syscall(SYS_exit, 127);
    __builtin_unreachable();
  }
  int status = 0;
  return micron::syscall(SYS_wait4, pid, &status, 0, nullptr) == pid && status == (1 << 8);
}
}

int
main(int argc, char **argv)
{
  if ( micron::syscall(SYS_getpid) != 1 ) return 2;
  // NOTE: use one count argument to stay within the kernel init argument limit
  int count = 0;
  if ( argc == 2 ) {
    for ( const char *c = argv[1]; *c; ++c ) {
      if ( *c < '0' || *c > '9' || count >= 100 ) return 2;
      count = count * 10 + (*c - '0');
    }
  }
  bool pass = count > 0 && micron::syscall(SYS_mount, "proc", "/proc", "proc", 0, nullptr) == 0;
  for ( int i = 1; pass && i <= count; ++i ) {
    char path[] = "/test000";
    for ( int j = 7, n = i; j >= 5; --j, n /= 10 ) path[j] = static_cast<char>('0' + n % 10);
    micron::syscall(SYS_write, 1, path, sizeof(path) - 1);
    micron::syscall(SYS_write, 1, "\n", 1);
    pass = run(path);
  }
  constexpr char ok[] = "\nmicron guest passed\n";
  constexpr char bad[] = "\nmicron guest failed\n";
  micron::syscall(SYS_write, 1, pass ? ok : bad, sizeof(ok) - 1);
  micron::posix::reboot(micron::posix::linux_reboot_cmd_power_off);
  return 3;
}
