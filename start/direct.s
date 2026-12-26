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
	mov	%rdi, %rsi
	mov	(%rsi), %rdi               # argc
	lea	8(%rsi), %rsi              # argv = %rsp + 8
	lea	8(%rsi,%rdi,8), %rdx      # envp = %rsp + 16 + 8*argc

	mov	%rdx, %rcx                 # walk envp searching for the NULL
.Lscan_envp:
	cmpq	$0, (%rcx)
	je	.Lfound_auxv
	add	$8, %rcx
	jmp	.Lscan_envp
.Lfound_auxv:
	add	$8, %rcx                   # auxv = past the envp NULL terminator
	                                   # (4th arg in System V is already %rcx)

	and	$-16, %rsp                 # 16-byte align stack before the call
	call	__micron_directc

	mov	%eax, %edi                 # exit(retval)
	mov	$1, %eax                  # SYS_exit
	syscall
	ud2                                # unreachable

	.size	_start, . - _start

	.section .note.GNU-stack,"",@progbits

	.section .note.tag,"a",%note
	.p2align 2
	.long 8, 4, 1
	.asciz "FreeBSD"
	.long 1502000
