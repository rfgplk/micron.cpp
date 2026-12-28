//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "image.hpp"

namespace micron::winpe::__impl
{

inline bool
frames(image &img, view data, limits &lim)
{
  if ( data.len % 16 || !lim.take(data.len / 16) ) return false;
  for ( u64 i = 0; i < data.len; i += 16 ) {
    const auto flags = data.b(i + 15);
    img.frames.push_back(frame_data{ data.d(i), data.d(i + 4), data.d(i + 8), data.w(i + 12), data.b(i + 14), static_cast<u8>(flags & 7),
                                     static_cast<u8>(flags >> 6), bool(flags & 8), bool(flags & 16) });
  }
  return true;
}

inline bool
object_section(image &img, const section &s, limits &lim)
{
  const auto data = img.bytes.part(s.offset, s.stored());
  if ( object_file::equal(s.name, ".debug$F") ) return frames(img, data, lim);
  if ( object_file::equal(s.name, ".cormeta") ) img.managed_sections.push_back(data);
  if ( !(s.flags & 0x200) ) return true;
  if ( object_file::equal(s.name, ".sxdata") ) {
    if ( data.len % 4 || !lim.take(data.len / 4) ) return false;
    for ( u64 i = 0; i < data.len; i += 4 ) {
      if ( !img.by_index(data.d(i)) ) return false;
      img.handlers.push_back(data.d(i));
    }
  } else if ( object_file::equal(s.name, ".drectve") ) {
    if ( data.len > lim.strings ) return false;
    lim.strings -= data.len;
    const u32 bom = data.w(0) == 0xbbef && data.b(2) == 0xbf ? 3 : 0;
    img.directives.push_back(directive{ data.fixed(bom, data.len - bom), bom != 0 });
  }
  return true;
}

}      // namespace micron::winpe::__impl
