#  Copyright (c) 2026 David Lucius Severus
#
#  Distributed under the Boost Software License, Version 1.0.
#  See accompanying file LICENSE_1_0.txt or copy at
#  http://www.boost.org/LICENSE_1_0.txt

	.section .text.reset,"ax",@progbits
	.global _start
	.type _start, @function
_start:
	csrci mstatus, 8
	csrw mie, zero
	csrr t0, mhartid
	bnez t0, .Lpark
	.option push
	.option norelax
	lla gp, __global_pointer$
	.option pop
	lla sp, __stack_top
	lla t0, .Ltrap
	csrw mtvec, t0
	li s0, 0

	lla t0, __data_load
	lla t1, __data_start
	lla t2, __data_end
	beq t0, t1, .Lbss
.Lcopy:
	bgeu t1, t2, .Lbss
	lbu t3, 0(t0)
	sb t3, 0(t1)
	addi t0, t0, 1
	addi t1, t1, 1
	j .Lcopy
.Lbss:
	lla t0, __bss_start
	lla t1, __bss_end
.Lzero:
	bgeu t0, t1, .Lrun
	sb zero, 0(t0)
	addi t0, t0, 1
	j .Lzero
.Lrun:
	call __micron_metalc
.Lpark:
	wfi
	j .Lpark

	.p2align 2
.Ltrap:
	lla sp, __stack_top
	lla a0, .Lcause
	csrr a1, mcause
	lla a2, .Lpc
	csrr a3, mepc
	lla a4, .Lval
	csrr a5, mtval
	call __mc_metal_fault_report
	li a0, 132
	call mc_mport_halt
	j .Lpark
	.size _start, . - _start

	.section .rodata
.Lcause: .asciz "mcause"
.Lpc: .asciz "mepc"
.Lval: .asciz "mtval"
	.section .note.GNU-stack,"",@progbits
