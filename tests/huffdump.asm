; Сброс потоков сжатия в stdout: кадр
; dd длина исходных данных, dd длина сжатых, байты потока zlib.
; Первые HUFF_CASE_COUNT кадров — один блок, вторые — несколько блоков
; с пределом 300 байт.

default rel

global _start
extern deflate_dyn
extern deflate_multi

%include "vectors.inc"

section .bss
outbuf:  resb 200000
hdr:     resb 8

section .text
_start:
    lea     rbx, [huff_table]
    xor     r12d, r12d
.single:
    cmp     r12d, HUFF_CASE_COUNT
    jae     .multi_start
    mov     rdi, [rbx]
    mov     esi, [rbx + 8]
    lea     rdx, [outbuf]
    call    deflate_dyn
    mov     r13, rax
    call    write_frame
    add     rbx, 16
    inc     r12d
    jmp     .single

.multi_start:
    lea     rbx, [huff_table]
    xor     r12d, r12d
.multi:
    cmp     r12d, HUFF_CASE_COUNT
    jae     .third_start
    mov     rdi, [rbx]
    mov     esi, [rbx + 8]
    lea     rdx, [outbuf]
    mov     ecx, 300
    call    deflate_multi
    mov     r13, rax
    call    write_frame
    add     rbx, 16
    inc     r12d
    jmp     .multi

.third_start:
    lea     rbx, [huff_table]
    xor     r12d, r12d
.third:
    cmp     r12d, HUFF_CASE_COUNT
    jae     .exit
    mov     rdi, [rbx]
    mov     esi, [rbx + 8]
    lea     rdx, [outbuf]
    mov     ecx, 100000
    call    deflate_multi
    mov     r13, rax
    call    write_frame
    add     rbx, 16
    inc     r12d
    jmp     .third

.exit:
    mov     eax, 60
    xor     edi, edi
    syscall

; write_frame: R13 = длина потока, [rbx + 8] = длина исходных данных.
write_frame:
    lea     r10, [hdr]
    mov     eax, [rbx + 8]
    mov     [r10], eax
    mov     [r10 + 4], r13d
    mov     eax, 1
    mov     edi, 1
    mov     rsi, r10
    mov     edx, 8
    syscall
    test    r13, r13
    jz      .wf_done
    mov     eax, 1
    mov     edi, 1
    lea     rsi, [outbuf]
    mov     rdx, r13
    syscall
.wf_done:
    ret