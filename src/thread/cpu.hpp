//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../bits/__abc_mt.hpp"
#include "../io/console.hpp"
#include "../io/filesystem.hpp"
#include "../bsd/process/system.hpp"
#include "../bsd/sys/cpu.hpp"
#include "../bsd/sys/limits.hpp"
#include "../bsd/sys/resource.hpp"
#include "../bsd/sysctl.hpp"
#include "../memory/mman.hpp"
#include "../slice.hpp"
#include "../string/strings.hpp"
#include "../string/unistring.hpp"
#include "../types.hpp"
#include "scheduling.hpp"

#if defined(__micron_arch_x86_any)
#include "../../external/x86/cpuid.h"
#include "../../external/x86/x86.h"
#elif defined(__micron_arch_arm_any)
#include "../bsd/elf/auxval.hpp"
#endif

namespace micron
{

// WARNING: never returns 0, NEVER CHANGE IT BACK TO ZERO NEEDED TO DIFFERENTIATE FAILURE STATES
inline unsigned
cpu_count(void)
{
  const unsigned n = posix::sysctl_value<unsigned>("hw.ncpu");
  return n ? n : 1u;
}

inline unsigned
which_cpu(void)
{
  return static_cast<unsigned>(posix::getcpu());
}

inline void
set_priority(int prio, int pid = posix::getpid())
{
  posix::set_priority(posix::prio_process, pid, prio);
}

inline unsigned
park_cpu(unsigned c = 0xFFFFFFFF)
{
  if ( c == 0xFFFFFFFF ) {
    c = which_cpu();
  }
  posix::cpu_set_t set(c);
  return c < posix::cpu_setsize && posix::sched_setaffinity(0, sizeof(set), set) == 0 ? c : 0xFFFFFFFFu;
}

inline unsigned
park_cpu_pid(pid_t pid, unsigned c = 0xFFFFFFFF)
{
  if ( c == 0xFFFFFFFF ) {
    c = which_cpu();
  }
  posix::cpu_set_t set(c);
  return c < posix::cpu_setsize && posix::sched_setaffinity(pid, sizeof(set), set) == 0 ? c : 0xFFFFFFFFu;
}

inline void
park_cpu(pid_t pid, posix::cpu_set_t &set)
{
  posix::sched_setaffinity(pid, sizeof(set), set);
}

inline void
enable_all_cores(pid_t pid = 0)
{
  posix::cpu_set_t set;
  auto count = cpu_count();
  for ( usize i = 0; i < count && i < 1024; i++ ) set.cpu_set(i);      // cpu_set_t mask is 1024 bits; never index past it
  posix::sched_setaffinity(pid, sizeof(set), set);
}

struct cpu_freq_t {
  u64 cur_hz;
  u64 min_hz;
  u64 max_hz;
};

inline cpu_freq_t
cpu_freq(unsigned cpu_id = 0)
{
  cpu_freq_t f{};
  char name[40] = "dev.cpu.";
  usize pos = 8;
  char digits[10];
  usize n = 0;
  do {
    digits[n++] = '0' + cpu_id % 10;
    cpu_id /= 10;
  } while ( cpu_id );
  while ( n ) name[pos++] = digits[--n];
  for ( char c : ".freq" ) name[pos++] = c;
  const auto current = posix::sysctl_value<int>(name);
  if ( current > 0 ) f.cur_hz = static_cast<u64>(current) * 1000000;
  --pos;
  for ( char c : "_levels" ) name[pos++] = c;
  char levels[4096]{};
  usize bytes = sizeof(levels) - 1;
  if ( posix::sysctlbyname(name, levels, &bytes) == 0 ) {
    const char *p = levels;
    while ( *p ) {
      u64 hz = 0;
      while ( *p >= '0' && *p <= '9' ) hz = hz * 10 + static_cast<u64>(*p++ - '0');
      hz *= 1000000;
      if ( hz && (!f.min_hz || hz < f.min_hz) ) f.min_hz = hz;
      if ( hz > f.max_hz ) f.max_hz = hz;
      while ( *p && *p != ' ' ) ++p;
      while ( *p == ' ' ) ++p;
    }
  }
  return f;
}

template<bool D = false> class cpu_t: public scheduler_t
{
  pid_t pid;
  posix::cpu_set_t procs;
  unsigned count;

public:
  cpu_t(void) : scheduler_t(0), pid(posix::gettid()), procs(), count(cpu_count())
  {
    if ( count > posix::cpu_setsize ) count = posix::cpu_setsize;
    if constexpr ( D ) set_all();
  }

  bool
  operator[](const usize n) const
  {
    if ( n >= count ) exc<except::library_error>("micron cpu_t::operator[] out of range");
    return procs.cpu_isset(n);
  }

  void
  clear(void)
  {
    procs.cpu_zero();
  }

  auto &
  get()
  {
    return procs;
  }

  const auto &
  get() const
  {
    return procs;
  }

  bool
  at(const usize n) const
  {
    if ( n >= count ) exc<except::library_error>("micron cpu_t::at out of range");
    return procs.cpu_isset(n);
  }

  void
  set_core(const usize n)
  {
    if ( n >= count ) exc<except::library_error>("micron cpu_t::set_core out of range");
    procs.cpu_set(n);
  }

  void
  update_cores(void)
  {
    posix::set_affinity(pid, procs);
  }

  void
  update(void)
  {
    load_scheduler(pid);
    posix::set_affinity(pid, procs);
  }

  unsigned
  core_count() const
  {
    return count;
  }

  void
  clear_core(const usize n)
  {
    if ( n >= count ) exc<except::library_error>("micron cpu_t::clear_core out of range");
    procs.cpu_clr(n);
  }

  void
  set_all()
  {
    for ( usize i = 0; i < count; i++ ) procs.cpu_set(i);
  }

  usize
  active_count() const
  {
    return procs.cpu_count();
  }

  unsigned
  pin(unsigned c = 0xFFFFFFFF)
  {
    if ( c == 0xFFFFFFFF ) c = which_cpu();
    if ( c >= posix::cpu_setsize ) return 0xFFFFFFFFu;
    posix::cpu_set_t next(c);
    if ( posix::sched_setaffinity(pid, sizeof(next), next) < 0 ) return 0xFFFFFFFFu;
    procs = next;
    return c;
  }

  cpu_freq_t
  freq(unsigned cpu_id = 0) const
  {
    return cpu_freq(cpu_id);
  }

  bool
  is_online(unsigned cpu_id) const
  {
    posix::cpu_set_t cpus;
    return cpu_id < posix::cpu_setsize && micron::syscall(SYS_cpuset_getaffinity, 1, 1, -1, sizeof(cpus), &cpus) == 0
           && cpus.cpu_isset(cpu_id);
  }

  void
  set_priority(int prio)
  {
    micron::set_priority(prio, pid);
  }

  u32
  cache_line_size(unsigned core_id = 0) const
  {
    (void)core_id;
    return posix::sysctl_value<u32>("machdep.cacheline_size", 64);
  }
};

enum class cpu_vendor : u8 {
  unknown = 0,
  intel,
  amd,
  arm_ltd,
  broadcom,
  cavium,
  fujitsu,
  hisilicon,
  nvidia,
  qualcomm,
  samsung,
  apple,
  marvell,
  ampere,
  microsoft,
  phytium,
  centaur,
  cyrix,
  transmeta,
  via,
};

struct cache_info_t {
  u16 type;
  u16 level;
  u32 line_size;
  u32 associativity;
  u32 sets;
  u64 size;
};

struct core_info_t {
  u8 type;
  u8 cluster;
  u64 freq;
  cache_info_t caches[5];
};

// unified cpu features across x86 arm
// NOTE: if we add support for more uarches, consider refactoring this out
struct cpu_features_t {
  char fp;
  char simd;
  char aes;
  char sha1;
  char sha2;
  char sha3;
  char sha512;
  char sm3;
  char sm4;
  char crc32;
  char popcnt;
  char fma;
  char f16c;
  char bf16;
  char i8mm;
  char rdrand;
  char atomics;

