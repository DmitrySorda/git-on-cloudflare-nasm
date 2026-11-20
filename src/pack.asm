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
extern deflate_fixed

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
    ; edi = тип, esi = размер, rdx = данные, rcx = буфер вывода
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

    ; тело объекта: наш deflate (zlib-поток с adler32 внутри)
    mov     rdi, r14
    mov     rsi, r15
    lea     rdx, [r12 + r13]
    call    deflate_fixed
    add     r13, rax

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