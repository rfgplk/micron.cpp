//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/allocator.hpp"
#include "../../src/bsd/io/sys.hpp"
#include "../../src/memory/allocation/resources.hpp"
#include "../../src/memory/new.hpp"
#include "../snowball/snowball.hpp"

namespace
{
struct grant {
  alignas(128) static inline byte storage[512]{};
  static inline usize alignment = 0;
  static inline byte *freed = nullptr;

  static micron::chunk<byte>
  allocate(usize bytes, usize requested)
  {
    alignment = requested;
    return { storage, bytes };
  }

  template<usize Alignment>
  static void
  deallocate(byte *p)
  {
    if ( Alignment == alignment ) freed = p;
  }

  static void
  deallocate(micron::chunk<byte> allocation, usize requested)
  {
    if ( requested == alignment ) freed = allocation.ptr;
  }
};

struct tracker {
  static inline usize alive = 0;

  tracker() { ++alive; }

  ~tracker() { --alive; }
};

[[gnu::noinline]] usize
scan(const char *p)
{
#if defined(__micron_x86_avx2)
  return micron::strlen256(p);
#elif defined(__micron_arm_neon)
  return micron::strlen128(p);
#else
  return micron::strlen(p);
#endif
}
}      // namespace

int
main()
{
  sb::test_case("runtime-aligned arrays return the allocator's original address on unsized delete");
  {
    u32 *array = micron::__allocator_allocate_array<grant, u32>(8, 128);
    sb::require(reinterpret_cast<uintptr_t>(array) % 128, uintptr_t{ 0 });
    array[7] = 77;
    micron::__allocator_deallocate_array<grant>(array);
    sb::require_true(grant::freed == grant::storage);
  }
  sb::end_test_case();

  sb::test_case("invalid sizes and alignments leave the previous allocation intact");
  {
#if !defined(__micron_sanitizer_owns_heap)
    sb::require_true(micron::__aligned_new::__do_alloc(static_cast<usize>(-1), 128) == nullptr);
    sb::require_true(micron::__aligned_new::__do_alloc(31, 0) == nullptr);
    sb::require_true(micron::__aligned_new::__do_alloc(31, 3) == nullptr);
#endif
    bool overflow = false;
    try {
      (void)micron::to_page(static_cast<usize>(-1));
    } catch ( const micron::except::length_error & ) {
      overflow = true;
    }
    sb::require_true(overflow);
    auto memory = micron::allocator_exact<>::create(32, 16);
    memory.ptr[31] = 3;
    bool invalid = false;
    try {
      (void)micron::allocator_exact<>::resize(memory, 64, 32, 3);
    } catch ( const micron::except::invalid_argument & ) {
      invalid = true;
    }
    sb::require_true(invalid);
    sb::require(memory.ptr[31], byte{ 3 });
    micron::allocator_exact<>::destroy(memory, 16);
  }
  sb::end_test_case();

  sb::test_case("arena resize accepts only a range inside the live bump region");
  {
    alignas(16) byte storage[64]{};
    micron::arena_resource<> arena(storage, sizeof(storage));
    auto first = arena.allocate(16);
    auto mark = arena.mark();
    auto second = arena.allocate(16);
    sb::require_true(arena.rewind(mark));
    for ( auto invalid : { second, micron::chunk<byte>{ first.ptr + 8, 9 }, micron::chunk<byte>{ first.ptr, static_cast<usize>(-1) } } ) {
      bool rejected = false;
      try {
        (void)arena.resize(invalid, 8, 8, 1);
      } catch ( const micron::except::invalid_argument & ) {
        rejected = true;
      }
      sb::require_true(rejected);
      sb::require(arena.used(), usize{ 16 });
    }
    first.ptr[0] = 0x5a;
    auto next = arena.resize(first, 17, 16, 1);
    sb::require(next.ptr[0], byte{ 0x5a });
  }
  sb::end_test_case();

  sb::test_case("replacing owned storage disposes of live objects and resets length");
  {
    using allocator = micron::allocator_exact<>;
    micron::__mutable_memory_resource<tracker, allocator> resource(3);
    micron::construct_at(resource.memory);
    resource.length = 1;
    auto replacement = allocator::create<alignof(tracker)>(sizeof(tracker));
    resource.accept(micron::move(replacement));
    sb::require_true(!replacement.ptr && !resource.length && resource.capacity == 1 && !tracker::alive);
    auto current = resource.data();
    resource.accept(micron::move(current));
    sb::require_true(!current.ptr && resource.memory);
  }
  sb::end_test_case();

  sb::test_case("mapping alignment survives resize and string scans stop at a trailing guard");
  {
    auto region = micron::map_allocator<>::create(123, micron::page_size);
    sb::require(reinterpret_cast<uintptr_t>(region.ptr) % micron::page_size, uintptr_t{ 0 });
    region.ptr[0] = 75;
    region = micron::map_allocator<>::resize(region, 3 * micron::page_size, region.len, micron::page_size);
    sb::require(reinterpret_cast<uintptr_t>(region.ptr) % micron::page_size, uintptr_t{ 0 });
    sb::require(region.ptr[0], byte{ 75 });
    micron::map_allocator<>::destroy(region);

    auto memory = micron::allocator_guarded<>::create(256, micron::page_size);
    sb::require(reinterpret_cast<uintptr_t>(memory.ptr) % micron::page_size, uintptr_t{ 0 });
    char *end = reinterpret_cast<char *>(memory.ptr + memory.len);
    end[-1] = 0;
    for ( usize n = 0; n < 128; ++n ) {
      if ( n ) *(end - n - 1) = 'a';
      sb::require(scan(end - n - 1), n);
    }
    micron::allocator_guarded<>::destroy(memory);
  }
  sb::end_test_case();

  sb::test_case("FreeBSD mmap accepts unaligned byte offsets beyond 4 GiB");
  {
    const int fd = micron::memfd_create("micron-mapping-test", 0);
    sb::require_true(fd >= 0);
    constexpr i64 offset = i64{ 1 } << 32;
    byte value = 0x73;
    sb::require_true(micron::posix::pwrite(fd, &value, 1, offset) == 1);
    sb::require_true(micron::posix::lseek(fd, offset, micron::posix::seek_set) == offset);
    sb::require_true(micron::posix::lseek(fd, -1, micron::posix::seek_cur) == offset - 1);
    sb::require_true(micron::posix::lseek(fd, -1, micron::posix::seek_set) == -EINVAL);
    auto *page = micron::mmap(nullptr, micron::page_size, micron::prot_read, micron::map_private, fd, offset);
    sb::require_false(micron::mmap_failed(page));
    sb::require(*reinterpret_cast<byte *>(page), value);
    sb::require(micron::munmap(page, micron::page_size), 0);
    byte next = 0x37;
    sb::require_true(micron::posix::pwrite(fd, &next, 1, offset + 1) == 1);
    auto *unaligned = micron::mmap(nullptr, 1, micron::prot_read, micron::map_private, fd, offset + 1);
    sb::require_false(micron::mmap_failed(unaligned));
    sb::require(*reinterpret_cast<byte *>(unaligned), next);
    sb::require(micron::munmap(unaligned, 1), 0);
    sb::require_true(micron::mmap_failed(micron::mmap(nullptr, 0, micron::prot_read, micron::map_private, fd, 0)));
    sb::require(micron::posix::close(fd), 0);
  }
  sb::end_test_case();
  return 1;
}
