/* Products and squares of numbers of 256 bits, modulo 2^256 - 38 (field.c). A number is 16 pieces of 16 bits, the highest first in the memory;
   piece i is worth 2^16i. The answer is made column by column: column k is the sum of all products of a piece i with a piece k - i. */
        .text

/* %d2:%d1 += the next piece of one times the next of the other. %d7 is 0. */
        .macro  step
        move.w  -(%a0),%d0
        mulu.w  (%a1)+,%d0
        add.l   %d0,%d1
        addx.l  %d7,%d2
        .endm

/* %a2 and %a3: the two numbers. `first` is the first piece of the one at %a2, `many` how many there are, `k` the column. */
        .macro  sum
        .set    down,32-2*first
        .set    up,30-2*(k-first)
        lea     down(%a2),%a0
        lea     up(%a3),%a1
        .rept   many
        step
        .endr
        .endm

/* to = a * b */
        .globl  updraft_product16
updraft_product16:
        movem.l %d2-%d7/%a2-%a5,-(%sp)  /* 40 bytes: to is 44(%sp), a 48, b 52 */
        move.l  48(%sp),%a2
        move.l  52(%sp),%a3
        lea     -64(%sp),%sp            /* the 32 pieces of the whole product */
        lea     64(%sp),%a4
        moveq   #0,%d7
        moveq   #0,%d1
        moveq   #0,%d2
        .macro  column
        .if     k < 16
        .set    first,0
        .set    many,k+1
        .else
        .set    first,k-15
        .set    many,31-k
        .endif
        sum
        move.w  %d1,-(%a4)
        move.w  %d2,%d1                 /* what goes to the next column */
        swap    %d1
        moveq   #0,%d2
        .endm
        .set    k,0
        .rept   31
        column
        .set    k,k+1
        .endr
        move.w  %d1,-(%a4)
        jbra    fold

/* to = a * a: products of two different pieces are there twice */
        .globl  updraft_square16
updraft_square16:
        movem.l %d2-%d7/%a2-%a5,-(%sp)
        move.l  48(%sp),%a2
        move.l  %a2,%a3
        lea     -64(%sp),%sp
        lea     64(%sp),%a4
        moveq   #0,%d7
        moveq   #0,%d5                  /* what came from the column before */
        .macro  half
        moveq   #0,%d1
        moveq   #0,%d2
        .if     k < 16
        .set    first,0
        .set    many,(k+1)/2
        .else
        .set    first,k-15
        .set    many,(31-k)/2
        .endif
        .if     many > 0
        sum
        .endif
        add.l   %d1,%d1
        addx.l  %d2,%d2
        .if     (k & 1) == 0
        .set    middle,30-k
        move.w  middle(%a2),%d0
        mulu.w  %d0,%d0
        add.l   %d0,%d1
        addx.l  %d7,%d2
        .endif
        add.l   %d5,%d1
        addx.l  %d7,%d2
        move.w  %d1,-(%a4)
        move.w  %d2,%d1
        swap    %d1
        move.l  %d1,%d5
        .endm
        .set    k,0
        .rept   31
        half
        .set    k,k+1
        .endr
        move.w  %d5,-(%a4)

/* 2^256 is 38: the upper half counts 38 times in the lower. %a4 is the product, highest piece first. */
fold:
        move.l  108(%sp),%a5            /* 44 + 64 */
        lea     32(%a4),%a0             /* behind the upper half */
        lea     64(%a4),%a1             /* and behind the lower */
        lea     32(%a5),%a5
        moveq   #38,%d3
        moveq   #0,%d1
        moveq   #0,%d2
        .rept   16
        move.w  -(%a0),%d0
        mulu.w  %d3,%d0
        move.w  -(%a1),%d2
        add.l   %d2,%d0
        add.l   %d1,%d0
        move.w  %d0,-(%a5)
        clr.w   %d0
        swap    %d0
        move.l  %d0,%d1
        .endr
        mulu.w  %d3,%d1                 /* at most 38 times 38 */
again:
        lea     28(%a5),%a0
        add.l   %d1,(%a0)
        jbcc    done
        moveq   #6,%d0
1:      addq.l  #1,-(%a0)
        dbcc    %d0,1b
        jbcc    done
        moveq   #38,%d1                 /* it was all ones: now it is nearly nothing */
        jbra    again
done:
        lea     64(%sp),%sp
        movem.l (%sp)+,%d2-%d7/%a2-%a5
        rts
