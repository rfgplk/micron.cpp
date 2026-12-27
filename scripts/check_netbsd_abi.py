#!/usr/bin/env python3
# Copyright (c) 2026 David Lucius Severus. Boost Software License 1.0.
"""Compare micron with independent NetBSD headers using Clang, without linking."""

import argparse
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
SYSTEM = """
sys/types sys/param sys/exec_elf sys/sysctl sys/ptrace sys/event sys/eventfd sys/ioctl sys/mman sys/mount
sys/resource sys/socket sys/stat sys/statvfs sys/time sys/timerfd sys/timex sys/times sys/uio sys/un sys/utsname
sys/wait sys/random aio dirent errno fcntl limits poll pthread sched signal spawn termios time unistd ucontext
"""
# Each header's exported constants are matched to macros from the target.
POSIX = """
bsd/sys/fcntl bsd/sys/limits bsd/sys/ioctl bsd/sys/poll bsd/sys/resource bsd/sys/sched bsd/sys/system
bsd/sys/signal bsd/sys/ptrace bsd/sys/stat_structs bsd/sys/statfs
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
        if "POLL" + macro in macros:
            checks[px + "poll_" + name] = "POLL" + macro
    checks["micron::map_huge_2mb"] = "MAP_ALIGNED(21)"
    checks["micron::prot_reserve"] = "PROT_MPROTECT(PROT_READ | PROT_WRITE)"
    checks[px + "cpu_setsize"] = "MAXCPUS"
    checks["micron::at_execpath"] = "AT_SUN_EXECNAME"
    checks["micron::at_hwcap"] = "AT_SUN_HWCAP"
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

    layout("auxv_t", "Aux32Info" if "__i386__" in macros else "Aux64Info", "a_type a_val:a_v", "micron::")
    layout("mount_iovec", "struct iovec", "base:iov_base len:iov_len")
    layout("stat_t", "struct stat", "st_dev st_ino st_nlink st_mode st_uid st_gid st_rdev st_atim st_mtim st_ctim "
           "st_birthtim st_size st_blocks st_blksize st_flags st_gen")
    layout("statfs_t", "struct statvfs", "f_flags:f_flag f_bsize f_bfree f_bavail f_files f_namemax f_owner f_fsid "
           "f_fstypename f_mntfromname f_mntonname")
    layout("__bsd_dirent", "struct dirent", "d_ino:d_fileno d_reclen d_type d_namlen d_name")
    layout("iovec_t<char>", "struct iovec", "iov_base iov_len")
    layout("flock_t", "struct flock", "l_start l_end:l_len l_pid l_type l_whence")
    layout("unix_address", "struct sockaddr_un", "length:sun_len family:sun_family path:sun_path")
    ctx = px + "__lwp_context"
    checks[f"sizeof({ctx})"] = "sizeof(ucontext_t)"
    checks[f"__builtin_offsetof({ctx}, flags)"] = "__builtin_offsetof(ucontext_t, uc_flags)"
    checks[f"__builtin_offsetof({ctx}, regs)"] = "__builtin_offsetof(ucontext_t, uc_mcontext.__gregs)"
    tls = "_mc_tlsbase" if "__amd64__" in macros or "__i386__" in macros else "__gregs[_REG_TPIDR]"
    checks[f"__builtin_offsetof({ctx}, tls)"] = f"__builtin_offsetof(ucontext_t, uc_mcontext.{tls})"
    layout("kevent_t", "struct kevent", "ident filter flags fflags data udata ext")
    layout("pollfd", "struct pollfd", "fd events revents")
    if "__amd64__" in macros:
        checks[f"__builtin_offsetof({px}__fault_context, mc)"] = "__builtin_offsetof(ucontext_t, uc_mcontext)"
        checks[f"__builtin_offsetof({px}__fault_context, sigmask)"] = "__builtin_offsetof(ucontext_t, uc_sigmask)"
        for field in "rdi rsi rdx rcx r8 r9 r10 r11 r12 r13 r14 r15 rbp rbx rax gs fs es ds trapno err rip cs eflags rsp ss".split():
            reg = "RFLAGS" if field == "eflags" else field.upper()
            checks[f"__builtin_offsetof({px}__fault_regs, {field})"] = f"_REG_{reg} * sizeof(__greg_t)"
    checks["micron::__syscall_errno_max"] = "ELAST"
    for status in ("0", "0x13", "0xff", "0x147f", "0x87", "0xffff", "0xff00", "0x123400"):
        for name in "wifexited wifstopped wifsignaled wifcontinued wtermsig wexitstatus wstopsig".split():
            checks[f"micron::{name}({status})"] = f"{name.upper()}({status})"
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
    layout("sched_param", "struct sched_param", "sched_priority")
    layout("termios_t", "struct termios", "c_iflag c_oflag c_cflag c_lflag c_cc c_ispeed c_ospeed")
    for name, fields in {
        "timespec": "tv_sec tv_nsec", "timeval": "tv_sec tv_usec",
        "itimerspec": "it_interval it_value", "itimerval": "it_interval it_value",
        "tms": "tms_utime tms_stime tms_cutime tms_cstime",
        "timex": "modes offset freq maxerror esterror status constant precision tolerance ppsfreq jitter shift stabil jitcnt calcnt errcnt stbcnt",
        "sigevent": "sigev_notify sigev_signo sigev_value",
    }.items():
        layout(name + "_t", "struct " + name, fields, "micron::")
    layout("kinfo_proc", "struct kinfo_proc2", "pid:p_pid ppid:p_ppid pgid:p__pgid sid:p_sid uid:p_uid "
           "ruid:p_ruid svuid:p_svuid rgid:p_rgid svgid:p_svgid groups:p_groups rss:p_vm_rssize "
           "text:p_vm_tsize data:p_vm_dsize stack:p_vm_ssize state:p_stat nice:p_nice "
           "comm:p_comm threads:p_nlwps vm_pages:p_vm_vsize mapped_pages:p_vm_msize")
    layout("vm_entry", "struct kinfo_vmentry", "start:kve_start end:kve_end offset:kve_offset "
           "protection:kve_protection type:kve_type path:kve_path")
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
        base.append("--target=" + arch + "-unknown-netbsd11.1")

    if args.target == "i386":
        base.append("-march=pentium4")

    def compile_text(flags, source):
        try:
            return subprocess.check_output(base + flags + ["-"], cwd=ROOT, input=source, text=True)
        except subprocess.CalledProcessError as error:
            sys.exit(error.returncode)

    system = "".join(f"#include <{h}.h>\n" for h in SYSTEM.split())
    library = "".join(f"#include <micron/{h}.hpp>\n" for h in (POSIX + MICRON + " " + EXTRA).split())
    # choose the integer form of the wait macros for constant evaluation
    system += "#undef _W_INT\n#define _W_INT(i) (i)\n"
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
