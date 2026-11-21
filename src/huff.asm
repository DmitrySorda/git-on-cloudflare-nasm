; Динамический Хаффман для packfile: кодовые длины по частотам, канонические коды,
; заголовок блока с кодом длин, вывод символов. Если динамический блок выходит
; не меньше фиксированного, вызывается прежний deflate_fixed.
;
; Контракты:
;   lz_tokenize:   RDI = данные, RSI = длина, RDX = массив токенов (u32).
;                  RAX = число токенов. Литерал — значение 0..255,
;                  совпадение — 0x80000000 | (длина << 16) | расстояние.
;   huff_lengths:  RDI = частоты (u32), ESI = число символов, EDX = предел бит,
;                  RCX = длины (байты). RAX = максимальная длина.
;                  Если дерево глубже предела, частоты сжимаются вдвое и дерево
;                  строится заново — длины всегда не больше предела.
;   huff_codes:    RDI = длины (байты), ESI = число символов, RDX = коды (u32),
;                  RCX = рабочий массив (u32 на 32 значения).
;   count_tokens:  RDI = токены, ESI = число токенов; заполняет частоты и extra_bits.
;   deflate_dyn:   RDI = данные, RSI = длина, RDX = буфер. RAX = число байт.

default rel

global lz_tokenize
global lz_tokenize_end
global huff_lengths
global huff_lengths_end
global huff_codes
global huff_codes_end
global count_tokens
global count_tokens_end
global deflate_dyn
global deflate_dyn_end
global deflate_dyn_lim
global deflate_dyn_lim_end
global deflate_multi
global deflate_multi_end
global emit_block
global huff_pick_min
global huff_pick_min_end
global build_clc
global cost_fixed
global cost_dynamic
global emit_dynamic
global hlit
global hdist
global hclen
global tok_count

extern put_bits
extern put_huff
extern put_literal
extern chain_find
extern chain_insert
extern chain_reset
extern best_len
extern best_dist
extern deflate_fixed
extern adler32_update
extern len_base
extern len_extra
extern dist_base
extern dist_extra

%define TOK_MAX   262144
%define LIT_N     286
%define DIST_N    30
%define CLC_N     19
%define MAX_BITS  15
%define CLC_BITS  7

section .bss
align 64
tok_buf:   resd TOK_MAX
freq_lit:  resd LIT_N
freq_dist: resd DIST_N
lens_lit:  resb LIT_N
lens_dist: resb DIST_N
lens_clc:  resb CLC_N
code_lit:  resd LIT_N
code_dist: resd DIST_N
code_clc:  resd CLC_N
nfreq:     resd 1024
parent:    resd 1024
order:     resd 320
order2:    resd 320
bl_count:  resd 40
next_code: resd 40
cl_freq:   resd CLC_N
n_syms:    resd 1
node_base: resd 1
nmade:     resd 1
mia:       resd 1
mib:       resd 1
need:      resd 1
maxd:      resd 1
extra_bits: resd 1
tok_count: resd 1
emit_i:    resd 1
emit_len:  resd 1
emit_dist: resd 1
emit_idx:  resd 1
huff_data: resq 1
huff_len:  resq 1
hlit:      resd 1
hdist:     resd 1
hclen:     resd 1
cost_fix:  resd 1
huff_out_start: resq 1
blk_final:     resd 1
blk_limit:     resd 1
blk_size:      resd 1
saved_len2:    resd 1
saved_dist2:   resd 1

section .rodata align=16
cl_order:  db 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15

section .text align=16

lz_tokenize:
    push    rdi
    push    rsi
    push    rdx
    call    chain_reset
    pop     rdx
    pop     rsi
    pop     rdi
    xor     ecx, ecx
    jmp     lz_token_body
lz_tokenize_end:

; Тело токенизации без сброса цепочек: нужно для блоков после первого.
lz_token_body:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    mov     rbx, rdi               ; начало всех данных
    mov     rbp, rsi               ; конец блока (абсолютная позиция)
    mov     r12, rdx               ; массив токенов
    mov     r15d, ecx              ; начало блока
    xor     r13d, r13d
.lzt_loop:
    cmp     r15, rbp
    jae     .lzt_done
    mov     rax, rbp
    sub     rax, r15
    cmp     rax, 3
    jb      .lzt_literal
    mov     rdi, r15
    call    chain_find
    mov     eax, [best_len]
    cmp     eax, 3
    jb      .lzt_lit_ins
    mov     edx, eax
    cmp     edx, 258
    jae     .lzt_match
    mov     rax, rbp
    sub     rax, r15
    cmp     rax, 4
    jb      .lzt_match
    mov     eax, [best_dist]
    mov     [saved_dist2], eax
    mov     [saved_len2], edx
    mov     rdi, r15
    inc     rdi
    call    chain_find
    mov     eax, [best_len]
    mov     edx, [saved_len2]
    mov     ecx, [saved_dist2]
    mov     [best_len], edx
    mov     [best_dist], ecx
    cmp     eax, edx
    ja      .lzt_lit_ins
.lzt_match:
    mov     rdi, r15
    call    chain_insert
    mov     eax, [best_len]
    mov     ecx, [best_dist]
    shl     eax, 16
    or      eax, ecx
    or      eax, 0x80000000
    mov     [r12 + r13 * 4], eax
    inc     r13d
    mov     r8, 1
.lzt_fill:
    mov     eax, [best_len]
    cmp     r8, rax
    jae     .lzt_fill_done
    mov     rdi, r15
    add     rdi, r8
    mov     rax, rbp
    sub     rax, rdi
    cmp     rax, 3
    jb      .lzt_fill_done
    call    chain_insert
    inc     r8
    jmp     .lzt_fill
.lzt_fill_done:
    mov     eax, [best_len]
    add     r15, rax
    jmp     .lzt_loop
.lzt_lit_ins:
    mov     rdi, r15
    call    chain_insert
.lzt_literal:
    movzx   eax, byte [rbx + r15]
    mov     [r12 + r13 * 4], eax
    inc     r13d
    inc     r15
    jmp     .lzt_loop
.lzt_done:
    mov     eax, r13d
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
global lz_token_body
global lz_token_body_end
lz_token_body_end:

count_tokens:
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    mov     r12, rdi
    mov     r13d, esi
    lea     rdi, [freq_lit]
    xor     eax, eax
    mov     ecx, LIT_N
.ct_clear_lit:
    mov     [rdi], eax
    add     rdi, 4
    dec     ecx
    jnz     .ct_clear_lit
    lea     rdi, [freq_dist]
    mov     ecx, DIST_N
.ct_clear_dist:
    mov     [rdi], eax
    add     rdi, 4
    dec     ecx
    jnz     .ct_clear_dist
    mov     dword [extra_bits], 0
    xor     r14d, r14d
.ct_loop:
    cmp     r14d, r13d
    jae     .ct_done
    mov     eax, [r12 + r14 * 4]
    test    eax, 0x80000000
    jnz     .ct_match
    lea     rdi, [freq_lit]
    inc     dword [rdi + rax * 4]
    jmp     .ct_next
.ct_match:
    mov     ecx, eax
    shr     ecx, 16
    and     ecx, 0x7FFF
    and     eax, 0xFFFF
    lea     r8, [len_base]
    xor     edx, edx
.ct_len:
    movzx   r9d, word [r8 + rdx * 2]
    cmp     r9d, ecx
    ja      .ct_len_done
    inc     edx
    cmp     edx, 29
    jb      .ct_len
.ct_len_done:
    dec     edx
    lea     rdi, [freq_lit]
    lea     r9d, [rdx + 257]
    inc     dword [rdi + r9 * 4]
    lea     r8, [len_extra]
    movzx   r9d, byte [r8 + rdx]
    add     [extra_bits], r9d
    lea     r8, [dist_base]
    xor     edx, edx
.ct_dist:
    mov     r9d, [r8 + rdx * 4]
    cmp     r9d, eax
    ja      .ct_dist_done
    inc     edx
    cmp     edx, 30
    jb      .ct_dist
.ct_dist_done:
    dec     edx
    lea     rdi, [freq_dist]
    inc     dword [rdi + rdx * 4]
    lea     r8, [dist_extra]
    movzx   r9d, byte [r8 + rdx]
    add     [extra_bits], r9d
.ct_next:
    inc     r14d
    jmp     .ct_loop
.ct_done:
    inc     dword [freq_lit + 256 * 4]
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret
count_tokens_end:

huff_lengths:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    mov     r12, rdi               ; частоты
    mov     r13d, esi              ; число символов
    mov     r14d, edx              ; предел бит
    mov     r15, rcx               ; длины
    mov     [node_base], r13d
    xor     ecx, ecx
    xor     r8d, r8d
.hl_copy:
    cmp     ecx, r13d
    jae     .hl_copied
    mov     eax, [r12 + rcx * 4]
    mov     [nfreq + rcx * 4], eax
    test    eax, eax
    jz      .hl_cnext
    inc     r8d
.hl_cnext:
    inc     ecx
    jmp     .hl_copy
.hl_copied:
.hl_ensure:
    cmp     r8d, 2
    jae     .hl_build
    xor     ecx, ecx
.hl_zero_scan:
    cmp     ecx, r13d
    jae     .hl_build
    cmp     dword [nfreq + rcx * 4], 0
    jne     .hl_zs_next
    mov     dword [nfreq + rcx * 4], 1
    inc     r8d
    jmp     .hl_ensure
.hl_zs_next:
    inc     ecx
    jmp     .hl_zero_scan
.hl_build:
    xor     ecx, ecx
    xor     edx, edx
.hl_gather:
    cmp     ecx, r13d
    jae     .hl_gathered
    cmp     dword [nfreq + rcx * 4], 0
    je      .hl_gnext
    mov     [order + rdx * 4], ecx
    inc     edx
.hl_gnext:
    inc     ecx
    jmp     .hl_gather
.hl_gathered:
    mov     [n_syms], edx
    mov     dword [nmade], 0
    mov     r8d, 1
.hl_sort_outer:
    cmp     r8d, edx
    jae     .hl_sorted
    mov     r9d, [order + r8 * 4]
    mov     r10d, r8d
.hl_sort_inner:
    test    r10d, r10d
    jz      .hl_sort_place
    mov     eax, [order + r10 * 4 - 4]
    mov     ecx, [nfreq + rax * 4]
    mov     r11d, [nfreq + r9 * 4]
    cmp     ecx, r11d
    jbe     .hl_sort_place
    mov     [order + r10 * 4], eax
    dec     r10d
    jmp     .hl_sort_inner
.hl_sort_place:
    mov     [order + r10 * 4], r9d
    inc     r8d
    jmp     .hl_sort_outer
.hl_sorted:
    xor     ecx, ecx
.hl_ip:
    cmp     ecx, 1024
    jae     .hl_ip_done
    mov     dword [parent + rcx * 4], -1
    inc     ecx
    jmp     .hl_ip
.hl_ip_done:
    mov     dword [mia], 0
    mov     dword [mib], 0
    mov     eax, [n_syms]
    dec     eax
    mov     [need], eax
.hl_merge:
    cmp     dword [need], 0
    jle     .hl_merged
    call    huff_pick_min
    mov     ebx, eax
    call    huff_pick_min
    mov     ebp, eax
    mov     eax, [node_base]
    add     eax, [nmade]
    mov     ecx, [nfreq + rbx * 4]
    add     ecx, [nfreq + rbp * 4]
    mov     [nfreq + rax * 4], ecx
    mov     [parent + rbx * 4], eax
    mov     [parent + rbp * 4], eax
    inc     dword [nmade]
    dec     dword [need]
    jmp     .hl_merge
.hl_merged:
    xor     ecx, ecx
.hl_depth:
    cmp     ecx, r13d
    jae     .hl_depth_done
    mov     byte [r15 + rcx], 0
    cmp     dword [nfreq + rcx * 4], 0
    je      .hl_dnext
    mov     eax, ecx
    xor     edx, edx
.hl_walk:
    mov     r8d, [parent + rax * 4]
    cmp     r8d, -1
    je      .hl_walk_done
    inc     edx
    mov     eax, r8d
    jmp     .hl_walk
.hl_walk_done:
    mov     [r15 + rcx], dl
.hl_dnext:
    inc     ecx
    jmp     .hl_depth
.hl_depth_done:
    mov     dword [maxd], 0
    xor     ecx, ecx
.hl_max:
    cmp     ecx, r13d
    jae     .hl_max_done
    movzx   eax, byte [r15 + rcx]
    cmp     eax, [maxd]
    jbe     .hl_mnext
    mov     [maxd], eax
.hl_mnext:
    inc     ecx
    jmp     .hl_max
.hl_max_done:
    mov     eax, [maxd]
    cmp     eax, r14d
    jbe     .hl_ret
    ; дерево глубже предела: сжимаем частоты вдвое и строим заново
    xor     ecx, ecx
.hl_scale:
    cmp     ecx, r13d
    jae     .hl_build
    mov     eax, [nfreq + rcx * 4]
    cmp     eax, 1
    jbe     .hl_snext
    shr     eax, 1
    mov     [nfreq + rcx * 4], eax
.hl_snext:
    inc     ecx
    jmp     .hl_scale
.hl_ret:
    mov     eax, [maxd]
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
huff_lengths_end:

; Выбор наименьшего из двух очередей. EAX = номер узла.
huff_pick_min:
    mov     eax, [mia]
    cmp     eax, [n_syms]
    jae     .hpm_leaf_none
    mov     ecx, [order + rax * 4]
    mov     edx, [nfreq + rcx * 4]
    jmp     .hpm_leaf_have
.hpm_leaf_none:
    mov     edx, -1
.hpm_leaf_have:
    mov     r8d, [mib]
    cmp     r8d, [nmade]
    jae     .hpm_node_none
    mov     eax, [node_base]
    add     eax, r8d
    mov     r11d, [nfreq + rax * 4]
    jmp     .hpm_node_have
.hpm_node_none:
    mov     r11d, -1
.hpm_node_have:
    cmp     edx, r11d
    ja      .hpm_take_node
    mov     eax, [mia]
    mov     ecx, [order + rax * 4]
    inc     eax
    mov     [mia], eax
    mov     eax, ecx
    ret
.hpm_take_node:
    mov     r8d, [mib]
    mov     eax, [node_base]
    add     eax, r8d
    inc     r8d
    mov     [mib], r8d
    ret
huff_pick_min_end:

; --- канонические коды ---
huff_codes:
    push    rbx
    push    r12
    push    r13
    push    r14
    mov     r12, rdi               ; длины
    mov     r13d, esi              ; число символов
    mov     r14, rdx               ; коды
    mov     rbx, rcx               ; bl_count
    xor     ecx, ecx
.hc_zero:
    cmp     ecx, 40
    jae     .hc_count
    mov     dword [rbx + rcx * 4], 0
    inc     ecx
    jmp     .hc_zero
.hc_count:
    xor     ecx, ecx
.hc_count_loop:
    cmp     ecx, r13d
    jae     .hc_next_code
    movzx   eax, byte [r12 + rcx]
    test    eax, eax
    jz      .hc_cn
    inc     dword [rbx + rax * 4]
.hc_cn:
    inc     ecx
    jmp     .hc_count_loop
.hc_next_code:
    xor     eax, eax               ; код
    mov     dword [next_code], 0
    mov     ecx, 1
.hc_nc_loop:
    cmp     ecx, 32
    jae     .hc_assign
    mov     edx, [rbx + rcx * 4 - 4]
    add     eax, edx
    shl     eax, 1
    mov     [next_code + rcx * 4], eax
    inc     ecx
    jmp     .hc_nc_loop
.hc_assign:
    xor     ecx, ecx
.hc_assign_loop:
    cmp     ecx, r13d
    jae     .hc_done
    movzx   eax, byte [r12 + rcx]
    test    eax, eax
    jz      .hc_an
    mov     edx, [next_code + rax * 4]
    mov     [r14 + rcx * 4], edx
    inc     dword [next_code + rax * 4]
.hc_an:
    inc     ecx
    jmp     .hc_assign_loop
.hc_done:
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret
huff_codes_end:

; --- таблица кода длин ---
build_clc:
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    ; hlit: последний ненулевой, не меньше 256
    mov     ecx, 285
.bc_hlit:
    cmp     ecx, 256
    jbe     .bc_hlit_done
    cmp     byte [lens_lit + rcx], 0
    jne     .bc_hlit_done
    dec     ecx
    jmp     .bc_hlit
.bc_hlit_done:
    mov     [hlit], ecx
    ; hdist: последний ненулевой
    mov     ecx, 29
