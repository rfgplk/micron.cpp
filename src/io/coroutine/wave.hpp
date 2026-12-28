//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once


#include "../../memory/allocation/kmemory.hpp"
#include "__acore.hpp"

namespace micron
{
namespace io
{
namespace coro
{

#ifndef MICRON_CORO_WAVE_ITEMS
#define MICRON_CORO_WAVE_ITEMS 16u
#endif
#ifndef MICRON_CORO_WAVE_CAP
#define MICRON_CORO_WAVE_CAP (32u << 10)
#endif

inline constexpr u32 wave_items = MICRON_CORO_WAVE_ITEMS;
inline constexpr usize wave_cap = MICRON_CORO_WAVE_CAP;
static_assert(wave_items > 0 && wave_items <= 65536u && wave_cap > 0 && wave_cap <= __INT32_MAX__
              && wave_cap <= __SIZE_MAX__ / wave_items, "invalid wave slab dimensions");
inline constexpr usize wave_name_cap = 256;      // NAME_MAX + 1

struct wave_result {
  const char *name = nullptr;
  const byte *data = nullptr;
  usize len = 0;
  i32 err = 0;
  i32 close_err = 0;
  bool unstaged = false;
  bool partial = false;
};

class wave
{
  micron::sstr<wave_name_cap> __name[wave_items]{};
  wave_result __res[wave_items]{};
  byte *__slab = nullptr;
  i32 __dirfd = -1;
  u32 __n = 0;             // items pushed
  u32 __staged = 0;        // completed items in the current group
  u32 __seen = 0;          // items completed since construction
  u32 __missed = 0;        // which overflowed the slab
  bool __inert = false;

  static constexpr usize __slab_sz = static_cast<usize>(wave_items) * wave_cap;

  bool
  __arm_slab() noexcept
  {
    if ( __slab != nullptr ) return true;
    void *__p = micron::mmap(nullptr, __slab_sz, prot_read | prot_write, map_private | map_anonymous, -1, 0);
    if ( micron::mmap_failed(reinterpret_cast<addr_t *>(__p)) ) return false;
    __slab = reinterpret_cast<byte *>(__p);
    return true;
  }

public:
  wave() noexcept = default;

  wave(const wave &) = delete;
  wave &operator=(const wave &) = delete;
  wave(wave &&) = delete;
  wave &operator=(wave &&) = delete;

  ~wave() noexcept
  {
    if ( __slab != nullptr ) micron::munmap(micron::ptr_cast<addr_t *>(__slab), __slab_sz);
  }

  [[nodiscard]] static bool
  available() noexcept
  {
    return true;
  }

  void
  begin(i32 dirfd) noexcept
  {
    __dirfd = dirfd;
    __n = 0;
    __staged = 0;
    __seen = 0;
    __missed = 0;
    __inert = false;
  }

  [[nodiscard]] bool
  full() const noexcept
  {
    return __n >= wave_items;
  }

  [[nodiscard]] bool
  empty() const noexcept
  {
    return __n == 0;
  }

  [[nodiscard]] bool
  inert() const noexcept
  {
    return __inert;
  }

  [[nodiscard]] usize
  size() const noexcept
  {
    return __n;
  }

  [[nodiscard]] u32
  stranded() const noexcept
  {
    return 0;
  }

  [[nodiscard]] const wave_result &
  operator[](usize i) const noexcept
  {
    return __res[i];
  }

  [[nodiscard]] bool
  push(const char *name) noexcept
  {
    if ( __n >= wave_items ) return false;
    if ( name == nullptr || name[0] == 0 ) return false;
    usize __l = 0;
    while ( name[__l] != 0 )
      if ( ++__l >= wave_name_cap ) return false;      // sstr<N> needs strlen < N, room for the nul
    __name[__n] = micron::sstr<wave_name_cap>(name);
    ++__n;
    return true;
  }

  [[nodiscard]] micron::task<i32>
  run()
  {
    if ( __n == 0 ) co_return 0;
    if ( !__arm_slab() ) co_return -error::out_of_memory;

    for ( u32 __i = 0; __i < __n; ++__i ) {
      __res[__i] = wave_result{};
      __res[__i].name = __name[__i].c_str();
      auto &res = __res[__i];
      const int fd = co_await micron::coro::io::openat(__dirfd, res.name, posix::o_rdonly | posix::o_nofollow);
      if ( fd < 0 ) {
        res.err = fd;
        continue;
      }
      auto *dest = __slab + static_cast<usize>(__i) * wave_cap;
      const auto count = posix::pread(fd, dest, wave_cap, 0);
      res.close_err = posix::close(fd);
      if ( count < 0 ) res.err = static_cast<i32>(count);
      else {
        res.data = dest;
        res.len = static_cast<usize>(count);
        res.partial = res.len >= wave_cap;
      }
      if ( (__i & 7) == 7 ) co_await micron::coro::reschedule_fair();
    }
    __staged = __n;
    __note();
    co_return 0;
  }

  void
  clear() noexcept
  {
    __n = 0;
    __staged = 0;
  }

private:
  void
  __note() noexcept
  {
    __seen += __staged;
    for ( u32 __i = 0; __i < __staged; ++__i )
      if ( __res[__i].partial ) ++__missed;
    if ( __seen >= wave_items && __missed * 2u > __seen ) __inert = true;
  }
};

};      // namespace coro
};      // namespace io
};      // namespace micron
