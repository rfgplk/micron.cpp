//  Copyright (c) 2026 David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/allocator.hpp"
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

  sb::test_case("fixed mappings occupy exactly one kernel page for a short request");
  {
    auto region = micron::map_allocator<>::create(3 * micron::page_size, micron::page_size);
    // let the kernel identify the first page boundary after the aligned base
    usize step = 4096;
    while ( step <= micron::page_size && micron::munmap(reinterpret_cast<addr_t *>(region.ptr + step), 1) != 0 ) step *= 4;
    sb::require_true(step <= micron::page_size);
    byte *slot = region.ptr + step;
    slot[step] = 0x71;
    auto fixed = micron::fixed_map_allocator::create_at(slot, 137);
    sb::require(fixed.ptr, slot);
    sb::require(fixed.len, usize{ 137 });
    sb::require(abc::query_size(slot), step);
    micron::fixed_map_allocator::destroy(fixed);
    sb::require_false(abc::within(slot));
    sb::require(slot[step], byte{ 0x71 });
    micron::map_allocator<>::destroy(region);
  }
  sb::end_test_case();

  sb::test_case("mmap rejects unaligned and unrepresentable offsets");
  sb::require_true(micron::mmap_failed(micron::mmap(nullptr, micron::page_size, micron::prot_read,
                                                   micron::map_private | micron::map_anonymous, -1, 1)));
#if defined(__micron_arch_width_32)
  sb::require_true(micron::mmap_failed(micron::mmap(nullptr, micron::page_size, micron::prot_read,
                                                   micron::map_private | micron::map_anonymous, -1, i64{ 1 } << 44)));
#endif
  sb::end_test_case();
  return 1;
}
