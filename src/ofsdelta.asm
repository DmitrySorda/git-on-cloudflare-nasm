; OFS_DELTA: кодирование расстояния по схеме git — varint с прибавлением единицы.
;
; Контракт (docs/CONTRACT.md):
;   RDI = rel (значимы младшие 32 бита), RSI = указатель на буфер не меньше 5 байт.
;   Результат: RAX = число записанных байт; байты лежат по адресу RSI, первый байт — старший.
;   При rel = 0 пишется один байт 0x00.
; Используются только RAX, RCX, RDI, R8, R9, R10, R11: стек не используется,
; callee-saved регистры не трогаются.

default rel

global ofs_delta_distance
global ofs_delta_distance_end

section .text align=16

ofs_delta_distance:
    mov     r8d, edi
    test    r8d, r8d
    jz      .zero

    ; Первый проход: длина цепочки групп.
    mov     r9d, r8d
    xor     ecx, ecx
.len_loop:
    inc     ecx
    mov     eax, r9d
    and     eax, 0x7F
    sub     r9d, eax
    shr     r9d, 7
    dec     r9d
    jns     .len_loop

    ; Второй проход: пишем с конца к началу, старший байт получает бит 0x80.
    lea     r10, [rsi + rcx - 1]
    mov     r8d, edi
    xor     r11d, r11d
.write_loop:
    mov     eax, r8d
    and     eax, 0x7F
    test    r11d, r11d
    jz      .store
    or      eax, 0x80
.store:
    mov     [r10], al
    dec     r10
    inc     r11d
    mov     eax, r8d
    and     eax, 0x7F
    sub     r8d, eax
    shr     r8d, 7
    dec     r8d
    jns     .write_loop
    mov     eax, ecx
    ret

.zero:
    mov     byte [rsi], 0
    mov     eax, 1
    ret
ofs_delta_distance_end:
