//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../src/io/console.hpp"
#include "../src/linux/sys/time.hpp"
#include "../src/macho.hpp"
#include "../src/winpe.hpp"
#include "../tests/support/object_samples.hpp"

namespace
{
using micron::object_file::view;

constexpr u32 entries = 4096;
constexpr u32 measurements = 9;

micron::vector<u8>
large_object(bool mach, bool big = false)
{
  const u32 text = mach ? 208 : 60, rel = text + entries * 8, sym = rel + entries * (mach ? 8 : 10);
  const u32 names = sym + entries * (mach ? 16 : 18), pool = entries * 16 + 4;
  micron::vector<u8> b(names + pool);
  const auto put = [&](u32 pos, u64 value, u32 width = 4) {
    for ( u32 j = 0; j < width; ++j ) b[pos + j] = static_cast<u8>(value >> (8 * (big ? width - 1 - j : j)));
  };
  if ( mach ) {
    put(0, 0xfeedfacf);
    put(4, big ? 0x1000012 : 0x1000007);
    put(12, 1);
    put(16, 2);
    put(20, 176);
    put(32, 25);
    put(36, 152);
    put(64, entries * 8, 8);
    put(72, text, 8);
    put(80, entries * 8, 8);
    put(96, 1);
    micron::bytecpy(b.data() + 104, "__text", 6);
    micron::bytecpy(b.data() + 120, "__TEXT", 6);
    put(144, entries * 8, 8);
    put(152, text);
    put(160, rel);
    put(164, entries);
    put(168, 0x80000400);
    put(184, 2);
    put(188, 24);
    put(192, sym);
    put(196, entries);
    put(200, names);
    put(204, pool);
  } else {
    put(0, 0x8664, 2);
    put(2, 1, 2);
    put(8, sym);
    put(12, entries);
    micron::bytecpy(b.data() + 20, ".text", 5);
    put(36, entries * 8);
    put(40, text);
    put(44, rel);
    put(52, entries, 2);
    put(56, 0x60000020);
    put(names, pool);
  }
  for ( u32 i = 0; i < entries; ++i ) {
    const u32 name = 4 + i * 16, item = sym + i * (mach ? 16 : 18), r = rel + i * (mach ? 8 : 10);
    micron::bytecpy(b.data() + names + name, "function_", 9);
    for ( u32 j = 0; j < 4; ++j ) b[names + name + 9 + j] = "0123456789abcdef"[(i >> (12 - j * 4)) & 15];
    put(r, i * 8);
    if ( mach ) {
      put(r + 4, big ? (i << 8) | 0x70 : i | 0x0e000000);
      put(item, name);
      b[item + 4] = 15;
      b[item + 5] = 1;
      put(item + 8, i * 8, 8);
    } else {
      put(r + 4, i);
      put(r + 8, 1, 2);
      put(item + 4, name);
      put(item + 8, i * 8);
      put(item + 12, 1, 2);
      put(item + 14, 0x20, 2);
      b[item + 16] = 2;
    }
  }
  return b;
}

u64
now()
{
  micron::timespec_t t{};
  micron::clock_gettime(micron::clock_thread_cputime_id, t);
  return t.tv_sec * 1000000000ull + t.tv_nsec;
}

template<typename Fn>
bool
measure(const char *label, view bytes, Fn parse, u32 repeats = 512)
{
  const u64 expected = parse(bytes);
  if ( !expected ) {
    micron::console("invalid input ", label);
    return false;
  }
  micron::array<u64, measurements> times{};
  for ( u32 batch = 0; batch < measurements + 2; ++batch ) {
    u64 sum = 0;
    const u64 start = now();
    for ( u32 i = 0; i < repeats; ++i ) {
      asm volatile("" ::: "memory");
      sum += parse(bytes);
    }
    const u64 end = now();
    if ( sum != expected * repeats || end <= start ) return false;
    if ( batch >= 2 ) times[batch - 2] = end - start;
  }
  micron::io::print(label, " ", bytes.len, " ", repeats, " ", expected);
  for ( const auto t : times ) micron::io::print(" ", t);
  micron::io::println("");
  return true;
}

template<typename Image>
u64
count(const Image &img)
{
  u64 result = 1 + img.sections.size() + img.relocations.size() + img.symbols.size() + img.exports.size() + img.imports.size();
  if ( !img.symbols.empty() ) result += img.symbols.back().value + img.symbols.back().name.len;
  if ( !img.relocations.empty() ) result += img.relocations.back().index + img.relocations.back().address;
  return result;
}

u64
mach_image(view data)
{
  auto result = micron::macho::open_image(data);
  if ( result.is_second() ) return 0;
  const auto &img = result.cast<micron::macho::image>();
  return count(img) + img.entry + img.commands.size() + img.bindings.size() + img.fixups.size() + img.rebases.size() + img.functions.size()
         + img.optimizations.size() + img.hint_arguments.size() + img.split_references.size() + img.variants.size()
         + img.variant_fixups.size();
}

u64
pe_image(view data)
{
  auto result = micron::winpe::open_image(data);
  if ( result.is_second() ) return 0;
  const auto &img = result.cast<micron::winpe::image>();
  return count(img) + img.opt.image_base + img.directories.size() + img.bases.size() + img.resources.size() + img.certificates.size()
         + img.callbacks.size() + img.directives.size() + img.frames.size() + img.handlers.size() + img.managed_sections.size();
}

u64
universal(view data)
{
  auto result = micron::macho::architectures(data);
  if ( result.is_second() ) return 0;
  u64 total = 0;
  for ( const auto &arch : result.cast<micron::vector<micron::macho::architecture>>() ) {
    auto part = micron::macho::open_slice(data, arch);
    if ( part.is_second() ) return 0;
    total += count(part.cast<micron::macho::image>());
  }
  return total;
}

u64
library(view data)
{
  auto result = micron::winpe::open_archive(data);
  if ( result.is_second() ) return 0;
  const auto &lib = result.cast<micron::winpe::archive>();
  u64 total = lib.symbols.size();
  for ( const auto &member : lib.members ) {
    if ( member.special ) continue;
    const u64 records = pe_image(member.bytes);
    if ( !records ) return 0;
    total += records;
  }
  return total;
}

u64
recognize(view v)
{
  return static_cast<u64>(micron::macho::identify(v)) + static_cast<u64>(micron::winpe::identify(v));
}

u64
reject(view v)
{
  return micron::macho::open_image(v).is_second() && micron::winpe::open_image(v).is_second();
}

}      // namespace

int
main()
{
  const auto mac = large_object(true), ppc = large_object(true, true), obj = large_object(false);
  return !(
      measure("identify_mach", { mac.data(), mac.size() }, recognize, 65536)
      && measure("identify_coff", { obj.data(), obj.size() }, recognize, 65536) && measure("short_header", { mac.data(), 16 }, reject)
      && measure("macho32", samples::macho(false, false).bytes(), mach_image)
      && measure("macho64", samples::macho(true, false).bytes(), mach_image)
      && measure("macho_linkedit", samples::linkedit().bytes(), mach_image)
      && measure("macho_chained", samples::macho(true, false, true).bytes(), mach_image)
      && measure("macho_zlib", samples::compressed().bytes(), mach_image)
      && measure("macho32_be", samples::macho(false, true).bytes(), mach_image)
      && measure("macho64_be", samples::macho(true, true).bytes(), mach_image) && measure("fat32", samples::fat(false).bytes(), universal)
      && measure("fat64", samples::fat(true).bytes(), universal) && measure("pe32", samples::pe(false).bytes(), pe_image)
      && measure("pe32plus", samples::pe(true).bytes(), pe_image) && measure("coff_metadata", samples::object_metadata().bytes(), pe_image)
      && measure("coff", samples::coff(false).bytes(), pe_image) && measure("bigobj", samples::coff(true).bytes(), pe_image)
      && measure("archive", samples::library().bytes(), library) && measure("macho64_large", { mac.data(), mac.size() }, mach_image, 16)
      && measure("macho64_be_large", { ppc.data(), ppc.size() }, mach_image, 16)
      && measure("coff_large", { obj.data(), obj.size() }, pe_image, 16));
}
