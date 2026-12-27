//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/bsd/sys/spawn.hpp"
#include "../../src/bsd/sys/poll.hpp"
#include "../../src/io/os/volatile.hpp"

namespace mc = micron;
namespace px = micron::posix;

static_assert(mc::syscall_failed(-ENOTRECOVERABLE) && !mc::syscall_failed(-ENOTRECOVERABLE - 1) && !mc::syscall_failed(0));
static_assert(mc::io::__impl::__copy_needs_buffer(-ENOSYS));
static_assert(mc::io::__impl::__copy_needs_buffer(-EXDEV));
static_assert(mc::io::__impl::__copy_needs_buffer(-EOPNOTSUPP));
static_assert(!mc::io::__impl::__copy_needs_buffer(-ENOTSOCK));
static_assert(mc::clocks_per_sec == 100 && sizeof(mc::clock_t) == 4);
static_assert(sizeof(px::sig_atomic_t) == 4 && sizeof(px::nfds_t) == 4 && alignof(px::cpu_set_t) == alignof(long));
static_assert(sizeof(px::id_t) == 4 && px::id_t(-1) > 0 && sizeof(px::key_t) == sizeof(long));
static_assert(px::rlim_t(-1) > 0 && px::rlim_saved_max == px::rlim_infinity && px::rlim_saved_cur == px::rlim_infinity);

static_assert(px::makedev(0x678, 0xdef01) == 0xdef67801ULL);
static_assert(px::major(0xdef67801ULL) == 0x678);
static_assert(px::minor(0xdef67801ULL) == 0xdef01);

int
main()
{
  // Exercise the caller's flag against the kernel, then query the new state.
  alignas(16) static byte storage[65536];
  px::stack_t enabled{ storage, sizeof(storage), 0 }, disabled{ nullptr, 0, px::ss_disable }, old{}, state{};
  if ( px::sigaltstack(&enabled, &old) || px::sigaltstack(nullptr, &state) ) return 10;
  if ( state.ss_sp != storage || state.ss_size != sizeof(storage) || state.ss_flags & px::ss_disable ) return 11;
  if ( px::sigaltstack(&disabled, nullptr) || px::sigaltstack(nullptr, &state) ) return 12;
  if ( !(state.ss_flags & px::ss_disable) ) return 13;
  if ( !(old.ss_flags & px::ss_disable) && px::sigaltstack(&old, nullptr) ) return 14;

  mc::timespec_t before{}, after{};
  if ( mc::clock_gettime(mc::clock_process_cputime_id, before) ) return 15;
  const auto ticks = mc::clock();
  if ( mc::clock_gettime(mc::clock_process_cputime_id, after) ) return 16;
  auto convert = [](mc::timespec_t t) { return t.tv_sec * 100 + t.tv_nsec * 100 / 1000000000; };
  if ( ticks < convert(before) || ticks > convert(after) ) return 17;

  px::spawnattr_t attr{};
  px::spawnattr_init(attr);
  attr.__flags = 0x20;
  px::sigaddset(attr.ss, px::sig_usr2);
  px::sigset_t empty{}, saved{}, observed{};
  if ( px::sigprocmask(px::sig_setmask, empty, &saved) || px::__apply_spawnattr(attr) ) return 22;
  if ( px::sigprocmask(px::sig_setmask, saved, &observed) || !px::sigismember(observed, px::sig_usr2) ) return 23;
  attr.__flags = 0x40;      // unsupported extension must not be silently ignored
  if ( px::__apply_spawnattr(attr) != -EINVAL ) return 24;

  px::utsname_t system{};
  if ( px::uname(system) || mc::strcmp(system.sysname, "NetBSD") || !system.machine[0] ) return 25;

  px::stat_t st{};
  if ( px::stat("/etc/passwd", st) || px::is_virtual_file(st) || px::is_virtual_file("/etc/passwd") ) return 26;
  if ( px::stat("/proc/curproc/status", st) == 0 ) {
    if ( !px::is_virtual_file(st) || !px::is_virtual_file("/proc/curproc/status") ) return 27;
    const auto fd = px::open("/proc/curproc/status", px::o_rdonly);
    if ( fd < 0 || !px::is_virtual_file(fd) || px::close(fd) ) return 28;
  }
  px::cpu_set_t mask;
  if ( px::sched_getaffinity(0, sizeof(mask), mask) || !mask.cpu_count() ) return 18;
  if ( mc::memfd_create("bad", 0x8000) != -EINVAL ) return 29;
  if ( mc::memfd_create("large", mc::mfd_hugetlb | mc::mfd_huge_2mb) != -EOPNOTSUPP ) return 31;

  auto file = mc::io::make_volatile_sealable("abi");
  const char content[] = "netbsd";
  char data[sizeof(content)]{};
  if ( px::pwrite(file.raw_fd(), content, sizeof(content), 0) != sizeof(content) ) return 19;
  auto copy = file;
  if ( px::pread(copy.raw_fd(), data, sizeof(data), 0) != sizeof(data) ) return 20;
  for ( usize i = 0; i < sizeof(content); ++i )
    if ( data[i] != content[i] ) return 21;
  if ( file.seal_all() || !file.is_write_sealed() ) return 33;
  if ( px::pwrite(file.raw_fd(), content, sizeof(content), 0) != -EPERM ) return 34;
  return 1;
}
