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
extern pack_header
extern pack_entry
extern pack_entry_delta
extern pack_trailer
extern delta_varint
extern delta_insert_instr
extern delta_copy_instr
extern delta_emit_copies
extern delta_flush_literals
extern delta_match_len
extern delta_hash4
extern delta_create

%include "vectors.inc"

section .bss
outbuf:  resb 128
ofs_out: resb 8
sha1_out: resb 24
pack_tail_buf: resb 24
packbuf: resb 200000
delta_out: resb 65536
delta_buf: resb 65536
delta_pos: resq 1
delta_len: resq 1
pack_tmp: resq 1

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
    jae     .pack_start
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

; --- PACK: сборка пака нашими функциями и побайтовая сверка с эталоном ---
.pack_start:
    lea     rbp, [packbuf]
    mov     edi, PACK_COUNT
    mov     rsi, rbp
    call    pack_header
    mov     r15, rax
    xor     r12d, r12d
.pack_next:
    cmp     r12d, PACK_COUNT
    jae     .pack_trailer_step
    mov     rax, r12
    shl     rax, 4
    lea     r10, [pack_table]
    add     r10, rax
    mov     edi, [r10 + 8]
    mov     esi, [r10 + 12]
    mov     rdx, [r10]
    lea     rcx, [rbp + r15]
    call    pack_entry
    add     r15, rax
    inc     r12d
    jmp     .pack_next
.pack_trailer_step:
    mov     rdi, rbp
    mov     rsi, r15
    lea     rdx, [rbp + r15]           ; трейлер пишется сразу в пак
    call    pack_trailer
    add     r15, 20
    cmp     r15, 40                ; пак длиннее заголовка и трейлера
    jb      .pack_fail
    cmp     dword [rbp], 'PACK'    ; сигнатура на месте
    jne     .pack_fail
    ; трейлер должен совпасть с SHA-1 предыдущих байт
    mov     rdi, rbp
    mov     rsi, r15
    sub     rsi, 20
    lea     rdx, [pack_tail_buf]
    call    sha1
    xor     rcx, rcx
.pack_cmp:
    cmp     rcx, 20
    jae     .pack_ok
    lea     r11, [pack_tail_buf]
    add     r11, rcx
    mov     al, [r11]
    lea     r11, [rbp]
    add     r11, r15
    sub     r11, 20
    add     r11, rcx
    cmp     al, [r11]
    jne     .pack_fail
    inc     rcx
    jmp     .pack_cmp
.pack_ok:
    mov     byte [rbx + r13], '.'
    jmp     .pack_adv
.pack_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.pack_adv:
    inc     r13d

    ; крупный объект: ветка нескольких stored-блоков (> 65535 байт)
    mov     edi, 3
    mov     esi, PACK_BIG_LEN
    lea     rdx, [pack_big_data]
    lea     rcx, [packbuf]
    call    pack_entry
    ; сжатие должно дать запись короче, чем несжатые данные плюс заголовок
    test    rax, rax
    jz      .packbig_fail
    mov     rcx, PACK_BIG_LEN
    add     rcx, 16
    cmp     rax, rcx
    jae     .packbig_fail
.packbig_ok:
    mov     byte [rbx + r13], '.'
    jmp     .packbig_adv
.packbig_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.packbig_adv:
    inc     r13d

; --- DELTA varint: значение против эталонных байт ---
.delta_varint_start:
    lea     rsi, [delta_varint_table]
    xor     r12d, r12d
.dv_next:
    cmp     r12d, DELTA_VARINT_COUNT
    jae     .delta_copy_start
    mov     r15, rsi
    mov     edi, [r15]
    lea     rsi, [delta_out]
    call    delta_varint
    cmp     eax, [r15 + 8]
    jne     .dv_fail
    lea     rdi, [delta_out]
    lea     r10, [r15 + 12]
    xor     ecx, ecx
.dv_cmp:
    cmp     ecx, eax
    jae     .dv_ok
    mov     r11b, [rdi + rcx]
    cmp     r11b, [r10 + rcx]
    jne     .dv_fail
    inc     ecx
    jmp     .dv_cmp
.dv_ok:
    mov     byte [rbx + r13], '.'
    jmp     .dv_adv
.dv_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dv_adv:
    inc     r13d
    lea     rsi, [r15 + 24]
    inc     r12d
    jmp     .dv_next

; --- DELTA copy: запись инструкции копирования ---
.delta_copy_start:
    lea     rsi, [delta_copy_table]
    xor     r12d, r12d
.dcop_next:
    cmp     r12d, DELTA_COPY_COUNT
    jae     .delta_emit_start
    mov     r15, rsi
    mov     edi, [r15]
    mov     esi, [r15 + 4]
    lea     rdx, [delta_out]
    call    delta_copy_instr
    cmp     eax, [r15 + 8]
    jne     .dcop_fail
    lea     rdi, [delta_out]
    lea     r10, [r15 + 12]
    xor     ecx, ecx
.dcop_cmp:
    cmp     ecx, eax
    jae     .dcop_ok
    mov     r11b, [rdi + rcx]
    cmp     r11b, [r10 + rcx]
    jne     .dcop_fail
    inc     ecx
    jmp     .dcop_cmp
.dcop_ok:
    mov     byte [rbx + r13], '.'
    jmp     .dcop_adv
.dcop_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dcop_adv:
    inc     r13d
    lea     rsi, [r15 + 28]
    inc     r12d
    jmp     .dcop_next

; --- DELTA emit_copies: разрезание длинного совпадения ---
.delta_emit_start:
    lea     rsi, [delta_emit_table]
    xor     r12d, r12d
.de_next:
    cmp     r12d, DELTA_EMIT_COUNT
    jae     .delta_insert_start
    mov     r15, rsi
    mov     edi, [r15]
    mov     esi, [r15 + 4]
    lea     rdx, [delta_out]
    call    delta_emit_copies
    cmp     eax, [r15 + 8]
    jne     .de_fail
    lea     rdi, [delta_out]
    lea     r10, [r15 + 12]
    xor     ecx, ecx
.de_cmp:
    cmp     ecx, eax
    jae     .de_ok
    mov     r11b, [rdi + rcx]
    cmp     r11b, [r10 + rcx]
    jne     .de_fail
    inc     ecx
    jmp     .de_cmp
.de_ok:
    mov     byte [rbx + r13], '.'
    jmp     .de_adv
.de_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.de_adv:
    inc     r13d
    lea     rsi, [r15 + 28]
    inc     r12d
    jmp     .de_next

; --- DELTA insert: блок литералов не длиннее 127 байт ---
.delta_insert_start:
    lea     rsi, [delta_insert_table]
    xor     r12d, r12d
.di_next:
    cmp     r12d, DELTA_INSERT_COUNT
    jae     .delta_flush_start
    mov     r15, rsi
    mov     rsi, [r15]
    mov     edi, [r15 + 8]
    lea     rdx, [delta_out]
    call    delta_insert_instr
    call    verify_out
    test    eax, eax
    jnz     .di_fail
    mov     byte [rbx + r13], '.'
    jmp     .di_adv
.di_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.di_adv:
    inc     r13d
    lea     rsi, [r15 + 24]
    inc     r12d
    jmp     .di_next

; --- DELTA flush_literals: разрезание литералов по 127 байт ---
.delta_flush_start:
    lea     rsi, [delta_flush_table]
    xor     r12d, r12d
.df_next:
    cmp     r12d, DELTA_FLUSH_COUNT
    jae     .delta_match_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    lea     rdx, [delta_out]
    call    delta_flush_literals
    call    verify_out
    test    eax, eax
    jnz     .df_fail
    mov     byte [rbx + r13], '.'
    jmp     .df_adv
.df_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.df_adv:
    inc     r13d
    lea     rsi, [r15 + 24]
    inc     r12d
    jmp     .df_next

; --- DELTA match_len: сколько байт совпало ---
.delta_match_start:
    lea     rsi, [delta_match_table]
    xor     r12d, r12d
.dm_next:
    cmp     r12d, DELTA_MATCH_COUNT
    jae     .delta_hash_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     rsi, [r15 + 8]
    mov     edx, [r15 + 16]
    call    delta_match_len
    cmp     eax, [r15 + 20]
    jne     .dm_fail
    mov     byte [rbx + r13], '.'
    jmp     .dm_adv
.dm_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dm_adv:
    inc     r13d
    lea     rsi, [r15 + 24]
    inc     r12d
    jmp     .dm_next

; --- DELTA hash4: номер гнезда ---
.delta_hash_start:
    lea     rsi, [delta_hash_table]
    xor     r12d, r12d
.dh_next:
    cmp     r12d, DELTA_HASH_COUNT
    jae     .delta_create_start
    mov     r15, rsi
    mov     edi, [r15]
    call    delta_hash4
    cmp     eax, [r15 + 4]
    jne     .dh_fail
    mov     byte [rbx + r13], '.'
    jmp     .dh_adv
.dh_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dh_adv:
    inc     r13d
    lea     rsi, [r15 + 8]
    inc     r12d
    jmp     .dh_next

; --- DELTA create: дельта строится, размеры в заголовке совпадают ---
.delta_create_start:
    lea     rsi, [delta_table]
    xor     r12d, r12d
.dcr_next:
    cmp     r12d, DELTA_CASE_COUNT
    jae     .delta_limit_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 16]
    mov     ecx, [r15 + 24]
    lea     r8, [delta_buf]
    call    delta_create
    test    rax, rax
    jz      .dcr_fail
    mov     [delta_len], rax
    mov     qword [delta_pos], 0
    lea     rdi, [delta_buf]
    lea     rsi, [delta_pos]
    call    parse_varint
    cmp     eax, [r15 + 8]
    jne     .dcr_fail
    lea     rdi, [delta_buf]
    lea     rsi, [delta_pos]
    call    parse_varint
    cmp     eax, [r15 + 24]
    jne     .dcr_fail
    mov     byte [rbx + r13], '.'
    jmp     .dcr_adv
