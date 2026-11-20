; Харнесс без libc: только системные вызовы write (1) и exit (60).
; На каждую проверку печатается символ: точка — совпало, F — провал.
; Код выхода равен числу провалов.

default rel

global _start
extern crc32_update
extern crc32_finish
extern adler32_update
extern ofs_delta_distance
extern sha1

%include "vectors.inc"

section .bss
outbuf:  resb 128
ofs_out: resb 8
sha1_out: resb 24

section .text
_start:
    lea     rbx, [outbuf]
    lea     rsi, [vector_table]
    xor     r12d, r12d
    xor     r13d, r13d
    xor     r14d, r14d
.next_vector:
    cmp     r12d, VECTOR_COUNT
    jae     .ofs_start
    mov     r15, rsi
    mov     rsi, [r15]
    mov     edx, [r15 + 8]
    mov     ecx, [r15 + 12]
    mov     edi, 0xFFFFFFFF
    call    crc32_update
    mov     edi, eax
    call    crc32_finish
    cmp     eax, [r15 + 16]
    jne     .crc_fail
    mov     byte [rbx + r13], '.'
    jmp     .crc_next
.crc_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.crc_next:
    inc     r13d
    mov     rsi, [r15]
    mov     edx, [r15 + 8]
    mov     ecx, [r15 + 12]
    mov     edi, 1
    call    adler32_update
    cmp     eax, [r15 + 20]
    jne     .adler_fail
    mov     byte [rbx + r13], '.'
    jmp     .adler_next
.adler_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.adler_next:
    inc     r13d
    lea     rsi, [r15 + 24]
    inc     r12d
    jmp     .next_vector

; --- OFS_DELTA: длина и байты против эталона ---
.ofs_start:
    lea     rsi, [ofs_table]
    xor     r12d, r12d
.ofs_next:
    cmp     r12d, OFS_COUNT
    jae     .sha1_start
    mov     r15, rsi
    mov     edi, [r15]
    lea     rsi, [ofs_out]
    call    ofs_delta_distance
    cmp     eax, [r15 + 4]
    jne     .ofs_fail
    lea     rdi, [ofs_out]
    lea     r10, [r15 + 8]
    xor     ecx, ecx
.ofs_cmp:
    cmp     ecx, eax
    jae     .ofs_ok
    mov     r11b, [rdi + rcx]
    cmp     r11b, [r10 + rcx]
    jne     .ofs_fail
    inc     ecx
    jmp     .ofs_cmp
.ofs_ok:
    mov     byte [rbx + r13], '.'
    jmp     .ofs_advance
.ofs_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.ofs_advance:
    inc     r13d
    lea     rsi, [r15 + 16]
    inc     r12d
    jmp     .ofs_next

; --- SHA-1: дайджест против эталона hashlib ---
.sha1_start:
    lea     rsi, [sha1_table]
    xor     r12d, r12d
.sha1_next:
    cmp     r12d, SHA1_COUNT
    jae     .finish
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    lea     rdx, [sha1_out]
    call    sha1
    lea     rdi, [sha1_out]
    lea     r10, [r15 + 12]
    xor     ecx, ecx
.sha1_cmp:
    cmp     ecx, 20
    jae     .sha1_ok
    lea     r11, [rdi + rcx]
    mov     al, [r11]
    lea     r11, [r10 + rcx]
    cmp     al, [r11]
    jne     .sha1_fail
    inc     ecx
    jmp     .sha1_cmp
.sha1_ok:
    mov     byte [rbx + r13], '.'
    jmp     .sha1_adv
.sha1_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.sha1_adv:
    inc     r13d
    lea     rsi, [r15 + 32]
    inc     r12d
    jmp     .sha1_next

.finish:
    mov     byte [rbx + r13], 10
    inc     r13d
    mov     eax, 1
    mov     edi, 1
    mov     rsi, rbx
    mov     rdx, r13
    syscall
    mov     eax, 60
    mov     edi, r14d
    syscall
