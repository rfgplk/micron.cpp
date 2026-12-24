//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/linux/io/ext.hpp"
#include "../../src/linux/sys/sysinfo.hpp"
#include "../../src/linux/users.hpp"
#include "../../src/memory/mman.hpp"

namespace mc = micron;
namespace px = micron::posix;

int
main()
{
  static_assert(sizeof(px::flock_t) == (alignof(i64) == 4 ? 24 : 32));
  px::auto_fd fd{ mc::memfd_create("locks", 0) };
  if ( !fd ) return 6;
  px::flock_t lock{ 1, px::seek_set, (i64(1) << 34) + 10, 64, 0 };
  if ( px::fcntl(fd.fd, px::f_setlk, &lock) ) return 6;
  if ( px::fcntl(fd.raw(), px::f_getlk64, &lock) || lock.l_type != 2 ) return 6;
  if ( px::fcntl(fd.raw(), px::f_setlk64, &lock) ) return 6;

  mc::sysinfo info{};
  const auto page = mc::getpagesizelive();
  if ( !info.mem_unit || !page || (page & (page - 1)) || page != mc::getpagesizelive() ) return 6;
  const u64 pages = static_cast<u64>(info.totalram) * info.mem_unit / page;
  if ( mc::get_phys_pages() != (pages > static_cast<u64>(__LONG_MAX__) ? -1L : static_cast<long>(pages)) ) return 6;

  const char last[] = "4294967295", bad[] = "10n", large[] = "4294967296";
  if ( px::__impl::__parse_long(last, last + 10) != 4294967295ll || px::__impl::__parse_long(bad, bad + 3) != -1
       || px::__impl::__parse_long(large, large + 10) != -1 )
    return 6;
  const char record[] = "test:x:0:";
  const char *starts[4], *ends[4];
  if ( px::__impl::__split_fields(record, record + 9, starts, ends) != 4 || starts[3] != ends[3] ) return 6;
  px::passwd_t pw{};
  px::group_t group{};
  if ( px::getpwnam(nullptr, pw) || px::getgrnam(nullptr, group) ) return 6;

  char path[32] = "/proc/self/fd/";
  unsigned end = 14;
  for ( int f = fd.raw(); f || end == 14; f /= 10 ) path[end++] = static_cast<char>('0' + f % 10);
  for ( unsigned i = 14, j = end - 1; i < j; ++i, --j ) {
    const char tmp = path[j];
    path[j] = path[i];
    path[i] = tmp;
  }
  char chunk[1024];
  for ( char &c : chunk ) c = 'a';
  for ( unsigned i = 0; i < 68; ++i )
    if ( px::write_all(fd.fd, chunk, sizeof(chunk)) != sizeof(chunk) ) return 6;
  const char *suffix = "\n42\n43";
  if ( px::write_all(fd.fd, suffix, 6) != 6 ) return 6;
  unsigned seen = 0;
  bool found = px::__impl::__read_accounts(path, [&](const char *p, const char *e) {
    ++seen;
    return px::__impl::__parse_long(p, e) == 43;
  });
  return found && seen == 2 ? 1 : 6;
}
