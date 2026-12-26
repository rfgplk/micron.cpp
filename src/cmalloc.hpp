//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "defs.hpp"

#if defined(__micron_wasmalloc_backend)
#include "memory/allocation/wasmalloc/malloc-c.hpp"
#include "memory/allocation/wasmalloc/wasmalloc.hpp"
#elif defined(MICRON_ABCMALLOC_STD) && !defined(MICRON_ABCMALLOC_DISABLE_STD)
#if defined(MICRON_MEMTRACE)
#include "memory/allocation/memtrace.hpp"
#endif
// Both native allocators implement the abc interface and export the same weak C symbols.
#if defined(MICRON_MALLOC_IMPL_LEGACY)
#include "memory/allocation/abcmalloc/__abc.hpp"
#include "memory/allocation/abcmalloc/__sys.hpp"
#elif defined(MICRON_MALLOC_IMPL_FIB)
#include "memory/allocation/fibmalloc/__abc.hpp"
#include "memory/allocation/fibmalloc/__sys.hpp"
#endif
#endif
