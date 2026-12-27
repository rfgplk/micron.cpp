#  Copyright (c) 2026- David Lucius Severus
#
#  Distributed under the Boost Software License, Version 1.0.
#  See accompanying file LICENSE_1_0.txt or copy at
#  http://www.boost.org/LICENSE_1_0.txt

	.text
	.global	_continue
	.type	_continue, @function

_continue:
	jmp	__micron_continuec

	.size	_continue, . - _continue

	.section .note.GNU-stack,"",@progbits
