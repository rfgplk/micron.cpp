//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/io/canonical.hpp"
#include "../../src/io/filesystem.hpp"
#include "../../src/io/graph.hpp"
#include "../../src/io/os/block.hpp"
#include "../../src/io/os/term.hpp"
#include "../../src/io/os/volatile.hpp"
#include "../../src/bsd/sys/system.hpp"
#include "../../src/string/conversions/chars.hpp"
#include "../snowball/snowball.hpp"

namespace mio = micron::io;
namespace px = micron::posix;

static_assert(mio::diocgsectorsize == 0x40046480u && mio::diocgmediasize == 0x40086481u);
static_assert(mio::diocgdelete == 0x80106488u && mio::diocgflush == 0x20006487u);
static_assert(sizeof(px::termios_t) == 44 && px::tiocgeta == 0x402c7413u && px::tiocseta == 0x802c7414u);
static_assert(!mio::__mode_serviceable(mio::rw, mio::ap));
static_assert(!mio::__mode_serviceable(mio::ap, mio::ar));

int
main()
{
  sb::test_case("overlapping frame and graph length checks");
  namespace canonical = mio::serialize::canonical;
  byte frame[48]{};
  for ( usize i = 0; i < 32; ++i ) frame[i] = static_cast<byte>(i + 1);
  sb::require(canonical::frame_bytes(frame, sizeof(frame), frame, 32) == 48);
  canonical::byte_view payload;
  sb::require(canonical::unframe_bytes(frame, sizeof(frame), payload) == 48 && payload.size == 32);
  for ( usize i = 0; i < 32; ++i ) sb::require(payload.data[i] == i + 1);
  const char mm[] = "1 2 1\n2 1 1\n";
  const char dimacs[] = "p edge 2 1\n";
  sb::require(mio::graph::parse_matrix_market(mm, sizeof(mm) - 1).status.code == mio::graph::parse_code::corrupt);
  sb::require(mio::graph::parse_dimacs(dimacs, sizeof(dimacs) - 1).status.code == mio::graph::parse_code::truncated);
  sb::require(mio::graph::parse_binary(nullptr, 44).status.code == mio::graph::parse_code::corrupt);

  sb::test_case("path components and exact-fit realpath");
  sb::require(mio::path("///a////b///").get() == "/a/b");
  sb::require(mio::path("/a").relative_to("///a//b/") == "..");
  sb::require(mio::path("/ab/a").relative_to("/abc") == "../ab/a");
  sb::require(mio::path("/ab/a").relative_to("/ab/a//") == ".");
  sb::require(mio::path(".hidden.txt").extension() == ".txt");
  sb::require(mio::path("/a").join("//b///c/") == "/b/c");
  px::termios_t term{};
  term.c_lflag = 42;
  sb::require(px::terminal_getattr<-1>(term) == -micron::error::bad_file_number && term.c_lflag == 42);

  sb::test_case("memfd size, positioned I/O and independent clones");
  mio::volatile_t v("micron_abi");
  sb::require(v.size() == 0);
  micron::vector<u32> words;
  words.push_back(0x44332211u);
  words.push_back(0xaabbccddu);
  sb::require(v.write_all(words) == 8 && v.size() == 8);
  sb::require(v.pwrite(words, 4, 8) == 4 && v.size() == 12);
  sb::require(v.pwrite(words, 9, 0) == -micron::error::invalid_arg);
  const char raw[]{ 'x', 'y' };
  const char *literal = "read only";
  sb::require(v.pwrite(raw, 3, 0) == -micron::error::invalid_arg);
  sb::require(v.pread(literal, 1, 0) == -micron::error::invalid_arg);
  u32 first{};
  u32 *const destination = &first;
  sb::require(v.pread(destination, sizeof(first), 0) == sizeof(first) && first == words[0]);
  sb::require(v.seek_end(-__INT64_MAX__ - 1) == -micron::error::overflow);
  v = v.fd();
  sb::require(v.size() == 12);
  px::auto_fd alias(v.dup());
  v = alias.fd;
  sb::require(v.size() == 12);
  mio::volatile_t clone(v);
  sb::require(clone.size() == 12 && clone.tell() == 0 && v.tell() == 8);
  u32 readback[3]{};
  sb::require(clone.read_all(readback, sizeof(readback)) == 12);
  sb::require(readback[0] == words[0] && readback[1] == words[1] && readback[2] == words[0]);
  mio::volatile_t transfer("micron_copy");
  sb::require(transfer.size() == 0 && v.copy_to(transfer, 4, 4, 0) == 4);
  sb::require(transfer.size() == 4 && transfer.tell() == 0 && v.tell() == 8);
  sb::require(transfer.read_all(readback, 4) == 4 && readback[0] == words[1]);
  sb::require(transfer.copy_from(v, 4) == 4 && transfer.size() == 8);
  sb::require(transfer.tell() == 8 && v.tell() == 12);
  px::off64_t at = 0;
  sb::require(transfer.sendfile_from(v.fd(), 4, &at) == 4 && at == 4);
  sb::require(transfer.size() == 12 && v.tell() == 12);
  transfer.rewind();
  sb::require(transfer.read_all(readback, sizeof(readback)) == 12);
  sb::require(readback[0] == words[1] && readback[1] == words[0] && readback[2] == words[0]);
  sb::require(v.clear() == 0 && v.size() == 0 && clone.size() == 12);
  micron::sstr<16> contents("text"), result;
  v << contents;
  v >> result;
  sb::require(result == "text" && v.size() == 4);
  v.close();
  sb::require(v.sendfile_to(transfer.fd(), 1) == -micron::error::bad_file_number);
  sb::require(v.sendfile_all_to(transfer.fd()) == -micron::error::bad_file_number);
  sb::require(v.sendfile_from(transfer.fd(), 1) == -micron::error::bad_file_number);
  sb::require(v.write_all(contents) == -micron::error::bad_file_number);

  sb::test_case("directory cursor and filesystem handles");
  char suffix[16]{};
  (void)micron::to_chars(suffix, sizeof(suffix) - 1, px::getpid());
  mio::path_t name("/tmp/micron_io_filesystem_abi_");
  name += mio::path_t(suffix);
  sb::require(mio::mkdir(name, 0700), 0);
  char resolved[px::path_max]{};
  const max_t length = mio::__realpath_into(name.c_str(), resolved, sizeof(resolved));
  sb::require(length > 0 && static_cast<usize>(length) < sizeof(resolved) - 1);
  char exact_fit[px::path_max]{};
  exact_fit[length + 1] = '!';
  sb::require(mio::realpath_into(name.c_str(), exact_fit, length + 1) == exact_fit);
  for ( max_t i = 0; i < length; ++i ) sb::require(exact_fit[i] == resolved[i]);
  sb::require(!exact_fit[length] && exact_fit[length + 1] == '!');
  sb::require(mio::realpath_into(name.c_str(), exact_fit, length) == nullptr);
  mio::path base(name);
  auto a = base.join("a...b"), b = base.join("b"), c = base.join("c");
  sb::require(mio::write_file(a, "abcd") == 4);
  sb::require(mio::hardlink(a, b) == 0);
  sb::require(mio::copy(a, b) == -micron::error::invalid_arg && mio::file_size(a) == 4);
  sb::require(mio::copy(a, c) == 4 && mio::file_size(c) == 4);
  micron::sstr<4> exact;
  sb::require(mio::read_file(c, exact) == -micron::error::file_too_big);
  sb::require(mio::read_file<micron::sstr<4>>(a).is_second());
  sb::require(mio::read_file<micron::sstr<5>>(a).is_first());
  mio::dir d(name);
  sb::require(!d.next().at_end());
  sb::require(d.list().size() == 3 && !d.next().at_end());
  while ( !d.next().at_end() ) {
  }
  sb::require(d.list().size() == 3);
  mio::dir d2(d);
  sb::require(!d2.next().at_end());
  sb::require(base.files().size() == 3 && mio::ftw_files(mio::path(name)).size() == 3);
  sb::require(mio::dir::try_open(a.c_str()).raw_fd() == -micron::error::not_a_dir);
  mio::filesystem<mio::rwc> fs;
  micron::string s;
  sb::require(fs.read(a, s) == 4 && s == "abcd");
  fs.open(a, mio::rw);
  auto &append = fs.open(a, mio::ar);
  sb::require((append.get_status_flags() & px::o_append) != 0);
  append.close();
  sb::require(!fs.is_open(a) && fs.open(a, mio::rd).valid());
  sb::require(fs.copy(a, b) == -micron::error::invalid_arg && mio::file_size(b) == 4);
  mio::rooted_filesystem rooted(name);
  sb::require(!rooted.exists(a) && rooted.exists("a...b"));
  sb::require(rooted.open("b").is_cloexec());
  sb::require(!rooted.open("b", mio::rd, { .cloexec = false }).is_cloexec());
  sb::require(mio::unlink(a) == 0 && mio::unlink(b) == 0 && mio::unlink(c) == 0);
  sb::require(mio::rmdir(name) == 0);
  sb::print("io_filesystem_abi passed");
  return 1;
}
