//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

// guard cross arch compiles

#ifndef __MICRON_ARCH_H
#define __MICRON_ARCH_H

#include "__compilers.hpp"

#if defined(__has_feature)
#define __micron_has_feature(x) __has_feature(x)
#else
#define __micron_has_feature(x) 0
#endif
#if defined(__has_builtin)
#define __micron_has_builtin(x) __has_builtin(x)
#else
#define __micron_has_builtin(x) 0
#endif
#if defined(__has_include)
#define __micron_has_include(x) __has_include(x)
#else
#define __micron_has_include(x) 0
#endif
#if defined(__FAST_MATH__)
#define __micron_fast_math 1
#endif
#if defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__
#define __micron_finite_math_only 1
#endif
#if defined(__NO_SIGNED_ZEROS__)
#define __micron_no_signed_zeros 1
#endif
#if defined(__PIC__) || defined(__pic__)
#define __micron_pic 1
#endif
#if defined(__ILP32__)
#define __micron_ilp32 1
#endif
#if defined(__BIGGEST_ALIGNMENT__)
#define __micron_biggest_alignment __BIGGEST_ALIGNMENT__
#endif
#if defined(__FLT_EVAL_METHOD__)
#define __micron_flt_eval_method __FLT_EVAL_METHOD__
#endif
#if defined(__FLT128_MANT_DIG__)
#define __micron_flt128_mant_dig __FLT128_MANT_DIG__
#endif
#if defined(__SIZEOF_FLOAT128__)
#define __micron_float128_bytes __SIZEOF_FLOAT128__
#endif
#if defined(__STDCPP_FLOAT128_T__)
#define __micron_stdfloat128 1
#endif
#if defined(__STDCPP_FLOAT16_T__)
#define __micron_stdfloat16 1
#endif
#if defined(__FLT16_MAX__) || defined(__STDCPP_FLOAT16_T__)
#define __micron_has_float16 1
#endif
#if defined(__BFLT16_MAX__) || defined(__BF16_MIN__)
#define __micron_has_bfloat16 1
#endif

#if defined(__GNUC__)
#define GCC_VERSION_FULL (__GNUC__ * 10000 + __GNUC_MINOR__ * 100 + __GNUC_PATCHLEVEL__)
#define GCC_VERSION (__GNUC__ * 10000 + __GNUC_MINOR__ * 100)
#endif

// Pointer width is not an architecture: ARM and WebAssembly also define ILP32.
#if defined(__wasm64__)
#error "micron: wasm64 is not supported; target wasm32-unknown-unknown"
#elif defined(__wasm32__)
#define __micron_arch_wasm32 5
#define __micron_arch_wasm_any 1
#define __micron_arch_width_32 1
#define __wordsize 32
#define __syscall_wordsize 32
inline constexpr unsigned __micron_arch = __micron_arch_wasm32;
inline constexpr unsigned __micron_width = __wordsize;
#if defined(__wasi__) || defined(__EMSCRIPTEN__)
#define __micron_wasm_hosted 1
#endif
#if defined(__wasm_simd128__)
#define __micron_wasm_has_simd128 1
#endif
#if defined(__wasm_atomics__)
#define __micron_wasm_atomics 1
#endif
#if defined(__wasm_bulk_memory__)
#define __micron_wasm_bulk_memory 1
#endif
#if defined(__WASM_EXCEPTIONS__)
#define __micron_wasm_eh 1
#endif
#include "wasm/features.hpp"
#elif defined(__riscv)
#if __riscv_xlen != 64 || __SIZEOF_POINTER__ != 8 || __SIZEOF_LONG__ != 8 || __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "micron: RISC-V requires little-endian RV64 LP64"
#endif
#if !defined(__riscv_atomic) || !defined(__riscv_mul) || !defined(__riscv_float_abi_double)
#error "micron: build for RV64GC with -mabi=lp64d"
#endif
#if __STDC_HOSTED__
#error "micron: riscv64 requires the freestanding runtime (-k)"
#endif
#define __micron_arch_riscv64 7
#define __micron_arch_width_64 1
#define __wordsize 64
#define __syscall_wordsize 64
#define __micron_simd_generic 1
inline constexpr unsigned __micron_arch = __micron_arch_riscv64;
inline constexpr unsigned __micron_width = __wordsize;
#elif defined(__x86_64__) || defined(_M_X64) || defined(__amd64__)
#define __micron_arch_amd64 1
#define __micron_arch_width_64 1
#define __wordsize 64
#define __syscall_wordsize 64
inline constexpr unsigned __micron_arch = __micron_arch_amd64;
inline constexpr unsigned __micron_width = __wordsize;
#elif defined(__aarch64__) || defined(__AARCH64EL__) || defined(__AARCH64EB__)
#define __micron_arch_arm64 3
#define __micron_arch_aarch64 3
#define __micron_arch_width_64 1
#define __syscall_wordsize 64
#define __wordsize 64
inline constexpr unsigned __micron_arch = __micron_arch_arm64;
inline constexpr unsigned __micron_width = __wordsize;
#elif defined(__arm__) || defined(__thumb__) || defined(__ARMEL__) || defined(__ARMEB__) || defined(__ARM_ARCH)
#define __micron_arch_arm32 4
#define __micron_arch_width_32 1
#define __wordsize 32
#define __syscall_wordsize 32
inline constexpr unsigned __micron_arch = __micron_arch_arm32;
inline constexpr unsigned __micron_width = __wordsize;
#elif defined(__i386__) || defined(_M_IX86)
#define __micron_arch_x86 2
#define __micron_arch_width_32 1
#define __wordsize 32
#define __syscall_wordsize 32
inline constexpr unsigned __micron_arch = __micron_arch_x86;
inline constexpr unsigned __micron_width = __wordsize;
#else
#error "Unsupported architecture. Is your compiler working properly?"
#endif

#if defined(__micron_arch_amd64) || defined(__micron_arch_x86)
#define __micron_arch_x86_any 1
#endif

#if defined(__micron_arch_arm64) || defined(__micron_arch_arm32)
#define __micron_arch_arm_any 1
#endif

#if defined(__micron_arch_arm64) || defined(__micron_arch_riscv64)
#define __micron_syscall_generic 1
#endif

#if defined(__micron_arch_width_64)
#define __micron_ptr_size 8
#define __micron_ptr_bits 64
#elif defined(__micron_arch_width_32)
#define __micron_ptr_size 4
#define __micron_ptr_bits 32
#endif

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// extended scalars
#if defined(__SIZEOF_INT128__)
#define __micron_has_int128 1
#endif

// clang still reports the long double layout when x87 is disabled but rejects definitions using it
#if defined(__micron_compiler_clang) && defined(__micron_arch_x86_any) \
    && (defined(MICRON_NO_FP) || (defined(__micron_arch_amd64) && !defined(__SSE2__)))
#define __micron_no_long_double 1
#endif

#if defined(__LDBL_MANT_DIG__)
#if __LDBL_MANT_DIG__ == 53
#define __micron_ldbl_binary64 1
#elif __LDBL_MANT_DIG__ == 64
#define __micron_ldbl_x87_80 1
#elif __LDBL_MANT_DIG__ == 113
#define __micron_ldbl_binary128 1
#endif
#endif

#if defined(__SIZEOF_LONG_DOUBLE__)
#define __micron_ldbl_bytes __SIZEOF_LONG_DOUBLE__
#endif

#define __micron_dbl_mant_dig __DBL_MANT_DIG__
#define __micron_ldbl_epsilon __LDBL_EPSILON__
#define __micron_ldbl_mant_dig __LDBL_MANT_DIG__
#define __micron_ldbl_max_exp __LDBL_MAX_EXP__
#define __micron_ldbl_denorm_min __LDBL_DENORM_MIN__

#if defined(__micron_has_int128) && (defined(__micron_flt128_mant_dig) || defined(__micron_float128_bytes) || defined(__micron_ldbl_binary128))
#define __micron_binary128_helpers 1
#endif

#if defined(__micron_flt128_mant_dig) && defined(__micron_has_int128) && !defined(__micron_ldbl_binary128)
#define __micron_f128_distinct 1
#endif

#if defined(__micron_f128_distinct) || defined(__micron_ldbl_x87_80) || defined(__micron_ldbl_binary128)
#define __micron_has_wide_float 1
#endif

// default kernel base page size; arm64 kernels run 4KB, 16KB, or 64KB base pages
#if defined(__micron_arch_arm64) || defined(__micron_arch_wasm32)
#define __micron_page_size_default 65536
#else
#define __micron_page_size_default 4096
#endif

