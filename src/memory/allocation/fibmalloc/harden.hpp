//  Copyright (c) 2024- David Lucius Severus
//
// Distributed under the MIT License.
// See LICENSE for details.
#pragma once
#include "config.hpp"
#include "printing.hpp"
#include "../../../exit.hpp"
#include "../../../math/arith.hpp"
#include "../../../memory/cmemory.hpp"
#include "../../../simd/types.hpp"
#include "../../../types.hpp"

namespace abc
{

inline __attribute__((noreturn)) void
abort_state(void)
{
  __debug_print("abort_state(): fatal allocator error, aborting", 0);
  // NOTE: sys_exit terminates the whole process
  micron::sys_exit(__MICRON_ABCMALLOC_CRITICAL_EXIT);
}

__micron_diagnostic_push __micron_diagnostic_suggest_noreturn inline bool
fail_state(void)
{
  if constexpr ( __default_fail_result == 0 ) {
    abort_state();
  } else if constexpr ( __default_fail_result == 1 ) {
    __debug_print("fail_state(): allocator integrity violation (mode=1), aborting", 0);
    abort_state();
  } else if constexpr ( __default_fail_result == 2 ) {
    __debug_print("fail_state(): allocator integrity violation (mode=2), returning false", 0);
    return false;
  }
  return true;
}

__micron_diagnostic_pop __micron_diagnostic_push __micron_diagnostic_suggest_noreturn inline __attribute__((always_inline)) bool
handle_double_free([[maybe_unused]] byte *addr)
{
  ABC_DOCTOR(if ( doctor::on_double_free(addr, __FILE__, __LINE__) ) return true;)
  if constexpr ( __default_double_free_action == 0 ) {
    return false;
  } else if constexpr ( __default_double_free_action == 1 ) {
    __debug_print_addr("handle_double_free(): double free / unrecognised block at: ", addr);
    return false;
  } else if constexpr ( __default_double_free_action == 2 ) {
    __debug_print_addr("handle_double_free(): double free / unrecognised block, aborting at: ", addr);
    abort_state();
  }
  return false;
}

inline __attribute__((always_inline)) bool
handle_double_free(const byte *addr)
{
  return handle_double_free(const_cast<byte *>(addr));
}

__micron_diagnostic_pop inline __attribute__((always_inline)) auto
check_constraint(const usize sz) -> bool
{
  if constexpr ( __is_constrained ) {
    if ( sz > __alloc_limit and __alloc_limit != 0 ) {
      __debug_print("check_constraint(): allocation exceeds limit, requested: ", sz);
      __debug_print("check_constraint(): configured limit: ", __alloc_limit);
      return true;
    }
  }
  // reject sizes over half the address space before rounding
  if ( sz > (micron::numeric_limits<usize>::max() >> 1) ) [[unlikely]] {
    __debug_print("check_constraint(): allocation size exceeds half address space, likely overflow: ", sz);
    return true;
  }
  return false;
}

inline __attribute__((always_inline)) bool
check_mul_overflow(usize a, usize b, usize &result)
{
  const auto checked = micron::math::arith::checked::mul(a, b);
  result = checked.value;
  if ( checked.overflow ) [[unlikely]] {
    __debug_print("check_mul_overflow(): overflow detected, a: ", a);
    __debug_print("check_mul_overflow(): overflow detected, b: ", b);
    return true;
  }
  return false;
}

inline __attribute__((always_inline)) bool
check_add_overflow(usize a, usize b, usize &result)
{
  const auto checked = micron::math::arith::checked::add(a, b);
  result = checked.value;
  if ( checked.overflow ) [[unlikely]] {
    __debug_print("check_add_overflow(): overflow detected, a: ", a);
    __debug_print("check_add_overflow(): overflow detected, b: ", b);
    return true;
  }
  return false;
}

inline __attribute__((always_inline)) bool
check_alignment(const byte *addr)
{
  if constexpr ( __default_check_alignment ) {
    constexpr usize align = alignof(void *);
    if ( reinterpret_cast<uintptr_t>(addr) & (align - 1) ) [[unlikely]] {
      __debug_print_addr("check_alignment(): misaligned pointer: ", addr);
      return false;
    }
  }
  return true;
}

inline __attribute__((always_inline)) bool
check_alignment(const addr_t *addr)
{
  return check_alignment(reinterpret_cast<const byte *>(addr));
}

inline __attribute__((always_inline)) void
sanitize_on_alloc([[maybe_unused]] byte *addr, [[maybe_unused]] usize sz)
{
  if constexpr ( __default_sanitize ) {
    micron::memset(addr, __default_sanitize_with_on_alloc, sz);
  } else {
  }
}

inline __attribute__((always_inline)) void
zero_on_alloc([[maybe_unused]] byte *addr, [[maybe_unused]] usize sz)
{
  if constexpr ( __default_zero_on_alloc ) {
    micron::bzero(addr, sz);
  } else {
  }
}

inline __attribute__((always_inline)) void
poison_on_free([[maybe_unused]] byte *addr, [[maybe_unused]] usize sz)
{
  if constexpr ( ABC_EFF_POISON_ON_FREE ) {
    micron::memset(addr, __default_poison_byte, sz);
  } else {
  }
}

inline __attribute__((always_inline)) void
zero_on_free([[maybe_unused]] byte *addr, [[maybe_unused]] usize sz)
{
  if constexpr ( __default_zero_on_free ) {
    micron::bzero(addr, sz);
  } else {
  }
}

inline __attribute__((always_inline)) void
full_on_free([[maybe_unused]] byte *addr, [[maybe_unused]] usize sz)
{
  if constexpr ( __default_full_on_free ) {
    micron::memset(addr, 0xFF, sz);
  } else {
  }
}

constexpr static const usize __rz_min_align = 16;
static_assert(!__default_redzone or (__default_redzone_size != 0 and (__default_redzone_size % __rz_min_align) == 0),
              "abcmalloc: __default_redzone_size must be a non-zero multiple of 16");

// leave one canary on either side of the user bytes
inline __attribute__((always_inline)) void
write_redzone([[maybe_unused]] byte *user_ptr, [[maybe_unused]] usize user_sz)
{
  if constexpr ( __default_redzone ) {
    byte *lo = user_ptr - __default_redzone_size;
    micron::memset(lo, __default_redzone_byte, __default_redzone_size);
    byte *hi = user_ptr + user_sz;
    micron::memset(hi, __default_redzone_byte, __default_redzone_size);
  } else {
  }
}

inline __attribute__((always_inline)) bool
verify_redzone_leading([[maybe_unused]] const byte *user_ptr)
{
  if constexpr ( __default_redzone ) {
    const byte *lo = user_ptr - __default_redzone_size;
    for ( usize i = 0; i < __default_redzone_size; ++i ) {
      if ( lo[i] != __default_redzone_byte ) {
        __debug_print("verify_redzone_leading(): leading canary corrupted at byte: ", i);
        return false;
      }
    }
    return true;
  }
  return true;
}

inline __attribute__((always_inline)) bool
verify_redzone([[maybe_unused]] const byte *user_ptr, [[maybe_unused]] usize user_sz)
{
  if constexpr ( __default_redzone ) {
    if ( !verify_redzone_leading(user_ptr) ) return false;
    const byte *hi = user_ptr + user_sz;
    for ( usize i = 0; i < __default_redzone_size; ++i ) {
      if ( hi[i] != __default_redzone_byte ) {
        __debug_print("verify_redzone(): trailing canary corrupted at byte: ", i);
        return false;
      }
    }
    return true;
  }
  return true;
}

inline __attribute__((always_inline)) bool
check_ptr_valid(const byte *ptr)
{
  if ( !ptr ) [[unlikely]]
    return false;
  if ( ptr == reinterpret_cast<const byte *>(-1) ) [[unlikely]] {
    __debug_print("check_ptr_valid(): sentinel pointer (-1) passed to free path", 0);
    return false;
  }
  return true;
}

inline __attribute__((always_inline)) bool
check_ptr_valid(const addr_t *ptr)
{
  return check_ptr_valid(reinterpret_cast<const byte *>(ptr));
}

inline __attribute__((always_inline)) bool
check_chunk_valid(const byte *ptr, usize len)
{
  if ( !check_ptr_valid(ptr) ) return false;
  if ( len == 0 ) [[unlikely]] {
    __debug_print("check_chunk_valid(): zero-length chunk", 0);
    return false;
  }
  if ( reinterpret_cast<uintptr_t>(ptr) + len < reinterpret_cast<uintptr_t>(ptr) ) [[unlikely]] {
    __debug_print("check_chunk_valid(): ptr + len wraps address space", 0);
    return false;
  }
  return true;
}

static_assert(!(__default_zero_on_alloc and __default_sanitize),
              "abcmalloc: __default_zero_on_alloc and __default_sanitize are mutually exclusive; "
              "zero fills with 0x00, sanitize fills with __default_sanitize_with_on_alloc; pick one");

static_assert((__default_zero_on_free ? 1 : 0) + (__default_full_on_free ? 1 : 0) + (ABC_EFF_POISON_ON_FREE ? 1 : 0) <= 1,
              "abcmalloc: zero/full/poison-on-free are mutually exclusive");

};      // namespace abc