  // 8086
  char sse;
  char sse2;
  char sse3;
  char ssse3;
  char sse4_1;
  char sse4_2;
  char avx;
  char avx2;
  char avx512f;
  char avx512cd;
  char avx512bw;
  char avx512dq;
  char avx512vl;
  char avx512vnni;
  char avx512bf16;
  char avx512fp16;
  char avx512ifma;
  char avx512vbmi;
  char avx512vbmi2;
  char avx512bitalg;
  char avx512vpopcntdq;
  char avx_vnni;
  char avx_ifma;
  char avx10;
  char amx_tile;
  char amx_int8;
  char amx_bf16;
  char amx_fp16;
  char gfni;
  char vaes;
  char vpclmulqdq;
  char bmi1;
  char bmi2;
  char adx;
  char movbe;
  char serialize;
  char hle;
  char rtm;
  char sgx;
  char mpx;
  char spec_ctrl;
  char erms;
  char fsgsbase;
  char rdseed;
  char clflushopt;
  char clwb;
  char pclmulqdq;
  char xsave;
  char osxsave;
  char hypervisor;
  char tsc;
  char mmx;
  char cmov;
  char htt;
  char fpu;
  char nx;
  char syscall_x86;
  char amd_3dnow;
  char amd_3dnowext;
  char fma4;
  char xop;
  char tbm;
  char sse4a;
  char apx_f;

