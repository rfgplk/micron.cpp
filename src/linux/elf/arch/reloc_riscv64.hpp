//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bits.hpp"
#include "../consts.hpp"
#include "../header.hpp"

#if !defined(__micron_arch_riscv64)
#error "reloc_riscv64.hpp included on a non-riscv64 build"
#endif

namespace micron
{
namespace elf
{

inline constexpr word r_riscv_none = 0;
inline constexpr word r_riscv_32 = 1;
inline constexpr word r_riscv_64 = 2;
inline constexpr word r_riscv_relative = 3;
inline constexpr word r_riscv_jump_slot = 5;

inline constexpr bool arch_uses_rel = false;

struct reloc_ctx_t;
struct reloc_view;

inline reloc_result apply_reloc(const reloc_ctx_t &ctx, const reloc_view &r) noexcept;

};      // namespace elf
};      // namespace micron
