//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/wasm/host.hpp"

namespace micron::port
{
using wasm::write_diag;

inline void
flush_diag() noexcept
{
}

[[noreturn]] inline void
halt(int code) noexcept
{
  wasm::panic(code);
}

[[noreturn]] inline void
halt_local(int code) noexcept
{
  wasm::panic(code);
}
}      // namespace micron::port
