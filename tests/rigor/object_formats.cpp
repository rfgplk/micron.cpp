//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/macho.hpp"
#include "../../src/winpe.hpp"
#include "../snowball/snowball.hpp"
#include "../support/object_samples.hpp"

namespace
{
using micron::object_file::equal;
using micron::object_file::view;
using sb::require_true;
namespace mo = micron::macho;
namespace pe = micron::winpe;

void
apple(bool wide, bool big)
{
  const auto file = samples::macho(wide, big);
  const auto parsed = mo::open_image(file.bytes());
  require_true(parsed.is_first());
  const auto &m = parsed.cast<mo::image>();
  require_true(m.hdr.big == big && m.hdr.wide == wide && m.entry == 0x10400 && m.has_entry);
  require_true(m.segments.size() == 1 && m.sections.size() == 1 && m.sections[0].instructions());
  require_true(equal(m.sections[0].name, "__text") && m.at_address(m.entry, 4).b(3) == 0xc3);
  require_true(m.symbols.size() == 1 && equal(m.symbols[0].name, "_start") && m.symbols[0].value == m.entry);
  require_true(m.relocations.size() == 1 && m.relocations[0].length == 2 && m.relocations[0].external);
  require_true(m.indirect.size() == 1 && !m.indirect[0]);
  require_true(m.exports.size() == 1 && equal(m.name(m.exports[0]), "_start") && m.exports[0].address == m.entry);
  require_true(m.bindings.size() == 1 && equal(m.bindings[0].name, "_puts") && m.bindings[0].address == 0x10608);
  require_true(m.rebases.size() == 1 && m.rebases[0].address == 0x10600);
  require_true(m.tools.size() == 1 && m.tools[0].tool == 3 && m.platform == 1 && m.uuid.len == 16);
  require_true(m.functions.size() == 2 && m.functions[1] == m.entry + 2);
  require_true(m.data_in_code.size() == 1 && m.data_in_code[0].length == 2);
  require_true(m.signatures.size() == 1 && m.signatures[0].magic == 0xfade0c02);
  if ( wide && !big ) {
    const auto file2 = samples::macho(true, false, true);
    auto r = mo::open_image(file2.bytes());
    require_true(r.is_first());
    const auto &c = r.cast<mo::image>();
    require_true(c.imports.size() == 1 && c.imports[0].ordinal == 1 && equal(c.imports[0].name, "_puts"));
    require_true(c.fixups.size() == 1 && c.fixups[0].bind && c.fixups[0].address == 0x10600);
    require_true(c.exports.size() == 1 && c.bindings.empty() && c.rebases.empty());
  }
  require_true(mo::open_image(file.bytes(), { .records = 1 }).is_second());
}

void
windows(bool wide)
{
  const auto file = samples::pe(wide);
  const auto parsed = pe::open_image(file.bytes());
  require_true(parsed.is_first());
  const auto &m = parsed.cast<pe::image>();
  require_true(m.hdr.wide == wide && m.opt.image_base == (wide ? 0x140000000ull : 0x400000));
  require_true(m.directories.size() == 16 && m.sections.size() == 1 && equal(m.sections[0].name, ".text"));
  require_true(m.at_rva(0x1000).b(0) == 0xc3 && !m.at_rva(0x1e00).ptr);
  require_true(m.exports.size() == 2 && equal(m.exports[0].name, "start") && equal(m.exports[1].forwarder, "other.fn"));
  require_true(m.libraries.size() == 2 && m.imports.size() == 4 && equal(m.imports[0].name, "test_func"));
  require_true(m.imports[0].hint_or_ordinal == 17 && m.imports[1].ordinal && m.imports[1].hint_or_ordinal == 9);
  require_true(m.imports[2].delayed && m.imports[2].iat == 0x18a0 && m.bound.size() == 1 && m.iat.size() == 3);
  require_true(m.iat[0] == 0x1290 && m.iat[1] == ((1ull << (wide ? 63 : 31)) | 9) && !m.iat[2]);
  require_true(m.config.heap_flags == 0x1000 && m.config.affinity == 3);
  require_true(m.resources.size() == 1 && m.resources[0].id == 16 && m.resources[0].data.len == 1);
  require_true(m.bases.size() == 1 && m.bases[0].type == (wide ? 10 : 3));
  require_true(m.callbacks.size() == 1 && m.callbacks[0] == m.opt.image_base + 0x1000);
  require_true(m.config.cookie == m.opt.image_base + 0x1750 && m.clr.metadata.rva == 0x1980);
  require_true(m.debug.size() == 1 && equal(m.debug[0].path, "demo.pdb") && m.exceptions.size() == static_cast<usize>(wide));
  require_true(m.certificates.size() == 1 && m.certificates[0].data.ptr == file.data.data() + 0x1008);
  require_true(pe::open_image(file.bytes(), { .records = 2 }).is_second());
}

void
containers(bool wide)
{
  const auto file = samples::fat(wide);
  const auto slices = mo::architectures(file.bytes());
  require_true(slices.is_first());
  const auto &a = slices.cast<micron::vector<mo::architecture>>();
  require_true(a.size() == 2 && a[0].cpu == 18 && a[1].offset == 4096);
  for ( const auto &arch : a ) require_true(mo::open_slice(file.bytes(), arch).is_first());
  const auto obj = samples::coff(wide);
  const auto parsed = pe::open_image(obj.bytes());
  require_true(parsed.is_first());
  const auto &p = parsed.cast<pe::image>();
  require_true(p.hdr.wide == wide && equal(p.sections[0].name, ".longsection"));
  require_true(p.symbols.size() == 1 && p.by_index(0) && !p.by_index(1) && p.by_index(0)->function_size() == 1);
  require_true(p.relocations.size() == 1 && p.relocations[0].type == (wide ? 1 : 6));
}

void
variants()
{
  auto z = samples::compressed();
  const auto compressed = mo::open_image(z.bytes());
  require_true(compressed.is_first() && equal(compressed.cast<mo::image>().imports[0].name, "_puts"));
  z.data[1277] ^= 1;
  require_true(mo::open_image(z.bytes()).is_second());
  samples::sample block{};
  block.str(0, "\x78\x9c\xed\xc3\x01\x0d\x00\x00\x08\x03\xa0\xac\xd7\xf7\xcf\x60\x0f\x07\x1b\x99\x6d\x54\x55\xf5\xe9\x03\x2a\x99\x35\x95");
  block.size = 30;
  micron::vector<u8> bytes{};
  mo::limits limit{};
  require_true(mo::__impl::inflate_pool(block.bytes(), bytes, limit) && bytes.size() == 2800);
  for ( usize i = 0; i < bytes.size(); ++i ) require_true(bytes[i] == "abcd"[i % 4]);
  block.str(0, "\x78\x01\x01\x06\x00\xf9\xff_puts\0\x08\x86\x02\x2c");
  block.size = 17;
  bytes.clear();
  require_true(mo::__impl::inflate_pool(block.bytes(), bytes, limit) && bytes.size() == 6);
  auto stub = samples::macho(true, false);
  stub.put(12, 9);
  stub.put(16, 1);
  stub.put(20, 152);
  stub.put(80, 0, 8);
  stub.put(164, 0);
  require_true(mo::open_image(stub.bytes()).is_first());
  stub.put(12, 4);
  stub.put(20, 184);
  stub.put(32, 4);
  stub.put(36, 184);
  stub.put(40, 4);
  stub.put(44, 42);
  stub.put(176, 0x10000, 8);
  const auto core = mo::open_image(stub.bytes());
  require_true(core.is_first() && !core.cast<mo::image>().has_entry && core.cast<mo::image>().threads.size() == 1);
  stub.put(12, 2);
  stub.put(32, 5);
  const auto thread = mo::open_image(stub.bytes());
  require_true(thread.is_first() && thread.cast<mo::image>().entry == 0x10000);
  auto arm = samples::macho(true, false, true);
  arm.put(4, 0x0100000c);
  arm.put(8, 2);
  arm.put(1242, 9, 2);
  arm.put(1536, (1ull << 62) | (0x7fffdull << 32) | (1ull << 51), 8);
  arm.put(1544, 0x104, 8);
  const auto arm64 = mo::open_image(arm.bytes());
  require_true(arm64.is_first());
  const auto &fixups = arm64.cast<mo::image>().fixups;
  require_true(fixups.size() == 2 && fixups[0].addend == -3 && fixups[1].target == 0x10104);
  auto obj = samples::coff(false);
  obj.put(0, 0, 2);
  require_true(pe::open_image(obj.bytes()).is_first());
  obj.put(0, 0x166, 2);
  obj.put(52, 2, 2);
  obj.put(112, 4, 2);
  obj.put(118, 0xfedc);
  obj.put(122, 0x25, 2);
  const auto pair = pe::open_image(obj.bytes());
  require_true(pair.is_first() && pair.cast<pe::image>().relocations[1].index == 0xfedc);
  auto other = samples::coff(true);
  other.put(12, 0x0cb3fe38);
  require_true(pe::identify(other.bytes()) == pe::format::unknown);
  auto mips = samples::pe(false);
  mips.put(132, 0x366, 2);
  mips.put(272, 0x1380);
  mips.put(276, 20);
  mips.put(0x580, 0x401000);
  mips.put(0x584, 0x401080);
  mips.put(0x590, 0x401010);
  const auto functions = pe::open_image(mips.bytes());
  require_true(functions.is_first() && functions.cast<pe::image>().exceptions.size() == 1
               && functions.cast<pe::image>().exceptions[0].end == 0x401080);
  obj.put(0, 0x5a4d, 2);
  require_true(pe::identify(obj.bytes()) == pe::format::unknown);
}

void
metadata()
{
  auto file = samples::linkedit();
  const auto parsed = mo::open_image(file.bytes());
  require_true(parsed.is_first());
  const auto &m = parsed.cast<mo::image>();
  require_true(m.optimizations.size() == 1 && m.optimizations[0].count == 2 && m.hint_arguments[1] == 0x10404);
  require_true(m.split_references.size() == 2 && m.split_references[1].from_offset == 2 && m.split_references[1].to_offset == 3);
  require_true(m.variants.size() == 2 && m.variants[0].flags.b(0) == 5 && m.variants[1].implementation == 1028);
  require_true(m.variant_fixups.size() == 1 && m.variant_fixups[0].key == 2 && m.variant_fixups[0].diversity == 0x1234);
  file.str(1680, "\x01\x80\x08\x04\0\0");
  const auto legacy = mo::open_image(file.bytes());
  require_true(legacy.is_first() && legacy.cast<mo::image>().split_references[1].from_offset == 1028);
  file.put(1700, 28);
  require_true(mo::open_image(file.bytes()).is_second());
  file.put(1700, 8);
  file.data[1665] = 8;
  require_true(mo::open_image(file.bytes()).is_second());
  auto obj = samples::object_metadata();
  const auto result = pe::open_image(obj.bytes());
  require_true(result.is_first());
  const auto &p = result.cast<pe::image>();
  require_true(p.handlers.size() == 1 && equal(p.by_index(p.handlers[0])->name, "handler"));
  require_true(p.directives.size() == 1 && p.directives[0].utf8 && equal(p.directives[0].value, " /DEFAULTLIB:x"));
  require_true(p.frames.size() == 1 && p.frames[0].frame == 2 && p.frames[0].seh && p.frames[0].use_bp && p.frames[0].registers == 2);
  require_true(p.managed_sections.size() == 1 && p.managed_sections[0].d(0) == 0x424a5342);
  obj.put(180, 2);
  require_true(pe::open_image(obj.bytes()).is_second());
  obj.put(180, 0);
  obj.put(116, 15);
  require_true(pe::open_image(obj.bytes()).is_second());
}

void
corpus()
{
  u32 seed = 0x9fe0c385;
  for ( u32 j = 0; j < 4; ++j ) {
    auto f = j == 0 ? samples::macho(true, false) : j == 1 ? samples::pe(false) : j == 2 ? samples::coff(true) : samples::fat(true);
    for ( usize n = 0; n < f.size; ++n ) {
      const auto v = f.bytes().part(0, n);
      if ( !j )
        require_true(mo::open_image(v).is_second());
      else if ( j < 3 )
        require_true(pe::open_image(v).is_second());
      else
        require_true(mo::architectures(v).is_second());
    }
    for ( usize k = 0; k < 1024; ++k ) {
      seed = 1664525u * seed + 1013904223u;
      const auto at = seed % f.size;
      const auto mask = static_cast<u8>(1u << (seed >> 29));
      f.data[at] ^= mask;
      if ( j == 0 ) {
        const auto m = mo::open_image(f.bytes());
        if ( m.is_first() )
          for ( const auto &s : m.cast<mo::image>().sections )
            require_true(s.zero_fill() || !s.size || (s.offset <= f.size && s.size <= f.size - s.offset));
      } else if ( j < 3 ) {
        const auto p = pe::open_image(f.bytes());
        if ( p.is_first() )
          for ( const auto &s : p.cast<pe::image>().sections )
            require_true(!s.stored() || (s.offset <= f.size && s.stored() <= f.size - s.offset));
      } else {
        const auto a = mo::architectures(f.bytes());
        if ( a.is_first() )
          for ( const auto &s : a.cast<micron::vector<mo::architecture>>() )
            require_true(s.offset <= f.size && s.size <= f.size - s.offset);
      }
      f.data[at] ^= mask;
    }
  }
}

}      // namespace

int
main()
{
  sb::test_case("mach-o byte order, load commands, symbol tables and dyld");
  apple(false, false);
  apple(false, true);
  apple(true, false);
  apple(true, true);
  sb::end_test_case();
  sb::test_case("pe32 and pe32+ directories and address mapping");
  windows(false);
  windows(true);
  sb::end_test_case();
  sb::test_case("fat32, fat64, coff, bigobj and import library");
  containers(false);
  containers(true);
  const auto lib = samples::library();
  auto a = pe::open_archive(lib.bytes());
  require_true(a.is_first());
  const auto &archive = a.cast<pe::archive>();
  require_true(archive.members.size() == 4 && archive.symbols.size() == 2 && archive.symbols[0].offset == 244);
  require_true(archive.symbols[1].offset == 244 && equal(archive.members[3].name, "example_long_name.obj"));
  const auto b = pe::open_image(archive.members[3].bytes);
  require_true(b.is_first() && equal(b.cast<pe::image>().imported.library, "demo.dll"));
  sb::end_test_case();
  sb::test_case("chained imports, zlib streams, thread state, stubs and paired relocations");
  variants();
  metadata();
  sb::end_test_case();
  sb::test_case("bounded reads, complete truncation ladders and fixed seed mutations");
  corpus();
  sb::end_test_case();
  return 1;
}