  // arm
  char asimd;
  char pmull;
  char sve;
  char sve2;
  char sve2p1;
  char sve_aes;
  char sve_bitperm;
  char sve_bf16;
  char sve_i8mm;
  char sve_f32mm;
  char sve_f64mm;
  char sme;
  char sme2;
  char sme2p1;
  char lse128;
  char dotprod;
  char fphp;
  char asimdhp;
  char asimdrdm;
  char jscvt;
  char fcma;
  char flagm;
  char flagm2;
  char lrcpc;
  char ilrcpc;
  char lrcpc3;
  char dcpop;
  char dcpodp;
  char dit;
  char mte;
  char mte3;
  char bti;
  char paca;
  char pacg;
  char ssbs;
  char sb;
  char mops;
  char hbc;
  char cssc;
  char frint;
  char wfxt;
  char rng;
  char ecv;
  char fpmr;
  char lut;
  char faminmax;
};

inline constexpr unsigned
simd_width()
{
#if defined(__micron_arch_x86_any)
  return __micron_x86_simd_width;
#elif defined(__micron_arch_arm_any)
#if defined(__micron_arm_sve2)
  return 0; /* SVE is VL-agnostic */
#elif defined(__micron_arm_sve)
  return 0;
#elif defined(__micron_arm_neon)
  return 128;
#else
  return 0;
#endif
#else
  return 0;
#endif
}

namespace __impl
{

#if defined(__micron_arch_x86_any)

inline bool
__have_cpuid()
{
  return have_cpuid() != 0;
}

inline int
__max_leaf()
{
  return maximum_leaf();
}

inline void
__fill_features(const processor_t &raw, cpu_features_t &f)
{
  micron::memset(&f, 0, sizeof(cpu_features_t));
  const auto &r = raw.features;

  f.fp = r.fpu;
  f.simd = r.sse2;
  f.aes = r.aes;
  f.sha1 = 0;
  f.sha2 = r.sha;
  f.sha3 = 0;
  f.sha512 = 0;
  f.sm3 = r.sm3;
  f.sm4 = r.sm4;
  f.crc32 = 0;
  f.popcnt = r.popcnt;
  f.fma = r.fma;
  f.f16c = r.f16c;
  f.bf16 = r.avx512_bf16;
  f.i8mm = 0;
  f.rdrand = r.rdrand;
  f.atomics = 1;

  f.sse = r.sse;
  f.sse2 = r.sse2;
  f.sse3 = r.sse3;
  f.ssse3 = r.ssse3;
  f.sse4_1 = r.sse4_1;
  f.sse4_2 = r.sse4_2;
  f.avx = r.avx;
  f.avx2 = r.avx2;
  f.avx512f = r.avx512f;
  f.avx512cd = r.avx512cd;
  f.avx512bw = r.avx512bw;
  f.avx512dq = r.avx512dq;
  f.avx512vl = r.avx512vl;
  f.avx512vnni = r.avx512vnni;
  f.avx512bf16 = r.avx512_bf16;
  f.avx512fp16 = r.avx512_fp16;
  f.avx512ifma = r.avx512ifma;
  f.avx512vbmi = r.avx512vbmi;
  f.avx512vbmi2 = r.avx512vbmi2;
  f.avx512bitalg = r.avx512bitalg;
  f.avx512vpopcntdq = r.avx512vpopcntdq;
  f.avx_vnni = r.avx_vnni;
  f.avx_ifma = r.avx_ifma;
  f.avx10 = r.avx10;
  f.amx_tile = r.amx_tile;
  f.amx_int8 = r.amx_int8;
  f.amx_bf16 = r.amx_bf16;
  f.amx_fp16 = r.amx_fp16;
  f.gfni = r.gfni;
  f.vaes = r.vaes;
  f.vpclmulqdq = r.vpclmulqdq;
  f.bmi1 = r.bmi1;
  f.bmi2 = r.bmi2;
  f.adx = r.adx;
  f.movbe = r.movbe;
  f.serialize = r.serialize;
  f.hle = r.hle;
  f.rtm = r.rtm;
  f.sgx = r.sgx;
  f.mpx = r.mpx;
  f.spec_ctrl = r.spec_ctrl;
  f.erms = r.erms;
  f.fsgsbase = r.fsgsbase;
  f.rdseed = r.rdseed;
  f.clflushopt = r.clflushopt;
  f.clwb = r.clwb;
  f.pclmulqdq = r.pclmulqdq;
  f.xsave = r.xsave;
  f.osxsave = r.osxsave;
  f.hypervisor = r.hypervisor;
  f.tsc = r.tsc;
  f.mmx = r.mmx;
  f.cmov = r.cmov;
  f.htt = r.htt;
  f.fpu = r.fpu;
  f.nx = r.nx;
  f.syscall_x86 = r.syscall;
  f.amd_3dnow = r.amd_3dnow;
  f.amd_3dnowext = r.amd_3dnowext;
  f.fma4 = r.fma4;
  f.xop = r.xop;
  f.tbm = r.tbm;
  f.sse4a = r.sse4a;
  f.apx_f = r.apx_f;
}

inline cpu_vendor
__map_vendor(char v)
{
  switch ( v ) {
  case GenuineIntel:
    return cpu_vendor::intel;
  case AuthenticAMD:
    return cpu_vendor::amd;
  case CentaurHauls:
    return cpu_vendor::centaur;
  case CyrixInstead:
    return cpu_vendor::cyrix;
  case TransmetaCPU:
  case GenuineTMx86:
    return cpu_vendor::transmeta;
  case VIA_VIA_VIA_:
    return cpu_vendor::via;
  default:
    return cpu_vendor::unknown;
  }
}

inline void
__fill_caches(const processor_t &raw, core_info_t *cores, int n)
{
  for ( int j = 0; j < n; j++ ) {
    cores[j].type = static_cast<u8>(raw.core[j].type);
    cores[j].cluster = 0;
    cores[j].freq = raw.core[j].freq;
    for ( int i = 0; i < 5; i++ ) {
      const auto &c = raw.core[j].caches[i];
      cores[j].caches[i].type = c.type;
      cores[j].caches[i].level = c.level;
      cores[j].caches[i].line_size = c.coherency;
      cores[j].caches[i].associativity = c.associativity;
      cores[j].caches[i].sets = c.sets;
      cores[j].caches[i].size = c.size;
    }
  }
}

#elif defined(__micron_arch_arm_any)
}      // namespace __impl

struct processor_t {
  u64 hwcap, hwcap2;
  u8 implementer, variant, revision;
  u16 part;
  char vendor;
};

namespace __impl
{
inline bool __have_cpuid() { return true; }
inline int __max_leaf() { return 8; }

inline void
__fill_features(const processor_t &raw, cpu_features_t &f)
{
  f = {};
  f.fp = (raw.hwcap >> 0) & 1;
  f.simd = (raw.hwcap >> 1) & 1;
  f.aes = (raw.hwcap >> 3) & 1;
  f.sha1 = (raw.hwcap >> 5) & 1;
  f.sha2 = (raw.hwcap >> 6) & 1;
  f.sha3 = (raw.hwcap >> 17) & 1;
  f.sha512 = (raw.hwcap >> 21) & 1;
  f.sm3 = (raw.hwcap >> 18) & 1;
  f.sm4 = (raw.hwcap >> 19) & 1;
  f.crc32 = (raw.hwcap >> 7) & 1;
  f.popcnt = (raw.hwcap >> 1) & 1;
  f.fma = (raw.hwcap >> 0) & 1;
  f.bf16 = (raw.hwcap2 >> 14) & 1;
  f.i8mm = (raw.hwcap2 >> 13) & 1;
  f.rdrand = (raw.hwcap2 >> 16) & 1;
  f.atomics = (raw.hwcap >> 8) & 1;
  f.asimd = (raw.hwcap >> 1) & 1;
  f.pmull = (raw.hwcap >> 4) & 1;
  f.sve = (raw.hwcap >> 22) & 1;
  f.sve2 = (raw.hwcap2 >> 1) & 1;
  f.sve2p1 = (raw.hwcap2 >> 36) & 1;
  f.sme = (raw.hwcap2 >> 23) & 1;
  f.sme2 = (raw.hwcap2 >> 37) & 1;
  f.sme2p1 = (raw.hwcap2 >> 38) & 1;
  f.lse128 = (raw.hwcap2 >> 47) & 1;
  f.dotprod = (raw.hwcap >> 20) & 1;
  f.fphp = (raw.hwcap >> 9) & 1;
  f.asimdhp = (raw.hwcap >> 10) & 1;
  f.asimdrdm = (raw.hwcap >> 12) & 1;
  f.jscvt = (raw.hwcap >> 13) & 1;
  f.fcma = (raw.hwcap >> 14) & 1;
  f.flagm = (raw.hwcap >> 27) & 1;
  f.flagm2 = (raw.hwcap2 >> 7) & 1;
  f.lrcpc = (raw.hwcap >> 15) & 1;
  f.ilrcpc = (raw.hwcap >> 26) & 1;
  f.lrcpc3 = (raw.hwcap2 >> 46) & 1;
  f.dcpop = (raw.hwcap >> 16) & 1;
  f.dcpodp = (raw.hwcap2 >> 0) & 1;
  f.dit = (raw.hwcap >> 24) & 1;
  f.mte = (raw.hwcap2 >> 18) & 1;
  f.mte3 = (raw.hwcap2 >> 22) & 1;
  f.bti = (raw.hwcap2 >> 17) & 1;
  f.paca = (raw.hwcap >> 30) & 1;
  f.pacg = (raw.hwcap >> 31) & 1;
  f.ssbs = (raw.hwcap >> 28) & 1;
  f.sb = (raw.hwcap >> 29) & 1;
  f.mops = (raw.hwcap2 >> 43) & 1;
  f.hbc = (raw.hwcap2 >> 44) & 1;
  f.cssc = (raw.hwcap2 >> 34) & 1;
  f.frint = (raw.hwcap2 >> 8) & 1;
  f.wfxt = (raw.hwcap2 >> 31) & 1;
  f.rng = (raw.hwcap2 >> 16) & 1;
  f.ecv = (raw.hwcap2 >> 19) & 1;
  f.fpmr = (raw.hwcap2 >> 48) & 1;
  f.lut = (raw.hwcap2 >> 49) & 1;
  f.faminmax = (raw.hwcap2 >> 50) & 1;
}

inline cpu_vendor
__map_vendor(char v)
{
  switch ( (unsigned char)v ) {
  case 0x41:
    return cpu_vendor::arm_ltd;
  case 0x42:
    return cpu_vendor::broadcom;
  case 0x43:
    return cpu_vendor::cavium;
  case 0x46:
    return cpu_vendor::fujitsu;
  case 0x48:
    return cpu_vendor::hisilicon;
  case 0x4E:
    return cpu_vendor::nvidia;
  case 0x51:
    return cpu_vendor::qualcomm;
  case 0x53:
    return cpu_vendor::samsung;
  case 0x61:
    return cpu_vendor::apple;
  case 0x56:
    return cpu_vendor::marvell;
  case 0xC0:
    return cpu_vendor::ampere;
  case 0x6D:
    return cpu_vendor::microsoft;
  case 0x70:
    return cpu_vendor::phytium;
  default:
    return cpu_vendor::unknown;
  }
}

inline void
__fill_caches(const processor_t &raw, core_info_t *cores, int n)
{
  for ( int j = 0; j < n; j++ ) {
    (void)raw;
    cores[j].freq = cpu_freq(static_cast<unsigned>(j)).cur_hz;
    cores[j].caches[0].line_size = posix::sysctl_value<u32>("machdep.cacheline_size", 64);
  }
}

#endif

};      // namespace __impl

// NOTE: this class is huge (70KB roughly)
// use with caution
class proc_t
{
  struct __data {
    processor_t raw;
    core_info_t cores[256];
  };

  mutable __data *data_;
  mutable cpu_features_t features_;
  mutable cpu_vendor vendor_;
  unsigned count_;
  mutable int arch_level_;
  mutable atomic_token<u8> probed_;
  mutable atomic_token<u8> probed_full_;

public:
  ~proc_t()
  {
    if ( data_ ) {
      micron::try_unmap(data_, sizeof(__data));
      data_ = nullptr;
    }
  }

  proc_t() : data_(nullptr), vendor_(cpu_vendor::unknown), count_(cpu_count()), arch_level_(0), probed_(0), probed_full_(0)
  {
    micron::memset(&features_, 0, sizeof(cpu_features_t));
  }

  proc_t(const proc_t &) = delete;
  proc_t &operator=(const proc_t &) = delete;
  proc_t(proc_t &&) = delete;
  proc_t &operator=(proc_t &&) = delete;

  static proc_t &
  instance()
  {
    static proc_t inst;
    return inst;
  }

  void
  __ensure_data()
  {
    if ( __atomic_load_n(&data_, __ATOMIC_ACQUIRE) ) return;
    auto *mapping = micron::addrmap(sizeof(__data));
    if ( !mapping || micron::mmap_failed(mapping) ) return;
    auto *candidate = new (static_cast<void *>(mapping)) __data{};
    __data *expected = nullptr;
    if ( !__atomic_compare_exchange_n(&data_, &expected, candidate, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) )
      micron::try_unmap(mapping, sizeof(__data));
  }

  void
  probe()
  {
    if ( probed_.get(memory_order_acquire) == 2 ) return;
    u8 expected = 0;
    if ( !probed_.compare_exchange_strong(expected, 1, memory_order_acq_rel, memory_order_acquire) ) {
      while ( probed_.get(memory_order_acquire) != 2 ) __cpu_pause();
      return;
    }

    if ( !__impl::__have_cpuid() ) {
      probed_.store(2, memory_order_release);
      return;
    }

    __ensure_data();
    if ( !data_ ) {
      probed_.store(2, memory_order_release);
      return;
    }
#if defined(__micron_arch_arm64)
    auto &raw = data_->raw;
    raw.hwcap = getauxval(at_hwcap);
    raw.hwcap2 = getauxval(at_hwcap2);
    u64 midr = posix::sysctl_value<u64>("machdep.midr");
    raw.vendor = raw.implementer = static_cast<u8>(midr >> 24);
    raw.variant = (midr >> 20) & 15;
    raw.part = (midr >> 4) & 4095;
    raw.revision = midr & 15;
#else
    info(&data_->raw);
#endif

    arch_level_ = __impl::__max_leaf();
    vendor_ = __impl::__map_vendor(data_->raw.vendor);
    __impl::__fill_features(data_->raw, features_);

    probed_.store(2, memory_order_release);
  }

  void
  probe_full()
  {
    if ( probed_.get(memory_order_acquire) != 2 ) probe();
    if ( probed_full_.get(memory_order_acquire) == 2 || !data_ ) return;
    u8 expected = 0;
    if ( !probed_full_.compare_exchange_strong(expected, 1, memory_order_acq_rel, memory_order_acquire) ) {
      while ( probed_full_.get(memory_order_acquire) != 2 ) __cpu_pause();
      return;
    }

#if defined(__micron_arch_x86_any)
    spec(&data_->raw);
#endif

    int n = static_cast<int>(count_);
    if ( n > 256 ) n = 256;
    __impl::__fill_caches(data_->raw, data_->cores, n);

    probed_full_.store(2, memory_order_release);
  }

  bool
  is_probed() const
  {
    return probed_.get(memory_order_acquire) == 2;
  }

  bool
  is_probed_full() const
  {
    return probed_full_.get(memory_order_acquire) == 2;
  }

  void
  __ensure_probed() const
  {
    const_cast<proc_t *>(this)->probe();
  }

  void
  __ensure_probed_full() const
  {
    const_cast<proc_t *>(this)->probe_full();
  }

  unsigned
  core_count() const
  {
    return count_;
  }

  cpu_vendor
  vendor() const
  {
    __ensure_probed();
    return vendor_;
  }

  int
  arch_level() const
  {
    __ensure_probed();
    return arch_level_;
  }

  const cpu_features_t &
  features() const
  {
    __ensure_probed();
    return features_;
  }

  const core_info_t &
  core(unsigned n) const
  {
    static const core_info_t __empty_core{};
    if ( n >= count_ || n >= 256 ) return __empty_core;
    __ensure_probed_full();
    if ( !data_ ) return __empty_core;
    return data_->cores[n];
  }

  bool
  has_avx() const
  {
    return features().avx;
  }

  bool
  has_avx2() const
  {
    return features().avx2;
  }

  bool
  has_avx512() const
  {
    return features().avx512f;
  }

  bool
  has_sse42() const
  {
    return features().sse4_2;
  }

  bool
  has_neon() const
  {
    return features().asimd;
  }

  bool
  has_sve() const
  {
    return features().sve;
  }

  bool
  has_sve2() const
  {
    return features().sve2;
  }

  bool
  has_sme() const
  {
    return features().sme;
  }

  bool
  has_aes() const
  {
    return features().aes;
  }

  bool
  has_sha() const
  {
    return features().sha2;
  }

  bool
  has_crc32() const
  {
    return features().crc32;
  }

  bool
  has_bf16() const
  {
    return features().bf16;
  }

  bool
  has_fma() const
  {
    return features().fma;
  }

  bool
  has_bmi2() const
  {
    return features().bmi2;
  }

  bool
  has_popcnt() const
  {
    return features().popcnt;
  }

  bool
  has_atomics() const
  {
    return features().atomics;
  }

  bool
  has_dotprod() const
  {
    return features().dotprod;
  }

  bool
  has(const char cpu_features_t::*field) const
  {
    return features().*field != 0;
  }

#if defined(__micron_arch_x86_any)
  u8
  family() const
  {
    __ensure_probed();
    return data_ ? static_cast<u8>(data_->raw.family) : 0;
  }

