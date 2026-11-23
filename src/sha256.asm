; SHA-256 (FIPS 180-4) для буфера целиком: нужен для хранения токенов хешем.
;
; Контракт (docs/CONTRACT.md):
;   RDI = данные, RSI = длина в байтах, RDX = буфер вывода на 32 байта.
;   Результат пишется в RDX, порядок байт — как у hashlib.sha256().digest(),
;   то есть big-endian в дайджесте.
; Используется внутренняя память модуля, стек не нужен; callee-saved регистры сохраняются.

default rel

global sha256
global sha256_end

; K[64] — первые 32 бита дробных частей кубических корней первых 64 простых;
; IV — то же от квадратных корней первых 8 простых (FIPS 180-4, раздел 4.2.2 и 5.3.3).
section .rodata align=16
sha256_k:
    dd 0x428A2F98, 0x71374491, 0xB5C0FBCF, 0xE9B5DBA5
    dd 0x3956C25B, 0x59F111F1, 0x923F82A4, 0xAB1C5ED5
    dd 0xD807AA98, 0x12835B01, 0x243185BE, 0x550C7DC3
    dd 0x72BE5D74, 0x80DEB1FE, 0x9BDC06A7, 0xC19BF174
    dd 0xE49B69C1, 0xEFBE4786, 0x0FC19DC6, 0x240CA1CC
    dd 0x2DE92C6F, 0x4A7484AA, 0x5CB0A9DC, 0x76F988DA
    dd 0x983E5152, 0xA831C66D, 0xB00327C8, 0xBF597FC7
    dd 0xC6E00BF3, 0xD5A79147, 0x06CA6351, 0x14292967
    dd 0x27B70A85, 0x2E1B2138, 0x4D2C6DFC, 0x53380D13
    dd 0x650A7354, 0x766A0ABB, 0x81C2C92E, 0x92722C85
    dd 0xA2BFE8A1, 0xA81A664B, 0xC24B8B70, 0xC76C51A3
    dd 0xD192E819, 0xD6990624, 0xF40E3585, 0x106AA070
    dd 0x19A4C116, 0x1E376C08, 0x2748774C, 0x34B0BCB5
    dd 0x391C0CB3, 0x4ED8AA4A, 0x5B9CCA4F, 0x682E6FF3
    dd 0x748F82EE, 0x78A5636F, 0x84C87814, 0x8CC70208
    dd 0x90BEFFFA, 0xA4506CEB, 0xBEF9A3F7, 0xC67178F2

sha256_iv:
    dd 0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A
    dd 0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19

section .bss
sha256_h:  resd 8
sha256_ae: resd 8
sha256_w:  resd 64
sha256_blk: resb 64

section .text align=16

sha256:
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    mov     r12, rdi               ; данные
    mov     r13, rsi               ; остаток длины
    mov     r14, rdx               ; куда писать дайджест
    mov     r15, rsi               ; полная длина

    lea     rsi, [sha256_iv]
    lea     rdi, [sha256_h]
    mov     ecx, 8
.copy_iv:
    mov     eax, [rsi]
    mov     [rdi], eax
    add     rsi, 4
    add     rdi, 4
    dec     ecx
    jnz     .copy_iv

.full_blocks:
    cmp     r13, 64
    jb      .tail
    mov     rsi, r12
    lea     rdi, [sha256_blk]
    mov     ecx, 64
    rep movsb
    call    sha256_compress
    add     r12, 64
    sub     r13, 64
    jmp     .full_blocks

.tail:
    lea     rdi, [sha256_blk]
    xor     eax, eax
    mov     ecx, 8
.zero_block:
    mov     [rdi], rax
    add     rdi, 8
    dec     ecx
    jnz     .zero_block

    mov     rsi, r12
    lea     rdi, [sha256_blk]
    mov     rcx, r13
    test    rcx, rcx
    jz      .append_bit
    rep movsb
.append_bit:
    lea     rdi, [sha256_blk]
    mov     byte [rdi + r13], 0x80
    cmp     r13, 56
    jb      .with_length
    call    sha256_compress
    lea     rdi, [sha256_blk]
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
    lea     rdi, [sha256_blk]
    mov     [rdi + 56], rax
    call    sha256_compress

    lea     rsi, [sha256_h]
    mov     rdi, r14
    mov     ecx, 8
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

; Сжатие одного блока из sha256_blk в состояние sha256_h.
sha256_compress:
    push    rbx
    lea     rsi, [sha256_blk]
    lea     rdi, [sha256_w]
    xor     ecx, ecx
