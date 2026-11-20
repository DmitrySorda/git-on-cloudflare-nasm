; Сборка packfile: заголовок, запись объекта и трейлер SHA-1.
;
; Контракты:
;   pack_header:  EDI = число объектов, RSI = буфер вывода. RAX = записано байт (12).
;   pack_entry:   EDI = тип (1 commit, 2 tree, 3 blob, 4 tag), ESI = размер данных,
;                 RDX = данные, RCX = буфер вывода. RAX = записано байт.
;   pack_trailer: RDI = начало пака, RSI = длина пака, RDX = буфер 20 байт под SHA-1.
;
; Данные упаковываются блоками deflate «как есть» (stored, BTYPE=00): без сжатия,
; но формат zlib соблюдён, поэтому git принимает такой пак.

default rel

global pack_header
global pack_header_end
global pack_entry
global pack_entry_end
global pack_trailer
global pack_trailer_end

extern adler32_update
extern sha1

section .text align=16

pack_header:
    mov     dword [rsi], 'PACK'
    mov     dword [rsi + 4], 0x02000000   ; версия 2, старший байт первым
    mov     eax, edi
    bswap   eax
    mov     [rsi + 8], eax               ; число объектов big-endian
    mov     eax, 12
    ret
pack_header_end:

pack_entry:
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    mov     r12, rcx               ; куда пишем
    xor     r13, r13               ; сколько записали
    mov     r14, rdx               ; данные
    mov     r15d, esi              ; размер данных

    ; заголовок объекта: (тип << 4) | младшие 4 бита размера, затем 7-битные группы
    mov     eax, edi
    shl     eax, 4
    mov     ecx, r15d
    and     ecx, 0x0F
    or      eax, ecx
    mov     ebx, r15d
    shr     ebx, 4
.more:
    test    ebx, ebx
    jz      .store_last
    or      eax, 0x80
    mov     [r12 + r13], al
    inc     r13
    mov     eax, ebx
    and     eax, 0x7F
    shr     ebx, 7
    jmp     .more
.store_last:
    mov     [r12 + r13], al
    inc     r13

    ; zlib-обёртка: 0x78 0x01
    mov     byte [r12 + r13], 0x78
    mov     byte [r12 + r13 + 1], 0x01
    add     r13, 2

    ; stored-блоки deflate порциями до 65535 байт; пустые данные — один пустой блок
    xor     r8, r8
.block_loop:
    mov     r9, r15
    sub     r9, r8                 ; остаток
    cmp     r9, 65535
    jbe     .chunk_ok
    mov     r9, 65535
.chunk_ok:
    mov     r10, r8
    add     r10, r9
    cmp     r10, r15
    jne     .not_final
    mov     byte [r12 + r13], 0x01      ; BFINAL=1, BTYPE=00
    jmp     .len_store
.not_final:
    mov     byte [r12 + r13], 0x00
.len_store:
    inc     r13
    mov     eax, r9d
    mov     ecx, eax
    not     ecx
    mov     [r12 + r13], ax            ; LEN, младший байт первым
    mov     [r12 + r13 + 2], cx        ; NLEN
    add     r13, 4
    lea     rdi, [r12 + r13]
    lea     rsi, [r14 + r8]
    mov     rcx, r9
    rep movsb
    add     r13, r9
    add     r8, r9
    cmp     r8, r15
    jb      .block_loop

    ; контрольная сумма zlib: Adler-32 данных, big-endian
    mov     edi, 1
    mov     rsi, r14
    xor     edx, edx
    mov     rcx, r15
    call    adler32_update
    bswap   eax
    mov     [r12 + r13], eax
    add     r13, 4

    mov     rax, r13
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret
pack_entry_end:

; Трейлер: SHA-1 всего пака. Аргументы уже в нужных регистрах для sha1.
pack_trailer:
    call    sha1
    mov     eax, 20
    ret
pack_trailer_end:
