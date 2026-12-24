//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// libelves

#include "../../bits/__abc_mt.hpp"

#include "../process/spawn.hpp"
#include "../sys/clone.hpp"
#include "../sys/limits.hpp"

#include "../../pointer.hpp"
#include "../io.hpp"
#include "../sys/fcntl.hpp"

#include "../../concepts.hpp"
#include "../../except.hpp"
#include "../../memory/actions.hpp"
#include "../../memory/mman.hpp"
#include "../../memory/stack_constants.hpp"
#include "../../string/strings.hpp"
#include "../../vector/fvector.hpp"
#include "../../vector/svector.hpp"
#include "../../vector/vector.hpp"
#include "../__includes.hpp"
#include "fork.hpp"
#include "wait.hpp"

#include "capabilities.hpp"
#include "resource.hpp"

#include "../../io/fsys.hpp"

#include "../../thread/callbacks.hpp"

// WARNING: environ is declared solely in environ.hpp
#include "environ.hpp"

namespace micron
{

/*

   // TODO: add this

   struct uelf_t {
  int fd;
  byte *elf;
};

template <is_string S>
uelf_t
create_elf_memory(uelf_t &elf, const S &str, const S &str_)
{
  //uelf_t elf{
  //  memfd_create(str.c_str(), 0),
  //};
}*/

struct upid_t {
  uid_t uid;
  uid_t euid;
  gid_t gid;
  pid_t pid;
  pid_t ppid;
};

// TODO: extend with mmap regions
struct runtime_t {
  byte *stack;
  byte *heap;
};

inline runtime_t
load_stack_heap_pid(pid_t pid)
{
  runtime_t rt{};
  const auto maps = io::open_file(__impl::proc_path(pid, "maps").c_str()).read<micron::string>();
  const char *p = maps.cbegin(), *end = maps.cend();
  while ( p < end ) {
    const char *e = __impl::find_ch(p, end, '\n');
    if ( !e ) e = end;
    const char *fields = p;
    const u64 start = __impl::parse_hex(fields, e);
    if ( fields != p && fields != e && *fields == '-' ) {
      // Skip range, permissions, offset, device and inode before matching a pseudo-path.
      for ( int i = 0; i < 5; ++i ) {
        while ( fields < e && *fields != ' ' ) ++fields;
        while ( fields < e && *fields == ' ' ) ++fields;
      }
      if ( e - fields == 7 && micron::memcmp<byte>(fields, "[stack]", 7) == 0 )
        rt.stack = reinterpret_cast<byte *>(static_cast<uintptr_t>(start));
      if ( e - fields == 6 && micron::memcmp<byte>(fields, "[heap]", 6) == 0 )
        rt.heap = reinterpret_cast<byte *>(static_cast<uintptr_t>(start));
    }
    p = e == end ? end : e + 1;
  }
  return rt;
}

inline runtime_t
load_stack_heap(void)
{
  return load_stack_heap_pid(0);
}

inline micron::ptr_arr<char *>
vector_to_argv(const micron::svector<micron::string> &vec)
{
  auto argv = micron::unique_arr<char *>(vec.size() + 1);      // for nullptr
  for ( usize i = 0; i < vec.size(); ++i ) {
    argv[i] = const_cast<char *>(vec[i].c_str());
  }
  argv[vec.size()] = nullptr;
  return argv;
}

// uses containers rather than PODs, redesigned with spawn_ctx as info
struct uprocess_t {
  upid_t pids;      // pid of process
  micron::sstring<posix::path_max + 1> path;
  micron::svector<micron::string> argv;      // can be variable, up to cca 2 MiB
  micron::svector<micron::string> envp;
  posix::limits_t lims;      // limits of the process, slower to get, but makes handling effortless
  posix::cpu_set_t affinity;
  int status;
  ~uprocess_t() = default;

  uprocess_t(void)
      : pids{ posix::getuid(), posix::geteuid(), posix::getgid(), posix::getpid(), posix::getppid() }, path(), argv{}, envp{}, lims(0),
        affinity(), status(0)
  {
    auto load = [](const char *name, micron::svector<micron::string> &entries) {
      auto data = io::open_file(name).read<micron::string>();
      usize start = 0;
      for ( usize i = 0; i < data.size() && !entries.full(); ++i ) {
        if ( data[i] != 0 ) continue;
        if ( i == start )
          entries.emplace_back("");
        else
          entries.emplace_back(data.begin() + start, data.begin() + i);
        start = i + 1;
      }
    };
    load("/proc/self/cmdline", argv);
    if ( !argv.empty() ) path = argv[0];
    load("/proc/self/environ", envp);
    posix::get_affinity(pids.pid, affinity);
  }

  template<typename... Args>
  uprocess_t(const char *str, Args &&...args)
      : pids{}, path(str), argv{ str, micron::forward<Args>(args)... }, envp{}, lims(0), affinity(), status(0)
  {
  }

  template<typename... Args>
  uprocess_t(micron::sstring<posix::path_max + 1> &&o, Args &&...args)
      : pids{}, path(micron::move(o)), argv{ path.c_str(), micron::forward<Args>(args)... }, envp{}, lims(0), affinity(), status(0)
  {
    // path is initialized before argv (declaration order), so path.c_str() is the moved-in name
  }

  uprocess_t(const uprocess_t &o)
      : pids(o.pids), path(o.path), argv(o.argv), envp(o.envp), lims(o.lims), affinity(o.affinity), status(o.status)
  {
  }

  uprocess_t(uprocess_t &&o)
      : pids(micron::move(o.pids)), path(micron::move(o.path)), argv(micron::move(o.argv)), envp(micron::move(o.envp)),
        lims(micron::move(o.lims)), affinity(micron::move(o.affinity)), status(o.status)
  {
    o.pids = {};
    o.status = 0;
  }

  template<typename... Args>
  uprocess_t &
  operator=(uprocess_t &&o)
  {
    if ( this == &o ) return *this;
    pids = micron::move(o.pids);
    path = micron::move(o.path);
    argv = micron::move(o.argv);
    envp = micron::move(o.envp);
    lims = micron::move(o.lims);
    affinity = micron::move(o.affinity);
    status = o.status;
    o.pids = {};
    o.status = 0;
    return *this;
  }

  uprocess_t &
  operator=(const uprocess_t &o)
  {
    if ( this == &o ) return *this;
    pids = o.pids;
    path = o.path;
    argv = o.argv;
    envp = o.envp;
    lims = o.lims;
    affinity = o.affinity;
    status = o.status;
    return *this;
  }
};

typedef micron::fvector<uprocess_t> process_list_t;

template<is_string... S>
process_list_t
create_processes(S... names)
{
  process_list_t p;
  (p.emplace_back(names.c_str()), ...);      // ctor injects argv[0] from the path; don't pass the name twice
  return p;
}

template<typename... S>
process_list_t
create_processes(S... names)
{
  process_list_t p;
  (p.emplace_back(names), ...);      // ctor injects argv[0] from the path; don't pass the name twice
  return p;
}

namespace __impl
{
// Both public vectors may be completely full. Keep a separate slot for the terminator.
struct __process_vectors {
  char *argv[decltype(uprocess_t::argv)::static_size + 1]{};
  char *env[decltype(uprocess_t::envp)::static_size + 1]{};
  char *const *envp;

