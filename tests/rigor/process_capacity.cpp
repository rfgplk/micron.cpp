// copyright (c) 2026 david lucius severus
// distributed under the boost software license, version 1.0

#include <micron/std.hpp>
#include <micron/linux/process/resource.hpp>
#include <micron/linux/process/fork.hpp>
#include <snowball/snowball.hpp>

int
main()
{
  namespace sys = mc::posix;
  sb::test_case("process memory readings use bytes and the tightest ancestor");
  {
    constexpr char data[] = "MemTotal: 1024 kB\nMemFree: 1 kB\nMemAvailable:\t256 kB\n";
    const auto host = mc::__impl::meminfo_capacity(data, data + sizeof(data) - 1);
    sb::require_true(host.total_bytes == 1048576 && host.available_bytes == 262144);
    constexpr mc::process_capacity_t initial{ 1000000, 900000, 8 };
    for ( u64 current = 0; current <= 65536; current += 7 ) {
      auto a = mc::__impl::constrain_capacity(initial, 32768, current, 150000, 100000);
      auto b = mc::__impl::constrain_capacity(a, 100000, 95000, 0, 0);
      const u64 expected = current >= 32768 ? 0 : 32768 - current;
      sb::require_true(a.cpus == 2 && b.cpus == 2);
      sb::require_true(b.total_bytes == 32768 && b.available_bytes == (expected < 5000 ? expected : 5000));
    }
    const auto live = mc::read_process_capacity();
    sb::require_true(live.cpus > 0 && live.total_bytes > 0 && live.available_bytes <= live.total_bytes);
  }
  sb::end_test_case();
  sb::test_case("a missing optional process file has no descriptor to close");
  {
    auto absent = mc::io::open_file("/proc/self/no-such-capacity-field");
    sb::require_true(!absent.valid() && absent.raw_fd() == -mc::error::no_entry);
    sb::require_true(absent.try_close() == 0 && absent.raw_fd() == -1);
    sb::require_true(absent.try_close() == 0);
    auto present = mc::io::open_file("/proc/self/status");
    sb::require_true(present.valid() && present.try_close() == 0 && !present.valid());
    sb::require_true(present.try_close() == 0);
  }
  sb::end_test_case();
  sb::test_case("process children can be sampled before reaping");
  {
    int barrier[2];
    sb::require_true(sys::pipe(barrier) == 0);
    const auto pid = mc::try_fork();
    if ( !pid ) {
      sys::close(barrier[1]);
      char stop;
      sys::read(barrier[0], &stop, 1);
      mc::sys_group_exit(0);
    }
    sb::require_true(pid > 0);
    sys::close(barrier[0]);
    bool found = false;
    mc::for_each_child(0, [&](auto id) {
      if ( id == pid && mc::read_proc_status(id).pid == pid ) found = true;
    });
    sys::close(barrier[1]);
    int status{};
    sb::require_true(mc::waitpid(pid, &status, 0) == pid && !status && found);
    sb::require_true(mc::read_proc_status(pid).pid == 0);
  }
  sb::end_test_case();
  return 1;
}
