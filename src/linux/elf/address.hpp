//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "consts.hpp"
#include "header.hpp"

#if defined(__micron_arch_arm_any)
#include "auxval.hpp"
#endif

namespace micron::elf
{
inline uintptr_t
__call_ifunc(uintptr_t address) noexcept
{
  if ( !address ) return 0;
#if defined(__micron_arch_arm64)
  struct capabilities {
    u64 size, hwcap, hwcap2, hwcap3, hwcap4;
  };

  const capabilities a{ sizeof(capabilities), micron::getauxval(at_hwcap), micron::getauxval(at_hwcap2), micron::getauxval(at_hwcap3),
                        micron::getauxval(at_hwcap4) };
  using resolver = uintptr_t (*)(u64, const capabilities *);
  return reinterpret_cast<resolver>(address)(a.hwcap | (1ull << 62), &a);
#elif defined(__micron_arch_arm32)
  using resolver = uintptr_t (*)(uintptr_t);
  return reinterpret_cast<resolver>(address)(micron::getauxval(at_hwcap));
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
