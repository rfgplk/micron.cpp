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
	pop	%eax
	mov	%esp, %esi
	lea	4(%esi,%eax,4), %edx
	mov	%edx, %ecx
1:
	cmpl	$0, (%ecx)
	lea	4(%ecx), %ecx
	jne	1b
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