  u8
  model() const
  {
    __ensure_probed();
    return data_ ? static_cast<u8>(data_->raw.model) : 0;
  }

  u8
  stepping() const
  {
    __ensure_probed();
    return data_ ? static_cast<u8>(data_->raw.stepping) : 0;
  }

  u8
  efamily() const
  {
    __ensure_probed();
    return data_ ? static_cast<u8>(data_->raw.efamily) : 0;
  }

  u8
  emodel() const
  {
    __ensure_probed();
    return data_ ? static_cast<u8>(data_->raw.emodel) : 0;
  }
#elif defined(__micron_arch_arm_any)
  u8
  implementer() const
  {
    __ensure_probed();
    return data_ ? data_->raw.implementer : 0;
  }

  u16
  part() const
  {
    __ensure_probed();
    return data_ ? data_->raw.part : 0;
  }

  u8
  variant() const
  {
    __ensure_probed();
    return data_ ? data_->raw.variant : 0;
  }

  u8
  revision() const
  {
    __ensure_probed();
    return data_ ? data_->raw.revision : 0;
  }
#endif

  const cache_info_t *
  l1d(unsigned core_id = 0) const
  {
    if ( core_id >= count_ || core_id >= 256 || probed_full_.get(memory_order_acquire) != 2 || !data_ ) return nullptr;
    for ( int i = 0; i < 5; i++ )
      if ( data_->cores[core_id].caches[i].level == 1 && data_->cores[core_id].caches[i].type == 1 )
        return &data_->cores[core_id].caches[i];
    return nullptr;
  }

  const cache_info_t *
  l1i(unsigned core_id = 0) const
  {
    if ( core_id >= count_ || core_id >= 256 || probed_full_.get(memory_order_acquire) != 2 || !data_ ) return nullptr;
    for ( int i = 0; i < 5; i++ )
      if ( data_->cores[core_id].caches[i].level == 1 && data_->cores[core_id].caches[i].type == 2 )
        return &data_->cores[core_id].caches[i];
    return nullptr;
  }

  const cache_info_t *
  l2(unsigned core_id = 0) const
  {
    if ( core_id >= count_ || core_id >= 256 || probed_full_.get(memory_order_acquire) != 2 || !data_ ) return nullptr;
    for ( int i = 0; i < 5; i++ )
      if ( data_->cores[core_id].caches[i].level == 2 ) return &data_->cores[core_id].caches[i];
    return nullptr;
  }

  const cache_info_t *
  l3(unsigned core_id = 0) const
  {
    if ( core_id >= count_ || core_id >= 256 || probed_full_.get(memory_order_acquire) != 2 || !data_ ) return nullptr;
    for ( int i = 0; i < 5; i++ )
      if ( data_->cores[core_id].caches[i].level == 3 ) return &data_->cores[core_id].caches[i];
    return nullptr;
  }

  u32
  cache_line_size(unsigned core_id = 0) const
  {
    auto *d = l1d(core_id);
    return d ? d->line_size : 64;
  }

  unsigned
  sve_vector_bytes() const
  {
#if defined(__micron_arch_arm64) && defined(__micron_arm_sve)
    u64 vl;
    __asm__ volatile("rdvl %0, #1" : "=r"(vl));
    return (unsigned)vl;
#else
    return 0;
#endif
  }

  unsigned
  sve_vector_bits() const
  {
    return sve_vector_bytes() * 8;
  }

  cpu_freq_t
  freq(unsigned cpu_id = 0) const
  {
    return cpu_freq(cpu_id);
  }

  const processor_t *
  raw() const
  {
    __ensure_probed();
    return data_ ? &data_->raw : nullptr;
  }

  processor_t *
  raw()
  {
    probe();
    if ( !data_ ) return nullptr;
    return &data_->raw;
  }
};

};      // namespace micron
