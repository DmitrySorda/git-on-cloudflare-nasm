; SHA-1 (FIPS 180-1) для буфера целиком: нужен для контрольной суммы пака.
;
; Контракт (docs/CONTRACT.md):
;   RDI = данные, RSI = длина в байтах, RDX = буфер вывода на 20 байт.
;   Результат пишется в RDX, порядок байт — как у git (big-endian в дайджесте).
; Используется внутренняя память модуля, стек не нужен; callee-saved регистры сохраняются.

default rel

global sha1
global sha1_end

section .bss
sha_h:  resd 5
sha_ae: resd 5
sha_w:  resd 80
sha_blk: resb 64

section .text align=16

sha1:
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    mov     r12, rdi               ; данные
    mov     r13, rsi               ; остаток длины
    mov     r14, rdx               ; куда писать дайджест
    mov     r15, rsi               ; полная длина

    lea     r8, [sha_h]
    mov     dword [r8], 0x67452301
    mov     dword [r8 + 4], 0xEFCDAB89
    mov     dword [r8 + 8], 0x98BADCFE
    mov     dword [r8 + 12], 0x10325476
    mov     dword [r8 + 16], 0xC3D2E1F0

.full_blocks:
    cmp     r13, 64
    jb      .tail
    mov     rsi, r12
    lea     rdi, [sha_blk]
    mov     ecx, 64
    rep movsb
    call    sha1_compress
    add     r12, 64
    sub     r13, 64
    jmp     .full_blocks

.tail:
    lea     rdi, [sha_blk]
    xor     eax, eax
    mov     ecx, 8
.zero_block:
    mov     [rdi], rax
    add     rdi, 8
    dec     ecx
    jnz     .zero_block

    mov     rsi, r12
    lea     rdi, [sha_blk]
    mov     rcx, r13
    test    rcx, rcx
    jz      .append_bit
    rep movsb
.append_bit:
    lea     rdi, [sha_blk]
    mov     byte [rdi + r13], 0x80
    cmp     r13, 56
    jb      .with_length
    call    sha1_compress
    lea     rdi, [sha_blk]
    xor     eax, eax
    mov     ecx, 8
.zero_block2:
    mov     [rdi], rax
    add     rdi, 8
    dec     ecx
    jnz     .zero_block2
.with_length:
    mov     rax, r15
    shl     rax, 3                 ; длина в битах
    bswap   rax
    lea     rdi, [sha_blk]
    mov     [rdi + 56], rax
    call    sha1_compress

    lea     rsi, [sha_h]
    mov     rdi, r14
    mov     ecx, 5
.store:
    mov     eax, [rsi]
    bswap   eax
    mov     [rdi], eax
    add     rsi, 4
    add     rdi, 4
    dec     ecx
    jnz     .store

    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret

; Сжатие одного блока из sha_blk в состояние sha_h.
sha1_compress:
    push    rbx
    lea     rsi, [sha_blk]
    lea     rdi, [sha_w]
    xor     ecx, ecx
.w_load:
    mov     eax, [rsi + rcx * 4]
    bswap   eax
    mov     [rdi + rcx * 4], eax
    inc     ecx
    cmp     ecx, 16
    jb      .w_load
.w_extend:
    mov     eax, [rdi + rcx * 4 - 12]
    xor     eax, [rdi + rcx * 4 - 32]
    xor     eax, [rdi + rcx * 4 - 56]
    xor     eax, [rdi + rcx * 4 - 64]
    rol     eax, 1
    mov     [rdi + rcx * 4], eax
    inc     ecx
    cmp     ecx, 80
    jb      .w_extend

    lea     rsi, [sha_h]
    lea     rdi, [sha_ae]
    mov     ecx, 5
.copy_state:
    mov     eax, [rsi]
    mov     [rdi], eax
    add     rsi, 4
    add     rdi, 4
    dec     ecx
    jnz     .copy_state

    xor     ebx, ebx
.round:
    mov     eax, [sha_ae + 4]      ; b
    mov     ecx, [sha_ae + 8]      ; c
    mov     edx, [sha_ae + 12]     ; d
    cmp     ebx, 20
    jb      .f1
    cmp     ebx, 40
    jb      .f2
    cmp     ebx, 60
    jb      .f3
    mov     esi, eax
    xor     esi, ecx
    xor     esi, edx
    mov     r8d, 0xCA62C1D6
    jmp     .f_done
.f1:
    mov     esi, eax
    and     esi, ecx
    mov     r9d, eax
    not     r9d
    and     r9d, edx
    or      esi, r9d
    mov     r8d, 0x5A827999
    jmp     .f_done
.f2:
    mov     esi, eax
    xor     esi, ecx
    xor     esi, edx
    mov     r8d, 0x6ED9EBA1
    jmp     .f_done
.f3:
    mov     esi, eax
    and     esi, ecx
    mov     r9d, eax
    and     r9d, edx
    or      esi, r9d
    mov     r9d, ecx
    and     r9d, edx
    or      esi, r9d
    mov     r8d, 0x8F1BBCDC
.f_done:
    mov     eax, [sha_ae]          ; a
    rol     eax, 5
    add     eax, esi
    add     eax, [sha_ae + 16]     ; e
    add     eax, r8d
    lea     rdi, [sha_w]
    add     eax, [rdi + rbx * 4]

    mov     edx, [sha_ae + 12]
    mov     [sha_ae + 16], edx     ; e = d
    mov     ecx, [sha_ae + 8]
    mov     [sha_ae + 12], ecx     ; d = c
    mov     ecx, [sha_ae + 4]
    rol     ecx, 30
    mov     [sha_ae + 8], ecx      ; c = rol30(b)
    mov     ecx, [sha_ae]
    mov     [sha_ae + 4], ecx      ; b = a
    mov     [sha_ae], eax          ; a = temp
    inc     ebx
    cmp     ebx, 80
    jb      .round

    lea     rsi, [sha_h]
    lea     rdi, [sha_ae]
    mov     ecx, 5
.add_state:
    mov     eax, [rdi]
    add     [rsi], eax
    add     rsi, 4
    add     rdi, 4
    dec     ecx
    jnz     .add_state
    pop     rbx
    ret

sha1_end:
