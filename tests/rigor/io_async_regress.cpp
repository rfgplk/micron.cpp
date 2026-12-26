//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_ABC_MT 1

#include "../../src/io/coroutine/coro_io.hpp"
#include "../../src/io/file.hpp"
#include "../../src/io/flash.hpp"
#include "../snowball/snowball.hpp"

namespace mio = micron::io;
namespace mf = mio::flash;
namespace cio = mio::coro;
namespace co = micron::coro;
namespace px = micron::posix;

static constinit mio::stream<32, 8, true> startup;

static mio::path_t
temp_path(const char *suffix)
{
  mio::path_t p("/tmp/micron_io_async_regress_");
  for ( i32 n = px::getpid(); n; n /= 10 ) p += static_cast<char>('0' + n % 10);
  p += suffix;
  return p;
}

static void
stream_checks()
{
  sb::test_case("bounded stream transfers and hooks");
  micron::ptr<micron::buffer> backing(4096);
  mio::stream_view<65536> v(backing);
  sb::require(v.max_size() == backing->size());
  v << micron::string("abc");
  sb::require(v.full(__SIZE_MAX__));
  v.clear();
  sb::require((*backing)[0] == 0);

  usize calls = 0;
  auto hook = [&](byte *, usize) { ++calls; };
  startup.set_intercept(hook);
  byte input[4]{ 11, 12, 13, 14 };
  byte *ptr = input;
  startup.append(ptr, 4);
  sb::require(startup.size() == 4 && startup[3] == 14 && calls == 1);
  startup.encode_inplace([](byte *, usize cap, const byte *, usize) { return cap + 1; });
  sb::require(startup.size() == 4 && startup[1] == 12);
  startup.clear_intercept();

  mio::stream<8> src;
  mio::stream<2> dst;
  src.append(input, 4);
  mio::pipe(src, dst);
  sb::require(src.size() == 2 && dst.size() == 2 && src[0] == 13 && dst[1] == 12);
  sb::require(src.drain_to(px::invalid_fd) == -micron::error::bad_file_number && src.size() == 2);
  const auto path = temp_path(".stream");
  mio::file file(path, mio::modes::readwritecreate);
  sb::require(file.size() == 0);
  src >> file;
  sb::require(src.empty() && file.size() == 2);
  sb::require(dst.flush_to(file).written == 2 && file.size() == 4 && dst.size() == 2);
  file.seek(0);
  sb::require(src.fill_from(file) == 4 && src[0] == 13 && src[3] == 12);
  sb::require(mio::unlink(path) == 0);
  sb::end_test_case();
}

static void
pipe_checks()
{
  sb::test_case("pipe progress survives EAGAIN and a short final read reports EOF");
  mio::upipe p(true);
  sb::require(p.set_nonblocking() == 0);
  byte b = 0;
  sb::require(!p.read_bytes(&b, 0).eof && !p.peek(b));
  byte payload[]{ 21, 22, 23 };
  sb::require(p.write_bytes(payload, 3).bytes == 3);
  sb::require(p.peek(b) && b == 21 && p.peek(b) && b == 21);
  byte back[8]{};
  const auto partial = p.read_bytes(back, 8);
  sb::require(!partial.ok && !partial.eof && partial.bytes == 3 && back[0] == 21 && back[2] == 23);
  // FreeBSD grows pipes dynamically. Exercise the unwritten suffix
  // without assuming a kernel-specific capacity or a particular page size.
  constexpr usize n = 1u << 20;
  micron::buffer body(n);
  for ( usize i = 0; i < n; ++i ) body[i] = static_cast<byte>(i * 13 + 19);
  mio::stream<n, 4096> s;
  s.append(body.begin(), n);
  micron::buffer got(n);
  usize read = 0;
  while ( !s.empty() ) {
    p << s;
    const usize sent = n - static_cast<usize>(s.size()) - read;
    sb::require(sent > 0 && sent <= n - read);
    if ( !read ) sb::require(!s.empty());
    if ( !s.empty() ) {
      sb::require(s[0] == body[read + sent]);
      sb::require(s.drain_to(p.write_fd()) == -micron::error::try_again);
    }
    sb::require(p.read_bytes(got.begin() + read, sent).bytes == sent);
    read += sent;
  }
  sb::require(read == n);
  for ( usize i = 0; i < n; ++i ) sb::require(got[i] == body[i]);
  sb::require(p.write_bytes(payload, 1).bytes == 1);
  p.close_write();
  const auto last = p.read_bytes(back, 8);
  sb::require(last.ok && last.bytes == 1 && last.eof && back[0] == payload[0]);
  sb::require(p.set_write_nonblocking() == -micron::error::bad_file_number);
  p.close_read();
  sb::require(p.set_read_nonblocking() == -micron::error::bad_file_number && p.dup_read_to(0) == -micron::error::bad_file_number);
  mio::npipe fifo(micron::string(temp_path(".fifo")));
  sb::require(fifo.set_nonblocking() == 0);
  sb::require(fifo.write(payload, 3).bytes == 3);
  const auto part = fifo.read(back, 8);
  sb::require(!part.ok && part.bytes == 3 && !part.eof);
  micron::wstr wide;
  const wchar_t text[]{ 'a', 'b', 'c' };
  sb::require(fifo.write(reinterpret_cast<const byte *>(text), sizeof(text)).bytes == sizeof(text));
  sb::require(fifo.read_all(wide, 1) == sizeof(text) && wide.size() == 3 && wide[2] == 'c');
  sb::end_test_case();

  sb::test_case("FIFO cleanup leaves replacement paths intact");
  const auto replaced = temp_path(".replaced");
  {
    mio::npipe first{ micron::string(replaced) };
    mio::npipe owner(micron::move(first));
    sb::require(mio::unlink(replaced) == 0);
    sb::require(mio::write_file(replaced, micron::string("keep")) == 4);
  }
  sb::require(mio::file_size(replaced) == 4 && mio::unlink(replaced) == 0);
  {
    mio::npipe first{ micron::string(replaced) };
    sb::require(mio::unlink(replaced) == 0);
    sb::require(micron::mkfifo(replaced.c_str(), 0600) == 0);
  }
  sb::require(px::is_fifo(replaced.c_str()) && mio::unlink(replaced) == 0);
  sb::end_test_case();
}

