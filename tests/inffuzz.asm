; Аудитный драйвер inflate: читает сжатый поток из stdin, пишет разжатые байты
; в stdout. Код выхода: 0 — успех, иначе код ошибки inf_err (1..8).
; Назначение: дифференциальный фаззинг против стандартного zlib
; (tools/fuzz_inflate.py), в харнесс не входит.

default rel

global _start
extern inflate
extern inf_err

%define IN_CAP   1048576
%define OUT_CAP  2097152

section .bss
inbuf:   resb IN_CAP
outbuf:  resb OUT_CAP

section .text
_start:
    xor     r12, r12                ; прочитано
.read:
    mov     eax, 0                  ; read
    mov     edi, 0
    lea     rsi, [inbuf]
    add     rsi, r12
    mov     rdx, IN_CAP
    sub     rdx, r12
    test    rdx, rdx
    jz      .run
    syscall
    test    rax, rax
    jle     .run
    add     r12, rax
    jmp     .read
.run:
    lea     rdi, [inbuf]
    mov     rsi, r12
    lea     rdx, [outbuf]
    call    inflate
    cmp     rax, -1
    je      .fail
    mov     rdx, rax
    mov     eax, 1                  ; write
    mov     edi, 1
    lea     rsi, [outbuf]
    syscall
    mov     eax, 60
    xor     edi, edi
    syscall
.fail:
    mov     edi, [inf_err]
    test    edi, edi
    jnz     .exit
    mov     edi, 9                  ; -1 без кода — не должно случаться
.exit:
    mov     eax, 60
    syscall
