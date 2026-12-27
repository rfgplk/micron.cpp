//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include <micron/bsd/process/wait.hpp>

#include <micron/bsd/process/timer.hpp>

#include <micron/bsd/process/quota.hpp>
#include <micron/bsd/process/resource.hpp>
#include <micron/bsd/process/signals.hpp>
#include <micron/bsd/process/which.hpp>

#include <snowball/snowball.hpp>

namespace mc = micron;
namespace px = micron::posix;

static_assert(sizeof(px::siginfo_t) == 128);
static_assert(sizeof(mc::timespec_t) == sizeof(mc::time_t) + sizeof(long));
static_assert(sizeof(mc::itimerspec_t) == 2 * sizeof(mc::timespec_t));
static_assert(sizeof(px::rlimit_t) == 16);
static_assert(sizeof(px::rusage_t) == 2 * sizeof(mc::timeval_t) + 14 * sizeof(long));
static_assert(sizeof(mc::sched_attr) == 56);
static_assert(sizeof(px::dqblk_t) == 64);
static_assert(px::qcmd(px::q_getquota, px::grpquota) == 0x701);

namespace
{
volatile px::sig_atomic_t delivered{};
volatile px::sig_atomic_t blocked{};

void
handler(int sig)
{
  delivered = sig;
  blocked = mc::is_blocked(mc::signal::usr2);
}

void
test_signals()
{
  sb::test_case("signal set bounds and mask restoration");
  {
    px::sigset_t mask{};
    for ( int sig : { -2048, -1, 0, 129, 2048 } ) {
      px::sigaddset(mask, sig);
      sb::require_true(px::sigismember(mask, sig) == -1);
      px::sigdelset(mask, sig);
    }
    sb::require_true(px::sigisemptyset(mask));
    px::sigset_t out{};
    out.__val[px::__sigsize - 1] = 123;
    sb::require_true(px::sigprocmask(px::sig_block, mask, &out) == 0 && out.__val[px::__sigsize - 1] == 0);
    out.__val[px::__sigsize - 1] = 123;
    sb::require_true(px::sigpending(out) == 0 && out.__val[px::__sigsize - 1] == 0);
    for ( int i = 1; i <= px::sig_rtmax; ++i ) {
      px::sigaddset(mask, i);
      sb::require_true(px::sigismember(mask, i) == 1);
    }
    mc::signal untouched = mc::signal::usr1;
    sb::require_true(mc::sig_wait_for(mc::make_sigset(mc::signal::kill9, mc::signal::stop), untouched) == EINVAL);
    sb::require_true(untouched == mc::signal::usr1);
    auto before = mc::current_mask();
    mc::unblock_signal(mc::signal::usr1);
    mc::unblock_signal(mc::signal::usr2);
    {
      mc::signal_mask_guard guard(mc::signal::usr1);
      guard.block(mc::make_sigset(mc::signal::usr2));
      sb::require_true(mc::is_blocked(mc::signal::usr1) && mc::is_blocked(mc::signal::usr2));
    }
    sb::require_true(!mc::is_blocked(mc::signal::usr1) && !mc::is_blocked(mc::signal::usr2));
    {
      mc::signal_t<true> first(mc::signal::usr1);
      {
        auto copy = first;
        sb::require_true(px::sigismember(copy.get_signal(), px::sig_usr1) == 1);
      }
      sb::require_true(mc::is_blocked(mc::signal::usr1));
      auto owner = mc::move(first);
      sb::require_true(px::sigismember(owner.get_signal(), px::sig_usr1) == 1);
    }
    sb::require_true(!mc::is_blocked(mc::signal::usr1));
    {
      mc::signal_t<true> first(mc::signal::usr1), second(mc::signal::usr2);
      second = mc::move(first);
      sb::require_true(mc::is_blocked(mc::signal::usr1) && !mc::is_blocked(mc::signal::usr2));
    }
    sb::require_true(!mc::is_blocked(mc::signal::usr1) && !mc::is_blocked(mc::signal::usr2));
    {
      mc::signal_t<true> first(mc::signal::usr1), second(mc::signal::usr2);
      first = mc::move(second);
      sb::require_true(!mc::is_blocked(mc::signal::usr1) && mc::is_blocked(mc::signal::usr2));
    }
    sb::require_true(!mc::is_blocked(mc::signal::usr1) && !mc::is_blocked(mc::signal::usr2));
    mc::restore_mask(before);
  }
  sb::end_test_case();

  sb::test_case("query preserves the action and the kernel applies the handler mask");
  {
    auto before = mc::unblock_signal(mc::signal::usr1);
    mc::unblock_signal(mc::signal::usr2);
    px::sigaction_t action{}, prev{};
    action.sigaction_handler.sa_handler = handler;
    px::sigaddset(action.sa_mask, px::sig_usr2);
    sb::require_true(px::sigaction(px::sig_usr1, action, &prev) == 0);
    auto got = mc::query_handler(mc::signal::usr1);
    sb::require_true(got.sigaction_handler.sa_handler == handler && px::sigismember(got.sa_mask, px::sig_usr2) == 1);
    sb::require_true(px::raise(px::sig_usr1) == 0);
    sb::require_true(delivered == px::sig_usr1 && blocked == 1 && !mc::is_blocked(mc::signal::usr2));
    sb::require_true(px::sigaction(px::sig_usr1, prev, nullptr) == 0);
    mc::restore_mask(before);
  }
  sb::end_test_case();
}

void
test_timers()
{
  sb::test_case("fractional timerfd values, a live expiry and move ownership");
  {
    mc::timerfd_t<> t;
    bool ok = true;
    sb::require_true(t.try_wait(ok) == 0 && !ok);
    t.arm(1234.25, mc::unit::milliseconds, 25.75, mc::unit::microseconds);
    sb::require_true(t.current.it_value.tv_sec == 1 && t.current.it_value.tv_nsec == 234250000);
    const auto got = t.gettime();
    sb::require_true(t.current.it_interval.tv_sec == 0 && t.current.it_interval.tv_nsec == 25750);
    // the kernel rounds a sub tick interval up to one tick
    const int mib[]{ 1, 12 };
    int clockinfo[5]{};
    usize size = sizeof(clockinfo);
    sb::require_true(px::sysctl(mib, 2, clockinfo, &size) == 0 && clockinfo[1] > 0);
    const long tick = clockinfo[1] * 1000L;
    sb::require_true(got.it_interval.tv_sec == 0 && got.it_interval.tv_nsec == (tick > 25750 ? tick : 25750));
    t.arm_once(0.5, mc::unit::milliseconds);
    sb::require_true(t.current.it_value.tv_nsec == 500000 && t.wait() == 1 && !t.armed());
    auto moved = mc::timerfd_t<>::nonblocking();
    const int oldfd = moved.fd;
    moved = mc::move(t);
    sb::require_true(t.fd < 0 && moved.fd >= 0 && px::fcntl(oldfd, px::f_getfd, 0) == -EBADF);
    moved.arm(1.25, mc::unit::minutes);
    sb::require_true(moved.gettime().it_interval.tv_sec == 75 && moved.armed());
    moved.disarm();
    sb::require_true(!moved.armed());
  }
  sb::end_test_case();

  sb::test_case("alarm rounds pending subsecond timers and invalid process clocks never alias a real clock");
  {
    mc::clockid_t id = -1;
    sb::require_true(mc::clock_getcpuclockid(-1, id) == ESRCH && id == -1);
    sb::require_true(mc::clock_getcpuclockid(0x20000000, id) == ESRCH && id == -1);
    mc::itimerval_t previous{}, timer{ {}, { 10, 250000 } };
    sb::require_true(mc::setitimer(mc::itimer_real, timer, &previous) == 0);
    const auto remaining = mc::alarm(0);
    sb::require_true(mc::setitimer(mc::itimer_real, previous) == 0);
    sb::require_true(remaining == 10);
  }
  sb::end_test_case();

  sb::test_case("the compact public sigevent may end at a page boundary");
  {
    constexpr usize page = __micron_page_size_default;
    auto *mem = mc::mmap(nullptr, page * 2, mc::prot_read | mc::prot_write, mc::map_private | mc::map_anonymous, -1, 0);
    sb::require_true(!mc::mmap_failed(mem));
    byte *limit = reinterpret_cast<byte *>(mem) + page;
    sb::require_true(mc::mprotect(limit, page, mc::prot_none) == 0);
    auto *event = new (limit - sizeof(mc::sigevent_t)) mc::sigevent_t{};
    event->sigev_notify = mc::sigev_none;
    mc::timer_t id{};
    int r = mc::timer_create(mc::clock_monotonic, event, id);
    if ( r == -ENOSYS )
      sb::skip("kernel lacks POSIX timers");
    else {
      sb::require_true(r == 0);
      mc::itimerspec_t ts{};
      sb::require_true(mc::timer_gettime(id, ts) == 0 && !ts.it_value.tv_sec && !ts.it_value.tv_nsec);
      sb::require_true(mc::timer_delete(id) == 0);
    }
    sb::require_true(mc::munmap(mem, page * 2) == 0);
  }
  sb::end_test_case();
}

void
test_resources()
{
  sb::test_case("resource limits agree with getrlimit and CPU masks reject out-of-range lengths");
  {
    px::rlimit64_t expected{};
    sb::require_true(px::get_process_limits(0, px::rlimit_nofile, expected) == 0);
    px::rlimit_t limits{};
    sb::require_true(px::getrlimit(px::limits::files, limits) == 0);
    sb::require_true(limits.rlim_cur == expected.rlim_cur && limits.rlim_max == expected.rlim_max);
    sb::require_true(px::get_limits(px::limits::files, limits) == 0 && limits.rlim_max == expected.rlim_max);
    mc::sched_attr attr{};
    attr.size = sizeof(attr) + 1;
    sb::require_true(px::set_attrs(0, attr, 0) == -E2BIG && attr.size == sizeof(attr));
    px::cpu_set_t cpus;
    sb::require_true(px::sched_getaffinity(0, sizeof(cpus) + 1, cpus) == -EINVAL);
    sb::require_true(px::sched_setaffinity(0, sizeof(cpus) + 1, cpus) == -EINVAL);
    px::__cpu_set_t<3> small;
    small.cpu_set(2);
    small.cpu_set(3);
    sb::require_true(small.cpu_count() == 1 && small.cpu_isset(2) && !small.cpu_isset(3));
  }
  sb::end_test_case();

  sb::test_case("proc status and an exact-size PATH candidate");
  {
    auto status = mc::read_proc_status();
    sb::require_true(status.pid == px::getpid() && status.name[0] && status.name[0] != '\t' && status.state != '\t');
    char path[] = "PATH=/bin/";
    char *vars[] = { path, nullptr };
    char **saved = environ;
    environ = vars;
    char out[8];
    sb::require_true(mc::which_into("sh", out, sizeof(out)) == 7 && out[7] == 0);
    sb::require_true(mc::which_into("sh", out, sizeof(out) - 1) == -ENAMETOOLONG);
    sb::require_true(mc::which_into("/bin/", out, sizeof(out)) == -ENOENT);
    environ = saved;
  }
  sb::end_test_case();
}
}      // namespace

int
main()
{
  test_signals();
  test_timers();
  test_resources();
  return 1;
}
