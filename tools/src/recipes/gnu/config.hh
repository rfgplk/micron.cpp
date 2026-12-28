#pragma once

#include "flags.hh"
#include "tools.hh"
#include <micron/io/console.hpp>
#include <micron/io/fsys.hpp>
#include <micron/io/ftw.hpp>
#include <micron/linux/process/environ.hpp>
#include <micron/memory/addr.hpp>
#include <micron/vector/vector.hpp>

#include "../../output.hh"
#include "../../splat.hh"

namespace recipes
{
namespace gnu
{

inline bool
__is_cpp_standard(const string_type &__std)
{
  for ( usize i = 1; i < __std.size(); ++i )
    if ( __std[i - 1] == '+' and __std[i] == '+' ) return true;
  return false;
}

inline bool
__is_cxx26_standard(const string_type &__std)
{
  return __std == gcc::__standard_cxx26 or __std == gcc::__standard_gnuxx26;
}

enum __arch : u32 { x86 = 0, arm, arm64, wasm32, riscv64 };

// x86 ISA level
//   base -> -march=x86-64
//   v2   -> -march=x86-64-v2
//   v3   -> -march=x86-64-v3
//   v4   -> -march=x86-64-v4
//   native -> -march=native
enum __isa : u32 { native = 0, base, v2, v3, v4 };

enum __compilers : u32 { gnucc = 0, clang, nasm };

inline const char *
__isa_march(u32 isa)
{
  switch ( isa ) {
  case __isa::base:
    return gcc::x86_flags::get_string_flag(gcc::x86_flags::flags::march_x86_64);
  case __isa::v2:
    return gcc::x86_flags::get_string_flag(gcc::x86_flags::flags::march_x86_64_v2);
  case __isa::v3:
    return gcc::x86_flags::get_string_flag(gcc::x86_flags::flags::march_x86_64_v3);
  case __isa::v4:
    return gcc::x86_flags::get_string_flag(gcc::x86_flags::flags::march_x86_64_v4);
  default:
    return gcc::x86_flags::get_string_flag(gcc::x86_flags::flags::march_native);
  }
}

enum __languages : u32 { cpp = 0, c, lasm, gas, opencl };

enum __opt_modes : u32 { optimized = 0, debug };

enum __comp_type : u32 { linked = 0, object, assembly, preprocessed };

// Clang is a native cross compiler, but it still needs the target ABI, GCC runtime/sysroot,
// and the matching GNU linker spelled out. Without the explicit linker it silently reaches
// for the host /usr/bin/ld and fails only at link time.
constexpr const string_type __clang_target_arm = "arm-none-linux-gnueabihf";
constexpr const string_type __clang_target_arm64 = "aarch64-none-linux-gnu";
constexpr const string_type __clang_toolchain_arm = "/usr/gcc-linaro";
constexpr const string_type __clang_toolchain_arm64 = "/usr/gcc-linaro-aarch64";
constexpr const string_type __clang_sysroot_arm = "/usr/gcc-linaro/arm-none-linux-gnueabihf/libc";
constexpr const string_type __clang_sysroot_arm64 = "/usr/gcc-linaro-aarch64/aarch64-none-linux-gnu/libc";
constexpr const string_type __clang_linker_arm = "/usr/gcc-linaro/bin/arm-none-linux-gnueabihf-ld";
constexpr const string_type __clang_linker_arm64 = "/usr/gcc-linaro-aarch64/bin/aarch64-none-linux-gnu-ld";

constexpr const string_type __mc_start_default = "/usr/src/mc_start";

struct std_entry {
  const string_type *full;
  const char *suffix;
};

constexpr std_entry std_table[] = { { gcc::__standard_c90.addr(), gcc::__standard_c90.begin() + 5 },
                                    { gcc::__standard_iso9899_1990.addr(), gcc::__standard_iso9899_1990.begin() + 5 },
                                    { gcc::__standard_iso9899_199409.addr(), gcc::__standard_iso9899_199409.begin() + 5 },
                                    { gcc::__standard_c99.addr(), gcc::__standard_c99.begin() + 5 },
                                    { gcc::__standard_iso9899_1999.addr(), gcc::__standard_iso9899_1999.begin() + 5 },
                                    { gcc::__standard_c11.addr(), gcc::__standard_c11.begin() + 5 },
                                    { gcc::__standard_iso9899_2011.addr(), gcc::__standard_iso9899_2011.begin() + 5 },
                                    { gcc::__standard_c17.addr(), gcc::__standard_c17.begin() + 5 },
                                    { gcc::__standard_c18.addr(), gcc::__standard_c18.begin() + 5 },
                                    { gcc::__standard_iso9899_2017.addr(), gcc::__standard_iso9899_2017.begin() + 5 },
                                    { gcc::__standard_c23.addr(), gcc::__standard_c23.begin() + 5 },
                                    { gcc::__standard_iso9899_2023.addr(), gcc::__standard_iso9899_2023.begin() + 5 },

                                    { gcc::__standard_gnu90.addr(), gcc::__standard_gnu90.begin() + 5 },
                                    { gcc::__standard_gnu89.addr(), gcc::__standard_gnu89.begin() + 5 },
                                    { gcc::__standard_gnu99.addr(), gcc::__standard_gnu99.begin() + 5 },
                                    { gcc::__standard_gnu11.addr(), gcc::__standard_gnu11.begin() + 5 },
                                    { gcc::__standard_gnu17.addr(), gcc::__standard_gnu17.begin() + 5 },
                                    { gcc::__standard_gnu18.addr(), gcc::__standard_gnu18.begin() + 5 },
                                    { gcc::__standard_gnu23.addr(), gcc::__standard_gnu23.begin() + 5 },

                                    { gcc::__standard_cxx98.addr(), gcc::__standard_cxx98.begin() + 5 },
                                    { gcc::__standard_cxx03.addr(), gcc::__standard_cxx03.begin() + 5 },
                                    { gcc::__standard_cxx11.addr(), gcc::__standard_cxx11.begin() + 5 },
                                    { gcc::__standard_cxx14.addr(), gcc::__standard_cxx14.begin() + 5 },
                                    { gcc::__standard_cxx17.addr(), gcc::__standard_cxx17.begin() + 5 },
                                    { gcc::__standard_cxx20.addr(), gcc::__standard_cxx20.begin() + 5 },
                                    { gcc::__standard_cxx23.addr(), gcc::__standard_cxx23.begin() + 5 },
                                    { gcc::__standard_cxx26.addr(), gcc::__standard_cxx26.begin() + 5 },

                                    { gcc::__standard_gnuxx98.addr(), gcc::__standard_gnuxx98.begin() + 5 },
                                    { gcc::__standard_gnuxx03.addr(), gcc::__standard_gnuxx03.begin() + 5 },
                                    { gcc::__standard_gnuxx11.addr(), gcc::__standard_gnuxx11.begin() + 5 },
                                    { gcc::__standard_gnuxx14.addr(), gcc::__standard_gnuxx14.begin() + 5 },
                                    { gcc::__standard_gnuxx17.addr(), gcc::__standard_gnuxx17.begin() + 5 },
                                    { gcc::__standard_gnuxx20.addr(), gcc::__standard_gnuxx20.begin() + 5 },
                                    { gcc::__standard_gnuxx23.addr(), gcc::__standard_gnuxx23.begin() + 5 },
                                    { gcc::__standard_gnuxx26.addr(), gcc::__standard_gnuxx26.begin() + 5 },

                                    { gcc::__standard_c9x.addr(), gcc::__standard_c9x.begin() + 5 },
                                    { gcc::__standard_gnu9x.addr(), gcc::__standard_gnu9x.begin() + 5 },
                                    { gcc::__standard_c1x.addr(), gcc::__standard_c1x.begin() + 5 },
                                    { gcc::__standard_gnu1x.addr(), gcc::__standard_gnu1x.begin() + 5 },
                                    { gcc::__standard_c2x.addr(), gcc::__standard_c2x.begin() + 5 },
                                    { gcc::__standard_gnu2x.addr(), gcc::__standard_gnu2x.begin() + 5 } };

struct cl_standard {
  const char *name;
  const char *compiler_flag;
  const char *host_define;
};

inline constexpr cl_standard cl_standards[] = { { "CL1.0", "-cl-std=CL1.0", "CL_TARGET_OPENCL_VERSION=100" },
                                                { "CL1.1", "-cl-std=CL1.1", "CL_TARGET_OPENCL_VERSION=110" },
                                                { "CL1.2", "-cl-std=CL1.2", "CL_TARGET_OPENCL_VERSION=120" },
                                                { "CL2.0", "-cl-std=CL2.0", "CL_TARGET_OPENCL_VERSION=200" },
                                                { "CL3.0", "-cl-std=CL3.0", "CL_TARGET_OPENCL_VERSION=300" } };

struct config_t {
  string_type compiler_path;
  string_type target;
  string_type target_out;
  string_type bin_dir;
  string_type standard;
  string_type start_dir;      // --start <dir> / MICRON_START; empty until finalize_and_infer resolves it
  string_type wasm_runner{ "src/bits/wasm/node.mjs" };
  u32 wasm_initial_memory = 16 * 1024 * 1024;
  u32 wasm_max_memory = 512 * 1024 * 1024;
  u32 wasm_stack_size = 1024 * 1024;
  const cl_standard *cl_std = nullptr;
  bool opencl_host = false;
  bool cl_relaxed = false;
  bool wasm_simd = false;
  bool wasm_threads = false;
  bool wasm_ubsan_traps = false;
  bool marm = false;          // --marm: -marm, force ARM state on armv7-a
  string_type mtp;            // --mtp <soft|cp15|auto>: -mtp=, how the thread pointer is read on armv7-a
  mc::vector<string_type> include_path;
  mc::vector<string_type> lib_path;
  mc::vector<string_type> bonus_objs;
  mc::vector<string_type> bonus_libs;
  mc::vector<string_type> defines;
  bool warnings = false;
  bool doctor = false;
  bool static_binary = false;
  bool freestanding = false;
  bool freestanding_eh = false;      // freestanding + the micron C++ exception trampoline
  bool direct = false;               // --direct: link direct*.s (enters __micron_directc, no runtime init)
  bool mx = false;                   // --mx: link mx/start*.s (enters __micron_mxc, the entry takes a descriptor)
  bool cont = false;                 // --cont: link mx/cont*.s (defines _continue, and no _start at all)
  bool asan = false;
  bool ubsan = false;
  bool tsan = false;
  bool lsan = false;
  bool cfi = false;          // x86 -fcf-protection=full / arm -mbranch-protection=
  bool fortify = false;      // -D_FORTIFY_SOURCE=2|3
  bool pie = false;
  bool pie_explicit = false;             // --pie given by name, not implied by --harden
  bool static_pie = false;               // -static-pie -fPIE
  bool relro = false;                    // -Wl,-z,relro -Wl,-z,now -Wl,-z,noexecstack
  bool gc = false;                       // -ffunction-sections -fdata-sections -Wl,--gc-sections
  bool spall = true;                     // -fstack-protector-all
  bool no_ssp = false;                   // --no-ssp: -fno-stack-protector (overrides spall)
  bool no_lto = false;                   // --no-lto: drop the otherwise-default -flto=8
  bool frame_pointer = false;            // --fp: -fno-omit-frame-pointer (perf --call-graph fp)
  bool unroll = false;                   // -funroll-loops
  bool pgo_gen = false;                  // -fprofile-generate
  bool pgo_use = false;                  // -fprofile-use
  bool no_eh = false;                    // -fno-exceptions
  bool no_rtti = false;                  // -fno-rtti
  bool reflection = false;               // -freflection: c++26 p2996 reflection (gcc 16+, c++26 only)
  bool strip = false;                    // -Wl,--strip-all
  bool check_compileability = true;      // check include paths for updates - default true
  bool raw_object = false;               // --raw-obj: a real machine-code object (no LTO) for an external linker
  bool opnames = false;                  // -fno-operator-names: disables support for operator names in the standard (xor and or et al)
  u32 jobs{ 0 };                         // 0 = default to online cpu count when running parallel
  u32 timeout{ 0 };                      // --timeout <sec>
                                         // 0 = wait forever, which is duck's historical behavior
  u32 compile_type{ __comp_type::linked };
  u32 width{ 64 };
#if defined(__micron_arch_arm64)
  u32 arch{ __arch::arm64 };
#else
  u32 arch{ __arch::x86 };
#endif
  u32 isa{ __isa::native };      // x86 only; --isa base|v2|v3|v4|native
  u32 compiler{ __compilers::gnucc };
  u32 language{ __languages::cpp };
  u32 mode{ __opt_modes::optimized };
  gcc::opt_flags::flags opt_mode{ gcc::opt_flags::flags::optimize_fast };
};

inline bool
__is_flag(const char *a)
{
  return a != nullptr and a[0] == '-' and a[1] != '\0';
}

inline bool
__flag_takes_value(const char *a)
{
  return mc::strcmp(a, "-o") == 0 or mc::strcmp(a, "-i") == 0 or mc::strcmp(a, "-l") == 0 or mc::strcmp(a, "--lib") == 0
         or mc::strcmp(a, "--def") == 0 or mc::strcmp(a, "--cl-std") == 0 or mc::strcmp(a, "--std") == 0 or mc::strcmp(a, "--isa") == 0 or mc::strcmp(a, "-j") == 0
         or mc::strcmp(a, "--timeout") == 0 or mc::strcmp(a, "--start") == 0 or mc::strcmp(a, "--mtp") == 0
         or mc::strcmp(a, "--wasm-initial-memory") == 0 or mc::strcmp(a, "--wasm-max-memory") == 0
         or mc::strcmp(a, "--wasm-stack-size") == 0 or mc::strcmp(a, "--wasm-runner") == 0;
}

inline u32
__wasm_bytes(const char *value, const char *flag)
{
  u32 result = 0;
  if ( !value or !*value ) duck::error(flag, " requires a positive byte count");
  for ( const char *p = value; *p; ++p ) {
    if ( *p < '0' or *p > '9' or result > (0x80000000u - static_cast<u32>(*p - '0')) / 10 )
      duck::error(flag, " requires a decimal byte count no larger than 2147483648");
    result = result * 10 + static_cast<u32>(*p - '0');
  }
  if ( !result ) duck::error(flag, " requires a positive byte count");
  return result;
}

inline void
__wasm_option(string_type &flags, const char *prefix, u32 value)
{
  string_type option{ prefix };
  char digits[11]{};
  u32 n = 0;
  do {
    digits[n++] = static_cast<char>('0' + value % 10);
    value /= 10;
  } while ( value );
  while ( n ) option += digits[--n];
  if ( !flags.empty() ) flags += ' ';
  flags += option;
}

inline int
__find_source(int argc, char **argv)
{
  for ( int i = 0; i < argc; ++i ) {
    if ( __is_flag(argv[i]) ) {
      if ( __flag_takes_value(argv[i]) ) ++i;      // step over its argument too
      continue;
    }
    if ( !argv[i] || !*argv[i] ) return -1;
    return i;
  }
  return -1;
}

inline bool
__has_flag(int argc, char **argv, const char *flag)
{
  for ( int i = 0; i < argc; ++i ) {
    if ( __is_flag(argv[i]) ) {
      if ( mc::strcmp(argv[i], flag) == 0 ) return true;
      if ( __flag_takes_value(argv[i]) ) ++i;      // don't match a flag's own argument
    }
  }
  return false;
}

inline bool
__determine_source(config_t &conf, string_type &&str)
{
  if ( str.empty() ) duck::error("empty output or object name");
  auto itr = mc::format::find_reverse(str, str.end() - 1, ".");
  if ( itr == nullptr ) {
    conf.target_out = str;
    return true;
  } else {
    auto sstr = str.substr(itr);
    if ( conf.language == __languages::opencl ) {
      if ( sstr != ".bc" and sstr != ".ll" and sstr != ".i" ) duck::error("expected an OpenCL output name ending in .bc, .ll or .i");
      conf.target_out = str;
      return true;
    } else if ( sstr == ".bin" or sstr == ".wasm" ) {
      conf.target_out = str;
      return true;
    } else if ( sstr == ".o" ) {
      conf.bonus_objs.emplace_back(str);
      return false;
    }
  }
  // used to be dropped without a word
  duck::error("unexpected argument '", str, "': one source per invocation - pass a directory, or use a batchfile");
  return false;
}

inline void
__make_name(config_t &conf)
{
  if ( conf.target.empty() ) return;
  auto itr = mc::format::find_reverse(conf.target, conf.target.end() - 1, ".");
  if ( itr == nullptr )
    itr = conf.target.end();
  else {
    auto sstr = conf.target.substr(itr);
    if ( sstr == ".cpp" or sstr == ".cp" or sstr == ".cc" or sstr == ".cxx" or sstr == ".c++" or sstr == ".ii" or sstr == ".C" )
      conf.language = __languages::cpp;
    else if ( sstr == ".cl" )
      conf.language = __languages::opencl;
    else if ( sstr == ".c" or sstr == ".i" )
      conf.language = __languages::c;
    else if ( sstr == ".s" or sstr == ".S" ) {
      // GNU as syntax - assembled (and linked) through the gcc driver, arch/cross aware
      conf.language = __languages::gas;
    } else if ( sstr == ".asm" or sstr == ".ASM" ) {
      conf.language = __languages::lasm;
      conf.compiler = __compilers::nasm;
    }
  }
  auto itr_2 = mc::format::find_reverse(conf.target, itr, "/");
  if ( itr_2 == nullptr )
    itr_2 = conf.target.begin();
  else
    itr_2++;
  conf.target_out = string_type{ itr_2, itr };
}

inline bool
__kernel_option(const char *arg)
{
  constexpr const char *options[]{ "-cl", "--opencl", "--cl-std", "--cl-fast-relaxed-math", "--clang", "-d", "-g", "-w",
                                    "--obj", "--raw-obj", "--asm", "--pp", "--def", "-i", "-o", "-j", "--recursive",
                                    "--perf", "--unroll", "-O0", "-O1", "-O2", "-O3", "-Oz", "-Ofast" };
  for ( auto option : options )
    if ( mc::strcmp(option, arg) == 0 ) return true;
  return false;
}

inline void
__kernel_config(config_t &conf, bool named, bool explicit_type, bool explicit_opt)
{
  conf.compiler = __compilers::clang;
  conf.compiler_path = __compiler_clang;
  conf.standard = conf.cl_std ? conf.cl_std->compiler_flag : "-cl-std=CL1.2";
  using O = gcc::opt_flags::flags;
  if ( !explicit_opt ) conf.opt_mode = conf.mode == __opt_modes::debug ? O::optimize_zero : O::optimize_three;
  if ( conf.opt_mode == O::optimize_fast ) {
    conf.cl_relaxed = true;
    conf.opt_mode = O::optimize_three;
  }
  if ( !explicit_type ) conf.compile_type = __comp_type::object;
  if ( named ) {
    auto dot = mc::format::find_reverse(conf.target_out, conf.target_out.end() - 1, ".");
    if ( dot ) {
      const auto suffix = conf.target_out.substr(dot);
      const auto type = suffix == ".ll" ? __comp_type::assembly : suffix == ".i" ? __comp_type::preprocessed : __comp_type::object;
      if ( explicit_type and conf.compile_type != type ) duck::error("OpenCL output suffix conflicts with the requested format");
      conf.compile_type = type;
    }
  } else {
    conf.target_out.append(conf.compile_type == __comp_type::assembly       ? ".ll"
                           : conf.compile_type == __comp_type::preprocessed ? ".i"
                                                                            : ".bc");
  }
  conf.target_out.insert(conf.target_out.begin(), conf.bin_dir);
}

inline void
finalize_and_infer(config_t &conf, bool user_provided_out, bool user_provided_type, bool user_provided_opt)
{
  if ( conf.language == __languages::opencl ) return __kernel_config(conf, user_provided_out, user_provided_type, user_provided_opt);
  if ( conf.cl_relaxed ) duck::error("--cl-fast-relaxed-math requires a .cl source");
  bool opencl_loader = false;
  for ( const auto &lib : conf.bonus_libs )
    if ( lib == "OpenCL" or lib == ":libOpenCL.so.1" or lib == ":libOpenCL.so" ) opencl_loader = true;
  if ( conf.opencl_host or conf.cl_std ) {
    if ( conf.arch == __arch::wasm32 or (conf.language != __languages::cpp and conf.language != __languages::c) )
      duck::error("--opencl requires a C or C++ host or a .cl kernel");
    if ( conf.cl_std ) conf.defines.emplace_back(conf.cl_std->host_define);
    if ( !opencl_loader ) conf.bonus_libs.emplace_back("OpenCL");
    opencl_loader = true;
  }
  if ( conf.arch == __arch::wasm32 ) {
    conf.compiler = __compilers::clang;
    conf.width = 32;
    conf.freestanding = true;
    conf.no_ssp = true;
    if ( !user_provided_opt ) conf.opt_mode = gcc::opt_flags::flags::optimize_three;
    if ( conf.opt_mode == gcc::opt_flags::flags::optimize_fast ) duck::error("--wasm32 requires precise math; use -O3 instead of -Ofast");
    if ( conf.language != __languages::cpp ) duck::error("--wasm32 currently builds C++ sources");
    if ( conf.direct or conf.mx or conf.cont or conf.static_binary or conf.static_pie or conf.pie or conf.relro or conf.cfi
         or conf.fortify or conf.asan or conf.ubsan or conf.tsan or conf.lsan or conf.pgo_gen or conf.pgo_use
         or !conf.bonus_libs.empty() )
      duck::error("--wasm32 cannot use native entry points, ELF/link-library flags, sanitizers, or profile runtimes");
    if ( conf.freestanding_eh and (conf.no_eh or conf.no_rtti) ) duck::error("--wasm32 -ke requires exceptions and RTTI");
    if ( (conf.wasm_initial_memory % 65536) or (conf.wasm_max_memory % 65536) )
      duck::error("WASM initial and maximum memory must be multiples of 65536 bytes");
    if ( conf.wasm_initial_memory > conf.wasm_max_memory or conf.wasm_stack_size >= conf.wasm_initial_memory
         or conf.wasm_stack_size < 65536
         or (conf.wasm_stack_size % 16) )
      duck::error("WASM needs 65536 <= stack < initial memory <= maximum memory, with a 16-byte aligned stack");
  }
  if ( conf.mode == __opt_modes::debug && !user_provided_opt ) conf.opt_mode = gcc::opt_flags::flags::optimize_zero;

  conf.target_out.insert(conf.target_out.begin(), conf.bin_dir);

  if ( !user_provided_out ) {
    if ( conf.bonus_objs.empty() ) {
      if ( conf.compile_type == __comp_type::object )
        conf.target_out.append(".o");
      else if ( conf.compile_type == __comp_type::assembly )
        conf.target_out.append(".s");
      else if ( conf.compiler == __compilers::nasm )
        conf.target_out.append(".o");      // nasm always emits an object, never a linked binary
      else if ( conf.arch == __arch::wasm32 and conf.compile_type == __comp_type::linked )
        conf.target_out.append(".wasm");
    } else {
      conf.target_out = *conf.bonus_objs.last();
      conf.bonus_objs.pop_back();
    }
  }

  if ( !user_provided_type ) {
    auto itr = mc::format::find_reverse(conf.target_out, conf.target_out.end() - 1, ".");
    if ( itr != nullptr ) {
      auto sstr = conf.target_out.substr(itr);
      if ( sstr == ".o" )
        conf.compile_type = __comp_type::object;
      else if ( sstr == ".bin" or sstr == ".wasm" )
        conf.compile_type = __comp_type::linked;
      else if ( sstr == ".a" ) {
        // TODO: implement static outs
      } else if ( sstr == ".so" ) {
        // TODO: implement shared outs
      }
    }
  }

  // The ICD and its drivers use the ELF interpreter's main-thread TLS.
  if ( opencl_loader and conf.freestanding and conf.compile_type == __comp_type::linked and !conf.static_binary and !conf.static_pie ) {
    bool defined_tls = false;
    for ( const auto &d : conf.defines )
      if ( d == "MICRON_USE_LOADER_TLS" or mc::fmt::starts_with(d, "MICRON_USE_LOADER_TLS=") ) defined_tls = true;
    if ( !defined_tls ) conf.defines.emplace_back("MICRON_USE_LOADER_TLS=1");
  }

  switch ( conf.compiler ) {
  case __compilers::nasm:
    conf.compiler_path = __assembler_nasm;
    break;
  case __compilers::gnucc:
    if ( conf.arch == __arch::x86 ) {
      if ( conf.language == __languages::c or conf.language == __languages::gas ) {
        conf.compiler_path = __compiler_gcc;
        // we'll default to c11 since it's reasonable
        if ( conf.language == __languages::c ) conf.standard = gcc::__standard_c11;
      } else if ( conf.language == __languages::cpp )
        conf.compiler_path = __compiler_gpp;
    } else if ( conf.arch == __arch::arm ) {
      if ( conf.language == __languages::c or conf.language == __languages::gas ) {
        conf.compiler_path = __compiler_gcc_arm_cross;
        if ( conf.language == __languages::c ) conf.standard = gcc::__standard_c11;
      } else if ( conf.language == __languages::cpp )
        conf.compiler_path = __compiler_gpp_arm_cross;
    } else if ( conf.arch == __arch::riscv64 ) {
      conf.compiler_path = conf.language == __languages::cpp ? __compiler_gpp_riscv64_cross : __compiler_gcc_riscv64_cross;
      if ( conf.language == __languages::c ) conf.standard = gcc::__standard_c11;
    } else if ( conf.arch == __arch::arm64 ) {
      if ( conf.language == __languages::c or conf.language == __languages::gas ) {
        conf.compiler_path = __compiler_gcc_aarch64_cross;
        if ( conf.language == __languages::c ) conf.standard = gcc::__standard_c11;
      } else if ( conf.language == __languages::cpp )
        conf.compiler_path = __compiler_gpp_aarch64_cross;
    }
    break;
  case __compilers::clang:
    if ( conf.language == __languages::c or conf.language == __languages::gas ) {
      conf.compiler_path = __compiler_clang;
      if ( conf.language == __languages::c ) conf.standard = gcc::__standard_c11;
    } else if ( conf.language == __languages::cpp )
      conf.compiler_path = __compiler_clangpp;
    break;
  }

  if ( conf.reflection ) {
    if ( conf.language != __languages::cpp ) duck::error("-freflection is a C++ flag, but the target is not C++");
    if ( !__is_cxx26_standard(conf.standard) ) duck::error("-freflection requires --std c++26 or gnu++26");
    if ( conf.compiler == __compilers::clang )
      duck::error("-freflection is the gcc spelling; clang gates reflection behind a different flag");
    if ( conf.arch != __arch::x86 ) duck::error("-freflection is unavailable in micron's GCC cross toolchains");
  }
  if ( conf.opnames and conf.language != __languages::cpp ) duck::error("--opnames is a C++ flag, but the target is not C++");
  if ( conf.compiler == __compilers::clang and conf.arch == __arch::arm and conf.cfi )
    duck::error("clang cannot provide -mbranch-protection for the armv7-a target; drop --cfi/--harden or use --gcc");
  if ( conf.compiler == __compilers::clang and conf.tsan and conf.static_binary )
    duck::error("clang has no -static-libtsan equivalent; drop -s or use --gcc");

  // --marm/--mtp are armv7-a only
  if ( conf.marm and conf.arch != __arch::arm ) duck::error("--marm is an armv7-a flag - the target is not --arm");
  if ( !conf.mtp.empty() ) {
    if ( conf.arch != __arch::arm ) duck::error("--mtp is an armv7-a flag - the target is not --arm");
    if ( conf.mtp != "soft" and conf.mtp != "cp15" and conf.mtp != "auto" ) duck::error("--mtp takes soft, cp15 or auto");
  }

  // --start/--direct are freestanding-only knobs. MICRON_START is deliberately NOT validated here:
  // an env var applies to a whole run and must stay inert on the hosted lines of a batchfile
  if ( !conf.start_dir.empty() and !conf.freestanding )
    duck::error("--start only means something on a freestanding build - add -k (or -ke)");
  if ( conf.direct and !conf.freestanding ) duck::error("--direct only means something on a freestanding build - add -k (or -ke)");
  if ( conf.direct and conf.static_pie and conf.arch == __arch::x86 )
    duck::error("--direct has nothing to swap: a static-PIE x86 freestanding image links no _start stub");
  if ( conf.mx and !conf.freestanding ) duck::error("--mx only means something on a freestanding build - add -k (or -ke)");
  if ( conf.cont and !conf.freestanding ) duck::error("--cont only means something on a freestanding build - add -k (or -ke)");
  if ( static_cast<int>(conf.direct) + static_cast<int>(conf.mx) + static_cast<int>(conf.cont) > 1 )
    duck::error("--direct, --mx and --cont each replace the entry stub - pick one");
  if ( (conf.mx or conf.cont) and conf.static_pie and conf.arch == __arch::x86 )
    duck::error("--mx/--cont have nothing to swap: a static-PIE x86 freestanding image links no _start stub");
  if ( conf.cont ) {
    bool has_am = false, has_mc = false;
    for ( const auto &d : conf.defines ) {
      if ( d == "MICRON_ATTACH_MODULE" ) has_am = true;
      if ( d == "MICRON_MX_CONTINUATION" ) has_mc = true;
    }
    if ( !has_am or !has_mc )
      duck::error("--cont needs --def MICRON_ATTACH_MODULE and --def MICRON_MX_CONTINUATION - they are what compile _continue's body");
  }

  // the crt location: --start > MICRON_START > the built-in /usr/src/mc_start
  if ( conf.start_dir.empty() ) {
    const char *__start_env = mc::env_get("MICRON_START");
    conf.start_dir = (__start_env != nullptr and *__start_env != '\0') ? string_type{ __start_env } : __mc_start_default;
  }
  // normalized once, for all three sources; batch.hh joins by plain concatenation
  if ( *(conf.start_dir.end() - 1) != '/' ) conf.start_dir.insert(conf.start_dir.end(), '/');
}

// create every missing component of a (trailing-slash) directory path
inline void
__mkdir_p(const string_type &dir)
{
  if ( dir.empty() ) return;
  string_type part;
  for ( usize i = 0; i < dir.size(); ++i ) {
    part.insert(part.end(), dir[i]);
    if ( dir[i] != '/' || part.size() == 1 ) continue;      // "/abs" -> don't mkdir("/")
    if ( !mc::posix::exists(part) ) mc::posix::mkdir(part.c_str(), mc::io::perm_dir_default.to_mode());
  }
  if ( !mc::posix::exists(dir) ) mc::posix::mkdir(dir.c_str(), mc::io::perm_dir_default.to_mode());
}

inline void
parse_config(config_t &conf, int argc, char **argv, int source_index)
{
  // initial name
  __make_name(conf);

  bool user_provided_out = false;
  bool user_provided_type = false;
  bool user_provided_opt = false;
  bool user_provided_include = false;
  bool user_provided_lib = false;

  for ( int i = 0; i < argc; ++i ) {
    if ( i == source_index ) continue;
    if ( conf.language == __languages::opencl and __is_flag(argv[i]) and !__kernel_option(argv[i]) )
      duck::error("unsupported OpenCL kernel flag '", argv[i], "'");
    if ( mc::strcmp(argv[i], "-d") == 0 or mc::strcmp(argv[i], "-g") == 0 ) {
      conf.mode = __opt_modes::debug;
    } else if ( mc::strcmp(argv[i], "-o") == 0 ) {
      if ( ++i >= argc ) duck::error("the -o flag must be followed by a path");
      conf.bin_dir = argv[i];
      if ( conf.bin_dir.empty() ) duck::error("bin_dir is empty");
      if ( *(conf.bin_dir.end() - 1) != '/' ) conf.bin_dir.insert(conf.bin_dir.end(), '/');
      // NOTE: no __make_name here
    } else if ( mc::strcmp(argv[i], "-32") == 0 ) {
      conf.width = 32;
    } else if ( mc::strcmp(argv[i], "-64") == 0 ) {
      conf.width = 64;
    } else if ( mc::strcmp(argv[i], "--x86") == 0 ) {
      conf.arch = __arch::x86;
    } else if ( mc::strcmp(argv[i], "--i386") == 0 ) {
      conf.arch = __arch::x86;      // i386 == x86 at 32-bit width; runs natively on an amd64 host
      conf.width = 32;
    } else if ( mc::strcmp(argv[i], "--arm") == 0 ) {
      conf.arch = __arch::arm;
    } else if ( mc::strcmp(argv[i], "--arm64") == 0 or mc::strcmp(argv[i], "--aarch64") == 0 ) {
      conf.arch = __arch::arm64;
    } else if ( mc::strcmp(argv[i], "--riscv64") == 0 ) {
      conf.arch = __arch::riscv64;
    } else if ( mc::strcmp(argv[i], "--wasm32") == 0 ) {
      conf.arch = __arch::wasm32;
    } else if ( mc::strcmp(argv[i], "--wasm-simd128") == 0 ) {
      conf.wasm_simd = true;
    } else if ( mc::strcmp(argv[i], "--wasm-scalar") == 0 ) {
      conf.wasm_simd = false;
    } else if ( mc::strcmp(argv[i], "--wasm-threads") == 0 ) {
      conf.wasm_threads = true;
    } else if ( mc::strcmp(argv[i], "--wasm-ubsan-traps") == 0 ) {
      conf.wasm_ubsan_traps = true;
    } else if ( mc::strcmp(argv[i], "--wasm-runner") == 0 ) {
      if ( ++i >= argc or __is_flag(argv[i]) ) duck::error("--wasm-runner requires a Node runner path");
      conf.wasm_runner = argv[i];
    } else if ( mc::strcmp(argv[i], "--wasm-initial-memory") == 0 or mc::strcmp(argv[i], "--wasm-max-memory") == 0
                or mc::strcmp(argv[i], "--wasm-stack-size") == 0 ) {
      const char *flag = argv[i];
      if ( ++i >= argc ) duck::error(flag, " requires a byte count");
      const u32 bytes = __wasm_bytes(argv[i], flag);
      if ( mc::strcmp(flag, "--wasm-initial-memory") == 0 ) conf.wasm_initial_memory = bytes;
      else if ( mc::strcmp(flag, "--wasm-max-memory") == 0 ) conf.wasm_max_memory = bytes;
      else conf.wasm_stack_size = bytes;
    } else if ( mc::strcmp(argv[i], "--isa") == 0 ) {
      if ( ++i >= argc ) duck::error("the --isa flag must be followed by one of: base, v2, v3, v4, native");
      if ( mc::strcmp(argv[i], "base") == 0 or mc::strcmp(argv[i], "v1") == 0 )
        conf.isa = __isa::base;
      else if ( mc::strcmp(argv[i], "v2") == 0 )
        conf.isa = __isa::v2;
      else if ( mc::strcmp(argv[i], "v3") == 0 )
        conf.isa = __isa::v3;
      else if ( mc::strcmp(argv[i], "v4") == 0 )
        conf.isa = __isa::v4;
      else if ( mc::strcmp(argv[i], "native") == 0 )
        conf.isa = __isa::native;
      else
        duck::error("unknown --isa level (expected base, v2, v3, v4 or native)");
    } else if ( mc::strcmp(argv[i], "-i") == 0 ) {
      if ( ++i >= argc ) duck::error("the -i flag must be followed by a path");
      // first user -i replaces the default ./src; subsequent -i flags accumulate
      if ( !user_provided_include ) {
        conf.include_path.clear();
        user_provided_include = true;
      }
      conf.include_path.push_back(argv[i]);
    } else if ( mc::strcmp(argv[i], "-l") == 0 ) {
      if ( ++i >= argc ) duck::error("the -l flag must be followed by a path");
      // first user -l replaces the default ./libs/; subsequent -l flags accumulate
      if ( !user_provided_lib ) {
        conf.lib_path.clear();
        user_provided_lib = true;
      }
      conf.lib_path.push_back(argv[i]);
    } else if ( mc::strcmp(argv[i], "--lib") == 0 ) {
      if ( ++i >= argc ) duck::error("the --lib flag must be followed by a library name (-l)name");
      conf.bonus_libs.push_back(argv[i]);
    } else if ( mc::strcmp(argv[i], "-w") == 0 ) {
      conf.warnings = true;
    } else if ( mc::strcmp(argv[i], "-s") == 0 ) {
      conf.static_binary = true;
    } else if ( mc::strcmp(argv[i], "-k") == 0 ) {
      // k for "kernel"
      conf.freestanding = true;
    } else if ( mc::strcmp(argv[i], "--eh") == 0 or mc::strcmp(argv[i], "-ke") == 0 ) {
      conf.freestanding = true;
      conf.freestanding_eh = true;
    } else if ( mc::strcmp(argv[i], "--start") == 0 ) {
      if ( ++i >= argc ) duck::error("the --start flag must be followed by a path to a micron crt directory");
      // without this a forgotten value silently eats the next flag, and the failure surfaces two
      // layers away as a missing crt at some nonsense path
      if ( __is_flag(argv[i]) ) duck::error("the --start flag wants a path, but got the flag '", argv[i], "'");
      conf.start_dir = argv[i];
      if ( conf.start_dir.empty() ) duck::error("--start was given an empty path");
    } else if ( mc::strcmp(argv[i], "--direct") == 0 ) {
      // direct*.s enters __micron_directc: TLS + stack + auxv only. no atexit, no threadpool, no io
      // buffers, no .init_array -- global constructors do NOT run. you boot what you need
      conf.direct = true;
    } else if ( mc::strcmp(argv[i], "--mx") == 0 ) {
      // mx/start*.s enters __micron_mxc
      conf.mx = true;
      conf.defines.push_back(string_type{ "MICRON_MX_START" });
    } else if ( mc::strcmp(argv[i], "--cont") == 0 ) {
      // mx/cont*.s defines _continue and no _start: a continuation blob has no ordinary entry point
      conf.cont = true;
    } else if ( mc::strcmp(argv[i], "-f") == 0 ) {
      conf.check_compileability = false;
    } else if ( mc::strcmp(argv[i], "--recursive") == 0 ) {
    } else if ( mc::strcmp(argv[i], "-j") == 0 ) {
      if ( ++i >= argc ) duck::error("the -j flag must be followed by a job count");
      u32 jobs = 0;
      for ( const char *p = argv[i]; *p; ++p ) {
        if ( *p < '0' or *p > '9' ) duck::error("the -j flag must be followed by a positive integer");
        jobs = jobs * 10 + static_cast<u32>(*p - '0');
      }
      conf.jobs = jobs ? jobs : 1;
    } else if ( mc::strcmp(argv[i], "--timeout") == 0 ) {
      if ( ++i >= argc ) duck::error("the --timeout flag must be followed by a duration in seconds");
      u32 secs = 0;
      for ( const char *p = argv[i]; *p; ++p ) {
        if ( *p < '0' or *p > '9' ) duck::error("the --timeout flag must be followed by a positive integer (seconds)");
        secs = secs * 10 + static_cast<u32>(*p - '0');
      }
      conf.timeout = secs;
    } else if ( mc::strcmp(argv[i], "--asan") == 0 ) {
      conf.asan = true;
    } else if ( mc::strcmp(argv[i], "--ubsan") == 0 ) {
      conf.ubsan = true;
    } else if ( mc::strcmp(argv[i], "--tsan") == 0 ) {
      conf.tsan = true;
    } else if ( mc::strcmp(argv[i], "--lsan") == 0 ) {
      conf.lsan = true;
    } else if ( mc::strcmp(argv[i], "--cfi") == 0 ) {
      conf.cfi = true;
    } else if ( mc::strcmp(argv[i], "--fortify") == 0 ) {
      conf.fortify = true;
    } else if ( mc::strcmp(argv[i], "--marm") == 0 ) {
      conf.marm = true;
    } else if ( mc::strcmp(argv[i], "--mtp") == 0 ) {
      if ( ++i >= argc ) duck::error("the --mtp flag must be followed by soft, cp15 or auto");
      conf.mtp = string_type{ argv[i] };
    } else if ( mc::strcmp(argv[i], "--pie") == 0 ) {
      conf.pie = true;
      conf.pie_explicit = true;
    } else if ( mc::strcmp(argv[i], "--static-pie") == 0 ) {
      conf.static_pie = true;
    } else if ( mc::strcmp(argv[i], "--relro") == 0 ) {
      conf.relro = true;
    } else if ( mc::strcmp(argv[i], "--gc") == 0 ) {
      conf.gc = true;
    } else if ( mc::strcmp(argv[i], "--spall") == 0 ) {
      conf.spall = true;
    } else if ( mc::strcmp(argv[i], "--no-ssp") == 0 ) {
      conf.no_ssp = true;
    } else if ( mc::strcmp(argv[i], "--no-lto") == 0 ) {
      conf.no_lto = true;
    } else if ( mc::strcmp(argv[i], "--fp") == 0 ) {
      conf.frame_pointer = true;
    } else if ( mc::strcmp(argv[i], "--unroll") == 0 ) {
      conf.unroll = true;
    } else if ( mc::strcmp(argv[i], "--pgo-gen") == 0 ) {
      conf.pgo_gen = true;
    } else if ( mc::strcmp(argv[i], "--pgo-use") == 0 ) {
      conf.pgo_use = true;
    } else if ( mc::strcmp(argv[i], "--no-eh") == 0 ) {
      conf.no_eh = true;
    } else if ( mc::strcmp(argv[i], "--no-rtti") == 0 ) {
      conf.no_rtti = true;
    } else if ( mc::strcmp(argv[i], "--strip") == 0 ) {
      conf.strip = true;
    } else if ( mc::strcmp(argv[i], "--opnames") == 0 ) {
      conf.opnames = true;
    } else if ( mc::strcmp(argv[i], "--harden") == 0 ) {
      // full hardening profile
      conf.cfi = true;
      conf.fortify = true;
      conf.pie = true;
      conf.relro = true;
    } else if ( mc::strcmp(argv[i], "--minsize") == 0 ) {
      conf.gc = true;
      if ( !user_provided_opt ) {
        conf.opt_mode = gcc::opt_flags::flags::optimize_size;
        user_provided_opt = true;
      }
    } else if ( mc::strcmp(argv[i], "--perf") == 0 ) {
      conf.unroll = true;
      if ( !user_provided_opt ) {
        conf.opt_mode = gcc::opt_flags::flags::optimize_three;
        user_provided_opt = true;
      }
    } else if ( mc::strcmp(argv[i], "--uring") == 0 ) {
      conf.defines.push_back(string_type{ "MICRON_CORO_URING" });
    } else if ( mc::strcmp(argv[i], "-freflection") == 0 ) {
      conf.reflection = true;
      conf.defines.push_back(string_type{ "MICRON_REFLECTION" });
    } else if ( mc::strcmp(argv[i], "--def") == 0 ) {
      if ( ++i >= argc ) duck::error("the --def flag must be followed by NAME or NAME=VALUE");
      conf.defines.push_back(string_type{ argv[i] });
    } else if ( mc::strcmp(argv[i], "--obj") == 0 ) {
      conf.compile_type = __comp_type::object;
      user_provided_type = true;
    } else if ( mc::strcmp(argv[i], "--raw-obj") == 0 ) {
      conf.compile_type = __comp_type::object;
      conf.raw_object = true;
      user_provided_type = true;
    } else if ( mc::strcmp(argv[i], "--asm") == 0 ) {
      conf.compile_type = __comp_type::assembly;
      user_provided_type = true;
    } else if ( mc::strcmp(argv[i], "--pp") == 0 ) {
      conf.compile_type = __comp_type::preprocessed;
      user_provided_type = true;
    } else if ( mc::strcmp(argv[i], "-c") == 0 ) {
      conf.language = __languages::c;
    } else if ( mc::strcmp(argv[i], "-cpp") == 0 ) {
      conf.language = __languages::cpp;
    } else if ( mc::strcmp(argv[i], "-asm") == 0 ) {
      conf.language = __languages::lasm;
      conf.compiler = __compilers::nasm;
    } else if ( mc::strcmp(argv[i], "--gcc") == 0 ) {
      conf.compiler = __compilers::gnucc;
    } else if ( mc::strcmp(argv[i], "--clang") == 0 ) {
      conf.compiler = __compilers::clang;
    } else if ( mc::strcmp(argv[i], "--nasm") == 0 ) {
      conf.language = __languages::lasm;
      conf.compiler = __compilers::nasm;
    } else if ( mc::strcmp(argv[i], "--std") == 0 ) {
      if ( ++i >= argc ) duck::error("the --std flag must be followed by a valid standard type");
      for ( const auto &e : std_table ) {
        if ( mc::strcmp(argv[i], e.suffix) == 0 ) {
          conf.standard = *e.full;
        }
      }
    } else if ( mc::strcmp(argv[i], "-O0") == 0 ) {
      conf.opt_mode = gcc::opt_flags::flags::optimize_zero;
      user_provided_opt = true;
    } else if ( mc::strcmp(argv[i], "-O1") == 0 ) {
      conf.opt_mode = gcc::opt_flags::flags::optimize_one;
      user_provided_opt = true;
    } else if ( mc::strcmp(argv[i], "-O2") == 0 ) {
      conf.opt_mode = gcc::opt_flags::flags::optimize_two;
      user_provided_opt = true;
    } else if ( mc::strcmp(argv[i], "-O3") == 0 ) {
      conf.opt_mode = gcc::opt_flags::flags::optimize_three;
      user_provided_opt = true;
    } else if ( mc::strcmp(argv[i], "-Ofast") == 0 ) {
      conf.opt_mode = gcc::opt_flags::flags::optimize_fast;
      // conf.no_ssp = true; // also disable the stack protector
      user_provided_opt = true;
    } else if ( mc::strcmp(argv[i], "-Oz") == 0 ) {
      conf.opt_mode = gcc::opt_flags::flags::optimize_z;
      user_provided_opt = true;
    } else if ( mc::strcmp(argv[i], "--opencl") == 0 or mc::strcmp(argv[i], "-cl") == 0 ) {
      conf.opencl_host = true;
    } else if ( mc::strcmp(argv[i], "--cl-std") == 0 ) {
      if ( ++i >= argc ) duck::error("--cl-std requires an OpenCL C standard");
      conf.cl_std = nullptr;
      for ( const auto &entry : cl_standards )
        if ( mc::strcmp(argv[i], entry.name) == 0 ) conf.cl_std = &entry;
      if ( !conf.cl_std ) duck::error("--cl-std expects CL1.0, CL1.1, CL1.2, CL2.0 or CL3.0");
    } else if ( mc::strcmp(argv[i], "--cl-fast-relaxed-math") == 0 ) {
      conf.cl_relaxed = true;
    } else if ( mc::strcmp(argv[i], "-gl") == 0 ) {
      // link with shared libs that micron::gfx::gl host_dso looks up
      // using literal names so it works cross platform
      conf.bonus_libs.push_back(string_type{ ":libX11.so.6" });
      conf.bonus_libs.push_back(string_type{ ":libGL.so.1" });
      conf.bonus_libs.push_back(string_type{ ":libwayland-client.so.0" });
      conf.bonus_libs.push_back(string_type{ ":libwayland-egl.so.1" });
      conf.bonus_libs.push_back(string_type{ ":libEGL.so.1" });
    } else if ( mc::strcmp(argv[i], "-vk") == 0 ) {
      conf.bonus_libs.push_back(string_type{ ":libX11.so.6" });
      conf.bonus_libs.push_back(string_type{ ":libwayland-client.so.0" });
      conf.bonus_libs.push_back(string_type{ ":libvulkan.so.1" });
    } else {
      // NOTE: no longer allow unrecog. flags (gcc rejects them regardless)
      if ( __is_flag(argv[i]) ) duck::error("unknown flag '", argv[i], "' - see 'duck help'");
      if ( __determine_source(conf, string_type{ argv[i] }) ) user_provided_out = true;
    }
  }
  if ( __has_flag(argc, argv, "--riscv64") ) {
    if ( conf.arch != __arch::riscv64 or __has_flag(argc, argv, "--x86") or __has_flag(argc, argv, "--i386")
         or __has_flag(argc, argv, "--arm") or __has_flag(argc, argv, "--arm64") or __has_flag(argc, argv, "--aarch64")
         or __has_flag(argc, argv, "--wasm32") or __has_flag(argc, argv, "--isa") or __has_flag(argc, argv, "-32")
         or __has_flag(argc, argv, "--nasm") or conf.language == __languages::lasm )
      duck::error("--riscv64 requires a single 64-bit target and the GNU or Clang driver");
    if ( !conf.freestanding or conf.freestanding_eh ) duck::error("--riscv64 requires -k without exceptions");
    if ( conf.mx or conf.cont or conf.cfi or conf.pie or conf.static_pie or conf.asan or conf.ubsan or conf.tsan or conf.lsan )
      duck::error("--riscv64 supports static startup without attach, CFI, PIE or sanitizers");
    conf.static_binary = true;
  }
  if ( __has_flag(argc, argv, "--wasm32") ) {
    if ( conf.arch != __arch::wasm32 or __has_flag(argc, argv, "--x86") or __has_flag(argc, argv, "--i386")
         or __has_flag(argc, argv, "--arm") or __has_flag(argc, argv, "--arm64") or __has_flag(argc, argv, "--aarch64")
         or __has_flag(argc, argv, "--isa") or __has_flag(argc, argv, "-64") or __has_flag(argc, argv, "--gcc")
         or __has_flag(argc, argv, "--nasm") or __has_flag(argc, argv, "--uring") or __has_flag(argc, argv, "--spall") )
      duck::error("--wasm32 cannot be combined with native architecture, GCC/NASM, io_uring, or stack-protector flags");
  } else if ( conf.wasm_threads or conf.wasm_ubsan_traps or __has_flag(argc, argv, "--wasm-simd128") or __has_flag(argc, argv, "--wasm-scalar")
              or __has_flag(argc, argv, "--wasm-runner") or __has_flag(argc, argv, "--wasm-initial-memory")
              or __has_flag(argc, argv, "--wasm-max-memory") or __has_flag(argc, argv, "--wasm-stack-size") ) {
    duck::error("--wasm-* options require --wasm32");
  }
  // splat only prints the command; it must not build the output tree that command would write into
  if ( !splat::active() ) __mkdir_p(conf.bin_dir);
  finalize_and_infer(conf, user_provided_out, user_provided_type, user_provided_opt);
}

inline bool
__match_source_ext(const string_type &file)
{
  if ( file.empty() ) return false;
  auto itr = mc::format::find_reverse(file, file.end() - 1, ".");
  if ( itr == nullptr ) return false;
  auto sstr = file.substr(itr);
  return sstr == ".cpp" or sstr == ".cc" or sstr == ".cxx" or sstr == ".c++" or sstr == ".c" or sstr == ".C" or sstr == ".i"
         or sstr == ".cl" or sstr == ".ii" or sstr == ".cp" or sstr == ".s" or sstr == ".S" or sstr == ".asm" or sstr == ".ASM";
}

inline void
__reject_output_collisions(const mc::vector<config_t> &confs)
{
  for ( usize i = 0; i < confs.size(); ++i )
    for ( usize j = i + 1; j < confs.size(); ++j )
      if ( confs[i].target_out == confs[j].target_out )
        duck::error("output collision: '", confs[i].target, "' and '", confs[j].target, "' both build to '", confs[i].target_out,
                   "' - build them into separate -o directories");
}

inline __attribute__((always_inline)) mc::vector<config_t>
parse_argv_build(int argc, char **argv, bool execute = false)
{
  const int si = __find_source(argc, argv);
  if ( si < 0 ) duck::error("no source file or directory given");
  const bool recursive = __has_flag(argc, argv, "--recursive");

  mc::vector<string_type> sources{};
  if ( (int)mc::posix::get_type_at(argv[si]) == mc::posix::dir ) {
    if ( recursive ) {
      for ( auto &n : mc::io::ftw_files(mc::io::path(argv[si])) ) {
        string_type f{ n.c_str() };
        if ( __match_source_ext(f) ) sources.move_back(mc::move(f));
      }
    } else {
      string_type prefix = argv[si];
      if ( *(prefix.end() - 1) != '/' ) prefix.push_back('/');
      mc::io::dir d(argv[si]);
      auto &files = d.get_children();
      for ( auto &n : files ) {
        string_type f = prefix;
        f.append(string_type{ n.d_name.c_str() });
        if ( __match_source_ext(f) ) sources.move_back(mc::move(f));
      }
    }
  } else {
    if ( recursive ) duck::error("--recursive needs a directory, not a single source");
    sources.emplace_back(argv[si]);
  }

  mc::vector<config_t> confs;
  for ( auto &target : sources ) {
    config_t conf{};
    conf.target = target;      // already a full path in every branch
    conf.include_path.push_back("./src");
    conf.lib_path.push_back("./libs/");
    // placeholder, update correctly in parse_config
    conf.standard = gcc::__standard_cxx26;
    conf.compile_type = __comp_type::linked;
    conf.bin_dir = "bin/";

    // parse flags and finalize
    parse_config(conf, argc, argv, si);
    if ( execute and conf.language == __languages::opencl ) duck::error("OpenCL kernels require a host program to run tests");
    confs.move_back(mc::move(conf));
  }

  __reject_output_collisions(confs);
  return confs;
}

// single file mode
inline __attribute__((always_inline)) config_t
parse_argv_build_single(int argc, char **argv)
{
  const int si = __find_source(argc, argv);
  if ( si < 0 ) duck::error("no source file given");
  if ( __has_flag(argc, argv, "--recursive") ) duck::error("--recursive applies to a directory build; this command takes one source");

  config_t conf{};
  conf.target = argv[si];
  // placeholder, update correctly in parse_config
  conf.standard = gcc::__standard_cxx26;
  conf.compile_type = __comp_type::linked;
  conf.bin_dir = "bin/";
  conf.include_path.push_back("./src");
  conf.lib_path.push_back("./libs/");

  parse_config(conf, argc, argv, si);
  if ( conf.language == __languages::opencl ) duck::error("OpenCL kernels require a host program to run");
  return conf;
}
};      // namespace gnu
};      // namespace recipes
