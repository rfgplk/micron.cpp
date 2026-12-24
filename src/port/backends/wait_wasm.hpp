//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/wasm/futex.hpp"

namespace micron::port
{
inline i64
wait(u32 *addr, u32 expected, i64 timeout_ns) noexcept
{
  return wasm::wait32(addr, expected, timeout_ns);
}

inline i64
wake(u32 *addr, i32 count) noexcept
{
  return wasm::wake32(addr, count < 0 ? 0x7fffffffu : static_cast<u32>(count));
}
}      // namespace micron::port
