//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once
#include "../sys/sysinfo.hpp"
#include "constrained.hpp"

namespace micron::elf::constrained
{
enum class phase : u8 { none, validation, reserve, protect };

struct fault {
  status code = status::ok;
  phase where = phase::none;
  int error = 0;
};

// A private mapping, without registration in global symbol/TLS tables. Calling
// entry is the worker's responsibility after its final confinement is installed.
// Keep immutable input bytes alive until load returns. No input view survives.
class module
{
  u8 *__base = nullptr;
  layout __layout{};

public:
  module() = default;
  module(const module &) = delete;
  module &operator=(const module &) = delete;

  module(module &&other) noexcept : __base(other.__base), __layout(other.__layout)
  {
    other.__base = nullptr;
    other.__layout = {};
  }

  module &
  operator=(module &&other) noexcept
  {
    if ( this != &other ) {
      reset();
      __base = other.__base;
      __layout = other.__layout;
      other.__base = nullptr;
      other.__layout = {};
    }
    return *this;
  }

  ~module() { reset(); }

  void
  reset() noexcept
  {
    if ( __base ) (void)micron::munmap(reinterpret_cast<addr_t *>(__base), __layout.bytes);
    __base = nullptr;
    __layout = {};
  }

  bool
  loaded() const noexcept
  {
    return __base != nullptr;
  }

  const layout &
  description() const noexcept
  {
    return __layout;
  }

  const u8 *
  data() const noexcept
  {
    return __base;
  }

  void *
  entry() const noexcept
  {
    return __base ? __base + __layout.entry : nullptr;
  }

  [[nodiscard]] status
  load(const u8 *bytes, usize size, fault &failure, const limits &limit = {}) noexcept
  {
    failure = {};
    auto fail = [&](status code, phase at, int error = 0) {
      failure = { code, at, error };
      return code;
    };
    if ( loaded() ) return fail(status::invalid, phase::validation);
    layout admitted;
    const auto checked = validate(bytes, size, admitted, limit);
    if ( checked != status::ok ) return fail(checked, phase::validation);
    if ( micron::getpagesizelive() != 4096 ) return fail(status::unsupported, phase::validation);
    auto next = module{};
    auto *mapped = micron::mmap(nullptr, admitted.bytes, prot_read | prot_write | (prot_exec << 3), map_private | map_anonymous, -1, 0);
    if ( micron::mmap_failed(mapped) ) return fail(status::io, phase::reserve, -static_cast<int>(reinterpret_cast<intptr_t>(mapped)));
    next.__base = reinterpret_cast<u8 *>(mapped);
    next.__layout = admitted;
    for ( usize i = 0; i < admitted.count; ++i ) {
      const auto &segment = admitted.loads[i];
      if ( segment.filesz ) micron::bytecpy(next.__base + segment.vaddr, bytes + segment.offset, segment.filesz);
    }
    const read::source source(bytes, size);
    for ( usize i = 0; i < admitted.relocation_count; ++i ) {
      rela_t relocation;
      if ( !__impl::record(source, admitted.relocation_file + i * sizeof(rela_t), relocation) )
        return fail(status::invalid, phase::validation);
      const auto value = reinterpret_cast<uintptr_t>(next.__base) + static_cast<u64>(relocation.addend);
      micron::bytecpy(next.__base + relocation.offset, reinterpret_cast<const u8 *>(&value), sizeof(value));
    }
    auto protect = [&](u64 offset, usize length, int flags) {
      const int result = micron::mprotect(reinterpret_cast<addr_t *>(next.__base + offset), length, flags);
      return result < 0 ? fail(status::io, phase::protect, -result) : status::ok;
    };
    auto result = protect(0, admitted.bytes, prot_none);
    if ( result != status::ok ) return result;
    for ( usize i = 0; i < admitted.count; ++i ) {
      const auto &segment = admitted.loads[i];
      const u64 begin = __impl::floor(segment.vaddr), end = __impl::ceil(segment.vaddr + segment.memsz);
      const int flags = prot_read | ((segment.flags & pf_w) ? prot_write : 0) | ((segment.flags & pf_x) ? prot_exec : 0);
      result = protect(begin, end - begin, flags);
      if ( result != status::ok ) return result;
    }
    if ( admitted.relro_end > admitted.relro_begin ) {
      result = protect(admitted.relro_begin, admitted.relro_end - admitted.relro_begin, prot_read);
      if ( result != status::ok ) return result;
    }
    *this = static_cast<module &&>(next);
    return status::ok;
  }
};
}      // namespace micron::elf::constrained