  explicit __process_vectors(uprocess_t &t) : envp(t.envp.empty() ? environ : env)
  {
    if ( t.argv.empty() ) argv[0] = const_cast<char *>(t.path.c_str());
    for ( usize i = 0; i < t.argv.size(); ++i ) argv[i] = const_cast<char *>(t.argv[i].c_str());
    for ( usize i = 0; i < t.envp.size(); ++i ) env[i] = const_cast<char *>(t.envp[i].c_str());
  }
};

template<typename... Settings>
inline int
__spawn_process(uprocess_t &t, const Settings &...settings)
{
  __process_vectors v(t);
  t.pids = { posix::getuid(), posix::geteuid(), posix::getgid(), 0, posix::getpid() };
  t.status = micron::spawn(t.pids.pid, t.path.c_str(), v.argv, v.envp, settings...);
  return t.status;
}

[[noreturn]] inline void
__replace_process(uprocess_t &t)
{
  __process_vectors v(t);
  micron::inplace_spawn(t.pids.pid, t.path.c_str(), v.argv, v.envp);
}

template<bool W>
inline status_t
__finish_execute(status_t status)
{
  if constexpr ( W ) {
    if ( status.pid > 0 && micron::waitpid(status) < 0 ) exc<except::system_error>("micron process wait failed");
  }
  return status;
}
};      // namespace __impl

inline void
run_processes(process_list_t &n)
{
  for ( auto &t : n )
    if ( __impl::__spawn_process(t) ) exc<except::system_error>("micron process failed to start spawn");
}

// implementation of daemon
template<int Stack = default_stack_size, typename F, typename... Args>
  requires micron::is_function_v<F> or micron::is_function_v<micron::remove_pointer_t<F>>
int
daemon(F f, Args &&...args)
{
  int pid = micron::fork();
  if ( pid < 0 ) exc<except::runtime_error>("micron process daemon: first fork failed");
  if ( pid > 0 ) micron::posix::exit(0);      // parent exits

  if ( posix::setsid() < 0 ) exc<except::runtime_error>("micron process daemon failed to create new session");

  // double-fork: the second child is NOT a session leader, so it can never reacquire a tty
  int pid2 = micron::fork();
  if ( pid2 < 0 ) exc<except::runtime_error>("micron process daemon: second fork failed");
  if ( pid2 > 0 ) micron::posix::exit(0);

  // don't change dir
  micron::umask(0);
  micron::close(stdin_fileno);
  micron::close(stdout_fileno);
  micron::close(stderr_fileno);

  int nfd = micron::open("/dev/null", posix::o_rdwr);      // lowest free fd == 0 (just closed)
  if ( nfd == 0 ) {
    micron::dup(0);      // -> 1
    micron::dup(0);      // -> 2
  }
  f(micron::forward<Args>(args)...);      // forward, don't decay to lvalues
  return 0;
}

// ex this_task
inline uprocess_t
this_process(void)
{
  return uprocess_t();
};

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// /proc interface

struct proc_info_t {
  proc_stat_t stat;               // /proc/PID/stat
  proc_status_t status;           // /proc/PID/status
  proc_resource_t resources;      // limits (prlimit64) + rusage approximation
  ucap_set_t caps;                // capability bitmasks
  runtime_t runtime;              // [stack] and [heap] addresses from /proc/PID/maps
  // Process identity
  pid_t pid;
  pid_t ppid;
  char exe[posix::path_max + 1];      // resolved /proc/PID/exe symlink
};

namespace __impl
{
inline void
read_exe(pid_t pid, char *buf, usize bufsz)
{
  if ( bufsz == 0 ) return;
  buf[0] = '\0';
  auto path = __impl::proc_path(pid, "exe");
  // readlink syscall
  max_t n = micron::readlink(path.c_str(), buf, bufsz - 1);
  if ( n > 0 ) buf[n] = '\0';
}

};      // namespace __impl

inline proc_info_t
get_proc_info(pid_t pid)
{
  proc_info_t info{};
  if ( pid <= 0 ) pid = posix::getpid();
  info.pid = pid;
  info.stat = read_proc_stat(pid);
  info.status = read_proc_status(pid);
  info.ppid = info.stat.ppid;
  info.resources.stat = info.stat;
  info.resources.status = info.status;
  info.resources.limits = posix::limits_t(pid);
  info.resources.usage = __impl::__proc_usage(info.stat, info.status);

  info.caps
      = ucap_set_t::from_masks(info.status.cap_eff, info.status.cap_prm, info.status.cap_inh, info.status.cap_bnd, info.status.cap_amb);

  info.runtime = load_stack_heap_pid(pid);
  __impl::read_exe(pid, info.exe, sizeof(info.exe));
  return info;
}

inline proc_info_t
this_proc_info()
{
  pid_t pid = posix::getpid();
  proc_info_t info{};
  info.pid = pid;
  info.stat = read_proc_stat(0);
  info.status = read_proc_status(0);
  info.ppid = info.stat.ppid;

  info.resources.stat = info.stat;
  info.resources.status = info.status;
  info.resources.limits = posix::limits_t(0);
  posix::getrusage(posix::rusage_self, info.resources.usage);

  info.caps = get_caps(0);
  info.runtime = load_stack_heap();
  __impl::read_exe(0, info.exe, sizeof(info.exe));
  return info;
}

inline proc_info_t
enrich(const uprocess_t &proc)
{
  return get_proc_info(proc.pids.pid);
}

struct child_result_t {
  pid_t pid;
  int exit_code;
  bool exited_normally;
  bool signaled;
  int term_signal;
  posix::rusage_t usage;
  proc_resource_t resources;
};

inline child_result_t
wait_and_collect(pid_t pid)
{
  child_result_t r{};
  r.pid = pid;
  for ( auto &limit : r.resources.limits.lim ) limit = {};

  // Observe the final snapshot while the kernel still holds the child's wait status.
  if ( pid <= 0 ) {
    r.exit_code = -error::invalid_arg;
    return r;
  }
  posix::siginfo_t info{};
  long observed = micron::waitid(P_PID, static_cast<posix::id_t>(pid), info, wexited | wnowait);
  if ( observed == 0 ) r.resources = get_process_resources(pid);

  int wstatus = 0;
  auto reaped = micron::wait4(pid, &wstatus, 0, &r.usage);
  if ( reaped < 0 ) {
    r.exit_code = reaped;
    return r;
  }
  r.resources.usage = r.usage;

  if ( wifexited(wstatus) ) {
    r.exited_normally = true;
    r.exit_code = wexitstatus(wstatus);
  } else if ( wifsignaled(wstatus) ) {
    r.signaled = true;
    r.term_signal = wtermsig(wstatus);
    r.exit_code = -r.term_signal;
  }
  return r;
}

template<is_cap_set Caps>
void
run_processes(process_list_t &n, const Caps &caps)
{
  for ( auto &t : n )
    if ( __impl::__spawn_process(t, caps) ) exc<except::system_error>("micron process failed to start spawn");
}

template<is_limits_set Lims>
void
run_processes_limited(process_list_t &n, const Lims &lims)
{
  for ( auto &t : n )
    if ( __impl::__spawn_process(t, lims) ) exc<except::system_error>("micron process failed to start spawn");
}

inline micron::fvector<child_result_t>
wait_and_collect(micron::fvector<uprocess_t> &procs)
{
  micron::fvector<child_result_t> results;
  for ( auto &p : procs ) results.emplace_back(wait_and_collect(p.pids.pid));
  return results;
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// additional spawn overloads

inline int
spawn(uprocess_t &t)
{
  return __impl::__spawn_process(t);
}

template<is_cap_set Caps>
inline int
spawn(uprocess_t &t, const Caps &caps)
{
  return __impl::__spawn_process(t, caps);
}

template<is_limits_set Lims>
inline int
spawn(uprocess_t &t, const Lims &lims)
{
  return __impl::__spawn_process(t, lims);
}

template<is_cap_set Caps, is_limits_set Lims>
inline int
spawn(uprocess_t &t, const Caps &caps, const Lims &lims)
{
  return __impl::__spawn_process(t, caps, lims);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// executes
// execute in a new process, don't replace current

template<is_cap_set Caps, bool W = exec_continue>
status_t
execute(uprocess_t &t, const Caps &caps)
{
  if ( spawn(t, caps) ) exc<except::system_error>("micron process failed to start");
  status_t status;
  status.pid = t.pids.pid;
  return __impl::__finish_execute<W>(status);
}

template<bool W = exec_continue, is_limits_set Lims>
status_t
execute(uprocess_t &t, const Lims &lims)
{
  if ( spawn(t, lims) ) exc<except::system_error>("micron process failed to start");
  status_t status;
  status.pid = t.pids.pid;
  return __impl::__finish_execute<W>(status);
}

template<bool W = exec_continue, is_cap_set Caps, is_limits_set Lims>
status_t
execute(uprocess_t &t, const Caps &caps, const Lims &lims)
{
  if ( spawn(t, caps, lims) ) exc<except::system_error>("micron process failed to start");
  status_t status;
  status.pid = t.pids.pid;
  return __impl::__finish_execute<W>(status);
}

template<bool W = exec_continue, is_string T, is_cap_set Caps>
status_t
execute(const T &t, const Caps &caps)
{
  status_t status;
  char *argv[] = { const_cast<char *>(t.c_str()), nullptr };
  if ( spawn(status.pid, t.c_str(), &argv[0], environ, caps) ) exc<except::system_error>("micron process failed to start");
  return __impl::__finish_execute<W>(status);
}

template<bool W = exec_continue, is_string T, is_limits_set Lims>
status_t
execute(const T &t, const Lims &lims)
{
  status_t status;
  char *argv[] = { const_cast<char *>(t.c_str()), nullptr };
  if ( spawn(status.pid, t.c_str(), &argv[0], environ, lims) ) exc<except::system_error>("micron process failed to start");
  return __impl::__finish_execute<W>(status);
}

template<bool W = exec_continue, is_string T, is_cap_set Caps, is_limits_set Lims>
status_t
execute(const T &t, const Caps &caps, const Lims &lims)
{
  status_t status;
  char *argv[] = { const_cast<char *>(t.c_str()), nullptr };
  if ( spawn(status.pid, t.c_str(), &argv[0], environ, caps, lims) ) exc<except::system_error>("micron process failed to start");
  return __impl::__finish_execute<W>(status);
}

template<bool W = exec_continue, is_string T, is_string... R, is_cap_set Caps>
status_t
execute_with_caps(const T &t, const Caps &caps, const R &...args)
{
  status_t status;
  char *argv[] = { const_cast<char *>(t.c_str()), const_cast<char *>(args.c_str())..., nullptr };
  if ( spawn(status.pid, t.c_str(), argv, environ, caps) ) exc<except::system_error>("micron process failed to start");
  return __impl::__finish_execute<W>(status);
}

template<bool W = exec_continue, is_string T, is_string... R, is_limits_set Lims>
status_t
execute_with_limits(const T &t, const Lims &lims, const R &...args)
{
  status_t status;
  char *argv[] = { const_cast<char *>(t.c_str()), const_cast<char *>(args.c_str())..., nullptr };
  if ( spawn(status.pid, t.c_str(), argv, environ, lims) ) exc<except::system_error>("micron process failed to start");
  return __impl::__finish_execute<W>(status);
}

//%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// rexecutes
// replace current image with new proc

template<is_string T, is_cap_set Caps>
__attribute__((noreturn)) void
rexecute(const T &path, const Caps &caps)
{
  pid_t pid;
  if ( int r = apply_caps_child(caps); r < 0 ) posix::__spawn_failed(-1, r);
  char *argv[] = { const_cast<char *>(path.c_str()), nullptr };
  micron::inplace_spawn(pid, path.c_str(), argv, environ);
}

template<is_cap_set Caps>
__attribute__((noreturn)) void
rexecute(uprocess_t &t, const Caps &caps)
{
  if ( int r = apply_caps_child(caps); r < 0 ) posix::__spawn_failed(-1, r);
  __impl::__replace_process(t);
}

template<is_limits_set Lims>
__attribute__((noreturn)) void
rexecute(uprocess_t &t, const Lims &lims)
{
  if ( int r = __child_apply_limits(lims); r < 0 ) posix::__spawn_failed(-1, r);
  __impl::__replace_process(t);
}

template<is_cap_set Caps, is_limits_set Lims>
__attribute__((noreturn)) void
rexecute(uprocess_t &t, const Caps &caps, const Lims &lims)
{
  if ( int r = __child_apply_limits(lims); r < 0 ) posix::__spawn_failed(-1, r);
  if ( int r = apply_caps_child(caps); r < 0 ) posix::__spawn_failed(-1, r);
  __impl::__replace_process(t);
}

};      // namespace micron
