//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "__arch.hpp"
#if defined(__micron_arch_wasm32)
#include "wasm/ar.hpp"
#else

#include "__arch.hpp"

#include "../attributes.hpp"
#include "../types.hpp"

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%5
// activation record control
//
// in dev, NOTE:
//   .. frame_pointer()/return_address<L>()/caller() and frame-chain walking assume the target was
//     built with frame pointers; -Ofast OMITS them, so chain walking is best effort attempt
//   .. thread_pointer() assumes a TCB is installed (not available via freestanding; pthread/glibc pulls it in hosted)
//   .. set_stack_pointer()/call_on_stack() are dangerous

namespace micron
{
namespace ar
{

[[nodiscard, gnu::always_inline]] inline void *
stack_pointer() noexcept
{
  void *sp;
#if defined(__micron_arch_amd64)
  asm volatile("movq %%rsp, %0" : "=r"(sp));
#elif defined(__micron_arch_x86)
  asm volatile("movl %%esp, %0" : "=r"(sp));
#elif defined(__micron_arch_arm64) || defined(__micron_arch_arm32)
  asm volatile("mov %0, sp" : "=r"(sp));
#elif defined(__micron_arch_riscv64)
  asm volatile("mv %0, sp" : "=r"(sp));
#endif
  return sp;
}

[[nodiscard, gnu::always_inline]] inline void *
frame_pointer() noexcept
{
  return __builtin_frame_address(0);
}

[[nodiscard, gnu::always_inline]] inline void *
program_counter() noexcept
{
  void *pc;
#if defined(__micron_arch_amd64)
  asm volatile("leaq (%%rip), %0" : "=r"(pc));
#elif defined(__micron_arch_x86)
  asm volatile("call 1f\n\t"      // i386 has no PC-relative LEA; read EIP via call/pop
               "1: popl %0"
               : "=r"(pc));
#elif defined(__micron_arch_arm64)
  asm volatile("adr %0, ." : "=r"(pc));
#elif defined(__micron_arch_riscv64)
  asm volatile("auipc %0, 0" : "=r"(pc));
#elif defined(__micron_arch_arm32)
  asm volatile("mov %0, pc" : "=r"(pc));
#endif
  return pc;
}

template<unsigned Level = 0>
[[nodiscard, gnu::always_inline]] inline void *
return_address() noexcept
{
  return __builtin_return_address(Level);
}

template<unsigned Level = 0>
[[nodiscard, gnu::always_inline]] inline void *
frame_address() noexcept
{
  return __builtin_frame_address(Level);
}

[[nodiscard, gnu::always_inline]] inline void *
thread_pointer() noexcept
{
  void *tp;
#if defined(__micron_arch_amd64)
#if defined(__micron_x86_fsgsbase)
  asm volatile("rdfsbase %0" : "=r"(tp));
#else
  asm volatile("movq %%fs:0, %0" : "=r"(tp));
#endif
#elif defined(__micron_arch_x86)
  asm volatile("movl %%gs:0, %0" : "=r"(tp));
#elif defined(__micron_arch_arm64)
  asm volatile("mrs %0, tpidr_el0" : "=r"(tp));
#elif defined(__micron_arch_riscv64)
  asm volatile("mv %0, tp" : "=r"(tp));
#elif defined(__micron_arch_arm32)
  asm volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(tp));
#endif
  return tp;
}

[[gnu::always_inline]] inline bool
set_thread_pointer([[maybe_unused]] void *tp) noexcept
{
#if defined(__micron_arch_arm64)
  asm volatile("msr tpidr_el0, %0" ::"r"(tp));
  return true;
#elif defined(__micron_arch_riscv64)
  asm volatile("mv tp, %0" : : "r"(tp) : "memory");
  return true;
#elif defined(__micron_arch_amd64) && defined(__micron_x86_fsgsbase)
  asm volatile("wrfsbase %0" ::"r"(tp));
  return true;
#else
  return false;
#endif
}

#if defined(__micron_arch_x86_any)
[[nodiscard, gnu::always_inline]] inline u16
code_segment() noexcept
{
  u16 s;
  asm volatile("mov %%cs, %0" : "=r"(s));
  return s;
}

[[nodiscard, gnu::always_inline]] inline u16
data_segment() noexcept
{
  u16 s;
  asm volatile("mov %%ds, %0" : "=r"(s));
  return s;
}

[[nodiscard, gnu::always_inline]] inline u16
extra_segment() noexcept
{
  u16 s;
  asm volatile("mov %%es, %0" : "=r"(s));
  return s;
}

[[nodiscard, gnu::always_inline]] inline u16
stack_segment() noexcept
{
  u16 s;
  asm volatile("mov %%ss, %0" : "=r"(s));
  return s;
}

[[nodiscard, gnu::always_inline]] inline u16
fs_segment() noexcept
{
  u16 s;
  asm volatile("mov %%fs, %0" : "=r"(s));
  return s;
}

[[nodiscard, gnu::always_inline]] inline u16
gs_segment() noexcept
{
  u16 s;
  asm volatile("mov %%gs, %0" : "=r"(s));
  return s;
}
#endif

struct record {
  void *sp;      // stack pointer
  void *fp;      // frame (base) pointer
  void *pc;      // program counter / return address
};

[[nodiscard, gnu::always_inline]] inline record
here() noexcept
{
  return record{ stack_pointer(), frame_pointer(), program_counter() };
}

// NOTE: REQUIRES the walked code be built with -fno-omit-frame-pointer
[[gnu::always_inline]] inline bool
caller(record &r) noexcept
{
  if ( r.fp == nullptr ) return false;
  void **fp = static_cast<void **>(r.fp);
  void *saved_fp = fp[0];      // caller's frame pointer
  void *ret = fp[1];           // return address
  // frames grow toward higher addresses up the chain; reject garbage / cycles
  if ( saved_fp == nullptr || saved_fp <= r.fp ) return false;
  r.sp = static_cast<void *>(fp + 2);
  r.fp = saved_fp;
  r.pc = ret;
  return true;
}

// %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
// dangerous code below

// mutate the live stack pointer; only sound/safe in SPECIFIC use cases (coroutines/fibers/not returing from old frames); calling fn must be
// naked or pure asm almost always
[[gnu::always_inline]] inline void
set_stack_pointer(void *sp) noexcept
{
#if defined(__micron_arch_amd64)
  asm volatile("movq %0, %%rsp" ::"r"(sp) : "memory");
#elif defined(__micron_arch_x86)
  asm volatile("movl %0, %%esp" ::"r"(sp) : "memory");
#elif defined(__micron_arch_arm64) || defined(__micron_arch_arm32)
  asm volatile("mov sp, %0" ::"r"(sp) : "memory");
#elif defined(__micron_arch_riscv64)
  asm volatile("mv sp, %0" : : "r"(sp) : "memory");
#endif
}

inline __attribute__((noinline)) void
call_on_stack([[maybe_unused]] void *stack_top, [[maybe_unused]] void (*fn)(void *), [[maybe_unused]] void *arg) noexcept
{
#if defined(__micron_arch_amd64)
  asm volatile("movq %%rsp, %%r15\n\t"      // save old sp (callee-saved, preserved by fn)
               "andq $-16, %0\n\t"
               "movq %0, %%rsp\n\t"         // pivot
               "movq %2, %%rdi\n\t"         // arg -> a1
               "callq *%1\n\t"              // fn(arg)
               "movq %%r15, %%rsp\n\t"      // restore
               : "+r"(stack_top)
               : "r"(fn), "r"(arg)
               : "r15", "rdi", "rax", "rcx", "rdx", "rsi", "r8", "r9", "r10", "r11", "memory", "cc");
#elif defined(__micron_arch_x86)
  asm volatile("movl %%esp, %%edi\n\t"      // save old sp (edi callee-saved on i386)
               "andl $-16, %0\n\t"
               "movl %0, %%esp\n\t"
               "subl $12, %%esp\n\t"      // keep 16-byte alignment after the arg push
               "pushl %2\n\t"             // arg
               "calll *%1\n\t"
               "movl %%edi, %%esp\n\t"      // restore
               : "+r"(stack_top)
               : "r"(fn), "r"(arg)
               : "edi", "eax", "ecx", "edx", "memory", "cc");
#elif defined(__micron_arch_riscv64)
  asm volatile("mv s1, sp\n\t"
               "andi sp, %0, -16\n\t"
               "mv a0, %2\n\t"
               "jalr %1\n\t"
               "mv sp, s1"
               :
               : "r"(stack_top), "r"(fn), "r"(arg)
               : "s1", "ra", "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7", "t0", "t1", "t2", "t3", "t4", "t5", "t6",
                 "ft0", "ft1", "ft2", "ft3", "ft4", "ft5", "ft6", "ft7", "ft8", "ft9", "ft10", "ft11", "fa0", "fa1", "fa2",
                 "fa3", "fa4", "fa5", "fa6", "fa7", "memory");
#elif defined(__micron_arch_arm64)
  asm volatile("mov x19, sp\n\t"      // save old sp (callee-saved)
               "and %0, %0, #-16\n\t"
               "mov sp, %0\n\t"
               "mov x0, %2\n\t"       // arg
               "blr %1\n\t"           // fn(arg)
               "mov sp, x19\n\t"      // restore
               : "+r"(stack_top)
               : "r"(fn), "r"(arg)
               : "x19", "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17",
                 "x18", "x30", "memory", "cc");
#elif defined(__micron_arch_arm32)
  asm volatile("mov r4, sp\n\t"      // save old sp (callee-saved)
               "and %0, %0, #-8\n\t"
               "mov sp, %0\n\t"
               "mov r0, %2\n\t"      // arg
               "blx %1\n\t"          // fn(arg)
               "mov sp, r4\n\t"      // restore
               : "+r"(stack_top)
               : "r"(fn), "r"(arg)
               : "r4", "r0", "r1", "r2", "r3", "r12", "lr", "memory", "cc");
#endif
}

// fiber CPU contexts
//
// NOTE: by default our swap will _NOT_ save/restore the FP control state (measured 6.9 vs 8.4 cyc/switch hot)
// every fiber instead starts with the thread's current FP env
// code that changes rounding/exception modes must NEVER hold that change across a suspend point
// unless compiled with -DMICRON_FIBER_FPENV
//
// under FPENV only the control modes (rounding, exception masks) are per-fiber; the sticky MXCSR status bits are masked out at save
//
// ldmxcsr/fldcw serialize the pipeline (~50 cyc each) whenever the loaded word differs from the live one
// letting sticky status bits ride along makes every switch a real control word change (measured 113 cyc/switch)

#if defined(__micron_arch_amd64)

struct __fiber_ctx {
  u64 rbx;        // 0x00
  u64 rbp;        // 0x08
  u64 r12;        // 0x10  carries fn-arg into the trampoline (make_context)
  u64 r13;        // 0x18  carries fn-ptr into the trampoline (make_context)
  u64 r14;        // 0x20
  u64 r15;        // 0x28
  u64 rsp;        // 0x30
  u64 rip;        // 0x38  resume PC (trampoline for a fresh ctx; return addr for a suspended one)
  u32 mxcsr;      // 0x40  SSE control/status (callee-saved bits)
  u16 fcw;        // 0x44  x87 control word
};

static_assert(__builtin_offsetof(__fiber_ctx, rsp) == 0x30, "amd64 __fiber_ctx rsp offset");
static_assert(__builtin_offsetof(__fiber_ctx, rip) == 0x38, "amd64 __fiber_ctx rip offset");
static_assert(__builtin_offsetof(__fiber_ctx, mxcsr) == 0x40, "amd64 __fiber_ctx mxcsr offset");
static_assert(__builtin_offsetof(__fiber_ctx, fcw) == 0x44, "amd64 __fiber_ctx fcw offset");

[[maybe_unused]] static __attribute__((naked, noinline)) __micron_no_ssp void
__micron_swap_context(__fiber_ctx * /*rdi from*/, __fiber_ctx * /*rsi to*/) noexcept
{
  // WARNING: xmm0 through xmm15 aren't saved explicitly
  // red zones are _technically_ ignored (investigate)
  // TODO: maybe do it via another macro? would suck up too many cycles unconditionally
  asm volatile("movq %rbx, 0x00(%rdi)\n\t"
               "movq %rbp, 0x08(%rdi)\n\t"
               "movq %r12, 0x10(%rdi)\n\t"
               "movq %r13, 0x18(%rdi)\n\t"
               "movq %r14, 0x20(%rdi)\n\t"
               "movq %r15, 0x28(%rdi)\n\t"
               "movq (%rsp), %rax\n\t"      // return address -> from->rip
               "movq %rax, 0x38(%rdi)\n\t"
               "leaq 8(%rsp), %rax\n\t"
               "movq %rax, 0x30(%rdi)\n\t"
#if defined(MICRON_FIBER_FPENV)
               "stmxcsr 0x40(%rdi)\n\t"
               "andl $-64, 0x40(%rdi)\n\t"      // drop sticky status bits (0-5); control modes only
               "fnstcw 0x44(%rdi)\n\t"
               "ldmxcsr 0x40(%rsi)\n\t"      // restore *to
               "fldcw 0x44(%rsi)\n\t"
#endif
               "movq 0x00(%rsi), %rbx\n\t"
               "movq 0x08(%rsi), %rbp\n\t"
               "movq 0x10(%rsi), %r12\n\t"
               "movq 0x18(%rsi), %r13\n\t"
               "movq 0x20(%rsi), %r14\n\t"
               "movq 0x28(%rsi), %r15\n\t"
               "movq 0x30(%rsi), %rsp\n\t"
               "jmp *0x38(%rsi)\n\t");
}

[[maybe_unused]] static __attribute__((naked, noinline, noreturn)) __micron_no_ssp void
__micron_fiber_trampoline() noexcept
{
  asm volatile("andq $-16, %rsp\n\t"      // defensive 16-align
               "xorl %ebp, %ebp\n\t"      // terminate the unwind/backtrace chain
               "movq %r12, %rdi\n\t"      // arg -> a0
               "callq *%r13\n\t"          // fn(arg)
               "ud2\n\t");                // fn must not return
}

[[gnu::always_inline]] inline void
make_context(__fiber_ctx *ctx, void *stack_top, void (*fn)(void *), void *arg) noexcept
{
  // zero it first
  *ctx = __fiber_ctx{};
  ctx->rsp = reinterpret_cast<u64>(stack_top) & ~static_cast<u64>(15);
  ctx->rip = reinterpret_cast<u64>(&__micron_fiber_trampoline);
  ctx->r12 = reinterpret_cast<u64>(arg);
  ctx->r13 = reinterpret_cast<u64>(fn);
#if defined(MICRON_FIBER_FPENV)
  // seed from the live control state, status bits masked
  u32 __mx;
  u16 __cw;
  asm volatile("stmxcsr %0" : "=m"(__mx));
  asm volatile("fnstcw %0" : "=m"(__cw));
  ctx->mxcsr = __mx & ~0x3Fu;
  ctx->fcw = __cw;
#endif
}

#elif defined(__micron_arch_x86)

struct __fiber_ctx {
  u32 ebx;        // 0x00
  u32 esi;        // 0x04  carries fn-arg into the trampoline
  u32 edi;        // 0x08  carries fn-ptr into the trampoline
  u32 ebp;        // 0x0c
  u32 esp;        // 0x10
  u32 eip;        // 0x14  resume PC
  u32 mxcsr;      // 0x18  (only meaningful with SSE)
  u16 fcw;        // 0x1c  x87 control word
};

static_assert(__builtin_offsetof(__fiber_ctx, esp) == 0x10, "i386 __fiber_ctx esp offset");
static_assert(__builtin_offsetof(__fiber_ctx, eip) == 0x14, "i386 __fiber_ctx eip offset");
static_assert(__builtin_offsetof(__fiber_ctx, mxcsr) == 0x18, "i386 __fiber_ctx mxcsr offset");
static_assert(__builtin_offsetof(__fiber_ctx, fcw) == 0x1c, "i386 __fiber_ctx fcw offset");

[[maybe_unused]] static __attribute__((naked, noinline)) __micron_no_ssp void
__micron_swap_context(__fiber_ctx *, __fiber_ctx *) noexcept
{
  // cdecl: from @ 4(%esp), to @ 8(%esp)
  asm volatile("movl 4(%esp), %eax\n\t"      // from
               "movl %ebx, 0x00(%eax)\n\t"
               "movl %esi, 0x04(%eax)\n\t"
               "movl %edi, 0x08(%eax)\n\t"
               "movl %ebp, 0x0c(%eax)\n\t"
               "movl (%esp), %ecx\n\t"      // return addr -> from->eip
               "movl %ecx, 0x14(%eax)\n\t"
               "leal 4(%esp), %ecx\n\t"      // caller esp past ret -> from->esp
               "movl %ecx, 0x10(%eax)\n\t"
#if defined(MICRON_FIBER_FPENV)
#if defined(__micron_x86_sse)
               "stmxcsr 0x18(%eax)\n\t"
               "andl $-64, 0x18(%eax)\n\t"      // drop sticky status bits (0-5); control modes only
#endif
               "fnstcw 0x1c(%eax)\n\t"
#endif
               "movl 8(%esp), %eax\n\t"      // to (esp still original here)
#if defined(MICRON_FIBER_FPENV)
#if defined(__micron_x86_sse)
               "ldmxcsr 0x18(%eax)\n\t"
#endif
               "fldcw 0x1c(%eax)\n\t"
#endif
               "movl 0x00(%eax), %ebx\n\t"
               "movl 0x04(%eax), %esi\n\t"
               "movl 0x08(%eax), %edi\n\t"
               "movl 0x0c(%eax), %ebp\n\t"
               "movl 0x10(%eax), %esp\n\t"
               "jmp *0x14(%eax)\n\t");
}

[[maybe_unused]] static __attribute__((naked, noinline, noreturn)) __micron_no_ssp void
__micron_fiber_trampoline() noexcept
{
  asm volatile("andl $-16, %esp\n\t"
               "xorl %ebp, %ebp\n\t"
               "subl $12, %esp\n\t"      // keep 16-byte alignment after the arg push
               "pushl %esi\n\t"          // arg
               "calll *%edi\n\t"         // fn(arg)
               "ud2\n\t");
}

[[gnu::always_inline]] inline void
make_context(__fiber_ctx *ctx, void *stack_top, void (*fn)(void *), void *arg) noexcept
{
  *ctx = __fiber_ctx{};      // recycled FCBs: don't leak the previous fiber's callee-saved regs
  ctx->esp = reinterpret_cast<u32>(stack_top) & ~static_cast<u32>(15);
  ctx->eip = reinterpret_cast<u32>(&__micron_fiber_trampoline);
  ctx->esi = reinterpret_cast<u32>(arg);
  ctx->edi = reinterpret_cast<u32>(fn);
#if defined(MICRON_FIBER_FPENV)
  // live-seed, status bits masked
  u16 __cw;
  asm volatile("fnstcw %0" : "=m"(__cw));
  ctx->fcw = __cw;
#if defined(__micron_x86_sse)
  u32 __mx;
  asm volatile("stmxcsr %0" : "=m"(__mx));
  ctx->mxcsr = __mx & ~0x3Fu;
#endif
#endif
}

#elif defined(__micron_arch_riscv64)

struct __fiber_ctx {
  u64 s[12];
  u64 sp, ra;
  u64 fs[12];
  u32 fcsr;
};

static_assert(__builtin_offsetof(__fiber_ctx, sp) == 96 && __builtin_offsetof(__fiber_ctx, ra) == 104);
static_assert(__builtin_offsetof(__fiber_ctx, fs) == 112 && __builtin_offsetof(__fiber_ctx, fcsr) == 208);

extern "C" void __micron_swap_context(__fiber_ctx *from, __fiber_ctx *to) noexcept;
extern "C" void __micron_fiber_trampoline() noexcept;

asm(".pushsection .text\n\t"
    ".weak __micron_swap_context\n\t"
    ".type __micron_swap_context, @function\n\t"
    ".p2align 2\n\t"
    "__micron_swap_context:\n\t"
    "sd s0, 0(a0)\n\t"
    "sd s1, 8(a0)\n\t"
    "sd s2, 16(a0)\n\t"
    "sd s3, 24(a0)\n\t"
    "sd s4, 32(a0)\n\t"
    "sd s5, 40(a0)\n\t"
    "sd s6, 48(a0)\n\t"
    "sd s7, 56(a0)\n\t"
    "sd s8, 64(a0)\n\t"
    "sd s9, 72(a0)\n\t"
    "sd s10, 80(a0)\n\t"
    "sd s11, 88(a0)\n\t"
    "sd sp, 96(a0)\n\t"
    "sd ra, 104(a0)\n\t"
    "fsd fs0, 112(a0)\n\t"
    "fsd fs1, 120(a0)\n\t"
    "fsd fs2, 128(a0)\n\t"
    "fsd fs3, 136(a0)\n\t"
    "fsd fs4, 144(a0)\n\t"
    "fsd fs5, 152(a0)\n\t"
    "fsd fs6, 160(a0)\n\t"
    "fsd fs7, 168(a0)\n\t"
    "fsd fs8, 176(a0)\n\t"
    "fsd fs9, 184(a0)\n\t"
    "fsd fs10, 192(a0)\n\t"
    "fsd fs11, 200(a0)\n\t"
    "frcsr t0\n\t"
    "sw t0, 208(a0)\n\t"
    "lw t0, 208(a1)\n\t"
    "fscsr t0\n\t"
    "ld s0, 0(a1)\n\t"
    "ld s1, 8(a1)\n\t"
    "ld s2, 16(a1)\n\t"
    "ld s3, 24(a1)\n\t"
    "ld s4, 32(a1)\n\t"
    "ld s5, 40(a1)\n\t"
    "ld s6, 48(a1)\n\t"
    "ld s7, 56(a1)\n\t"
    "ld s8, 64(a1)\n\t"
    "ld s9, 72(a1)\n\t"
    "ld s10, 80(a1)\n\t"
    "ld s11, 88(a1)\n\t"
    "ld sp, 96(a1)\n\t"
    "ld ra, 104(a1)\n\t"
    "fld fs0, 112(a1)\n\t"
    "fld fs1, 120(a1)\n\t"
    "fld fs2, 128(a1)\n\t"
    "fld fs3, 136(a1)\n\t"
    "fld fs4, 144(a1)\n\t"
    "fld fs5, 152(a1)\n\t"
    "fld fs6, 160(a1)\n\t"
    "fld fs7, 168(a1)\n\t"
    "fld fs8, 176(a1)\n\t"
    "fld fs9, 184(a1)\n\t"
    "fld fs10, 192(a1)\n\t"
    "fld fs11, 200(a1)\n\t"
    "ret\n\t"
    ".size __micron_swap_context, . - __micron_swap_context\n\t"
    ".weak __micron_fiber_trampoline\n\t"
    ".type __micron_fiber_trampoline, @function\n\t"
    ".p2align 2\n\t"
    "__micron_fiber_trampoline:\n\t"
    "mv a0, s1\n\t"
    "jalr s2\n\t"
    "ebreak\n\t"
    ".size __micron_fiber_trampoline, . - __micron_fiber_trampoline\n\t"
    ".popsection\n");

[[gnu::always_inline]] inline void
make_context(__fiber_ctx *ctx, void *stack_top, void (*fn)(void *), void *arg) noexcept
{
  *ctx = {};
  ctx->sp = reinterpret_cast<u64>(stack_top) & ~u64(15);
  ctx->ra = reinterpret_cast<u64>(&__micron_fiber_trampoline);
  ctx->s[1] = reinterpret_cast<u64>(arg);
  ctx->s[2] = reinterpret_cast<u64>(fn);
  asm volatile("frcsr %0" : "=r"(ctx->fcsr));
}

#elif defined(__micron_arch_arm64)

struct __fiber_ctx {
  u64 x[12];      // 0x00  x19..x30 ; x[10]=x29(fp) x[11]=x30(lr/resume) ; x[0]=x19 arg, x[1]=x20 fn (make_context)
  u64 sp;         // 0x60
  u64 d[8];       // 0x68  d8..d15 (callee-saved low 64 bits, AAPCS64)
#if defined(MICRON_FIBER_FPENV) && defined(__micron_arm_fp)
  u64 fpcr;
#endif
};

static_assert(__builtin_offsetof(__fiber_ctx, sp) == 0x60, "arm64 __fiber_ctx sp offset");
static_assert(__builtin_offsetof(__fiber_ctx, d) == 0x68, "arm64 __fiber_ctx d offset");
#if defined(MICRON_FIBER_FPENV) && defined(__micron_arm_fp)
static_assert(__builtin_offsetof(__fiber_ctx, fpcr) == 0xa8);
#endif

// aarch64 GCC IGNORES __attribute__((naked)); emit both routines as top-level asm (see clone.hpp:99)
extern "C" void __micron_swap_context(__fiber_ctx *from, __fiber_ctx *to) noexcept;
extern "C" void __micron_fiber_trampoline() noexcept;

}      // namespace ar
}      // namespace micron

asm(".text\n\t"
    ".weak __micron_swap_context\n\t"
    ".type __micron_swap_context, %function\n\t"
    ".p2align 2\n"
    "__micron_swap_context:\n\t"
    // x0 = from, x1 = to
    "stp x19, x20, [x0, #0x00]\n\t"
    "stp x21, x22, [x0, #0x10]\n\t"
    "stp x23, x24, [x0, #0x20]\n\t"
    "stp x25, x26, [x0, #0x30]\n\t"
    "stp x27, x28, [x0, #0x40]\n\t"
    "stp x29, x30, [x0, #0x50]\n\t"      // fp, lr (lr = resume pc)
    "mov x2, sp\n\t"
    "str x2, [x0, #0x60]\n\t"
#if defined(__micron_arm_fp)
    "stp d8, d9,   [x0, #0x68]\n\t"
    "stp d10, d11, [x0, #0x78]\n\t"
    "stp d12, d13, [x0, #0x88]\n\t"
    "stp d14, d15, [x0, #0x98]\n\t"
#if defined(MICRON_FIBER_FPENV)
    "mrs x2, fpcr\n\t"
    "str x2, [x0, #0xa8]\n\t"
    "ldr x2, [x1, #0xa8]\n\t"
    "msr fpcr, x2\n\t"
#endif
#endif
    "ldp x19, x20, [x1, #0x00]\n\t"      // restore *to
    "ldp x21, x22, [x1, #0x10]\n\t"
    "ldp x23, x24, [x1, #0x20]\n\t"
    "ldp x25, x26, [x1, #0x30]\n\t"
    "ldp x27, x28, [x1, #0x40]\n\t"
    "ldp x29, x30, [x1, #0x50]\n\t"
    "ldr x2, [x1, #0x60]\n\t"
    "mov sp, x2\n\t"
#if defined(__micron_arm_fp)
    "ldp d8, d9,   [x1, #0x68]\n\t"
    "ldp d10, d11, [x1, #0x78]\n\t"
    "ldp d12, d13, [x1, #0x88]\n\t"
    "ldp d14, d15, [x1, #0x98]\n\t"
#endif
    "ret\n\t");      // branch to x30 (resume pc)

asm(".text\n\t"
    ".weak __micron_fiber_trampoline\n\t"
    ".type __micron_fiber_trampoline, %function\n\t"
    ".p2align 2\n"
    "__micron_fiber_trampoline:\n\t"
    "mov x29, #0\n\t"      // terminate unwind chain
    "mov x0, x19\n\t"      // arg -> a0
    "blr x20\n\t"          // fn(arg)
    "brk #0\n\t");

namespace micron
{
namespace ar
{

[[gnu::always_inline]] inline void
make_context(__fiber_ctx *ctx, void *stack_top, void (*fn)(void *), void *arg) noexcept
{
  *ctx = __fiber_ctx{};      // recycled FCBs: don't leak the previous fiber's x21..x28 / d8..d15
  ctx->sp = reinterpret_cast<u64>(stack_top) & ~static_cast<u64>(15);
  ctx->x[11] = reinterpret_cast<u64>(&__micron_fiber_trampoline);      // x30 = entry
  ctx->x[0] = reinterpret_cast<u64>(arg);                              // x19
  ctx->x[1] = reinterpret_cast<u64>(fn);                               // x20
#if defined(MICRON_FIBER_FPENV) && defined(__micron_arm_fp)
  asm volatile("mrs %0, fpcr" : "=r"(ctx->fpcr));
#endif
}

#elif defined(__micron_arch_arm32)

struct __fiber_ctx {
  u32 r[8];      // 0x00  r4..r11 ; r[0]=r4 arg, r[1]=r5 fn (make_context)
  u32 sp;        // 0x20
  u32 lr;        // 0x24  resume pc
  u64 d[8];      // 0x28  d8..d15 (guarded by __ARM_FP)
#if defined(MICRON_FIBER_FPENV) && defined(__micron_arm_fp)
  u32 fpscr;
#endif
};

static_assert(__builtin_offsetof(__fiber_ctx, sp) == 0x20, "arm32 __fiber_ctx sp offset");
static_assert(__builtin_offsetof(__fiber_ctx, lr) == 0x24, "arm32 __fiber_ctx lr offset");
static_assert(__builtin_offsetof(__fiber_ctx, d) == 0x28, "arm32 __fiber_ctx d offset");
#if defined(MICRON_FIBER_FPENV) && defined(__micron_arm_fp)
static_assert(__builtin_offsetof(__fiber_ctx, fpscr) == 0x68);
#else
static_assert(sizeof(__fiber_ctx) == 0x68, "arm32 __fiber_ctx size");
#endif

[[maybe_unused]] static __attribute__((naked, noinline)) __micron_no_ssp void
__micron_swap_context(__fiber_ctx *, __fiber_ctx *) noexcept
{
  // r0 = from, r1 = to
  asm volatile("stm r0, {r4-r11}\n\t"      // r4..r11 at 0x00..0x1c
               "str sp, [r0, #0x20]\n\t"
               "str lr, [r0, #0x24]\n\t"
#if defined(__micron_arm_fp)
               "add r2, r0, #0x28\n\t"
               "vstm r2, {d8-d15}\n\t"      // callee-saved VFP regs
               "add r2, r1, #0x28\n\t"
               "vldm r2, {d8-d15}\n\t"
#if defined(MICRON_FIBER_FPENV)
               "vmrs r2, fpscr\n\t"
               "bic r2, r2, #0x9f\n\t"
               "str r2, [r0, #0x68]\n\t"
               "ldr r2, [r1, #0x68]\n\t"
               "vmsr fpscr, r2\n\t"
#endif
#endif
               "ldr sp, [r1, #0x20]\n\t"
               "ldr lr, [r1, #0x24]\n\t"
               "ldm r1, {r4-r11}\n\t"
               "bx lr\n\t");
}

[[maybe_unused]] static __attribute__((naked, noinline, noreturn)) __micron_no_ssp void
__micron_fiber_trampoline() noexcept
{
  // gcc's frame pointer is r11 in arm mode but r7 in thumb, and this
  // toolchain defaults to thumb-2 (__thumb__), so zero both, we don't know which mode we're in
  asm volatile("mov r11, #0\n\t"
               "mov r7, #0\n\t"
               "mov r0, r4\n\t"      // arg -> a0
               "blx r5\n\t"          // fn(arg)
               "udf #0\n\t");
}

[[gnu::always_inline]] inline void
make_context(__fiber_ctx *ctx, void *stack_top, void (*fn)(void *), void *arg) noexcept
{
  *ctx = __fiber_ctx{};      // recycled FCBs: don't leak the previous fiber's r6..r11 / d8..d15
  ctx->sp = reinterpret_cast<u32>(stack_top) & ~static_cast<u32>(15);
  ctx->lr = reinterpret_cast<u32>(&__micron_fiber_trampoline);
  ctx->r[0] = reinterpret_cast<u32>(arg);      // r4
  ctx->r[1] = reinterpret_cast<u32>(fn);       // r5
#if defined(MICRON_FIBER_FPENV) && defined(__micron_arm_fp)
  u32 fpscr;
  asm volatile("vmrs %0, fpscr" : "=r"(fpscr));
  ctx->fpscr = fpscr & ~0x9fu;
#endif
}

#endif

};      // namespace ar
};      // namespace micron

#endif      // __micron_arch_wasm32
