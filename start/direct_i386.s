#  Copyright (c) 2026- David Lucius Severus
#
#  Distributed under the Boost Software License, Version 1.0.
#  See accompanying file LICENSE_1_0.txt or copy at
#  http://www.boost.org/LICENSE_1_0.txt

	.text
	.global	_start
	.type	_start, @function

_start:
	xor	%ebp, %ebp
	# ebx points to the argument and environment vectors and their counts
	mov	4(%ebx), %eax
	mov	(%ebx), %esi
	mov	8(%ebx), %edx
	mov	12(%ebx), %ecx
	lea	4(%edx,%ecx,4), %ecx
	and	$-16, %esp
	push	%ecx
	push	%edx
	push	%esi
	push	%eax
	call	__micron_directc
	push	%eax
	push	$0
	mov	$1, %eax
	int	$0x80
	ud2

	.size	_start, . - _start

	.section .note.GNU-stack,"",@progbits

	.section .note.netbsd.ident,"a",%note
	.p2align 2
	.long 7, 4, 1
	.asciz "NetBSD"
	.p2align 2
	.long 1101000000
