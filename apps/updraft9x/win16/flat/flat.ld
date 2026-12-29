OUTPUT_FORMAT(pei-i386)
SECTIONS
{
  .text 0x40000 : { *(.text.first) *(.text*) *(.rdata*) *(.eh_frame*) *(.data*) *(.bss*) *(COMMON) . = ALIGN(16); LONG(0) }
  /DISCARD/ : { *(.comment) *(.drectve) *(.debug*) *(.idata*) }
}
