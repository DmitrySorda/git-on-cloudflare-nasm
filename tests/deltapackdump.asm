; Сброс пака с записью OFS_DELTA в stdout для проверки через git index-pack.

default rel

global _start
extern delta_create
extern pack_header
extern pack_entry
extern pack_entry_delta
extern pack_trailer

%include "vectors.inc"

section .bss
delta_buf: resb 65536
pack_buf: resb 65536
delta_size: resq 1
base_entry: resq 1

section .text
_start:
    lea     rdi, [dp_base]
    mov     esi, DP_BASE_LEN
    lea     rdx, [dp_target]
    mov     ecx, DP_TARGET_LEN
    lea     r8, [delta_buf]
    call    delta_create
    test    rax, rax
    jz      .fail
    mov     [delta_size], rax

    lea     rbp, [pack_buf]
    mov     edi, 2
    mov     rsi, rbp
    call    pack_header
    mov     r15, rax

    mov     edi, 3
    mov     esi, DP_BASE_LEN
    lea     rdx, [dp_base]
    lea     rcx, [rbp + r15]
    call    pack_entry
    mov     [base_entry], rax
    add     r15, rax

    mov     edi, [delta_size]
    mov     esi, [base_entry]
    lea     rdx, [delta_buf]
    lea     rcx, [rbp + r15]
    call    pack_entry_delta
    add     r15, rax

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
    xor     edi, edi
    jmp     .exit
.fail:
    mov     edi, 1
.exit:
    mov     eax, 60
    syscall
