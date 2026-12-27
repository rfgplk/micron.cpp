//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// child
// functional porcelain interface

#include "process.hpp"
#include "signals.hpp"
#include "spawn.hpp"

#include "../poll.hpp"
#include "../sys/spawn.hpp"

#include "../../function.hpp"
#include "../../string/strings.hpp"
#include "../../sum.hpp"
#include "../../vector/vector.hpp"

namespace micron
{

struct exit_status {
  int code = 0;               // exit code; or -signal when terminated by a signal
  bool exited = false;        // exited normally (code is the exit code)
  bool signaled = false;      // killed by a signal (term_signal set)
  int term_signal = 0;

  [[nodiscard]] bool
  success() const noexcept
  {
    return exited && code == 0;
  }
};

struct comm_result {
  exit_status status;
  micron::string out;
  micron::string err;
};

struct spawn_error {
  enum stage_t : u8 { ok = 0, pipe, fork, spawn };

  int err = 0;      // positive errno
  stage_t stage = ok;
};

enum class redirect : u8 { inherit, pipe, null, to_fd };

struct stdio_spec {
  redirect kind = redirect::inherit;
  int fd = -1;      // target when kind == to_fd
};

struct child_spec {
  micron::sstring<posix::path_max + 1> path;
  micron::svector<micron::string> argv;      // extra args; argv[0] is path, added at spawn
  micron::svector<micron::string> env;       // KEY=VALUE entries
  bool env_inherit = true;
  micron::sstring<posix::path_max + 1> cwd;      // empty => inherit
  stdio_spec in, out, err;
  bool merge_stderr = false;      // 2>&1 onto stdout
  bool new_session = false;       // setsid
  posix::limits_t lims;           // read once at proc(); used iff has_lims
  bool has_lims = false;
  ucap_set_t caps;
  bool has_caps = false;
};

class child
{
  pid_t __pid = -1;
  bool __reaped = false;
  exit_status __status;
  int __in_fd = -1;       // parent writes child's stdin
  int __out_fd = -1;      // parent reads child's stdout
  int __err_fd = -1;      // parent reads child's stderr

  friend struct spawn_fn;
  friend auto wait_for();

  child(pid_t p, int in_fd, int out_fd, int err_fd) noexcept : __pid(p), __in_fd(in_fd), __out_fd(out_fd), __err_fd(err_fd) { }

  static exit_status
  __decode(int wstatus) noexcept
  {
    exit_status e;
    if ( wifexited(wstatus) ) {
      e.exited = true;
      e.code = wexitstatus(wstatus);
    } else if ( wifsignaled(wstatus) ) {
      e.signaled = true;
      e.term_signal = wtermsig(wstatus);
      e.code = -e.term_signal;
    }
    return e;
  }

  // A pipe reader can disappear after poll. Block SIGPIPE only in this thread for
  // the write and consume a newly generated signal without stealing a pending one.
  static max_t
  __write_pipe(int fd, const byte *src, usize len) noexcept
  {
    posix::sigset_t mask{}, saved{}, pending{};
    posix::sigaddset(mask, posix::sig_pipe);
    int rc = posix::sigprocmask(posix::sig_block, mask, &saved);
    if ( rc < 0 ) return rc;
    rc = posix::sigpending(pending);
    const max_t n = rc < 0 ? rc : micron::write(fd, src, len);
    if ( rc == 0 && !posix::sigismember(pending, posix::sig_pipe)
         && (n == -error::broken_pipe || (n > 0 && static_cast<usize>(n) < len)) ) {
      long zero[2]{};      // rt_sigtimedwait uses native longs for a zero timeout
      while ( micron::syscall(SYS_rt_sigtimedwait, &mask, nullptr, zero, posix::__sig_syscall_size) == -error::interrupted ) {
      }
    }
    posix::sigprocmask(posix::sig_setmask, saved, nullptr);
    return n;
  }

  static void
  __write_all(int fd, const byte *src, usize len) noexcept
  {
    usize done = 0;
    while ( done < len ) {
      max_t n = __write_pipe(fd, src + done, len - done);
      if ( n < 0 ) {
        if ( n == -error::interrupted ) continue;      // retry EINTR rather than truncating
        break;
      }
      if ( n == 0 ) break;
      done += static_cast<usize>(n);
    }
  }

