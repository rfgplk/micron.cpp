//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../syscall.hpp"
#include "../../types.hpp"

#include "../io/sys.hpp"

// ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
// xattr vocabulary: flags and the security.* names
//
// NOTE: the {,l,f}{get,set,list,remove}xattr syscalls live in bsd/io/sys.hpp

namespace micron
{
namespace posix
{

constexpr static const i32 xattr_create = 0x1;
constexpr static const i32 xattr_replace = 0x2;

inline constexpr const char *xattr_system_prefix = "system.";
inline constexpr const char *xattr_user_prefix = "user.";

inline max_t
flistxattr(i32 fd, char *list, usize size)
{
  return __attr_list(SYS_extattr_list_fd, fd, list, size);
}

inline i32
lremovexattr(const char *path, const char *name)
{
  const int ns = __attr_space(name);
  if ( !ns ) return -error::op_not_supported;
  return micron::syscall(SYS_extattr_delete_link, path, ns, name);
}

};      // namespace posix
};      // namespace micron
