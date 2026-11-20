; Печатает собранный нашими функциями пак в stdout — для сверки с эталоном.
default rel

global _start
extern pack_header
extern pack_entry
extern pack_trailer

%include "vectors.inc"

section .bss
pack_tail_buf: resb 24
packbuf: resb 200000

section .text
_start:
    lea     rbp, [packbuf]
    mov     edi, PACK_COUNT
    mov     rsi, rbp
    call    pack_header
    mov     r15, rax
    xor     r12d, r12d
.pack_next:
    cmp     r12d, PACK_COUNT
    jae     .pack_trailer_step
    mov     rax, r12
    shl     rax, 4
    lea     r10, [pack_table]
    add     r10, rax
    mov     edi, [r10 + 8]
    mov     esi, [r10 + 12]
    mov     rdx, [r10]
    lea     rcx, [rbp + r15]
    call    pack_entry
    add     r15, rax
    inc     r12d
    jmp     .pack_next
.pack_trailer_step:
    mov     rdi, rbp
    mov     rsi, r15
    lea     rdx, [rbp + r15]
    call    pack_trailer
    add     r15, 20
    mov     eax, 1
    mov     edi, 1
    mov     rsi, rbp
    mov     rdx, r15
    syscall
    mov     eax, 60
    xor     edi, edi
    syscall
