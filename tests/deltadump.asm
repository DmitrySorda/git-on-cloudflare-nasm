; Сброс дельт в stdout для независимой проверки на Python.
; Кадр: dd длина базы, dd длина цели, dd длина дельты, байты дельты.
; База длиннее предела даёт кадр с нулевой длиной дельты.
; Срез 50: после обычных случаев и случая «длинная база» идут кадры с
; ПРЕДЕЛОМ вывода max_size (таблица delta_max_table), предел — R9D
; delta_create; не влезло — нулевая длина дельты.

default rel

global _start
extern delta_create

%include "vectors.inc"

section .bss
delta_buf: resb 65536
frame_hdr: resb 16

section .text
_start:
    lea     rbx, [delta_table]
    xor     r12d, r12d
.next:
    cmp     r12d, DELTA_CASE_COUNT
    jae     .limit_case
    mov     rdi, [rbx]
    mov     esi, [rbx + 8]
    mov     rdx, [rbx + 16]
    mov     ecx, [rbx + 24]
    lea     r8, [delta_buf]
    xor     r9d, r9d                ; предела вывода нет
    call    delta_create
    mov     r13, rax
    mov     r14d, [rbx + 8]
    mov     r15d, [rbx + 24]
    call    write_frame
    lea     rbx, [rbx + 32]
    inc     r12d
    jmp     .next
.limit_case:
    lea     rdi, [delta_buf]
    mov     esi, DELTA_MAX_BASE + 1
    lea     rdx, [delta_buf]
    mov     ecx, 4
    lea     r8, [delta_buf]
    xor     r9d, r9d                ; предела вывода нет: дело в длине базы
    call    delta_create
    mov     r13, rax
    mov     r14d, DELTA_MAX_BASE + 1
    mov     r15d, 4
    call    write_frame
    lea     rbx, [delta_max_table]
    xor     r12d, r12d
.max_next:
    cmp     r12d, DELTA_MAX_CASE_COUNT
    jae     .done
    mov     rdi, [rbx]
    mov     esi, [rbx + 8]
    mov     rdx, [rbx + 16]
    mov     ecx, [rbx + 24]
    mov     r9d, [rbx + 28]         ; предел вывода max_size (0 — без предела)
    lea     r8, [delta_buf]
    call    delta_create
    mov     r13, rax
    mov     r14d, [rbx + 8]
    mov     r15d, [rbx + 24]
    call    write_frame
    lea     rbx, [rbx + 32]
    inc     r12d
    jmp     .max_next
.done:
    mov     eax, 60
    xor     edi, edi
    syscall

; write_frame: R13 = длина дельты, R14D = длина базы, R15D = длина цели.
write_frame:
    lea     r10, [frame_hdr]
    mov     [r10], r14d
    mov     [r10 + 4], r15d
    mov     [r10 + 8], r13d
    mov     eax, 1
    mov     edi, 1
    mov     rsi, r10
    mov     edx, 12
    syscall
    test    r13, r13
    jz      .done
    mov     eax, 1
    mov     edi, 1
    lea     rsi, [delta_buf]
    mov     rdx, r13
    syscall
.done:
    ret
