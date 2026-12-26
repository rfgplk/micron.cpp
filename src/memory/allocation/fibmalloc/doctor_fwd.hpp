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

#if defined(ABCMALLOC_DOCTOR_HELP)

#include "../../../types.hpp"

// doctor hooks

namespace abc
{
namespace doctor
{

void record_alloc(byte *ptr, usize req_size) noexcept;
bool check_release(byte *ptr, usize size, int kind, bool remote) noexcept;
bool quarantined(byte *ptr) noexcept;
void forget_region(byte *base, usize bytes) noexcept;
void rejected_free(byte *ptr, const char *file, int line) noexcept;
void record_free(byte *ptr, usize len) noexcept;             // zero length for unsized frees
void record_tombstone(byte *ptr, usize len) noexcept;
bool admit_remote(byte *ptr, usize len, bool retire) noexcept;
void record_remote_free(byte *ptr, usize len) noexcept;
void record_remote_tombstone(byte *ptr) noexcept;
void mark_chunk_alloc(byte *ptr) noexcept;                        // the caller owns the whole grant
void record_realloc(byte *ptr, usize new_req_size) noexcept;      // refresh the size and slack canary on in place resize

bool on_double_free(byte *ptr, const char *file, int line) noexcept;
void on_free_result(byte *ptr, bool ok, const char *file, int line) noexcept;              // report unrecognised pointers
bool on_corruption(byte *ptr, const char *kind, const char *file, int line) noexcept;
bool on_bad_free(byte *ptr, usize len, const char *what, const char *file, int line) noexcept;
usize check_free_size(byte *ptr, usize claimed, const char *file, int line) noexcept;               // check the claimed size before scrubbing

};      // namespace doctor
};      // namespace abc

#endif
