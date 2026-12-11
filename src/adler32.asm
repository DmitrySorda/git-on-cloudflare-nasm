; Adler-32 (RFC 1950), модуль 65521, блоками по NMAX = 5552 байта.
;
; Контракт (docs/CONTRACT.md):
;   RDI = adler, RSI = указатель на байты, RDX = start, RCX = end.
;   Результат в RAX.
;
; Блочная обработка как в zlib: длина = end - start, блок не больше
; NMAX = 5552 байт (гарантия: 255*n*(n+1)/2 + (n+1)*(65521-1) < 2^32,
; поэтому a и b в 32-битных аккумуляторах за блок не переполняются),
; внутри блока — без ветвления на байт и без модуля, модуль 65521 —
; один раз на блок (два div). Развёртка: 16 байт за итерацию, хвост
; блока — ступенями 8/4/2/1 по битам остатка (цикла «по байту» нет).
; Стек не используется, callee-saved регистры не меняются:
;   RAX, RCX, RDX, RSI, RDI, R8 (a), R9 (b), R10, R11.

%define ADLER_NMAX 5552

default rel

global adler32_update
global adler32_update_end

section .text align=16

adler32_update:
    mov     r8d, edi
    mov     r9d, r8d
    shr     r9d, 16                ; b — старшие 16 бит
    movzx   r8d, r8w               ; a — младшие 16 бит
    sub     rcx, rdx               ; длина = end - start
    jbe     .done                  ; пустой диапазон (или start > end)
    add     rsi, rdx               ; первый байт диапазона
    mov     edi, 65521             ; делитель модуля, он же запасной регистр
.block:
    mov     r10, rcx
    cmp     r10, ADLER_NMAX
    jbe     .block_len
    mov     r10d, ADLER_NMAX       ; блок не больше NMAX
.block_len:
    sub     rcx, r10               ; остаток после блока
    mov     r11, r10
    shr     r11, 4                 ; групп по 16 байт
    jz      .tail
.group16:
    movzx   edx, byte [rsi]
    add     r8d, edx            ; a += байт 0
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+1]
    add     r8d, edx            ; a += байт 1
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+2]
    add     r8d, edx            ; a += байт 2
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+3]
    add     r8d, edx            ; a += байт 3
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+4]
    add     r8d, edx            ; a += байт 4
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+5]
    add     r8d, edx            ; a += байт 5
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+6]
    add     r8d, edx            ; a += байт 6
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+7]
    add     r8d, edx            ; a += байт 7
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+8]
    add     r8d, edx            ; a += байт 8
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+9]
    add     r8d, edx            ; a += байт 9
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+10]
    add     r8d, edx            ; a += байт 10
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+11]
    add     r8d, edx            ; a += байт 11
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+12]
    add     r8d, edx            ; a += байт 12
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+13]
    add     r8d, edx            ; a += байт 13
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+14]
    add     r8d, edx            ; a += байт 14
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+15]
    add     r8d, edx            ; a += байт 15
    add     r9d, r8d            ; b += a
    add     rsi, 16
    dec     r11
    jnz     .group16
.tail:
    and     r10d, 15               ; хвост блока: ступени по битам остатка
    jz      .reduce
    test    r10b, 8
    jz      .t4
    movzx   edx, byte [rsi]
    add     r8d, edx            ; a += байт 0
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+1]
    add     r8d, edx            ; a += байт 1
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+2]
    add     r8d, edx            ; a += байт 2
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+3]
    add     r8d, edx            ; a += байт 3
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+4]
    add     r8d, edx            ; a += байт 4
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+5]
    add     r8d, edx            ; a += байт 5
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+6]
    add     r8d, edx            ; a += байт 6
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+7]
    add     r8d, edx            ; a += байт 7
    add     r9d, r8d            ; b += a
    add     rsi, 8
.t4:
    test    r10b, 4
    jz      .t2
    movzx   edx, byte [rsi]
    add     r8d, edx            ; a += байт 0
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+1]
    add     r8d, edx            ; a += байт 1
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+2]
    add     r8d, edx            ; a += байт 2
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+3]
    add     r8d, edx            ; a += байт 3
    add     r9d, r8d            ; b += a
    add     rsi, 4
.t2:
    test    r10b, 2
    jz      .t1
    movzx   edx, byte [rsi]
    add     r8d, edx            ; a += байт 0
    add     r9d, r8d            ; b += a
    movzx   edx, byte [rsi+1]
    add     r8d, edx            ; a += байт 1
    add     r9d, r8d            ; b += a
    add     rsi, 2
.t1:
    test    r10b, 1
    jz      .reduce
    movzx   edx, byte [rsi]
    add     r8d, edx            ; a += байт 0
    add     r9d, r8d            ; b += a
.reduce:
    mov     eax, r9d
    xor     edx, edx
    div     edi                    ; EDX = b mod 65521
    mov     r9d, edx
    mov     eax, r8d
    xor     edx, edx
    div     edi                    ; EDX = a mod 65521
    mov     r8d, edx
    test    rcx, rcx
    jnz     .block                 ; следующий блок
.done:
    shl     r9d, 16
    mov     eax, r9d
    or      eax, r8d
    ret
adler32_update_end:
