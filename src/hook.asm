; JP hook for S2.EXE 1.51 - lives in the zero slack of code object 1
bits 32
org 0xA0000+0x10000+0xD50     ; linear 0xB0D50
LEADLO equ 0x81
LEADHI equ 0x9F
%ifndef TOTAL
%define TOTAL 300
%endif
; ---- putchar: eax=obj edx=char ecx=next char ptr
putchar_hook:
    cmp dl,LEADLO
    jb .orig
    cmp dl,LEADHI
    ja .orig
    cmp byte [ecx],0xA1       ; not a pair (umlauts etc.)
    jb .orig
    push ebx
    push esi
    push edi
    push ebp
    mov esi,eax
    movzx eax,dl
    movzx edx,byte [ecx]
    test edx,edx
    jz near .ret              ; broken pair at end of string
    inc ecx                   ; consume trail in caller
    push ecx
    call glyph                ; eax=glyph or 0 ; edi = y delta
    test eax,eax
    jz .pop
    mov ebp,eax
    ; width
    movzx ecx,byte [ebp+8]
    cmp word [esi+12h],0
    je .prop
    movsx eax,word [esi+12h]
    add eax,eax               ; advance = 2 cells
    mov edx,eax
    sub edx,ecx
    sar edx,1                 ; centre in cell
    jmp .draw
.prop:
    movsx eax,word [esi+0eh]
    add eax,ecx
    xor edx,edx
.draw:
    push eax                  ; advance
    movsx ebx,word [esi+8]
    add ebx,edx
    movsx ecx,word [esi+0ah]
    add ecx,edi
    mov edx,[esi]             ; surface
    mov eax,[esi+4]
    movzx eax,byte [eax+6]    ; colour of the active font
    push eax
    mov eax,ebp
    call 0x87c54              ; ret 4
    pop eax
    add [esi+8],ax
.pop:
    pop ecx
.ret:
    pop ebp
    pop edi
    pop esi
    pop ebx
    ret
.orig:
    jmp 0x94600

; ---- glyph lookup: esi=text obj, eax=lead, edx=trail -> eax=glyph, edi=y delta
; fonts table: [0]=font11 [1]=font14 [2]=font09
glyph:
    sub eax,LEADLO
    imul eax,eax,94
    lea eax,[eax+edx-0xA1+0x100]
    cmp eax,0x100+TOTAL
    jae .none
    call .here
.here:
    pop ebx
    mov ebx,[ebx+0x950d0-.here]  ; relocated address of the font table
    xor edi,edi
    mov edx,[esi+4]
    movzx edx,byte [edx+5]
    cmp dl,9
    je .f09
    cmp dl,11
    jne .f14
    cmp word [esi+12h],0
    je .f11
    mov edi,-2                ; running text: 14px glyphs in the 8px grid
    jmp .f14b
.f14:
    dec edi
.f14b:
    mov ebx,[ebx+4]
    jmp .go
.f09:
    mov ebx,[ebx+8]
    jmp .go
.f11:
    dec edi                   ; 12px glyph centred on the 11px cell
    mov ebx,[ebx]
.go:
    test ebx,ebx
    jz .none
    mov eax,[ebx+eax*4-0x79]
    ret
.none:
    xor eax,eax
    ret

; ---- width loop: ebx=obj ecx=cur ptr edi=sum ; replaces 946b4
width_hook:
    xor edx,edx
    mov dl,[ecx]
    cmp dl,LEADLO
    jb .orig
    cmp dl,LEADHI
    ja .orig
    cmp byte [ecx+1],0xA1
    jb .orig
    movzx eax,dl
    movzx edx,byte [ecx+1]
    test edx,edx
    jz .skip
    push ebx
    push esi
    push edi
    mov esi,ebx
    call glyph
    pop edi
    pop esi
    pop ebx
    inc ecx
    test eax,eax
    jz .skip
    movzx eax,byte [eax+8]
    add ax,[ebx+0eh]
    add edi,eax
.skip:
    jmp 0x946d7
.orig:
    cmp edx,0x20
    jl .skip
    jmp 0x946bd

; ---- font loader loop condition: esi=font ebx=index
load_hook:
    cmp ebx,0xE0
    jl .more
    test byte [esi+4],0x80
    jz .done
    cmp ebx,0xE0+TOTAL
    jl .more
    and byte [esi+4],0x7f
.done:
    jmp 0x8a7a7
.more:
    jmp 0x8a78e

; ---- word wrap: ecx=text edi=columns -> eax=break column, back to 59a3b
wrap_hook:
    push ebx
    xor esi,esi
    xor eax,eax
    xor ebx,ebx               ; class of previous char 0 none 1 ascii 2 jp 3 opening bracket
.loop:
    cmp esi,edi
    ja .end
    movzx edx,word [ecx+esi]
    cmp dl,0x20
    je .space
    cmp dl,LEADLO
    jb .ascii
    cmp dl,LEADHI
    ja .ascii
    cmp dh,0xA1
    jb .ascii
    xor bh,bh
    cmp dl,LEADLO
    jne .jp
    cmp dh,0xA1+NHEAD
    jb .nohead
    cmp dh,0xA1+NHEAD+NTAIL
    jae .jp
    inc bh                    ; opening bracket
.jp:
    test bl,bl
    jz .nohead
    cmp bl,3
    je .nohead
    mov eax,esi
.nohead:
    mov bl,2
    add bl,bh
    add esi,2
    jmp .loop
.space:
    mov eax,esi
    mov bl,3
    inc esi
    jmp .loop
.ascii:
    cmp bl,2
    jne .a2
    cmp dl,0x30
    jb .a2
    mov eax,esi
.a2:
    mov bl,1
    inc esi
    jmp .loop
.end:
    test eax,eax
    jnz .ok
    mov eax,edi
.ok:
    pop ebx
    jmp 0x59a3b

; ---- line pitch of multi-line labels
pitch_hook:
    call 0x8a274
    add al,3
    ret
; ---- first line of running text: 2px lower so tall glyphs are not clipped
top_hook:
    mov eax,[ebp-6]
    add eax,2
    mov [ebp-0x32],ax
    ret
; ---- V key: 1 -> 2 -> 3 -> 4 -> 1 (Shift+V or a cheat speed goes back to 1)
; eax=current speed bl=modifier keys -> ax=new speed
speed_hook:
    test bl,3
    jnz .normal
    cmp eax,4
    jae .normal
    inc eax
    ret
.normal:
    xor eax,eax
    inc eax
    ret
; ---- one running soldier per step of speed (max 3); high word of edi = icons left
icon_hook:
    dec eax
    jle .none
    cmp eax,3
    jbe .set
    mov eax,3
.set:
    movzx edi,di
    shl eax,16
    or edi,eax
    jmp 0x488f8
.none:
    jmp 0x48920
icon_next:
    call 0x50480
    sub edi,0x10000
    test edi,0xffff0000
    jnz .again
    jmp 0x48920
.again:
    jmp 0x488f8
hook_end:
