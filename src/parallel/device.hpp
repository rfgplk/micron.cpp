//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../gfx/compute.hpp"

namespace micron::parallel
{
template<class T>
concept device_element = micron::is_object_v<T> && micron::is_trivially_copyable_v<T> && !micron::is_pointer_v<T> && !micron::is_const_v<T>
                         && !micron::is_volatile_v<T>;

template<class Kernel, class T>
concept kernel_argument = requires(Kernel &k, const T &value) { k.set(0, value); };

template<class Device, device_element T> class device_buffer
{
  typename Device::buffer_type __storage{};

  [[nodiscard]] bool
  __contains(usize count, usize offset) const noexcept
  {
    return count && offset <= size() && count <= size() - offset;
  }

public:
  [[nodiscard]] usize
  size() const noexcept
  {
    return __storage.size() / sizeof(T);
  }

  [[nodiscard]] const typename Device::buffer_type &
  storage() const noexcept
  {
    return __storage;
  }

  void
  reset() noexcept
  {
    __storage.reset();
  }

  [[nodiscard]] i32
  allocate(Device &dev, usize count, gfx::buffer_access access = gfx::buffer_access::read_write) noexcept
  {
    if ( count > micron::numeric_limits<usize>::max() / sizeof(T) ) return Device::invalid_argument;
    return dev.allocate(__storage, count * sizeof(T), access);
  }

  [[nodiscard]] i32
  write(Device &dev, const T *src, usize count, usize offset = 0) const noexcept
  {
    if ( !__contains(count, offset) ) return Device::invalid_argument;
    return dev.write(__storage, src, count * sizeof(T), offset * sizeof(T));
  }

  [[nodiscard]] i32
  read(Device &dev, T *dst, usize count, usize offset = 0) const noexcept
  {
    if ( !__contains(count, offset) ) return Device::invalid_argument;
    return dev.read(__storage, dst, count * sizeof(T), offset * sizeof(T));
  }

  [[nodiscard]] i32
  copy_to(Device &dev, const device_buffer &dst, usize count, usize src_offset = 0, usize dst_offset = 0) const noexcept
  {
    if ( !__contains(count, src_offset) || !dst.__contains(count, dst_offset) ) return Device::invalid_argument;
    return dev.copy(__storage, dst.storage(), count * sizeof(T), src_offset * sizeof(T), dst_offset * sizeof(T));
  }
};

template<class Device, usize Steps, u32 Arguments = 16> class device_sequence
{
  static_assert(Steps && Arguments);
  using kernel = typename Device::template kernel_type<Arguments>;
  micron::aggregate_array<kernel, Steps> __kernels{};
  micron::aggregate_array<gfx::compute_range, Steps> __ranges{};
  usize __count{};

public:
  [[nodiscard]] usize
  size() const noexcept
  {
    return __count;
  }

  [[nodiscard]] bool
  ready() const noexcept
  {
    if ( __count != Steps ) return false;
    for ( const auto &fn : __kernels )
      if ( !fn.ready() ) return false;
    return true;
  }

  void
  reset() noexcept
  {
    while ( __count ) __kernels[--__count].reset();
  }

  template<class... Args>
    requires(kernel_argument<kernel, Args> && ...)
  [[nodiscard]] i32
  append(const Device &dev, const typename Device::program_type &program, const char *entry, gfx::compute_range range,
         const Args &...args) noexcept
  {
    if ( __count == Steps ) return Device::invalid_state;
    if ( __count )
      if ( i32 err = dev.validate(__kernels[0], __ranges[0]) ) return err;
    auto &fn = __kernels[__count];
    if ( i32 err = dev.create(fn, program, entry) ) return err;
    i32 err{};
    if ( fn.argument_count() != sizeof...(Args) ) err = Device::invalid_argument;
    u32 index{};
    if ( !err && (... && !(err = fn.set(index++, args))) ) err = dev.validate(fn, range);
    if ( err ) {
      fn.reset();
      return err;
    }
    __ranges[__count++] = range;
    return 0;
  }

  template<class T>
    requires kernel_argument<kernel, T>
  [[nodiscard]] i32
  set(usize step, u32 index, const T &value) noexcept
  {
    if ( step >= Steps || step >= __count ) return Device::invalid_argument;
    return __kernels[step].set(index, value);
  }

  [[nodiscard]] i32
  enqueue(Device &dev, typename Device::event_type *done = nullptr) const noexcept
  {
    if ( !ready() || (done && done->valid()) ) return Device::invalid_state;
    for ( usize i = 0; i < Steps; ++i ) {
      if ( i32 err = dev.enqueue(__kernels[i], __ranges[i], i + 1 == Steps ? done : nullptr) ) return err;
    }
    return 0;
  }
};
}      // namespace micron::parallel
