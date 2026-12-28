//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "image.hpp"

namespace micron::macho::__impl
{

inline bool
exports(image &img, view trie, limits &lim)
{
  if ( !trie.len ) return true;

  struct frame {
    u64 at;
    usize length;
    u8 left;
  };

  vector<frame> stack{};
  vector<char> path{};
  u64 at = 0;
  while ( true ) {
    u64 length = 0;
    if ( stack.size() >= 1024 || !lim.work() || !trie.leb(at, length) || !trie.has(at, length) ) return false;
    if ( length ) {
      export_entry entry{};
      const view v = trie.part(at, length);
      u64 pos = 0;
      if ( !lim.take() || path.size() + 1 > lim.strings || !v.leb(pos, entry.flags) ) return false;
      lim.strings -= path.size() + 1;
      if ( entry.flags & 8 ) {
        if ( !v.leb(pos, entry.ordinal) ) return false;
        entry.imported = v.string(pos, lim);
        if ( !entry.imported.ptr ) return false;
      } else {
        if ( !v.leb(pos, entry.address) || ((entry.flags & 16) && !v.leb(pos, entry.resolver)) ) return false;
        if ( (entry.flags & 3) != 2 && !object_file::add(entry.address, img.base) ) return false;
        if ( (entry.flags & 16) && !object_file::add(entry.resolver, img.base) ) return false;
      }
      entry.name_at = img.export_names.size();
      entry.length = path.size();
      for ( char ch : path ) img.export_names.push_back(ch);
      img.export_names.push_back(0);
      img.exports.push_back(entry);
    }
    at += length;
    if ( at >= trie.len ) return false;
    stack.push_back(frame{ at + 1, path.size(), trie.b(at) });
    while ( !stack.empty() && !stack.back().left ) stack.pop_back();
    if ( stack.empty() ) return true;
    auto &parent = stack.back();
    --parent.left;
    path.resize(parent.length);
    const auto suffix = trie.string(parent.at, lim);
    if ( !suffix.len ) return false;
    parent.at += suffix.len + 1;
    if ( !trie.leb(parent.at, at) || at == 0 || at >= trie.len ) return false;
    for ( const char ch : suffix ) path.push_back(ch);
  }
}

inline bool
opcodes(image &img, view v, u32 stream, limits &lim)
{
  if ( !v.len ) return true;
  const bool bind = stream != 0, lazy = stream == 3;
  const u64 width = img.hdr.wide ? 8 : 4;
  u64 at = 0, offset = 0, ordinal_count = 0;
  u32 seg = ~0u;
  binding b{};
  b.type = 1;
  b.weak = stream == 2;
  b.lazy = lazy;
  vector<binding> ordinals{ chunk<byte>{} };
  const auto emit = [&]() {
    if ( !lim.take() || !b.type || b.type > 3 || (bind && !b.name.ptr) ) return false;
    if ( ordinals.size() < ordinal_count ) {
      ordinals.push_back(b);
      return true;
    }
    const u32 n = b.type == 1 ? width : 4;
    if ( seg >= img.segments.size() ) return false;
    const auto &s = img.segments[seg];
    if ( offset > s.size || n > s.size - offset ) return false;
    b.address = s.address + offset;
    if ( bind )
      img.bindings.push_back(b);
    else
      img.rebases.push_back(rebase{ b.address, b.type });
    return object_file::add(offset, width);
  };
  while ( at < v.len ) {
    if ( !lim.work() ) return false;
    const u8 byte = v.b(at++), op = byte >> 4, imm = byte & 15;
    u64 value = 0, count = 1, skip = 0;
    if ( !op ) {
      if ( !lazy ) return true;
      seg = ~0u;
      b = binding{};
      b.type = 1;
      b.lazy = true;
      continue;
    }
    if ( op == (bind ? 7 : 2) ) {
      seg = imm;
      if ( seg >= img.segments.size() || !v.leb(at, offset) ) return false;
      continue;
    }
    if ( op == (bind ? 8 : 3) ) {
      if ( !v.leb(at, value) || !object_file::add(offset, value) ) return false;
      continue;
    }
    if ( bind ) {
      switch ( op ) {
      case 1:
        b.ordinal = imm;
        continue;
      case 2:
        if ( !v.leb(at, value) || value > 0x7fffffff ) return false;
        b.ordinal = value;
        continue;
      case 3:
        b.ordinal = imm ? static_cast<i32>(imm) - 16 : 0;
        continue;
      case 4:
        b.flags = imm;
        b.name = v.string(at, lim);
        if ( !b.name.ptr ) return false;
        at += b.name.len + 1;
        continue;
      case 5:
        b.type = imm;
        continue;
      case 6:
        if ( !v.leb(at, value, true) ) return false;
        b.addend = static_cast<i64>(value);
        continue;
      case 9:
        break;
      case 10:
        if ( !v.leb(at, skip) ) return false;
        break;
      case 11:
        skip = width * imm;
        break;
      case 12:
        if ( !v.leb(at, count) || !v.leb(at, skip) ) return false;
        break;
      case 13:
        if ( imm == 0 ) {
          if ( !v.leb(at, ordinal_count) || ordinal_count > 65536 ) return false;
          ordinals.clear();
        } else if ( imm == 1 && seg < img.segments.size() && width == 8 ) {
          const auto &s = img.segments[seg];
          for ( ;; ) {
            if ( !lim.take() || offset > s.stored || 8 > s.stored - offset ) return false;
            const u64 x = img.bytes.q(s.offset + offset), delta = (x >> 51) & 2047;
            if ( x & (1ull << 62) ) {
              if ( (x & 65535) >= ordinals.size() ) return false;
              auto row = ordinals[x & 65535];
              row.address = s.address + offset;
              img.bindings.push_back(row);
            } else
              img.rebases.push_back(rebase{ s.address + offset, 1 });
            if ( !delta ) break;
            if ( !object_file::add(offset, delta * 8) ) return false;
          }
        } else
          return false;
        continue;
      default:
        return false;
      }
    } else {
      switch ( op ) {
      case 1:
        b.type = imm;
        continue;
      case 4:
        if ( !object_file::add(offset, width * imm) ) return false;
        continue;
      case 5:
        count = imm;
        break;
      case 6:
        if ( !v.leb(at, count) ) return false;
        break;
      case 7:
        if ( !v.leb(at, skip) ) return false;
        break;
      case 8:
        if ( !v.leb(at, count) || !v.leb(at, skip) ) return false;
        break;
      default:
        return false;
      }
    }
    if ( count > lim.records ) return false;
    for ( u64 i = 0; i < count; ++i )
      if ( !emit() || !object_file::add(offset, skip) ) return false;
  }
  return true;
}

inline bool
dyld(image &img, view v, limits &lim)
{
  for ( u32 j = 0; j < 5; ++j ) {
    const auto data = img.bytes.part(v.d(8 + j * 8), v.d(12 + j * 8));
    if ( j == 4 ? !exports(img, data, lim) : !opcodes(img, data, j, lim) ) return false;
  }
  return true;
}

}      // namespace micron::macho::__impl