  static usize
  __drain(int &fd, micron::string &out) noexcept
  {
    if ( fd < 0 ) return 0;
    usize total = 0;
    byte tmp[4096];
    for ( ;; ) {
      max_t n = micron::read(fd, tmp, sizeof(tmp));
      if ( n < 0 ) {
        if ( n == -error::interrupted ) continue;      // retry EINTR
        break;
      }
      if ( n == 0 ) break;      // EOF
      out.append(reinterpret_cast<const typename micron::string::value_type *>(tmp), static_cast<usize>(n));
      total += static_cast<usize>(n);
    }
    micron::close(fd);
    fd = -1;
    return total;
  }

  void
  __close_fd(int &fd) noexcept
  {
    if ( fd >= 0 ) {
      micron::close(fd);
      fd = -1;
    }
  }

  void
  __release() noexcept
  {
    __close_fd(__in_fd);
    __close_fd(__out_fd);
    __close_fd(__err_fd);
    // Keep destruction nonblocking. Only collect an already terminated child.
    if ( __pid > 0 && !__reaped ) micron::wait4(__pid, nullptr, wnohang, nullptr);
  }

public:
  ~child() { __release(); }

  child(const child &) = delete;
  child &operator=(const child &) = delete;

  child(child &&o) noexcept
      : __pid(o.__pid), __reaped(o.__reaped), __status(o.__status), __in_fd(o.__in_fd), __out_fd(o.__out_fd), __err_fd(o.__err_fd)
  {
    o.__pid = -1;
    o.__reaped = true;
    o.__status = { -error::no_child_process };
    o.__in_fd = -1;
    o.__out_fd = -1;
    o.__err_fd = -1;
  }

  child &
  operator=(child &&o) noexcept
  {
    if ( this == &o ) return *this;
    __release();
    __pid = o.__pid;
    __reaped = o.__reaped;
    __status = o.__status;
    __in_fd = o.__in_fd;
    __out_fd = o.__out_fd;
    __err_fd = o.__err_fd;
    o.__pid = -1;
    o.__reaped = true;
    o.__status = { -error::no_child_process };
    o.__in_fd = -1;
    o.__out_fd = -1;
    o.__err_fd = -1;
    return *this;
  }

  [[nodiscard]] pid_t
  pid() const noexcept
  {
    return __pid;
  }

  [[nodiscard]] bool
  valid() const noexcept
  {
    return __pid > 0;
  }

  exit_status
  wait()
  {
    if ( __reaped ) return __status;
    close_stdin();
    int wstatus = 0;
    const auto r = micron::wait4(__pid, &wstatus, 0, nullptr);
    __status = r < 0 ? exit_status{ r } : __decode(wstatus);
    __reaped = r == -error::no_child_process || __status.exited || __status.signaled;
    return __status;
  }

  bool
  try_wait(exit_status &out)
  {
    if ( __reaped ) {
      out = __status;
      return out.exited || out.signaled;
    }
    int wstatus = 0;
    pid_t r = micron::wait4(__pid, &wstatus, wnohang, nullptr);
    if ( r == __pid ) {
      __status = __decode(wstatus);
      __reaped = __status.exited || __status.signaled;
      out = __status;
      return __reaped;
    }
    if ( r == -error::no_child_process ) {
      __reaped = true;
      __status = { r };
      out = __status;
    }
    return false;
  }

  child_result_t
  wait_and_collect()
  {
    if ( __reaped ) {
      child_result_t cached{};
      // Only status survives reaping. Do not report the caller's limits as the child's.
      for ( auto &limit : cached.resources.limits.lim ) limit = {};
      cached.pid = __pid;
      cached.exited_normally = __status.exited;
      cached.signaled = __status.signaled;
      cached.term_signal = __status.term_signal;
      cached.exit_code = __status.code;
      return cached;
    }
    close_stdin();
    child_result_t r = micron::wait_and_collect(__pid);
    __status = { r.exit_code, r.exited_normally, r.signaled, r.term_signal };
    __reaped = r.exited_normally || r.signaled || r.exit_code == -error::no_child_process;
    return r;
  }

  // controls

  int
  signal(micron::signal sig) noexcept
  {
    if ( __reaped || __pid <= 0 ) return -error::no_process;
    return posix::kill(__pid, static_cast<int>(sig));
  }

  int
  terminate() noexcept
  {
    return signal(signal::terminate);
  }

  int
  kill() noexcept
  {
    return signal(signal::kill9);
  }

