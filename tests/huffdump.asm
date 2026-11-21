; Сброс потоков динамического Хаффмана в stdout: кадр
; dd длина исходных данных, dd длина сжатых, байты потока zlib.

default rel

global _start
extern deflate_dyn

%include "vectors.inc"

section .bss
outbuf:  resb 200000
hdr:     resb 8

section .text
_start:
    lea     rbx, [huff_table]
    xor     r12d, r12d
.next:
    cmp     r12d, HUFF_CASE_COUNT
    jae     .exit
    mov     rdi, [rbx]
    mov     esi, [rbx + 8]
    lea     rdx, [outbuf]
    call    deflate_dyn
    mov     r13, rax
    lea     r10, [hdr]
    mov     eax, [rbx + 8]
    mov     [r10], eax
    mov     [r10 + 4], r13d
    mov     eax, 1
    mov     edi, 1
    mov     rsi, r10
    mov     edx, 8
    syscall
    mov     eax, 1
    mov     edi, 1
    lea     rsi, [outbuf]
    mov     rdx, r13
    syscall
    add     rbx, 16
    inc     r12d
    jmp     .next
.exit:
    mov     eax, 60
    xor     edi, edi
    syscall