//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include <micron/linux/process/callbacks.hpp>
#include <micron/proc.hpp>

#include <snowball/snowball.hpp>

namespace mc = micron;
namespace px = micron::posix;

namespace
{
int callbacks;

void
count_callback()
{
  ++callbacks;
}

void
enqueue_callback()
{
  mc::add_callback(&count_callback);
}

void
replace_process()
{
  mc::uprocess_t child("/bin/sh", "-c", "test \"$ONLY\" = value && test \"$1\" = 'two words' && exit 46", "name", "two words");
  child.envp.emplace_back("ONLY=value");
  mc::rexecute(child);
}

void
missing_program()
{
  mc::rexecute("/no/such/micron/executable");
}

void
test_arguments()
{
  sb::test_case("in-place execution preserves arguments and environment and reports failed exec");
  {
    sb::require_true(mc::wfork<&replace_process>() == 46);
    sb::require_true(mc::wfork<&missing_program>() == 127);
  }
  sb::end_test_case();

  sb::test_case("argument order, embedded spaces and the Duck command-string convention");
  {
    auto st = mc::execute<mc::exec_wait>("/bin/sh", "-c", "test \"$1\" = 'two words' && exit 37", "name", "two words");
    sb::require_true(mc::wifexited(st) && mc::wexitstatus(st) == 37);
    mc::string sh{ "/bin/sh" }, flag{ "-c" }, code{ "exit 29" };
    st = mc::execute<mc::exec_wait>(sh, flag, code);
    sb::require_true(mc::wifexited(st) && mc::wexitstatus(st) == 29);
    px::limits_t lim;
    st = mc::execute_with_limits<mc::exec_wait>(sh, lim, flag, code);
    sb::require_true(mc::wifexited(st) && mc::wexitstatus(st) == 29);
    mc::string test{ "/bin/test" }, cmd{ "  /bin/test   x = x  " };
    st = mc::execute<mc::exec_wait>(test, cmd);
    sb::require_true(mc::wifexited(st) && mc::wexitstatus(st) == 0 && cmd == "  /bin/test   x = x  ");
  }
  sb::end_test_case();

  sb::test_case("deferred argument builders own their values across repeated launches");
  {
    char arg[] = "owned";
    auto values = mc::args(arg, "copy");
    arg[0] = 'x';
    for ( int i = 0; i < 2; ++i ) {
      auto r = mc::proc("/bin/echo") | values | mc::pipe_stdout() | mc::launch | mc::communicate_with();
      sb::require_true(r.is_first() && r.cast<mc::comm_result>().out == "owned copy\n");
    }
  }
  sb::end_test_case();

  sb::test_case("a fully populated argument vector still has room for its null terminator");
  {
    mc::uprocess_t t("/bin/sh", "-c", "test \"$#\" = 60 && test \"$ONLY\" = value", "name");
    t.envp.emplace_back("ONLY=value");
    while ( !t.argv.full() ) t.argv.emplace_back("");
    sb::require_true(mc::spawn(t) == 0 && t.pids.pid > 0);
    int status{};
    sb::require_true(mc::waitpid(t.pids.pid, &status, 0) == t.pids.pid && status == 0);
  }
  sb::end_test_case();

  sb::test_case("last environment assignment wins and clear_env drops inherited keys");
  {
    char value[] = "KEY=old";
    char *vars[] = { value, nullptr };
    char **saved = environ;
    environ = vars;
    auto first = mc::proc("/usr/bin/env") | mc::env("KEY", "first") | mc::env("KEY", "last") | mc::pipe_stdout() | mc::launch;
    auto second = mc::proc("/usr/bin/env") | mc::clear_env() | mc::env("ONLY", "x") | mc::pipe_stdout() | mc::launch;
    environ = saved;
    sb::require_true(first.is_first() && second.is_first());
    auto one = first.cast<mc::child>().communicate();
    auto two = second.cast<mc::child>().communicate();
    sb::require_true(one.status.success() && one.out == "KEY=last\n");
    sb::require_true(two.status.success() && two.out == "ONLY=x\n");
  }
  sb::end_test_case();

  sb::test_case("process list uses one argv[0] and collects the matching children");
  {
    auto list = mc::create_processes(mc::string("/bin/true"), mc::string("/bin/false"));
    sb::require_true(list.size() == 2 && list[0].argv.size() == 1 && list[1].argv.size() == 1);
    mc::run_processes(list);
    auto results = mc::wait_and_collect(list);
    sb::require_true(results.size() == 2 && results[0].exit_code == 0 && results[1].exit_code == 1);
    sb::require_true(results[0].pid == list[0].pids.pid && results[1].pid == list[1].pids.pid);
  }
  sb::end_test_case();
}

void
test_setup()
{
  sb::test_case("file action failures and rejected limits are reported and reaped");
  {
    char path[] = "/bin/true";
    char *argv[] = { path, nullptr };
    px::spawn_action action{ px::SPAWN_ACTION_DUP2, -1, 1, nullptr, 0, 0 };
    px::spawn_file_actions_t actions{ 1, 1, &action, {} };
    mc::pid_t pid = 0;
    sb::require_true(mc::spawn(pid, path, argv, environ, &actions, nullptr) == EBADF);
    action = { px::SPAWN_ACTION_OPEN, 1, 0, "/no/such/micron/input", px::o_rdonly, 0 };
    sb::require_true(mc::spawn(pid, path, argv, environ, &actions, nullptr) == ENOENT);

    struct {
      px::rlimit64_t lim[1]{};
    } short_limits;

    sb::require_true(mc::spawn(pid, path, argv, environ, short_limits) == EINVAL);
    px::limits_t limits;
    limits.lim[px::rlimit_nofile] = { 2, 1 };
    sb::require_true(mc::spawn(pid, path, argv, environ, limits) == EINVAL);
    sb::require_true(mc::spawn(pid, path, argv, environ, nullptr, nullptr, "/no/such/micron/dir") == ENOENT);
    sb::require_true(mc::waitpid(-1, nullptr, mc::wnohang) == -ECHILD);
  }
  sb::end_test_case();

  sb::test_case("error reporting survives a close action targeting the next pipe writer");
  {
    int proposed[2];
    sb::require_true(mc::pipe2(proposed, px::o_cloexec) == 0);
    mc::close(proposed[0]);
    mc::close(proposed[1]);
    px::spawn_action action{ px::SPAWN_ACTION_CLOSE, proposed[1], 0, nullptr, 0, 0 };
    px::spawn_file_actions_t actions{ 1, 1, &action, {} };
    char path[] = "/no/such/micron/executable";
    char *argv[] = { path, nullptr };
    mc::pid_t pid = 0;
    sb::require_true(mc::spawn(pid, path, argv, environ, &actions, nullptr) == ENOENT);
    sb::require_true(mc::waitpid(-1, nullptr, mc::wnohang) == -ECHILD);
  }
  sb::end_test_case();

  sb::test_case("clone spawn returns the child PID to a zero-initialized variable");
  {
    char path[] = "/bin/true";
    char *argv[] = { path, nullptr };
    mc::pid_t pid = 0;
    sb::require_true(mc::unsafe::spawn(pid, path, argv, environ) == 0 && pid > 0);
    int status{};
    sb::require_true(mc::waitpid(pid, &status, 0) == pid && status == 0);
    sb::require_true(mc::unsafe::spawn(pid, "/no/such/micron/executable", argv, environ) == ENOENT);
  }
  sb::end_test_case();
}

int
closed_streams()
{
  mc::close(0);
  mc::close(1);
  mc::close(2);
  auto r = mc::proc("/bin/cat") | mc::pipe_stdin() | mc::pipe_stdout() | mc::pipe_stderr() | mc::launch;
  if ( !r.is_first() ) return 7;
  auto result = r.cast<mc::child>().communicate("abc");
  return result.status.success() && result.out == "abc" && result.err.empty() ? 0 : 8;
}

void
test_lifecycle()
{
  sb::test_case("closed standard descriptors and invalid explicit redirects");
  {
    sb::require_true(mc::wfork<&closed_streams>() == 0);
    auto r = mc::proc("/bin/true") | mc::stdout_to(-1) | mc::launch;
    sb::require_true(r.is_second() && r.cast<mc::spawn_error>().err == EBADF);
  }
  sb::end_test_case();

  sb::test_case("child adapters propagate the empty state and preserve launch errors");
  {
    using result = mc::option<mc::child, mc::spawn_error>;
    sb::require_true(!mc::wait_for()(result{}).has_value() && !mc::communicate_with()(result{}).has_value());
    auto error = mc::proc("/no/such/micron/executable") | mc::launch;
    auto forwarded = mc::wait_for()(mc::move(error));
    sb::require_true(forwarded.is_second() && forwarded.cast<mc::spawn_error>().err == ENOENT);
    sb::require_true(!mc::communicate_with()(mc::move(error)).has_value());
  }
  sb::end_test_case();

  sb::test_case("wait_for drains output larger than the pipe buffer");
  {
    auto r = mc::proc("/bin/sh") | mc::args("-c", "head -c 2097152 /dev/zero && head -c 2097152 /dev/zero >&2") | mc::pipe_stdout()
             | mc::pipe_stderr() | mc::launch | mc::wait_for();
    sb::require_true(r.is_first() && r.cast<mc::exit_status>().success());
  }
  sb::end_test_case();

  sb::test_case("wait supplies EOF, preserves cached status and rejects stale handles");
  {
    auto old = mc::spawn_or_throw(mc::proc("/bin/sh") | mc::args("-c", "read line || exit 33") | mc::pipe_stdin());
    auto child = mc::move(old);
    sb::require_true(!old.valid() && old.signal(mc::signal::deflt) == -ESRCH);
    sb::require_true(!old.wait().success() && !old.wait_and_collect().exited_normally);
    auto status = child.wait();
    sb::require_true(status.exited && status.code == 33 && child.stdin_fd() == -1);
    auto again = child.wait_and_collect();
    sb::require_true(again.exited_normally && again.exit_code == 33 && child.signal(mc::signal::deflt) == -ESRCH);
    sb::require_true(again.resources.limits.lim[px::rlimit_nofile].rlim_max == 0);
    auto lost = mc::spawn_or_throw(mc::proc("/bin/true"));
    sb::require_true(mc::waitpid(lost.pid(), nullptr, 0) == lost.pid());
    auto fail = lost.wait();
    sb::require_true(!fail.exited && !fail.signaled && fail.code == -ECHILD);
  }
  sb::end_test_case();

  sb::test_case("a closed pipe does not terminate the caller or consume its pending signal");
  {
    auto child = mc::spawn_or_throw(mc::proc("/bin/true") | mc::pipe_stdin());
    px::siginfo_t info{};
    sb::require_true(mc::waitid(mc::P_PID, child.pid(), info, mc::wexited | mc::wnowait) == 0);
    auto before = mc::unblock_signal(mc::signal::pipe);
    mc::restore_default(mc::signal::pipe);
    child.write_stdin("x");
    sb::require_true(!mc::is_blocked(mc::signal::pipe));
    {
      mc::signal_mask_guard guard(mc::signal::pipe);
      sb::require_true(px::raise(px::sig_pipe) == 0);
      child.write_stdin("y");
      px::sigset_t pending{};
      sb::require_true(px::sigpending(pending) == 0 && px::sigismember(pending, px::sig_pipe) == 1);
      sb::require_true(mc::sig_wait_for(mc::signal::pipe) == 0);
    }
    mc::restore_mask(before);
    sb::require_true(child.communicate("z").status.success());
  }
  sb::end_test_case();

  sb::test_case("stop and continue are distinct from termination");
  {
    auto c = mc::spawn_or_throw(mc::proc("/bin/sleep") | mc::arg("30"));
    int status{};
    sb::require_true(c.stop() == 0);
    sb::require_true(mc::waitpid(c.pid(), &status, mc::wuntraced) == c.pid());
    sb::require_true(mc::wifstopped(status) && !mc::wifsignaled(status) && mc::wstopsig(status) == px::sig_stop);
    sb::require_true(c.cont() == 0);
    sb::require_true(mc::waitpid(c.pid(), &status, mc::wcontinued) == c.pid());
    sb::require_true(mc::wifcontinued(status) && !mc::wifsignaled(status));
    sb::require_true(c.terminate() == 0);
    auto result = c.wait_and_collect();
    sb::require_true(result.signaled && result.term_signal == px::sig_term && result.exit_code == -px::sig_term);
    sb::require_true(result.resources.stat.pid == c.pid() && result.resources.stat.state == 'Z');
    sb::require_true(c.wait().signaled);
  }
  sb::end_test_case();

  sb::test_case("process snapshots preserve the capability fields and callback registry bounds");
  {
    auto info = mc::get_proc_info(0);
    sb::require_true(info.pid == info.stat.pid && info.pid == info.status.pid && info.exe[0]);
    sb::require_true(info.caps.bounding == info.status.cap_bnd && info.caps.ambient == info.status.cap_amb);
    auto self = mc::this_process();
    sb::require_true(self.pids.pid == info.pid && !self.argv.empty());
    for ( int i = 0; i < 80; ++i ) mc::add_callback(&count_callback);
    while ( mc::__default_callback() == 0 ) {
    }
    sb::require_true(callbacks == 64);
    mc::add_callback(&enqueue_callback);
    sb::require_true(mc::__default_callback() == 0 && mc::__default_callback() == 0 && callbacks == 65);
  }
  sb::end_test_case();
}
}      // namespace

int
main()
{
  test_arguments();
  test_setup();
  test_lifecycle();
  return 1;
}
