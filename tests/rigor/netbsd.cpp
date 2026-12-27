//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/bsd/io/sys.hpp"
#include "../../src/bsd/process/wait.hpp"
#include "../../src/bsd/sys/capabilities.hpp"
#include "../../src/bsd/sys/poll.hpp"
#include "../../src/bsd/sys/stat.hpp"
#include "../../src/bsd/sys/statfs.hpp"
#include "../../src/bsd/sysctl.hpp"
#include "../../src/bsd/sys/ioctl.hpp"
#include "../../src/io/os/block.hpp"

static_assert(micron::posix::fionread == 0x4004667f);
static_assert(micron::io::diocgsectorsize == 0x40046485);
#include "../../src/chrono/vdso.hpp"
#include "../../src/sync/futex.hpp"

namespace mc = micron;
namespace os = micron::posix;

#define check(expr)                                                                                                                        \
  do {                                                                                                                                     \
    if ( !(expr) ) {                                                                                                                       \
      constexpr char message[] = "NetBSD check failed at " #expr "\n";                                                                   \
      mc::syscall(SYS_write, 2, message, sizeof(message) - 1);                                                                              \
      return 6;                                                                                                                            \
    }                                                                                                                                      \
  } while ( false )

static volatile int received;
static void
on_signal(int sig)
{
  received = sig;
}

int
main()
{
  const auto pid = os::getpid();
  check(pid > 0 && os::gettid() > 0);
  check(mc::syscall(SYS_close, -1) == -mc::error::bad_fd);
  check(os::sysctl_value<int>("hw.ncpu") > 0);
  os::cpu_set_t cpus;
  check(os::sched_getaffinity(0, sizeof(cpus), cpus) == 0 && cpus.cpu_count());
  mc::timespec_t now{};
  check(mc::clock_gettime(mc::clock_monotonic, now) == 0 && now.tv_sec > 0);
  check(mc::getauxval(mc::at_pagesz) == 4096);
  mc::timespec_t coarse{};
  check(mc::chrono::vdso::clock_gettime(mc::clock_monotonic_coarse, coarse) == 0);
  check(coarse.tv_sec >= now.tv_sec - 1 && coarse.tv_sec <= now.tv_sec + 1);
  check(coarse.tv_nsec >= 0 && coarse.tv_nsec < 1000000000);
  mc::timespec_t timeout{ 0, 1000000 };
  u32 word = 0;
  check(mc::try_wait_futex(&word, 0, &timeout) == -mc::error::timed_out);

  // the file offset occupies the seventh word
  check(os::open("/bin/sh", os::o_resolve_beneath) == -EOPNOTSUPP);
  int fd = os::open("/bin/sh", os::o_rdonly);
  check(fd >= 0);
  check(os::fcntl(fd, os::f_dup2fd, 0) == -EOPNOTSUPP);
  char path[os::path_max]{};
  check(os::fcntl(fd, os::f_getpath, path) == 0 && path[0] == '/');
  os::stat_t st{};
  check(os::fstat(fd, st) == 0 && st.st_size > 8192);
  char expected[64]{};
  check(os::pread(fd, expected, sizeof(expected), 4096) == sizeof(expected));
  long addr = mc::syscall(SYS_mmap, nullptr, 4096, mc::prot_read, mc::map_private, fd, 0, 4096LL);
  check(!mc::syscall_failed(addr));
  for ( usize i = 0; i < sizeof(expected); ++i ) check(reinterpret_cast<char *>(addr)[i] == expected[i]);
  check(mc::syscall(SYS_munmap, addr, 4096) == 0);
  os::statfs_t fs{};
  check(os::fstatfs(fd, fs) == 0 && fs.f_bsize > 0 && fs.f_fstypename[0]);
  os::cap_rights_t rights{};
  check(os::cap_rights_get(fd, rights) == -EOPNOTSUPP);
  check(os::close(fd) == 0);
  fd = os::open("/", os::o_directory | os::o_rdonly);
  check(fd >= 0);
  alignas(8) byte buf[8192];
  auto &entry = *reinterpret_cast<os::__bsd_dirent *>(buf);
  check(os::getdents(fd, entry, sizeof(buf)) > 0 && entry.d_reclen >= 16 && entry.d_namlen > 0);
  check(os::close(fd) == 0);

  int pair[2]{};
  check(mc::syscall(SYS_socketpair, 1, 1, 0, pair) == 0);
  fd = os::open("/bin/sh", os::o_rdonly);
  check(fd >= 0);
  os::off64_t position = 4096;
  const auto sent = os::sendfile(pair[1], fd, &position, sizeof(expected));
  check(position == 4096 + sizeof(expected));
  check(sent == sizeof(expected) && os::read(pair[0], buf, sizeof(expected)) == sent);
  for ( usize i = 0; i < sizeof(expected); ++i ) check(buf[i] == static_cast<byte>(expected[i]));
  check(os::close(fd) == 0);
  int kq = os::kqueue();
  check(kq >= 0);
  os::kevent_t ev{}, result{};
  ev.ident = pair[0];
  ev.filter = os::evfilt_read;
  ev.flags = os::ev_add | os::ev_oneshot;
  check(os::kevent(kq, &ev, 1, nullptr, 0) == 0);
  check(os::write(pair[1], "x", 1) == 1);
  int available = 0;
  check(os::ioctl(pair[0], os::fionread, &available) == 0 && available == 1);
  timeout = { 1, 0 };
  check(os::kevent(kq, nullptr, 0, &result, 1, &timeout) == 1 && result.ident == ev.ident && result.filter == ev.filter);
  check(os::read(pair[0], buf, 1) == 1 && buf[0] == 'x');
  check(os::close(pair[0]) == 0 && os::close(pair[1]) == 0 && os::close(kq) == 0);

  os::sigaction_t action{}, old{};
  action.sigaction_handler.sa_handler = on_signal;
  os::sigaddset(action.sa_mask, os::sig_usr2);
  os::sigaction_t observed{};
  check(os::sigaction(os::sig_usr1, action, &old) == 0);
  check(os::__sigaction(os::sig_usr1, nullptr, &observed) == 0 && os::sigismember(observed.sa_mask, os::sig_usr2) == 1);
  check(os::raise(os::sig_usr1) == 0 && received == os::sig_usr1);
  check(os::sigaction(os::sig_usr1, old, nullptr) == 0);
  os::sigset_t mask{}, saved{};
  os::sigaddset(mask, os::sig_usr2);
  check(os::sigprocmask(os::sig_block, mask, &saved) == 0);
  check(os::raise(os::sig_usr2) == 0);
  int sig = 0;
  check(os::sigwait(mask, sig) == 0 && sig == os::sig_usr2);
  check(os::sigprocmask(os::sig_setmask, saved, nullptr) == 0);

  const auto child = mc::syscall(SYS_fork);
  check(child >= 0);
  if ( !child ) {
    const char *args[]{ "sh", "-c", "exit 37", nullptr };
    const char *env[]{ nullptr };
    mc::syscall(SYS_execve, "/bin/sh", args, env);
    mc::syscall(SYS_exit, 99);
  }
  int status{};
  check(mc::waitpid(child, &status, 0) == child && mc::wifexited(status) && mc::wexitstatus(status) == 37);
  return 1;
}
