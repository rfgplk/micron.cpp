//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../start/__tls.hpp"
#include "../../src/memory/mman.hpp"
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
  sb::require(!__tls_build_frame<__tls_mmap>(initial, 3, 2, 8, 4096).base);
  sb::require(!__tls_build_frame<__tls_mmap>(nullptr, 1, 1, 8, 4096).base);
  sb::require(!__tls_build_frame<__tls_mmap>(initial, 3, 3, 7, 4096).base);
  sb::require(!__tls_build_frame<__tls_mmap>(initial, 3, 3, 8, 4095).base);
  sb::require(!__tls_build_frame<__tls_mmap>(initial, 3, max_size, 8, 4096).base);
  sb::require(!__tls_build_frame<__tls_mmap>(initial, 3, max_size - 7, 8, 4096).base);
  sb::require(!__tls_build_frame<__tls_mmap>(initial, 3, max_size - 128, 8, 4096).base);
  sb::require(!__tls_build_frame<__tls_mmap>(initial, 3, ~u64(0), 8, 4096).base);
  sb::end_test_case();

  sb::test_case("the aligned thread pointer preserves ELF offsets even for byte-aligned TLS");
  for ( usize align = 1; align <= 4096; align *= 2 ) {
    for ( usize size : { 3u, 4095u, 4096u, 4097u } ) {
      auto frame = __tls_build_frame<__tls_mmap>(initial, 3, size, align, 4096);
      sb::require(frame.base && frame.tp && frame.size % 4096 == 0);
      sb::require(reinterpret_cast<uintptr_t>(frame.tp) % alignof(void *) == 0);
      const usize block = ((size + align - 1) / align) * align;
      sb::require(frame.image_size == block);
#if defined(__micron_arch_x86_any)
      const byte *image = frame.tp - block;
      sb::require(*reinterpret_cast<byte **>(frame.tp) == frame.tp);
#else
      const byte *image = frame.tp + ((2 * sizeof(void *) + align - 1) / align) * align;
#endif
      sb::require(image >= frame.base && image + block <= frame.base + frame.size);
      sb::require(reinterpret_cast<uintptr_t>(image) % align == 0);
      for ( usize i = 0; i < size; ++i ) sb::require(image[i] == (i < 3 ? initial[i] : 0));
      sb::require(micron::munmap(reinterpret_cast<addr_t *>(frame.base), frame.size), 0);
    }
  }
  sb::end_test_case();
}

}      // namespace

int
main()
{
  check_frames();
  check_headers();
  return 1;
}