.bc_hdist:
    test    ecx, ecx
    jz      .bc_hdist_done
    cmp     byte [lens_dist + rcx], 0
    jne     .bc_hdist_done
    dec     ecx
    jmp     .bc_hdist
.bc_hdist_done:
    mov     [hdist], ecx
    ; частоты значений длин
    xor     eax, eax
    xor     ecx, ecx
.bc_zero:
    cmp     ecx, CLC_N
    jae     .bc_count_lit
    mov     [cl_freq + rcx * 4], eax
    inc     ecx
    jmp     .bc_zero
.bc_count_lit:
    xor     ecx, ecx
.bc_cl_loop:
    cmp     ecx, [hlit]
    ja      .bc_cl_done
    movzx   eax, byte [lens_lit + rcx]
    inc     dword [cl_freq + rax * 4]
    inc     ecx
    jmp     .bc_cl_loop
.bc_cl_done:
    xor     ecx, ecx
.bc_cd_loop:
    cmp     ecx, [hdist]
    ja      .bc_cd_done
    movzx   eax, byte [lens_dist + rcx]
    inc     dword [cl_freq + rax * 4]
    inc     ecx
    jmp     .bc_cd_loop
.bc_cd_done:
    lea     rdi, [cl_freq]
    mov     esi, CLC_N
    mov     edx, CLC_BITS
    lea     rcx, [lens_clc]
    call    huff_lengths
    lea     rdi, [lens_clc]
    mov     esi, CLC_N
    lea     rdx, [code_clc]
    lea     rcx, [bl_count]
    call    huff_codes
    ; hclen: последний используемый в порядке cl_order, минимум 4
    mov     ecx, 18
.bc_hclen:
    cmp     ecx, 3
    jbe     .bc_hclen_done
    movzx   eax, byte [cl_order + rcx]
    cmp     byte [lens_clc + rax], 0
    jne     .bc_hclen_done
    dec     ecx
    jmp     .bc_hclen
.bc_hclen_done:
    inc     ecx
    mov     [hclen], ecx
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret

; --- стоимость фиксированного блока в битах ---
cost_fixed:
    push    rbx
    push    r12
    push    r13
    push    r14
    xor     r12d, r12d
    xor     ecx, ecx
.cf_lit:
    cmp     ecx, LIT_N
    jae     .cf_dist
    mov     eax, [freq_lit + rcx * 4]
    test    eax, eax
    jz      .cf_lnext
    mov     edx, 8
    cmp     ecx, 143
    jbe     .cf_len_ok
    mov     edx, 9
    cmp     ecx, 255
    jbe     .cf_len_ok
    mov     edx, 7
    cmp     ecx, 279
    jbe     .cf_len_ok
    mov     edx, 8
.cf_len_ok:
    cmp     ecx, 257
    jb      .cf_add
    lea     r8, [len_extra]
    mov     r9d, ecx
    sub     r9d, 257
    movzx   r11d, byte [r8 + r9]
    add     edx, r11d
.cf_add:
    imul    eax, edx
    add     r12d, eax
.cf_lnext:
    inc     ecx
    jmp     .cf_lit
.cf_dist:
    xor     ecx, ecx
.cf_dloop:
    cmp     ecx, DIST_N
    jae     .cf_done
    mov     eax, [freq_dist + rcx * 4]
    test    eax, eax
    jz      .cf_dnext
    lea     r8, [dist_extra]
    movzx   edx, byte [r8 + rcx]
    add     edx, 5
    imul    eax, edx
    add     r12d, eax
.cf_dnext:
    inc     ecx
    jmp     .cf_dloop
.cf_done:
    add     r12d, 3
    mov     eax, r12d
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret

; --- стоимость динамического блока в битах ---
cost_dynamic:
    push    rbx
    push    r12
    push    r13
    push    r14
    xor     r12d, r12d
    mov     eax, [hclen]
    imul    eax, eax, 3
    add     eax, 17
    add     r12d, eax
    xor     ecx, ecx
.cdl_lit:
    cmp     ecx, [hlit]
    ja      .cdl_dist
    movzx   eax, byte [lens_lit + rcx]
    movzx   edx, byte [lens_clc + rax]
    add     r12d, edx
    inc     ecx
    jmp     .cdl_lit
.cdl_dist:
    xor     ecx, ecx
.cdl_dloop:
    cmp     ecx, [hdist]
    ja      .cdl_data
    movzx   eax, byte [lens_dist + rcx]
    movzx   edx, byte [lens_clc + rax]
    add     r12d, edx
    inc     ecx
    jmp     .cdl_dloop
.cdl_data:
    xor     ecx, ecx
.cdl_sym:
    cmp     ecx, LIT_N
    jae     .cdl_dsym
    mov     eax, [freq_lit + rcx * 4]
    test    eax, eax
    jz      .cdl_snext
    movzx   edx, byte [lens_lit + rcx]
    cmp     ecx, 257
    jb      .cdl_sadd
    lea     r8, [len_extra]
    mov     r9d, ecx
    sub     r9d, 257
    movzx   r11d, byte [r8 + r9]
    add     edx, r11d
.cdl_sadd:
    imul    eax, edx
    add     r12d, eax
.cdl_snext:
    inc     ecx
    jmp     .cdl_sym
.cdl_dsym:
    xor     ecx, ecx
.cdl_dl:
    cmp     ecx, DIST_N
    jae     .cdl_done
    mov     eax, [freq_dist + rcx * 4]
    test    eax, eax
    jz      .cdl_dnext
    movzx   edx, byte [lens_dist + rcx]
    lea     r8, [dist_extra]
    movzx   r11d, byte [r8 + rcx]
    add     edx, r11d
    imul    eax, edx
    add     r12d, eax
.cdl_dnext:
    inc     ecx
    jmp     .cdl_dl
.cdl_done:
    mov     eax, r12d
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret

; --- вывод динамического блока ---
emit_dynamic:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    mov     [huff_data], rdi
    mov     [huff_len], rsi
    mov     r12, rdx
    mov     [huff_out_start], rdx
    xor     r13, r13
    xor     r14, r14
    mov     byte [r12], 0x78
    mov     byte [r12 + 1], 0x01
    add     r12, 2
    mov     eax, 1
    mov     [blk_final], eax
    call    emit_block
    ; остаток бит — в последний байт, это конец потока
    test    r14, r14
    jz      .ed_no_pad
    mov     [r12], r13b
    inc     r12
.ed_no_pad:
    ; трейлер zlib
    mov     edi, 1
    mov     rsi, [huff_data]
    xor     edx, edx
    mov     rcx, [huff_len]
    call    adler32_update
    bswap   eax
    mov     [r12], eax
    add     r12, 4
    mov     rax, r12
    sub     rax, [huff_out_start]
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret

; Вывод одного блока без заголовка zlib и без трейлера.
; Вход: blk_final — последний ли блок; r12 = вывод, r13/r14 — битовое состояние.
; Меняет rax, rcx, rdx, rsi, rdi, r8, r9, r10, r11.
emit_block:
    mov     edi, [blk_final]
    mov     esi, 1
    call    put_bits
    mov     edi, 2
    mov     esi, 2
    call    put_bits
    mov     edi, [hlit]
    sub     edi, 256               ; HLIT: число кодов минус 257
    mov     esi, 5
    call    put_bits
    mov     edi, [hdist]
    mov     esi, 5
    call    put_bits
    mov     edi, [hclen]
    sub     edi, 4
    mov     esi, 4
    call    put_bits
    mov     dword [emit_i], 0
.ed_clc:
    mov     eax, [emit_i]
    cmp     eax, [hclen]
    jae     .ed_lens
    movzx   ecx, byte [cl_order + rax]
    movzx   edi, byte [lens_clc + rcx]
    mov     esi, 3
    call    put_bits
    inc     dword [emit_i]
    jmp     .ed_clc
.ed_lens:
    mov     dword [emit_i], 0
.ed_llen:
    mov     eax, [emit_i]
    cmp     eax, [hlit]
    ja      .ed_ldist
    movzx   ecx, byte [lens_lit + rax]
    mov     edi, [code_clc + rcx * 4]
    movzx   esi, byte [lens_clc + rcx]
    call    put_huff
    inc     dword [emit_i]
    jmp     .ed_llen
.ed_ldist:
    mov     dword [emit_i], 0
.ed_dlen:
    mov     eax, [emit_i]
    cmp     eax, [hdist]
    ja      .ed_tok_start
    movzx   ecx, byte [lens_dist + rax]
    mov     edi, [code_clc + rcx * 4]
    movzx   esi, byte [lens_clc + rcx]
    call    put_huff
    inc     dword [emit_i]
    jmp     .ed_dlen
.ed_tok_start:
    mov     dword [emit_i], 0
.ed_tok:
    mov     eax, [emit_i]
    cmp     eax, [tok_count]
    jae     .ed_eob
    mov     eax, [tok_buf + rax * 4]
    test    eax, 0x80000000
    jnz     .ed_match
    mov     ecx, eax
    mov     edi, [code_lit + rcx * 4]
    movzx   esi, byte [lens_lit + rcx]
    call    put_huff
    inc     dword [emit_i]
    jmp     .ed_tok
.ed_match:
    mov     ecx, eax
    shr     ecx, 16
    and     ecx, 0x7FFF
    and     eax, 0xFFFF
    mov     [emit_len], ecx
    mov     [emit_dist], eax
    lea     r8, [len_base]
    xor     edx, edx
.ed_ml:
    movzx   r9d, word [r8 + rdx * 2]
    cmp     r9d, ecx
    ja      .ed_ml_done
    inc     edx
    cmp     edx, 29
    jb      .ed_ml
.ed_ml_done:
    dec     edx
    mov     [emit_idx], edx
    lea     r9d, [rdx + 257]
    mov     edi, [code_lit + r9 * 4]
    movzx   esi, byte [lens_lit + r9]
    call    put_huff
    mov     edx, [emit_idx]
    lea     r8, [len_extra]
    movzx   esi, byte [r8 + rdx]
    test    esi, esi
    jz      .ed_dist_code
    lea     r8, [len_base]
    movzx   eax, word [r8 + rdx * 2]
    mov     edi, [emit_len]
    sub     edi, eax
    call    put_bits
.ed_dist_code:
    mov     eax, [emit_dist]
    lea     r8, [dist_base]
    xor     edx, edx
.ed_md:
    mov     r9d, [r8 + rdx * 4]
    cmp     r9d, eax
    ja      .ed_md_done
    inc     edx
    cmp     edx, 30
    jb      .ed_md
.ed_md_done:
    dec     edx
    mov     [emit_idx], edx
    mov     edi, [code_dist + rdx * 4]
    movzx   esi, byte [lens_dist + rdx]
    call    put_huff
    mov     edx, [emit_idx]
    lea     r8, [dist_extra]
    movzx   esi, byte [r8 + rdx]
    test    esi, esi
    jz      .ed_next
    lea     r8, [dist_base]
    mov     eax, [r8 + rdx * 4]
    mov     edi, [emit_dist]
    sub     edi, eax
    call    put_bits
.ed_next:
    inc     dword [emit_i]
    jmp     .ed_tok
.ed_eob:
    mov     edi, [code_lit + 256 * 4]
    movzx   esi, byte [lens_lit + 256]
    call    put_huff
    ret

; Сжатие крупных данных: несколько динамических блоков по ECX байт.
; RDI = данные, RSI = длина, RDX = буфер, ECX = предел блока в байтах.
; RAX = число записанных байт. Трейлер zlib — общий, в конце.
deflate_multi:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    mov     rbx, rdi
    mov     rbp, rsi
    mov     r12, rdx
    mov     [blk_limit], ecx
    mov     [huff_out_start], rdx
    mov     [huff_data], rdi
    mov     [huff_len], rsi
    mov     byte [r12], 0x78
    mov     byte [r12 + 1], 0x01
    add     r12, 2
    xor     r13, r13
    xor     r14, r14
    call    chain_reset
    xor     r15, r15
    mov     dword [blk_final], 0
    test    rbp, rbp
    jnz     .dm_loop
    ; пустые данные: один последний блок с концом блока
    mov     edi, 1
    mov     esi, 1
    call    put_bits
    mov     edi, 1
    mov     esi, 2
    call    put_bits
    mov     edi, 256
    call    put_literal
    jmp     .dm_tail
.dm_loop:
    mov     rax, rbp
    sub     rax, r15
    jz      .dm_tail
    mov     ecx, [blk_limit]
    cmp     rax, rcx
    jbe     .dm_chunk
    mov     eax, ecx