static void
aio_checks(mf::engine &eng)
{
  const auto src = temp_path(".source");
  const auto link = temp_path(".alias");
  const auto dst = temp_path(".dest");
  constexpr usize body_len = 65537;      // exceeds a 64 KiB initial buffer on arm64
  const micron::string body(body_len, 'q');
  sb::require(mio::write_file(src, body) == body_len);
  sb::require(mio::hardlink(src, link) == 0);
  sb::require(mio::write_file(dst, micron::string(body_len * 2, 't')) == body_len * 2);

  sb::test_case("flash copy and modify preserve unrelated bytes");
  sb::require(mf::copy(src, link, eng) == -micron::error::invalid_arg);
  sb::require(mf::file_size(src, eng) == body_len);
  sb::require(mf::copy(src, dst, eng) == body_len && mf::file_size(dst, eng) == body_len);
  {
    auto f = mf::open_file(dst, mio::modes::appendread, {}, eng);
    sb::require(f.modify([](micron::string) { return micron::string("bad"); }) == -micron::error::invalid_arg);
    sb::require(f.size() == body_len);
  }
  {
    auto f = mf::open_file(dst, mio::modes::readwrite, {}, eng);
    f.seek(30);
    sb::require(f.modify([](micron::string in) { return in.size() == body_len ? micron::string("full") : micron::string("short"); }) == 4);
    sb::require(f.size() == 4);
  }
  micron::sstr<4> fixed;
  sb::require(mf::read_file(dst, fixed, eng) == -micron::error::file_too_big);
  micron::vector<mio::path_t> paths;
  paths.push_back(dst);
  auto short_batch = mf::read_files<micron::sstr<4>>(paths, eng);
  sb::require(short_batch.size() == 1 && !short_batch[0].is_first());
  auto buf_batch = mf::read_files<micron::buffer>(paths, eng);
  sb::require(buf_batch.size() == 1 && buf_batch[0].is_first() && buf_batch[0].cast<micron::buffer>()[3] == 'l');
  {
    auto f = mf::open_file(dst, mio::modes::readwrite, {}, eng);
    const char raw[]{ 'a', 'b', 'c' };
    sb::require(f.write(raw) == 3 && f.write("a\0b") == 3);
    sb::require(f.write(static_cast<const char *>(nullptr)) == -micron::error::invalid_arg);
  }
  sb::end_test_case();

  sb::test_case("queued completions survive synchronous work and engine reuse");
  {
    auto f = mf::open_file(src, mio::modes::read, {}, eng);
    byte b = 0;
    sb::require(mf::queue_read(eng, f.raw_fd(), &b, 1, 0, 937u) == 0);
    sb::require(mf::submit_wait(eng, 1) >= 0);
    sb::require(f.size() == body_len);
    mf::completion c{};
    sb::require(mf::reap(eng, c) && c.user_data == 937u && c.res == 1 && b == 'q');
    sb::require(mf::queue_read(eng, f.raw_fd(), &b, 1, 0, 938u) == 0 && eng.submit() == 1);
    eng.shutdown();
    sb::require(!eng.live() && eng.submit() == -micron::error::bad_syscall);
    sb::require(eng.init({ 1 }) == 0 && !mf::reap(eng, c));
    sb::require(mf::queue_read(eng, f.raw_fd(), &b, 1, 0, 939u) == 0);
    sb::require(mf::queue_read(eng, f.raw_fd(), &b, 1, 0, 940u) == -micron::error::try_again);
    sb::require(eng.submit() == 1 && mf::wait(eng, c) == 0 && c.user_data == 939u && c.res == 1);
  }
  sb::end_test_case();

  sb::test_case("coroutine file reads grow buffers and retain long paths");
  co::start_coroutine_runtime(2);
  {
    mio::upipe pipe(true);
    byte payload[]{ 21, 22 };
    sb::require(co::sync_wait(cio::write_all(pipe, payload, 2)) == 2);
    byte b{};
    sb::require(pipe.peek(b) && b == 21);
    sb::require(co::sync_wait(cio::read_some(pipe, &b, 1)) == 1 && b == 21);
    sb::require(co::sync_wait(cio::read_some(pipe, &b, 1)) == 1 && b == 22);
    auto path = temp_path("_");
    for ( usize i = 0; i < 145; ++i ) path += 'a';
    sb::require(mio::hardlink(src, path) == 0);
    auto f = co::sync_wait(cio::open_file(path));
    sb::require(f.valid() && f.as_path() == path);
    micron::buffer target(1);
    sb::require(target.size() < body.size());
    sb::require(co::sync_wait(cio::read_file(path, target)) == body_len);
    sb::require(target.size() >= body.size() && target[body_len - 1] == 'q');
    auto result = co::sync_wait(cio::read_file<micron::buffer>(path));
    sb::require(result.is_first() && result.cast<micron::buffer>()[body_len - 1] == 'q');
    sb::require(co::sync_wait(cio::read_file(dst, fixed)) == -micron::error::file_too_big);
    sb::require(co::sync_wait(cio::copy(src, link)) == -micron::error::invalid_arg);
    sb::require(co::sync_wait(cio::file_size(src)) == body_len);
    const char raw[]{ 'x', 'y', 'z' };
    sb::require(co::sync_wait(cio::write_file(dst, raw)) == 3 && mio::file_size(dst) == 3);
    sb::require(co::sync_wait(cio::write_file(dst, "ok")) == 2 && mio::file_size(dst) == 2);
    sb::require(mio::unlink(path) == 0);
  }
  co::stop_coroutine_runtime();
  sb::end_test_case();
  sb::require(mio::unlink(src) == 0 && mio::unlink(link) == 0 && mio::unlink(dst) == 0);
}

int
main()
{
  stream_checks();
  pipe_checks();
  mf::engine eng;
  sb::require(eng.init() == 0 && mf::available(eng));
  aio_checks(eng);
  return 1;
}
