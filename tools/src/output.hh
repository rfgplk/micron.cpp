#pragma once

#include <micron/io/console.hpp>

namespace duck
{
inline bool color = true;

inline void
tint(mc::color value)
{
  if ( color )
    mc::set_color(value);
  else if ( value == mc::color::reset )
    mc::io::flush();
}

template <typename... Args>
inline void
error(const Args &...args)
{
  if ( color )
    return mc::cerror(args...);
  mc::io::errorln(args...);
  mc::exc_silent<mc::except::standard_error>("invalid duck arguments");
}
}
