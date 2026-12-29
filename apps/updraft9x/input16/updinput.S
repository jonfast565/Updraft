/* updinput.exe, for Windows 3.1 only. There is no mouse_event and no keybd_event there, but the 16-bit USER.EXE has the two entries that the mouse's
   and the keyboard's drivers call, with their arguments in registers. This program calls them for updraft3.exe (src/InputHelper), which tells it what
   to do with window messages (input16.h). It does so only while the window it works for is there, and lets go of everything it holds when that is gone.

   tools/win9x/make_ne.py makes the program of this file: .text and .data are its two segments, .fixups says which call goes where. Nothing
   here may need a relocation, so data is named by its place. */
#include "input16.h"

        .code16
        .arch i286

/* A far call of a function by its number in one of Windows' modules. */
        .macro import module:req ordinal:req
        .byte 0x9a
.Lsite\@:
        .word 0xffff, 0
        .section .fixups, "dr"
        .word .Lsite\@ - code, \ordinal
.Lname\@:
        .ascii "\module"
        .space 8 - (. - .Lname\@)
        .text
        .endm

/* The data segment. Windows keeps the first 16 bytes for itself. */
        .equ NAME, 16
        .equ OWNER, 32          /* the window it works for */
        .equ INSTANCE, 34
        .equ BUTTONS, 36        /* the flags that let go of what is down */
        .equ WINDOW, 38
        .equ MESSAGE, 40        /* MSG */
        .equ CLASS, 58          /* WNDCLASS */
        .equ HELD, 84           /* per virtual key: 0, or 1 << 15, extended << 8 and the scan code */
        .equ DATA_END, HELD + 512

        .data
        .word 0, 0, 5, 0, 0, 0, 0, 0
        .asciz INPUT16_CLASS
        .org DATA_END

        .equ WM_DESTROY, 0x0002
        .equ WM_TIMER, 0x0113
        .equ EVERY, 3000        /* milliseconds */

        .text
code:
start:
        import KERNEL 91                /* InitTask: DI is this instance, SI one that runs already */
        testw %ax, %ax
        jz quit
        movw %di, INSTANCE
        pushw %si
        pushw $0
        import KERNEL 30                /* WaitEvent */
        pushw INSTANCE
        import USER 5                   /* InitApp */
        popw %si
        testw %ax, %ax
        jz quit
        testw %si, %si
        jnz quit

        movw $(window - code), CLASS + 2
        movw %cs, CLASS + 4
        movw INSTANCE, %ax
        movw %ax, CLASS + 10
        movw $NAME, CLASS + 22
        movw %ds, CLASS + 24
        pushw %ds
        pushw $CLASS
        import USER 57                  /* RegisterClass */
        testw %ax, %ax
        jz quit

        pushw %ds
        pushw $NAME
        pushw %ds
        pushw $NAME
        pushw $0x8000                   /* WS_POPUP, never shown */
        pushw $0
        pushw $0
        pushw $0
        pushw $0
        pushw $0
        pushw $0
        pushw $0
        pushw INSTANCE
        pushw $0
        pushw $0
        import USER 41                  /* CreateWindow */
        testw %ax, %ax
        jz quit
        movw %ax, WINDOW

        pushw %ax
        pushw $1
        pushw $EVERY
        pushw $0
        pushw $0
        import USER 10                  /* SetTimer: Windows 3.1 has only 32 */
        testw %ax, %ax
        jz quit

next:
        pushw %ds
        pushw $MESSAGE
        pushw $0
        pushw $0
        pushw $0
        import USER 108                 /* GetMessage */
        testw %ax, %ax
        jz quit
        pushw %ds
        pushw $MESSAGE
        import USER 114                 /* DispatchMessage */
        jmp next
quit:
        movw $0x4c00, %ax
        int $0x21

/* The window's procedure: 6(%bp) and 8(%bp) are lParam, 10 is wParam, 12 the message, 14 the window. It runs on this program's own stack,
   which is in its data segment, whoever sends the message. */
window:
        pushw %bp
        movw %sp, %bp
        pushw %ds
        pushw %si
        pushw %di
        pushw %ss
        popw %ds
        movw 12(%bp), %ax
        cmpw $INPUT16_SERVE, %ax
        je serve
        cmpw $INPUT16_MOUSE, %ax
        je mouse
        cmpw $INPUT16_KEY, %ax
        je key
        cmpw $WM_TIMER, %ax
        je timer
        cmpw $WM_DESTROY, %ax
        je destroyed
        pushw 14(%bp)
        pushw 12(%bp)
        pushw 10(%bp)
        pushw 8(%bp)
        pushw 6(%bp)
        import USER 107                 /* DefWindowProc */
        jmp return

