//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "__syscall_codes_generic64.hpp"

template<__nr_t __nr_Base = 0> struct riscv64_syscalls {
  struct nr : generic64_syscalls<__nr_Base>::nr {
    static constexpr __nr_t riscv_hwprobe = __nr_Base + 258;
    static constexpr __nr_t riscv_flush_icache = __nr_Base + 259;
  };
};

using riscv64_native = riscv64_syscalls<>;
inline constexpr __nr_t SYS_riscv_hwprobe = riscv64_native::nr::riscv_hwprobe;
inline constexpr __nr_t SYS_riscv_flush_icache = riscv64_native::nr::riscv_flush_icache;
