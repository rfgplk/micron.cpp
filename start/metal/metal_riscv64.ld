/*  Copyright (c) 2026 David Lucius Severus
 *
 *  Distributed under the Boost Software License, Version 1.0.
 *  See accompanying file LICENSE_1_0.txt or copy at
 *  http://www.boost.org/LICENSE_1_0.txt
 */

ENTRY(_start)

PHDRS
{
  text PT_LOAD FLAGS(5);
  data PT_LOAD FLAGS(6);
}

SECTIONS
{
  . = 0x80000000;

  .text : ALIGN(4K)
  {
    KEEP(*(.text.reset))
    *(.text .text.*)
  } :text

  .rodata : ALIGN(4K) { *(.rodata .rodata.* .srodata .srodata.*) }

  .note.gnu.build-id : { *(.note.gnu.build-id) }

  .preinit_array : ALIGN(4K)
  {
    PROVIDE_HIDDEN(__preinit_array_start = .);
    KEEP(*(.preinit_array))
    PROVIDE_HIDDEN(__preinit_array_end = .);
  } :data

  .init_array : ALIGN(8)
  {
    PROVIDE_HIDDEN(__init_array_start = .);
    KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*) SORT_BY_INIT_PRIORITY(.ctors.*)))
    KEEP(*(.init_array .ctors))
    PROVIDE_HIDDEN(__init_array_end = .);
  }

  .fini_array : ALIGN(8)
  {
    PROVIDE_HIDDEN(__fini_array_start = .);
    KEEP(*(SORT_BY_INIT_PRIORITY(.fini_array.*) SORT_BY_INIT_PRIORITY(.dtors.*)))
    KEEP(*(.fini_array .dtors))
    PROVIDE_HIDDEN(__fini_array_end = .);
  }

  __data_load = LOADADDR(.data);
  .data : ALIGN(4K)
  {
    __data_start = .;
    *(.data .data.*)
    PROVIDE(__global_pointer$ = . + 0x800);
    *(.sdata .sdata.*)
    __data_end = .;
  }

  .bss (NOLOAD) : ALIGN(4K)
  {
    __bss_start = .;
    *(.sbss .sbss.* .bss .bss.*)
    *(COMMON)
    __bss_end = .;
  }

  . = ALIGN(4K);
  __stack_bottom = .;
  . = . + 64K;
  __stack_top = .;

  . = ALIGN(4K);
  __heap_start = .;
  ASSERT(__heap_start < 0x80400000, "image exceeds board RAM budget")
  . = 0x80400000;
  __heap_end = .;

  /DISCARD/ :
  {
    *(.eh_frame)
    *(.eh_frame_hdr)
    *(.comment)
    *(.note.GNU-stack)
  }
}
