; CRC-32 (ISO 3309 / ITU-T V.42), полином 0xEDB88320.
;
; Контракт (docs/CONTRACT.md):
;   RDI = crc, RSI = указатель на байты, RDX = start, RCX = end.
;   Результат в RAX.
; Используются только RAX, RDX, RSI, RDI, R8, R11: callee-saved не трогаются,
; стек не используется.

default rel

global crc32_update
global crc32_update_end
global crc32_finish
global crc32_finish_end
global crc32_table

section .rodata align=16
crc32_table:
%assign i 0
%rep 256
    %assign c i
    %rep 8
        %if (c & 1)
            %assign c (0xEDB88320 ^ (c >> 1))
        %else
            %assign c (c >> 1)
        %endif
    %endrep
    dd c & 0xFFFFFFFF
    %assign i i + 1
%endrep

section .text align=16

crc32_update:
    mov     eax, edi
    cmp     rdx, rcx
    jae     .done
    lea     r8, [crc32_table]
.loop:
    movzx   r11d, byte [rsi + rdx]
    xor     r11d, eax
    and     r11d, 0xFF
    shr     eax, 8
    xor     eax, dword [r8 + r11 * 4]
    inc     rdx
    cmp     rdx, rcx
    jb      .loop
.done:
    ret
crc32_update_end:

crc32_finish:
    mov     eax, edi
    not     eax
    ret
crc32_finish_end:
