// Copyright (c) 2025 David Lucius Severus
//
// Permission is hereby granted, free of charge, to any person obtaining
// a copy of this software and associated documentation files (the
// "Software"), to deal in the Software without restriction, including
// without limitation the rights to use, copy, modify, merge, publish,
// distribute, sublicense, and/or sell copies of the Software, and to
// permit persons to whom the Software is furnished to do so, subject to
// the following conditions:
//
// The above copyright notice and this permission notice shall be
// included in all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
// EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
// NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
// LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
// OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
// WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

#pragma once

#include "version.hpp"

// NOTE: only explicit abc limits override the window and magazine defaults
#if defined(MICRON_ABC_CACHE_SLOTS_PRECISE) || defined(MICRON_ABC_CACHE_SLOTS_SMALL) || defined(MICRON_ABC_CACHE_SLOTS_MEDIUM)             \
    || defined(MICRON_ABC_CACHE_SLOTS_LARGE)
#define ABC_FIB_CACHE_LIMITS 1
#else
#define ABC_FIB_CACHE_LIMITS 0
#endif
#if defined(MICRON_ABC_MAX_SHEETS_PRECISE) || defined(MICRON_ABC_MAX_SHEETS_SMALL) || defined(MICRON_ABC_MAX_SHEETS_MEDIUM)                \
    || defined(MICRON_ABC_MAX_SHEETS_LARGE) || defined(MICRON_ABC_MAX_SHEETS_HUGE)
#define ABC_FIB_SHEET_LIMITS 1
#else
#define ABC_FIB_SHEET_LIMITS 0
#endif

// a custom profile has to supply all the constants used by the allocator
#if defined(ABCMALLOC_CONFIG_HEADER)
#include ABCMALLOC_CONFIG_HEADER
#elif defined(__ABC_AMD64)
#include "config_amd64.hpp"
#elif defined(__ABC_ENTERPRISE)
#include "config_enterprise.hpp"
#elif defined(__ABC_EMBED)
#include "config_embed.hpp"
#else
#include "config_amd64.hpp"
#endif

#if defined(MICRON_ABC_SINGLE_THREADED)
#if defined(MICRON_ABC_MT)
#error "MICRON_ABC_SINGLE_THREADED and MICRON_ABC_MT are mutually exclusive"
#endif
static_assert(!abc::__default_multithread_safe, "the selected profile must honor MICRON_ABC_SINGLE_THREADED");
#endif

#include "config_fib.hpp"

#if defined(ABCMALLOC_DOCTOR_HELP)
#include "doctor_fwd.hpp"
#define ABC_DOCTOR(...) __VA_ARGS__
#else
#define ABC_DOCTOR(...)
#endif

#define ABC_EFF_REDZONE (::abc::__default_redzone)
#define ABC_EFF_GUARD (::abc::__default_insert_guard_pages)
#define ABC_EFF_PROVENANCE (::abc::__default_enforce_provenance)
#define ABC_EFF_POISON_ON_FREE (::abc::__default_poison_on_free)
