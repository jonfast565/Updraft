; The way between Windows' 16 bits and the program's 32: each side has its own stack, and calls go both ways, one inside the other.
; Frame (what the 32-bit side asks for): +0 the function, +4 how many words it takes, +6 how many of them are pointers, +8 what it
; gave back, +12 for each pointer its linear address (4), the place of its selector among the words (2) and the selector (2),
; +76 the words, in the order in which they are pushed.
        .386p
        NAME bridge
DGROUP  GROUP _DATA
_DATA   SEGMENT WORD PUBLIC USE16 'DATA'
        PUBLIC _flatCode, _flatData, _flatFs, _stack16, _stack32, _enter
_flatCode dw 0
_flatData dw 0
_flatFs dw 0
_stack16 dw 0
_stack32 dd 0
_enter  dd 0                    ; the 32-bit side's door, and its selector
_enterSel dw 0
proc_   dd 0
_DATA   ENDS
BRIDGE_TEXT SEGMENT PARA PUBLIC USE16 'CODE'
        ASSUME CS:BRIDGE_TEXT, DS:DGROUP

; from 32 bits: esi a frame, bx this program's data
        PUBLIC _call16
_call16 PROC FAR
        mov ax,ds
        mov es,ax
        mov ds,bx
        push dword ptr _stack32
        mov _stack32,esp
        movzx eax,_stack16
        mov ss,bx
        mov esp,eax
        push es
        push esi
        mov di,es:[esi+6]
        lea ebp,[esi+12]
        test di,di
        jz short words
next:   mov dx,es:[ebp]
        mov cx,es:[ebp+2]
        mov bx,es:[ebp+6]
        mov ax,7
        int 31h
        movzx eax,word ptr es:[ebp+4]
        mov es:[esi+eax*2+76],bx
        add ebp,8
        dec di
        jnz next
words:  mov cx,es:[esi+4]
        mov eax,es:[esi]
        mov proc_,eax
        add esi,76
        jcxz short go
more:   push word ptr es:[esi]
        add esi,2
        dec cx
        jnz more
go:     call dword ptr proc_
        mov cx,ss
        mov ds,cx
        pop esi
        pop es
        mov es:[esi+8],ax
        mov es:[esi+10],dx
        mov ax,_flatData
        mov fs,_flatFs
        mov edx,_stack32
        mov ss,ax
        mov esp,edx
        pop dword ptr _stack32
        mov ds,ax
        mov es,ax
        db 66h
        retf
_call16 ENDP

; from Windows: long far pascal Enter32(kind, a, b, long c, long d)
        PUBLIC ENTER32
ENTER32 PROC FAR
        push bp
        mov bp,sp
        push ds
        push es
        push si
        push di
        mov ax,DGROUP
        mov ds,ax
        push _stack16
        mov _stack16,sp
        mov cx,ss
        mov es,cx
        mov ax,_flatData
        mov edx,_stack32
        mov fs,_flatFs
        mov ss,ax
        mov esp,edx
        push dword ptr es:[bp+6]
        push dword ptr es:[bp+10]
        movzx eax,word ptr es:[bp+14]
        push eax
        movzx eax,word ptr es:[bp+16]
        push eax
        movzx eax,word ptr es:[bp+18]
        push eax
        call fword ptr _enter
        mov cx,DGROUP
        mov ds,cx
        movzx ecx,_stack16
        mov dx,DGROUP
        mov ss,dx
        mov esp,ecx
        pop _stack16
        mov edx,eax
        shr edx,16
        pop di
        pop si
        pop es
        pop ds
        pop bp
        retf 14
ENTER32 ENDP

; the first step over: void far pascal Start32(long entry, long stack)
        PUBLIC START32
START32 PROC FAR
        mov bp,sp
        mov ax,DGROUP
        mov ds,ax
        mov ecx,[bp+8]
        mov edx,[bp+4]
        mov _enter,ecx
        mov ax,_flatCode
        mov _enterSel,ax
        mov _stack16,sp
        mov _stack32,edx
        push word ptr 0
        push dword ptr 0
        push dword ptr 0
        push word ptr 0
        push word ptr 0
        call far ptr ENTER32
        retf 8
START32 ENDP

; void far pascal Interrupt(int number, regs far*): ax bx cx dx si di ds es flags
        PUBLIC INTERRUPT
INTERRUPT PROC FAR
        push bp
        mov bp,sp
        push ds
        push si
        push di
        les di,[bp+6]
        push es
        push di
        cmp byte ptr [bp+10],31h
        mov ax,es:[di]
        mov bx,es:[di+2]
        mov cx,es:[di+4]
        mov dx,es:[di+6]
        mov si,es:[di+8]
        push word ptr es:[di+12]
        push word ptr es:[di+14]
        mov di,es:[di+10]
        pop es
        pop ds
        je short dpmi
        int 21h
        jmp short done
dpmi:   int 31h
done:   push ds
        push es
        push di
        push bp
        mov bp,sp
        lds di,[bp+8]
        mov [di],ax
        mov [di+2],bx
        mov [di+4],cx
        mov [di+6],dx
        mov [di+8],si
        pushf
        pop word ptr [di+16]
        mov ax,[bp+2]
        mov [di+10],ax
        mov ax,[bp+4]
        mov [di+14],ax
        mov ax,[bp+6]
        mov [di+12],ax
        pop bp
        add sp,10
        pop di
        pop si
        pop ds
        pop bp
        retf 6
INTERRUPT ENDP
BRIDGE_TEXT ENDS
        END
