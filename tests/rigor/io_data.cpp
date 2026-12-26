//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/io/bin.hpp"
#include "../../src/io/pecho.hpp"
#include "../../src/io/serial.hpp"
#include "../../src/io/stdin.hpp"
#include "../../src/io/term/ansi.hpp"
#include "../../src/io/uxin/uxin.hpp"
#include "../../src/io/uxin/virtual.hpp"
#include "../snowball/snowball.hpp"

namespace io = micron::io;
namespace px = micron::posix;
namespace ser = io::serialize;
namespace ux = micron::uxin;
using sb::require_true;

static void
test_print()
{
  io::stream<64, 8, true> stream;
  volatile int object = 0;
  volatile int *volatile address = &object;
  require_true(io::echon(stream, address) > 2);
  stream.clear();
  micron::string data;
  data.append("a\0b", 3);
  require_true(io::echo(stream, data) == 4 && stream[1] == 0 && stream[2] == 'b');
  require_true(io::echo(stream, L"ab") == 2 * sizeof(wchar_t) + 1);
  stream.clear();
  using namespace micron::ansi;
  require_true(io::echofn(stream, CSI[fill_rect], 65, 1, 2, 3, 4) == 14 && stream[12] == '$' && stream[13] == 'x');
  stream.clear();
  require_true(io::echofn(stream, CSI[sel_erase_rect], 1, 2, 3, 4) == 11 && stream[9] == '$' && stream[10] == '{');
  io::stream<4, 2, true> tiny;
  require_true(io::echo(tiny, "abcd") == -micron::error::no_space);
  require_true(io::echof(tiny, "x{}", 7) == -micron::error::no_space);
  require_true(io::echo(px::invalid_fd, "test") == -micron::error::bad_file_number);
  io::fd_sink<3> bad(px::invalid_fd);
  require_true(bad.put("abc", 3) == 3 && bad.put('d') == -micron::error::bad_file_number);
  require_true(bad.put("abc", 3) == -micron::error::bad_file_number);

  int pipe[2]{};
  require_true(px::pipe2(pipe, px::o_nonblock) == 0);
  io::flush();
  const auto saved = io::stdout;
  io::stdout = pipe[1];
  io::fwrite("one", 3, io::stdout);
  io::__shutdown_io_buffers();
  io::__shutdown_io_buffers();
  io::stdout = saved;
  char out[16]{};
  require_true(px::read(pipe[0], out, sizeof(out)) == 3 && out[2] == 'e');
  px::close(pipe[0]);
  px::close(pipe[1]);
}

static void
test_counts()
{
  int pipe[2]{};
  require_true(px::pipe2(pipe, 0) == 0);
  const u32 words[] = { 12, 34, 56, 78 };
  micron::vector<u32> v;
  v.reserve(4);
  require_true(io::write(pipe[1], words) == sizeof(words));
  require_true(io::read(px::fd_t{ pipe[0] }, v, sizeof(words)) == sizeof(words));
  require_true(v.size() == 4 && v[3] == 78);
  require_true(io::write(pipe[1], v, sizeof(words) + 1) == -micron::error::invalid_arg);
  require_true(io::write(px::fd_t{ pipe[1] }, v, sizeof(words)) == sizeof(words));
  require_true(io::read(pipe[0], v) == sizeof(words) && v.size() == 4);
  require_true(io::read(-1, v, sizeof(words)) == -micron::error::bad_file_number && v.size() == 4);
  require_true(io::fwrite(words, ~usize(0), px::fd_t{ pipe[1] }) == -micron::error::overflow);
  require_true(px::write(pipe[1], "xyz", 3) == 3);
  px::close(pipe[1]);
  micron::sstr<4> fixed("a");
  require_true(io::__read_from(fixed, pipe[0]) && fixed == "axy");
  char final{};
  require_true(px::read(pipe[0], &final, 1) == 1 && final == 'z');
  px::close(pipe[0]);
}

static void
test_frames(const char *path)
{
  byte buf[128]{};
  micron::string source("abcdef");
  const auto len = ser::framed_size(source);
  require_true(len == 22 && ser::frame_into(buf, len - 1, source) < 0);
  require_true(ser::frame_into(buf, sizeof(buf), source) == len);
  micron::sstr<4> short_string;
  require_true(ser::unframe_from(buf, len, short_string) < 0);
  micron::string decoded;
  for ( usize i = 4; i < 8; ++i ) {
    buf[i] ^= 0x80;
    require_true(ser::unframe_from(buf, len, decoded) < 0);
    buf[i] ^= 0x80;
  }
  for ( max_t n = 0; n < len; ++n ) require_true(ser::unframe_from(buf, n, decoded) < 0);
  require_true(ser::unframe_from(buf, len, decoded) == len && decoded == source);
  micron::wsstring<16> wide;
  require_true(ser::unframe_from(buf, len, wide) < 0);
  io::file file(path, io::rwc);
  require_true(ser::frame(file, source) == len && ser::frame(file, u32(42)) == 12);
  file.seek(0);
  require_true(ser::unframe(file, decoded) == len && file.tell() == len);
  u32 last{};
  require_true(ser::unframe(file, last) == 12 && last == 42);
}

static void
test_windows(const char *path)
{
  constexpr char bytes[] = "aaaaaabcdefabcdef";
  {
    io::file f(path, io::rwc);
    require_true(f.write(bytes) == sizeof(bytes) - 1);
  }
  for ( usize n = 1; n <= sizeof(bytes); ++n ) {
    io::binary<> reader(path, io::rw, n);
    require_true(reader.fill(0) > 0);
    auto copy = reader;
    require_true(copy.fill(6) > 0 && copy.read_u8(0) == 'b');
    require_true(reader.read_u8(0) == 'a');
    require_true(reader.search_file("abcdef").offset == 5);
    const auto matches = reader.find_all("aa");
    require_true(matches.size() == 3 && matches[0].offset == 0 && matches[1].offset == 2 && matches[2].offset == 4);
    const byte absent[] = { 0, 'a', 'a', 'a' };
    require_true(!reader.search_file(absent, sizeof(absent)));
    require_true(reader.count_byte_file('a') == 7 && reader.analyse_file().total_bytes == sizeof(bytes) - 1);
    require_true(reader.read_u8(0) == 'a' && reader.tell() == 0);
    require_true(reader.fill(-1) < 0 && !reader.buf_valid());
    byte readback[6]{};
    require_true(reader.read__buffered(readback, 6, 5) == 6 && readback[5] == 'f');
    require_true(reader.write_at("b", 1, 6) == 1 && !reader.buf_valid());
  }
}

static void
test_input()
{
  static_assert(ux::__ev_code_to_integral<char>(micron::key_leftbrace) == '[');
  static_assert(ux::__ev_code_to_integral<char>(micron::key_apostrophe) == '\'');
  static_assert(px::ui_set_evbit() == 0x20045564 && px::ui_set_keybit() == 0x20045565);
  static_assert(px::ui_dev_create() == 0x20005501 && px::ui_dev_setup() == 0x805c5503);
  u64 keys[16]{ 1ULL << 63, 1 };
  require_true(ux::__has_key_code(keys, 63) && ux::__has_key_code(keys, 64));
  require_true(!ux::__has_key_code(keys, -1) && !ux::__has_key_code(keys, 1024));
  require_true(!ux::__has_key_code(keys, 1) && !ux::__has_alnum_keys(keys));
  keys[0] = ~u64(0);
  require_true(ux::__has_alnum_keys(keys));
  ux::device_t dev;
  dev.bound_fd = -micron::error::no_entry;
  require_true(!ux::is_bound(dev));
  ux::set_keys(px::invalid_fd, micron::btn_left, micron::key_esc);
  require_true(errno == micron::error::bad_file_number);
  int pipe[2]{};
  require_true(px::pipe2(pipe, px::o_nonblock) == 0);
  dev.bound_fd = pipe[0];
  micron::vector<ux::input_t> inputs;
  inputs.push_back({ micron::move(dev), {} });
  auto packet = ux::prepare_generic_keyboard_us();
  const input_event ev{ {}, micron::ev_key, micron::key_kpdot, 1 };
  require_true(ux::poll_pack_once(inputs, packet) == 0 && inputs[0].history.size() == 0);
  require_true(px::write(pipe[1], &ev, sizeof(ev)) == sizeof(ev));
  require_true(ux::poll_pack_once(inputs, packet, packet) == 0 && inputs[0].history.size() == 1);
  require_true(px::write(pipe[1], &ev, sizeof(ev)) == sizeof(ev));
  px::close(pipe[1]);
  require_true(ux::poll_pack(inputs, packet) == -1 && inputs[0].history.size() == 2);
}

int
main()
{
  test_print();
  test_counts();
  test_input();
  const auto path = micron::format::format("/tmp/micron_io_data_{}", px::getpid());
  test_frames(path.c_str());
  test_windows(path.c_str());
  px::unlink(path.c_str());
  require_true(io::prune("///a////...///") == "/a/...");
  require_true(io::collapse("../../a/b/..") == "../../a");
  require_true(io::relative_to("/a", "/a/b/") == "..");
  require_true(!io::is_hidden("/dir/../"));
  return 1;
}
