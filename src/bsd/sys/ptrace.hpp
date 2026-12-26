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
inline constexpr i32 pt_step = 9;
inline constexpr i32 pt_attach = 10;
inline constexpr i32 pt_detach = 11;
inline constexpr i32 pt_io = 12;
inline constexpr i32 pt_lwpinfo = 13;
inline constexpr i32 pt_getnumlwps = 14;
inline constexpr i32 pt_getlwplist = 15;
inline constexpr i32 pt_clearstep = 16;
inline constexpr i32 pt_setstep = 17;
inline constexpr i32 pt_suspend = 18;
inline constexpr i32 pt_resume = 19;
inline constexpr i32 pt_to_sce = 20;
inline constexpr i32 pt_to_scx = 21;
inline constexpr i32 pt_syscall = 22;
inline constexpr i32 pt_follow_fork = 23;
inline constexpr i32 pt_lwp_events = 24;
inline constexpr i32 pt_get_event_mask = 25;
inline constexpr i32 pt_set_event_mask = 26;
inline constexpr i32 pt_get_sc_args = 27;
inline constexpr i32 pt_get_sc_ret = 28;
inline constexpr i32 pt_coredump = 29;
inline constexpr i32 pt_getregs = 33;
inline constexpr i32 pt_setregs = 34;
inline constexpr i32 pt_getfpregs = 35;
inline constexpr i32 pt_setfpregs = 36;
inline constexpr i32 pt_getdbregs = 37;
inline constexpr i32 pt_setdbregs = 38;
inline constexpr i32 pt_vm_timestamp = 40;
inline constexpr i32 pt_vm_entry = 41;
inline constexpr i32 pt_getregset = 42;
inline constexpr i32 pt_setregset = 43;
inline constexpr i32 pt_sc_remote = 44;
inline constexpr i32 pt_set_sc_ret = 45;
inline constexpr i32 pt_get_children = 46;
inline constexpr i32 pt_get_abi_name = 47;
inline constexpr i32 pt_firstmach = 64;
inline constexpr i32 pt_lastmach = 127;

inline long
ptrace(i32 req, pid_t pid, void *addr, int data)
{
  return micron::syscall(SYS_ptrace, req, pid, addr, data);
}
}      // namespace posix
}      // namespace micron
