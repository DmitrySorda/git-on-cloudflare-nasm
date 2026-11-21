; Сборка packfile: заголовок, запись объекта, запись дельты, трейлер SHA-1.
;
; Контракты:
;   pack_header:       EDI = число объектов, RSI = буфер. RAX = 12.
;   pack_obj_header:   EDI = тип, ESI = размер, RDX = буфер. RAX = длина заголовка.
;   pack_entry:        EDI = тип (1 commit, 2 tree, 3 blob, 4 tag), ESI = размер данных,
;                      RDX = данные, RCX = буфер. RAX = записано байт.
;   pack_entry_delta:  EDI = размер дельты (несжатой), ESI = расстояние до базового
;                      объекта в паке, RDX = данные дельты, RCX = буфер.
;                      RAX = записано байт. Тип записи — 6 (OFS_DELTA).
;   pack_trailer:      RDI = начало пака, RSI = длина пака, RDX = буфер 20 байт под SHA-1.
;
; Тела объектов упаковываются нашим deflate (динамический Хаффман, откат на фиксированный),
; дельта — тоже deflate: по формату git тело записи всегда zlib-поток.

default rel

global pack_header
global pack_header_end
global pack_obj_header
global pack_obj_header_end
global pack_entry
global pack_entry_end
global pack_entry_delta
global pack_entry_delta_end
global pack_trailer
global pack_trailer_end

extern adler32_update
extern sha1
extern deflate_dyn
extern ofs_delta_distance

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

; Заголовок объекта: (тип << 4) | младшие 4 бита размера, затем 7-битные группы.
; Меняет rax, rcx, r8, r9.
pack_obj_header:
    mov     eax, edi
    shl     eax, 4
    mov     ecx, esi
    and     ecx, 0x0F
    or      eax, ecx
    mov     r8d, esi
    shr     r8d, 4
    xor     r9d, r9d
.more:
    test    r8d, r8d
    jz      .store_last
    or      eax, 0x80
    mov     [rdx + r9], al
    inc     r9d
    mov     eax, r8d
    and     eax, 0x7F
    shr     r8d, 7
    jmp     .more
.store_last:
    mov     [rdx + r9], al
    inc     r9d
    mov     eax, r9d
    ret
pack_obj_header_end:

pack_entry:
    ; edi = тип, esi = размер, rdx = данные, rcx = буфер вывода
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    mov     r12, rcx               ; куда пишем
    mov     r14, rdx               ; данные
    mov     r15d, esi              ; размер данных
    mov     r13d, edi              ; тип

    mov     rdx, r12
    mov     esi, r15d
    mov     edi, r13d
    call    pack_obj_header
    mov     rbx, rax

    ; тело объекта: наш deflate (zlib-поток с adler32 внутри)
    mov     rdi, r14
    mov     rsi, r15
    lea     rdx, [r12 + rbx]
    call    deflate_dyn
    add     rbx, rax

    mov     rax, rbx
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret
pack_entry_end:

pack_entry_delta:
    ; edi = размер дельты, esi = расстояние до базы, rdx = данные дельты, rcx = буфер
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    mov     r12, rcx               ; куда пишем
    mov     r14, rdx               ; данные дельты
    mov     r15d, edi              ; размер дельты
    mov     r13d, esi              ; расстояние до базы

    mov     rdx, r12
    mov     esi, r15d
    mov     edi, 6                 ; тип OFS_DELTA
    call    pack_obj_header
    mov     rbx, rax

    ; расстояние до базового объекта: своя схема git
    mov     edi, r13d
    lea     rsi, [r12 + rbx]
    call    ofs_delta_distance
    add     rbx, rax

    ; тело записи — сжатая дельта
    mov     rdi, r14
    mov     rsi, r15
    lea     rdx, [r12 + rbx]
    call    deflate_dyn
    add     rbx, rax

    mov     rax, rbx
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret
pack_entry_delta_end:

; Трейлер: SHA-1 всего пака. Аргументы уже в нужных регистрах для sha1.
pack_trailer:
    call    sha1
    mov     eax, 20
    ret
pack_trailer_end: