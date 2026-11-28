; deflate с фиксированным кодом Хаффмана и LZ77 с отложенными совпадениями.
;
; Контракт:
;   deflate_fixed: RDI = данные, RSI = длина, RDX = буфер вывода (не меньше длины + запас).
;                  RAX = число записанных байт. Поток zlib целиком: заголовок,
;                  один блок с BFINAL=1 и BTYPE=01, трейлер Adler-32.
;
; Поиск совпадений вынесен в функции:
;   hash_at:      RDI = позиция, EAX = хеш трёх байт (13 бит).
;   chain_insert: RDI = позиция; вставляет позицию в цепочку своего хеша.
;   chain_find:   RDI = позиция; ищет лучшее совпадение среди уже вставленных,
;                 результат в best_len и best_dist, не больше 16 кандидатов.
;
; Отложенное совпадение: если на текущей позиции найдено совпадение короче 258,
; проверяется следующая позиция; когда она даёт более длинное, здесь пишется
; литерал. Так не теряются длинные совпадения, начинающиеся на байт позже.

default rel

global deflate_fixed
global deflate_fixed_end
global put_bits
global put_huff
global put_literal
global put_bits_end
global put_huff_end
global len_base
global len_extra
global dist_base
global dist_extra
global chain_reset
global chain_reset_end
global best_len
global best_dist
global hash_at
global hash_at_end
global chain_insert
global chain_insert_end
global chain_find
global chain_find_end

extern adler32_update

%define CHAIN_MAX 16                 ; сколько кандидатов цепочки смотрим
%define LAZY_MAX  258                ; при такой длине откладывать нечего
%define WINDOW    32768

section .bss
hash_tab: resd 8192
hprev: resd 32768
best_len: resd 1
best_dist: resd 1
chain_left: resd 1
saved_len: resd 1
saved_dist: resd 1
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
put_bits_end:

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
put_huff_end:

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
    call    put_literal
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

; Очистка таблицы хешей перед новым потоком. Меняет rax, rcx, rdi.
chain_reset:
    lea     rdi, [hash_tab]
    xor     eax, eax
    mov     ecx, 8192
.cr_loop:
    mov     [rdi], eax
    add     rdi, 4
    dec     ecx
    jnz     .cr_loop
    ret
chain_reset_end:

; Хеш трёх байт по позиции RDI: EAX = 13 бит. Меняет rax, rcx, rsi.
hash_at:
    lea     rsi, [rbx + rdi]
    movzx   eax, byte [rsi]
    shl     eax, 8
    movzx   ecx, byte [rsi + 1]
    shl     ecx, 4
    xor     eax, ecx
    movzx   ecx, byte [rsi + 2]
    xor     eax, ecx
    and     eax, 8191
    ret
hash_at_end:

; Вставляет позицию RDI в цепочку её хеша. Меняет rax, rcx, rdx, rsi, r10, r11.
chain_insert:
    push    rdi
    call    hash_at
    pop     rdi
    mov     ecx, eax
    lea     r10, [hash_tab]
    mov     eax, [r10 + rcx * 4]      ; прежняя голова цепочки
    mov     edx, edi
    and     edx, 32767
    lea     r11, [hprev]
    mov     [r11 + rdx * 4], eax
    mov     edx, edi
    inc     edx
    mov     [r10 + rcx * 4], edx
    ret
chain_insert_end:

; Ищет лучшее совпадение для позиции RDI среди уже вставленных позиций.
; Результат: best_len (0 — совпадения нет) и best_dist.
; Меняет rax, rcx, rdx, rsi, rdi, r8, r9, r10, r11.
chain_find:
    push    rdi
    call    hash_at
    pop     rdi
    mov     dword [best_len], 0
    mov     dword [best_dist], 0
    mov     ecx, eax
    lea     r10, [hash_tab]
    mov     eax, [r10 + rcx * 4]      ; голова цепочки (позиция+1)
    test    eax, eax
    jz      .cf_done
    dec     eax
    mov     dword [chain_left], CHAIN_MAX
.cf_chain:
    mov     r9d, eax                   ; кандидат
    mov     ecx, edi
    sub     ecx, r9d                   ; расстояние
    jz      .cf_done                   ; нулевая дистанция недопустима
    cmp     ecx, WINDOW
    ja      .cf_done
    mov     r8, rbp
    sub     r8, rdi                    ; сколько осталось до конца данных
    cmp     r8, 258
    jbe     .cf_max
    mov     r8, 258
.cf_max:
    ; Сравнение блоками по 16 байт (SSE2: movdqu/pcmpeqb/pmovmskb, bsf
    ; первого несовпавшего), как в delta_match_len. Блок читается только
    ; когда до предела r8 остаётся не меньше 16 байт; r8 = min(258, rbp-rdi),
    ; поэтому и текущая, и кандидатная сторона остаются внутри данных.
    ; Хвост (меньше 16 байт) — побайтово.
    xor     edx, edx
    lea     rsi, [rbx + rdi]
    lea     r11, [rbx + r9]
.cf_block:
    mov     rax, r8
    sub     rax, rdx                ; сколько осталось до предела
    cmp     rax, 16
    jb      .cf_tail
    movdqu  xmm0, [rsi + rdx]
    movdqu  xmm1, [r11 + rdx]
    pcmpeqb xmm0, xmm1
    pmovmskb eax, xmm0
    cmp     eax, 0xFFFF
    jne     .cf_diff
    add     rdx, 16
    jmp     .cf_block
.cf_diff:
    xor     eax, 0xFFFF             ; единицы — несовпавшие байты
    bsf     eax, eax                ; первый несовпавший; он всегда есть
    add     edx, eax
    jmp     .cf_cmp_done
.cf_tail:
    cmp     rdx, r8
    jae     .cf_cmp_done
    mov     al, [rsi + rdx]
    cmp     al, [r11 + rdx]
    jne     .cf_cmp_done
    inc     rdx
    jmp     .cf_tail
.cf_cmp_done:
    cmp     edx, [best_len]
    jbe     .cf_next
    mov     [best_len], edx
    mov     [best_dist], ecx
    cmp     edx, 258
    je      .cf_done
.cf_next:
    dec     dword [chain_left]
    jz      .cf_done
    mov     r11d, r9d
    and     r11d, 32767
    lea     r10, [hprev]
    mov     eax, [r10 + r11 * 4]
    test    eax, eax
    jz      .cf_done
    dec     eax
    cmp     eax, r9d
    jae     .cf_done
    jmp     .cf_chain
.cf_done:
    ret
chain_find_end:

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

    call    chain_reset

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

    mov     rdi, r15
    call    chain_find
    mov     eax, [best_len]
    cmp     eax, 3
    jb      .df_literal_ins

    ; отложенное совпадение: смотрим, не длиннее ли оно на следующей позиции
    mov     edx, eax
    cmp     edx, LAZY_MAX
    jae     .df_have_match
    mov     rax, rbp
    sub     rax, r15
    cmp     rax, 4
    jb      .df_have_match
    mov     eax, [best_dist]
    mov     [saved_dist], eax
    mov     [saved_len], edx
    mov     rdi, r15
    inc     rdi
    call    chain_find
    mov     eax, [best_len]
    mov     edx, [saved_len]
    mov     ecx, [saved_dist]
    mov     [best_len], edx
    mov     [best_dist], ecx
    cmp     eax, edx
    ja      .df_literal_ins           ; следующая позиция длиннее: литерал здесь

.df_have_match:
    mov     rdi, r15
    call    chain_insert
    mov     edi, [best_len]
    mov     esi, [best_dist]
    call    put_match
    ; позиции внутри совпадения тоже заносим в цепочки
    mov     r8, 1
.df_fill:
    mov     eax, [best_len]
    cmp     r8, rax
    jae     .df_fill_done
    mov     rdi, r15
    add     rdi, r8
    mov     rax, rbp
    sub     rax, rdi
    cmp     rax, 3
    jb      .df_fill_done
    call    chain_insert
    inc     r8
    jmp     .df_fill
.df_fill_done:
    mov     eax, [best_len]
    add     r15, rax
    jmp     .df_loop

.df_literal_ins:
    mov     rdi, r15
    call    chain_insert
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