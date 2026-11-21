; Пошаговая проверка конвейера динамического Хаффмана: печатает числа по стадиям.
; Запуск: huffstage 1|2|3|4 — сколько стадий выполнять.

default rel

global _start
extern lz_tokenize
extern count_tokens
extern huff_lengths
extern huff_codes
extern deflate_dyn
extern build_clc
extern cost_fixed
extern cost_dynamic
extern emit_dynamic
extern hlit
extern hdist
extern hclen
extern tok_count

%include "vectors.inc"

%define LIT_N 286
%define DIST_N 30

section .bss
out: resb 200000
num: resb 32
freq_lit: resd LIT_N
freq_dist: resd DIST_N
lens: resb 320
codes: resd 320
blc: resd 40

section .text
_start:
    mov     rax, [rsp + 16]        ; argv[1]
    xor     r13d, r13d
    test    rax, rax
    jz      .have_stage
    movzx   r13d, byte [rax]
    sub     r13d, '0'
.have_stage:
    mov     [stage], r13d

    ; выбор случая: argv[2] — номер записи таблицы
    lea     rbx, [huff_table]
    mov     rcx, [rsp + 24]
    test    rcx, rcx
    jz      .case_ok
    movzx   edx, byte [rcx]
    sub     edx, '0'
    shl     edx, 4
    add     rbx, rdx
.case_ok:
    ; стадия 1: токенизация
    mov     rdi, [rbx]
    mov     esi, [rbx + 8]
    lea     rdx, [out]
    call    lz_tokenize
    mov     r13, rax
    call    print_num

    cmp     dword [stage], 2
    jb      .exit
    ; стадия 2: частоты
    lea     rdi, [out]
    mov     esi, r13d
    call    count_tokens
    mov     r13d, [freq_lit + 121 * 4]
    call    print_num

    cmp     dword [stage], 3
    jb      .exit
    ; стадия 3: длины литералов
    lea     rdi, [freq_lit]
    mov     esi, LIT_N
    mov     edx, 15
    lea     rcx, [lens]
    call    huff_lengths
    mov     r13, rax
    call    print_num
    movzx   r13d, byte [lens + 121]
    call    print_num

    cmp     dword [stage], 4
    jb      .exit
    ; стадия 4: коды
    lea     rdi, [lens]
    mov     esi, LIT_N
    lea     rdx, [codes]
    lea     rcx, [blc]
    call    huff_codes
    mov     r13d, [codes + 121 * 4]
    call    print_num

    cmp     dword [stage], 5
    jb      .exit
    ; стадия 5: таблица длин и стоимость
    lea     rdi, [freq_dist]
    mov     esi, DIST_N
    mov     edx, 15
    lea     rcx, [lens + LIT_N]
    call    huff_lengths
    lea     rdi, [lens + LIT_N]
    mov     esi, DIST_N
    lea     rdx, [codes + LIT_N * 4]
    lea     rcx, [blc]
    call    huff_codes
    call    build_clc
    mov     r13d, [hlit]
    call    print_num
    mov     r13d, [hdist]
    call    print_num
    mov     r13d, [hclen]
    call    print_num
    call    cost_fixed
    mov     r13d, eax
    call    print_num
    call    cost_dynamic
    mov     r13d, eax
    call    print_num

    cmp     dword [stage], 6
    jb      .exit
    ; стадия 6: вывод блока
    mov     rdi, [rbx]
    mov     esi, [rbx + 8]
    lea     rdx, [out]
    call    emit_dynamic
    mov     r13, rax
    call    print_num

.exit:
    mov     eax, 60
    xor     edi, edi
    syscall

; Печатает десятичное R13 и перевод строки.
print_num:
    push    rbx
    mov     rax, r13
    lea     rdi, [num + 31]
    mov     byte [rdi], 10
    mov     ecx, 1
    mov     ebx, 10
.pn_loop:
    xor     edx, edx
    div     rbx
    add     dl, '0'
    dec     rdi
    mov     [rdi], dl
    inc     ecx
    test    rax, rax
    jnz     .pn_loop
    mov     rsi, rdi
    mov     edx, ecx
    mov     eax, 1
    mov     edi, 1
    syscall
    pop     rbx
    ret

section .bss
stage: resd 1