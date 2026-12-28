//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "chains.hpp"
#include "commands.hpp"
#include "dyld.hpp"
#include "symbols.hpp"

namespace micron::macho
{

inline result<image>
open_image(view bytes, limits lim = {})
{
  image img{};
  if ( const char *err = __impl::read_commands(img, bytes, lim) ) return err;
  if ( !__impl::symbols(img, lim) ) return "invalid Mach-O symbols or relocations";
  bool chained = false;
  for ( const auto &cmd : img.commands ) {
    switch ( cmd.code() ) {
    case 34:
      if ( !__impl::dyld(img, cmd.raw, lim) ) return "invalid Mach-O dyld information";
      break;
    case 51:
      if ( !__impl::exports(img, cmd.payload, lim) ) return "invalid Mach-O export trie";
      break;
    case 52:
      if ( chained ) return "duplicate Mach-O chained fixups";
      chained = true;
      if ( const char *err = __impl::chains(img, cmd.payload, lim) ) return err;
      break;
    default:
      if ( !__impl::link_data(img, cmd, lim) ) return "invalid Mach-O link edit data";
      break;
    }
  }
  return micron::move(img);
}

inline result<image>
open_slice(view bytes, const architecture &arch, limits lim = {})
{
  auto img = open_image(bytes.part(arch.offset, arch.size), lim);
  if ( img.is_first() ) {
    const auto &h = img.cast<image>().hdr;
    if ( h.cpu != arch.cpu || ((h.subtype ^ arch.subtype) & 0x00ffffff) ) return "Mach-O slice does not match architecture table";
  }
  return img;
}

}      // namespace micron::macho
