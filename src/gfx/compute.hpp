//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "../array/aggregate.hpp"
#include "../numerics.hpp"

namespace micron::gfx
{
struct compute_name: micron::aggregate_array<char, 256> {
  constexpr compute_name() = default;

  template<usize N>
    requires(N <= length)
  constexpr compute_name(const char (&text)[N]) noexcept
  {
    for ( usize i = 0; i < N && i + 1 < length && text[i]; ++i ) (*this)[i] = text[i];
  }

  constexpr
  operator const char *() const noexcept
  {
    return data();
  }
};

static_assert(sizeof(compute_name) == compute_name::length);

struct compute_adapter {
  compute_name name{};
  bool gpu{};
};

enum class buffer_access : u8 { read_write, read_only, write_only };

struct local_memory {
  usize bytes{};
};

struct compute_limits {
  u64 global_bytes{}, local_bytes{}, allocation_bytes{};
  usize group_size{};
  micron::aggregate_array<usize, 3> item_sizes{};
  u32 units{}, address_bits{};
  bool fp16{}, fp64{}, dot_i8x4{}, dot_i8x4_packed{}, profiling{};
};

struct compute_range {
  u32 dimensions{};
  micron::aggregate_array<usize, 3> global{}, local{};

  [[nodiscard]] constexpr bool
  valid(const compute_limits &limits) const noexcept
  {
    if ( !dimensions || dimensions > 3 ) return false;
    usize remaining = limits.group_size;
    for ( u32 j = 0; j < dimensions; ++j ) {
      if ( !global[j] || !local[j] || global[j] % local[j] || local[j] > limits.item_sizes[j] || local[j] > remaining ) return false;
      if ( limits.address_bits == 32 && global[j] > micron::numeric_limits<u32>::max() ) return false;
      remaining /= local[j];
    }
    return true;
  }
};

struct compute_stats {
  u64 allocations{}, allocated_bytes{};
  u64 uploaded_bytes{}, downloaded_bytes{}, copied_bytes{}, filled_bytes{};
  u64 dispatches{}, blocking_calls{};
};

struct compute_grid {
  u32 groups{};
  u32 local{};
  micron::aggregate_array<usize, 4> bytes{};

  constexpr u32
  count() const noexcept
  {
    if ( !groups || !local || !bytes[0] ) return 0;
    u32 n = 0;
    for ( u32 j = 0; j < 4; ++j ) {
      if ( !bytes[j] ) continue;
      if ( j != n ) return 0;
      ++n;
    }
    return n;
  }
};
};      // namespace micron::gfx
