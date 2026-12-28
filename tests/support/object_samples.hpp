//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../src/object_file.hpp"

namespace samples
{
struct sample {
  micron::array<u8, 8192> data{};
  usize size = 0;
  bool big = false;

  micron::object_file::view
  bytes() const
  {
    return { data.data(), size };
  }

  void
  put(usize at, u64 x, usize width = 4)
  {
    for ( usize i = 0; i < width; ++i ) data[at + (big ? width - 1 - i : i)] = x >> (8 * i);
  }

  template<usize N>
  void
  str(usize at, const char (&s)[N])
  {
    for ( usize i = 0; i < N - 1; ++i ) data[at + i] = s[i];
  }

  void
  insert(usize pos, const sample &s)
  {
    micron::bytecpy(data.data() + pos, s.data.data(), s.size);
  }
};

inline sample
macho(bool wide, bool big, bool chained = false)
{
  sample a{};
  a.size = 2048;
  a.big = big;
  const u32 base = 0x10000, w = wide ? 8 : 4, h = wide ? 32 : 28;
  a.put(0, wide ? 0xfeedfacf : 0xfeedface);
  a.put(4, (wide ? 0x1000000 : 0) + (big ? 18 : 7));
  a.put(8, 3);
  a.put(12, 2);
  u32 at = h, count = 0;
  const auto command = [&](u32 type, u32 size) {
    const auto p = at;
    a.put(at, type);
    a.put(at + 4, size);
    ++count;
    at += size;
    return p;
  };
  const auto seg = command(wide ? 25 : 1, wide ? 152 : 124);
  a.str(seg + 8, "__TEXT");
  a.put(seg + 24, base, w);
  a.put(seg + 24 + w, 4096, w);
  a.put(seg + 24 + 3 * w, a.size, w);
  const u32 sec = seg + (wide ? 72 : 56);
  a.put(sec - 16, 7);
  a.put(sec - 12, 5);
  a.put(sec - 8, 1);
  a.str(sec, "__text");
  a.str(sec + 16, "__TEXT");
  a.put(sec + 32, base + 1024, w);
  a.put(sec + 32 + w, 4, w);
  const u32 f = sec + 32 + 2 * w;
  a.put(f, 1024);
  a.put(f + 8, 1040);
  a.put(f + 12, 1);
  a.put(f + 16, 0x80000400);
  a.str(1024, "\x90\x90\x90\xc3");
  a.put(1044, big ? 0x50 : 0x0c000000);
  const u32 sym = command(2, 24);
  a.put(sym + 8, 1056);
  a.put(sym + 12, 1);
  a.put(sym + 16, 1072);
  a.put(sym + 20, 16);
  a.put(1056, 1);
  a.data[1060] = 15;
  a.data[1061] = 1;
  a.put(1064, base + 1024, w);
  a.str(1073, "_start");
  const auto dyn = command(11, 80);
  a.put(dyn + 20, 1);
  a.put(dyn + 56, 1088);
  a.put(dyn + 60, 1);
  const auto main = command(0x80000028, 24);
  a.put(main + 8, 1024, 8);
  const auto lib = command(12, 40);
  a.put(lib + 8, 24);
  a.str(lib + 24, "libdemo.dylib");

  if ( !chained ) {
    const auto info = command(0x80000022, 48);
    a.put(info + 8, 1104);
    a.put(info + 12, 6);
    a.str(1104, "\x11\x20\x80\x0c\x51\0");
    a.put(info + 16, 1120);
    a.put(info + 20, 13);
    a.str(1120, "\x11\x40_puts\0\x70\x88\x0c\x90\0");
    a.put(info + 40, 1140);
    a.put(info + 44, 15);
  }
  a.str(1140, "\0\x01_start\0\x0a\x03\x00\x80\x08\0");
  const auto link = [&](u32 type, u32 off, u32 n) {
    const auto j = command(type, 16);
    a.put(j + 8, off);
    a.put(j + 12, n);
  };
  link(38, 1160, 4);
  a.str(1160, "\x80\x08\x02\0");
  link(41, 1176, 8);
  a.put(1176, 1024);
  a.put(1180, 2, 2);
  a.put(1182, 1, 2);
  if ( chained ) {
    link(0x80000033, 1140, 15);
    link(0x80000034, 1200, 80);
    a.put(1204, 28);
    a.put(1208, 60);
    a.put(1212, 64);
    a.put(1216, 1);
    a.put(1220, 1);
    a.put(1228, 1);
    a.put(1232, 8);
    a.put(1236, 24);
    a.put(1240, 4096, 2);
    a.put(1242, 2, 2);
    a.put(1256, 1, 2);
    a.put(1258, 1536, 2);
    a.put(1260, 1);
    a.str(1264, "_puts");
    a.put(1536, 1ull << 63, 8);
  }
  const auto build = command(50, 32);
  a.put(build + 8, 1);
  a.put(build + 12, 0xb0000);
  a.put(build + 20, 1);
  a.put(build + 24, 3);
  command(27, 24);
  link(29, 1600, 28);
  a.big = true;
  a.put(1600, 0xfade0cc0);
  a.put(1604, 28);
  a.put(1608, 1);
  a.put(1616, 20);
  a.put(1620, 0xfade0c02);
  a.put(1624, 8);
  a.big = big;
  a.put(16, count);
  a.put(20, at - h);
  return a;
}

inline sample
linkedit()
{
  auto a = macho(true, false);
  u32 at = 32 + a.bytes().d(20);
  const auto command = [&](u32 kind, u32 pos, u32 n) {
    a.put(at, kind);
    a.put(at + 4, 16);
    a.put(at + 8, pos);
    a.put(at + 12, n);
    at += 16;
  };
  a.put(4, 0x100000c);
  a.put(8, 2);
  a.put(144, 12, 8);
  a.data[1162] = 4;
  a.put(1176, 1032);
  a.put(1024, 0x90000000);
  a.put(1028, 0x90000000);
  command(46, 1664, 8);
  a.str(1664, "\x01\x02\x80\x88\x04\x84\x88\x04");
  command(30, 1680, 12);
  a.str(1680, "\x7f\x01\x01\x01\x01\x03\x01\x02\x02\x00\x02");
  command(55, 1696, 32);
  a.put(1696, 1);
  a.put(1700, 8);
  a.put(1704, 3);
  a.put(1708, 2);
  a.put(1712, 1024);
  a.put(1716, 5);
  a.put(1720, 1028);
  command(56, 1728, 8);
  a.put(1728, 1520);
  a.put(1732, 0x1234b000);
  a.put(16, a.bytes().d(16) + 4);
  a.put(20, at - 32);
  return a;
}

inline sample
object_metadata()
{
  sample a{};
  a.size = 264;
  a.put(0, 0x14c, 2);
  a.put(2, 4, 2);
  a.put(8, 224);
  a.put(12, 2);
  const auto section = [&](u32 at, const auto &name, u32 pos, u32 n, u32 flags) {
    a.str(at, name);
    a.put(at + 16, n);
    a.put(at + 20, pos);
    a.put(at + 36, flags);
  };
  section(20, ".sxdata", 180, 4, 0x200);
  section(60, ".drectve", 184, 17, 0xa00);
  section(100, ".debug$F", 204, 16, 0x42000040);
  section(140, ".cormeta", 220, 4, 0x200);
  a.str(184, "\xef\xbb\xbf /DEFAULTLIB:x");
  a.put(204, 32);
  a.put(208, 64);
  a.put(212, 4);
  a.put(216, 0x9a030001);
  a.str(220, "BSJB");
  a.str(224, "handler");
  a.put(238, 32, 2);
  a.data[240] = 2;
  a.str(242, "@feat.00");
  a.put(250, 1);
  a.put(254, 0xffff, 2);
  a.data[258] = 3;
  a.put(260, 4);
  return a;
}

inline sample
compressed()
{
  auto a = macho(true, false, true);
  a.put(1224, 1);
  a.str(1264, "\x78\x9c\x8b\x2f\x28\x2d\x29\x66\x00\x00\x08\x86\x02\x2c");
  return a;
}

inline sample
fat(bool wide)
{
  sample a{};
  a.size = 6144;
  a.big = true;
  a.put(0, wide ? 0xcafebabf : 0xcafebabe);
  a.put(4, 2);
  for ( u32 j = 0; j < 2; ++j ) {
    const auto img = macho(j, !j);
    const u32 p = 8 + j * (wide ? 32 : 20), at = 2048 * (j + 1);
    a.put(p, j ? 0x1000007 : 18);
    a.put(p + 4, 3);
    a.put(p + 8, at, wide ? 8 : 4);
    a.put(p + (wide ? 16 : 12), img.size, wide ? 8 : 4);
    a.put(p + (wide ? 24 : 16), 11);
    a.insert(at, img);
  }
  return a;
}

inline sample
coff(bool bigobj)
{
  sample a{};
  const u32 h = bigobj ? 56 : 20, w = bigobj ? 20 : 18, p = 128 + 2 * w;
  a.size = p + 24;
  if ( bigobj ) {
    a.put(0, 0xffff0000);
    a.put(4, 2, 2);
    a.put(6, 0x8664, 2);
    a.put(12, 0x4ba9baeed1baa1c7ull, 8);
    a.put(20, 0xb8dca46af6fa20afull, 8);
    a.put(44, 1);
    a.put(48, 128);
    a.put(52, 2);
  } else {
    a.put(0, 0x14c, 2);
    a.put(2, 1, 2);
    a.put(8, 128);
    a.put(12, 2);
  }
  a.str(h, "/4");
  a.put(h + 16, 8);
  a.put(h + 20, 96);
  a.put(h + 24, 104);
  a.put(h + 36, 0x60000020);
  a.put(h + 32, 1, 2);
  a.put(112, bigobj ? 1 : 6, 2);
  a.str(128, "start");
  a.put(140, 1, 2);
  a.put(128 + w - 4, 32, 2);
  a.data[128 + w - 2] = 2;
  a.data[128 + w - 1] = 1;
  a.put(128 + w + 4, 1);
  a.put(p, 24);
  a.str(p + 4, ".longsection");
  return a;
}

inline sample
library()
{
  sample a{};
  a.str(0, "!<arch>\n");
  a.str(8, "/               ");
  a.str(56, "14        ");
  a.str(66, "\x60\n");
  a.big = true;
  a.put(68, 1);
  a.put(72, 244);
  a.str(76, "start");
  a.big = false;
  a.str(82, "/               ");
  a.str(130, "20        ");
  a.str(140, "\x60\n");
  a.put(142, 1);
  a.put(146, 244);
  a.put(150, 1);
  a.put(154, 1, 2);
  a.str(156, "start");
  a.str(162, "//              ");
  a.str(210, "22        ");
  a.str(220, "\x60\n");
  a.str(222, "example_long_name.obj\0");
  a.str(244, "/0              ");
  a.str(292, "35        ");
  a.str(302, "\x60\n");
  a.put(304, 0xffff0000);
  a.put(310, 0x8664, 2);
  a.put(316, 15);
  a.put(322, 4, 2);
  a.str(324, "start\0demo.dll\0\n");
  a.size = 340;
  return a;
}

inline sample
pe(bool wide)
{
  sample a{};
  a.size = 4112;
  const u32 w = wide ? 8 : 4, op = 152, dir = op + (wide ? 112 : 96), s = dir + 128;
  const u64 base = wide ? 0x140000000ull : 0x400000;
  a.str(0, "MZ");
  a.put(60, 128);
  a.str(128, "PE");
  a.put(132, wide ? 0x8664 : 0x14c, 2);
  a.put(134, 1, 2);
  a.put(148, s - op, 2);
  a.put(150, 2, 2);
  a.put(op, wide ? 0x20b : 0x10b, 2);
  a.put(op + 16, 0x1000);
  a.put(op + (wide ? 24 : 28), base, w);
  a.put(op + 32, 4096);
  a.put(op + 36, 512);
  a.put(op + 56, 8192);
  a.put(op + 60, 512);
  a.put(op + 68, 3, 2);
  a.put(dir - 4, 16);
  a.str(s, ".text");
  a.put(s + 8, 0xe00);
  a.put(s + 12, 4096);
  a.put(s + 16, 0xe00);
  a.put(s + 20, 512);
  a.put(s + 36, 0x60000020);
  a.data[512] = 0xc3;
  const auto table = [&](u32 j, u32 at, u32 n) {
    a.put(dir + j * 8, at + (j == 4 ? 0 : 0xe00));
    a.put(dir + j * 8 + 4, n);
  };
  table(0, 0x300, 128);
  a.put(0x30c, 0x1150);
  a.put(0x310, 1);
  a.put(0x314, 2);
  a.put(0x318, 1);
  a.put(0x31c, 0x1130);
  a.put(0x320, 0x1138);
  a.put(0x324, 0x113c);
  a.put(0x330, 0x1000);
  a.put(0x334, 0x1160);
  a.put(0x338, 0x1140);
  a.str(0x340, "start");
  a.str(0x350, "demo.dll");
  a.str(0x360, "other.fn");
  table(1, 0x400, 40);
  a.put(0x400, 0x1240);
  a.put(0x40c, 0x1280);
  a.put(0x410, 0x1260);
  a.put(0x440, 0x1290, w);
  a.put(0x440 + w, (1ull << (w * 8 - 1)) | 9, w);
  a.put(0x460, 0x1290, w);
  a.put(0x460 + w, (1ull << (w * 8 - 1)) | 9, w);
  a.str(0x480, "test.dll");
  a.put(0x490, 17, 2);
  a.str(0x492, "test_func");
  table(2, 0x500, 64);
  a.put(0x50e, 1, 2);
  a.put(0x510, 16);
  a.put(0x514, 24);
  a.put(0x518, 0x1340);
  a.put(0x51c, 1);
  if ( wide ) {
    table(3, 0x580, 12);
    a.put(0x580, 0x1000);
    a.put(0x584, 0x1001);
    a.put(0x588, 0x138c);
  }
  table(4, 0x1000, 16);
  a.put(0x1000, 12);
  a.put(0x1004, 0x20200);
  table(5, 0x600, 12);
  a.put(0x600, 0x1000);
  a.put(0x604, 12);
  a.put(0x608, wide ? 0xa000 : 0x3000, 2);
  table(6, 0x640, 28);
  a.put(0x64c, 2);
  a.put(0x650, 40);
  a.put(0x654, 0x1480);
  a.put(0x658, 0x680);
  a.str(0x680, "RSDS");
  a.str(0x698, "demo.pdb");
  table(9, 0x700, w * 4 + 8);
  a.put(0x700 + w * 3, base + 0x1540, w);
  a.put(0x740, base + 0x1000, w);
  table(10, 0x800, 192);
  a.put(0x800, 192);
  a.put(0x800 + (wide ? 64 : 48), 3, w);
  a.put(0x800 + (wide ? 72 : 44), 0x1000);
  a.put(0x800 + (wide ? 88 : 60), base + 0x1750, w);
  table(11, 0x900, 40);
  a.put(0x900, 1);
  a.put(0x904, 16, 2);
  a.str(0x910, "test.dll");
  table(12, 0x460, w * 3);
  table(13, 0xa00, 64);
  a.put(0xa00, 1);
  a.put(0xa04, 0x1280);
  a.put(0xa0c, 0x18a0);
  a.put(0xaa0, 0x1290, w);
  a.put(0xaa0 + w, (1ull << (w * 8 - 1)) | 9, w);
  a.put(0xa10, 0x1240);
  table(14, 0xb00, 72);
  a.put(0xb00, 72);
  a.put(0xb08, 0x1980);
  a.put(0xb0c, 48);
  a.str(0xb80, "BSJB");
  return a;
}
}      // namespace samples