#if defined(__micron_arch_x86_any)

// sse
#if defined(__AVX10_2__)
#define __micron_x86_avx10_2 1
#endif
#if defined(__znver3__) || defined(__znver4__) || defined(__znver5__) || defined(__skylake__) || defined(__skylake_avx512__) \
    || defined(__alderlake__) || defined(__icelake_client__) || defined(__icelake_server__) || defined(__sapphirerapids__)
#define __micron_x86_prefer_adx 1
#endif
#if defined(__SSE__)
#define __micron_x86_sse 1
#endif
#if defined(__SSE2__)
#define __micron_x86_sse2 1
#endif
#if defined(__SSE3__)
#define __micron_x86_sse3 1
#endif
#if defined(__SSSE3__)
#define __micron_x86_ssse3 1
#endif
#if defined(__SSE4_1__)
#define __micron_x86_sse4_1 1
#endif
#if defined(__SSE4_2__)
#define __micron_x86_sse4_2 1
#endif

// avx
#if defined(__AVX__)
#define __micron_x86_avx 1
#endif
#if defined(__AVX2__)
#define __micron_x86_avx2 1
#endif
#if defined(__AVX512F__)
#define __micron_x86_avx512f 1
#endif
#if defined(__AVX512CD__)
#define __micron_x86_avx512cd 1
#endif
#if defined(__AVX512BW__)
#define __micron_x86_avx512bw 1
#endif
#if defined(__AVX512DQ__)
#define __micron_x86_avx512dq 1
#endif
#if defined(__AVX512VL__)
#define __micron_x86_avx512vl 1
#endif
#if defined(__AVX512VNNI__)
#define __micron_x86_avx512vnni 1
#endif
#if defined(__AVX512BF16__)
#define __micron_x86_avx512bf16 1
#endif
#if defined(__AVX512FP16__)
#define __micron_x86_avx512fp16 1
#endif

// crypto
#if defined(__AES__)
#define __micron_x86_aes 1
#endif
#if defined(__PCLMUL__)
#define __micron_x86_pclmul 1
#endif
#if defined(__SHA__)
#define __micron_x86_sha 1
#endif
#if defined(__RDRND__)
#define __micron_x86_rdrnd 1
#endif
#if defined(__RDSEED__)
#define __micron_x86_rdseed 1
#endif

// bmis
#if defined(__BMI__)
#define __micron_x86_bmi1 1
#endif
#if defined(__BMI2__)
#define __micron_x86_bmi2 1
#endif
#if defined(__LZCNT__)
#define __micron_x86_lzcnt 1
#endif
#if defined(__POPCNT__)
#define __micron_x86_popcnt 1
#endif
#if defined(__TBM__)
#define __micron_x86_tbm 1
#endif
#if defined(__FMA__)
#define __micron_x86_fma 1
#endif
#if defined(__FMA4__)
#define __micron_x86_fma4 1
#endif
#if defined(__F16C__)
#define __micron_x86_f16c 1
#endif
#if defined(__ADX__)
#define __micron_x86_adx 1
#endif
#if defined(__MOVBE__)
#define __micron_x86_movbe 1
#endif
#if defined(__XSAVE__)
#define __micron_x86_xsave 1
#endif
#if defined(__FSGSBASE__)
#define __micron_x86_fsgsbase 1
#endif
#if defined(__CRC32__)
#define __micron_x86_crc32 1
#endif
#if defined(__RTM__)
#define __micron_x86_rtm 1
#endif
#if defined(__HLE__)
#define __micron_x86_hle 1
#endif
#if defined(__MPX__)
#define __micron_x86_mpx 1
#endif
#if defined(__VAES__)
#define __micron_x86_vaes 1
#endif
#if defined(__VPCLMULQDQ__)
#define __micron_x86_vpclmulqdq 1
#endif
#if defined(__GFNI__)
#define __micron_x86_gfni 1
#endif
#if defined(__CLFLUSHOPT__)
#define __micron_x86_clflushopt 1
#endif
#if defined(__CLWB__)
#define __micron_x86_clwb 1
#endif
#if defined(__WAITPKG__)
#define __micron_x86_waitpkg 1
#endif
#if defined(__ENQCMD__)
#define __micron_x86_enqcmd 1
#endif
#if defined(__SERIALIZE__)
#define __micron_x86_serialize 1
#endif
#if defined(__UINTR__)
#define __micron_x86_uintr 1
#endif
#if defined(__AMX_BF16__) || defined(__AMX_INT8__) || defined(__AMX_TILE__)
#define __micron_x86_amx 1
#endif

#if defined(__micron_x86_avx512f)
#define __micron_x86_simd_width 512
#elif defined(__micron_x86_avx2) || defined(__micron_x86_avx)
#define __micron_x86_simd_width 256
#elif defined(__micron_x86_sse2)
#define __micron_x86_simd_width 128
#else
#define __micron_x86_simd_width 0
#endif

#endif

// the width ladders in algorithm/memory.hpp and array/carray.hpp read this unconditionally, so a
// non-x86 target needs the name to exist rather than be taken as an undefined 0
#if !defined(__micron_x86_simd_width)
#define __micron_x86_simd_width 0
#endif

#if defined(__micron_arch_arm_any)

#if defined(__arm64ec__)
#define __micron_arm64ec 1
#endif
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#define __micron_arm_neon 1
#endif

// sve
#if defined(__ARM_FEATURE_SVE)
#define __micron_arm_sve 1
#endif
#if defined(__ARM_FEATURE_SVE2)
#define __micron_arm_sve2 1
#endif
#if defined(__ARM_FEATURE_SVE_BF16)
#define __micron_arm_sve_bf16 1
#endif
#if defined(__ARM_FEATURE_SVE2_AES)
#define __micron_arm_sve2_aes 1
#endif
#if defined(__ARM_FEATURE_SVE2_SHA3)
#define __micron_arm_sve2_sha3 1
#endif
#if defined(__ARM_FEATURE_SVE2_SM4)
#define __micron_arm_sve2_sm4 1
#endif
#if defined(__ARM_FEATURE_SVE2_BITPERM)
#define __micron_arm_sve2_bitperm 1
#endif

// sme
#if defined(__ARM_FEATURE_SME)
#define __micron_arm_sme 1
#endif
#if defined(__ARM_FEATURE_SME2)
#define __micron_arm_sme2 1
#endif

// crypto
#if defined(__ARM_FEATURE_AES)
#define __micron_arm_aes 1
#endif
#if defined(__ARM_FEATURE_SHA2)
#define __micron_arm_sha2 1
#endif
#if defined(__ARM_FEATURE_SHA3)
#define __micron_arm_sha3 1
#endif
#if defined(__ARM_FEATURE_SHA512)
#define __micron_arm_sha512 1
#endif
#if defined(__ARM_FEATURE_SM3)
#define __micron_arm_sm3 1
#endif
#if defined(__ARM_FEATURE_SM4)
#define __micron_arm_sm4 1
#endif
#if defined(__ARM_FEATURE_CRYPTO)
#define __micron_arm_crypto 1
#endif
// WARNING: (a wtf warning)__ARM_FEATURE_PMULL alone isn't defined by GCC (apparently?!?!) AArch64 at all
// per ACLE, on AArch64 it is __ARM_FEATURE_AES that covers AESE/AESD/AESMC/AESIMC *and* PMULL/PMULL2
// __ARM_FEATURE_PMULL is in practice an AArch32 spelling
#if defined(__ARM_FEATURE_PMULL) || defined(__ARM_FEATURE_CRYPTO) || (defined(__micron_arch_arm64) && defined(__ARM_FEATURE_AES))
#define __micron_arm_pmull 1
#endif
#if defined(__ARM_FEATURE_RNG)
#define __micron_arm_rng 1
#endif

// fp
#if defined(__ARM_FP)
#define __micron_arm_fp 1
#endif
#if defined(__ARM_FP16_FORMAT_IEEE) || defined(__ARM_FP16_FORMAT_ALTERNATIVE)
#define __micron_arm_fp16 1
#endif
#if defined(__ARM_FEATURE_FP16_VECTOR_ARITHMETIC)
#define __micron_arm_fp16_vec 1
#endif
#if defined(__ARM_FEATURE_BF16)
#define __micron_arm_bf16 1
#endif
#if defined(__ARM_FEATURE_FMA)
#define __micron_arm_fma 1
#endif
#if defined(__ARM_FEATURE_DIRECTED_ROUNDING)
#define __micron_arm_directed_rounding 1
#endif

