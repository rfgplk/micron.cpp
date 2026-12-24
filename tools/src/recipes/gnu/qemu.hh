#pragma once

#include "config.hh"

#include "chrono.hpp"
#include "io/io.hpp"
#include "linux/process/exec.hpp"
#include "linux/process/signals.hpp"
#include "linux/process/wait.hpp"
#include "linux/sys/limits.hpp"
#include "linux/sys/system.hpp"
#include "linux/sys/time.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// user-mode qemu routing for cross targets

namespace recipes
{
namespace gnu
{

// qemu == nullptr means "runs natively here, exec it directly"
struct emu_t {
  const char *qemu = nullptr;
  const char *sysroot = nullptr;
};

constexpr const char *__qemu_arm = "/usr/bin/qemu-arm-static";
constexpr const char *__qemu_arm64 = "/usr/bin/qemu-aarch64-static";
constexpr const char *__sysroot_arm = "/usr/gcc-linaro/arm-none-linux-gnueabihf/libc";
constexpr const char *__sysroot_arm64 = "/usr/gcc-linaro-aarch64/aarch64-none-linux-gnu/libc";

inline emu_t
emulator_for(const config_t &conf)
{
  if ( conf.arch == __arch::arm ) return emu_t{ __qemu_arm, __sysroot_arm };
  if ( conf.arch == __arch::arm64 ) return emu_t{ __qemu_arm64, __sysroot_arm64 };
  return emu_t{};      // x86 / amd64 / i386: native
}

inline bool
needs_emulation(const config_t &conf)
{
  return emulator_for(conf).qemu != nullptr;
}

inline bool
target_runnable(const config_t &conf)
{
  if ( !mc::posix::exists(conf.compiler_path.c_str()) ) return false;
  if ( conf.arch == __arch::wasm32 )
    return mc::posix::exists("/usr/bin/node") and mc::posix::exists(conf.wasm_runner.c_str());
  const emu_t e = emulator_for(conf);
  if ( e.qemu == nullptr ) return true;
  return mc::posix::exists(e.qemu) and mc::posix::exists(e.sysroot);
}

inline string_type
__missing_for(const config_t &conf)
{
  if ( !mc::posix::exists(conf.compiler_path.c_str()) ) return conf.compiler_path;
  if ( conf.arch == __arch::wasm32 ) {
    if ( !mc::posix::exists("/usr/bin/node") ) return string_type{ "/usr/bin/node" };
    if ( !mc::posix::exists(conf.wasm_runner.c_str()) ) return conf.wasm_runner;
  }
  const emu_t e = emulator_for(conf);
  if ( e.qemu != nullptr and !mc::posix::exists(e.qemu) ) return string_type{ e.qemu };
  if ( e.qemu != nullptr and !mc::posix::exists(e.sysroot) ) return string_type{ e.sysroot };
  return string_type{};
}

// a crashing test shouldn't leave core files behind
// micron reserves 256 GiB of VA (abcmalloc) and
// qemu-user can dump the targets core into the cwd, so an unbounded core is worth avoiding
inline void
__suppress_core_dumps()
{
  static bool done = false;
  if ( done ) return;
  done = true;
  mc::posix::rlimit64_t rl{};
  rl.rlim_cur = 0;
  rl.rlim_max = 0;
  (void)mc::posix::prlimit_in(0, mc::posix::rlimit_core, rl);
}

inline string_type
run_command(const config_t &conf)
{
  if ( conf.arch == __arch::wasm32 ) {
    string_type command{ "/usr/bin/node " };
    command += conf.wasm_runner;
    command += ' ';
    command += conf.target_out;
    if ( conf.wasm_threads ) command += " --threads";
    __wasm_option(command, "--initial-pages=", conf.wasm_initial_memory / 65536);
    __wasm_option(command, "--maximum-pages=", conf.wasm_max_memory / 65536);
    if ( conf.timeout ) __wasm_option(command, "--timeout=", conf.timeout);
    return command;
  }
  const emu_t e = emulator_for(conf);
  if ( e.qemu == nullptr ) return conf.target_out;

  string_type command{ e.qemu };
  command.append(string_type{ " -L " });
  command.append(string_type{ e.sysroot });
  command.append(string_type{ " " });
  command.append(conf.target_out);
  return command;
}

// Snowball uses 1 for success. Sanitizer runtimes can also use 1 for a
// diagnostic, so set a distinct exit code in the graded child only.
template<bool Wait>
inline mc::status_t
__sanitized_test(const config_t &conf)
{
  const char *names[] = { "ASAN_OPTIONS", "UBSAN_OPTIONS", "LSAN_OPTIONS", "TSAN_OPTIONS" };
  const bool active[] = { conf.asan, conf.ubsan, conf.lsan || conf.asan, conf.tsan };
  mc::string settings[4];
  mc::vector<char *> env;
  for ( char **v = environ; v && *v; ++v ) {
    bool replace = false;
    for ( usize i = 0; i < 4; ++i ) {
      if ( !active[i] ) continue;
      usize j = 0;
      while ( names[i][j] && names[i][j] == (*v)[j] ) ++j;
      if ( !names[i][j] && (*v)[j] == '=' ) replace = true;
    }
    if ( !replace ) env.push_back(*v);
  }
  for ( usize i = 0; i < 4; ++i ) {
    if ( !active[i] ) continue;
    auto &s = settings[i];
    s += names[i];
    s += '=';
    if ( const char *old = mc::env_get(names[i]); old && *old ) {
      s += old;
      s += ':';
    }
    if ( i != 2 ) s += "halt_on_error=1:";
    s += "exitcode=97";
    env.push_back(const_cast<char *>(s.c_str()));
  }
  env.push_back(nullptr);

  const emu_t emu = emulator_for(conf);
  char *args[5]{};
  usize n = 0;
  if ( emu.qemu ) {
    args[n++] = const_cast<char *>(emu.qemu);
    args[n++] = const_cast<char *>("-L");
    args[n++] = const_cast<char *>(emu.sysroot);
  }
  args[n] = const_cast<char *>(conf.target_out.c_str());
  mc::status_t st{};
  if ( mc::spawn(st.pid, args[0], args, &env[0]) || st.pid <= 0 ) {
    st.pid = -1;
    st.status = mc::w_exitcode(127, 0);
  } else if constexpr ( Wait ) {
    if ( mc::waitpid(st) < 0 ) st.status = mc::w_exitcode(127, 0);
  }
  return st;
}

template<bool Wait = mc::exec_wait, bool Graded = false>
inline mc::status_t
run_target(const config_t &conf)
{
  __suppress_core_dumps();
  if constexpr ( Graded ) {
    if ( conf.arch != __arch::wasm32 && (conf.asan || conf.ubsan || conf.tsan || conf.lsan) ) return __sanitized_test<Wait>(conf);
  }
  if ( conf.arch == __arch::wasm32 ) {
    string_type node{ "/usr/bin/node" };
    string_type command = run_command(conf);
    return mc::execute<Wait>(node, command);
  }
  const emu_t e = emulator_for(conf);
  if ( e.qemu == nullptr ) return mc::execute<Wait>(conf.target_out);

  string_type qemu{ e.qemu };
  string_type command = run_command(conf);
  return mc::execute<Wait>(qemu, command);
}

// snowball codes
//   1   -> the success sentinel
//   6   -> sb::require() failure  (__abort -> sys_exit(6))
//   124 -> killed by --timeout (see run_target_timed); matches coreutils timeout(1)
//   139 -> SIGSEGV (128+11), usually spawned-thread TLS / stack-canary corruption
//   134 -> SIGABRT (128+6), an uncaught throw reaching terminate
//   0   -> ran off the end without hitting the sentinel
inline constexpr int __snowball_pass = 1;
inline constexpr int __snowball_timeout = 124;

template<bool Wait = mc::exec_wait, bool Graded = false>
inline mc::status_t
run_target_timed(const config_t &conf)
{
  if ( conf.timeout == 0 ) return run_target<Wait, Graded>(conf);

  mc::status_t st = run_target<mc::exec_continue, Graded>(conf);
  if ( st.pid <= 0 ) return st;
  const auto deadline = mc::now() + static_cast<mc::fduration_t>(conf.timeout) * 1'000.0;      // now() is ms

  for ( ;; ) {
    int ws = 0;
    const auto pid = mc::wait4(st.pid, &ws, mc::wnohang, nullptr);
    if ( pid < 0 ) {
      st.status = mc::w_exitcode(127, 0);
      return st;
    }
    if ( pid == st.pid ) {
      st.status = ws;
      return st;
    }
    if ( mc::now() >= deadline ) break;
    mc::timespec_t ts{ 0, 5'000'000 };      // 5 ms; a test that finishes fast shouldn't pay for the poll
    mc::nanosleep(ts);
  }

  mc::posix::kill(st.pid, static_cast<int>(mc::signal::kill9));
  int ws = 0;
  mc::wait4(st.pid, &ws, 0, nullptr);      // reap it, or we leak a zombie into the rest of the sweep

  st.status = mc::w_exitcode(__snowball_timeout, 0);
  return st;
}

inline int
verdict_of(int wait_status)
{
  if ( mc::wifsignaled(wait_status) ) return 128 + mc::wtermsig(wait_status);
  return mc::wexitstatus(wait_status);
}

inline const char *
decode_snowball(int rc)
{
  switch ( rc ) {
  case 1:
    return "PASS";
  case 6:
    return "FAIL (require)";
  case 124:
    return "FAIL (timed out)";
  case 128 + 11:
    return "FAIL (SIGSEGV)";
  case 128 + 6:
    return "FAIL (SIGABRT)";
  case 128 + 4:
    return "FAIL (SIGILL)";
  case 128 + 8:
    return "FAIL (SIGFPE)";
  case 128 + 9:
    return "FAIL (SIGKILL, likely OOM)";
  case 0:
    return "FAIL (no success sentinel)";
  default:
    return "FAIL";
  }
}

};      // namespace gnu
};      // namespace recipes
