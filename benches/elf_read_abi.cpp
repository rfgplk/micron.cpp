//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../src/array.hpp"
#include "../src/elf.hpp"
#include "../src/io/console.hpp"
#include "../src/linux/elf/read.hpp"
#include "../src/linux/sys/time.hpp"

namespace
{
namespace e = micron::elf;
namespace r = e::read;

u64
now()
{
  micron::timespec_t t{};
  micron::clock_gettime(micron::clock_thread_cputime_id, t);
  return t.tv_sec * 1000000000ull + t.tv_nsec;
}

template<class Fn>
bool
measure(const char *name, u32 count, Fn fn)
{
  const auto expected = fn();
  if ( !expected ) return false;
  micron::io::print(name, " ", count, " ", expected);
  for ( u32 j = 0; j < 11; ++j ) {
    u64 sum = 0;
    const auto start = now();
    for ( u32 i = 0; i < count; ++i ) {
      asm volatile("" ::: "memory");
      sum += fn();
    }
    const auto elapsed = now() - start;
    if ( sum != count * expected || !elapsed ) return false;
    if ( j >= 2 ) micron::io::print(" ", elapsed);
  }
  micron::io::println("");
  return true;
}

u64
parse(const r::source &src)
{
  const auto opened = r::open_image(src);
  if ( opened.is_second() ) return 0;
  const auto &img = opened.cast<r::image>();
  const auto segs = r::walk_segments(img);
  const auto secs = r::walk_sections(img);
  const auto dyn = r::read_dynamic(img, segs, secs);
  const auto syms = r::walk_symbols(img, secs);
  u64 count = segs.size() + secs.size() + dyn.entries.size() + dyn.needed.size() + syms.size();
  for ( const auto &sec : secs ) {
    switch ( sec.type ) {
    case e::sht_rel:
    case e::sht_rela:
      count += r::walk_relocs(img, sec).size();
      break;
    case e::sht_relr:
      count += r::walk_relr(img, sec).at.size();
      break;
    case e::sht_gnu_versym:
      count += r::read_versym(img, sec).size();
      break;
    case e::sht_gnu_verdef:
      count += r::read_verdef(img, secs, sec).size();
      break;
    case e::sht_gnu_verneed:
      count += r::read_verneed(img, secs, sec).size();
      break;
    }
  }
  return count;
}

u64
relative()
{
  constexpr usize n = 1 + e::native_traits::relr_bits;
  micron::array<e::nword_t, n> data{};
  micron::array<e::nword_t, 2> entries{};
  entries[0] = 0;
  entries[1] = ~e::nword_t{ 0 };
  e::module_t m{};
  m.load_base = reinterpret_cast<u8 *>(data.data());
  m.dyn.relr = entries.data();
  m.dyn.relrsz = entries.size() * sizeof(e::nword_t);
  e::__apply_relr(m);
  usize correct = 0;
  for ( auto x : data ) correct += x == reinterpret_cast<uintptr_t>(m.load_base);
  return correct == n ? n : 0;
}
}      // namespace

int
main()
{
  const auto a = r::source::open("/bin/ls");
  const auto b = r::source::open("/bin/true");
  if ( a.is_second() || b.is_second() ) return 1;
  return !(measure("ls", 128, [&] { return parse(a.cast<r::source>()); })
           && measure("true", 256, [&] { return parse(b.cast<r::source>()); }) && measure("relr", 16384, relative));
}
