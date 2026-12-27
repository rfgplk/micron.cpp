// copyright (c) 2026 david lucius severus
// distributed under the boost software license, version 1.0

#include <micron/bsd/process/fork.hpp>
#include <micron/bsd/process/resource.hpp>
#include <micron/std.hpp>
#include <snowball/snowball.hpp>

int
main()
{
  namespace sys = mc::posix;
  sb::test_case("resource readings agree with native physical memory and the current CPU set");
  {
    const auto host = mc::read_process_capacity();
    sys::cpu_set_t cpus;
    sb::require_true(host.total_bytes && host.total_bytes == sys::sysctl_value<u64>("hw.physmem64"));
    sb::require_true(host.available_bytes <= host.total_bytes);
    sb::require_true(sys::sched_getaffinity(0, sizeof(cpus), cpus) == 0 && cpus.cpu_count() == host.cpus);
  }
  sb::end_test_case();
  sb::test_case("a missing optional process file has no descriptor to close");
  {
    auto absent = mc::io::open_file("/etc/no-such-capacity-field");
    sb::require_true(!absent.valid() && absent.raw_fd() == -mc::error::no_entry);
    sb::require_true(absent.try_close() == 0 && absent.raw_fd() == -1);
    sb::require_true(absent.try_close() == 0);
    auto present = mc::io::open_file("/etc/passwd");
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
