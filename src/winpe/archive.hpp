//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "image.hpp"

namespace micron::winpe
{

struct member {
  text name;
  u64 header_offset, offset;
  view bytes;
  bool special;
};

struct linker_symbol {
  text name;
  u32 offset, table;
};

struct archive {
  vector<member> members{};
  vector<linker_symbol> symbols{};
  view long_names{};
};

namespace __impl
{

inline bool
number(text s, u64 &value)
{
  value = 0;
  if ( !s.len ) return false;
  usize pos = 0;
  while ( pos < s.len && s.ptr[pos] >= '0' && s.ptr[pos] <= '9' ) value = value * 10 + s.ptr[pos++] - '0';
  if ( !pos ) return false;
  for ( ; pos < s.len; ++pos )
    if ( s.ptr[pos] != ' ' ) return false;
  return true;
}

inline bool
linker(archive &a, view v, u32 id, limits &lim)
{
  v.big = id == 1;
  const u64 n = v.d(0), table = 4 + n * 4;
  if ( !v.table(4, n, 4) ) return false;
  const u32 count = id == 1 ? n : v.d(table);
  u64 at = id == 1 ? table : table + 4 + 2ull * count;
  if ( at > v.len || !lim.take(count) ) return false;
  for ( u64 i = 0; i < count; ++i ) {
    const u32 idx = id == 1 ? i : v.w(table + 4 + 2 * i) - 1u;
    if ( idx >= n ) return false;
    const auto name = v.string(at, lim);
    if ( !name.ptr ) return false;
    const u32 offset = v.d(4 + 4ull * idx);
    usize lo = 0, hi = a.members.size();
    while ( lo < hi ) {
      const auto mid = lo + (hi - lo) / 2;
      if ( a.members[mid].header_offset < offset )
        lo = mid + 1;
      else
        hi = mid;
    }
    if ( lo >= a.members.size() || a.members[lo].header_offset != offset ) return false;
    a.symbols.push_back(linker_symbol{ name, offset, id });
    at += name.len + 1;
  }
  return true;
}

}      // namespace __impl

inline result<archive>
open_archive(view v, limits lim = {})
{
  v.big = false;
  if ( identify(v) != format::archive ) return "invalid COFF archive signature";
  archive a{};
  for ( u64 at = 8; at < v.len; ) {
    if ( !v.has(at, 60) || v.w(at + 58) != 0xa60 || !lim.take() ) return "invalid COFF archive member header";
    u64 length = 0;
    if ( !__impl::number(v.fixed(at + 48, 10), length) || !v.has(at + 60, length + (length & 1)) )
      return "invalid COFF archive member size";
    auto name = v.fixed(at, 16);
    while ( name.len && name.ptr[name.len - 1] == ' ' ) --name.len;
    if ( !name.len ) return "empty archive member name";
    const bool special = object_file::equal(name, "/") || object_file::equal(name, "//") || object_file::equal(name, "/<HYBRIDMAP>/");
    const auto data = v.part(at + 60, length);
    if ( object_file::equal(name, "//") )
      a.long_names = data;
    else if ( !special && name.ptr[0] == '/' ) {
      u64 index = 0;
      if ( !__impl::number({ name.ptr + 1, name.len - 1 }, index) || index >= a.long_names.len ) return "invalid COFF archive long name";
      u64 end = index;
      while ( end < a.long_names.len && a.long_names.b(end) && a.long_names.b(end) != '\n' ) {
        if ( !lim.work() ) return "COFF archive name limit exceeded";
        ++end;
      }
      if ( end == a.long_names.len ) return "unterminated COFF archive name";
      name = a.long_names.fixed(index, end - index);
    }
    if ( !special && name.len && name.ptr[name.len - 1] == '/' ) --name.len;
    a.members.push_back(member{ name, at, at + 60, data, special });
    at += 60 + length + (length & 1);
  }
  u32 id = 0;
  for ( const auto &m : a.members )
    if ( object_file::equal(m.name, "/") && !__impl::linker(a, m.bytes, ++id, lim) ) return "invalid COFF linker member";
  return micron::move(a);
}

}      // namespace micron::winpe
