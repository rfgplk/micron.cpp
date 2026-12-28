//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "consts.hpp"
#include "header.hpp"

#if defined(__micron_arch_arm64)
#include "auxval.hpp"
#elif defined(__micron_arch_x86_any)
#include "../../bits/__cpuid.hpp"
#endif

namespace micron::elf
{
#if defined(__micron_arch_arm64) && __micron_freebsd_major >= 15
struct __ifunc_args {
  u64 size, hwcap, hwcap2, hwcap3, hwcap4;
};
#endif

inline uintptr_t
__call_ifunc(uintptr_t address) noexcept
{
  if ( !address ) return 0;
#if defined(__micron_arch_x86_any)
  // NOTE: freebsd passes the standard and extended feature registers
  const auto base = micron::__cpuid_read(1);
  const auto ext = micron::__cpuid_max_leaf() >= 7 ? micron::__cpuid_read(7) : micron::cpuid_regs{};
  using resolver = uintptr_t (*)(u32, u32, u32, u32);
  return reinterpret_cast<resolver>(address)(base.edx, base.ecx, ext.ebx, ext.ecx);
#elif defined(__micron_arch_arm64) && __micron_freebsd_major >= 15
  constexpr u64 ifunc_arg_hwcap = 1ULL << 62;
  const u64 hwcap = micron::auxval_has(at_hwcap) ? micron::getauxval(at_hwcap) | ifunc_arg_hwcap : 0;
  const __ifunc_args a{ sizeof(__ifunc_args), hwcap, micron::getauxval(at_hwcap2), micron::getauxval(at_hwcap3), micron::getauxval(at_hwcap4) };
  using resolver = uintptr_t (*)(u64, const __ifunc_args *, u64, u64, u64, u64, u64, u64);
  return reinterpret_cast<resolver>(address)(a.hwcap, &a, 0, 0, 0, 0, 0, 0);
#elif defined(__micron_arch_arm64)
  using resolver = uintptr_t (*)(u64, u64, u64, u64, u64, u64, u64, u64);
  return reinterpret_cast<resolver>(address)(0, 0, 0, 0, 0, 0, 0, 0);
#else
  using resolver = uintptr_t (*)();
  return reinterpret_cast<resolver>(address)();
#endif
}

inline uintptr_t
__symbol_value(uintptr_t bias, const nsym_t &sym, bool resolve) noexcept
{
  if ( sym.shndx == shn_undef || elf_st_type(sym.info) == stt_tls ) return 0;
  const auto addr = (sym.shndx == shn_abs ? 0 : bias) + sym.value;
  return resolve && elf_st_type(sym.info) == stt_gnu_ifunc ? __call_ifunc(addr) : addr;
}
}      // namespace micron::elf
