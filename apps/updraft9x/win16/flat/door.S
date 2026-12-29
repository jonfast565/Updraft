/* The doors of the 32-bit side: its first bytes say where they are. */
        .section .text.first,"x"
        .globl _head, _near_call
_head:  .long _door
        .long _s_bootPlace
_door:  movw %ss,%ax            /* kind, a, b, c, d are on the stack */
        movw %ax,%ds
        movw %ax,%es
        cld
        movl 8(%esp),%eax
        leal 8(%esp),%eax
        pushl %ebp
        movl %esp,%ebp
        pushl %ebx
        pushl %esi
        pushl %edi
        pushl %eax
        call _fromNear
        addl $4,%esp
        popl %edi
        popl %esi
        popl %ebx
        popl %ebp
        lretl
_near_call:                     /* (frame) */
        pushl %ebp
        pushl %ebx
        pushl %esi
        pushl %edi
        movl 20(%esp),%esi
        movzwl _s_bootPlace+44,%ebx
        lcall *_s_gate
        cld
        popl %edi
        popl %esi
        popl %ebx
        popl %ebp
        ret
