; OFS_DELTA: кодирование расстояния по схеме git — varint с прибавлением единицы.
;
; Контракт (docs/CONTRACT.md):
;   RDI = rel (значимы младшие 32 бита), RSI = указатель на буфер не меньше 5 байт.
;   Результат: RAX = число записанных байт; байты лежат по адресу RSI, первый байт — старший.
;   При rel = 0 пишется один байт 0x00.
; Используются только RAX, RCX, RDI, R8, R9, R10: стек не используется,
; callee-saved регистры не трогаются.
;
; Однопроходная сборка: группы копятся в 64-битном R8 сдвигом влево на байт,
; поэтому младший байт R8 — первая (старшая) группа выходной цепочки, а самая
; младшая группа (без бита 0x80) уходит в старшие байты. Пишутся младшие
; 4 байта R8, при длине 5 — ещё пятый. Буфер не меньше 5 байт, поэтому запись
; 4 байт при коротком результате допустима (за RAX байтов ничего значимого
; не лежит).

default rel

global ofs_delta_distance
global ofs_delta_distance_end

section .text align=16

ofs_delta_distance:
    mov     eax, edi
    test    eax, eax
    jz      .zero
    xor     r8d, r8d              ; собираемые байты: младший — первый без 0x80
    xor     r9d, r9d              ; длина в группах (1..5)
.group:
    shl     r8, 8
    mov     r10d, eax
    and     r10d, 0x7F            ; семь бит группы
    test    r9d, r9d
    jz      .plain
    or      r10d, 0x80            ; все группы, кроме младшей, с продолжением
.plain:
    or      r8, r10
    inc     r9d
    shr     eax, 7
    jz      .finish
    dec     eax                   ; между группами вычитается единица
    jmp     .group
.finish:
    mov     [rsi], r8d            ; первые 4 байта
    mov     eax, r9d
    cmp     eax, 5
    jne     .ret
    shr     r8, 32
    mov     [rsi + 4], r8b        ; пятый байт
.ret:
    ret

.zero:
    mov     byte [rsi], 0
    mov     eax, 1
    ret
ofs_delta_distance_end:
