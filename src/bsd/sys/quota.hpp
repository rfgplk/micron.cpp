//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../syscall.hpp"
#include "../../types.hpp"

namespace micron
{
namespace posix
{

// disk-quota control
constexpr int quota_subcmdshift = 8;
constexpr int quota_subcmdmask = 0x00ff;

constexpr int
qcmd(int subcmd, int type)
{
  return (subcmd << quota_subcmdshift) | (type & quota_subcmdmask);
}

// quota types
constexpr int usrquota = 0;
constexpr int grpquota = 1;
constexpr int maxquotas = 2;
constexpr int q_quotaon = 1, q_quotaoff = 2, q_sync = 6;
constexpr int q_getquota = 7, q_setquota = 8, q_setuse = 9, q_getfmt = 10;

struct dqblk_t {
  u64 dqb_bhardlimit, dqb_bsoftlimit, dqb_curblocks;
  u64 dqb_ihardlimit, dqb_isoftlimit, dqb_curinodes;
  i64 dqb_btime, dqb_itime;
};

inline auto
quotactl(int cmd, const char *special, int id, void *addr) -> i32
{
  return static_cast<i32>(micron::syscall(SYS_quotactl, special, cmd, id, addr));
}

};      // namespace posix
};      // namespace micron