.dcr_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dcr_adv:
    inc     r13d
    lea     rsi, [r15 + 32]
    inc     r12d
    jmp     .dcr_next

; --- DELTA: база длиннее предела, дельту не строим ---
.delta_limit_start:
    lea     rdi, [delta_buf]
    mov     esi, DELTA_MAX_BASE + 1
    lea     rdx, [delta_buf]
    mov     ecx, 4
    lea     r8, [delta_buf]
    call    delta_create
    test    rax, rax
    jnz     .dl_fail
    mov     byte [rbx + r13], '.'
    jmp     .dl_adv
.dl_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dl_adv:
    inc     r13d

; --- PACK: запись OFS_DELTA для реальной пары объектов ---
.delta_pack_start:
    lea     rdi, [dp_base]
    mov     esi, DP_BASE_LEN
    lea     rdx, [dp_target]
    mov     ecx, DP_TARGET_LEN
    lea     r8, [delta_buf]
    call    delta_create
    test    rax, rax
    jz      .dpack_fail
    mov     [delta_len], rax

    lea     rbp, [packbuf]
    mov     edi, 2
    mov     rsi, rbp
    call    pack_header
    mov     r15, rax

    mov     edi, 3
    mov     esi, DP_BASE_LEN
    lea     rdx, [dp_base]
    lea     rcx, [rbp + r15]
    call    pack_entry
    mov     [pack_tmp], rax
    add     r15, rax

    mov     [delta_pos], r15            ; начало записи дельты
    mov     edi, [delta_len]
    mov     esi, [pack_tmp]             ; расстояние до базового объекта
    lea     rdx, [delta_buf]
    lea     rcx, [rbp + r15]
    call    pack_entry_delta
    add     r15, rax

    mov     rdi, rbp
    mov     rsi, r15
    lea     rdx, [rbp + r15]
    call    pack_trailer
    add     r15, 20

    ; тип записи дельты должен быть 6
    mov     r10, [delta_pos]
    lea     r11, [rbp + r10]
    movzx   eax, byte [r11]
    shr     eax, 4
    and     eax, 7
    cmp     eax, 6
    jne     .dpack_fail
    mov     byte [rbx + r13], '.'
    jmp     .dpack_next
.dpack_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dpack_next:
    inc     r13d

    ; трейлер пака должен совпасть с SHA-1 предыдущих байт
    mov     rdi, rbp
    mov     rsi, r15
    sub     rsi, 20
    lea     rdx, [pack_tail_buf]
    call    sha1
    xor     ecx, ecx
.dpack_cmp:
    cmp     rcx, 20
    jae     .dpack_ok
    lea     r11, [pack_tail_buf]
    add     r11, rcx
    mov     al, [r11]
    lea     r11, [rbp]
    add     r11, r15
    sub     r11, 20
    add     r11, rcx
    cmp     al, [r11]
    jne     .dpack_fail2
    inc     rcx
    jmp     .dpack_cmp
.dpack_ok:
    mov     byte [rbx + r13], '.'
    jmp     .dpack_adv
.dpack_fail2:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dpack_adv:
    inc     r13d
    jmp     finish

; verify_out: RAX = полученная длина, R15 = запись таблицы;
; ожидаемая длина в [r15 + 12], ожидаемые байты по [r15 + 16].
; Результат: EAX = 0 — совпало, 1 — нет. Меняет rax, rcx, rdi, r10, r11.
verify_out:
    cmp     eax, [r15 + 12]
    jne     .vo_bad
    lea     rdi, [delta_out]
    mov     r10, [r15 + 16]
    xor     ecx, ecx
.vo_cmp:
    cmp     ecx, eax
    jae     .vo_good
    mov     r11b, [rdi + rcx]
    cmp     r11b, [r10 + rcx]
    jne     .vo_bad
    inc     ecx
    jmp     .vo_cmp
.vo_good:
    xor     eax, eax
    ret
.vo_bad:
    mov     eax, 1
    ret

; parse_varint: RDI = указатель, RSI = указатель на позицию -> EAX = значение.
; Меняет rax, rcx, rdx, r8.
parse_varint:
    xor     eax, eax
    xor     ecx, ecx
.pv_loop:
    mov     r8, [rsi]
    movzx   edx, byte [rdi + r8]
    inc     r8
    mov     [rsi], r8
    test    edx, 0x80
    and     edx, 0x7F
    shl     edx, cl
    or      eax, edx
    add     ecx, 7
    mov     r8, [rsi]
    dec     r8
    movzx   edx, byte [rdi + r8]
    test    edx, 0x80
    jnz     .pv_loop
    ret

finish:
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