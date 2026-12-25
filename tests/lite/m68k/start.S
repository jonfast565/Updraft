/* A program for QEMU's "virt" machine with a 68000: no system, one stack, and every exception ends it (arithmetic.c). */
        .section .start,"ax"
        .globl  _start
_start:
        move.w  #0x2700,%sr
        lea     __stack_top,%sp
        lea     8,%a0
        move.l  #trap,%d0
1:      move.l  %d0,(%a0)+
        cmpa.l  #0x400,%a0
        bne     1b
        jsr     entry
trap:
        jsr     trapped
1:      bra     1b
