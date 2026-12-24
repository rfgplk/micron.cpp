//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../bits/wasm/host.hpp"
#include "../../bits/__pause.hpp"

namespace micron::port
{
using wasm::yield;

inline void
cpu_relax() noexcept
{
  __cpu_pause();
}
}      // namespace micron::port