  int
  cont() noexcept
  {
    return signal(signal::cont);
  }

  int
  stop() noexcept
  {
    return signal(signal::stop);
  }

  // io
  [[nodiscard]] int
  stdin_fd() const noexcept
  {
    return __in_fd;
  }

  [[nodiscard]] int
  stdout_fd() const noexcept
  {
    return __out_fd;
  }

  [[nodiscard]] int
  stderr_fd() const noexcept
  {
    return __err_fd;
  }

  void
  close_stdin() noexcept
  {
    __close_fd(__in_fd);
  }

  void
  write_stdin(const micron::string &in) noexcept
  {
    if ( __in_fd < 0 ) return;
    __write_all(__in_fd, reinterpret_cast<const byte *>(in.c_str()), in.size() * sizeof(typename micron::string::value_type));
  }

  usize
  read_stdout(micron::string &out) noexcept
  {
    return __drain(__out_fd, out);
  }

  usize
  read_stderr(micron::string &out) noexcept
  {
    return __drain(__err_fd, out);
  }

  comm_result
  communicate(const micron::string &input = {})
  {
    return __communicate(input, true);
  }

private:
  comm_result
  __communicate(const micron::string &input, bool capture)
  {
    comm_result r;

    // WARNING: writing all of input up front (and only then reading) deadlocks when both the input and the child's output exceed the pipe
    // buffer
    const byte *in_data = reinterpret_cast<const byte *>(input.c_str());
    const usize in_len = input.size() * sizeof(typename micron::string::value_type);
    usize in_off = 0;
    bool stdin_open = (__in_fd >= 0);
    if ( stdin_open && in_len == 0 ) {
      __close_fd(__in_fd);      // nothing to send -> immediate EOF for the child's stdin
      stdin_open = false;
    } else if ( stdin_open ) {
      int fl = static_cast<int>(posix::fcntl(__in_fd, posix::f_getfl, 0));
      if ( fl < 0 || posix::fcntl(__in_fd, posix::f_setfl, fl | posix::o_nonblock) < 0 ) {
        __close_fd(__in_fd);
        stdin_open = false;
      }
    }

    bool out_open = __out_fd >= 0;
    bool err_open = __err_fd >= 0;
    byte tmp[4096];

    while ( out_open || err_open || stdin_open ) {
      micron::pollfd pfds[3];
      int n = 0;
      int oidx = -1, eidx = -1, iidx = -1;
      if ( out_open ) {
        pfds[n] = micron::make_poll(__out_fd, posix::poll_in);
        oidx = n++;
      }
      if ( err_open ) {
        pfds[n] = micron::make_poll(__err_fd, posix::poll_in);
        eidx = n++;
      }
      if ( stdin_open ) {
        pfds[n] = micron::make_poll(__in_fd, posix::poll_out);
        iidx = n++;
      }

      int pr = micron::poll_for(pfds, static_cast<micron::nfds_t>(n), -1);
      if ( pr < 0 ) {
        if ( pr == -error::interrupted ) continue;
        __close_fd(__in_fd);
        __close_fd(__out_fd);
        __close_fd(__err_fd);
        break;
      }

      if ( oidx >= 0 && pfds[oidx].revents != 0 ) {
        max_t k = micron::read(__out_fd, tmp, sizeof(tmp));
        if ( k > 0 ) {
          if ( capture ) r.out.append(reinterpret_cast<const typename micron::string::value_type *>(tmp), static_cast<usize>(k));
        } else if ( k != -error::interrupted && k != -error::try_again ) {
          __close_fd(__out_fd);
          out_open = false;
        }
      }
      if ( eidx >= 0 && pfds[eidx].revents != 0 ) {
        max_t k = micron::read(__err_fd, tmp, sizeof(tmp));
        if ( k > 0 ) {
          if ( capture ) r.err.append(reinterpret_cast<const typename micron::string::value_type *>(tmp), static_cast<usize>(k));
        } else if ( k != -error::interrupted && k != -error::try_again ) {
          __close_fd(__err_fd);
          err_open = false;
        }
      }
      if ( iidx >= 0 && pfds[iidx].revents != 0 ) {
        const max_t k = (pfds[iidx].revents & (posix::poll_error | posix::poll_hangup | posix::poll_invalid))
                            ? -error::broken_pipe
                            : __write_pipe(__in_fd, in_data + in_off, in_len - in_off);
        if ( k > 0 ) {
          in_off += static_cast<usize>(k);
          if ( in_off >= in_len ) {
            __close_fd(__in_fd);      // all input sent -> EOF for the child's stdin
            stdin_open = false;
          }
        } else if ( k != -error::interrupted && k != -error::try_again ) {
          __close_fd(__in_fd);      // EPIPE etc: child closed its stdin
          stdin_open = false;
        }
      }
    }

    r.status = wait();
    return r;
  }
};

// seed
inline child_spec
proc(const char *path)
{
  child_spec s;
  s.path = path;
  return s;
}

template<is_string T>
inline child_spec
proc(const T &path)
{
  child_spec s;
  s.path = path.c_str();
  return s;
}

inline auto
arg(micron::string a)
{
  return [a = micron::move(a)](child_spec s) -> child_spec {
    s.argv.push_back(a);
    return s;
  };
}

template<typename... A>
inline auto
args(A... a)
{
  return [... values = micron::string(a)](child_spec s) -> child_spec {
    (s.argv.push_back(values), ...);
    return s;
  };
}

inline auto
env(micron::string k, micron::string v)
{
  return [k = micron::move(k), v = micron::move(v)](child_spec s) mutable -> child_spec {
    micron::string kv = k;
    kv += '=';
    kv += v;
    s.env.push_back(micron::move(kv));
    return s;
  };
}

inline auto
clear_env()
{
  return [](child_spec s) -> child_spec {
    s.env_inherit = false;
    return s;
  };
}

inline auto
cwd(micron::string p)
{
  return [p = micron::move(p)](child_spec s) mutable -> child_spec {
    s.cwd = p.c_str();
    return s;
  };
}

inline auto
pipe_stdin()
{
  return [](child_spec s) -> child_spec {
    s.in.kind = redirect::pipe;
    return s;
  };
}

inline auto
pipe_stdout()
{
  return [](child_spec s) -> child_spec {
    s.out.kind = redirect::pipe;
    return s;
  };
}

inline auto
pipe_stderr()
{
  return [](child_spec s) -> child_spec {
    s.err.kind = redirect::pipe;
    return s;
  };
}

inline auto
null_stdin()
{
  return [](child_spec s) -> child_spec {
    s.in.kind = redirect::null;
    return s;
  };
}

inline auto
null_stdout()
{
  return [](child_spec s) -> child_spec {
    s.out.kind = redirect::null;
    return s;
  };
}

inline auto
null_stderr()
{
  return [](child_spec s) -> child_spec {
    s.err.kind = redirect::null;
    return s;
  };
}

inline auto
stdin_from(int fd)
{
  return [fd](child_spec s) -> child_spec {
    s.in.kind = redirect::to_fd;
    s.in.fd = fd;
    return s;
  };
}

inline auto
stdout_to(int fd)
{
  return [fd](child_spec s) -> child_spec {
    s.out.kind = redirect::to_fd;
    s.out.fd = fd;
    return s;
  };
}

inline auto
stderr_to(int fd)
{
  return [fd](child_spec s) -> child_spec {
    s.err.kind = redirect::to_fd;
    s.err.fd = fd;
    return s;
  };
}

inline auto
merge_stderr()
{
  return [](child_spec s) -> child_spec {
    s.merge_stderr = true;
    return s;
  };
}

inline auto
new_session()
{
  return [](child_spec s) -> child_spec {
    s.new_session = true;
    return s;
  };
}

inline auto
with_limits(const posix::limits_t &l)
{
  return [l](child_spec s) -> child_spec {
    s.lims = l;
    s.has_lims = true;
    return s;
  };
}

inline auto
with_caps(const ucap_set_t &c)
{
  return [c](child_spec s) -> child_spec {
    s.caps = c;
    s.has_caps = true;
    return s;
  };
}

struct spawn_fn {

