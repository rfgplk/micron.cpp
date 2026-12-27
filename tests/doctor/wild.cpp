
#include "../../src/std.hpp"

static bool
eq(const char *a, const char *b)
{
  while ( *a && *b ) {
    if ( *a != *b ) return false;
    ++a;
    ++b;
  }
  return *a == *b;
}

int
main(int argc, char **argv)
{
  const char *what = (argc > 1) ? argv[1] : "guard";

  byte *keep[4];
  for ( int i = 0; i < 4; ++i ) keep[i] = abc::alloc(64u + 64u * static_cast<usize>(i));
  (void)keep;

  micron::posix::sigset_t blk{};
  micron::posix::sigemptyset(blk);
  micron::posix::sigaddset(blk, micron::posix::sig_usr1);
  micron::posix::sigaddset(blk, micron::posix::sig_usr2);
  micron::posix::sigprocmask(micron::posix::sig_block, blk, nullptr);
  const long pid = static_cast<long>(micron::syscall(SYS_getpid));
  const long tid = static_cast<long>(micron::__thread_id());
  micron::syscall(SYS_thr_kill2, pid, tid, micron::posix::sig_usr2);

  if ( eq(what, "null") ) {
    volatile int *p = reinterpret_cast<volatile int *>(0x10);
    return *p;
  }
  if ( eq(what, "noncanon") ) {
    volatile int *p = reinterpret_cast<volatile int *>(0xdead000000000000ULL);
    return *p;
  }

  constexpr usize page = micron::page_size;
  auto *m = reinterpret_cast<byte *>(
      micron::mmap(nullptr, 2 * page, micron::prot_read | micron::prot_write, micron::map_private | micron::map_anonymous, -1, 0));
  if ( micron::mmap_failed(m) ) return 6;
  for ( usize i = 0; i < page; ++i ) m[i] = 0xa5;
  if ( micron::mprotect(m + page, page, micron::prot_none) != 0 ) return 6;
  volatile byte *g = m + page;
  *g = 1;
  return static_cast<int>(*g);
}
