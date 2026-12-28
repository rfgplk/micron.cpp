//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "archive.hpp"
#include "coff.hpp"
#include "directories.hpp"

namespace micron::winpe
{

inline result<image>
open_image(view bytes, limits lim = {})
{
  image img{};
  if ( const char *why = __impl::headers(img, bytes, lim) ) return why;
  for ( u32 j = 0; j < img.directories.size(); ++j ) {
    const auto &entry = img.directories[j];
    if ( !entry.size ) continue;
    if ( !entry.rva || !object_file::extent(entry.rva, entry.size, false) ) return "invalid PE data directory address";
    const auto data = img.data(j);
    if ( !data.ptr ) return "PE data directory extends outside the file";
    if ( !__impl::read_directory(img, j, data, lim) ) return "invalid PE data directory contents";
  }
  return micron::move(img);
}

}      // namespace micron::winpe
