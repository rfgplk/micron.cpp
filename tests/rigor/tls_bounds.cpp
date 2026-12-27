//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/linux/elf/tls.hpp"
#include "../../src/linux/sys/micthread/tls.hpp"
#if defined(MICRON_ENABLE_ATTACH)
#include "../../src/thread/thread_types/auto_thread.hpp"
#endif

#include "../snowball/snowball.hpp"

namespace
{
constexpr byte initial[] = { 0x11, 0x22, 0x33 };
constexpr usize max_size = ~usize(0);

void
check_headers()
{
  using namespace micron;
  sb::test_case("only readable .tdata must fit inside the executable image");
  phdr_t table[3]{};
  table[0].p_type = elf::pt_load;
  table[0].p_flags = elf::pf_r;
  table[0].p_vaddr = reinterpret_cast<uintptr_t>(initial);
  table[0].p_filesz = table[0].p_memsz = sizeof(initial);
  table[1].p_type = elf::pt_tls;
  table[1].p_vaddr = table[0].p_vaddr;
  table[1].p_filesz = sizeof(initial);
  table[1].p_memsz = 8192;
  const auto addr = reinterpret_cast<uintptr_t>(table);
  sb::require(find_tls_in_phdrs(addr, sizeof(phdr_t), 2).image == initial);
  sb::require(!find_tls_in_phdrs(addr, 1, 2).image);
  sb::require(!find_tls_in_phdrs(addr, sizeof(phdr_t), max_size).image);
  table[1].p_filesz++;
  sb::require(!find_tls_in_phdrs(addr, sizeof(phdr_t), 2).image);
  table[1].p_filesz--;
  table[1].p_memsz = 1;
  sb::require(!find_tls_in_phdrs(addr, sizeof(phdr_t), 2).image);
  table[1].p_memsz = 8192;
  table[0].p_memsz = 1;
  sb::require(!find_tls_in_phdrs(addr, sizeof(phdr_t), 2).image);
  table[0].p_memsz = sizeof(initial);
  table[0].p_vaddr = table[1].p_vaddr = max_size - 7;
  table[2].p_type = elf::pt_phdr;
  sb::require(!find_tls_in_phdrs(addr, sizeof(phdr_t), 3).image);
  sb::end_test_case();
}

void
check_frames()
{
  using namespace micron;
  sb::test_case("invalid TLS templates cannot produce a partial frame");
  sb::require(!__tls_make_frame(initial, 3, 2, 8, 4096).base);
  sb::require(!__tls_make_frame(nullptr, 1, 1, 8, 4096).base);
  sb::require(!__tls_make_frame(initial, 3, 3, 7, 4096).base);
  sb::require(!__tls_make_frame(initial, 3, 3, 8, 4095).base);
  sb::require(!__tls_make_frame(initial, 3, max_size, 8, 4096).base);
  sb::require(!__tls_make_frame(initial, 3, max_size - 7, 8, 4096).base);
  sb::require(!__tls_make_frame(initial, 3, max_size - 128, 8, 4096).base);
  sb::require(!__tls_make_frame(initial, 3, ~u64(0), 8, 4096).base);
  sb::end_test_case();

  sb::test_case("the aligned thread pointer preserves ELF offsets even for byte-aligned TLS");
  for ( usize align = 1; align <= 4096; align *= 2 ) {
    for ( usize size : { 3u, 4095u, 4096u, 4097u } ) {
      auto frame = __tls_make_frame(initial, 3, size, align, 4096);
      sb::require(frame.base && frame.tp && frame.size % 4096 == 0);
      sb::require(reinterpret_cast<uintptr_t>(frame.tp) % alignof(void *) == 0);
      const usize block = ((size + align - 1) / align) * align;
      sb::require(frame.image_size == block);
#if defined(__micron_arch_x86_any)
      const byte *image = frame.tp - block;
      sb::require(*reinterpret_cast<byte **>(frame.tp) == frame.tp);
#elif defined(__micron_arch_riscv64)
      const byte *image = frame.tp;
      sb::require(frame.tp == frame.base);
#else
      const byte *image = frame.tp + ((2 * sizeof(void *) + align - 1) / align) * align;
#endif
      sb::require(image >= frame.base && image + block <= frame.base + frame.size);
      sb::require(reinterpret_cast<uintptr_t>(image) % align == 0);
      for ( usize i = 0; i < size; ++i ) sb::require(image[i] == (i < 3 ? initial[i] : 0));
      __tls_free_frame(frame);
    }
  }
  sb::end_test_case();
}

void
check_modules()
{
  using namespace micron::elf;
  sb::test_case("dynamic TLS validates the initial image, mapping length and requested offset");
  sb::require(!tls_register(initial, 3, 2, 16));
  sb::require(!tls_register(nullptr, 1, 3, 16));
  sb::require(!tls_register(initial, 3, 4, 3));
  sb::require(!tls_register(initial, 3, max_size, 8));
  sb::require(!tls_register(initial, 3, max_size - 8191, 8192));
  for ( usize align = 1; align <= 131072; align *= 2 ) {
    const auto id = tls_register(initial, 3, 37, align);
    sb::require(id != 0);
    tls_index_t index{ static_cast<unsigned long>(id), 0 };
    auto *p = static_cast<byte *>(__tls_get_addr(&index));
    sb::require(p && reinterpret_cast<uintptr_t>(p) % align == 0);
    for ( usize i = 0; i < 37; ++i ) sb::require(p[i] == (i < 3 ? initial[i] : 0));
    index.ti_offset = 36;
    sb::require(__tls_get_addr(&index) == p + 36);
    index.ti_offset = 37;
    sb::require(!__tls_get_addr(&index));
    index.ti_offset = max_size;
    sb::require(!__tls_get_addr(&index));
    tls_unregister(id);
  }
  __tls_release_thread();
  sb::end_test_case();
}

#if defined(MICRON_ENABLE_ATTACH)
u32
registered_frames()
{
  using namespace micron;
  u32 count = 0;
  __attach_frames_lock();
  for ( u32 i = 0; i < __attach_frame_hi; ++i ) count += __attach_frames[i] != nullptr;
  __attach_frames_unlock();
  return count;
}

void
check_attach()
{
  using namespace micron;
  sb::test_case("reusing a module slot zeroes .tbss in existing and newly seeded frames");
  sb::require(__attach_host_tls_init());
  auto frame = __tls_make_child_frame();
  sb::require(frame.base);
  u64 token = 0, off = 0;
  i64 bias;
  const u32 before = registered_frames();
  sb::require(__attach_tls_assign(reinterpret_cast<const void *>(max_size - 1), 3, 64, 16, &token, &bias, &off) < 0);
  sb::require(__attach_tls_assign(initial, 3, 64, 24, &token, &bias, &off) < 0);
  for ( int pass = 0; pass < 2; ++pass ) {
    sb::require(__attach_tls_assign(initial, 3, 64, 16, &token, &bias, &off) == 0);
    sb::require(__attach_tls_seed_current(token) == 0);
    auto *self = __attach_current_surplus_base() + off;
    auto *child = frame.base + __attach_surplus_base_off() + off;
    bool seeded = false;
    auto_thread<> worker([off, &seeded]() {
      byte *data = __attach_current_surplus_base() + off;
      seeded = data[0] == initial[0] && data[2] == initial[2] && data[3] == 0 && data[63] == 0;
      data[0] = 0xff;
    });
    sb::require(worker.join() == 0 && seeded);
    sb::require(registered_frames() == before);
    for ( usize i = 0; i < 64; ++i ) {
      sb::require(self[i] == (i < 3 ? initial[i] : 0));
      sb::require(child[i] == self[i]);
      self[i] = child[i] = 0xaf;
    }
    __attach_tls_release(token);
    sb::require(__attach_tls_seed_current(token) < 0);
  }
  __tls_free_frame(frame);
  sb::end_test_case();

  sb::test_case("assign updates running workers and join retires their slots");
  u32 phase = 0;
  bool updated = false;
  auto_thread<> live([&]() {
    __atomic_store_n(&phase, 1, __ATOMIC_RELEASE);
    while ( __atomic_load_n(&phase, __ATOMIC_ACQUIRE) == 1 ) __cpu_pause();
    const byte *data = __attach_current_surplus_base() + off;
    updated = data[0] == initial[0] && data[2] == initial[2] && !data[3] && !data[63];
  });
  while ( !__atomic_load_n(&phase, __ATOMIC_ACQUIRE) ) __cpu_pause();
  sb::require(registered_frames() == before);
  sb::require(__attach_tls_assign(initial, 3, 64, 16, &token, &bias, &off) == 0);
  __atomic_store_n(&phase, 2, __ATOMIC_RELEASE);
  sb::require(live.join() == 0 && updated);
  sb::require(registered_frames() == before - 1);
  __attach_tls_release(token);
  sb::end_test_case();

#if defined(__micron_eh)
  sb::test_case("an exception copying the launch payload retires its unused TLS frame");

  struct throw_on_copy {
    throw_on_copy() = default;
    throw_on_copy(throw_on_copy &&) = default;

    throw_on_copy(const throw_on_copy &) { throw 37; }

    void
    operator()() const
    {
    }
  };

  bool caught = false;
  try {
    throw_on_copy source;
    auto_thread<> unused(source);
  } catch ( int n ) {
    caught = n == 37;
  }
  sb::require(caught && registered_frames() == before - 1);
  sb::end_test_case();
#endif
}
#endif
}      // namespace

int
main()
{
  check_frames();
  check_headers();
  check_modules();
#if defined(MICRON_ENABLE_ATTACH)
  check_attach();
#endif
  return 1;
}
