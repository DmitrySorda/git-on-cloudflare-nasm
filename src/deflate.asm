; deflate с фиксированным кодом Хаффмана и жадным LZ77: сжатие для packfile.
;
; Контракт:
;   deflate_fixed: RDI = данные, RSI = длина, RDX = буфер вывода (не меньше длины + запас).
;                  RAX = число записанных байт. Поток zlib целиком: заголовок,
;                  один блок с BFINAL=1 и BTYPE=01, трейлер Adler-32.
; Используется внутренняя таблица хешей, стек не нужен.

default rel

global deflate_fixed
global deflate_fixed_end

extern adler32_update

section .bss
hash_tab: resd 8192
hprev: resd 32768
best_len: resd 1
best_dist: resd 1
chain_left: resd 1
defl_out_start: resq 1

section .rodata
len_base:  dw 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
len_extra: db 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
dist_base: dd 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
dist_extra: db 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13

section .text align=16

; Пишет EDI младшими битами, ESI бит.
put_bits:
    mov     rax, rdi
    mov     ecx, esi
.pb_loop:
    test    ecx, ecx
    jz      .pb_flush
    mov     rdx, rax
    and     rdx, 1
    mov     r8, r14
    mov     r9, rdx
    ; rdx << r14
    mov     rcx, r8
.pb_shift:
    test    rcx, rcx
    jz      .pb_or
    shl     r9, 1
    dec     rcx
    jmp     .pb_shift
.pb_or:
    or      r13, r9
    inc     r14
    shr     rax, 1
    mov     ecx, esi
    dec     ecx
    mov     esi, ecx
    jmp     .pb_loop
.pb_flush:
    cmp     r14, 8
    jb      .pb_done
    mov     [r12], r13b
    inc     r12
    shr     r13, 8
    sub     r14, 8
    jmp     .pb_flush
.pb_done:
    ret

; Пишет код Хаффмана EDI длиной ESI бит (старший бит кода первым).
put_huff:
    xor     edx, edx
    mov     ecx, esi
.ph_rev:
    shl     edx, 1
    mov     eax, edi
    and     eax, 1
    or      edx, eax
    shr     edi, 1
    dec     ecx
    jnz     .ph_rev
    mov     edi, edx
    call    put_bits
    ret

; Литерал EDI по фиксированному коду.
put_literal:
    cmp     edi, 143
    jbe     .pl_lo
    cmp     edi, 255
    jbe     .pl_mid
    cmp     edi, 279
    jbe     .pl_short
    sub     edi, 280
    add     edi, 0xC0
    mov     esi, 8
    jmp     put_huff
.pl_lo:
    add     edi, 0x30
    mov     esi, 8
    jmp     put_huff
.pl_mid:
    sub     edi, 144
    add     edi, 0x190
    mov     esi, 9
    jmp     put_huff
.pl_short:
    sub     edi, 256
    mov     esi, 7
    jmp     put_huff

; Совпадение: EDI = длина (3..258), ESI = расстояние (1..32768).
put_match:
    push    rbx
    push    rbp
    mov     ebp, edi
    mov     ebx, esi
    lea     r8, [len_base]
    xor     ecx, ecx
.pm_len:
    movzx   eax, word [r8 + rcx * 2]
    cmp     eax, ebp
    ja      .pm_len_done
    inc     ecx
    cmp     ecx, 29
    jb      .pm_len
.pm_len_done:
    dec     ecx
    mov     r9d, ecx
    mov     edi, ecx
    add     edi, 257
    push    r9
    push    rbx
    push    rbp
    call    put_literal            ; код символа длины берётся из фиксированной таблицы
    pop     rbp
    pop     rbx
    pop     r9
    lea     r8, [len_extra]
    movzx   esi, byte [r8 + r9]
    lea     r8, [len_base]
    movzx   eax, word [r8 + r9 * 2]
    mov     edi, ebp
    sub     edi, eax
    test    esi, esi
    jz      .pm_dist
    call    put_bits
.pm_dist:
    lea     r8, [dist_base]
    xor     ecx, ecx
.pm_dloop:
    mov     eax, [r8 + rcx * 4]
    cmp     eax, ebx
    ja      .pm_ddone
    inc     ecx
    cmp     ecx, 30
    jb      .pm_dloop
.pm_ddone:
    dec     ecx
    mov     r9d, ecx
    mov     edi, ecx
    mov     esi, 5
    push    r9
    push    rbx
    call    put_huff
    pop     rbx
    pop     r9
    lea     r8, [dist_extra]
    movzx   esi, byte [r8 + r9]
    lea     r8, [dist_base]
    mov     eax, [r8 + r9 * 4]
    mov     edi, ebx
    sub     edi, eax
    test    esi, esi
    jz      .pm_done
    call    put_bits
.pm_done:
    pop     rbp
    pop     rbx
    ret

deflate_fixed:
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    push    rbp
    mov     r12, rdx
    mov     [defl_out_start], rdx
    xor     r13, r13
    xor     r14, r14
    mov     rbx, rdi
    mov     rbp, rsi

    mov     byte [r12], 0x78
    mov     byte [r12 + 1], 0x01
    add     r12, 2

    lea     rdi, [hash_tab]
    xor     eax, eax
    mov     ecx, 8192
.df_clear:
    mov     [rdi], eax
    add     rdi, 4
    dec     ecx
    jnz     .df_clear

    mov     edi, 1
    mov     esi, 1
    call    put_bits
    mov     edi, 1
    mov     esi, 2
    call    put_bits

    xor     r15, r15
.df_loop:
    cmp     r15, rbp
    jae     .df_end
    mov     rax, rbp
    sub     rax, r15
    cmp     rax, 3
    jb      .df_literal

    movzx   eax, byte [rbx + r15]
    shl     eax, 8
    movzx   ecx, byte [rbx + r15 + 1]
    shl     ecx, 4
    xor     eax, ecx
    movzx   ecx, byte [rbx + r15 + 2]
    xor     eax, ecx
    and     eax, 8191
mov     ecx, eax
    lea     r10, [hash_tab]
    mov     eax, [r10 + rcx * 4]        ; старая голова цепочки (позиция+1)
    mov     edx, r15d
    and     edx, 32767
    lea     rdi, [hprev]
    mov     [rdi + rdx * 4], eax        ; ссылка цепочки для текущей позиции
    mov     edx, r15d
    inc     edx
    mov     [r10 + rcx * 4], edx        ; новая голова
    test    eax, eax
    jz      .df_literal
    dec     eax                         ; позиция кандидата
    mov     [chain_left], 16
    mov     dword [best_len], 0
    mov     dword [best_dist], 0
.df_chain:
    mov     r9d, eax                   ; кандидат
    mov     ecx, r15d
    sub     ecx, r9d
    cmp     ecx, 32768
    ja      .df_chain_done
    mov     r8, rbp
    sub     r8, r15
    cmp     r8, 258
    jbe     .df_max
    mov     r8, 258
.df_max:
    xor     edx, edx
.df_cmp:
    cmp     rdx, r8
    jae     .df_cmp_done
    lea     rdi, [rbx + r15]
    mov     al, [rdi + rdx]
    lea     rsi, [rbx + r9]
    cmp     al, [rsi + rdx]
    jne     .df_cmp_done
    inc     rdx
    jmp     .df_cmp
.df_cmp_done:
    cmp     edx, [best_len]
    jbe     .df_chain_next
    mov     [best_len], edx
    mov     [best_dist], ecx
    cmp     edx, 258
    je      .df_chain_done
.df_chain_next:
    dec     dword [chain_left]
    jz      .df_chain_done
    mov     r11d, r9d
    and     r11d, 32767
    lea     rdi, [hprev]
    mov     eax, [rdi + r11 * 4]
    test    eax, eax
    jz      .df_chain_done
    dec     eax
    cmp     eax, r9d
    jae     .df_chain_done
    jmp     .df_chain
.df_chain_done:
    mov     edx, [best_len]
    cmp     edx, 3
    jb      .df_literal
    mov     edi, edx
    mov     esi, [best_dist]
    push    rdx
    call    put_match
    pop     rdx
    ; позиции внутри совпадения тоже заносим в цепочки
    mov     r8, 1
.df_fill:
    cmp     r8, rdx
    jae     .df_fill_done
    mov     rax, r15
    add     rax, r8
    add     rax, 3
    cmp     rax, rbp
    ja      .df_fill_done
    mov     r9, r15
    add     r9, r8
    movzx   eax, byte [rbx + r9]
    shl     eax, 8
    movzx   ecx, byte [rbx + r9 + 1]
    shl     ecx, 4
    xor     eax, ecx
    movzx   ecx, byte [rbx + r9 + 2]
    xor     eax, ecx
    and     eax, 8191
    lea     r10, [hash_tab]
    mov     r11d, [r10 + rax * 4]
    mov     ecx, r9d
    and     ecx, 32767
    lea     rdi, [hprev]
    mov     [rdi + rcx * 4], r11d
    mov     ecx, r9d
    inc     ecx
    mov     [r10 + rax * 4], ecx
    inc     r8
    jmp     .df_fill
.df_fill_done:
    add     r15, rdx
    jmp     .df_loop
.df_literal:
    movzx   edi, byte [rbx + r15]
    call    put_literal
    inc     r15
    jmp     .df_loop

.df_end:
    mov     edi, 256
    call    put_literal
    test    r14, r14
    jz      .df_adler
    mov     [r12], r13b
    inc     r12
.df_adler:
    mov     edi, 1
    mov     rsi, rbx
    xor     edx, edx
    mov     rcx, rbp
    call    adler32_update
    bswap   eax
    mov     [r12], eax
    add     r12, 4

    mov     rax, r12
    sub     rax, [defl_out_start]
    pop     rbp
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret
deflate_fixed_end:
