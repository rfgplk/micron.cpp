//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#if defined(MICRON_MEMTRACE)
#include "kmemory.hpp"

namespace abc
{
#if defined(__micron_compiler_gcc)
#define __micron_trace_entry [[gnu::optimize("no-inline", "no-ipa-cp", "no-ipa-sra"), gnu::used]]
#else
#define __micron_trace_entry [[gnu::noinline, gnu::used]]
#endif

__micron_trace_entry byte *alloc(usize);
__micron_trace_entry byte *salloc(usize);
__micron_trace_entry micron::__chunk<byte> balloc(usize);
__micron_trace_entry micron::__chunk<byte> balloc(usize, usize);
__micron_trace_entry micron::__chunk<byte> fetch(usize);
__micron_trace_entry byte *launder(usize);
__micron_trace_entry micron::__chunk<byte> launder_chunk(usize);
__micron_trace_entry micron::__chunk<byte> launder_chunk(usize, usize);
__micron_trace_entry micron::__chunk<byte> aligned_balloc(usize, usize);
__micron_trace_entry micron::__chunk<byte> aligned_launder(usize, usize);
__micron_trace_entry micron::__chunk<byte> resize_chunk(micron::__chunk<byte>, usize, usize);
__micron_trace_entry micron::__chunk<byte> aligned_resize(micron::__chunk<byte>, usize, usize, usize);
__micron_trace_entry void dealloc(byte *);
__micron_trace_entry void dealloc(byte *, usize);
__micron_trace_entry void dealloc(micron::__chunk<byte>, usize);
__micron_trace_entry void retire(byte *);
__micron_trace_entry void retire(byte *, usize);
__micron_trace_entry void retire(micron::__chunk<byte>, usize);
__micron_trace_entry void aligned_dealloc(byte *, usize);
__micron_trace_entry void aligned_dealloc(micron::__chunk<byte>, usize);
__micron_trace_entry void aligned_retire(byte *, usize);
__micron_trace_entry void aligned_retire(micron::__chunk<byte>, usize);
__micron_trace_entry void *malloc(usize);
__micron_trace_entry void *calloc(usize, usize);
__micron_trace_entry void *realloc(void *, usize);
__micron_trace_entry void free(void *);
__micron_trace_entry void *aligned_alloc(usize, usize);
__micron_trace_entry void aligned_free(void *);
__micron_trace_entry void aligned_free(void *, usize);

#undef __micron_trace_entry

[[gnu::used, gnu::retain, gnu::section(".micron.memtrace")]] inline constexpr u32 __memtrace_version = 1;
}      // namespace abc
#endif