serve:
        cmpw $INPUT16_VERSION, 10(%bp)
        jne refused
        pushw 6(%bp)
        import USER 47                  /* IsWindow */
        testw %ax, %ax
        jz refused
        movw 6(%bp), %ax
        cmpw OWNER, %ax
        je serves
        call release                    /* the one before went without a word */
        movw 6(%bp), %ax
        movw %ax, OWNER
serves:
        movw $(INPUT16_THERE & 0xffff), %ax
        movw $(INPUT16_THERE >> 16), %dx
        jmp return

mouse:
        call owned
        jz refused
        movw 10(%bp), %ax
        movw 6(%bp), %bx
        movw 8(%bp), %cx
        cmpw $0x8001, %ax               /* moved, to a place on the screen */
        je moves
        movw %bx, %dx
        orw %cx, %dx
        jnz refused
        movw %ax, %dx
        shlw $1, %dx                    /* what lets go of it */
        cmpw $2, %ax                    /* left, right: down */
        je presses
        cmpw $8, %ax
        je presses
        cmpw $4, %ax                    /* and up */
        je lets
        cmpw $0x10, %ax
        jne refused
lets:
        movw %ax, %dx
        notw %dx
        andw %dx, BUTTONS
        jmp moves
presses:
        orw %dx, BUTTONS
moves:
        call clicks
        jmp done

key:
        call owned
        jz refused
        cmpw $0xff, 6(%bp)
        ja refused
        cmpw $0, 8(%bp)
        jne refused
        movw 10(%bp), %ax
        testb $0x7e, %ah
        jnz refused
        cmpb $0xff, %al
        je refused
        cmpb $5, %al                    /* 1, 2 and 4 are the mouse's */
        jae known
        cmpb $3, %al
        jne refused
known:
        movw %ax, %bx
        xorb %bh, %bh
        shlw $1, %bx
        xorw %dx, %dx
        testb $0x80, %ah
        jnz keeps
        movb 6(%bp), %dl
        movb %ah, %dh
        orb $0x80, %dh
keeps:
        movw %dx, HELD(%bx)
        movb 6(%bp), %bl
        movb %ah, %bh
        andb $1, %bh
        andb $0x80, %ah
        call presskey
done:
        movw $1, %ax
        xorw %dx, %dx
        jmp return

timer:
        call owned
        jnz refused
        pushw WINDOW
        import USER 53                  /* DestroyWindow */
        jmp refused
destroyed:
        call release
        pushw $0
        import USER 6                   /* PostQuitMessage */
refused:
        xorw %ax, %ax
        xorw %dx, %dx
return:
        popw %di
        popw %si
        popw %ds
        popw %bp
        lret $10

/* Not zero: the window it works for is there. */
owned:
        movw OWNER, %ax
        testw %ax, %ax
        jz 1f
        pushw %ax
        import USER 47                  /* IsWindow */
        testw %ax, %ax
1:      ret

/* Lets go of all that is down. */
release:
        movw $255, %si
1:      movw %si, %bx
        shlw $1, %bx
        xorw %ax, %ax
        xchgw HELD(%bx), %ax
        testw %ax, %ax
        jz 2f
        movw %ax, %bx
        andb $1, %bh
        movw %si, %ax
        movb $0x80, %ah
        call presskey
2:      decw %si
        jnz 1b
        movw $4, %ax
        call 3f
        movw $0x10, %ax
3:      testw %ax, BUTTONS
        jz 4f
        notw %ax
        andw %ax, BUTTONS
        notw %ax
        xorw %bx, %bx
        xorw %cx, %cx
        call clicks
4:      ret

/* MOUSE_EVENT: AX what, BX and CX where. DX would be the wheel, SI and DI a number for whoever asks. */
clicks:
        pushaw
        xorw %dx, %dx
        xorw %si, %si
        xorw %di, %di
        import USER 299
        popaw
        ret

/* KEYBD_EVENT: AL the virtual key, AH 0x80 when it goes up, BL the scan code, BH 1 for a key that older keyboards did not have. */
presskey:
        pushaw
        xorw %cx, %cx
        xorw %dx, %dx
        xorw %si, %si
        xorw %di, %di
        import USER 289
        popaw
        ret
