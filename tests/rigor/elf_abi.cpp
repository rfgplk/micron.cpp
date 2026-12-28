//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/array.hpp"
#include "../../src/elf.hpp"
#include "../../src/bsd/elf/read.hpp"
#include "../../src/bsd/sys/fcntl.hpp"
#include "../snowball/snowball.hpp"

namespace
{
namespace e = micron::elf;
namespace r = micron::elf::read;

static_assert(sizeof(e::ehdr32_t) == 52 && sizeof(e::ehdr_t) == 64);
static_assert(sizeof(e::phdr32_t) == 32 && sizeof(e::phdr_t) == 56);
static_assert(sizeof(e::shdr32_t) == 40 && sizeof(e::shdr_t) == 64);
static_assert(sizeof(e::sym32_t) == 16 && sizeof(e::sym_t) == 24);
static_assert(sizeof(e::dyn32_t) == 8 && sizeof(e::dyn_t) == 16);
static_assert(sizeof(e::rel32_t) == 8 && sizeof(e::rel_t) == 16);
static_assert(sizeof(e::rela32_t) == 12 && sizeof(e::rela_t) == 24);

void
reader(bool wide, bool big)
{
  const bool extended = wide && !big;
  const u32 nph = extended ? 65536 : 1, nsh = extended ? 70002 : 5, names = extended ? 70001 : 1, target = extended ? 70000 : 1;
  const usize shoff = extended ? 1024 + 56ull * nph : 192;
  micron::vector<u8> data(extended ? shoff + 64ull * nsh : 1024);
  auto *b = data.data();
  micron::memset(b, 0, data.size());
  micron::bytecpy(b,
                  "\x7f"
                  "ELF",
                  4);
  b[4] = wide ? 2 : 1;
  b[5] = big ? 2 : 1;
  b[6] = 1;
  const auto put = [&](usize off, u64 value, usize width = 4) {
    for ( usize i = 0; i < width; ++i ) b[off + i] = static_cast<u8>(value >> (8 * (big ? width - 1 - i : i)));
  };

  const usize addr = wide ? 8 : 4, eh = wide ? 64 : 52, ph = wide ? 56 : 32, sh = wide ? 64 : 40, sym = wide ? 24 : 16;
  put(16, 3, 2);
  put(18, wide ? 62 : 3, 2);
  put(20, 1);
  put(24 + addr, extended ? 1024 : 64, addr);
  put(24 + 2 * addr, shoff, addr);
  put(eh - 12, eh, 2);
  put(eh - 10, ph, 2);
  put(eh - 8, extended ? 0xffff : nph, 2);
  put(eh - 6, sh, 2);
  put(eh - 4, extended ? 0 : nsh, 2);
  put(eh - 2, extended ? 0xffff : names, 2);
  const u32 phoff = extended ? 1024 : 64;
  put(phoff, 1);
  put(phoff + (wide ? 32 : 16), 64, addr);
  put(phoff + (wide ? 40 : 20), 128, addr);
  const auto section = [&](usize i, u32 type, usize off, usize size, u32 link, usize entsize) {
    const usize at = shoff + i * sh;
    put(at + 4, type);
    put(at + 8 + 2 * addr, off, addr);
    put(at + 8 + 3 * addr, size, addr);
    put(at + 8 + 4 * addr, link);
    put(at + sh - addr, entsize, addr);
  };
  if ( extended ) {
    section(0, 0, 0, nsh, names, 0);
    put(shoff + 12 + 4 * addr, nph);
    section(target, 1, 600, 4, 0, 0);
  }
  section(names, 3, 576, 20, 0, 0);
  section(2, 2, 640, sym * 2, names, sym);
  put(shoff + 2 * sh + 12 + 4 * addr, 2);
  section(3, 18, 704, 8, 2, 4);
  section(4, 6, 768, 6 * addr, names, 2 * addr);
  put(shoff + sh * names, 1);
  micron::bytecpy(b + 576, "\0.names\0item\0foo.so", 20);
  put(640 + sym, 8);
  put(640 + sym + (wide ? 6 : 14), extended ? 0xffff : target, 2);
  if ( extended ) put(708, target);
  put(768, 1, addr);
  put(768 + addr, 13, addr);
  put(768 + 2 * addr, 5, addr);
  put(768 + 3 * addr, 576, addr);

  const r::source src(b, data.size());
  const auto open = r::open_image(src);
  sb::require_true(open.is_first());
  const auto &img = open.cast<r::image>();
  const auto segments = r::walk_segments(img);
  sb::require_true(segments.size() == nph && segments[0].filesz == 64 && segments[0].memsz == 128);
  const auto sections = r::walk_sections(img);
  sb::require_true(sections.size() == nsh && sections[names].name == ".names");
  const auto symbols = r::walk_symbols(img, sections);
  sb::require_true(symbols.size() == 2 && symbols[1].shndx == target && symbols[1].name == "item");
  const auto dyn = r::read_dynamic(img, segments, sections);
  sb::require_true(dyn.from_section && dyn.needed.size() == 1 && dyn.needed[0] == "foo.so");

  put(eh - 10, ph - 1, 2);
  auto short_tables = r::open_image(src);
  sb::require_true(short_tables.is_first());
  sb::require_true(r::walk_segments(short_tables.cast<r::image>()).empty());
  put(eh - 10, ph, 2);
  put(eh - 6, sh - 1, 2);
  auto short_sections = r::open_image(src);
  sb::require_true(short_sections.is_first() && r::walk_sections(short_sections.cast<r::image>()).empty());
  put(eh - 6, sh, 2);
  put(20, 0);
  sb::require_true(r::open_image(src).is_second());
  put(20, 1);
  put(eh - 12, eh - 1, 2);
  sb::require_true(r::open_image(src).is_second());
}

void
relative_bitmaps()
{
  u32 state = 0x53a1f882;
  for ( bool wide : { false, true } ) {
    const usize bytes = wide ? 8 : 4;
    for ( bool big : { false, true } ) {
      micron::array<u8, 40> b{};
      const r::source src(b.data(), b.size());
      r::image img{ &src };
      img.hdr.cls = wide ? e::fmt_class::elf64 : e::fmt_class::elf32;
      img.hdr.data = big ? e::fmt_data::msb : e::fmt_data::lsb;
      r::section_row sec{};
      sec.type = e::sht_relr;
      sec.size = 5 * bytes;
      sec.entsize = bytes;
      for ( usize n = 0; n < 128; ++n ) {
        for ( auto &v : b ) {
          state = 1664525u * state + 1013904223u;
          v = state >> 24;
        }
        const auto bit = [&](usize word, usize i) { return b[word * bytes + (big ? bytes - 1 - i / 8 : i / 8)] & (1u << (i % 8)); };
        const usize lo = big ? bytes - 1 : 0;
        for ( usize j = 0; j < bytes; ++j ) b[j] = 0;
        b[lo] = 2;
        for ( usize j = 1; j < 5; ++j ) b[j * bytes + lo] |= 1;
        const auto result = r::walk_relr(img, sec);
        sb::require_true(!result.capped && !result.at.empty() && result.at[0] == 2);
        usize idx = 1;
        u64 address = 2 + bytes;
        for ( usize j = 1; j < 5; ++j )
          for ( usize k = 1; k < bytes * 8; ++k, address += bytes )
            if ( bit(j, k) ) {
              sb::require_true(idx < result.at.size() && result.at[idx] == address);
              ++idx;
            }
        sb::require_true(result.at.size() == idx);
      }
      b[big ? bytes - 1 : 0] = 3;
      sb::require_true(r::walk_relr(img, sec).at.empty());
    }
  }
}

void
relocation_order()
{
#if defined(__micron_arch_amd64)
  constexpr u32 absolute = e::r_x86_64_64;
#elif defined(__micron_arch_arm64)
  constexpr u32 absolute = e::r_aarch64_abs64;
#elif defined(__micron_arch_arm32)
  constexpr u32 absolute = e::r_arm_abs32;
#else
  constexpr u32 absolute = e::r_386_32;
#endif
  micron::array<e::nword_t, 2> packed{};
  packed[0] = 2;
  packed[1] = 3;
  micron::array<u8, 4 * sizeof(uintptr_t)> storage{};
  auto *slots = storage.data();
  e::module_t m{};
  m.load_base = slots;
  m.dyn.relr = packed.data();
  m.dyn.relrent = sizeof(e::nword_t);
  m.dyn.syment = sizeof(e::nsym_t);
  m.dyn.relaent = sizeof(e::nrela_t);
  m.dyn.relrsz = packed.size() * sizeof(e::nword_t);
  micron::array<e::nsym_t, 2> symbols{};
  symbols[1].name = 1;
  symbols[1].info = 0x10;
  m.dyn.symtab = symbols.data();
  m.dyn.symcount = 2;
  m.dyn.strtab = "\0value";
  m.dyn.strsz = 7;
  e::nrela_t reloc{};
  reloc.offset = 3 * sizeof(uintptr_t);
  reloc.info = sizeof(uintptr_t) == 8 ? e::elf64_r_info(1, absolute) : e::elf32_r_info(1, absolute);
  reloc.addend = 3;
  m.dyn.rela = &reloc;
  m.dyn.relasz = sizeof(reloc);
  const auto resolve = [](void *user, const char *, u32) -> void * {
    const auto *p = static_cast<const u8 *>(user);
    uintptr_t a = 0, b = 0;
    micron::bytecpy(&a, p + 2, sizeof(a));
    micron::bytecpy(&b, p + 2 + sizeof(a), sizeof(b));
    return a == reinterpret_cast<uintptr_t>(user) && a == b ? user : nullptr;
  };
  sb::require_true(e::__apply_all_relocs(m, e::reloc_mode_t::strict, resolve, slots));
  uintptr_t result = 0;
  micron::bytecpy(&result, slots + reloc.offset, sizeof(result));
  sb::require_true(result == reinterpret_cast<uintptr_t>(slots) + 3);
  symbols[1].info = 0x20;
  const auto weak = e::reloc_view_of<e::native_class>(reloc);
  const auto ctx = e::__reloc_ctx_for(m, [](void *, const char *, u32) -> void * { return nullptr; });
  sb::require_true(e::apply_reloc(ctx, weak) == e::reloc_result::skipped_weak);
  micron::bytecpy(&result, slots + reloc.offset, sizeof(result));
  sb::require_true(result == 3);
  auto implicit = weak;
  implicit.rela = false;
  symbols[1].info = 0x10;
  symbols[1].shndx = e::shn_abs;
  symbols[1].other = e::stv_protected;
  const auto local = e::__reloc_ctx_for(m, [](void *ptr, const char *, u32) -> void * { return ptr; }, slots);
  sb::require_true(e::apply_reloc(local, implicit) == e::reloc_result::applied);
  micron::bytecpy(&result, slots + reloc.offset, sizeof(result));
  sb::require_true(result == 3);
  symbols[1].value = 17;
  symbols[1].info = 0;
  symbols[1].other = 0;
  sb::require_true(e::apply_reloc(local, implicit) == e::reloc_result::applied);
  micron::bytecpy(&result, slots + reloc.offset, sizeof(result));
  sb::require_true(result == 20);
  symbols[1].info = 0x20;
  symbols[1].shndx = e::shn_undef;
  symbols[1].other = e::stv_hidden;
  sb::require_true(e::apply_reloc(local, implicit) == e::reloc_result::skipped_weak);
  m.dyn.relaent = 0;
  sb::require_true(!e::__native_entries(m.dyn));
  m.dyn.relaent = sizeof(e::nrela_t);
  m.dyn.relrent = 1;
  sb::require_true(!e::__apply_all_relocs(m, e::reloc_mode_t::strict));
  m.dyn.relrent = sizeof(e::nword_t);
  m.dyn.relasz--;
  sb::require_true(!e::__apply_all_relocs(m, e::reloc_mode_t::strict));
  m.dyn.relasz++;
  m.dyn.syment = 1;
  sb::require_true(!e::__apply_all_relocs(m, e::reloc_mode_t::strict));
}

void
shared_object(bool hashed)
{
  struct file {
    e::nehdr_t eh{};
    e::nphdr_t ph[3]{};
    e::ndyn_t dyn[6]{};
    e::nsym_t syms[3]{};
    u32 hash[6]{ 1, 3, 1, 0, 2, 0 };
    char strings[16] = "\0absolute\0tls";
    u32 data = 42;
  } f{};

  auto &h = f.eh;
  micron::bytecpy(h.ident,
                  "\x7f"
                  "ELF",
                  4);
  h.ident[4] = e::native_traits::ident_class;
  h.ident[5] = static_cast<u8>(e::native_data);
  h.ident[6] = 1;
  h.type = e::et_dyn;
  h.machine = e::expected_machine;
  h.version = 1;
  h.ehsize = sizeof(h);
  h.phoff = __builtin_offsetof(file, ph);
  h.phnum = 3;
  h.phentsize = sizeof(e::nphdr_t);
  const auto ph = [&](usize i, u32 type, usize offset, usize size, usize align) {
    auto &p = f.ph[i];
    p.type = type;
    p.flags = e::pf_r;
    p.offset = p.vaddr = offset;
    p.filesz = p.memsz = size;
    p.align = align;
  };
  ph(0, e::pt_load, 0, sizeof(f), 65536);
  ph(1, e::pt_dynamic, __builtin_offsetof(file, dyn), sizeof(f.dyn), alignof(e::ndyn_t));
  ph(2, e::pt_tls, __builtin_offsetof(file, data), sizeof(f.data), alignof(u32));
  f.dyn[0] = { e::dt_strtab, { __builtin_offsetof(file, strings) } };
  f.dyn[1] = { e::dt_strsz, { sizeof(f.strings) } };
  f.dyn[2] = { e::dt_symtab, { __builtin_offsetof(file, syms) } };
  f.dyn[3] = { e::dt_syment, { sizeof(e::nsym_t) } };
  if ( hashed )
    f.dyn[4] = { e::dt_hash, { __builtin_offsetof(file, hash) } };
  else
    f.dyn[4] = { e::dt_symtabsz, { sizeof(f.syms) } };
  f.syms[1].name = 1;
  f.syms[1].info = 0x10;
  f.syms[1].shndx = e::shn_abs;
  f.syms[1].value = 123;
  f.syms[2].name = 10;
  f.syms[2].info = 0x16;
  f.syms[2].shndx = 1;
  f.syms[2].size = sizeof(f.data);
  namespace px = micron::posix;
  const auto path = micron::format::format("./micron-elf-abi-{}.so", px::getpid());
  {
    const px::auto_fd fd{ px::open(path.c_str(), px::o_create | px::o_excl | px::o_wronly, 0600) };
    sb::require_true(fd.raw() >= 0);
    sb::require_true(px::write_all(fd.fd, &f, sizeof(f)) == sizeof(f));
  }
  const auto hnd = e::open(path.c_str());
  sb::require_true(px::unlink(path.c_str()) == 0);
  sb::require_true(reinterpret_cast<uintptr_t>(hnd.base()) % 65536 == 0);
  sb::require_true(reinterpret_cast<uintptr_t>(hnd.sym("absolute")) == 123);
  const auto *tls = hnd.sym_as<const u32 *>("tls");
  sb::require_true(tls && *tls == 42 && tls != reinterpret_cast<const u32 *>(hnd.base() + __builtin_offsetof(file, data)));
  const auto &list = e::list_symbols(hnd);
  sb::require_true(list.size() == 3 && list[1].address == hnd.sym("absolute") && list[2].address == nullptr);
}
}      // namespace

