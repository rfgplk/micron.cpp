//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../tags.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

namespace micron
{
template<class T, usize N>
  requires(N > 0 && micron::is_object_v<T>)
struct aggregate_array {
  using category_type = array_tag;
  using mutability_type = mutable_tag;
  using memory_type = stack_tag;
  using contiguous_tag = void;
  using size_type = usize;
  using value_type = T;
  using reference = T &;
  using ref = reference;
  using const_reference = const T &;
  using const_ref = const_reference;
  using pointer = T *;
  using const_pointer = const T *;
  using iterator = pointer;
  using const_iterator = const_pointer;
  static constexpr size_type length = N;
  static constexpr size_type static_size = length;

  T stack[N]{};

  [[nodiscard]] static constexpr size_type
  size() noexcept
  {
    return N;
  }

  [[nodiscard]] constexpr pointer
  data() noexcept
  {
    return stack;
  }

  [[nodiscard]] constexpr const_pointer
  data() const noexcept
  {
    return stack;
  }

  [[nodiscard]] constexpr iterator
  begin() noexcept
  {
    return stack;
  }

  [[nodiscard]] constexpr const_iterator
  begin() const noexcept
  {
    return stack;
  }

  [[nodiscard]] constexpr iterator
  end() noexcept
  {
    return stack + N;
  }

  [[nodiscard]] constexpr const_iterator
  end() const noexcept
  {
    return stack + N;
  }

  [[nodiscard]] constexpr const_iterator
  cbegin() const noexcept
  {
    return begin();
  }

  [[nodiscard]] constexpr const_iterator
  cend() const noexcept
  {
    return end();
  }

  template<class I>
    requires micron::is_integral_v<I>
  constexpr reference
  operator[](I i) noexcept
  {
    return stack[i];
  }

  template<class I>
    requires micron::is_integral_v<I>
  constexpr const_reference
  operator[](I i) const noexcept
  {
    return stack[i];
  }
};
}      // namespace micron
