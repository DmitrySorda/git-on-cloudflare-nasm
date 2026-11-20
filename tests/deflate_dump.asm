; Сжимает стандартный ввод в stdout нашим deflate — для сверки с zlib.
default rel

global _start
extern deflate_fixed

section .bss
inbuf:  resb 1048576
outbuf: resb 2097152

section .text
_start:
    xor     r9, r9
.read_loop:
    mov     eax, 0
    mov     edi, 0
    lea     rsi, [inbuf]
    add     rsi, r9
    mov     edx, 1048576
    sub     rdx, r9
    jz      .done_read
    syscall
    test    rax, rax
    jle     .done_read
    add     r9, rax
    jmp     .read_loop
.done_read:
    lea     rdi, [inbuf]
    mov     rsi, r9
    lea     rdx, [outbuf]
    call    deflate_fixed
    mov     r10, rax
    mov     eax, 1
    mov     edi, 1
    lea     rsi, [outbuf]
    mov     rdx, r10
    syscall
    mov     eax, 60
    xor     edi, edi
    syscall
