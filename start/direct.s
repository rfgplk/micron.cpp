#  Copyright (c) 2026- David Lucius Severus
#
#  Distributed under the Boost Software License, Version 1.0.
#  See accompanying file LICENSE_1_0.txt or copy at
#  http://www.boost.org/LICENSE_1_0.txt

	.text
	.global	_start
	.type	_start, @function

_start:
	xor	%rbp, %rbp                 # mark outermost frame for unwinders
	# the kernel passes ps strings in rbx
	mov	8(%rbx), %edi
	mov	(%rbx), %rsi
	mov	16(%rbx), %rdx
	mov	24(%rbx), %ecx
	lea	8(%rdx,%rcx,8), %rcx

	and	$-16, %rsp                 # 16-byte align stack before the call
	call	__micron_directc

	mov	%eax, %edi                 # exit(retval)
	mov	$1, %eax                  # SYS_exit
	syscall
	ud2                                # unreachable

	.size	_start, . - _start

	.section .note.GNU-stack,"",@progbits

	.section .note.netbsd.ident,"a",%note
	.p2align 2
	.long 7, 4, 1
	.asciz "NetBSD"
	.p2align 2
	.long 1101000000
