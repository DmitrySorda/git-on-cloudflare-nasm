; inflate: разжатие потоков zlib (RFC 1950/1951), шаг 1.
; Поддержаны блоки «как есть» (BTYPE=00) и фиксированные (BTYPE=01);
; динамические (BTYPE=10) пока отвергаются кодом 8.
;
; Контракты (docs/CONTRACT.md):
;   inflate:        RDI = сжатый поток, RSI = длина потока, RDX = буфер вывода.
;                   RAX = число записанных байт; -1 при ошибке формата,
;                   код ошибки остаётся в переменной inf_err.
;   get_bits:       ESI = число бит (1..31) -> EAX = биты, младший бит первым.
;                   Меняет rax, rcx, rdx, rsi, r8.
;   huff_decode:    RDI = счётчики длин (dword на длину, 16 штук),
;                   RSI = символы в каноническом порядке -> EAX = символ.
;                   Меняет rax, rcx, rdx, rsi, rdi, r8-r11.
;   inf_fixed_tables: строит таблицы фиксированного блока в .bss.
;   inf_stored:     разжимает блок BTYPE=00 от текущей битовой позиции.
;   inf_copy_match: EDI = длина, ESI = расстояние; копирование с перекрытием.
;
; Состояние лежит в .bss: inf_in, inf_in_end, inf_acc, inf_cnt, inf_out,
; inf_out_start, inf_err. Биты читаются младшим первым; коды Хаффмана
; собираются старшим битом первым, как требует DEFLATE.
;
; Коды ошибок inf_err: 1 — заголовок zlib, 2 — BTYPE=3, 3 — NLEN не равен
; ~LEN, 4 — вход исчерпан, 5 — неверный код Хаффмана, 6 — расстояние дальше
; начала вывода, 7 — не совпал Adler-32, 8 — динамический блок не поддерживается.

default rel

global inflate
global inflate_end
global get_bits
global get_bits_end
global huff_decode
global huff_decode_end
global inf_fixed_tables
global inf_fixed_tables_end
global inf_stored
global inf_stored_end
global inf_copy_match
global inf_copy_match_end
global inf_err

extern adler32_update
extern len_base
extern len_extra
extern dist_base
extern dist_extra

section .bss
align 64
inf_in:         resq 1
inf_in_end:     resq 1
inf_acc:        resq 1
inf_cnt:        resq 1
inf_out:        resq 1
inf_out_start:  resq 1
inf_err:        resd 1
inf_final:      resd 1
inf_lit_counts: resd 16
inf_dist_counts: resd 16
inf_lit_sym:    resd 288
inf_dist_sym:   resd 30
inf_lens:       resb 288
inf_idx:        resd 17
fx_len:         resd 1

section .text align=16

; Читает ESI бит из потока: EAX = значение, младший бит первым.
get_bits:
    xor     eax, eax
    xor     r8d, r8d
.gb_loop:
    test    esi, esi
    jz      .gb_done
    cmp     qword [inf_cnt], 0
    jne     .gb_have
    mov     rdx, [inf_in]
    cmp     rdx, [inf_in_end]
    jae     .gb_short
    movzx   ecx, byte [rdx]
    inc     rdx
    mov     [inf_in], rdx
    mov     [inf_acc], rcx
    mov     qword [inf_cnt], 8
    jmp     .gb_have
.gb_short:
    mov     dword [inf_err], 4
.gb_have:
    mov     rdx, [inf_acc]
    and     rdx, 1
    mov     rcx, r8
    shl     rdx, cl
    or      rax, rdx
    shr     qword [inf_acc], 1
    dec     qword [inf_cnt]
    inc     r8d
    dec     esi
    jmp     .gb_loop
.gb_done:
    ret
get_bits_end:

; Каноническое декодирование по счётчикам длин: бит за битом, как в puff.
huff_decode:
    push    r12
    xor     r12d, r12d               ; код
    xor     r9d, r9d                 ; первый код этой длины
    xor     r10d, r10d               ; индекс в массиве символов
    mov     r11d, 1                  ; длина
.hd_loop:
    cmp     dword [inf_err], 0
    jne     .hd_err
    push    rdi
    push    rsi
    mov     esi, 1
    call    get_bits
    pop     rsi
    pop     rdi
    shl     r12d, 1
    or      r12d, eax
    mov     eax, [rdi + r11 * 4]
    mov     ecx, r12d
    sub     ecx, r9d
    cmp     ecx, eax
    jb      .hd_found
    add     r10d, eax
    add     r9d, eax
    shl     r9d, 1
    inc     r11d
    cmp     r11d, 15
    jbe     .hd_loop
    mov     dword [inf_err], 5
.hd_err:
    xor     eax, eax
    pop     r12
    ret
.hd_found:
    mov     eax, r10d
    add     eax, ecx
    mov     eax, [rsi + rax * 4]
    pop     r12
    ret
huff_decode_end:

; Таблицы фиксированного блока: длины литералов 0..287 по RFC 1951. Символы
; 286 и 287 получают восьмибитные коды 0xC6 и 0xC7: без них канонические коды
; литералов 144..255 съезжают на четыре. Сами символы в корректных потоках не
; встречаются и отвергаются в inflate как неверный код.
; Расстояния — тридцать пятибитных кодов.
inf_fixed_tables:
    xor     r8d, r8d
.ft_lens:
    cmp     r8d, 144
    jb      .ft_l8
    cmp     r8d, 256
    jb      .ft_l9
    cmp     r8d, 280
    jb      .ft_l7
    jmp     .ft_l8b
.ft_l8:
    mov     byte [inf_lens + r8], 8
    jmp     .ft_next
.ft_l9:
    mov     byte [inf_lens + r8], 9
    jmp     .ft_next
.ft_l7:
    mov     byte [inf_lens + r8], 7
    jmp     .ft_next
.ft_l8b:
    mov     byte [inf_lens + r8], 8
.ft_next:
    inc     r8d
    cmp     r8d, 288
    jb      .ft_lens

    lea     rdi, [inf_lit_counts]
    xor     eax, eax
    mov     ecx, 16
.ft_zero_lit:
    mov     [rdi], eax
    add     rdi, 4
    dec     ecx
    jnz     .ft_zero_lit

    xor     r8d, r8d
.ft_count:
    movzx   eax, byte [inf_lens + r8]
    inc     dword [inf_lit_counts + rax * 4]
    inc     r8d
    cmp     r8d, 288
    jb      .ft_count

    xor     eax, eax
    mov     r11d, 1
.ft_index:
    mov     [inf_idx + r11 * 4], eax
    add     eax, [inf_lit_counts + r11 * 4]
    inc     r11d
    cmp     r11d, 16
    jbe     .ft_index

    xor     r8d, r8d
.ft_place:
    movzx   eax, byte [inf_lens + r8]
    mov     ecx, [inf_idx + rax * 4]
    mov     [inf_lit_sym + rcx * 4], r8d
    inc     ecx
    mov     [inf_idx + rax * 4], ecx
    inc     r8d
    cmp     r8d, 288
    jb      .ft_place

    lea     rdi, [inf_dist_counts]
    xor     eax, eax
    mov     ecx, 16
.ft_zero_dist:
    mov     [rdi], eax
    add     rdi, 4
    dec     ecx
    jnz     .ft_zero_dist

    mov     dword [inf_dist_counts + 5 * 4], 30
    xor     r8d, r8d
.ft_dist:
    mov     [inf_dist_sym + r8 * 4], r8d
    inc     r8d
    cmp     r8d, 30
    jb      .ft_dist
    ret
inf_fixed_tables_end:

; Блок «как есть»: выравнивание к границе байта, LEN, NLEN, LEN байт данных.
inf_stored:
    mov     rcx, [inf_cnt]
    and     rcx, 7
    shr     qword [inf_acc], cl
    sub     qword [inf_cnt], rcx
    mov     esi, 16
    call    get_bits
    mov     r9d, eax                ; LEN: get_bits не трогает r9
    mov     esi, 16
    call    get_bits
    cmp     dword [inf_err], 0
    jne     .is_done
    xor     eax, 0xFFFF             ; NLEN — поле в 16 бит, инверсия в пределах слова
    cmp     r9d, eax
    jne     .is_nlen
    mov     edi, r9d
.is_copy:
    test    edi, edi
    jz      .is_done
    cmp     dword [inf_err], 0
    jne     .is_done
    mov     esi, 8
    call    get_bits
    mov     rdx, [inf_out]
    mov     [rdx], al
    inc     qword [inf_out]
    dec     edi
    jmp     .is_copy
.is_done:
    ret
.is_nlen:
    mov     dword [inf_err], 3
    ret
inf_stored_end:

; Копирование совпадения:EDI = длина, ESI = расстояние. Побайтово, поэтому
; перекрытие источника и вывода работает само.
inf_copy_match:
    mov     rax, [inf_out]
    sub     rax, rsi
    cmp     rax, [inf_out_start]
    jb      .cm_far
    mov     ecx, edi
.cm_loop:
    test    ecx, ecx
    jz      .cm_done
    movzx   edx, byte [rax]
    mov     r8, [inf_out]
    mov     [r8], dl
    inc     qword [inf_out]
    inc     rax
    dec     ecx
    jmp     .cm_loop
.cm_done:
    ret
.cm_far:
    mov     dword [inf_err], 6
    ret
inf_copy_match_end:

; Разжатие целиком: заголовок zlib, блоки, трейлер Adler-32.
inflate:
    push    r15
    mov     [inf_in], rdi
    mov     rax, rdi
    add     rax, rsi
    mov     [inf_in_end], rax
    mov     qword [inf_acc], 0
    mov     qword [inf_cnt], 0
    mov     dword [inf_err], 0
    mov     [inf_out], rdx
    mov     [inf_out_start], rdx
    mov     r15, rdx
    cmp     rsi, 2
    jb      .if_hdr_err
    movzx   ecx, byte [rdi]         ; CMF
    movzx   eax, byte [rdi + 1]     ; FLG
    mov     r9d, ecx
    and     r9d, 0xF
    cmp     r9d, 8
    jne     .if_hdr_err
    mov     r9d, ecx
    shr     r9d, 4
    cmp     r9d, 7
    ja      .if_hdr_err
    test    eax, 0x20               ; FDICT
    jnz     .if_hdr_err
    shl     ecx, 8
    or      ecx, eax
    mov     eax, ecx
    xor     edx, edx
    mov     r9d, 31
    div     r9d
    test    edx, edx
    jnz     .if_hdr_err
    add     qword [inf_in], 2
.if_block:
    mov     esi, 1
    call    get_bits
    mov     [inf_final], eax
    mov     esi, 2
    call    get_bits
    cmp     eax, 0
    je      .if_stored
    cmp     eax, 1
    je      .if_fixed
    cmp     eax, 2
    je      .if_dyn
    jmp     .if_btype3
.if_stored:
    call    inf_stored
    jmp     .if_next
.if_fixed:
    call    inf_fixed_tables
.if_sym:
    cmp     dword [inf_err], 0
    jne     .if_bad
    lea     rdi, [inf_lit_counts]
    lea     rsi, [inf_lit_sym]
    call    huff_decode
    cmp     eax, 256
    je      .if_next
    jb      .if_lit
    cmp     eax, 286
    jae     .if_lit_bad
    sub     eax, 257
    mov     r9d, eax                ; индекс символа длины
    movzx   esi, byte [len_extra + r9]
    call    get_bits
    movzx   edx, word [len_base + r9 * 2]
    add     eax, edx
    mov     [fx_len], eax
    lea     rdi, [inf_dist_counts]
    lea     rsi, [inf_dist_sym]
    call    huff_decode
    mov     r9d, [dist_base + rax * 4]
    movzx   esi, byte [dist_extra + rax]
    call    get_bits
    add     eax, r9d
    mov     esi, eax
    mov     edi, [fx_len]
    call    inf_copy_match
    jmp     .if_sym
.if_lit:
    mov     rdx, [inf_out]
    mov     [rdx], al
    inc     qword [inf_out]
    jmp     .if_sym
.if_dyn:
    mov     dword [inf_err], 8
    jmp     .if_bad
.if_lit_bad:
    mov     dword [inf_err], 5
    jmp     .if_bad
.if_btype3:
    mov     dword [inf_err], 2
    jmp     .if_bad
.if_next:
    cmp     dword [inf_err], 0
    jne     .if_bad
    cmp     dword [inf_final], 0
    je      .if_block
    ; выравнивание к байту и чтение трейлера Adler-32, старшим байтом первым
    mov     rcx, [inf_cnt]
    and     rcx, 7
    shr     qword [inf_acc], cl
    sub     qword [inf_cnt], rcx
    mov     edi, 1
    mov     rsi, r15
    xor     edx, edx
    mov     rcx, [inf_out]
    sub     rcx, r15
    call    adler32_update
    push    rax
    xor     r9d, r9d
    mov     r10d, 4
.if_adler:
    mov     esi, 8
    call    get_bits
    shl     r9d, 8
    or      r9d, eax
    dec     r10d
    jnz     .if_adler
    pop     rax
    cmp     dword [inf_err], 0
    jne     .if_bad
    cmp     eax, r9d
    jne     .if_adler_bad
    mov     rax, [inf_out]
    sub     rax, r15
    pop     r15
    ret
.if_adler_bad:
    mov     dword [inf_err], 7
.if_bad:
    mov     rax, -1
    pop     r15
    ret
.if_hdr_err:
    mov     dword [inf_err], 1
    jmp     .if_bad
inflate_end:
