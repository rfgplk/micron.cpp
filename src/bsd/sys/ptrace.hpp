//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../syscall.hpp"
#include "../../types.hpp"

#include "signal.hpp"
#include "types.hpp"

namespace micron
{
namespace posix
{

inline constexpr i32 pt_trace_me = 0;
inline constexpr i32 pt_read_i = 1;
inline constexpr i32 pt_read_d = 2;
inline constexpr i32 pt_write_i = 4;
inline constexpr i32 pt_write_d = 5;
inline constexpr i32 pt_continue = 7;
inline constexpr i32 pt_kill = 8;
inline constexpr i32 pt_attach = 9;
inline constexpr i32 pt_detach = 10;
inline constexpr i32 pt_io = 11;
inline constexpr i32 pt_lwpinfo = 13;
inline constexpr i32 pt_getnumlwps = -1;
inline constexpr i32 pt_getlwplist = -1;
inline constexpr i32 pt_suspend = 22;
inline constexpr i32 pt_resume = 21;
inline constexpr i32 pt_to_sce = -1;
inline constexpr i32 pt_to_scx = -1;
inline constexpr i32 pt_syscall = 14;
inline constexpr i32 pt_follow_fork = -1;
inline constexpr i32 pt_lwp_events = -1;
inline constexpr i32 pt_get_event_mask = 17;
inline constexpr i32 pt_set_event_mask = 16;
inline constexpr i32 pt_get_sc_args = -1;
inline constexpr i32 pt_get_sc_ret = -1;
inline constexpr i32 pt_coredump = 12;
inline constexpr i32 pt_vm_timestamp = -1;
inline constexpr i32 pt_vm_entry = -1;
inline constexpr i32 pt_getregset = -1;
inline constexpr i32 pt_setregset = -1;
inline constexpr i32 pt_sc_remote = -1;
inline constexpr i32 pt_set_sc_ret = -1;
inline constexpr i32 pt_get_children = -1;
inline constexpr i32 pt_get_abi_name = -1;
inline constexpr i32 pt_firstmach = 32;
inline constexpr i32 pt_lastmach = -1;

#if defined(__micron_arch_x86_any)
inline constexpr i32 pt_step = 32;
inline constexpr i32 pt_clearstep = sizeof(long) == 4 ? 42 : 40;
inline constexpr i32 pt_setstep = sizeof(long) == 4 ? 41 : 39;
inline constexpr i32 pt_getregs = 33;
inline constexpr i32 pt_setregs = 34;
inline constexpr i32 pt_getfpregs = 35;
inline constexpr i32 pt_setfpregs = 36;
inline constexpr i32 pt_getdbregs = sizeof(long) == 4 ? 39 : 37;
inline constexpr i32 pt_setdbregs = sizeof(long) == 4 ? 40 : 38;
#else
inline constexpr i32 pt_step = 36;
inline constexpr i32 pt_clearstep = 38;
inline constexpr i32 pt_setstep = 37;
inline constexpr i32 pt_getregs = 32;
inline constexpr i32 pt_setregs = 33;
inline constexpr i32 pt_getfpregs = 34;
inline constexpr i32 pt_setfpregs = 35;
inline constexpr i32 pt_getdbregs = -1;
inline constexpr i32 pt_setdbregs = -1;
#endif

inline long
ptrace(i32 req, pid_t pid, void *addr, int data)
{
  if ( req < 0 ) return -error::op_not_supported;
  return micron::syscall(SYS_ptrace, req, pid, addr, data);
}
}      // namespace posix
}      // namespace micron