.dm_chunk:
    mov     [blk_size], eax
    mov     ecx, r15d
    add     ecx, eax
    cmp     rcx, rbp
    jb      .dm_not_last
    mov     dword [blk_final], 1
.dm_not_last:
    mov     rdi, rbx
    mov     esi, r15d
    add     esi, [blk_size]        ; конец блока
    lea     rdx, [tok_buf]
    mov     ecx, r15d              ; начало блока
    call    lz_token_body
    mov     [tok_count], eax
    lea     rdi, [tok_buf]
    mov     esi, [tok_count]
    call    count_tokens
    lea     rdi, [freq_lit]
    mov     esi, LIT_N
    mov     edx, MAX_BITS
    lea     rcx, [lens_lit]
    call    huff_lengths
    lea     rdi, [lens_lit]
    mov     esi, LIT_N
    lea     rdx, [code_lit]
    lea     rcx, [bl_count]
    call    huff_codes
    lea     rdi, [freq_dist]
    mov     esi, DIST_N
    mov     edx, MAX_BITS
    lea     rcx, [lens_dist]
    call    huff_lengths
    lea     rdi, [lens_dist]
    mov     esi, DIST_N
    lea     rdx, [code_dist]
    lea     rcx, [bl_count]
    call    huff_codes
    call    build_clc
    mov     rdi, rbx
    add     rdi, r15
    mov     esi, [blk_size]
    mov     rdx, r12
    call    emit_block
    mov     eax, [blk_size]
    add     r15, rax
    jmp     .dm_loop
.dm_tail:
    test    r14, r14
    jz      .dm_adler
    mov     [r12], r13b
    inc     r12
.dm_adler:
    mov     edi, 1
    mov     rsi, [huff_data]
    xor     edx, edx
    mov     rcx, [huff_len]
    call    adler32_update
    bswap   eax
    mov     [r12], eax
    add     r12, 4
    mov     rax, r12
    sub     rax, [huff_out_start]
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
deflate_multi_end:

; --- выбор блока: динамический, если короче фиксированного ---
deflate_dyn:
    mov     ecx, TOK_MAX
    jmp     deflate_dyn_lim
deflate_dyn_end:

; RDI = данные, RSI = длина, RDX = буфер, ECX = предел блока в байтах.
deflate_dyn_lim:
    push    rbx
    push    rbp
    push    r12
    push    r13
    mov     rbx, rdi
    mov     rbp, rsi
    mov     r12, rdx
    mov     r13d, ecx
    test    rbp, rbp
    jz      .dd_fixed
    cmp     rbp, r13
    jbe     .dd_single
    ; крупные данные: несколько динамических блоков
    mov     rdi, rbx
    mov     rsi, rbp
    mov     rdx, r12
    mov     ecx, r13d
    call    deflate_multi
    jmp     .dd_ret
.dd_single:
    mov     rdi, rbx
    mov     rsi, rbp
    lea     rdx, [tok_buf]
    call    lz_tokenize
    mov     [tok_count], eax
    test    eax, eax
    jz      .dd_fixed
    lea     rdi, [tok_buf]
    mov     esi, [tok_count]
    call    count_tokens
    lea     rdi, [freq_lit]
    mov     esi, LIT_N
    mov     edx, MAX_BITS
    lea     rcx, [lens_lit]
    call    huff_lengths
    lea     rdi, [lens_lit]
    mov     esi, LIT_N
    lea     rdx, [code_lit]
    lea     rcx, [bl_count]
    call    huff_codes
    lea     rdi, [freq_dist]
    mov     esi, DIST_N
    mov     edx, MAX_BITS
    lea     rcx, [lens_dist]
    call    huff_lengths
    lea     rdi, [lens_dist]
    mov     esi, DIST_N
    lea     rdx, [code_dist]
    lea     rcx, [bl_count]
    call    huff_codes
    call    build_clc
    call    cost_fixed
    mov     [cost_fix], eax
    call    cost_dynamic
    cmp     eax, [cost_fix]
    jae     .dd_fixed
    mov     rdi, rbx
    mov     rsi, rbp
    mov     rdx, r12
    call    emit_dynamic
    jmp     .dd_ret
.dd_fixed:
    mov     rdi, rbx
    mov     rsi, rbp
    mov     rdx, r12
    call    deflate_fixed
.dd_ret:
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
deflate_dyn_lim_end: