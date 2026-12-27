#!/usr/bin/env python3
# Copyright (c) 2026 David Lucius Severus. Boost Software License 1.0.
"""Compare micron with independent FreeBSD headers using Clang, without linking."""

import argparse
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
SYSTEM = """
sys/types sys/param sys/elf sys/auxv ufs/ufs/quota sys/user sys/capsicum sys/cpuset sys/disk sys/event sys/eventfd
sys/ioctl sys/mman sys/mount sys/ptrace sys/procdesc sys/resource sys/socket
sys/stat sys/thr sys/time sys/vdso sys/timerfd sys/timex sys/times sys/uio sys/un sys/utsname sys/ucontext
sys/wait sys/random sys/inotify aio dirent errno fcntl limits poll pthread sched signal spawn termios time
unistd dev/evdev/input dev/evdev/uinput
"""
# Each header's exported constants are matched to macros from the target.
POSIX = """
bsd/sys/fcntl bsd/sys/limits bsd/sys/ioctl bsd/sys/poll bsd/sys/resource bsd/sys/sched bsd/sys/system
bsd/sys/signal bsd/sys/stat_structs bsd/sys/statfs bsd/sys/ptrace bsd/sys/input bsd/sys/input_ids
bsd/io/io_structs bsd/io/sys io/os/term
"""
MICRON = "bsd/elf/auxv bsd/sys/time bsd/sys/spawn bsd/process/wait memory/mmap_bits bsd/sys/event_codes"
EXTRA = "io/flash bsd/sys/quota bsd/sys/mount chrono/vdso bsd/sys/thr bsd/sysctl bsd/sys/unix_socket bsd/sys/capabilities"


def declarations(macros):
    checks = {}
    px = "micron::posix::"
    for names, prefix in [(POSIX, px), (MICRON, "micron::")]:
        for stem in names.split():
            code = (ROOT / "src" / (stem + ".hpp")).read_text()
            for name in re.findall(r"^\s*(?:inline )?constexpr (?:static )?(?:const )?(?:unsigned |signed )?(?:long )?(?:long )?\w+ (\w+) =", code, re.M):
                key = name.upper()
                if stem == "bsd/sys/signal" and name.startswith("sig_") and name not in ("sig_block", "sig_unblock", "sig_setmask"):
                    key = "SIG" + key[4:]
                if stem == "bsd/sys/statfs" and name.startswith("st_"):
                    key = "MNT_" + key[3:]
                if name.startswith("fadv_"):
                    key = "POSIX_" + key
                if key in macros and not name.startswith("__"):
                    checks[name if name == "ev_version" else prefix + name] = key
    for name in re.findall(r"^#define (E[A-Z0-9_]+) ", (ROOT / "src/errno.hpp").read_text(), re.M):
        if name in macros:
            checks[name] = name
    for name, macro in zip("in pri out error hangup invalid read_normal read_prio write_normal write_prio read_hangup".split(),
                           "IN PRI OUT ERR HUP NVAL RDNORM RDBAND WRNORM WRBAND RDHUP".split()):
        checks[px + "poll_" + name] = "POLL" + macro
    for code, size, native in [(0x20, 8, "EVIOCGBIT(0, 8)"), (0x21, 128, "EVIOCGBIT(EV_KEY, 128)"),
                               (6, 256, "EVIOCGNAME(256)"), (7, 256, "EVIOCGPHYS(256)"), (9, 8, "EVIOCGPROP(8)")]:
        checks[f"{px}io_request({px}__ioc_read, 'E', {code}, {size})"] = native
    for index in (0, 1):
        checks[f"{px}cap_rights_t{{}}.words[{index}]"] = f"CAPRIGHT({index}, 0)"
    checks["micron::map_huge_2mb"] = "MAP_ALIGNED(21)"
    checks["micron::map_populate"] = "MAP_PREFAULT_READ"
    checks["micron::map_fixed_noreplace"] = "MAP_FIXED | MAP_EXCL"
    checks["micron::clock_monotonic_raw"] = "CLOCK_MONOTONIC_PRECISE"
    checks[px + "poll_ignore_eof"] = "POLLINIGNEOF"
    for name in "P_PID P_PGID P_ALL".split():
        checks["micron::" + name] = name
    for kind in "mutex attr rwlock barrier mutexattr cond condattr rwlockattr barrierattr".split():
        checks["__sizeof_pthread_" + kind + "_t"] = "sizeof(pthread_" + kind + "_t)"
    for name in ("id key pid uid gid suseconds rlim mode off blksize blkcnt nlink clock clockid dev time ino daddr "
                 "nfds tcflag cc speed sig_atomic").split():
        t = name + "_t"
        checks[f"sizeof({px}{t})"] = f"sizeof({t})"
        checks[f"(({px}{t})-1 < 0)"] = f"(({t})-1 < 0)"

    def layout(t, native, fields="", prefix=px):
        t = prefix + t
        for op in ("sizeof", "__alignof__"):
            checks[f"{op}({t})"] = f"{op}({native})"
        for field in fields.split():
            left, _, right = field.partition(":")
            right = right or left
            checks[f"__builtin_offsetof({t}, {left})"] = f"__builtin_offsetof({native}, {right})"
            checks[f"sizeof((({t}*)0)->{left})"] = f"sizeof((({native}*)0)->{right})"

    layout("auxv_t", "Elf32_Auxinfo" if "__i386__" in macros else "Elf64_Auxinfo", "a_type a_val:a_un", "micron::")
    layout("mount_iovec", "struct iovec", "base:iov_base len:iov_len")
    layout("dqblk_t", "struct dqblk64", "dqb_bhardlimit dqb_bsoftlimit dqb_curblocks dqb_curinodes dqb_btime")
    for name in "quotaon quotaoff sync getquota setquota setuse getfmt".split():
        checks[f"{px}qcmd({px}q_{name}, 0)"] = "Q_GETQUOTASIZE" if name == "getfmt" else "Q_" + name.upper()
    vdso = "micron::chrono::vdso::__impl::"
    layout("hands", "struct vdso_timehands", "algorithm:th_algo generation:th_gen scale:th_scale "
           "offset_count:th_offset_count mask:th_counter_mask offset:th_offset boot:th_boottime", vdso)
    for field, native in [("version", "ver"), ("enabled", "enabled"), ("current", "current"), ("slots", "th")]:
        checks[f"__builtin_offsetof({vdso}timekeep, {field})"] = f"__builtin_offsetof(struct vdso_timekeep, tk_{native})"
    layout("stat_t", "struct stat", "st_dev st_ino st_nlink st_mode st_uid st_gid st_rdev st_atim st_mtim st_ctim "
           "st_birthtim st_size st_blocks st_blksize st_flags st_gen st_filerev")
    layout("statfs_t", "struct statfs", "f_flags f_bsize f_bfree f_bavail f_files f_namemax f_owner f_fsid "
           "f_fstypename f_mntfromname f_mntonname")
    layout("__bsd_dirent", "struct dirent", "d_ino:d_fileno d_off d_reclen d_type d_namlen d_name")
    layout("iovec_t<char>", "struct iovec", "iov_base iov_len")
    layout("flock_t", "struct flock", "l_start l_end:l_len l_pid l_type l_whence l_sysid")
    layout("unix_address", "struct sockaddr_un", "length:sun_len family:sun_family path:sun_path")
    layout("thr_param", "struct thr_param", "start_func arg stack_base stack_size tls_base tls_size child_tid parent_tid flags rtp")
    layout("kevent_t", "struct kevent", "ident filter flags fflags data udata ext")
    layout("pollfd", "struct pollfd", "fd events revents")
    if "__amd64__" in macros:
        checks[f"__builtin_offsetof({px}__fault_context, mc)"] = "__builtin_offsetof(ucontext_t, uc_mcontext)"
        for field in "onstack rdi rsi rdx rcx r8 r9 rax rbx rbp r10 r11 r12 r13 r14 r15 trapno fs gs addr flags es ds err rip cs eflags rsp ss".split():
            native = "rflags" if field == "eflags" else field
            checks[f"__builtin_offsetof({px}__fault_regs, {field})"] = f"__builtin_offsetof(mcontext_t, mc_{native})"
    checks["micron::__syscall_errno_max"] = "ELAST"
    for status in ("0", "0x13", "0xff", "0x147f", "0x87", "0xff00", "0x123400"):
        for name in "wifexited wifstopped wifsignaled wifcontinued wtermsig wexitstatus wstopsig".split():
            checks[f"micron::{name}({status})"] = f"{name.upper()}({status})"
    layout("shm_largepage_conf", "struct shm_largepage_conf", "psind alloc_policy pad")
    layout("aiocb", "struct aiocb", "fd:aio_fildes offset:aio_offset buf:aio_buf count:aio_nbytes opcode:aio_lio_opcode "
           "priority:aio_reqprio event:aio_sigevent", "micron::io::flash::engine::")
    layout("timer_t", "timer_t")
    layout("siginfo_t", "siginfo_t", "si_signo si_errno si_code si_pid si_uid si_status si_addr si_value")
    layout("sigaction_t", "struct sigaction", "sa_mask sa_flags")
    layout("sigset_t", "sigset_t")
    layout("stack_t", "stack_t", "ss_sp ss_size ss_flags")
    layout("rlimit_t", "struct rlimit", "rlim_cur rlim_max")
    layout("rusage_t", "struct rusage", "ru_utime ru_stime ru_maxrss ru_nivcsw")
    layout("utsname_t", "struct utsname", "sysname nodename release version machine")
    layout("cpu_set_t", "cpuset_t")
    layout("cap_rights_t", "cap_rights_t")
    layout("sched_param", "struct sched_param", "sched_priority")
    layout("termios_t", "struct termios", "c_iflag c_oflag c_cflag c_lflag c_cc c_ispeed c_ospeed")
    layout("input_event", "struct input_event", "time type code value", "")
    for name in "input_id input_absinfo input_keymap_entry uinput_setup uinput_abs_setup".split():
        layout(name + "_t", "struct " + name)
    for name, fields in {
        "timespec": "tv_sec tv_nsec", "timeval": "tv_sec tv_usec",
        "itimerspec": "it_interval it_value", "itimerval": "it_interval it_value",
        "tms": "tms_utime tms_stime tms_cutime tms_cstime",
        "timex": "modes offset freq maxerror esterror status constant precision tolerance ppsfreq jitter shift stabil jitcnt calcnt errcnt stbcnt",
        "sigevent": "sigev_notify sigev_signo sigev_value",
    }.items():
        layout(name + "_t", "struct " + name, fields, "micron::")
    layout("kinfo_proc", "struct kinfo_proc", "size:ki_structsize pid:ki_pid ppid:ki_ppid pgid:ki_pgid sid:ki_sid uid:ki_uid "
           "ruid:ki_ruid svuid:ki_svuid rgid:ki_rgid svgid:ki_svgid groups:ki_groups vm_size:ki_size rss:ki_rssize "
           "text:ki_tsize data:ki_dsize stack:ki_ssize runtime:ki_runtime start:ki_start state:ki_stat nice:ki_nice "
           "tdname:ki_tdname comm:ki_comm moretdname:ki_moretdname threads:ki_numthreads tid:ki_tid usage:ki_rusage children:ki_rusage_ch")
    for field in "start end offset protection type".split():
        checks[f"__builtin_offsetof({px}vm_entry, {field})"] = f"__builtin_offsetof(struct kinfo_vmentry, kve_{field})"
    checks[f"sizeof({px}vm_entry)"] = "__builtin_offsetof(struct kinfo_vmentry, kve_path)"
    return checks


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sysroot", default="/")
    parser.add_argument("--target", choices=("amd64", "aarch64", "i386"))
    parser.add_argument("--clang", default="clang")
    args = parser.parse_args()
    base = [args.clang, "--no-default-config", "--sysroot=" + args.sysroot, "-Wno-everything", "-ferror-limit=20"]
    if args.target:
        arch = "x86_64" if args.target == "amd64" else args.target
        param = Path(args.sysroot) / "usr/include/sys/param.h"
        match = re.search(r"^#define\s+__FreeBSD_version\s+(\d+)", param.read_text(), re.M)
        if not match:
            parser.error(f"missing FreeBSD version in {param}")
        major, minor = divmod(int(match[1]), 100000)
        base.append(f"--target={arch}-unknown-freebsd{major}.{minor // 1000}")

    if args.target == "i386":
        base.append("-march=pentium4")

    def compile_text(flags, source):
        try:
            return subprocess.check_output(base + flags + ["-"], cwd=ROOT, input=source, text=True)
        except subprocess.CalledProcessError as error:
            sys.exit(error.returncode)

    system = "".join(f"#include <{h}.h>\n" for h in SYSTEM.split())
    library = "".join(f"#include <micron/{h}.hpp>\n" for h in (POSIX + MICRON + " " + EXTRA).split())
    macros = set(re.findall(r"^#define (\w+)\s", compile_text(["-x", "c", "-E", "-dM"], system), re.M))
    checks = declarations(macros)

    def values(headers, expressions, flags):
        # Read target constants from LLVM IR. No target execution or host type conversions.
        items = ",\n".join(f"(long long)({expr})" for expr in expressions)
        source = headers + "long long micron_abi[] = {\n" + items + "\n};\n"
        ir = compile_text(flags + ["-S", "-emit-llvm", "-o", "-"], source)
        line = next(line for line in ir.splitlines() if line.startswith("@micron_abi ="))
        data = re.findall(r"i64 (-?\d+)", line)
        if len(data) != len(checks):
            sys.exit("Unexpected Clang output for ABI table")
        return data

    expected = values(system, checks.values(), ["-x", "c"])
    actual = values(library, checks, ["-x", "c++", "-std=c++23", "-fno-access-control", "-nostdinc", "-I.", "-D__micron_freestanding=1", "-DMICRON_ABC_MT"])
    errors = 0
    for (name, native), x, y in zip(checks.items(), actual, expected):
        if x != y:
            print(f"{name} = {x}, expected {native} = {y}")
            errors += 1
    print(f"{len(checks)} ABI checks, {errors} differences")
    return int(errors != 0)


if __name__ == "__main__":
    sys.exit(main())
