; Base64-декодер (RFC 4648): разбирает учётные данные из Authorization: Basic.
;
; Контракт (docs/CONTRACT.md):
;   RDI = вход base64, RSI = длина входа, RDX = буфер вывода.
;   RAX = число записанных байт; -1 при недопустимом символе или длине
;   не кратной 4. '=' допустим только в конце и только в последней четвёрке.
; Используется внутренняя память модуля, стек не нужен; callee-saved регистры сохраняются.

default rel

global b64_decode
global b64_decode_end

; Таблица перекодировки: 0..63 — значение sextet, 64 — '=', 0xFF — недопустимый символ.
section .rodata align=16
b64_tab:
%assign i 0
%rep 256
    %if i >= 'A' && i <= 'Z'
        db i - 'A'
    %elif i >= 'a' && i <= 'z'
        db i - 'a' + 26
    %elif i >= '0' && i <= '9'
        db i - '0' + 52
    %elif i == '+'
        db 62
    %elif i == '/'
        db 63
    %elif i == '='
        db 64
    %else
        db 0xFF
    %endif
    %assign i i + 1
%endrep

section .text align=16

b64_decode:
    push    rbx
    xor     ebx, ebx               ; сколько байт уже записано
    test    rsi, rsi
    jz      .done                  ; пустой вход — ноль байт
    test    rsi, 3
    jz      .init
    mov     rax, -1                ; длина не кратна 4
    jmp     .bad_exit
.init:
    lea     r10, [b64_tab]
    xor     r8, r8                 ; позиция во входе
.group:
    cmp     r8, rsi
    jae     .done
    movzx   r9d, byte [rdi + r8]
    movzx   r9d, byte [r10 + r9]   ; sextet 1
    cmp     r9d, 63
    ja      .bad                   ; '=' или чужой символ на месте первого байта
    movzx   r11d, byte [rdi + r8 + 1]
    movzx   r11d, byte [r10 + r11] ; sextet 2
    cmp     r11d, 63
    ja      .bad
    mov     ecx, r9d
    shl     ecx, 2
    mov     eax, r11d
    shr     eax, 4
    or      ecx, eax
    mov     [rdx + rbx], cl        ; первый байт четвёрки
    inc     ebx
    movzx   ecx, byte [rdi + r8 + 2]
    movzx   ecx, byte [r10 + rcx]  ; sextet 3
    cmp     ecx, 63
    ja      .pad2                  ; конец строки с двумя '='
    mov     eax, r11d
    and     eax, 0x0F
    shl     eax, 4
    mov     r11d, ecx
    shr     r11d, 2
    or      eax, r11d
    mov     [rdx + rbx], al        ; второй байт четвёрки
    inc     ebx
    movzx   r9d, byte [rdi + r8 + 3]
    movzx   r9d, byte [r10 + r9]   ; sextet 4
    cmp     r9d, 63
    ja      .pad1                  ; конец строки с одним '='
    and     ecx, 3
    shl     ecx, 6
    or      ecx, r9d
    mov     [rdx + rbx], cl        ; третий байт четвёрки
    inc     ebx
    add     r8, 4
    jmp     .group
.pad2:
    cmp     ecx, 64                ; здесь обязан быть '='
    jne     .bad
    lea     rax, [r8 + 4]
    cmp     rax, rsi
    jne     .bad                   ; '=' не в последней четвёрке
    movzx   r9d, byte [rdi + r8 + 3]
    movzx   r9d, byte [r10 + r9]
    cmp     r9d, 64
    jne     .bad                   ; второй '=' обязателен
    jmp     .done
.pad1:
    cmp     r9d, 64                ; здесь обязан быть '='
    jne     .bad
    lea     rax, [r8 + 4]
    cmp     rax, rsi
    jne     .bad                   ; '=' не в последней четвёрке
.done:
    mov     rax, rbx
    pop     rbx
    ret
.bad_exit:
    pop     rbx
    ret
.bad:
    mov     rax, -1
    pop     rbx
    ret

b64_decode_end:
