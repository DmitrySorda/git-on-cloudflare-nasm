; Печатает значения, вычисленные ассемблерным модулем, для сверки с функциями проекта.
; Формат строки: восемь hex-цифр CRC-32, пробел, восемь hex-цифр Adler-32, перевод строки.

default rel

global _start
extern crc32_update
extern crc32_finish
extern adler32_update

%include "vectors.inc"

section .bss
outbuf: resb 1024

section .text
_start:
    lea     rbx, [outbuf]
    mov     r14, rbx
    lea     rsi, [vector_table]
    xor     r12d, r12d
.next:
    cmp     r12d, VECTOR_COUNT
    jae     .finish
    mov     r15, rsi
    mov     rsi, [r15]
    mov     edx, [r15 + 8]
    mov     ecx, [r15 + 12]
    mov     edi, 0xFFFFFFFF
    call    crc32_update
    mov     edi, eax
    call    crc32_finish
    mov     rdi, r14
    call    put_hex32
    mov     r14, rdi
    mov     byte [r14], ' '
    inc     r14
    mov     rsi, [r15]
    mov     edx, [r15 + 8]
    mov     ecx, [r15 + 12]
    mov     edi, 1
    call    adler32_update
    mov     rdi, r14
    call    put_hex32
    mov     r14, rdi
    mov     byte [r14], 10
    inc     r14
    lea     rsi, [r15 + 24]
    inc     r12d
    jmp     .next
.finish:
    mov     rdx, r14
    sub     rdx, rbx
    mov     eax, 1
    mov     edi, 1
    mov     rsi, rbx
    syscall
    mov     eax, 60
    xor     edi, edi
    syscall

; EAX = значение, RDI = куда писать. Записывает восемь hex-цифр, продвигает RDI.
put_hex32:
    mov     ecx, 8
.loop:
    rol     eax, 4
    mov     edx, eax
    and     edx, 0x0F
    cmp     edx, 10
    jb      .digit
    add     edx, 87
    jmp     .store
.digit:
    add     edx, 48
.store:
    mov     [rdi], dl
    inc     rdi
    dec     ecx
    jnz     .loop
    ret
