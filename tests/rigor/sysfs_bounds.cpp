//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/linux/sys/sysfs.hpp"

namespace sf = micron::posix::sysfs;
namespace cpu_cache = sf::cpu::cache;
namespace parse = sf::__impl;

int
main()
{
  char byte = 'x';
  if ( parse::__read_node("README.md", &byte, 0) || byte != 'x' ) return 6;
  if ( parse::__read_node("README.md", nullptr, 1) ) return 6;
  if ( parse::__parse_u64("18446744073709551615") != ~u64(0) || parse::__parse_u64("18446744073709551617") ) return 6;
  if ( parse::__parse_i64(" -9223372036854775808") != -9223372036854775807LL - 1 ) return 6;
  if ( parse::__parse_i64("9223372036854775807") != 9223372036854775807LL ) return 6;
  if ( parse::__parse_i64("-9223372036854775809") || parse::__parse_i64("9223372036854775808") ) return 6;
  if ( parse::__parse_size(" 16K") != 16384 || parse::__parse_size("2G") != (u64(2) << 30) || parse::__parse_size("17179869185G") )
    return 6;
  if ( parse::__parse_range_count("0-4, 6,8-9\n") != 8 || parse::__parse_range_count("1,2-") || parse::__parse_range_count("1,7-5") )
    return 6;
  if ( parse::__parse_range_count("0-4294967295,1") || parse::__parse_range_count("4294967296") ) return 6;
  if ( cpu_cache::read_all(0, nullptr) ) return 6;

  struct {
    cpu_cache::info_t slot[1];
    u64 guard = 0xaafecafe;
  } one{};

  if ( cpu_cache::read_all(0, one.slot) > 1 || one.guard != 0xaafecafe ) return 6;
  return 1;
}
