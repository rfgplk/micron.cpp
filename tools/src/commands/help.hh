#pragma once

#include "io/console.hpp"

template<typename T = void>
void
help(void)
  requires(recipes::__using_gnu)
{
  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // banner
  mc::set_color(mc::color::cyan);
  mc::console("duck:  a no-build C / C++ / asm compile driver for the micron toolchain");
  mc::set_color(mc::color::reset);
  mc::console("");
  mc::console("Drives gcc/g++, clang/clang++ or nasm directly. No Makefiles, no CMake;");
  mc::console("recipes are baked in. Source is the only required argument.");
  mc::console("");

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // usage
  mc::set_color(mc::color::yellow);
  mc::console("USAGE");
  mc::set_color(mc::color::reset);
  mc::console("    duck <command> [flags] <source|dir|object> ...");
  mc::console("    duck help | --help | -h");
  mc::console("");
  mc::console("    Flags and the source may appear in any order. The first non-flag token is");
  mc::console("    the source; later non-flag tokens are the output name or extra objects.");
  mc::console("    An unrecognized flag, or a second source file, is an error.");
  mc::console("");

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // commands
  mc::set_color(mc::color::yellow);
  mc::console("COMMANDS");
  mc::set_color(mc::color::reset);
  mc::console("    build      compile + link, serially; waits for each invocation");
  mc::console("               `build parallel` runs all targets concurrently (see -j)");
  mc::console("    compile    compile all targets concurrently, reap + report at exit");
  mc::console("    link       compile + link concurrently (alias of compile today)");
  mc::console("    debug      shorthand for `build` with the debug recipe (-g, -w, -O0)");
  mc::console("    run        build a single source then exec the resulting binary,");
  mc::console("               replacing the duck process (one source only)");
  mc::console("    emulate    build a single source then run it under user-mode qemu (one source only)");
  mc::console("               requires a cross target: --arm (qemu-arm-static) or --arm64");
  mc::console("               (qemu-aarch64-static). exits with the target's exit code");
  mc::console("    test       build sources, run each (under qemu when cross-targeted)");
  mc::console("               `test parallel` builds then runs everything concurrently");
  mc::console("               targets whose cross toolchain or qemu is absent are skipped, not failed");
  mc::console("    doctor     build with compiler-specific timing and optimization remarks:");
  mc::console("               GCC uses -ftime-report/-fopt-info; Clang uses -ftime-report/-Rpass");
  mc::console("    batch      execute a script of duck command lines (one per line)");
  mc::console("               `batch parallel` pools build/compile/link lines into one");
  mc::console("               concurrent run; other lines execute after the pool drains");
  mc::console("    splat      print the command(s) duck would issue, verbatim, and run nothing");
  mc::console("               takes any duck command line: `duck splat build src/main.cpp -g -ke`");
  mc::console("               a batchfile is splatted line by line, not run:");
  mc::console("                   duck splat duckfiles/verify_compile_clang.duck");
  mc::console("               `parallel` is accepted and ignored; a nested splat is a noop");
  mc::console("    make       scaffold a new project from template          (reserved)");
  mc::console("    recipes    list/select build recipes                     (reserved)");
  mc::console("    help       print this screen");
  mc::console("");

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // sources
  mc::set_color(mc::color::yellow);
  mc::console("SOURCES");
  mc::set_color(mc::color::reset);
  mc::console("    <file>            single source file");
  mc::console("                      C++:  .cpp .cc .cxx .c++ .cp .C .ii");
  mc::console("                      C:    .c  .i");
  mc::console("                      asm:  .s .S      GNU as via the gcc driver (arch aware,");
  mc::console("                                       links by default; --obj for object only)");
  mc::console("                            .asm .ASM  NASM (always emits an object, .o suffix)");
  mc::console("    <dir>             every C/C++/asm source matched in the directory");
  mc::console("                      (each file produces its own config and build)");
  mc::console("                      one level only; add --recursive to descend");
  mc::console("    <file>.o          additional object linked into the final binary");
  mc::console("    <file>.bin        explicit output target name");
  mc::console("    <name>            explicit output target name (a bare token, no extension)");
  mc::console("");

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // flags - output
  mc::set_color(mc::color::yellow);
  mc::console("FLAGS:  output");
  mc::set_color(mc::color::reset);
  mc::console("    -o <dir>          output directory (default: bin/, created on demand)");
  mc::console("    --recursive       in <dir> mode, descend into sub-directories (skips symlinks");
  mc::console("                      and directory cycles). the output name comes from the source");
  mc::console("                      basename, so two subdirs holding the same filename collide -");
  mc::console("                      duck rejects that rather than overwriting; use separate -o dirs");
  mc::console("    --obj             emit a relocatable object   (-c, .o suffix; LTO bytecode)");
  mc::console("    --raw-obj         emit a real machine-code object (-c -fno-lto): a genuinely");
  mc::console("                      linkable .o for an external/third-party linker");
  mc::console("    --asm             emit assembly               (-S, .s suffix)");
  mc::console("    --pp              preprocess only             (-E)");
  mc::console("");

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // flags - toolchain
  mc::set_color(mc::color::yellow);
  mc::console("FLAGS:  toolchain");
  mc::set_color(mc::color::reset);
  mc::console("    --gcc             use gcc / g++                            (default)");
  mc::console("    --clang           use clang / clang++");
  mc::console("    --wasm32          native browser WebAssembly, Clang + LLD, freestanding; default -O3");
  mc::console("    --wasm-simd128    enable SIMD128 (default --wasm-scalar)");
  mc::console("    --wasm-threads    shared linear memory and dedicated workers; no-EH or -ke");
  mc::console("    --wasm-ubsan-traps target UBSan traps without a runtime library (excludes vptr)");
  mc::console("    --wasm-initial-memory <bytes>   initial memory, default 16777216; multiple of 65536");
  mc::console("    --wasm-max-memory <bytes>       maximum memory, default 536870912; multiple of 65536");
  mc::console("    --wasm-stack-size <bytes>       per-thread stack, default 1048576; multiple of 16");
  mc::console("    --wasm-runner <path>            Node host CLI for run/test; missing runner is a failure");
  mc::console("    --nasm            use NASM (also implied by .asm/.s sources)");
  mc::console("    -c                treat source as C");
  mc::console("    -cpp              treat source as C++");
  mc::console("    -asm              treat source as NASM assembly");
  mc::console("");

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // flags - architecture
  mc::set_color(mc::color::yellow);
  mc::console("FLAGS:  architecture");
  mc::set_color(mc::color::reset);
  mc::console("    --x86             target x86/amd64                          (default)");
  mc::console("    --i386            target 32-bit x86         (== --x86 -32; runs natively)");
  mc::console("    --arm             target ARM (Linaro GCC, or Clang with its runtime/sysroot)");
  mc::console("                      (armv7-a, NEON, hard-float); run via `emulate`/`test`");
  mc::console("    --arm64           target AArch64 (Linaro GCC, or Clang cross driver; armv8-a)");
  mc::console("    --riscv64         RV64GC machine mode (--metal only, integer registers, LP64)");
  mc::console("    --aarch64         alias for --arm64");
  mc::console("    -32               32-bit ABI                  (-m32 on x86)");
  mc::console("    -64               64-bit ABI                  (-m64 on x86, default)");
  mc::console("");

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // flags - language standard
  mc::set_color(mc::color::yellow);
  mc::console("FLAGS:  language standard");
  mc::set_color(mc::color::reset);
  mc::console("    --std <suffix>    standard suffix passed to -std=...");
  mc::console("                      C:    c90 c99 c11 c17 c18 c23  (+ iso9899:* + gnuNN)");
  mc::console("                      C++:  c++98 c++03 c++11 c++14 c++17 c++20 c++23 c++26");
  mc::console("                            (+ gnu++NN)");
  mc::console("                      Defaults: -std=c++26 (C++), -std=c11 (C).");
  mc::console("                      -freflection is rejected on anything below c++26.");
  mc::console("");

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // flags - optimization
  mc::set_color(mc::color::yellow);
  mc::console("FLAGS:  optimization");
  mc::set_color(mc::color::reset);
  mc::console("    -O0 -O1 -O2 -O3   compiler optimization levels");
  mc::console("    -Ofast            aggressive optimization                   (default)");
  mc::console("    -Oz               optimize for size");
  mc::console("    --perf            profile:  -O3 (FP-safe, not -Ofast) + -funroll-loops");
  mc::console("    --minsize         profile:  -Os + section gc (implies --gc)");
  mc::console("    --gc              dead-strip unused sections (-ffunction-sections");
  mc::console("                      -fdata-sections, -Wl,--gc-sections); pairs with -k");
  mc::console("    --unroll          -funroll-loops");
  mc::console("    --fp              -fno-omit-frame-pointer; perf's --call-graph fp needs it.");
  mc::console("                      NOT implied by --perf: it costs a register, so it is a");
  mc::console("                      pessimization and --perf should not apply one behind your back");
  mc::console("    --no-lto          drop default LTO (GCC -flto=8, Clang -flto=thin)");
  mc::console("    --pgo-gen         instrument for PGO (-fprofile-generate);  hosted only");
  mc::console("    --pgo-use         use PGO data (-fprofile-use -fprofile-correction)");
  mc::console("    --no-eh           -fno-exceptions   (C++ only; explicit opt-in)");
  mc::console("    --no-rtti         -fno-rtti         (C++ only; explicit opt-in)");
  mc::console("    -d, -g            debug build; switches to the debug recipe");
  mc::console("                      and forces -O0 unless an explicit -O*    is given");
  mc::console("");

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // flags - codegen
  mc::set_color(mc::color::yellow);
  mc::console("FLAGS:  codegen / hardening");
  mc::set_color(mc::color::reset);
  mc::console("    -w                extended warnings: Wall Wextra Wpedantic plus a long");
  mc::console("                      list (Wshadow, Wuseless-cast, Wlogical-op, Wcast-*,");
  mc::console("                      Wfloat-*, Wduplicated-*, Wnull-dereference, ...)");
  mc::console("                      and -Werror=missing-field-initializers,return-type");
  mc::console("    -s                static binary    (-static, static-libgcc/-libstdc++)");
  mc::console("    -k                freestanding / kernel build");
  mc::console("                      (-ffreestanding, -nostdlib, -nostdlib++; drops");
  mc::console("                      default -lpthread linkage)");
  mc::console("    -ke, --eh         freestanding WITH the micron exception trampoline:");
  mc::console("                      -fexceptions -frtti -D__micron_eh, links eh_runtime.cpp.");
  mc::console("                      implies -k, and disables the default LTO mode");
  mc::console("    --start <dir>     where the micron crt lives: the _start stub, start.cpp and");
  mc::console("                      (under -ke) eh_runtime.cpp. Order: --start, else $MICRON_START,");
  mc::console("                      else /usr/src/mc_start -- or /usr/src/mc_start_bb under");
  mc::console("                      --metal, which is where install_start.py puts the");
  mc::console("                      barebones crt so it cannot clobber the userland one.");
  mc::console("                      Put one there with");
  mc::console("                      scripts/install_start.py <dir>. Freestanding c/c++ targets only:");
  mc::console("                      a .s/.asm target links bare and ignores it. NOTE this relocates");
  mc::console("                      the crt SOURCES only -- they still take <micron/...> off the");
  mc::console("                      include path, so pair it with -i . to stay in-tree");
  mc::console("    --direct          link direct*.s instead of start*.s, entering __micron_directc:");
  mc::console("                      TLS, stack and auxv, then main. NO .init_array (global ctors");
  mc::console("                      never run), no atexit, no threadpool, no io buffers (printing");
  mc::console("                      is dead). You boot what you need. Freestanding only");
  mc::console("    --mx              link mx/start*.s, entering __micron_mxc: __micron_startc's boot");
  mc::console("                      in full, but the entry is named by MICRON_MX_ENTRY (default");
  mc::console("                      \"entry\") and takes a micron_mx_entry_args * rather than");
  mc::console("                      argc/argv/envp. Freestanding only");
  mc::console("    --cont            link mx/cont*.s: defines _continue and no _start, for an");
  mc::console("                      mx MX_CONTINUATION blob a running host calls. Needs");
  mc::console("                      --def MICRON_ATTACH_MODULE --def MICRON_MX_CONTINUATION.");
  mc::console("                      Freestanding only");
  mc::console("    --kernel          a Linux kernel module OBJECT. Implies -k plus");
  mc::console("                      -fno-threadsafe-statics -fno-use-cxa-atexit -fno-common");
  mc::console("                      -fno-pie -fno-asynchronous-unwind-tables, and per arch:");
  mc::console("                      amd64  -mno-sse -mno-mmx -mno-80387 -mno-3dnow");
  mc::console("                             -mno-red-zone -mcmodel=kernel");
  mc::console("                      arm64  -mgeneral-regs-only");
  mc::console("                      armv7  -mfloat-abi=soft");
  mc::console("                      Defines MICRON_PORT_KERNEL MICRON_NO_SIMD MICRON_NO_FP");
  mc::console("                      MICRON_NO_TLS. Forces --raw-obj: kbuild links the .ko,");
  mc::console("    --metal           a bare-metal IMAGE. Implies -k plus the --kernel codegen");
  mc::console("                      set minus -mcmodel=kernel, and defines MICRON_PORT_METAL");
  mc::console("                      MICRON_NO_SIMD MICRON_NO_FP MICRON_NO_TLS. Unlike --kernel");
  mc::console("                      it LINKS: <crt>/metal/reset*.s + metal_start.cpp +");
  mc::console("                      mc_mport.cpp + mc_metal_libgcc.cpp, laid out by");
  mc::console("                      -T <crt>/metal/metal_<arch>.ld, -static. Needs a heap:");
  mc::console("                      --def MICRON_BB_PORT_POOL=<bytes>. run/test/emulate refuse");
  mc::console("                      it; boot the image (examples/metal/Makefile).");
  mc::console("    --metal-entry X   amd64 only, X = pvh (default) | lm. Who switches the CPU");
  mc::console("                      into long mode. pvh: a loader enters the 32-bit trampoline");
  mc::console("                      in reset.s, which builds a GDT and one identity mapping.");
  mc::console("                      lm: reset_amd64_lm.s, for a board whose first stage did it.");
  mc::console("    --asan            AddressSanitizer (-fsanitize=address,");
  mc::console("                      -fno-omit-frame-pointer); disables -flto");
  mc::console("    --ubsan           UBSanitizer (-fsanitize=undefined); disables -flto;");
  mc::console("                      combines with --asan");
  mc::console("    --tsan            ThreadSanitizer (-fsanitize=thread); disables -flto;");
  mc::console("                      mutually exclusive with --asan; hosted only");
  mc::console("    --lsan            LeakSanitizer (-fsanitize=leak); subsumed by --asan");
  mc::console("    --cfi             control-flow integrity:  x86 -fcf-protection=full,");
  mc::console("                      arm64 -mbranch-protection=standard, arm -mbranch-protection=pac-ret");
  mc::console("    --fortify         -D_FORTIFY_SOURCE=3 (x86) / =2 (arm); needs -O>0, hosted");
  mc::console("    --spall           -fstack-protector-all. This is already the default; the flag");
  mc::console("                      is a no-op kept for explicitness");
  mc::console("    --no-ssp          -fno-stack-protector -- no canary at all. For benchmarks: the");
  mc::console("                      default -all puts a canary on every function, a tax that scales");
  mc::console("                      with call density and so biases a measurement against its floor");
  mc::console("    --marm            force ARM state on armv7-a (-marm). must be on the command");
  mc::console("                      line: a #pragma does not cover .text.startup, which the");
  mc::console("                      Linaro default emits as Thumb");
  mc::console("    --mtp <model>     armv7-a thread-pointer access: soft | cp15 | auto (-mtp=)");
  mc::console("    --pie             position-independent executable  (-fPIE -pie)");
  mc::console("                      -fPIE survives -k (codegen); -pie does not (a freestanding");
  mc::console("                      image has no _start). this is the recipe a rebased image");
  mc::console("                      needs: non-PIE emits absolute slots too narrow for a");
  mc::console("                      load-time base");
  mc::console("    --static-pie      static PIE (-static-pie -fPIE);  conflicts with -s");
  mc::console("    --relro           full RELRO (-Wl,-z,relro -Wl,-z,now -Wl,-z,noexecstack)");
  mc::console("    --strip           strip symbols at link            (-Wl,--strip-all)");
  mc::console("    --harden          profile:  --cfi --fortify --pie --relro (collapses");
  mc::console("                      to --cfi --relro under -k; drops --pie under -s)");
  mc::console("    -freflection      c++26 reflection (p2996). Needs gcc 16+ and --std c++26");
  mc::console("                      also defines MICRON_REFLECTION");
  mc::console("    --opnames         C++ alternative-token identifiers: -fno-operator-names plus");
  mc::console("                      -DFUNGUS_OPERATOR_NAMES (the two are intentionally inseparable)");
  mc::console("    -f                force build:  skip include-mtime change detection");
  mc::console("    -j <N>            cap for the parallel commands (default: online cpus)");
  mc::console("    --timeout <sec>   `test` only: SIGKILL a target that outruns <sec> and grade it");
  mc::console("                      124 (FAIL, timed out). Default 0 = wait forever.");
  mc::console("");

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // flags - includes/libs
  mc::set_color(mc::color::yellow);
  mc::console("FLAGS:  includes / libs");
  mc::set_color(mc::color::reset);
  mc::console("    -i <dir>          include search path        (default: ./src)");
  mc::console("                      may be passed multiple times; the first -i replaces");
  mc::console("                      the default, subsequent -i's accumulate");
  mc::console("    -l <dir>          library search path        (default: ./libs/)");
  mc::console("                      may be passed multiple times; the first -l replaces");
  mc::console("                      the default, subsequent -l's accumulate");
  mc::console("    --lib <name>      link library by name       (-l<name>)");
  mc::console("    --def <N[=V]>     preprocessor define        (-DN[=V]); repeatable");
  mc::console("    --uring           enable micron's coroutine io_uring reactor");
  mc::console("                      (-DMICRON_CORO_URING).");
  mc::console("    -gl               link the libs micron::gfx::gl needs");
  mc::console("                      (libX11, libGL, libwayland-client, libwayland-egl, libEGL)");
  mc::console("    -vk               link the libs micron::gfx::vk needs");
  mc::console("                      (libX11, libwayland-client, libvulkan)");
  mc::console("");

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // environment
  mc::set_color(mc::color::yellow);
  mc::console("ENVIRONMENT");
  mc::set_color(mc::color::reset);
  mc::console("    MICRON_START      fallback for --start: the micron crt directory, applied to every");
  mc::console("                      line of a run, so a batchfile needs no per-line flag. --start");
  mc::console("                      outranks it, and it stays inert on non-freestanding lines.");
  mc::console("                      Unset or empty means /usr/src/mc_start, or");
  mc::console("                      /usr/src/mc_start_bb when --metal is given");
  mc::console("");

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // batch file format
  mc::set_color(mc::color::yellow);
  mc::console("BATCHFILE FORMAT  (duck batch <file>)");
  mc::set_color(mc::color::reset);
  mc::console("    Each non-empty, non-comment line is parsed as a duck invocation:");
  mc::console("        <command> <args...>           # 'duck' itself is implicit");
  mc::console("    '#' starts a line comment. Blank lines are ignored. Tokens are");
  mc::console("    whitespace-separated. Lines run sequentially in declaration order.");
  mc::console("    A '<file>.duck' path is run as a batch implicitly:");
  mc::console("        duck build.duck   ==   duck batch build.duck");
  mc::console("");

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // built-in recipes
  mc::set_color(mc::color::yellow);
  mc::console("BUILT-IN RECIPES");
  mc::set_color(mc::color::reset);
  mc::console("    Optimized recipe (default) adds -march=native and LTO:");
  mc::console("        GCC: -flto=8 plus -fmodulo-sched/-fgcse-* tuning");
  mc::console("        Clang: -flto=thin; -Ofast maps to -O3 -ffast-math");
  mc::console("    Debug recipe adds:");
  mc::console("        -g3 -ggdb3 -gcolumn-info -ginline-points -gstatement-frontiers");
  mc::console("        -march=native");
  mc::console("    x86 ISA level (--isa <level>, default native):");
  mc::console("        base    -march=x86-64      SSE2                 (any x86-64; micron's floor)");
  mc::console("        v2      -march=x86-64-v2   +SSE4.2, POPCNT      (Nehalem+)");
  mc::console("        v3      -march=x86-64-v3   +AVX2, BMI1/2, FMA   (Haswell+)");
  mc::console("        v4      -march=x86-64-v4   +AVX-512             (Skylake-X+)");
  mc::console("        native  -march=native      this box");
  mc::console("    Always applied:");
  mc::console("        -fstack-protector-strong -fstack-clash-protection");
  mc::console("        -fstrict-overflow");
  mc::console("        -Wno-variadic-macros -Wno-inline");
  mc::console("        C++: -fdiagnostics-color=always");
  mc::console("        GCC only: -fext-numeric-literals -fconcepts-diagnostics-depth=2");
  mc::console("    Doctor adds GCC timing/memory/opt-info reports, or Clang timing and");
  mc::console("        -Rpass/-Rpass-missed/-Rpass-analysis optimization remarks");
  mc::console("    ARM recipe adds:");
  mc::console("        -march=armv7-a -mfpu=neon -mfloat-abi=hard");
  mc::console("    NASM recipe (.asm):");
  mc::console("        -f elf64|elf32 (-64/-32) -I<include path>; output is always a .o");
  mc::console("    GNU as recipe (.s/.S):");
  mc::console("        gcc or clang driver, arch flags only; links unless --obj/--pp");
  mc::console("    Sanitizers (--asan/--ubsan/--tsan/--lsan) drop default LTO (incompatible);");
  mc::console("        --asan and --tsan are mutually exclusive");
  mc::console("    Default link libs (unless -k/freestanding):");
  mc::console("        -lpthread");
  mc::console("");

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // examples
  mc::set_color(mc::color::yellow);
  mc::console("EXAMPLES");
  mc::set_color(mc::color::reset);
  mc::console("    duck build tests/rigor/iarray.cpp");
  mc::console("    duck build src/                       # every source under src/");
  mc::console("    duck run examples/hello.cpp           # build + exec in place");
  mc::console("    duck debug src/main.cpp -w");
  mc::console("    duck test tests/rigor/                # CI-style summary");
  mc::console("    duck test parallel tests/rigor/ -j 8  # same, 8 jobs at a time");
  mc::console("    duck build parallel src/              # concurrent build of a dir");
  mc::console("    duck batch parallel build.duck        # batchfile, pooled builds");
  mc::console("    duck compile -O3 -s src/server.cpp -o build/");
  mc::console("    duck doctor src/heavy_template.cpp    # compile-time diagnostics");
  mc::console("    duck build src/boot.s -o boot/        # GNU as via gcc driver");
  mc::console("    duck build src/blob.asm               # nasm path, emits boot/blob.o");
  mc::console("    duck build src/x.cpp --asan --ubsan   # sanitized build, no lto");
  mc::console("    duck build src/k.cpp -k -s --std c++23  # freestanding static");
  mc::console("    duck build src/k.cpp -k --start ./start -i .  # crt from the tree, not /usr/src");
  mc::console("    duck build src/k.cpp -k --direct        # no runtime init at all");
  mc::console("    duck build src/k.cpp -k --mx            # full runtime, entry takes a descriptor");
  mc::console("    duck build src/svc.cpp --harden       # full hosted hardening profile");
  mc::console("    duck build --arm64 src/k.cpp -k --gc --cfi  # freestanding, gc'd, PAC/BTI");
  mc::console("    duck build src/hot.cpp --perf         # -O3 + unroll (FP-safe)");
  mc::console("    duck test tests/coro/ --uring         # coroutine suite with the reactor on");
  mc::console("    duck build.duck                       # implicit batch (== duck batch ...)");
  mc::console("    duck batch scripts/build_all.duck     # script of duck commands");
  mc::console("    duck splat build src/main.cpp -g -ke  # print the g++ line, compile nothing");
  mc::console("    duck splat duckfiles/verify_compile_clang.duck  # print every Clang matrix command");
  mc::console("    sh -c \"$(duck splat build src/x.cpp)\"  # ...and run one verbatim");
}
