//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/io/console.hpp"
#include "../../src/std.hpp"

namespace
{
// Keep the deliberate write observable even when the compiler knows the allocation bounds.
[[gnu::noinline]] bool
detect(volatile byte *location)
{
  const byte saved = *location;
  *location = static_cast<byte>(saved ^ 0x80u);
  const auto found = abc::doctor::fsck();
  *location = saved;
  return found != 0 && abc::doctor::fsck() == 0;
}
}      // namespace

int
main()
{
  // A typed fetch reserves exactly 24 bytes in the Doctor ledger on both backends.
  byte *p = reinterpret_cast<byte *>(abc::fetch<byte[24]>());
  if ( !p || abc::doctor::fsck() ) return 2;
  mc::console(">>> H5 fsck:");
  if ( !detect(p + 24) ) return 3;
  abc::dealloc(p);

  byte *q = abc::alloc(200);
  if ( !q ) return 4;
  mc::console(">>> H4 fsck:");
  if ( !detect(q - abc::__hdr_offset) ) return 5;
  abc::dealloc(q);
  return 0;
}