#if defined(__ARM_FEATURE_CLZ)
#define __micron_arm_clz 1
#endif
#if defined(__ARM_FEATURE_CRC32)
#define __micron_arm_crc32 1
#endif
#if defined(__ARM_FEATURE_DOTPROD)
#define __micron_arm_dotprod 1
#endif
#if defined(__ARM_FEATURE_MATMUL_INT8)
#define __micron_arm_i8mm 1
#endif
#if defined(__ARM_FEATURE_COMPLEX)
#define __micron_arm_fcma 1
#endif
#if defined(__ARM_FEATURE_JCVT)
#define __micron_arm_jcvt 1
#endif
#if defined(__ARM_FEATURE_QRDMX)
#define __micron_arm_rdma 1
#endif

#if defined(__ARM_FEATURE_ATOMICS)
#define __micron_arm_lse 1
#endif
#if defined(__ARM_FEATURE_TME)
#define __micron_arm_tme 1
#endif
#if defined(__ARM_FEATURE_MEMORY_TAGGING)
#define __micron_arm_mte 1
#endif
#if defined(__ARM_FEATURE_BTI)
#define __micron_arm_bti 1
#endif
#if defined(__ARM_FEATURE_PAC_DEFAULT)
#define __micron_arm_pac 1
#endif

#if defined(__micron_arch_arm32)
#if defined(__ARM_ARCH)
#define __micron_arm_arch_version __ARM_ARCH
#endif
#if defined(__thumb2__) || defined(__THUMB_INTERWORK__)
#define __micron_arm_thumb2 1
#endif
#if defined(__thumb__)
#define __micron_arm_thumb 1
#endif
#endif

#if defined(__micron_arm_sve2)
#define __micron_arm_simd_tier 3
#elif defined(__micron_arm_sve)
#define __micron_arm_simd_tier 2
#elif defined(__micron_arm_neon)
#define __micron_arm_simd_tier 1
#else
#define __micron_arm_simd_tier 0
#endif

#endif

// NOTE: this lib is only made for gcc, but it's good to have fallbacks

#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
#define __micron_exceptions 1
#endif
#if defined(__cpp_impl_three_way_comparison)
#define __micron_three_way_comparison 1
#endif
#if defined(__cpp_impl_coroutine)
#define __micron_coroutines 1
#endif
#if defined(__cplusplus)
#define __micron_lang_cpp 1
// NOTE: gcc still reports the c++26 placeholder 202400L, so this cannot test for a 2026xx value
#if __cplusplus > 202302L
#define __micron_lang_cpp26 1
#endif
#if __cplusplus >= 202302L
#define __micron_lang_cpp23 1
#endif
#if __cplusplus >= 202002L
#define __micron_lang_cpp20 1
#endif
#if __cplusplus >= 201703L
#define __micron_lang_cpp17 1
#endif
#if __cplusplus >= 201402L
#define __micron_lang_cpp14 1
#endif
#if __cplusplus >= 201103L
#define __micron_lang_cpp11 1
#endif
#endif

// reflection (p2996)
#if defined(__micron_lang_cpp26) && defined(__cpp_impl_reflection)
#define __micron_reflection 1
#endif

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// optimize flags

#if __micron_has_feature(debug_info)
#define __micron_debug_info 1
#endif
#if defined(__OPTIMIZE__)
#define __micron_optimizing 1
#else
#define __micron_debug_build 1
#endif

#if defined(__OPTIMIZE_SIZE__)
#define __micron_optimize_size 1
#endif

#if defined(NDEBUG)
#define __micron_ndebug 1
#endif

#if defined(__LTO__) || defined(__FLTO__)
#define __micron_lto 1
#endif

#if defined(__PROFILE_GENERATE__) || defined(__PROFILE_ARCS__)
#define __micron_pgo_instrument 1
#endif
#if defined(__PROFILE_USE__)
#define __micron_pgo_use 1
#endif

#if defined(__SANITIZE_ADDRESS__) || __micron_has_feature(address_sanitizer)
#define __micron_sanitize_asan 1
#endif
#if defined(__SANITIZE_THREAD__) || __micron_has_feature(thread_sanitizer)
#define __micron_sanitize_tsan 1
#endif
#if defined(__SANITIZE_MEMORY__) || __micron_has_feature(memory_sanitizer)
#define __micron_sanitize_msan 1
#endif
#if defined(__SANITIZE_UNDEFINED__) || __micron_has_feature(undefined_behavior_sanitizer)
#define __micron_sanitize_ubsan 1
#endif
#if defined(__micron_sanitize_asan) || defined(__micron_sanitize_tsan) || defined(__micron_sanitize_msan)                                  \
    || defined(__micron_sanitize_ubsan)
#define __micron_sanitized 1
#endif

#if defined(__micron_sanitize_asan) || defined(__micron_sanitize_tsan) || defined(__micron_sanitize_msan)
#define __micron_sanitizer_owns_heap 1
#endif

// %%%%%%%%%%%%%%%%%%%%%%%

#if defined(__micron_arch_wasm32)
#define __micron_os_wasm 1
#elif (defined(__linux__) + defined(__FreeBSD__) + defined(__NetBSD__)) > 1
#error "micron: conflicting native kernel targets"
#elif !defined(__linux__)
#error "micron: this branch requires a Linux target"
#else
#define __micron_os_linux 1
#define __micron_os_posix 1
#endif

#if defined(__BYTE_ORDER__)
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define __micron_endian_little 1
#elif __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define __micron_endian_big 1
#elif __BYTE_ORDER__ == __ORDER_PDP_ENDIAN__
#define __micron_endian_pdp 1
#endif
#elif defined(__LITTLE_ENDIAN__) || defined(_LITTLE_ENDIAN)
#define __micron_endian_little 1
#elif defined(__BIG_ENDIAN__) || defined(_BIG_ENDIAN)
#define __micron_endian_big 1
#endif

#if defined(__micron_x86_fma) || (defined(__micron_arch_arm64) && defined(__micron_arm_neon))                                              \
    || (defined(__micron_arch_arm32) && defined(__micron_arm_fma)) || defined(__micron_arch_riscv64)
#define __micron_hw_fma 1
#endif

#if defined(__micron_arch_wasm32) || (defined(__micron_x86_avx2) && defined(__micron_x86_fma))                                             \
    || (defined(__micron_arch_arm_any) && defined(__micron_arm_neon))
#define __micron_math_packed 1
#endif

#if !defined(__STDC_HOSTED__) || __STDC_HOSTED__ == 0
#define __micron_freestanding 1
#endif

#if defined(MICRON_ENABLE_ATTACH) || defined(MICRON_ATTACH_MODULE)
#define __micron_attach_capable 1
#endif

#if defined(__micron_arch_arm32) || defined(__micron_arch_wasm32)
using __micron_guard_t = int;
#else
using __micron_guard_t = long long int;
#endif

#if defined(MICRON_ATTACH_MODULE)
// WARNING: these have to be declared here, before anything else in the include graph
extern "C" {
__attribute__((visibility("hidden"))) int __cxa_guard_acquire(__micron_guard_t *);
__attribute__((visibility("hidden"))) void __cxa_guard_release(__micron_guard_t *);
__attribute__((visibility("hidden"))) void __cxa_guard_abort(__micron_guard_t *);
}
#endif

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// __micron_no_ssp
//
// suppress the stack-protector prologue on a single function
//
// WARNING: __attribute__((naked)) does NOT imply "no compiler-generated prologue"
// under -fstack-protector-all gcc still prepends the canary spill (?!?!?!?!?):
//
//     ldr r3, [pc, #..]   ; &__stack_chk_guard
//     ldr r3, [r3]
//     str r3, [sp, #4]    ; <-- ABOVE sp: a naked fn reserved no frame
//     <the naked body>
//
// on x86 gcc emits no canary for naked fns and the store would land in the 128b red
// zone anyway, which is why amd64 never noticed
#if defined(__has_attribute)
#if __has_attribute(no_stack_protector)
#define __micron_no_ssp __attribute__((no_stack_protector))
#endif
#endif
#if !defined(__micron_no_ssp)
// gcc < 11 / clang < 12: the historical workaround. costs nothing here because every
// naked fn in the tree is also noinline, so losing the inline-into-caller opts is moot
#if defined(__micron_compiler_gcc)
#define __micron_no_ssp __attribute__((optimize("no-stack-protector")))
#else
#define __micron_no_ssp
#endif
#endif

#endif
