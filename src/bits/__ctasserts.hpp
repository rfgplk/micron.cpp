//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "__arch.hpp"

#if !defined(__cplusplus)
#pragma GCC error "Micron was made for C++, please compile with an appropriate compiler"
#endif

#if !defined(__micron_lang_cpp23)
#pragma GCC error                                                                                                                          \
    "Micron _requires_ full support for C++23 features, such as multidimensional subscript operators, constexpr and lambda changes). Please use a compliant compiler"
#endif

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// compilers

#if defined(__micron_compiler_clang)
#define COMPILER "Clang/LLVM"
#elif defined(__micron_compiler_icc) || defined(__micron_compiler_icx)
#define COMPILER "Intel"
#elif defined(__micron_compiler_gcc)
#define GNUCC
#define COMPILER "GNU"
#if __micron_compiler_gcc_major < 15
#pragma GCC warning "This version of micron was made for GCC 15.x and up"
#endif
#elif defined(__micron_compiler_msvc)
#define COMPILER "MSVC"
#else
#define COMPILER "Unknown"
#endif

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// platforms
#if defined(__micron_os_windows)
#error "The micron standard library wasn't made for Windows."
#elif !defined(__micron_os_linux) && defined(__micron_os_posix)
#pragma GCC warning "Micron was developed for Linux, support on other UNIX-like kernels may not be stable!"
#endif

#if !defined(__micron_compiler_gcc_compat)
#error "Only gcc or clang are currently supported compilers. Remove this if you're willing to take risks."
#endif

#if !defined(__micron_endian_little)
#error                                                                                                                                     \
    "Micron was primarily developed and tested for little endian systems. It may, or may not run on big endian machines. Remove this error if you're willing to take risks."
#endif

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// arches
#if defined(__micron_arch_arm_any)
#elif defined(__micron_arch_x86_any)
#elif defined(__micron_arch_wasm32)
#elif defined(__micron_arch_generic)
// the scalar generic tier (MICRON_ALLOW_GENERIC_ARCH). no ISA backend and no syscall table --
// everything reachable is scalar C++. see __arch.hpp
#else
#error                                                                                                                                     \
    "This version of the Micron standard library is designed for x86 (amd64 / i386) or ARM (armv7-a / aarch64). Define MICRON_ALLOW_GENERIC_ARCH for the scalar generic tier."
#endif

struct __ct_type_checker {
  static constexpr bool
  check()
  {
    // WARNING: these typechecks are absolutely architecturally critical; the entire library essentially assumes that the following
    // assertions are all true. if for some reason they aren't, everything breaks
    static_assert(sizeof(byte) == 1, "byte must be exactly 1 byte");
    static_assert(sizeof(byte) == sizeof(unsigned char), "byte must be exactly 1 unsigned char (check arch)");
    static_assert(sizeof(int8_t) == 1, "int8_t must be 1 byte");
    static_assert(sizeof(uint8_t) == 1, "uint8_t must be 1 byte");
    static_assert(sizeof(int16_t) == 2, "int16_t must be 2 bytes");
    static_assert(sizeof(uint16_t) == 2, "uint16_t must be 2 bytes");
    static_assert(sizeof(int32_t) == 4, "int32_t must be 4 bytes");
    static_assert(sizeof(uint32_t) == 4, "uint32_t must be 4 bytes");
    static_assert(sizeof(int64_t) == 8, "int64_t must be 8 bytes");
    static_assert(sizeof(uint64_t) == 8, "uint64_t must be 8 bytes");
    // restore to spec
    static_assert(sizeof(uintptr_t) == sizeof(usize), "uintptr_t should match usize");
    static_assert(sizeof(uint64_t) == sizeof(umax_t), "uint64_t should match umax_t");

    static_assert(sizeof(int8_t) == sizeof(i8), "int8_t must be equaequal to i8");
    static_assert(sizeof(uint8_t) == sizeof(u8), "uint8_t must be equal to u8");
    static_assert(sizeof(int16_t) == sizeof(i16), "int16_t must be equal to i16");
    static_assert(sizeof(uint16_t) == sizeof(u16), "uint16_t must be equal to u16");
    static_assert(sizeof(int32_t) == sizeof(i32), "int32_t must be equal to i32");
    static_assert(sizeof(uint32_t) == sizeof(u32), "uint32_t must be equal to u32");
    static_assert(sizeof(int64_t) == sizeof(i64), "int64_t must be equal to i64");
    static_assert(sizeof(uint64_t) == sizeof(u64), "uint64_t must be equal to u64");

    static_assert(sizeof(intptr_t) == sizeof(void *), "intptr_t must match pointer size");
    static_assert(sizeof(uintptr_t) == sizeof(void *), "uintptr_t must match pointer size");
    static_assert(sizeof(ptr_t) == sizeof(void *), "ptr_t must match pointer size");
    static_assert(sizeof(addr_t) == sizeof(void *), "addr_t must match pointer size");
    // NOTE: not true always
    // static_assert(sizeof(usize) == sizeof(void *), "usize must match pointer size");
    // static_assert(sizeof(max_t) == sizeof(ptrdiff_t), "max_t must match ptrdiff_t");

    // %%%%%%%%%%%%%%%%%%%%%%%%%%%%
    // macro-poisoning
    static_assert(__is_same(size_t, decltype(sizeof(0))), "size_t must be the type of sizeof");
    static_assert(__is_same(usize, size_t), "usize must be size_t");
    static_assert(__is_same(uintptr_t, size_t), "uintptr_t must be size_t on every micron target");
    static_assert(__is_same(ptr_t, size_t), "ptr_t must be size_t");
    static_assert(__is_same(addr_t, size_t), "addr_t must be size_t");
    static_assert(__is_same(__SIZE_TYPE__, size_t), "__SIZE_TYPE__ must still name size_t");
    static_assert(__is_same(ptrdiff_t, decltype(static_cast<char *>(nullptr) - static_cast<char *>(nullptr))),
                  "ptrdiff_t must be the type of pointer subtraction");
    static_assert(__is_same(intptr_t, ptrdiff_t), "intptr_t is ptrdiff_t on every micron target");
    static_assert(__is_same(ssize_t, intptr_t), "ssize_t must be intptr_t");
    static_assert(sizeof(ssize_t) == sizeof(size_t), "ssize_t must be size_t's width");
    static_assert(__is_same(int32_t, int), "int32_t must be `int`");
    static_assert(__is_same(uint32_t, unsigned int), "uint32_t must be `unsigned int`");
    static_assert(__is_same(int8_t, signed char), "int8_t must be `signed char`");
    static_assert(__is_same(uint8_t, unsigned char), "uint8_t must be `unsigned char`");

    // NOTE: each branch must use only macros defined on its arch; referring
    // to a macro that isn't `#define`d as a bare C++ identifier fails on
    // clang (which doesn't auto-substitute 0 outside of `#if` directives).
#if defined(__micron_arch_amd64)
    static_assert(sizeof(long) == 8, "AMD64 long must be 64-bit (LP64)");
#elif defined(__micron_arch_x86)
    static_assert(sizeof(long) == 4, "x86 long must be 32-bit (ILP32)");
#elif defined(__micron_arch_arm64)
    static_assert(sizeof(long) == 8, "ARM64 long must be 64-bit");
#elif defined(__micron_arch_arm32)
    static_assert(sizeof(long) == 4, "ARM32 long must be 32-bit");
#elif defined(__micron_arch_wasm32)
    static_assert(sizeof(void *) == 4 && sizeof(long) == 4, "wasm32 uses ILP32");
    static_assert(sizeof(long double) == 16 && alignof(long double) == 16, "wasm32 long double uses binary128");
    static_assert(sizeof(__micron_guard_t) == 4, "wasm32 local-static guards are four bytes");
#endif

#if defined(__GNUC__) && !defined(__clang__) && __cplusplus >= 202300L && defined(__micron_arch_amd64)
    static_assert(sizeof(f16) == 2, "_Float16 must be 2 bytes");
    static_assert(sizeof(f32) == 4, "_Float32 must be 4 bytes");
    static_assert(sizeof(f64) == 8, "_Float64 must be 8 bytes");
    static_assert(sizeof(f128) == 16, "_Float128 must be 16 bytes");
#elif defined(__clang__)
    static_assert(sizeof(f16) == 4, "f16 fallback must be 4 bytes (float)");
    static_assert(sizeof(f32) == 4, "f32 fallback must be 4 bytes (float)");
    static_assert(sizeof(f64) == 8, "f64 fallback must be 8 bytes (double)");
    static_assert(sizeof(f128) >= 8, "f128 fallback must be at least 8 bytes (long double)");
#else
    static_assert(sizeof(float) == 4, "float must be 4 bytes");
    static_assert(sizeof(double) == 8, "double must be 8 bytes");
#endif

    static_assert(sizeof(flong) >= 8, "long double must be at least 8 bytes");

    static_assert(sizeof(c8) == 1, "char8_t must be 1 byte");
    static_assert(sizeof(c16) == 2, "char16_t must be 2 bytes");
    static_assert(sizeof(c32) == 4, "char32_t must be 4 bytes");

    return true;
  }

  static constexpr bool
  check_posix()
  {
    static_assert(sizeof(__s16_type) == 2, "__s16_type must be 2 bytes");
    static_assert(sizeof(__u16_type) == 2, "__u16_type must be 2 bytes");
    static_assert(sizeof(__s32_type) == 4, "__s32_type must be 4 bytes");
    static_assert(sizeof(__u32_type) == 4, "__u32_type must be 4 bytes");
    static_assert(sizeof(__slongword_type) == sizeof(long), "__slongword_type must match long");
    static_assert(sizeof(__ulongword_type) == sizeof(unsigned long), "__ulongword_type must match unsigned long");

    static_assert(sizeof(__sword_type) == sizeof(ssize_t), "__sword_type must match ssize_t");
    static_assert(sizeof(__uword_type) == sizeof(usize), "__uword_type must match usize");
    static_assert(sizeof(__squad_type) == 8 || sizeof(__squad_type) == sizeof(long), "__squad_type must be 8 bytes or long");
    static_assert(sizeof(__uquad_type) == 8 || sizeof(__uquad_type) == sizeof(unsigned long),
                  "__uquad_type must be 8 bytes or unsigned long");

    static_assert(sizeof(__slong32_type) == 4, "__slong32_type must be 4 bytes");
    static_assert(sizeof(__ulong32_type) == 4, "__ulong32_type must be 4 bytes");
    static_assert(sizeof(__s64_type) == 8, "__s64_type must be 8 bytes");
    static_assert(sizeof(__u64_type) == 8, "__u64_type must be 8 bytes");

    static_assert(sizeof(__ptrdiff_type) == sizeof(ptrdiff_t), "__ptrdiff_type must match ptrdiff_t");
    static_assert(sizeof(__syscall_slong_type) == sizeof(long), "__syscall_slong_type must match long");
    static_assert(sizeof(__syscall_ulong_type) == sizeof(unsigned long), "__syscall_ulong_type must match unsigned long");

    static_assert(sizeof(__dev_t_type) == sizeof(__uquad_type), "__dev_t_type must match __uquad_type");
    static_assert(sizeof(__uid_t_type) == 4, "__uid_t_type must be 4 bytes");
    static_assert(sizeof(__gid_t_type) == 4, "__gid_t_type must be 4 bytes");
    static_assert(sizeof(__ino_t_type) == sizeof(__uquad_type), "__ino_t_type must be 64-bit (LFS) == __uquad_type");
    static_assert(sizeof(__ino64_t_type) == sizeof(__uquad_type), "__ino64_t_type must match __uquad_type");
    static_assert(sizeof(__mode_t_type) == 4, "__mode_t_type must be 4 bytes");

#ifdef __micron_arch_amd64
    static_assert(sizeof(__nlink_t_type) == sizeof(__syscall_ulong_type), "amd64 kernel st_nlink is __kernel_ulong_t (8)");
#else
    static_assert(sizeof(__nlink_t_type) == 4, "arm64/arm32/i386: asm-generic st_nlink is unsigned int (4)");
#endif
    static_assert(sizeof(__fsword_t_type) == sizeof(__syscall_slong_type), "__fsword_t_type must match __syscall_slong_type");

    static_assert(sizeof(__off_t_type) == sizeof(__squad_type), "__off_t_type must be 64-bit (LFS) == __squad_type");
    static_assert(sizeof(__off64_t_type) == sizeof(__squad_type), "__off64_t_type must match __squad_type");
    static_assert(sizeof(__pid_t_type) == 4, "__pid_t_type must be 4 bytes");

    static_assert(sizeof(__rlim_t_type) == sizeof(__uquad_type), "__rlim_t_type must be 64-bit (LFS) == __uquad_type");
    static_assert(sizeof(__rlim64_t_type) == sizeof(__uquad_type), "__rlim64_t_type must match __uquad_type");

    static_assert(sizeof(__blkcnt_t_type) == sizeof(__squad_type), "__blkcnt_t_type must be 64-bit (LFS) == __squad_type");
    static_assert(sizeof(__blkcnt64_t_type) == sizeof(__squad_type), "__blkcnt64_t_type must match __squad_type");

    static_assert(sizeof(__fsblkcnt_t_type) == sizeof(__uquad_type), "__fsblkcnt_t_type must be 64-bit (LFS) == __uquad_type");
    static_assert(sizeof(__fsblkcnt64_t_type) == sizeof(__uquad_type), "__fsblkcnt64_t_type must match __uquad_type");

    static_assert(sizeof(__fsfilcnt_t_type) == sizeof(__uquad_type), "__fsfilcnt_t_type must be 64-bit (LFS) == __uquad_type");
    static_assert(sizeof(__fsfilcnt64_t_type) == sizeof(__uquad_type), "__fsfilcnt64_t_type must match __uquad_type");

    static_assert(sizeof(__id_t_type) == 4, "__id_t_type must be 4 bytes");

    static_assert(sizeof(__clock_t_type) == sizeof(__syscall_slong_type), "__clock_t_type must match __syscall_slong_type");
    static_assert(sizeof(__clockid_t_type) == 4, "__clockid_t_type must be 4 bytes");
    static_assert(sizeof(__time_t_type) == sizeof(__squad_type), "__time_t_type must be 64-bit (time64) == __squad_type");

    static_assert(sizeof(__timer_t_type) == sizeof(void *), "__timer_t_type must match void*");

    static_assert(sizeof(__useconds_t_type) == 4, "__useconds_t_type must be 4 bytes");
    static_assert(sizeof(__suseconds_t_type) == sizeof(__squad_type), "__suseconds_t_type must be 64-bit (time64) == __squad_type");
    static_assert(sizeof(__suseconds64_t_type) == sizeof(__squad_type), "__suseconds64_t_type must match __squad_type");

    static_assert(sizeof(__daddr_t_type) == 4, "__daddr_t_type must be 4 bytes");
    static_assert(sizeof(__key_t_type) == 4, "__key_t_type must be 4 bytes");
    static_assert(sizeof(__blksize_t_type) == sizeof(__syscall_slong_type), "__blksize_t_type must match __syscall_slong_type");
    static_assert(sizeof(__ssize_t_type) == sizeof(__sword_type), "__ssize_t_type must match __sword_type");
    static_assert(sizeof(__cpu_mask_type) == sizeof(__syscall_ulong_type), "__cpu_mask_type must match __syscall_ulong_type");

    return true;
  }
};

// Compile-time trigger
constexpr bool __type_sizes_ok = __ct_type_checker::check();
constexpr bool __posix_type_sizes_ok = __ct_type_checker::check_posix();

// freestanding self test
#if defined(__micron_freestanding)
#if defined(_STDLIB_H) || defined(_SYS_TYPES_H) || defined(_FEATURES_H) || defined(__MM_MALLOC_H_INCLUDED)
#error "libc code leaked into a freestanding micron build"
#endif
#endif
