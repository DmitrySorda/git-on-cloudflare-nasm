; Adler-32 (RFC 1950), модуль 65521.
;
; Контракт (docs/CONTRACT.md):
;   RDI = adler, RSI = указатель на байты, RDX = start, RCX = end.
;   Результат в RAX.
; Используются только RAX, RDX, RSI, RDI, R8, R9, R10: стек не используется.

default rel

global adler32_update
global adler32_update_end

section .text align=16

adler32_update:
    mov     r8d, edi
    movzx   r9d, r8w
    shr     r8d, 16
    cmp     rdx, rcx
    jae     .done
.loop:
    movzx   r10d, byte [rsi + rdx]
    add     r9d, r10d
    cmp     r9d, 65521
    jb      .no_mod_a
    sub     r9d, 65521
.no_mod_a:
    add     r8d, r9d
    cmp     r8d, 65521
    jb      .no_mod_b
    sub     r8d, 65521
.no_mod_b:
    inc     rdx
    cmp     rdx, rcx
    jb      .loop
.done:
    shl     r8d, 16
    mov     eax, r8d
    or      eax, r9d
    ret
adler32_update_end:
