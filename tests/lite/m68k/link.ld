ENTRY(_start)
SECTIONS {
  . = 0x10000;
  .text : { KEEP(*(.start)) *(.text .text.*) *(.rodata .rodata.*) }
  . = ALIGN(4);
  .data : { *(.data .data.*) }
  .bss : { *(.bss .bss.*) *(COMMON) . = ALIGN(4); }
  __stack_top = 0x1000000;
  /DISCARD/ : { *(.comment) *(.debug*) *(.eh_frame*) }
}