  static posix::spawn_action
  __dup2(int src, int dst) noexcept
  {
    posix::spawn_action a{};
    a.type = posix::SPAWN_ACTION_DUP2;
    a.fd = src;
    a.newfd = dst;
    return a;
  }

  static posix::spawn_action
  __open(const char *path, int oflag, int target) noexcept
  {
    posix::spawn_action a{};
    a.type = posix::SPAWN_ACTION_OPEN;
    a.fd = target;
    a.path = path;
    a.oflag = oflag;
    a.mode = 0;
    return a;
  }

  static int
  __pipe(int (&fds)[2]) noexcept
  {
    int r = micron::pipe2(fds, posix::o_cloexec);
    if ( r < 0 ) return r;
    for ( auto &fd : fds ) {
      if ( fd >= 3 ) continue;
      const int high = __impl::__dup_cloexec(fd, 3);
      if ( high < 0 ) {
        micron::close(fds[0]);
        micron::close(fds[1]);
        fds[0] = fds[1] = -1;
        return high;
      }
      micron::close(fd);
      fd = high;
    }
    return 0;
  }

  option<child, spawn_error>
  operator()(child_spec spec) const
  {
    micron::vector<char *> argv;
    argv.push_back(const_cast<char *>(spec.path.c_str()));
    for ( usize i = 0; i < spec.argv.size(); ++i ) argv.push_back(const_cast<char *>(spec.argv[i].c_str()));
    argv.push_back(nullptr);

    char *const *envp = environ;
    micron::vector<char *> envv;      // kept alive across the spawn() call
    if ( !(spec.env_inherit && spec.env.empty()) ) {
      if ( spec.env_inherit && environ )
        for ( char **e = environ; *e; ++e ) envv.push_back(*e);
      for ( const auto &entry : spec.env ) {
        char *value = const_cast<char *>(entry.c_str());
        usize key = 0;
        while ( value[key] && value[key] != '=' ) ++key;
        if ( !key || value[key] != '=' ) return option<child, spawn_error>{ spawn_error{ error::invalid_arg, spawn_error::spawn } };
        bool replaced = false;
        for ( auto &old : envv ) {
          usize j = 0;
          while ( j < key && old[j] == value[j] ) ++j;
          if ( j == key && old[j] == '=' ) {
            old = value;
            replaced = true;
          }
        }
        if ( !replaced ) envv.push_back(value);
      }
      envv.push_back(nullptr);
      envp = &envv[0];
    }

    stdio_spec *streams[] = { &spec.in, &spec.out, &spec.err };
    const int count = spec.merge_stderr ? 2 : 3;
    for ( int i = 0; i < count; ++i ) {
      if ( streams[i]->kind != redirect::to_fd ) continue;
      int r = posix::fcntl(streams[i]->fd, posix::f_getfd, 0);
      if ( r < 0 ) return option<child, spawn_error>{ spawn_error{ micron::syscall_errno(r), spawn_error::spawn } };
    }

    posix::spawn_action acts[8];
    int nact = 0;

    int in_pipe[2] = { -1, -1 };
    int out_pipe[2] = { -1, -1 };
    int err_pipe[2] = { -1, -1 };

    int saved[3] = { -1, -1, -1 };
    auto close_saved = [&]() noexcept {
      for ( int fd : saved )
        if ( fd >= 0 ) micron::close(fd);
    };

    auto close_all = [&]() noexcept {
      close_saved();
      if ( in_pipe[0] >= 0 ) micron::close(in_pipe[0]);
      if ( in_pipe[1] >= 0 ) micron::close(in_pipe[1]);
      if ( out_pipe[0] >= 0 ) micron::close(out_pipe[0]);
      if ( out_pipe[1] >= 0 ) micron::close(out_pipe[1]);
      if ( err_pipe[0] >= 0 ) micron::close(err_pipe[0]);
      if ( err_pipe[1] >= 0 ) micron::close(err_pipe[1]);
    };

    // Cross-redirections (e.g. swapping stdout and stderr) use the original descriptors.
    for ( int i = 0; i < count; ++i ) {
      auto &stream = *streams[i];
      if ( stream.kind != redirect::to_fd || stream.fd >= i || streams[stream.fd]->kind == redirect::inherit ) continue;
      saved[i] = __impl::__dup_cloexec(stream.fd, 3);
      if ( saved[i] < 0 ) {
        close_all();
        return option<child, spawn_error>{ spawn_error{ micron::syscall_errno(saved[i]), spawn_error::pipe } };
      }
      stream.fd = saved[i];
    }

    if ( spec.in.kind == redirect::pipe ) {
      int pr = __pipe(in_pipe);
      if ( pr < 0 ) {
        close_all();
        return option<child, spawn_error>{ spawn_error{ micron::syscall_errno(pr), spawn_error::pipe } };
      }
      acts[nact++] = __dup2(in_pipe[0], 0);
    } else if ( spec.in.kind == redirect::null ) {
      acts[nact++] = __open("/dev/null", posix::o_rdonly, 0);
    } else if ( spec.in.kind == redirect::to_fd ) {
      acts[nact++] = __dup2(spec.in.fd, 0);
    }

    if ( spec.out.kind == redirect::pipe ) {
      int pr = __pipe(out_pipe);
      if ( pr < 0 ) {
        close_all();
        return option<child, spawn_error>{ spawn_error{ micron::syscall_errno(pr), spawn_error::pipe } };
      }
      acts[nact++] = __dup2(out_pipe[1], 1);
    } else if ( spec.out.kind == redirect::null ) {
      acts[nact++] = __open("/dev/null", posix::o_wronly, 1);
    } else if ( spec.out.kind == redirect::to_fd ) {
      acts[nact++] = __dup2(spec.out.fd, 1);
    }

    if ( spec.merge_stderr ) {
      acts[nact++] = __dup2(1, 2);
    } else if ( spec.err.kind == redirect::pipe ) {
      int pr = __pipe(err_pipe);
      if ( pr < 0 ) {
        close_all();
        return option<child, spawn_error>{ spawn_error{ micron::syscall_errno(pr), spawn_error::pipe } };
      }
      acts[nact++] = __dup2(err_pipe[1], 2);
    } else if ( spec.err.kind == redirect::null ) {
      acts[nact++] = __open("/dev/null", posix::o_wronly, 2);
    } else if ( spec.err.kind == redirect::to_fd ) {
      acts[nact++] = __dup2(spec.err.fd, 2);
    }

    posix::spawn_file_actions_t fa{};
    fa.allocated = nact;
    fa.used = nact;
    fa.__actions = acts;

    posix::spawnattr_t attr;
    posix::spawnattr_init(attr);
    bool use_attr = false;
    if ( spec.new_session ) {
      attr.__flags |= posix_spawn_setsid;
      use_attr = true;
    }

    const posix::limits_t *limp = spec.has_lims ? &spec.lims : nullptr;
    const ucap_set_t *capp = spec.has_caps ? &spec.caps : nullptr;
    const char *cwdp = spec.cwd.empty() ? nullptr : spec.cwd.c_str();

    pid_t pid = -1;
    int rc = micron::spawn(pid, spec.path.c_str(), &argv[0], envp, nact ? &fa : nullptr, use_attr ? &attr : nullptr, cwdp, limp, capp);

    if ( rc != 0 ) {
      close_all();
      return option<child, spawn_error>{ spawn_error{ rc, spawn_error::spawn } };
    }

    close_saved();
    if ( in_pipe[0] >= 0 ) micron::close(in_pipe[0]);
    if ( out_pipe[1] >= 0 ) micron::close(out_pipe[1]);
    if ( err_pipe[1] >= 0 ) micron::close(err_pipe[1]);

    return option<child, spawn_error>{ child{ pid, in_pipe[1], out_pipe[0], err_pipe[0] } };
  }
};

inline constexpr spawn_fn launch{};

// option<child,E> -> option<exit_status,E>
inline auto
wait_for()
{
  return [](option<child, spawn_error> o) -> option<exit_status, spawn_error> {
    if ( o.is_first() ) {
      auto &c = o.template cast<child>();
      // The pipeline consumes the handle. Drain any output pipes concurrently, discarding the bytes.
      if ( c.stdout_fd() >= 0 || c.stderr_fd() >= 0 ) return option<exit_status, spawn_error>{ c.__communicate({}, false).status };
      return option<exit_status, spawn_error>{ c.wait() };
    }
    if ( o.is_second() ) return option<exit_status, spawn_error>{ o.template cast<spawn_error>() };
    return {};
  };
}

// option<child,E> -> option<comm_result,E>
inline auto
communicate_with(micron::string input = {})
{
  return [input = micron::move(input)](option<child, spawn_error> o) mutable -> option<comm_result, spawn_error> {
    if ( o.is_first() ) return option<comm_result, spawn_error>{ o.template cast<child>().communicate(input) };
    if ( o.is_second() ) return option<comm_result, spawn_error>{ o.template cast<spawn_error>() };
    return {};
  };
}

inline child
spawn_or_throw(child_spec spec)
{
  auto o = launch(micron::move(spec));
  if ( !o.is_first() ) exc<except::system_error>("micron::child failed to spawn");
  return micron::move(o.template cast<child>());
}

};      // namespace micron
