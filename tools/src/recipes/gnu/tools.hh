#pragma once

#include "../../impl.hh"

namespace recipes::gnu
{
constexpr const string_type __compiler_gcc = "/usr/bin/gcc";
constexpr const string_type __compiler_clang = "/usr/bin/clang";
constexpr const string_type __compiler_gpp = "/usr/bin/g++";
constexpr const string_type __compiler_clangpp = "/usr/bin/clang++";
constexpr const string_type __assembler_nasm = "/usr/bin/nasm";

constexpr const string_type __compiler_gcc_riscv64_cross = "/usr/bin/riscv64-linux-gnu-gcc";
constexpr const string_type __compiler_gpp_riscv64_cross = "/usr/bin/riscv64-linux-gnu-g++";

// linaro cross compiler paths
constexpr const string_type __compiler_gcc_arm_cross = "/usr/gcc-linaro/bin/arm-none-linux-gnueabihf-gcc";
constexpr const string_type __compiler_gpp_arm_cross = "/usr/gcc-linaro/bin/arm-none-linux-gnueabihf-c++";
#if defined(__micron_arch_arm64)
constexpr const auto &__compiler_gcc_aarch64_cross = __compiler_gcc;
constexpr const auto &__compiler_gpp_aarch64_cross = __compiler_gpp;
#else
constexpr const string_type __compiler_gcc_aarch64_cross = "/usr/gcc-linaro-aarch64/bin/aarch64-none-linux-gnu-gcc";
constexpr const string_type __compiler_gpp_aarch64_cross = "/usr/gcc-linaro-aarch64/bin/aarch64-none-linux-gnu-g++";
#endif
}