int
main()
{
  sb::test_case("extended counts, symbol indexes and section links in both classes and byte orders");
  for ( bool wide : { false, true } )
    for ( bool big : { false, true } ) reader(wide, big);
  sb::end_test_case();
  sb::test_case("packed relative relocations match the bit-by-bit oracle");
  relative_bitmaps();
  sb::end_test_case();
  sb::test_case("packed relatives precede symbol resolution and weak references use zero");
  relocation_order();
  sb::end_test_case();
  sb::test_case("absolute indirect functions receive the native resolver arguments");
#if defined(__micron_arch_x86_any)
  const auto resolver = +[](u32 edx, u32 ecx, u32 ebx7, u32 ecx7) -> uintptr_t {
    const auto base = micron::__cpuid_read(1);
    const auto ext = micron::__cpuid_max_leaf() >= 7 ? micron::__cpuid_read(7) : micron::cpuid_regs{};
    return edx == base.edx && ecx == base.ecx && ebx7 == ext.ebx && ecx7 == ext.ecx ? 73 : 0;
  };
#elif __micron_freebsd_major >= 15
  const auto resolver = +[](u64 flags, const e::__ifunc_args *args, u64 a, u64 b, u64 c, u64 d, u64 f, u64 g) -> uintptr_t {
    if ( !args || args->size != 40 || flags != args->hwcap || (a | b | c | d | f | g) ) return 0;
    if ( micron::auxval_has(micron::at_hwcap) && flags != (micron::getauxval(micron::at_hwcap) | (1ULL << 62)) ) return 0;
    return args->hwcap2 == micron::getauxval(micron::at_hwcap2) ? 73 : 0;
  };
#else
  const auto resolver = +[](u64 a, u64 b, u64 c, u64 d, u64 f, u64 g, u64 h, u64 i) -> uintptr_t {
    return (a | b | c | d | f | g | h | i) ? 0 : 73;
  };
#endif
  e::nsym_t indirect{};
  indirect.info = e::stt_gnu_ifunc;
  indirect.shndx = e::shn_abs;
  indirect.value = reinterpret_cast<uintptr_t>(resolver);
  sb::require_true(e::__symbol_value(4096, indirect, false) == indirect.value);
  sb::require_true(e::__symbol_value(4096, indirect, true) == 73);
  indirect.shndx = e::shn_undef;
  sb::require_true(e::__symbol_value(4096, indirect, true) == 0);
  sb::end_test_case();
  sb::test_case("shared objects skip executable preinitializers");
  static unsigned trace = 0;
  void (*preinit[])() = { [] { trace = 9; } };
  e::module_t mod{};
  mod.dyn.preinit_array = preinit;
  mod.dyn.preinit_arraysz = sizeof(preinit);
  mod.dyn.init = [] { trace = trace * 10 + 1; };
  e::__run_initializers(mod);
  sb::require_true(trace == 1);
  sb::end_test_case();
  sb::test_case("shared objects preserve alignment, absolute symbols and per-thread addresses");
  shared_object(true);
  shared_object(false);
  sb::end_test_case();
  return 1;
}
