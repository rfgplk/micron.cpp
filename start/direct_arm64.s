//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

	.text
	.global	_start
	.type	_start, %function

_start:
	mov	x29, #0                    // outermost frame marker (fp)
	mov	x30, #0                    // and lr
	// the kernel passes ps strings in x2
	ldr	w0, [x2, #8]
	ldr	x1, [x2]
	ldr	w3, [x2, #24]
	ldr	x2, [x2, #16]
	add	x3, x2, x3, lsl #3
	add	x3, x3, #8

	mov	x4, sp                     // AArch64 ABI requires 16-byte aligned sp
	and	x4, x4, #-16
	mov	sp, x4

	bl	__micron_directc            // (x0=argc, x1=argv, x2=envp, x3=auxv) -> w0

	svc	#1
	brk	#0                         // unreachable

	.size	_start, . - _start

	.section .note.GNU-stack,"",%progbits

	.section .note.netbsd.ident,"a",%note
	.p2align 2
	.long 7, 4, 1
	.asciz "NetBSD"
	.p2align 2
	.long 1101000000
