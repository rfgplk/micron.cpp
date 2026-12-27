#  Copyright (c) 2026- David Lucius Severus
#
#  Distributed under the Boost Software License, Version 1.0.
#  See accompanying file LICENSE_1_0.txt or copy at
#  http://www.boost.org/LICENSE_1_0.txt

	.text
	.global _start
	.type _start, @function
_start:
	.option push
	.option norelax
	lla gp, __global_pointer$
	.option pop
	li s0, 0

	addi a1, sp, 8
	ld a0, 0(sp)
	slli t0, a0, 3
	add a2, a1, t0
	addi a2, a2, 8
	mv a3, a2
1:
	ld t0, 0(a3)
	addi a3, a3, 8
	bnez t0, 1b

	andi sp, sp, -16
	call __micron_directc
	li a7, 93
	ecall
	ebreak
	.size _start, . - _start
	.section .note.GNU-stack,"",@progbits
