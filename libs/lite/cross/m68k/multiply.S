/* long long __muldi3(long long a, long long b), in place of the compiler's own: the 68000 multiplies 16 bits by 16, and all of
   Ed25519 and X25519 is numbers of 32 bits times others, of which this makes one step instead of three. */
        .text
        .globl  __muldi3
        .type   __muldi3, @function
__muldi3:
        movem.l %d2-%d5,-(%sp)          /* a: 20(%sp) and 24(%sp), b: 28(%sp) and 32(%sp) */
        move.l  24(%sp),%d0
        move.l  32(%sp),%d2
        move.l  %d0,%d3
        swap    %d3
        move.l  %d2,%d4
        swap    %d4
        move.w  %d0,%d1
        mulu.w  %d2,%d1                 /* low * low */
        mulu.w  %d4,%d0                 /* the two in the middle */
        mulu.w  %d3,%d2
        mulu.w  %d3,%d4                 /* high * high */
        swap    %d1
        moveq   #0,%d3
        move.w  %d1,%d3
        add.l   %d3,%d0
        add.l   %d2,%d0
        jbcc    1f
        add.l   #0x10000,%d4
1:      move.w  %d0,%d1
        swap    %d1                     /* the lower half of the answer */
        clr.w   %d0
        swap    %d0
        add.l   %d0,%d4
/* The upper halves: nearly always 0 or -1, which is only a sign. */
        move.l  20(%sp),%d0
        jbeq    3f
        addq.l  #1,%d0
        jbne    2f
        sub.l   32(%sp),%d4
        jbra    3f
2:      move.l  32(%sp),%d2
        move.l  20(%sp),%d3
        bsr.s   lower
3:      move.l  28(%sp),%d0
        jbeq    5f
        addq.l  #1,%d0
        jbne    4f
        sub.l   24(%sp),%d4
        jbra    5f
4:      move.l  24(%sp),%d2
        move.l  28(%sp),%d3
        bsr.s   lower
5:      move.l  %d4,%d0
        movem.l (%sp)+,%d2-%d5
        rts

/* %d4 += the lower half of %d2 * %d3 */
lower:
        move.l  %d2,%d0
        mulu.w  %d3,%d0
        add.l   %d0,%d4
        move.l  %d2,%d0
        swap    %d0
        mulu.w  %d3,%d0
        swap    %d3
        mulu.w  %d3,%d2
        add.w   %d2,%d0
        swap    %d0
        clr.w   %d0
        add.l   %d0,%d4
        rts