.w_load:
    mov     eax, [rsi + rcx * 4]
    bswap   eax
    mov     [rdi + rcx * 4], eax
    inc     ecx
    cmp     ecx, 16
    jb      .w_load
.w_extend:
    mov     eax, [rdi + rcx * 4 - 8]   ; W[t-2]
    mov     edx, eax
    ror     eax, 17
    ror     edx, 19
    xor     eax, edx
    mov     edx, [rdi + rcx * 4 - 8]
    shr     edx, 10
    xor     eax, edx                   ; sigma1(W[t-2])
    add     eax, [rdi + rcx * 4 - 28]  ; + W[t-7]
    mov     edx, [rdi + rcx * 4 - 60]  ; W[t-15]
    mov     r8d, edx
    ror     edx, 7
    ror     r8d, 18
    xor     edx, r8d
    mov     r8d, [rdi + rcx * 4 - 60]
    shr     r8d, 3
    xor     edx, r8d                   ; sigma0(W[t-15])
    add     eax, edx
    add     eax, [rdi + rcx * 4 - 64]  ; + W[t-16]
    mov     [rdi + rcx * 4], eax
    inc     ecx
    cmp     ecx, 64
    jb      .w_extend

    lea     rsi, [sha256_h]
    lea     rdi, [sha256_ae]
    mov     ecx, 8
.copy_state:
    mov     eax, [rsi]
    mov     [rdi], eax
    add     rsi, 4
    add     rdi, 4
    dec     ecx
    jnz     .copy_state

    lea     r10, [sha256_k]
    lea     r11, [sha256_w]
    xor     ebx, ebx
.round:
    mov     eax, [sha256_ae + 28]      ; h
    mov     ecx, [sha256_ae + 16]      ; e
    mov     esi, ecx
    ror     esi, 6
    mov     edx, ecx
    ror     edx, 11
    xor     esi, edx
    mov     edx, ecx
    ror     edx, 25
    xor     esi, edx                   ; Sigma1(e)
    add     eax, esi
    mov     edx, ecx
    not     edx
    and     edx, [sha256_ae + 24]      ; ~e & g
    mov     esi, ecx
    and     esi, [sha256_ae + 20]      ; e & f
    or      esi, edx                   ; Ch(e,f,g)
    add     eax, esi
    add     eax, [r10 + rbx * 4]       ; + K[t]
    add     eax, [r11 + rbx * 4]       ; + W[t], это T1

    mov     ecx, [sha256_ae]           ; a
    mov     esi, ecx
    ror     esi, 2
    mov     edx, ecx
    ror     edx, 13
    xor     esi, edx
    mov     edx, ecx
    ror     edx, 22
    xor     esi, edx                   ; Sigma0(a)
    mov     edx, ecx
    and     edx, [sha256_ae + 4]       ; a & b
    mov     r8d, ecx
    and     r8d, [sha256_ae + 8]       ; a & c
    or      edx, r8d
    mov     r8d, [sha256_ae + 4]
    and     r8d, [sha256_ae + 8]       ; b & c
    or      edx, r8d                   ; Maj(a,b,c)
    add     esi, edx                   ; это T2

    mov     edx, [sha256_ae + 24]
    mov     [sha256_ae + 28], edx      ; h = g
    mov     edx, [sha256_ae + 20]
    mov     [sha256_ae + 24], edx      ; g = f
    mov     edx, [sha256_ae + 16]
    mov     [sha256_ae + 20], edx      ; f = e
    mov     edx, [sha256_ae + 12]
    add     edx, eax
    mov     [sha256_ae + 16], edx      ; e = d + T1
    mov     edx, [sha256_ae + 8]
    mov     [sha256_ae + 12], edx      ; d = c
    mov     edx, [sha256_ae + 4]
    mov     [sha256_ae + 8], edx       ; c = b
    mov     edx, [sha256_ae]
    mov     [sha256_ae + 4], edx       ; b = a
    add     eax, esi
    mov     [sha256_ae], eax           ; a = T1 + T2
    inc     ebx
    cmp     ebx, 64
    jb      .round

    lea     rsi, [sha256_h]
    lea     rdi, [sha256_ae]
    mov     ecx, 8
.add_state:
    mov     eax, [rdi]
    add     [rsi], eax
    add     rsi, 4
    add     rdi, 4
    dec     ecx
    jnz     .add_state
    pop     rbx
    ret

sha256_end:
