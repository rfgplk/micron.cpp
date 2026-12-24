#pragma once

#include "../bits/__arch.hpp"

// the native scalar tier handles MICRON_NO_SIMD, the generic arch tier, x86 below SSE2,
// or ARM without NEON. see bits/__arch.hpp
#if defined(__micron_arch_wasm_any)
#include "../bits/wasm/simd/load.hpp"
#elif defined(__micron_simd_generic)
#include "arch/load_generic.hpp"
#elif defined(__micron_arm_neon) && defined(__micron_arch_arm64)
#include "arch/load_arm64.hpp"
#elif defined(__micron_arm_neon) && defined(__micron_arch_arm32)
#include "arch/load_arm32.hpp"
#elif defined(__micron_arch_x86) || defined(__micron_arch_amd64)
#include "arch/load_amd64.hpp"
#else
#error                                                                                                                                     \
    "simd/load.hpp: no SIMD backend matched. Build for x86_64/i386+SSE2, aarch64+NEON, or armv7-a+NEON (-msse2 / -mfpu=neon / -march=native)."
#endif
