; Харнесс без libc: системные вызовы write (1), exit (60), а также mmap (9)
; и mprotect (10) — для guard-страниц под буферами проверок границ.
; На каждую проверку печатается символ: точка — совпало, F — провал.
; Код выхода равен числу провалов.

default rel

global _start
extern crc32_update
extern crc32_finish
extern adler32_update
extern ofs_delta_distance
extern sha1
extern sha256
extern b64_decode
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
extern delta_index_builds
extern delta_index_reuses
extern delta_gen_resets
extern deflate_fixed
extern deflate_dyn
extern chain_reset
extern chain_insert
extern chain_find
extern best_len
extern best_dist
extern huff_lengths
extern deflate_multi
extern deflate_dyn_lim
extern inflate
extern inf_err
extern inf_out
extern inf_out_start
extern inf_out_end
extern inf_copy_match
extern obj_parse_header
extern obj_header_encode
extern sha_hex_to_bin
extern sha_bin_to_hex
extern commit_next_sha
extern commit_tree_sha
extern ref_name_valid
extern ref_parse_loose
extern ref_short_name
extern refs_next_packed
extern odb_idx_parse_line
extern tree_next_entry
extern tree_find_entry
extern tag_field
extern odb_idx_find
extern pack_read_header
extern pack_next_header
extern pack_read_ofs
extern pack_read_ref_delta
extern inflate_lim
extern pack_inflate_entry
extern delta_apply
extern odb_open
extern odb_get
extern odb_put
extern object_sha
extern commit_next_parent
extern commit_committer_time
extern hist_seen
extern hist_pq_push
extern hist_pq_pop
extern odb_idx_hash_build
extern odb_idx_hash_find
extern odb_get_hashed
extern odb_idx_find_s
extern tree_next_entry_s
extern odb_idx_hash_find_s
extern ref_parse_loose_s
extern refs_next_packed_s
extern commit_next_parent_s
extern tag_field_s
extern ref_short_name_s
extern ident_time
extern tag_target
extern odb_resolve_deref
extern odb_shortest_unique
extern odb_find_prefix
extern odb_shortest_prefix
extern tag_target_s
extern odb_resolve_deref_s
extern inflate_lim_s
extern inflate_head_s
extern delta_varint_s
extern obj_parse_header_s
extern odb_gitidx_find
extern odb_gitidx_find_s
extern odb_gitidx_prefix_range
extern odb_gitidx_prefix_range_s
extern pack_read_header_s
extern pack_next_header_s
extern pack_read_ofs_s
extern pack_read_ref_delta_s
extern pack_inflate_entry_s
extern ident_calendar
extern odb_prefix_candidates
extern refs_find_packed
extern get_bits
extern huff_decode
extern inf_peek
extern inf_skip
extern inf_fast_build
extern inf_fast_decode
extern inf_in
extern inf_in_end
extern inf_acc
extern inf_cnt
extern inf_out

%include "vectors.inc"

section .rodata
; Префиксы для отрицаний odb_find_prefix: не hex и 41 hex (длиннее SHA).
capi_pfx_junk: db "zzzz"
; Срез 14: 40 не-hex символов — отрицание odb_shortest_prefix.
capi_sorted_junk: times 40 db 'z'
; второй случай: старший ниббл верный, младший — нет.
capi_sorted_junk_low: db '0', 'z'
    times 38 db 0
capi_pfx_long: times 41 db '0'
; Срез 19: поток для прямых проверок inf_peek и inf_skip (0xB5 0x1B).
fh_peek_stream: db 0xB5, 0x1B

; Хранилище среза ODB IO: файлы собирает tools/vectors.py (make_store.py
; соседнего дерева), харнесс читает их системными вызовами — ядру нельзя.
odbio_idx_path: db ODBIO_IDX_PATH, 0
odbio_bin_path: db ODBIO_BIN_PATH, 0

section .bss
outbuf:  resb 8192
ofs_out: resb 8
sha1_out: resb 24
sha256_out: resb 32
b64_out: resb 256
pack_tail_buf: resb 24
packbuf: resb 200000
delta_out: resb 65536
delta_buf: resb 65536
delta_pos: resq 1
delta_len: resq 1
; Буферы проверок границ delta_match_len и delta_insert_instr.
dm_buf1: resb 64
dm_buf2: resb 64
gen_fail: resd 1
gen_resets0: resd 1
reuse_builds: resd 1
reuse_reuses: resd 1
pack_tmp: resq 1
test_freq: resd 24
test_lens: resb 24
dyn_i: resd 1
inf_outbuf: resb 300000
; --- БЫСТРЫЙ ХАФФМАН (срез 19): таблица, потоки и сверки двух декодеров ---
fh_fasttab:    resd 512          ; таблица inf_fast_build (2 КБ)
icm_buf:       resb 128          ; буфер прямой проверки inf_copy_match
fh_sym_c:      resd FH_STEPS     ; символы канонического прохода
fh_sym_f:      resd FH_STEPS     ; символы быстрого прохода
fh_used_c:     resd FH_STEPS     ; израсходовано бит на шаг (канон)
fh_used_f:     resd FH_STEPS     ; израсходовано бит на шаг (быстро)
fh_ptr:        resq 1            ; запись текущего случая в fh_table
fh_stream:     resq 1
fh_stream_len: resq 1
fh_counts:     resq 1
fh_syms:       resq 1
fh_sym_out:    resq 1
fh_used_out:   resq 1
fh_fast:       resd 1            ; 1 — inf_fast_decode, 0 — huff_decode
fh_steps:      resd 1
fh_code:       resd 1
fh_steps_c:    resd 1
fh_steps_f:    resd 1
fh_code_c:     resd 1
fh_code_f:     resd 1
fh_expect_err:   resd 1
fh_expect_steps: resd 1
fh_expect_build: resd 1
; Буфер и ожидания проверок chain_find: границы блочного сравнения.
cf_buf:      resb 40960
cf_guard_base: resq 1
cf_exp_len:  resd 1
cf_exp_dist: resd 1
cf_ok:       resd 1
; Буферы объектной модели: объект целиком, наш заголовок, hex и sha.
obj_objbuf:  resb 8192
obj_hdrbuf:  resb 64
obj_hexbuf:  resb 64
obj_binbuf:  resb 64
obj_sha_out: resb 24
obj_mark_idx: resd 1
; Буферы слоя ссылок: sha из ref_parse_loose, sha из hex и индекс записи.
ref_loose_bin: resb 20
ref_hex_bin:   resb 20
ref_rec_idx:   resd 1
; Счётчики слоя odb: номер записи дерева и номер ключевого слова тега.
odb_entry_idx: resd 1
odb_kw_idx:    resd 1
; Проход по паку: конец данных, текущая запись и её номер.
pr_end: resq 1
pr_ent: resq 1
pr_idx: resd 1
; --- PACK INFLATE: арена тел записей, guard-буферы, состояние прохода ---
; Арена держит тела записей текущего пака: дельта применяется к телу базы,
; уже развёрнутому цепочкой, поэтому тела копятся по номеру записи.
pi_arena:     resb PACKINFLATE_ARENA
; Без guard (mmap не удался): области того же размера. Их двадцать
; три: три у pack inflate, девять у ODB IO, четыре у IDXHASH, три у истории
; и четыре у CAPI (срез 11: тело идентичности, тело тега, 40 hex, 20 байт
; результата); запас GUARD_FALLBACK_COUNT = 28 — на будущие разделы.
pi_fallback:  resb GUARD_FALLBACK_REGION * GUARD_FALLBACK_COUNT
pi_fb_used:   resd 1
pi_ptr:       resq PACKINFLATE_ENTRY_MAX
pi_len:       resq PACKINFLATE_ENTRY_MAX
pi_grd_in:    resq 1
pi_grd_a:     resq 1
pi_grd_o:     resq 1
pi_used:      resq 1
pi_ent:       resq 1
pi_stream:    resq 1
pi_ret:       resq 1
pi_end:       resq 1
pi_base_ptr:  resq 1
pi_base_len:  resq 1
pi_delta_ptr: resq 1
pi_delta_len: resq 1
pi_res_len:   resq 1
pi_idx:       resd 1
pil_stream:   resq 1
dan_base:     resq 1
dan_delta:    resq 1
; --- ODB IO: запросы, контексты callback'ов и guard-области ---
; Файлы хранилища читаются с диска (ядру это запрещено), тело и строку
; индекса ему подают callback'и. Буферы, которые они трогают, прижаты к
; guard-страницам: чтение и запись кончаются ровно на PROT_NONE.
oi_open_req:     resq 2          ; {адрес idx, длина idx}
oi_get_req:      resq 7          ; запрос odb_get
oi_put_req:      resq 8          ; запрос odb_put
oi_sha_req:      resq 4          ; запрос object_sha
oi_idx_guard:    resq 1          ; guard-страница за objects.idx
oi_idx_len:      resq 1
oi_bin_guard:    resq 1          ; guard-страница за objects.bin
oi_bin_len:      resq 1
oi_get_guard:    resq 1          ; guard-страница за буфером чтения
oi_putbin_guard: resq 1          ; guard-страница за построенным bin
oi_putidx_guard: resq 1          ; guard-страница за построенным idx
oi_line_guard:   resq 1          ; guard-страница за буфером строки
oi_bad_guard:    resq 1          ; guard-страница за битым индексом
oi_noeol_guard:  resq 1          ; guard-страница за индексом без \n в конце
oi_absent_guard: resq 1          ; guard-страница за 40 hex отсутствующего
oi_read_ctx:     resq 3          ; {данные, длина, вызовов}
oi_ctx:          resq 6          ; {bin: начало, длина, предел;
                                 ;  idx: начало, длина, предел}
oi_ctx_big:      resq 6          ; то же для строки с 19-значным смещением
oi_cur_idx:      resq 1          ; откуда odb_get берёт индекс
oi_cur_idx_len:  resq 1
oi_before:       resq 1          ; длина idx до записи очередного объекта
oi_sha_out:      resb 24         ; 20 байт SHA от object_sha

; --- IDXHASH: таблица гнёзд, синтетический индекс и guard-области ---
; Индекс хранилища читается с диска (oi_idx_guard) и лежит вплотную к
; guard-странице; синтетический индекс, его испорченный вариант и таблица
; синтетики тоже прижаты к PROT_NONE: чтение и запись кончаются на границе.
ih_store_table: resb 8 << IDXHASH_STORE_BITS   ; таблица по индексу хранилища
ih_synth_table: resq 1           ; таблица синтетики у guard-страницы
ih_grd_table:   resq 1           ; guard-страница за ней
ih_synth_grd:   resq 1           ; guard-страница за синтетическим индексом
ih_bad_grd:     resq 1           ; guard-страница за индексом с битой строкой
ih_broken_grd:  resq 1           ; guard-страница за испорченным индексом
ih_req_build:   resq 4           ; {idx, длина, таблица, число бит}
ih_req_find:    resq 5           ; {idx, длина, таблица, число бит, 40 hex}
ih_req_get:     resq 9           ; odb_get_hashed: odb_get плюс таблица и биты
ih_req_idx_s:   resq 4           ; odb_idx_find_s
ih_req_hash_s:  resq 6           ; odb_idx_hash_find_s
ih_req_tree:    resq 4           ; tree_next_entry_s
ih_out:         resq 4           ; структурный результат обёрток
ih_cursor:      resq 1           ; курсор перечисления дерева
ih_req_cursor:  resq 1           ; курсор в запросе tree_next_entry_s
ih_case:        resq 1           ; номер записи таблицы поиска
ih_entries:     resq 1           ; записей дерева перечислено
ih_hex:         resb 64          ; 40 hex текущего запроса
ih_sha_out:     resb 24          ; 20 байт SHA записи дерева

; --- HISTORY: запросы, таблица «уже видели», очередь и буферы тел ---
; Хранилище каждого репозитория (idx и bin) собрано make_store.py и лежит в
; .rodata: тела коммитов харнесс отдаёт odb_get из памяти своим callback'ом,
; файлов ядру читать не нужно. Буферы тел — HIST_BODY_MAX байт (самое большое
; тело коммита в векторах).
%define HIST_QUEUE_MAX 128        ; записей в очереди обхода
%define HIST_SEQ_MAX   128        ; длина собранной последовательности
hi_seen_table:  resb 24 << HIST_SEEN_BITS   ; таблица «уже видели» обхода
hi_seen_small:  resb 24 << HIST_COLL_BITS   ; малая: полнота и пробирование
hi_seen_req:    resb 40          ; {таблица, число бит, 20 байт SHA}
hi_pq_req:      resb 40          ; {очередь, время, 20 байт SHA}
hi_pop_req:     resb 24          ; {очередь, буфер времени, буфер SHA}
hi_queue:       resb 16 + 28 * HIST_QUEUE_MAX
hi_queue_small: resb 16 + 28 * 4
hi_time_out:    resq 1           ; время извлечённого коммита
hi_sha_out:     resb 20          ; SHA извлечённого коммита
hi_parent_sha:  resb 20          ; SHA родителя (бинарный)
hi_body:        resb HIST_BODY_MAX          ; тело текущего коммита
hi_body2:       resb HIST_BODY_MAX          ; тело родителя на время обхода
hi_hex:         resb 64          ; 40 hex текущего коммита
hi_get_req:     resq 7           ; запрос odb_get
hi_read_ctx:    resq 3           ; {данные, длина, вызовов}
hi_seq:         resb 20 * HIST_SEQ_MAX      ; SHA обхода в порядке выдачи
hi_seq_time:    resq HIST_SEQ_MAX           ; их время коммитера
hi_outn:        resq 1           ; сколько коммитов уже выдано
hi_repo:        resq 1           ; номер репозитория
hi_start:       resq 1           ; номер стартовой точки
hi_commit:      resq 1           ; номер коммита в таблице
hi_case:        resq 1           ; номер синтетического случая
hi_cursor:      resq 1           ; курсор разбора заголовка
hi_len:         resq 1           ; длина тела текущего коммита
hi_limit:       resq 1           ; предел шагов обхода
hi_steps:       resq 1           ; шагов обхода сделано
hi_cur_start:   resq 1           ; запись текущего старта
hi_cur_idx:     resq 1           ; индекс хранилища текущего репозитория
hi_cur_idx_len: resq 1
hi_par_hex:     resq 1           ; 40 hex родителя в теле текущего коммита
hi_grd_body:    resq 1           ; тело коммита вплотную к guard-странице
hi_grd_seen:    resq 1           ; запрос hist_seen у guard-страницы

; --- CAPI (срез 11): запросы обёрток и новых функций, их результаты ---
; Запрос обёрток и новых функций — один буфер capi_req (88 байт: самое
; длинное поле — вместимость буфера тела у odb_resolve_deref). Результаты
; держатся в capi_out (регистровая функция) и capi_out2 (обёртка), чтобы
; сверка шла по двум разным местам.
capi_req:        resq 11         ; запрос обёрток и функций ядра
capi_out:        resq 4          ; ответ регистровой функции
capi_out2:       resq 4          ; ответ обёртки со структурным выходом
capi_ident_out:  resq 3          ; {секунды, смещение, флаг} от ident_time
capi_cursor:     resq 1          ; курсор регистровой функции
capi_cursor2:    resq 1          ; курсор обёртки
capi_case:       resq 1          ; номер записи таблицы
capi_len_out:    resq 1          ; длина префикса от odb_shortest_unique
capi_type_out:   resq 1          ; тип цели от обёрток _s (срез 14)
capi_deref_slots: resb 8 << CAPI_DEREF_BITS   ; таблица гнёзд хранилища тегов
capi_body:       resb CAPI_TAG_BODY_MAX       ; буфер тела тега
capi_buf20:      resb 24         ; 20 байт результата (SHA цели или префикса)
capi_cal_buf:    resb CAPI_CAL_CAP ; буфер текста ident_calendar
capi_cand_buf:   resb 20 * CAPI_CAND_CAP ; кандидаты неоднозначного префикса
capi_rfp_out:    resq 3          ; {40 hex, имя, длина} от refs_find_packed
capi_ctx:        resq 3          ; {данные, длина, вызовов} для callback'а
capi_grd_ident:  resq 1          ; тело идентичности у guard-страницы
capi_grd_tag:    resq 1          ; тело тега у guard-страницы
capi_grd_hex:    resq 1          ; 40 hex у guard-страницы
capi_grd_buf:    resq 1          ; 20 байт результата у guard-страницы
capi_pfx_upper:  resb 16         ; тот же префикс заглавными hex

; --- CAPI (срез 21): обёртки inflate_lim_s и obj_parse_header_s ---
; Запрос обёртки — 5 полей по 8 байт, структура результата — 3 поля (у
; obj_parse_header_s используются первые два). Мусор в структуре перед вызовом
; показывает, что обёртка пишет все поля, а при битом запросе — ни одного.
%define CAPI21_SENTINEL 0x5A5A5A5A
capi21_req:      resq 5          ; запрос обёртки среза 21
capi21_res:      resq 3          ; структура результата обёртки
capi21_ref:      resq 2          ; эталон регистровой функции {тип, смещение}
capi21_stream:   resq 1          ; начало копии входа у guard-страницы
capi21_grd_in:   resq 1          ; guard-страница входа (поток и хвост)
capi21_fill:     resb 8          ; 8 байт мусора для битых запросов
capi21_outbuf:   resb CAPI21_OUT_MAX + 8 ; буфер вывода обёртки

; --- CAPI (срез 25a): обёртки inflate_head_s и delta_varint_s ---
; Запрос — 5 полей (самое длинное — у inflate_head_s), структура результата —
; 4 поля. Вход (поток с хвостом и данные varint) копируется вплотную к
; guard-странице: чтение за переданной длиной — падение. Мусор в структуре
; перед вызовом показывает, что обёртка пишет все поля, а при битом запросе —
; ни одного.
%define CAPI25_SENT 0x5A5A5A5A
capi25_req:     resq 5           ; запрос обёрток среза 25a
capi25_res:     resq 4           ; структура результата обёрток
capi25_grd_in:  resq 1           ; guard-страница входа (поток и данные varint)
capi25_stream:  resq 1           ; начало копии входа
capi25_written: resq 1           ; сколько байт вывода дописано (по inf_out)
capi25_outbuf:  resb CAPI25_OUT_MAX + 8 ; буфер вывода inflate_head_s
capi25_fill:    resb 8           ; 8 байт мусора для битых запросов

; --- GITIDX (срез 23a): .idx v2 пака, запросы обёрток и их результаты ---
; Запрос обёртки — 6 полей (самое длинное — у pack_inflate_entry_s), структура
; результата — 4 поля. Мусор в структуре перед вызовом показывает, что обёртка
; пишет все поля, а при битом запросе — ни одного. Копия .idx прижата к
; guard-странице: чтение за переданной длиной — падение, а не чужие байты.
%define GI_SENT 0x5A5A5A5A
gi_req:      resq 6              ; запрос обёртки среза 23a
gi_res:      resq 4              ; структура результата обёртки
gi_ref:      resq 4              ; эталон регистровой функции
gi_grd:      resq 1              ; guard-страница копии индекса
gi_end:      resq 1              ; конец данных пака (без трейлера)
gi_cur:      resq 1              ; запись таблицы пака или адрес курсора
gi_ent:      resd 1              ; номер записи пака

section .text
_start:
    lea     rbx, [outbuf]
    lea     rsi, [vector_table]
    xor     r12d, r12d
    xor     r13d, r13d
    xor     r14d, r14d
.next_vector:
    cmp     r12d, VECTOR_COUNT
    jae     .ad26_start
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

; --- ADLER-32 (срез 26): блоки NMAX, развёртка, хвосты и границы ---
; Таблица adler_case_table (tools/vectors.py:adler_cases) — 32 байта на запись:
; данные, start, end, начальный adler, эталон zlib.adler32. Покрывают все
; остатки развёртки 0..15 (длины 1..16), поддиапазон со start > 0, пустой
; диапазон (start == end), продолжение с ненулевым adler, границы блока
; NMAX = 5552 (5551, 5552, 5553) и ровно два полных блока (11104).
.ad26_start:
    lea     rsi, [adler_case_table]
    xor     r12d, r12d
.ad26_next:
    cmp     r12d, ADLER_COUNT
    jae     .ofs_start
    mov     r15, rsi
    mov     rsi, [r15]              ; данные
    mov     rdx, [r15 + 8]          ; start
    mov     rcx, [r15 + 16]         ; end
    mov     edi, [r15 + 24]         ; начальный adler
    call    adler32_update
    cmp     eax, [r15 + 28]         ; эталон zlib.adler32
    jne     .ad26_fail
    mov     byte [rbx + r13], '.'
    jmp     .ad26_case_next
.ad26_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.ad26_case_next:
    inc     r13d
    lea     rsi, [r15 + 32]
    inc     r12d
    jmp     .ad26_next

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
    jae     .sha256_start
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

; --- SHA-256: дайджест против эталона hashlib ---
.sha256_start:
    lea     rsi, [sha256_table]
    xor     r12d, r12d
.sha256_next:
    cmp     r12d, SHA256_COUNT
    jae     .pack_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    lea     rdx, [sha256_out]
    call    sha256
    lea     rdi, [sha256_out]
    lea     r10, [r15 + 12]
    xor     ecx, ecx
.sha256_cmp:
    cmp     ecx, 32
    jae     .sha256_ok
    lea     r11, [rdi + rcx]
    mov     al, [r11]
    lea     r11, [r10 + rcx]
    cmp     al, [r11]
    jne     .sha256_fail
    inc     ecx
    jmp     .sha256_cmp
.sha256_ok:
    mov     byte [rbx + r13], '.'
    jmp     .sha256_adv
.sha256_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.sha256_adv:
    inc     r13d
    lea     rsi, [r15 + 44]
    inc     r12d
    jmp     .sha256_next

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
    jae     .mr_block_start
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

; --- DELTA match_len: блочное сравнение SSE2 и границы буферов ---
; Блочный путь (предел >= 16 байт) и защита от чтения за концом: буферы
; упираются в страницу PROT_NONE, любое чтение за край роняет харнесс.
%macro MATCH_CHECK 4
    lea     rdi, [%1]
    lea     rsi, [%2]
    mov     edx, %3
    mov     ecx, %4
    call    check_match
%endmacro

.mr_block_start:
    ; dm_buf1[i] = (i * 7 + 1) & 0xFF; dm_buf2 = копия
    lea     rdi, [dm_buf1]
    xor     ecx, ecx
.mr_fill:
    mov     eax, ecx
    imul    eax, eax, 7
    inc     eax
    mov     [rdi + rcx], al
    inc     ecx
    cmp     ecx, 64
    jb      .mr_fill
    lea     rsi, [dm_buf1]
    lea     rdi, [dm_buf2]
    mov     ecx, 64
    rep     movsb

    MATCH_CHECK dm_buf1, dm_buf2, 0, 0
    MATCH_CHECK dm_buf1, dm_buf2, 15, 15
    MATCH_CHECK dm_buf1, dm_buf2, 16, 16
    MATCH_CHECK dm_buf1, dm_buf2, 32, 32
    MATCH_CHECK dm_buf1, dm_buf2, 33, 33
    MATCH_CHECK dm_buf1, dm_buf2, 64, 64

    ; несовпадения в разных байтах блока и в хвосте
    mov     al, [dm_buf1 + 0]
    xor     al, 0xFF
    mov     [dm_buf2 + 0], al
    MATCH_CHECK dm_buf1, dm_buf2, 16, 0
    mov     al, [dm_buf1 + 0]
    mov     [dm_buf2 + 0], al

    mov     al, [dm_buf1 + 5]
    xor     al, 0xFF
    mov     [dm_buf2 + 5], al
    MATCH_CHECK dm_buf1, dm_buf2, 16, 5
    mov     al, [dm_buf1 + 5]
    mov     [dm_buf2 + 5], al

    mov     al, [dm_buf1 + 15]
    xor     al, 0xFF
    mov     [dm_buf2 + 15], al
    MATCH_CHECK dm_buf1, dm_buf2, 16, 15
    mov     al, [dm_buf1 + 15]
    mov     [dm_buf2 + 15], al

    mov     al, [dm_buf1 + 16]
    xor     al, 0xFF
    mov     [dm_buf2 + 16], al
    MATCH_CHECK dm_buf1, dm_buf2, 17, 16
    MATCH_CHECK dm_buf1, dm_buf2, 20, 16
    mov     al, [dm_buf1 + 16]
    mov     [dm_buf2 + 16], al

    mov     al, [dm_buf1 + 19]
    xor     al, 0xFF
    mov     [dm_buf2 + 19], al
    MATCH_CHECK dm_buf1, dm_buf2, 20, 19
    mov     al, [dm_buf1 + 19]
    mov     [dm_buf2 + 19], al

    mov     al, [dm_buf1 + 31]
    xor     al, 0xFF
    mov     [dm_buf2 + 31], al
    MATCH_CHECK dm_buf1, dm_buf2, 32, 31
    mov     al, [dm_buf1 + 31]
    mov     [dm_buf2 + 31], al

    mov     al, [dm_buf1 + 32]
    xor     al, 0xFF
    mov     [dm_buf2 + 32], al
    MATCH_CHECK dm_buf1, dm_buf2, 33, 32
    mov     al, [dm_buf1 + 32]
    mov     [dm_buf2 + 32], al

    ; --- граница: 4 страницы [rw][none][rw][none] ---
.mr_guard_start:
    mov     rax, 9                ; mmap
    xor     edi, edi
    mov     esi, 16384
    mov     edx, 3                ; PROT_READ|PROT_WRITE
    mov     r10d, 0x22            ; MAP_PRIVATE|MAP_ANONYMOUS
    mov     r8, -1
    xor     r9d, r9d
    syscall
    test    rax, rax
    js      .mr_guard_setup_fail
    mov     rbp, rax
    xor     ecx, ecx
.mr_guard_fill:
    mov     [rbp + rcx], cl
    lea     rdx, [rcx + 8192]
    mov     [rbp + rdx], cl
    inc     ecx
    cmp     ecx, 4096
    jb      .mr_guard_fill
    mov     rax, 10               ; mprotect: вторая страница PROT_NONE
    lea     rdi, [rbp + 4096]
    mov     esi, 4096
    xor     edx, edx
    syscall
    test    rax, rax
    js      .mr_guard_setup_fail
    mov     rax, 10               ; и четвёртая
    lea     rdi, [rbp + 12288]
    mov     esi, 4096
    xor     edx, edx
    syscall
    test    rax, rax
    js      .mr_guard_setup_fail

    ; 16 байт ровно до края: блочное чтение не выходит за страницу
    lea     rdi, [rbp + 4096 - 16]
    lea     rsi, [rbp + 12288 - 16]
    mov     edx, 16
    mov     ecx, 16
    call    check_match
    ; 15 байт: блок запрещён — 16-байтное чтение попало бы в PROT_NONE
    lea     rdi, [rbp + 4096 - 15]
    lea     rsi, [rbp + 12288 - 15]
    mov     edx, 15
    mov     ecx, 15
    call    check_match
    ; 8 байт у края
    lea     rdi, [rbp + 4096 - 8]
    lea     rsi, [rbp + 12288 - 8]
    mov     edx, 8
    mov     ecx, 8
    call    check_match
    ; несовпадение в последнем байте блока у края
    mov     al, [rbp + 12288 - 1]
    xor     al, 0xFF
    mov     [rbp + 12288 - 1], al
    lea     rdi, [rbp + 4096 - 16]
    lea     rsi, [rbp + 12288 - 16]
    mov     edx, 16
    mov     ecx, 15
    call    check_match
    mov     al, [rbp + 12288 - 1]
    xor     al, 0xFF
    mov     [rbp + 12288 - 1], al

    ; insert: источник упирается в край, чтение за край недопустимо
    lea     rdi, [rbp + 4096 - 1]
    mov     esi, 1
    lea     rdx, [delta_out]
    call    check_insert
    lea     rdi, [rbp + 4096 - 8]
    mov     esi, 8
    lea     rdx, [delta_out]
    call    check_insert
    lea     rdi, [rbp + 4096 - 9]
    mov     esi, 9
    lea     rdx, [delta_out]
    call    check_insert
    lea     rdi, [rbp + 4096 - 16]
    mov     esi, 16
    lea     rdx, [delta_out]
    call    check_insert
    jmp     .delta_hash_start

.mr_guard_setup_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
    inc     r13d
    jmp     .delta_hash_start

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
    xor     r9d, r9d               ; предела вывода нет (max_size = 0)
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
    xor     r9d, r9d               ; предела вывода нет (max_size = 0)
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
    xor     r9d, r9d               ; предела вывода нет (max_size = 0)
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

; --- DELTA: переполнение поколения на чередовании двух баз ---
; Кэш последней базы (src/delta.asm) не даёт растить поколение на повторе
; одной и той же пары, поэтому цикл чередует две разные пары delta_table:
; пара 0 («same») и пара 1 («empty_target»). Каждый вызов приходит с другой
; базой, поколение растёт на каждый вызов, и за 8200 вызовов полный сброс
; таблицы гарантированно исполняется. Дельта каждого вызова сверяется с
; моделью tools/vectors.py:delta_model, поэтому обе пары проверены и после
; сброса (все итерации после него). Счётчик delta_gen_resets подтверждает,
; что ветка сброса действительно была пройдена.
; До цикла харнесс зовёт delta_create 13 раз (11 случаев create, предел базы,
; пак с дельтой) — у каждого своя база, поэтому на входе в цикл поколение 13,
; а сброс приходится на 8179-ю итерацию.
%define DELTA_GEN_CALLS 8200
%define DELTA_GEN_MODEL_A_LEN 4
%define DELTA_GEN_MODEL_B_LEN 2
.delta_gen_start:
    mov     eax, [delta_gen_resets]
    mov     [gen_resets0], eax
    mov     dword [gen_fail], 0
    xor     r12d, r12d             ; 0 — пара 0, 1 — пара 1
    mov     ebp, DELTA_GEN_CALLS   ; граница цикла: 8200 вызовов подряд
.dgen_loop:
    lea     r15, [delta_table]
    test    r12d, r12d
    jz      .dgen_pair
    add     r15, 32                ; следующая запись таблицы (32 байта)
.dgen_pair:
    mov     rdi, [r15]             ; база
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 16]        ; цель
    mov     ecx, [r15 + 24]
    lea     r8, [delta_buf]
    xor     r9d, r9d               ; предела вывода нет (max_size = 0)
    call    delta_create
    ; ожидаемая модель пары
    test    r12d, r12d
    jnz     .dgen_model_b
    lea     r10, [delta_gen_model_a]
    mov     edx, DELTA_GEN_MODEL_A_LEN
    jmp     .dgen_check
.dgen_model_b:
    lea     r10, [delta_gen_model_b]
    mov     edx, DELTA_GEN_MODEL_B_LEN
.dgen_check:
    test    rax, rax
    jz      .dgen_bad
    cmp     eax, edx
    jne     .dgen_bad
    lea     rdi, [delta_buf]
    xor     ecx, ecx
.dgen_cmp:
    cmp     ecx, eax
    jae     .dgen_ok
    mov     r11b, [rdi + rcx]
    cmp     r11b, [r10 + rcx]
    jne     .dgen_bad
    inc     ecx
    jmp     .dgen_cmp
.dgen_bad:
    mov     dword [gen_fail], 1    ; цикл продолжается: сброс должен случиться
.dgen_ok:
    xor     r12d, 1                ; чередуем пары
    dec     ebp                    ; ebp == 0 на последней итерации
    jnz     .dgen_loop
    ; весь цикл: ни одного расхождения с моделью и ни одного сбоя вызова
    cmp     dword [gen_fail], 0
    jne     .dgen_fail
    ; сброс обязан был случиться хотя бы раз: 8200 инкрементов от 13
    ; переполняют 13-битный счётчик поколений (8191 значение)
    mov     eax, [delta_gen_resets]
    sub     eax, [gen_resets0]
    test    eax, eax
    jz      .dgen_fail
    mov     byte [rbx + r13], '.'
    jmp     .dgen_adv
.dgen_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dgen_adv:
    inc     r13d

; --- DELTA: повтор базы — индекс переиспользуется, дельта та же ---
; Две последовательные пары вызовов с одной базой. Первый вызов строит
; индекс, второй обязан пойти путём кэша: дельта побайтово та же, счётчик
; построений не растёт, счётчик переиспользований растёт на единицу.
.delta_reuse_start:
    mov     eax, [delta_index_builds]
    mov     [reuse_builds], eax
    mov     eax, [delta_index_reuses]
    mov     [reuse_reuses], eax
    lea     r15, [delta_table]     ; пара 0: база и цель «hello world, git!\n»
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 16]
    mov     ecx, [r15 + 24]
    lea     r8, [delta_out]        ; первая дельта — в отдельный буфер
    xor     r9d, r9d               ; предела вывода нет (max_size = 0)
    call    delta_create
    test    rax, rax
    jz      .dru_fail
    mov     [delta_len], rax
    ; первый вызов обязан построить индекс ровно один раз
    mov     eax, [delta_index_builds]
    sub     eax, [reuse_builds]
    cmp     eax, 1
    jne     .dru_fail
    ; второй вызов с той же парой — во второй буфер
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 16]
    mov     ecx, [r15 + 24]
    lea     r8, [delta_buf]
    xor     r9d, r9d               ; предела вывода нет (max_size = 0)
    call    delta_create
    test    rax, rax
    jz      .dru_fail
    cmp     eax, [delta_len]
    jne     .dru_fail
    ; байты обеих дельт обязаны совпасть
    lea     rdi, [delta_out]
    lea     rsi, [delta_buf]
    xor     ecx, ecx
.dru_cmp:
    cmp     ecx, eax
    jae     .dru_counters
    mov     r11b, [rdi + rcx]
    cmp     r11b, [rsi + rcx]
    jne     .dru_fail
    inc     ecx
    jmp     .dru_cmp
.dru_counters:
    ; индекс не перестраивался (построений по-прежнему одно), кэш сработал
    mov     eax, [delta_index_builds]
    sub     eax, [reuse_builds]
    cmp     eax, 1
    jne     .dru_fail
    mov     eax, [delta_index_reuses]
    sub     eax, [reuse_reuses]
    cmp     eax, 1
    jne     .dru_fail
    mov     byte [rbx + r13], '.'
    jmp     .dru_adv
.dru_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dru_adv:
    inc     r13d

; --- DELTA: предел вывода max_size (срез 50, как у git create_delta) ---
; Пара «shift» из delta_table (64 байта базы и цели, дельта с копиями и
; литералами): сначала дельта без предела, затем четыре вызова с пределом.
;   1) max_size = длине дельты  — дельта та же байт в байт (git: outpos >
;      max_size — отказ, равенство допускается);
;   2) max_size = длина - 1     — отказ (RAX = 0), байты буфера не в счёт;
;   3) max_size = 1             — отказ: заголовок дельты уже длиннее;
;   4) max_size = 0             — предел не задан, дельта как в первом вызове.
; Пара берётся по индексу 10 (последняя в delta_table, «shift»).
.delta_max_start:
    lea     r15, [delta_table + 10 * 32]
    ; 1) без предела: дельта есть, её длина запоминается в delta_len
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 16]
    mov     ecx, [r15 + 24]
    lea     r8, [delta_buf]
    xor     r9d, r9d                 ; предела вывода нет
    call    delta_create
    test    rax, rax
    jz      .dmx_f0
    mov     [delta_len], rax
    mov     byte [rbx + r13], '.'
    jmp     .dmx_t2
.dmx_f0:
    ; дельты без предела нет — все пять проверок раздела провалены
    mov     byte [rbx + r13], 'F'
    mov     byte [rbx + r13 + 1], 'F'
    mov     byte [rbx + r13 + 2], 'F'
    mov     byte [rbx + r13 + 3], 'F'
    mov     byte [rbx + r13 + 4], 'F'
    add     r14d, 5
    add     r13d, 5
    jmp     .dmx_f5               ; конец раздела
.dmx_t2:
    inc     r13d
    ; 2) предел ровно по длине дельты: дельта обязана совпасть байт в байт
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 16]
    mov     ecx, [r15 + 24]
    lea     r8, [delta_out]
    mov     r9d, [delta_len]
    call    delta_create
    cmp     rax, [delta_len]
    jne     .dmx_f1
    lea     rdi, [delta_buf]
    lea     rsi, [delta_out]
    xor     ecx, ecx
.dmx_cmp:
    cmp     ecx, eax
    jae     .dmx_t3
    mov     r11b, [rdi + rcx]
    cmp     r11b, [rsi + rcx]
    jne     .dmx_f1
    inc     ecx
    jmp     .dmx_cmp
.dmx_f1:
    mov     byte [rbx + r13], 'F'
    inc     r14d
    jmp     .dmx_t3
.dmx_t3:
    mov     byte [rbx + r13], '.'
    inc     r13d
    ; 3) предел на байт меньше длины дельты — отказ (RAX = 0)
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 16]
    mov     ecx, [r15 + 24]
    lea     r8, [delta_out]
    mov     r9d, [delta_len]
    dec     r9d
    call    delta_create
    test    rax, rax
    jnz     .dmx_f2
    mov     byte [rbx + r13], '.'
    jmp     .dmx_t4
.dmx_f2:
    mov     byte [rbx + r13], 'F'
    inc     r14d
    jmp     .dmx_t4
.dmx_t4:
    inc     r13d
    ; 4) предел 1 байт: заголовок дельты (два varint) длиннее — отказ
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 16]
    mov     ecx, [r15 + 24]
    lea     r8, [delta_out]
    mov     r9d, 1
    call    delta_create
    test    rax, rax
    jnz     .dmx_f3
    mov     byte [rbx + r13], '.'
    jmp     .dmx_t5
.dmx_f3:
    mov     byte [rbx + r13], 'F'
    inc     r14d
    jmp     .dmx_t5
.dmx_t5:
    inc     r13d
    ; 5) предел 0 — предела нет: дельта та же, что в первом вызове
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 16]
    mov     ecx, [r15 + 24]
    lea     r8, [delta_out]
    xor     r9d, r9d
    call    delta_create
    cmp     rax, [delta_len]
    jne     .dmx_f4
    mov     byte [rbx + r13], '.'
    jmp     .dmx_f5
.dmx_f4:
    mov     byte [rbx + r13], 'F'
    inc     r14d
    jmp     .dmx_f5
.dmx_f5:
    inc     r13d

; --- ДИНАМИЧЕСКИЙ ХАФФМАН: не хуже фиксированного и меньше данных ---
.dyn_start:
    ; фиксированный путь напрямую
    lea     rdi, [huff_data_3]
    mov     esi, HUFF_LEN_3
    lea     rdx, [delta_out]
    call    deflate_fixed
    mov     [delta_len], rax
    ; общий вход: сам выбирает блок
    lea     rdi, [huff_data_3]
    mov     esi, HUFF_LEN_3
    lea     rdx, [delta_buf]
    call    deflate_dyn
    cmp     rax, [delta_len]
    ja      .dyn_fail
    cmp     rax, HUFF_LEN_3
    jae     .dyn_fail
    mov     byte [rbx + r13], '.'
    jmp     .dyn_adv
.dyn_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dyn_adv:
    inc     r13d

    ; ограничитель длин: частоты Фибоначчи дают дерево глубже предела
    mov     dword [test_freq + 0], 1
    mov     dword [test_freq + 4], 1
    mov     dword [test_freq + 8], 2
    mov     dword [test_freq + 12], 3
    mov     dword [test_freq + 16], 5
    mov     dword [test_freq + 20], 8
    mov     dword [test_freq + 24], 13
    mov     dword [test_freq + 28], 21
    mov     dword [test_freq + 32], 34
    mov     dword [test_freq + 36], 55
    mov     dword [test_freq + 40], 89
    mov     dword [test_freq + 44], 144
    mov     dword [test_freq + 48], 233
    mov     dword [test_freq + 52], 377
    mov     dword [test_freq + 56], 610
    mov     dword [test_freq + 60], 987
    mov     dword [test_freq + 64], 1597
    lea     rdi, [test_freq]
    mov     esi, 17
    mov     edx, 15
    lea     rcx, [test_lens]
    call    huff_lengths
    cmp     eax, 15
    ja      .dyn_fail2
    xor     r10d, r10d
    mov     dword [dyn_i], 0
.dyn_kraft:
    mov     ecx, [dyn_i]
    cmp     ecx, 17
    jae     .dyn_kraft_done
    movzx   eax, byte [test_lens + rcx]
    test    eax, eax
    jz      .dyn_fail2
    mov     r11d, 15
    sub     r11d, eax
    mov     eax, 1
    mov     ecx, r11d
    shl     eax, cl
    add     r10d, eax
    inc     dword [dyn_i]
    jmp     .dyn_kraft
.dyn_kraft_done:
    cmp     r10d, 32768
    jne     .dyn_fail2
    mov     byte [rbx + r13], '.'
    jmp     .dyn_adv2
.dyn_fail2:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dyn_adv2:
    inc     r13d

    ; несколько блоков: предел 300 байт на том же текстовом векторе
    lea     rdi, [huff_data_3]
    mov     esi, HUFF_LEN_3
    lea     rdx, [delta_buf]
    mov     ecx, 300
    call    deflate_multi
    cmp     rax, HUFF_LEN_3
    jae     .dyn_fail3
    mov     byte [rbx + r13], '.'
    jmp     .dyn_adv3
.dyn_fail3:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dyn_adv3:
    inc     r13d

    ; тот же вход, но с малым пределом блока: путь нескольких блоков
    lea     rdi, [huff_data_3]
    mov     esi, HUFF_LEN_3
    lea     rdx, [delta_buf]
    mov     ecx, 300
    call    deflate_dyn_lim
    cmp     rax, HUFF_LEN_3
    jae     .dyn_fail4
    mov     byte [rbx + r13], '.'
    jmp     .dyn_adv4
.dyn_fail4:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dyn_adv4:
    inc     r13d

    ; пустой вход через путь нескольких блоков
    lea     rdi, [huff_data_0]
    xor     esi, esi
    lea     rdx, [delta_buf]
    mov     ecx, 300
    call    deflate_multi
    test    rax, rax
    jz      .dyn_fail5
    mov     byte [rbx + r13], '.'
    jmp     .dyn_adv5
.dyn_fail5:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.dyn_adv5:
    inc     r13d

; --- INFLATE: разжатие потоков zlib против эталонов и кодов ошибок ---
.inf_start:
    lea     rsi, [inf_table]
    xor     r12d, r12d
.inf_next:
    cmp     r12d, INF_COUNT
    jae     .inf_rt_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    lea     rdx, [inf_outbuf]
    call    inflate
    cmp     dword [r15 + 12], 0
    jne     .inf_err_case
    cmp     eax, [r15 + 24]
    jne     .inf_fail
    mov     rcx, [r15 + 16]
    xor     edx, edx
.inf_cmp:
    cmp     edx, eax
    jae     .inf_ok
    movzx   r11d, byte [inf_outbuf + rdx]
    movzx   r10d, byte [rcx + rdx]
    cmp     r11d, r10d
    jne     .inf_fail
    inc     edx
    jmp     .inf_cmp
.inf_ok:
    mov     byte [rbx + r13], '.'
    jmp     .inf_adv
.inf_err_case:
    cmp     rax, -1
    jne     .inf_fail
    mov     eax, [inf_err]
    cmp     eax, [r15 + 12]
    jne     .inf_fail
    mov     byte [rbx + r13], '.'
    jmp     .inf_adv
.inf_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.inf_adv:
    inc     r13d
    lea     rsi, [r15 + 32]
    inc     r12d
    jmp     .inf_next

; --- INFLATE: сквозной круг deflate_fixed -> inflate -> исходные данные ---
.inf_rt_start:
    xor     r12d, r12d
.inf_rt_next:
    cmp     r12d, 4
    jae     .inf_rt_dyn_start
    mov     rax, r12
    shl     rax, 4
    lea     r10, [huff_table]
    add     r10, rax
    mov     rdi, [r10]
    mov     esi, [r10 + 8]
    lea     rdx, [delta_out]
    call    deflate_fixed
    mov     r15, rax
    lea     rdi, [delta_out]
    mov     rsi, r15
    lea     rdx, [inf_outbuf]
    call    inflate
    mov     r9, rax
    mov     rax, r12
    shl     rax, 4
    lea     r10, [huff_table]
    add     r10, rax
    mov     r11, [r10]
    mov     edx, [r10 + 8]
    cmp     r9, rdx
    jne     .inf_rt_fail
    xor     ecx, ecx
.inf_rt_cmp:
    cmp     ecx, edx
    jae     .inf_rt_ok
    movzx   r8d, byte [inf_outbuf + rcx]
    movzx   r9d, byte [r11 + rcx]
    cmp     r8d, r9d
    jne     .inf_rt_fail
    inc     ecx
    jmp     .inf_rt_cmp
.inf_rt_ok:
    mov     byte [rbx + r13], '.'
    jmp     .inf_rt_adv
.inf_rt_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.inf_rt_adv:
    inc     r13d
    inc     r12d
    jmp     .inf_rt_next

; --- INFLATE: круг deflate_dyn -> inflate на скошенных частотах и шуме ---
.inf_rt_dyn_start:
    mov     r12d, 4
.inf_rt_dyn_next:
    cmp     r12d, 6
    jae     .inf_rt_multi_start
    mov     rax, r12
    shl     rax, 4
    lea     r10, [huff_table]
    add     r10, rax
    mov     rdi, [r10]
    mov     esi, [r10 + 8]
    lea     rdx, [delta_out]
    call    deflate_dyn
    mov     r15, rax
    lea     rdi, [delta_out]
    mov     rsi, r15
    lea     rdx, [inf_outbuf]
    call    inflate
    mov     r9, rax
    mov     rax, r12
    shl     rax, 4
    lea     r10, [huff_table]
    add     r10, rax
    mov     rdi, [r10]
    mov     edx, [r10 + 8]
    call    inf_rt_check
    test    eax, eax
    jnz     .inf_rt_dyn_fail
    mov     byte [rbx + r13], '.'
    jmp     .inf_rt_dyn_adv
.inf_rt_dyn_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.inf_rt_dyn_adv:
    inc     r13d
    inc     r12d
    jmp     .inf_rt_dyn_next

; --- INFLATE: несколько динамических блоков (предел 300) с переносом битов ---
.inf_rt_multi_start:
    lea     rdi, [huff_data_3]
    mov     esi, HUFF_LEN_3
    lea     rdx, [delta_out]
    mov     ecx, 300
    call    deflate_multi
    mov     r15, rax
    lea     rdi, [delta_out]
    mov     rsi, r15
    lea     rdx, [inf_outbuf]
    call    inflate
    mov     r9, rax
    lea     rdi, [huff_data_3]
    mov     edx, HUFF_LEN_3
    call    inf_rt_check
    test    eax, eax
    jnz     .inf_rt_multi_fail
    mov     byte [rbx + r13], '.'
    jmp     .inf_rt_multi_adv
.inf_rt_multi_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.inf_rt_multi_adv:
    inc     r13d
    jmp     .fh_start

; --- БЫСТРЫЙ ХАФФМАН: таблица inf_fast_build против канонического разбора ---
; Дифференциальный корпус: один и тот же битовый поток разбирают huff_decode и
; inf_fast_decode. На каждом шаге сверяются символ и число израсходованных бит
; (8 * загруженных байт - остаток в inf_cnt); на шаге отказа — код ошибки, а у
; быстрого декодера ещё и -1. Поток, счётчики длин, символы и ожидания (итог
; inf_fast_build, число шагов, код ошибки) собраны в tools/vectors.py.
.fh_start:
    lea     rax, [fh_table]
    mov     [fh_ptr], rax
.fh_next:
    mov     rbp, [fh_ptr]
    lea     rax, [fh_table + FH_COUNT * 40]
    cmp     rbp, rax
    jae     .fh_peek_start
    mov     rax, [rbp]                ; поток
    mov     [fh_stream], rax
    mov     eax, [rbp + 8]
    mov     [fh_stream_len], rax
    mov     rax, [rbp + 16]           ; счётчики длин
    mov     [fh_counts], rax
    mov     rax, [rbp + 24]           ; символы
    mov     [fh_syms], rax
    mov     eax, [rbp + 32]
    mov     [fh_expect_build], eax
    mov     eax, [rbp + 36]
    mov     [fh_expect_steps], eax
    mov     eax, [rbp + 12]
    mov     [fh_expect_err], eax

    mov     rdi, [fh_counts]          ; таблица по счётчикам и символам
    mov     rsi, [fh_syms]
    lea     rdx, [fh_fasttab]
    call    inf_fast_build
    cmp     eax, [fh_expect_build]
    jne     .fh_fail

    mov     dword [fh_fast], 0        ; канонический проход
    lea     rax, [fh_sym_c]
    mov     [fh_sym_out], rax
    lea     rax, [fh_used_c]
    mov     [fh_used_out], rax
    call    .fh_pass
    mov     eax, [fh_steps]
    mov     [fh_steps_c], eax
    mov     eax, [fh_code]
    mov     [fh_code_c], eax

    mov     dword [fh_fast], 1        ; быстрый проход
    lea     rax, [fh_sym_f]
    mov     [fh_sym_out], rax
    lea     rax, [fh_used_f]
    mov     [fh_used_out], rax
    call    .fh_pass
    mov     eax, [fh_steps]
    mov     [fh_steps_f], eax
    mov     eax, [fh_code]
    mov     [fh_code_f], eax

    mov     eax, [fh_steps_c]         ; одинаковое число шагов и код ошибки
    cmp     eax, [fh_steps_f]
    jne     .fh_fail
    cmp     eax, [fh_expect_steps]
    jne     .fh_fail
    mov     eax, [fh_code_c]
    cmp     eax, [fh_code_f]
    jne     .fh_fail
    cmp     eax, [fh_expect_err]
    jne     .fh_fail

    xor     r8d, r8d                  ; по шагам: биты и символы
    mov     r11d, [fh_steps_c]
.fh_cmp:
    cmp     r8d, r11d
    jae     .fh_cmp_end
    mov     eax, [fh_used_c + r8 * 4]
    cmp     eax, [fh_used_f + r8 * 4]
    jne     .fh_fail
    lea     r9d, [r8 + 1]
    cmp     r9d, r11d                 ; последний шаг?
    jne     .fh_cmp_sym
    cmp     dword [fh_code_c], 0      ; на шаге отказа символы разные
    jne     .fh_cmp_next
.fh_cmp_sym:
    mov     eax, [fh_sym_c + r8 * 4]
    cmp     eax, [fh_sym_f + r8 * 4]
    jne     .fh_fail
.fh_cmp_next:
    inc     r8d
    jmp     .fh_cmp
.fh_cmp_end:
    cmp     dword [fh_code_c], 0      ; отказа не было — сверка кончилась
    je      .fh_ok
    mov     r9d, r11d                 ; на шаге отказа быстрый декодер отдаёт -1
    dec     r9d                       ; (канонический на исчерпании входа может
    cmp     dword [fh_sym_f + r9 * 4], -1   ; успеть вернуть символ — он не в счёт)
    jne     .fh_fail
.fh_ok:
    mov     byte [rbx + r13], '.'
    jmp     .fh_adv
.fh_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.fh_adv:
    inc     r13d
    add     qword [fh_ptr], 40
    jmp     .fh_next

; --- inf_peek и inf_skip: просмотр без расхода, догрузка и исчерпание ---
.fh_peek_start:
    lea     rax, [fh_peek_stream]     ; поток 0xB5 0x1B
    mov     [inf_in], rax
    lea     rax, [fh_peek_stream + 2]
    mov     [inf_in_end], rax
    mov     qword [inf_acc], 0
    mov     qword [inf_cnt], 0
    mov     dword [inf_err], 0
    call    inf_peek                  ; девять бит просмотрены, но не съедены
    cmp     rax, 0x1B5
    jne     .fh_peek_bad
    cmp     ecx, 9
    jne     .fh_peek_bad
    mov     esi, 8                    ; расход после просмотра — с начала потока
    call    get_bits
    cmp     eax, 0xB5
    jne     .fh_peek_bad
    mov     byte [rbx + r13], '.'
    jmp     .fh_peek_adv
.fh_peek_bad:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.fh_peek_adv:
    inc     r13d

    mov     esi, 3                    ; пропуск из уже лежащих бит: 0x1B >> 3 = 3
    call    inf_skip
    mov     esi, 3
    call    get_bits
    cmp     eax, 3
    jne     .fh_skip_bad
    mov     byte [rbx + r13], '.'
    jmp     .fh_skip_adv
.fh_skip_bad:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.fh_skip_adv:
    inc     r13d

    lea     rax, [fh_peek_stream]     ; пропуск с догрузкой байта из входа
    mov     [inf_in], rax
    lea     rax, [fh_peek_stream + 2]
    mov     [inf_in_end], rax
    mov     qword [inf_acc], 0
    mov     qword [inf_cnt], 0
    mov     dword [inf_err], 0
    mov     esi, 5
    call    inf_skip
    mov     esi, 3                    ; остаток младших трёх бит 0xB5 — это 5
    call    get_bits
    cmp     eax, 5
    jne     .fh_short_bad
    mov     byte [rbx + r13], '.'
    jmp     .fh_short_adv
.fh_short_bad:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.fh_short_adv:
    inc     r13d

    lea     rax, [fh_peek_stream]     ; вход пуст: пропуск 5 бит даёт inf_err = 4
    mov     [inf_in], rax
    mov     [inf_in_end], rax
    mov     qword [inf_acc], 0
    mov     qword [inf_cnt], 0
    mov     dword [inf_err], 0
    mov     esi, 5
    call    inf_skip
    cmp     dword [inf_err], 4
    jne     .fh_empty_bad
    call    inf_peek                  ; и просмотр ничего не находит
    test    rax, rax
    jnz     .fh_empty_bad
    test    ecx, ecx
    jnz     .fh_empty_bad
    mov     byte [rbx + r13], '.'
    jmp     .fh_empty_adv
.fh_empty_bad:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.fh_empty_adv:
    inc     r13d
    mov     dword [inf_err], 0

; --- INF_COPY_MATCH: копирование совпадения (срез 47) ---
; Макрос OCHECK объявлен ниже по файлу, поэтому у этого блока свой такой же.
%macro ICMCHECK 1
    mov     byte [rbx + r13], '.'
    jmp     .icm_%1_adv
.icm_%1_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.icm_%1_adv:
    inc     r13d
%endmacro
; Горячий цикл inflate теперь копирует совпадение сам, и inf_copy_match зовётся
; только точным путём (код длиннее девяти бит, вход на исходе, середина
; совпадения). Чтобы все его ветви остались под гейтом, функция проверяется
; напрямую: начало и предел вывода ставятся в .bss руками, буфер заполняется
; известным узором.
.icm_start:
    xor     ecx, ecx
.icm_fill:
    mov     eax, ecx
    add     eax, 0x10
    mov     [icm_buf + rcx], al
    inc     ecx
    cmp     ecx, 64
    jb      .icm_fill
    lea     rax, [icm_buf]
    mov     [inf_out_start], rax
    lea     rdx, [icm_buf + 16]      ; «выведено» 16 байт
    mov     [inf_out], rdx
    lea     rdx, [icm_buf + 64]      ; предел вывода
    mov     [inf_out_end], rdx
    mov     dword [inf_err], 0
    mov     edi, 20                  ; длина 20, расстояние 16: блоки и хвост
    mov     esi, 16
    call    inf_copy_match
    cmp     dword [inf_err], 0
    jne     .icm_1_fail
    lea     rdx, [icm_buf + 36]
    cmp     [inf_out], rdx
    jne     .icm_1_fail
    movzx   eax, byte [icm_buf + 16] ; копия первого байта
    cmp     eax, 0x10
    jne     .icm_1_fail
    movzx   eax, byte [icm_buf + 31] ; копия шестнадцатого
    cmp     eax, 0x1F
    jne     .icm_1_fail
    movzx   eax, byte [icm_buf + 32] ; хвост — уже записанное (перекрытие)
    cmp     eax, 0x10
    jne     .icm_1_fail
    movzx   eax, byte [icm_buf + 35]
    cmp     eax, 0x13
    jne     .icm_1_fail
    ICMCHECK 1

    mov     byte [icm_buf + 33], 'a' ; расстояние 3: побайтово, перекрытие
    mov     byte [icm_buf + 34], 'b'
    mov     byte [icm_buf + 35], 'c'
    lea     rdx, [icm_buf + 36]
    mov     [inf_out], rdx
    mov     edi, 10
    mov     esi, 3
    call    inf_copy_match
    cmp     dword [inf_err], 0
    jne     .icm_2_fail
    lea     rdx, [icm_buf + 46]
    cmp     [inf_out], rdx
    jne     .icm_2_fail
    movzx   eax, byte [icm_buf + 36]
    cmp     eax, 'a'
    jne     .icm_2_fail
    movzx   eax, byte [icm_buf + 45]
    cmp     eax, 'a'
    jne     .icm_2_fail
    ICMCHECK 2

    mov     edi, 4                   ; расстояние дальше начала вывода
    mov     esi, 100
    call    inf_copy_match
    cmp     dword [inf_err], 6
    jne     .icm_3_fail
    lea     rdx, [icm_buf + 46]
    cmp     [inf_out], rdx
    jne     .icm_3_fail
    ICMCHECK 3

    mov     dword [inf_err], 0       ; совпадение не влезает в предел
    lea     rdx, [icm_buf + 46]
    mov     [inf_out_end], rdx
    mov     edi, 4
    mov     esi, 3
    call    inf_copy_match
    cmp     dword [inf_err], 9
    jne     .icm_4_fail
    lea     rdx, [icm_buf + 46]
    cmp     [inf_out], rdx
    jne     .icm_4_fail
    ICMCHECK 4

    mov     qword [inf_out_end], -1  ; предел снят — как у inflate
    jmp     .cf_start

; .fh_pass: прогон одного декодера по потоку текущего случая.
; Читает fh_stream, fh_stream_len, fh_counts, fh_syms, fh_fasttab, fh_fast.
; Пишет fh_sym_out[], fh_used_out[] (по FH_STEPS dword), fh_steps, fh_code.
; Состояние битов задаётся так же, как его ставит inflate_body. Сохраняет
; rbx, rbp, r12-r15: r13/r14 снаружи — счётчики харнесса.
.fh_pass:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    mov     r12, [fh_stream]
    mov     rax, r12
    add     rax, [fh_stream_len]
    mov     [inf_in], r12
    mov     [inf_in_end], rax
    mov     qword [inf_acc], 0
    mov     qword [inf_cnt], 0
    mov     dword [inf_err], 0
    xor     r13d, r13d
    xor     r14d, r14d
.fp_step:
    cmp     r13d, FH_STEPS
    jae     .fp_done
    mov     rsi, [fh_syms]
    mov     rdx, [fh_counts]
    cmp     dword [fh_fast], 0
    jne     .fp_fast
    mov     rdi, rdx
    call    huff_decode
    jmp     .fp_after
.fp_fast:
    lea     rdi, [fh_fasttab]
    call    inf_fast_decode
.fp_after:
    mov     r14d, [inf_err]
    mov     rcx, [inf_in]             ; израсходовано бит = 8 * байт - остаток
    sub     rcx, r12
    shl     rcx, 3
    sub     rcx, [inf_cnt]
    mov     rbx, [fh_sym_out]
    mov     [rbx + r13 * 4], eax
    mov     rbx, [fh_used_out]
    mov     [rbx + r13 * 4], ecx
    inc     r13d
    test    r14d, r14d
    jz      .fp_step
.fp_done:
    mov     [fh_steps], r13d
    mov     [fh_code], r14d
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret

; --- CHAIN_FIND: блочное сравнение SSE2 и границы ---
; Кандидат в позиции 1024, поиск в 2048, первые 264 байта копируются из
; кандидата; несовпадение — XOR байта в копии. Предел сравнения
; r8 = min(258, конец - позиция) задаётся концом данных. Проверяются:
; блок целиком, несовпадение в блоке и в хвосте, ровно 16/15/17/20 байт,
; перебор 258, упор в конец данных и граница окна 32768.
%macro CF_COPY 0
    lea     rsi, [cf_buf + 1024]
    lea     rdi, [cf_buf + 2048]
    mov     ecx, 264
    rep     movsb
%endmacro

%macro CF_FLIP 1
    mov     al, [cf_buf + 2048 + %1]
    xor     al, 0xFF
    mov     [cf_buf + 2048 + %1], al
%endmacro

; CF_CASE конец, кандидат, позиция поиска, ожидаемая длина, ожидаемая дистанция
%macro CF_CASE 5
    lea     rdi, [cf_buf]
    mov     esi, %1
    mov     edx, %2
    mov     ecx, %3
    mov     dword [cf_exp_len], %4
    mov     dword [cf_exp_dist], %5
    call    check_chain
%endmacro

; CF_GCASE — то же в буфере с guard-страницей: база из cf_guard_base.
%macro CF_GCASE 5
    mov     rdi, [cf_guard_base]
    mov     esi, %1
    mov     edx, %2
    mov     ecx, %3
    mov     dword [cf_exp_len], %4
    mov     dword [cf_exp_dist], %5
    call    check_chain
%endmacro

%macro CF_GCOPY 2              ; смещение назначения, длина
    mov     rax, [cf_guard_base]
    lea     rsi, [rax + 1000]
    lea     rdi, [rax + %1]
    mov     ecx, %2
    rep     movsb
%endmacro

%macro CF_GFLIP 1              ; XOR байта по смещению в guard-буфере
    mov     rax, [cf_guard_base]
    mov     dl, [rax + %1]
    xor     dl, 0xFF
    mov     [rax + %1], dl
%endmacro

.cf_start:
    ; cf_buf[i] = псевдослучайный байт (LCG)
    lea     rdi, [cf_buf]
    xor     ecx, ecx
    mov     eax, 2463534242
.cf_fill:
    imul    eax, eax, 1664525
    add     eax, 1013904223
    mov     edx, eax
    shr     edx, 13
    mov     [rdi + rcx], dl
    inc     ecx
    cmp     ecx, 40960
    jb      .cf_fill

    CF_COPY
    ; равные байты: блоки 16, хвост, ровно 16, меньше 16, 17 и 20
    CF_CASE 2148, 1024, 2048, 100, 1024
    CF_CASE 2306, 1024, 2048, 258, 1024
    CF_CASE 3048, 1024, 2048, 258, 1024
    CF_CASE 2064, 1024, 2048, 16, 1024
    CF_CASE 2063, 1024, 2048, 15, 1024
    CF_CASE 2065, 1024, 2048, 17, 1024
    CF_CASE 2068, 1024, 2048, 20, 1024

    ; несовпадение внутри блока: первый байт, последний байт блока, второй блок
    CF_COPY
    CF_FLIP 3
    CF_CASE 3048, 1024, 2048, 3, 1024
    CF_COPY
    CF_FLIP 5
    CF_CASE 3048, 1024, 2048, 5, 1024
    CF_COPY
    CF_FLIP 15
    CF_CASE 3048, 1024, 2048, 15, 1024
    CF_COPY
    CF_FLIP 16
    CF_CASE 3048, 1024, 2048, 16, 1024
    CF_COPY
    CF_FLIP 100
    CF_CASE 3048, 1024, 2048, 100, 1024
    CF_COPY
    CF_FLIP 257
    CF_CASE 3048, 1024, 2048, 257, 1024

    ; несовпадение в хвосте и у самого конца данных
    CF_COPY
    CF_FLIP 99
    CF_CASE 2148, 1024, 2048, 99, 1024
    CF_COPY
    CF_FLIP 19
    CF_CASE 2068, 1024, 2048, 19, 1024
    CF_COPY
    CF_FLIP 15
    CF_CASE 2064, 1024, 2048, 15, 1024
    CF_COPY
    CF_FLIP 256
    CF_CASE 2306, 1024, 2048, 256, 1024

    ; хеш первых трёх байт не совпал: кандидат не найден
    CF_COPY
    CF_FLIP 0
    CF_CASE 3048, 1024, 2048, 0, 0

    ; окно: ровно 32768 допустимо, 32769 — уже нет
    lea     rsi, [cf_buf + 1024]
    lea     rdi, [cf_buf + 33792]
    mov     ecx, 264
    rep     movsb
    CF_CASE 33892, 1024, 33792, 100, 32768
    lea     rsi, [cf_buf + 1024]
    lea     rdi, [cf_buf + 33793]
    mov     ecx, 264
    rep     movsb
    CF_CASE 33893, 1024, 33793, 0, 0

    ; --- guard-страницы: данные кончаются на границе rw-страницы, за ней
    ; PROT_NONE. Любое чтение за концом данных роняет харнесс (SIGSEGV) ---
    mov     rax, 9                  ; mmap: две страницы
    xor     edi, edi
    mov     esi, 8192
    mov     edx, 3                  ; PROT_READ|PROT_WRITE
    mov     r10d, 0x22              ; MAP_PRIVATE|MAP_ANONYMOUS
    mov     r8, -1
    xor     r9d, r9d
    syscall
    test    rax, rax
    js      .cf_guard_fail
    mov     [cf_guard_base], rax
    mov     rdi, rax
    xor     ecx, ecx
    mov     eax, 777777
.cfg_fill:
    imul    eax, eax, 1664525
    add     eax, 1013904223
    mov     edx, eax
    shr     edx, 13
    mov     [rdi + rcx], dl
    inc     ecx
    cmp     ecx, 4096
    jb      .cfg_fill
    mov     rax, 10                 ; mprotect: вторая страница PROT_NONE
    mov     rdi, [cf_guard_base]
    add     rdi, 4096
    mov     esi, 4096
    xor     edx, edx
    syscall
    test    rax, rax
    js      .cf_guard_fail

    ; 16 байт ровно до края: блок читает последние 16 байт страницы
    CF_GCOPY 4080, 16
    CF_GCASE 4096, 1000, 4080, 16, 3080
    ; 15 байт: блок запрещён, иначе чтение упало бы в PROT_NONE
    CF_GCOPY 4081, 15
    CF_GCASE 4096, 1000, 4081, 15, 3081
    ; 20 байт: блок 16 и хвост 4
    CF_GCOPY 4076, 20
    CF_GCASE 4096, 1000, 4076, 20, 3076
    ; несовпадение в последнем байте блока у края
    CF_GCOPY 4080, 16
    CF_GFLIP 4095
    CF_GCASE 4096, 1000, 4080, 15, 3080
    ; 258 байт вплотную к краю данных
    CF_GCOPY 3838, 258
    CF_GCASE 4096, 1000, 3838, 258, 2838
    ; 100 байт у края
    CF_GCOPY 3996, 100
    CF_GCASE 4096, 1000, 3996, 100, 2996
    jmp     .b64_start

.cf_guard_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
    inc     r13d
    jmp     .b64_start

; --- BASE64: декодирование против эталона base64.b64decode ---
.b64_start:
    lea     rsi, [b64_table]
    xor     r12d, r12d
.b64_next:
    cmp     r12d, B64_COUNT
    jae     .obj_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    lea     rdx, [b64_out]
    call    b64_decode
    cmp     dword [r15 + 12], -1
    je      .b64_bad_case
    cmp     eax, [r15 + 12]
    jne     .b64_fail
    lea     rdi, [b64_out]
    mov     r10, [r15 + 16]
    xor     ecx, ecx
.b64_cmp:
    cmp     ecx, eax
    jae     .b64_ok
    mov     r11b, [rdi + rcx]
    cmp     r11b, [r10 + rcx]
    jne     .b64_fail
    inc     ecx
    jmp     .b64_cmp
.b64_bad_case:
    cmp     rax, -1                ; недопустимый вход обязан дать -1
    jne     .b64_fail
.b64_ok:
    mov     byte [rbx + r13], '.'
    jmp     .b64_adv
.b64_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.b64_adv:
    inc     r13d
    lea     rsi, [r15 + 24]
    inc     r12d
    jmp     .b64_next

; --- OBJECT MODEL: заголовок объекта, sha и поля коммита ---
; OCHECK <имя>: ставит точку или F; провал — переход на .o_<имя>_fail.
%macro OCHECK 1
    mov     byte [rbx + r13], '.'
    jmp     .o_%1_adv
.o_%1_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.o_%1_adv:
    inc     r13d
%endmacro

.obj_start:
    lea     rsi, [obj_table]
    xor     r12d, r12d
.obj_next:
    cmp     r12d, OBJ_COUNT
    jae     .obj_extra_start
    mov     r15, rsi
    ; заголовок + тело в одном буфере: по нему проверяются parse_header и sha1
    lea     rdi, [obj_objbuf]
    mov     rsi, [r15 + 16]
    mov     ecx, [r15 + 24]
    rep movsb
    mov     rsi, [r15]
    mov     ecx, [r15 + 8]
    rep movsb
    mov     ebp, [r15 + 24]
    add     ebp, [r15 + 8]

    ; 1. obj_parse_header: тип git и смещение тела
    lea     rdi, [obj_objbuf]
    mov     rsi, rbp
    call    obj_parse_header
    cmp     eax, [r15 + 12]
    jne     .o_parse_fail
    mov     ecx, [r15 + 24]
    cmp     rdx, rcx
    jne     .o_parse_fail
    OCHECK parse

    ; 2. obj_header_encode: байты заголовка дословно
    mov     edi, [r15 + 12]
    mov     esi, [r15 + 8]
    lea     rdx, [obj_hdrbuf]
    call    obj_header_encode
    cmp     eax, [r15 + 24]
    jne     .o_henc_fail
    lea     r10, [obj_hdrbuf]
    mov     r9, [r15 + 16]
    xor     ecx, ecx
.o_henc_cmp:
    cmp     ecx, eax
    jae     .o_henc_ok
    mov     r11b, [r10 + rcx]
    cmp     r11b, [r9 + rcx]
    jne     .o_henc_fail
    inc     ecx
    jmp     .o_henc_cmp
.o_henc_ok:
    OCHECK henc

    ; 3. sha1(заголовок + тело) равен SHA git
    lea     rdi, [obj_objbuf]
    mov     rsi, rbp
    lea     rdx, [obj_sha_out]
    call    sha1
    mov     r10, [r15 + 32]
    lea     rdi, [obj_sha_out]
    xor     ecx, ecx
.o_sha_cmp:
    cmp     ecx, 20
    jae     .o_sha_ok
    mov     r11b, [rdi + rcx]
    cmp     r11b, [r10 + rcx]
    jne     .o_sha_fail
    inc     ecx
    jmp     .o_sha_cmp
.o_sha_ok:
    OCHECK sha

    ; 4. commit_next_sha: ровно tree/parent из заголовка, в порядке файла
    mov     dword [obj_mark_idx], 0
    xor     edx, edx
.o_marks_loop:
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    call    commit_next_sha
    test    rax, rax
    jz      .o_marks_end
    mov     ecx, [obj_mark_idx]
    cmp     ecx, [r15 + 28]
    jae     .o_marks_fail
    mov     r10, [r15 + 48]
    mov     r11, rcx
    shl     r11, 4
    add     r10, r11
    cmp     r8d, [r10]
    jne     .o_marks_fail
    mov     rdi, [r10 + 8]
    xor     ecx, ecx
.o_marks_cmp:
    cmp     ecx, 40
    jae     .o_marks_next
    mov     r11b, [rax + rcx]
    cmp     r11b, [rdi + rcx]
    jne     .o_marks_fail
    inc     ecx
    jmp     .o_marks_cmp
.o_marks_next:
    inc     dword [obj_mark_idx]
    jmp     .o_marks_loop
.o_marks_end:
    mov     ecx, [obj_mark_idx]
    cmp     ecx, [r15 + 28]
    jne     .o_marks_fail
    OCHECK marks

    ; 5. commit_tree_sha: двоичный SHA первого tree
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    lea     rdx, [obj_binbuf]
    call    commit_tree_sha
    mov     r10, [r15 + 40]
    test    r10, r10
    jz      .o_tree_expect_none
    cmp     eax, 1
    jne     .o_tree_fail
    lea     rdi, [obj_binbuf]
    xor     ecx, ecx
.o_tree_cmp:
    cmp     ecx, 20
    jae     .o_tree_pass
    mov     r11b, [rdi + rcx]
    cmp     r11b, [r10 + rcx]
    jne     .o_tree_fail
    inc     ecx
    jmp     .o_tree_cmp
.o_tree_expect_none:
    test    eax, eax
    jnz     .o_tree_fail
.o_tree_pass:
    OCHECK tree

    ; 6. sha_bin_to_hex: 40 строчных символов
    mov     rdi, [r15 + 32]
    lea     rsi, [obj_hexbuf]
    call    sha_bin_to_hex
    mov     r10, [r15 + 56]
    lea     rdi, [obj_hexbuf]
    xor     ecx, ecx
.o_b2h_cmp:
    cmp     ecx, 40
    jae     .o_b2h_ok
    mov     r11b, [rdi + rcx]
    cmp     r11b, [r10 + rcx]
    jne     .o_b2h_fail
    inc     ecx
    jmp     .o_b2h_cmp
.o_b2h_ok:
    OCHECK b2h

    ; 7. sha_hex_to_bin: те же 20 байт обратно
    mov     rdi, [r15 + 56]
    lea     rsi, [obj_binbuf]
    call    sha_hex_to_bin
    cmp     eax, 1
    jne     .o_h2b_fail
    mov     r10, [r15 + 32]
    lea     rdi, [obj_binbuf]
    xor     ecx, ecx
.o_h2b_cmp:
    cmp     ecx, 20
    jae     .o_h2b_ok
    mov     r11b, [rdi + rcx]
    cmp     r11b, [r10 + rcx]
    jne     .o_h2b_fail
    inc     ecx
    jmp     .o_h2b_cmp
.o_h2b_ok:
    OCHECK h2b

    lea     rsi, [r15 + 64]
    inc     r12d
    jmp     .obj_next

.obj_extra_start:
    ; header_encode с неверным типом возвращает 0
    xor     edi, edi
    xor     esi, esi
    lea     rdx, [obj_hdrbuf]
    call    obj_header_encode
    test    eax, eax
    jnz     .o_ht0_fail
    OCHECK ht0
    mov     edi, 5
    xor     esi, esi
    lea     rdx, [obj_hdrbuf]
    call    obj_header_encode
    test    eax, eax
    jnz     .o_ht5_fail
    OCHECK ht5

    ; битые заголовки: parse_header обязан вернуть 0
    lea     rsi, [obj_bad_table]
    xor     r12d, r12d
.o_neg_next:
    cmp     r12d, OBJ_BAD_COUNT
    jae     .obj_badhex_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    call    obj_parse_header
    test    eax, eax
    jnz     .o_neg_fail
    OCHECK neg
    lea     rsi, [r15 + 16]
    inc     r12d
    jmp     .o_neg_next

.obj_badhex_start:
    ; не-hex: sha_hex_to_bin обязан вернуть 0
    lea     rdi, [obj_badhex]
    lea     rsi, [obj_binbuf]
    call    sha_hex_to_bin
    test    eax, eax
    jnz     .o_badhex_fail
    OCHECK badhex

    ; верхний регистр hex даёт те же 20 байт
    lea     rdi, [obj_upperhex]
    lea     rsi, [obj_binbuf]
    call    sha_hex_to_bin
    cmp     eax, 1
    jne     .o_upper_fail
    lea     rdi, [obj_upper_bin]
    lea     rsi, [obj_binbuf]
    xor     ecx, ecx
.o_upper_cmp:
    cmp     ecx, 20
    jae     .o_upper_ok
    mov     al, [rdi + rcx]
    cmp     al, [rsi + rcx]
    jne     .o_upper_fail
    inc     ecx
    jmp     .o_upper_cmp
.o_upper_ok:
    OCHECK upper

    ; верхний регистр hex в строках tree/parent принимает commit_next_sha
    lea     rdi, [obj_upper_body]
    mov     esi, OBJ_UPPER_BODY_LEN
    xor     edx, edx
    call    commit_next_sha
    test    rax, rax
    jz      .o_uctree_fail
    cmp     r8d, 1
    jne     .o_uctree_fail
    lea     rdi, [obj_upper_tree]
    xor     ecx, ecx
.o_uctree_cmp:
    cmp     ecx, 40
    jae     .o_uctree_ok
    mov     r11b, [rax + rcx]
    cmp     r11b, [rdi + rcx]
    jne     .o_uctree_fail
    inc     ecx
    jmp     .o_uctree_cmp
.o_uctree_ok:
    OCHECK uctree

    lea     rdi, [obj_upper_body]
    mov     esi, OBJ_UPPER_BODY_LEN
    call    commit_next_sha
    test    rax, rax
    jz      .o_ucpar_fail
    cmp     r8d, 2
    jne     .o_ucpar_fail
    lea     rdi, [obj_upper_parent]
    xor     ecx, ecx
.o_ucpar_cmp:
    cmp     ecx, 40
    jae     .o_ucpar_ok
    mov     r11b, [rax + rcx]
    cmp     r11b, [rdi + rcx]
    jne     .o_ucpar_fail
    inc     ecx
    jmp     .o_ucpar_cmp
.o_ucpar_ok:
    OCHECK ucpar

    lea     rdi, [obj_upper_body]
    mov     esi, OBJ_UPPER_BODY_LEN
    call    commit_next_sha
    test    rax, rax
    jnz     .o_ucend_fail
    OCHECK ucend

    jmp     .ref_start

; --- REFS: имена по правилам git check-ref-format ---
.ref_start:
    lea     rsi, [refname_table]
    xor     r12d, r12d
.refname_next:
    cmp     r12d, REFNAME_COUNT
    jae     .ref_loose_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    call    ref_name_valid
    cmp     eax, [r15 + 12]
    jne     .o_rn_fail
    OCHECK rn
    lea     rsi, [r15 + 16]
    inc     r12d
    jmp     .refname_next

; --- REFS: свободные файлы ссылок против update-ref/symbolic-ref ---
.ref_loose_start:
    lea     rsi, [ref_loose_table]
    xor     r12d, r12d
.ref_loose_next:
    cmp     r12d, REF_LOOSE_COUNT
    jae     .ref_short_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    lea     rdx, [ref_loose_bin]
    call    ref_parse_loose
    mov     r10, rcx               ; цель символической ссылки
    mov     r9d, r8d               ; её длина
    mov     ecx, [r15 + 12]
    cmp     eax, ecx
    jne     .o_rl_fail
    cmp     ecx, 2
    je      .rl_sym
    cmp     ecx, 1
    je      .rl_sha
    jmp     .rl_pass               ; вид 0: полезной нагрузки нет
.rl_sha:
    mov     rdi, [r15 + 32]        ; ожидаемые 40 hex от git
    lea     rsi, [ref_hex_bin]
    call    sha_hex_to_bin
    cmp     eax, 1
    jne     .o_rl_fail
    lea     rdi, [ref_loose_bin]
    lea     rsi, [ref_hex_bin]
    xor     ecx, ecx
.rl_sha_cmp:
    cmp     ecx, 20
    jae     .rl_pass
    mov     al, [rdi + rcx]
    cmp     al, [rsi + rcx]
    jne     .o_rl_fail
    inc     ecx
    jmp     .rl_sha_cmp
.rl_sym:
    mov     r11, [r15 + 16]
    mov     ecx, [r15 + 24]
    cmp     r9d, ecx
    jne     .o_rl_fail
    xor     edx, edx
.rl_sym_cmp:
    cmp     edx, ecx
    jae     .rl_pass
    mov     al, [r10 + rdx]
    cmp     al, [r11 + rdx]
    jne     .o_rl_fail
    inc     edx
    jmp     .rl_sym_cmp
.rl_pass:
    OCHECK rl
    lea     rsi, [r15 + 64]
    inc     r12d
    jmp     .ref_loose_next

; --- REFS: последний компонент против %(refname:short) ---
.ref_short_start:
    lea     rsi, [ref_short_table]
    xor     r12d, r12d
.ref_short_next:
    cmp     r12d, REF_SHORT_COUNT
    jae     .ref_packed_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    call    ref_short_name
    mov     r10, [r15 + 16]        ; 0 — имени быть не должно
    test    r10, r10
    jz      .rs_expect_bad
    test    rax, rax
    jz      .o_rs_fail
    mov     ecx, [r15 + 12]
    cmp     edx, ecx
    jne     .o_rs_fail
    mov     r11, rax
    xor     edx, edx
.rs_cmp:
    cmp     edx, ecx
    jae     .rs_pass
    mov     al, [r11 + rdx]
    cmp     al, [r10 + rdx]
    jne     .o_rs_fail
    inc     edx
    jmp     .rs_cmp
.rs_expect_bad:
    test    rax, rax
    jnz     .o_rs_fail
.rs_pass:
    OCHECK rs
    lea     rsi, [r15 + 32]
    inc     r12d
    jmp     .ref_short_next

; --- REFS: packed-refs против for-each-ref, порядок файла ---
.ref_packed_start:
    lea     rsi, [packed_case_table]
    xor     r12d, r12d
.pc_case_next:
    cmp     r12d, PACKED_CASE_COUNT
    jae     .idx_start
    mov     r15, rsi
    mov     dword [ref_rec_idx], 0
    xor     ebp, ebp               ; курсор: 0 — первый вызов
.pc_rec:
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, rbp
    call    refs_next_packed
    mov     rbp, rdx               ; курсор следующего вызова
    test    rax, rax
    jz      .pc_end
    mov     r11, rax               ; 40 hex записи
    mov     r10, r8                ; имя записи
    mov     ecx, [ref_rec_idx]
    cmp     ecx, [r15 + 12]
    jae     .pc_extra
    imul    r8, rcx, 24
    add     r8, [r15 + 16]         ; ожидаемая запись
    mov     rdi, [r8]
    xor     edx, edx
.pc_sha_cmp:
    cmp     edx, 40
    jae     .pc_name_cmp
    mov     al, [r11 + rdx]
    cmp     al, [rdi + rdx]
    jne     .o_rp_fail
    inc     edx
    jmp     .pc_sha_cmp
.pc_name_cmp:
    cmp     r9d, [r8 + 16]
    jne     .o_rp_fail
    mov     rdi, [r8 + 8]
    xor     edx, edx
.pc_name_loop:
    cmp     edx, r9d
    jae     .pc_pass
    mov     al, [r10 + rdx]
    cmp     al, [rdi + rdx]
    jne     .o_rp_fail
    inc     edx
    jmp     .pc_name_loop
.pc_pass:
    OCHECK rp
    inc     dword [ref_rec_idx]
    jmp     .pc_rec
.pc_extra:
    ; записей больше, чем у for-each-ref: F и продолжаем перечисление
    mov     byte [rbx + r13], 'F'
    inc     r14d
    inc     r13d
    inc     dword [ref_rec_idx]
    jmp     .pc_rec
.pc_end:
    mov     ecx, [ref_rec_idx]
    cmp     ecx, [r15 + 12]
    jne     .o_rp_end_fail
    OCHECK rp_end
    lea     rsi, [r15 + 24]
    inc     r12d
    jmp     .pc_case_next

; --- REFS: строки objects.idx против make_store.py ---
.idx_start:
    lea     rsi, [idx_table]
    xor     r12d, r12d
.idx_next:
    cmp     r12d, IDX_COUNT
    jae     .odb_trees_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    add     rsi, rdi               ; конец данных
    call    odb_idx_parse_line
    mov     r9, rcx                ; смещение
    cmp     dword [r15 + 12], 0
    je      .idx_expect_bad
    test    rax, rax
    jz      .o_idx_fail
    cmp     rax, [r15]
    jne     .o_idx_fail
    mov     r11, rax
    mov     r10, [r15 + 16]
    xor     ecx, ecx
.idx_sha_cmp:
    cmp     ecx, 40
    jae     .idx_fields
    mov     al, [r11 + rcx]
    cmp     al, [r10 + rcx]
    jne     .o_idx_fail
    inc     ecx
    jmp     .idx_sha_cmp
.idx_fields:
    cmp     rdx, [r15 + 24]
    jne     .o_idx_fail
    cmp     r9, [r15 + 32]
    jne     .o_idx_fail
    cmp     r8, [r15 + 40]
    jne     .o_idx_fail
    jmp     .idx_pass
.idx_expect_bad:
    test    rax, rax
    jnz     .o_idx_fail
.idx_pass:
    OCHECK idx
    lea     rsi, [r15 + 56]
    inc     r12d
    jmp     .idx_next

; --- ODB: деревья, записи, annotated tag и поиск по objects.idx ---
.odb_trees_start:
    lea     rsi, [odb_tree_table]
    xor     r12d, r12d
.odb_tree_next:
    cmp     r12d, TREE_COUNT
    jae     .odb_bad_start
    mov     r15, rsi
    mov     dword [odb_entry_idx], 0
    xor     ebp, ebp               ; курсор перечисления: 0 — первый вызов
.odb_ent_loop:
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, rbp
    call    tree_next_entry
    mov     rbp, rdx               ; курсор следующего вызова
    test    rax, rax
    jz      .odb_ent_end
    cmp     rax, -1
    je      .o_tn_break             ; векторное дерево обязано разбираться
    mov     r11, rcx               ; длина имени из дерева
    mov     ecx, [odb_entry_idx]
    cmp     ecx, [r15 + 12]
    jae     .o_tn_break             ; записей больше, чем у ls-tree
    imul    r10, rcx, 24
    add     r10, [r15 + 16]        ; ожидаемая запись: имя, длина, режим, sha
    mov     ecx, [r10 + 12]
    cmp     r8d, ecx               ; режим
    jne     .o_tn_break
    cmp     r11d, [r10 + 8]        ; длина имени
    jne     .o_tn_break
    mov     rcx, [r10]             ; имя из ls-tree
    xor     edx, edx
.odb_name_cmp:
    cmp     rdx, r11
    jae     .odb_name_ok
    mov     r8b, [rax + rdx]
    cmp     r8b, [rcx + rdx]
    jne     .o_tn_break
    inc     rdx
    jmp     .odb_name_cmp
.odb_name_ok:
    mov     rcx, [r10 + 16]        ; 20 байт SHA из ls-tree
    xor     edx, edx
.odb_sha_cmp:
    cmp     edx, 20
    jae     .odb_ent_pass
    mov     al, [r9 + rdx]
    cmp     al, [rcx + rdx]
    jne     .o_tn_break
    inc     edx
    jmp     .odb_sha_cmp
.odb_ent_pass:
    OCHECK tn
    inc     dword [odb_entry_idx]
    jmp     .odb_ent_loop
; провал в перечислении: одна F и выход из петли (иначе бесконечный F)
.o_tn_break:
    mov     byte [rbx + r13], 'F'
    inc     r14d
    inc     r13d
.odb_ent_end:
    mov     ecx, [odb_entry_idx]
    cmp     ecx, [r15 + 12]
    jne     .o_tne_fail            ; записей меньше, чем у ls-tree
    OCHECK tne

    ; tree_find_entry: каждая запись по имени и отсутствующее имя
    mov     dword [odb_entry_idx], 0
.odb_tf_loop:
    mov     ecx, [odb_entry_idx]
    cmp     ecx, [r15 + 12]
    jae     .odb_tf_absent
    imul    r10, rcx, 24
    add     r10, [r15 + 16]
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r10]
    mov     ecx, [r10 + 8]
    call    tree_find_entry
    cmp     eax, 1
    jne     .o_tf_fail
    mov     ecx, [odb_entry_idx]
    imul    r10, rcx, 24
    add     r10, [r15 + 16]
    mov     ecx, [r10 + 12]
    cmp     r8d, ecx               ; режим найденной записи
    jne     .o_tf_fail
    mov     rcx, [r10 + 16]
    xor     edx, edx
.odb_tf_sha:
    cmp     edx, 20
    jae     .odb_tf_pass
    mov     al, [r9 + rdx]
    cmp     al, [rcx + rdx]
    jne     .o_tf_fail
    inc     edx
    jmp     .odb_tf_sha
.odb_tf_pass:
    OCHECK tf
    inc     dword [odb_entry_idx]
    jmp     .odb_tf_loop
.odb_tf_absent:
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 24]        ; имя той же длины, которого в дереве нет
    mov     ecx, [r15 + 32]
    call    tree_find_entry
    test    eax, eax
    jnz     .o_tf0_fail
    OCHECK tf0
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    lea     rdx, [odb_absent_long]
    mov     ecx, ODB_ABSENT_LONG_LEN
    call    tree_find_entry
    test    eax, eax
    jnz     .o_tf1_fail
    OCHECK tf1
    lea     rsi, [r15 + 40]
    inc     r12d
    jmp     .odb_tree_next

; --- ODB: битые тела деревьев дают -1 ---
.odb_bad_start:
    lea     rsi, [odb_bad_tree_table]
    xor     r12d, r12d
.odb_bad_next:
    cmp     r12d, TREE_BAD_COUNT
    jae     .odb_tail_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    xor     edx, edx
    call    tree_next_entry
    cmp     rax, -1
    jne     .o_tnb_fail
    OCHECK tnb
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    lea     rdx, [odb_absent_long]
    mov     ecx, ODB_ABSENT_LONG_LEN
    call    tree_find_entry
    cmp     rax, -1
    jne     .o_tfb_fail
    OCHECK tfb
    lea     rsi, [r15 + 16]
    inc     r12d
    jmp     .odb_bad_next

; --- ODB: обрезанный хвост настоящего дерева — целые записи и -1 ---
.odb_tail_start:
    xor     ebp, ebp               ; курсор
    xor     r12d, r12d             ; целых записей до повреждения
.odb_tail_loop:
    lea     rdi, [odb_tail_body]
    mov     esi, ODB_TAIL_LEN
    mov     rdx, rbp
    call    tree_next_entry
    mov     rbp, rdx
    cmp     rax, -1
    je      .odb_tail_bad
    test    rax, rax
    jz      .odb_tail_fail         ; перечисление кончилось без -1
    inc     r12d
    jmp     .odb_tail_loop
; перечисление кончилось без -1: одна F и выход (иначе бесконечный F)
.odb_tail_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
    inc     r13d
    jmp     .odb_tags_start
.odb_tail_bad:
    cmp     r12d, ODB_TAIL_ENTRIES
    jne     .o_tbt_fail
    OCHECK tbt

; --- ODB: tag_field возвращает object/type/tag из настоящих тегов ---
.odb_tags_start:
    lea     rsi, [odb_tag_table]
    xor     r12d, r12d
.odb_tag_next:
    cmp     r12d, TAG_COUNT
    jae     .odb_tag_case_start
    mov     r15, rsi
    mov     dword [odb_kw_idx], 0
.odb_tag_kw:
    mov     ecx, [odb_kw_idx]
    cmp     ecx, 3
    jae     .odb_tag_kw_end
    lea     r10, [odb_keywords]
    imul    r11, rcx, 16
    add     r10, r11
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r10]
    mov     ecx, [r10 + 8]
    call    tag_field
    test    rax, rax
    jz      .o_tg_fail
    mov     ecx, [odb_kw_idx]
    imul    rcx, rcx, 16
    lea     r10, [r15 + rcx + 16]  ; значение, длина, 0 — по ключевому слову
    cmp     r8, [r10 + 8]
    jne     .o_tg_fail
    mov     r11, r8
    mov     rcx, [r10]
    xor     edx, edx
.odb_tag_cmp:
    cmp     rdx, r11
    jae     .odb_tag_pass
    mov     r8b, [rax + rdx]
    cmp     r8b, [rcx + rdx]
    jne     .o_tg_fail
    inc     rdx
    jmp     .odb_tag_cmp
.odb_tag_pass:
    OCHECK tg
    inc     dword [odb_kw_idx]
    jmp     .odb_tag_kw
.odb_tag_kw_end:
    lea     rsi, [r15 + 64]
    inc     r12d
    jmp     .odb_tag_next

; --- ODB: tag_field на синтетических телах и отрицаниях ---
.odb_tag_case_start:
    lea     rsi, [odb_tag_case_table]
    xor     r12d, r12d
.odb_tag_case_next:
    cmp     r12d, TAG_CASE_COUNT
    jae     .odb_find_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 16]
    mov     ecx, [r15 + 24]
    call    tag_field
    cmp     dword [r15 + 32], 0
    je      .odb_tag_case_none
    test    rax, rax
    jz      .o_tc_fail
    cmp     r8, [r15 + 48]
    jne     .o_tc_fail
    mov     r11, r8
    mov     rcx, [r15 + 40]
    xor     edx, edx
.odb_tag_case_cmp:
    cmp     rdx, r11
    jae     .odb_tag_case_pass
    mov     r8b, [rax + rdx]
    cmp     r8b, [rcx + rdx]
    jne     .o_tc_fail
    inc     rdx
    jmp     .odb_tag_case_cmp
.odb_tag_case_none:
    test    rax, rax
    jnz     .o_tc_fail
.odb_tag_case_pass:
    OCHECK tc
    lea     rsi, [r15 + 56]
    inc     r12d
    jmp     .odb_tag_case_next

; --- ODB: odb_idx_find находит каждый объект и не находит чужой ---
.odb_find_start:
    lea     rsi, [odb_find_table]
    xor     r12d, r12d
.odb_find_next:
    cmp     r12d, ODB_FIND_COUNT
    jae     .packread_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 16]
    call    odb_idx_find
    mov     r11d, [r15 + 24]       ; ожидание: 1, 0 или -1
    cmp     r11d, 1
    je      .odb_find_want
    test    r11d, r11d
    jz      .odb_find_absent
    cmp     rax, -1                ; ждали неверную строку
    jne     .o_odf_fail
    jmp     .odb_find_pass
.odb_find_absent:
    test    rax, rax
    jnz     .o_odf_fail
    jmp     .odb_find_pass
.odb_find_want:
    cmp     rax, 1
    jne     .o_odf_fail
    cmp     rdx, [r15 + 32]        ; тип
    jne     .o_odf_fail
    cmp     rcx, [r15 + 40]        ; смещение
    jne     .o_odf_fail
    cmp     r8, [r15 + 48]         ; размер
    jne     .o_odf_fail
.odb_find_pass:
    OCHECK odf
    lea     rsi, [r15 + 56]
    inc     r12d
    jmp     .odb_find_next

; --- PACK READ: заголовки пака, записей и база дельты ---
; Заголовок пака — для каждого пака и всех отрицаний; записи — на смещениях
; из verify-pack, с проверкой типа, размера и курсора за заголовком; у
; OFS_DELTA — расстояние, у REF_DELTA — 20 байт SHA базы из verify-pack.
; Отказ в петле всегда ведёт к следующей записи/вектору (одна F и выход из
; итерации), поэтому бесконечных F нет.
.packread_start:
    lea     rsi, [packread_hdr_table]
    xor     r12d, r12d
.pr_hdr_next:
    cmp     r12d, PACKREAD_HDR_COUNT
    jae     .pr_pack_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    call    pack_read_header
    cmp     dword [r15 + 12], 0
    je      .pr_hdr_none
    cmp     rax, 1
    jne     .o_pkh_fail
    mov     r11d, [r15 + 16]
    cmp     edx, r11d               ; версия из заголовка
    jne     .o_pkh_fail
    mov     r11d, [r15 + 20]
    cmp     ecx, r11d               ; число объектов из заголовка
    jne     .o_pkh_fail
    jmp     .pr_hdr_pass
.pr_hdr_none:
    test    rax, rax                ; отрицание обязано дать 0
    jnz     .o_pkh_fail
.pr_hdr_pass:
    OCHECK pkh
    lea     rsi, [r15 + 32]
    inc     r12d
    jmp     .pr_hdr_next

.pr_pack_start:
    lea     rsi, [packread_pack_table]
    xor     r12d, r12d
.pr_pack_next:
    cmp     r12d, PACKREAD_PACK_COUNT
    jae     .pr_rec_start
    mov     r15, rsi
    mov     rbp, [r15]              ; данные пака
    mov     eax, [r15 + 8]
    add     rax, rbp
    mov     [pr_end], rax           ; конец данных
    mov     dword [pr_idx], 0
.pr_ent_loop:
    mov     ecx, [pr_idx]
    cmp     ecx, [r15 + 20]         ; число записей
    jae     .pr_ent_done
    imul    rcx, rcx, 40
    add     rcx, [r15 + 32]         ; таблица записей пака
    mov     [pr_ent], rcx
    mov     rdi, rbp
    mov     rsi, [pr_end]
    mov     rdx, rbp
    mov     eax, [rcx]              ; смещение записи
    add     rdx, rax
    call    pack_next_header
    mov     r11d, 1
    cmp     rax, 1
    jne     .pr_ent_bad
    mov     r10, [pr_ent]
    cmp     r8d, [r10 + 4]          ; тип записи
    jne     .pr_ent_bad
    mov     eax, [r10 + 8]
    cmp     ecx, eax                ; размер из заголовка
    jne     .pr_ent_bad
    mov     r9, rbp                 ; ожидаемый курсор за заголовком
    mov     eax, [r10]
    add     r9, rax
    mov     eax, [r10 + 12]
    add     r9, rax
    cmp     rdx, r9
    jne     .pr_ent_bad
    jmp     .pr_ent_check
.pr_ent_bad:
    xor     r11d, r11d
.pr_ent_check:
    cmp     r11d, 0
    je      .o_pke_fail
    OCHECK pke
    test    r11d, r11d
    jz      .pr_ent_advance         ; заголовок не прочитан — базу не трогаем
    mov     r10, [pr_ent]
    mov     eax, [r10 + 16]         ; вид базы: 0, 6 или 7
    test    eax, eax
    jz      .pr_ent_advance
    cmp     eax, 6
    jne     .pr_base_ref
    mov     rdi, rbp
    mov     rsi, [pr_end]
    call    pack_read_ofs
    mov     r10, [pr_ent]
    mov     r11d, 1
    cmp     rax, 1
    jne     .pr_base_bad
    mov     r9, [r10 + 24]          ; расстояние из verify-pack
    cmp     rcx, r9
    jne     .pr_base_bad
    mov     r8, rbp                 ; ожидаемый курсор за расстоянием
    mov     eax, [r10]
    add     r8, rax
    mov     eax, [r10 + 12]
    add     r8, rax
    mov     eax, [r10 + 20]
    add     r8, rax
    cmp     rdx, r8
    jne     .pr_base_bad
    jmp     .pr_base_done
.pr_base_ref:
    mov     rdi, rbp
    mov     rsi, [pr_end]
    call    pack_read_ref_delta
    mov     r10, [pr_ent]
    mov     r11d, 1
    cmp     rax, 1
    jne     .pr_base_bad
    mov     r11, [r10 + 32]         ; 20 байт SHA базы из verify-pack
    xor     ecx, ecx
.pr_ref_sha:
    cmp     ecx, 20
    jae     .pr_ref_sha_ok
    mov     al, [r9 + rcx]
    cmp     al, [r11 + rcx]
    jne     .pr_base_bad
    inc     ecx
    jmp     .pr_ref_sha
.pr_ref_sha_ok:
    mov     r11d, 1                 ; r11 выше был указателем на SHA
    mov     r8, rbp                 ; ожидаемый курсор за SHA
    mov     eax, [r10]
    add     r8, rax
    mov     eax, [r10 + 12]
    add     r8, rax
    mov     eax, [r10 + 20]
    add     r8, rax
    cmp     rdx, r8
    jne     .pr_base_bad
    jmp     .pr_base_done
.pr_base_bad:
    xor     r11d, r11d
.pr_base_done:
    cmp     r11d, 0
    je      .o_pkb_fail
    OCHECK pkb
.pr_ent_advance:
    inc     dword [pr_idx]
    jmp     .pr_ent_loop
.pr_ent_done:
    lea     rsi, [r15 + 40]
    inc     r12d
    jmp     .pr_pack_next

; Заголовок записи в 1, 2, 3 и 8 байт и отрицания (синтетика).
.pr_rec_start:
    lea     rsi, [packread_rec_table]
    xor     r12d, r12d
.pr_rec_next:
    cmp     r12d, PACKREAD_REC_COUNT
    jae     .pr_ofs_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     rsi, rdi
    mov     eax, [r15 + 8]
    add     rsi, rax                ; конец данных
    mov     rdx, rdi
    call    pack_next_header
    cmp     dword [r15 + 12], 0
    je      .pr_rec_none
    cmp     rax, 1
    jne     .o_pkr_fail
    cmp     r8d, [r15 + 16]
    jne     .o_pkr_fail
    mov     r11, [r15 + 24]         ; размер: старшие группы до 8 байт
    cmp     rcx, r11
    jne     .o_pkr_fail
    mov     r11, [r15]
    mov     eax, [r15 + 8]
    add     r11, rax
    cmp     rdx, r11                ; курсор за всем заголовком
    jne     .o_pkr_fail
    jmp     .pr_rec_pass
.pr_rec_none:
    test    rax, rax
    jnz     .o_pkr_fail
.pr_rec_pass:
    OCHECK pkr
    lea     rsi, [r15 + 32]
    inc     r12d
    jmp     .pr_rec_next

; Расстояние OFS_DELTA на границах групп и обрезанные числа.
.pr_ofs_start:
    lea     rsi, [packread_ofs_table]
    xor     r12d, r12d
.pr_ofs_next:
    cmp     r12d, PACKREAD_OFS_COUNT
    jae     .pr_ref_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     rsi, rdi
    mov     eax, [r15 + 8]
    add     rsi, rax
    mov     rdx, rdi
    call    pack_read_ofs
    cmp     dword [r15 + 12], 0
    je      .pr_ofs_none
    cmp     rax, 1
    jne     .o_pko_fail
    mov     r11, [r15 + 16]
    cmp     rcx, r11
    jne     .o_pko_fail
    mov     r11, [r15]
    mov     eax, [r15 + 8]
    add     r11, rax
    cmp     rdx, r11
    jne     .o_pko_fail
    jmp     .pr_ofs_pass
.pr_ofs_none:
    test    rax, rax
    jnz     .o_pko_fail
.pr_ofs_pass:
    OCHECK pko
    lea     rsi, [r15 + 32]
    inc     r12d
    jmp     .pr_ofs_next

; SHA базы REF_DELTA: 20 байт и обрезанный хвост.
.pr_ref_start:
    lea     rsi, [packread_ref_table]
    xor     r12d, r12d
.pr_ref_next:
    cmp     r12d, PACKREAD_REF_COUNT
    jae     .pi_start
    mov     r15, rsi
    mov     rdi, [r15]
    mov     rsi, rdi
    mov     eax, [r15 + 8]
    add     rsi, rax
    mov     rdx, rdi
    mov     eax, [r15 + 24]
    add     rdx, rax                ; курсор (для отрицания — за концом)
    call    pack_read_ref_delta
    cmp     dword [r15 + 12], 0
    je      .pr_ref_none
    cmp     rax, 1
    jne     .o_pkf_fail
    mov     r11, [r15 + 16]
    xor     ecx, ecx
.pr_ref_bytes:
    cmp     ecx, 20
    jae     .pr_ref_bytes_ok
    mov     al, [r9 + rcx]
    cmp     al, [r11 + rcx]
    jne     .o_pkf_fail
    inc     ecx
    jmp     .pr_ref_bytes
.pr_ref_bytes_ok:
    mov     r11, [r15]
    mov     eax, [r15 + 8]
    add     r11, rax
    cmp     rdx, r11                ; курсор за 20 байтами
    jne     .o_pkf_fail
    jmp     .pr_ref_pass
.pr_ref_none:
    test    rax, rax
    jnz     .o_pkf_fail
.pr_ref_pass:
    OCHECK pkf
    lea     rsi, [r15 + 32]
    inc     r12d
    jmp     .pr_ref_next

; --- PACK INFLATE: разжатие записи пака, конец потока и цепочка дельт ---
; Для каждой записи обоих паков сжатый поток [курсор, граница) копируется в
; guard-область входа: данные кончаются ровно на PROT_NONE, поэтому чтение за
; границей записи — падение, а не чтение соседних байт пака. Точки:
;   pin — длина тела совпала с размером из заголовка записи;
;   pie — конец zlib-потока (R9) совпал с границей записи из verify-pack:
;         поток скопирован так, что его граница — адрес guard-страницы,
;         значит R9 == guard и есть «первый байт за потоком == граница»;
;   pic — тело полной записи дословно совпало с git cat-file;
;   pid — тело дельты разжато, delta_apply к телу базы из арены дало тело
;         цели из git cat-file; база берётся из арены, поэтому цепочка
;         глубины 2 и глубже разворачивается по порядку записей.
.pi_start:
    mov     edi, PACKINFLATE_REGION
    call    guard_map
    mov     [pi_grd_in], rax
    mov     edi, PACKINFLATE_REGION
    call    guard_map
    mov     [pi_grd_a], rax
    mov     edi, PACKINFLATE_REGION
    call    guard_map
    mov     [pi_grd_o], rax

    ; курсор за границей записи: pack_inflate_entry обязан вернуть -3
    mov     rdi, [pi_grd_in]
    mov     rsi, [pi_grd_in]        ; граница
    lea     rdx, [rsi + 1]          ; курсор за границей
    mov     rcx, [pi_grd_o]
    xor     r8d, r8d
    call    pack_inflate_entry
    cmp     rax, -3
    jne     .o_pib_fail
    OCHECK pib

    ; курсор на границе: потока нет — ошибка формата -1
    mov     rdi, [pi_grd_in]
    mov     rsi, [pi_grd_in]
    mov     rdx, rsi                ; курсор равен границе
    mov     rcx, [pi_grd_o]
    xor     r8d, r8d
    call    pack_inflate_entry
    cmp     rax, -1
    jne     .o_pie0_fail
    OCHECK pie0

    lea     rsi, [packinflate_pack_table]
    xor     r12d, r12d
.pi_pack:
    cmp     r12d, PACKINFLATE_PACK_COUNT
    jae     .pil_start
    mov     r15, rsi
    mov     rbp, [r15]              ; данные пака
    mov     qword [pi_used], 0
    mov     dword [pi_idx], 0
    ; тела предыдущего пака не должны попасть в этот
    lea     rdi, [pi_ptr]
    lea     rsi, [pi_len]
    lea     rax, [pi_arena]
    mov     ecx, PACKINFLATE_ENTRY_MAX
.pi_zero:
    mov     [rdi], rax
    mov     qword [rsi], 0
    add     rdi, 8
    add     rsi, 8
    dec     ecx
    jnz     .pi_zero
.pi_entry:
    mov     ecx, [pi_idx]
    cmp     ecx, [r15 + 12]         ; число записей пака
    jae     .pi_pack_next
    imul    rcx, rcx, 40
    add     rcx, [r15 + 16]         ; запись таблицы
    mov     [pi_ent], rcx

    ; 1. сжатый поток записи — копия к guard-странице входа
    mov     eax, [rcx + 4]          ; граница записи (смещение)
    mov     esi, [rcx]              ; курсор сжатого потока
    sub     rax, rsi
    lea     rdi, [rbp + rsi]
    mov     rsi, rax
    mov     rdx, [pi_grd_in]
    call    pi_copy_in
    mov     [pi_stream], rax

    ; 2. разжатие с границей записи: R9 — первый байт за потоком
    mov     rcx, [pi_ent]
    mov     r11d, [rcx + 12]        ; размер тела из заголовка
    mov     r9, [pi_grd_o]
    sub     r9, r11                 ; буфер ровно на размер тела
    mov     rdi, [pi_stream]
    mov     rsi, [pi_grd_in]        ; граница записи = guard-страница
    mov     rdx, [pi_stream]
    mov     rcx, r9
    mov     r8, r11
    call    pack_inflate_entry
    mov     [pi_ret], rax
    mov     [pi_end], r9

    ; --- pin: число байт тела ---
    mov     rcx, [pi_ent]
    mov     r11d, [rcx + 12]
    xor     r8d, r8d
    cmp     qword [pi_ret], r11
    sete    r8b
    test    r8b, r8b
    jz      .o_pin_fail
    OCHECK pin
    test    r8b, r8b
    jz      .pi_entry_advance

    ; --- pie: конец потока равен границе записи ---
    xor     r8d, r8d
    mov     rax, [pi_end]
    cmp     rax, [pi_grd_in]
    sete    r8b
    test    r8b, r8b
    jz      .o_pie_fail
    OCHECK pie
    test    r8b, r8b
    jz      .pi_entry_advance

    mov     rcx, [pi_ent]
    mov     eax, [rcx + 16]         ; номер записи базы (-1 — полная запись)
    test    eax, eax
    jns     .pi_delta

    ; --- полная запись: тело уже в буфере вывода ---
    mov     r11d, [rcx + 12]
    mov     rdi, [pi_grd_o]
    sub     rdi, r11
    mov     esi, [pi_ret]
    call    pi_save                 ; тело — в арену под номером записи
    mov     rcx, [pi_ent]
    mov     r11d, [rcx + 12]
    mov     r9d, [rcx + 24]         ; длина тела git cat-file
    xor     r8d, r8d
    cmp     r9d, r11d
    jne     .pi_pic_adv
    mov     rdi, [pi_grd_o]
    sub     rdi, r11
    mov     rsi, [rcx + 32]
    mov     edx, r9d
    call    pi_cmp
    mov     r8d, eax
.pi_pic_adv:
    test    r8b, r8b
    jz      .o_pic_fail
    OCHECK pic
    jmp     .pi_entry_advance

    ; --- дельта: база из арены, результат — в guard-область входа ---
.pi_delta:
    ; база: тело записи базы копируется к guard-странице
    mov     rcx, [pi_ent]
    mov     eax, [rcx + 16]
    lea     r10, [pi_len]
    mov     esi, [r10 + rax * 8]
    mov     [pi_base_len], rsi
    lea     r10, [pi_ptr]
    mov     rdi, [r10 + rax * 8]
    mov     rdx, [pi_grd_a]
    call    pi_copy_in
    mov     [pi_base_ptr], rax

    ; дельта: разжатое тело записи в буфере вывода, конец у guard-страницы
    mov     rcx, [pi_ent]
    mov     eax, [rcx + 12]         ; размер = длина тела дельты
    mov     [pi_delta_len], rax
    mov     r11, [pi_grd_o]
    sub     r11, rax
    mov     [pi_delta_ptr], r11
    mov     eax, [rcx + 24]         ; длина результата из git cat-file
    mov     [pi_res_len], rax
    mov     r8, [pi_grd_in]
    sub     r8, rax
    mov     rdi, [pi_base_ptr]
    mov     rsi, [pi_base_len]
    mov     rdx, [pi_delta_ptr]
    mov     rcx, [pi_delta_len]
    mov     r9, [pi_res_len]
    call    delta_apply
    mov     [pi_ret], rax
    test    rax, rax
    js      .pi_pid_check
    cmp     rax, [pi_res_len]       ; больше буфера быть не может
    ja      .pi_pid_check
    mov     rdi, [pi_grd_in]
    sub     rdi, [pi_res_len]
    mov     esi, eax
    call    pi_save                 ; тело цели — в арену
.pi_pid_check:
    mov     rcx, [pi_ent]
    mov     r11d, [rcx + 24]
    xor     r8d, r8d
    mov     rax, [pi_ret]
    cmp     rax, r11
    jne     .pi_pid_adv
    mov     rdi, [pi_grd_in]
    sub     rdi, r11
    mov     rsi, [rcx + 32]
    mov     edx, r11d
    call    pi_cmp
    mov     r8d, eax
.pi_pid_adv:
    test    r8b, r8b
    jz      .o_pid_fail
    OCHECK pid

.pi_entry_advance:
    inc     dword [pi_idx]
    jmp     .pi_entry
.pi_pack_next:
    lea     rsi, [r15 + 32]
    inc     r12d
    jmp     .pi_pack

; --- INFLATE_LIM: предел вывода и старый inflate на тех же потоках ---
; Каждый вектор: код inflate_lim (-1 с inf_err, -2 или длина тела с проверкой
; содержимого), затем код inflate на том же потоке — прежние коды. Буферы
; обоих вызовов кончаются на guard-странице: запись за вместимость падает.
.pil_start:
    lea     rsi, [inflate_lim_table]
    xor     r12d, r12d
.pil_next:
    cmp     r12d, INFLATE_LIM_COUNT
    jae     .dan_start
    mov     r15, rsi

    ; поток — копия к guard-странице входа
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [pi_grd_in]
    call    pi_copy_in
    mov     [pil_stream], rax

    ; inflate_lim: вывод ровно на вместимость, конец у guard-страницы
    mov     ecx, [r15 + 16]         ; вместимость
    mov     r8, [pi_grd_o]
    sub     r8, rcx
    mov     rdi, [pil_stream]
    mov     esi, [r15 + 8]
    mov     rdx, r8
    call    inflate_lim
    mov     r11d, [r15 + 20]        ; ожидаемый код
    xor     r8d, r8d
    cmp     eax, r11d
    jne     .pil_lim_adv
    cmp     r11d, -1
    jne     .pil_lim_positive
    mov     eax, [inf_err]
    cmp     eax, [r15 + 24]         ; ожидаемый код ошибки формата
    jne     .pil_lim_adv
    mov     r8d, 1
    jmp     .pil_lim_adv
.pil_lim_positive:
    test    r11d, r11d
    js      .pil_lim_ok             ; -2: проверяется только код
    mov     rdi, [pi_grd_o]
    mov     ecx, [r15 + 16]
    sub     rdi, rcx
    mov     rsi, [r15 + 40]         ; разжатые байты
    mov     edx, [r15 + 12]
    call    pi_cmp
    mov     r8d, eax
    jmp     .pil_lim_adv
.pil_lim_ok:
    mov     r8d, 1
.pil_lim_adv:
    test    r8b, r8b
    jz      .o_pilc_fail
    OCHECK pilc

    ; старый inflate: предела нет, вывод ожидаемой длины
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     ecx, [r15 + 12]         ; длина разжатого
    mov     rdx, [pi_grd_o]
    sub     rdx, rcx
    call    inflate
    mov     r11d, [r15 + 28]        ; ожидаемый код inflate
    xor     r8d, r8d
    cmp     eax, r11d
    jne     .pil_old_adv
    cmp     r11d, -1
    jne     .pil_old_positive
    mov     eax, [inf_err]
    cmp     eax, [r15 + 32]
    jne     .pil_old_adv
    mov     r8d, 1
    jmp     .pil_old_adv
.pil_old_positive:
    mov     rdi, [pi_grd_o]
    mov     ecx, [r15 + 12]
    sub     rdi, rcx
    mov     rsi, [r15 + 40]
    mov     edx, [r15 + 12]
    call    pi_cmp
    mov     r8d, eax
.pil_old_adv:
    test    r8b, r8b
    jz      .o_pilo_fail
    OCHECK pilo
    lea     rsi, [r15 + 48]
    inc     r12d
    jmp     .pil_next

; --- DELTA_APPLY: отрицательные векторы применения дельты ---
; База и дельта копируются к guard-страницам, результат — тоже; каждый
; вектор обязан дать ровно свой код: -1 (дельта неверна) или -2 (не влезло).
.dan_start:
    lea     rsi, [delta_apply_neg_table]
    xor     r12d, r12d
.dan_next:
    cmp     r12d, DELTA_APPLY_NEG_COUNT
    jae     .dap_start
    mov     r15, rsi

    mov     rdi, [r15]              ; база
    mov     esi, [r15 + 16]
    mov     rdx, [pi_grd_a]
    call    pi_copy_in
    mov     [dan_base], rax
    mov     rdi, [r15 + 8]          ; дельта
    mov     esi, [r15 + 20]
    mov     rdx, [pi_grd_in]
    call    pi_copy_in
    mov     [dan_delta], rax

    mov     ecx, [r15 + 24]         ; вместимость
    mov     r8, [pi_grd_o]
    sub     r8, rcx
    mov     rdi, [dan_base]
    mov     esi, [r15 + 16]
    mov     rdx, [dan_delta]
    mov     ecx, [r15 + 20]
    mov     r9d, [r15 + 24]
    call    delta_apply
    cmp     eax, [r15 + 28]
    jne     .o_dan_fail
    OCHECK dan
    lea     rsi, [r15 + 40]
    inc     r12d
    jmp     .dan_next

; --- DELTA_APPLY: положительный вектор (пустая база, только insert) ---
; Недостающий вектор прошлого среза: база пустая, дельта — два varint'а и
; литералы; результат обязан совпасть с литералами побайтно.
.dap_start:
    lea     rsi, [delta_apply_pos_table]
    xor     r12d, r12d
.dap_next:
    cmp     r12d, DELTA_APPLY_POS_COUNT
    jae     .odbio_start
    mov     r15, rsi
    mov     rdi, [r15]              ; база (пустая)
    mov     esi, [r15 + 16]
    mov     rdx, [pi_grd_a]
    call    pi_copy_in
    mov     [dan_base], rax
    mov     rdi, [r15 + 8]          ; дельта
    mov     esi, [r15 + 20]
    mov     rdx, [pi_grd_in]
    call    pi_copy_in
    mov     [dan_delta], rax
    mov     ecx, [r15 + 24]         ; вместимость = длина литералов
    mov     r8, [pi_grd_o]
    sub     r8, rcx
    mov     rdi, [dan_base]
    mov     esi, [r15 + 16]
    mov     rdx, [dan_delta]
    mov     ecx, [r15 + 20]
    mov     r9d, [r15 + 24]
    call    delta_apply
    cmp     eax, [r15 + 28]         ; длина результата
    jne     .o_dap_fail
    mov     rdi, [pi_grd_o]
    mov     ecx, [r15 + 28]
    sub     rdi, rcx
    mov     rsi, [r15 + 32]         ; литералы
    mov     edx, [r15 + 28]
    call    pi_cmp
    test    eax, eax
    jz      .o_dap_fail
    OCHECK dap
    lea     rsi, [r15 + 40]
    inc     r12d
    jmp     .dap_next

; --- ODB IO: хранилище объектов поверх драйвера ввода-вывода ---
; objects.idx и objects.bin от make_store.py читаются с диска системными
; вызовами open/read/lseek: ядру они запрещены, тело и строку индекса ему
; подают callback'и. Буферы callback'ов прижаты к guard-страницам: чтение и
; запись кончаются ровно на PROT_NONE. Буфер строки индекса — 96 байт (самая
; длинная строка make_store.py в этих векторах 52 байта). Если файлы
; хранилища не прочитались — одна F и выход из раздела.
.odbio_start:
    lea     rdi, [odbio_idx_path]
    mov     esi, ODBIO_IDX_LEN
    call    oi_load
    test    rax, rax
    jz      .oi_store_broken
    cmp     rdx, ODBIO_IDX_LEN
    jne     .oi_store_broken
    mov     [oi_idx_guard], rax
    mov     [oi_idx_len], rdx
    lea     rdi, [odbio_bin_path]
    mov     esi, ODBIO_BIN_LEN
    call    oi_load
    test    rax, rax
    jz      .oi_store_broken
    cmp     rdx, ODBIO_BIN_LEN
    jne     .oi_store_broken
    mov     [oi_bin_guard], rax
    mov     [oi_bin_len], rdx
    ; остальные guard-области
    mov     edi, ODBIO_BODY_MAX
    call    guard_map
    mov     [oi_get_guard], rax
    mov     edi, ODBIO_BIN_LEN
    call    guard_map
    mov     [oi_putbin_guard], rax
    mov     edi, ODBIO_IDX_LEN
    call    guard_map
    mov     [oi_putidx_guard], rax
    mov     edi, ODBIO_LINE_BUF
    call    guard_map
    mov     [oi_line_guard], rax
    mov     edi, ODBIO_BAD_IDX_LEN
    call    guard_map
    mov     [oi_bad_guard], rax
    mov     edi, ODBIO_NOEOL_LEN
    call    guard_map
    mov     [oi_noeol_guard], rax
    mov     edi, 40
    call    guard_map
    mov     [oi_absent_guard], rax
    ; битый индекс и индекс без '\n' в конце — к guard-страницам
    mov     rdi, [oi_bad_guard]
    sub     rdi, ODBIO_BAD_IDX_LEN
    lea     rsi, [odbio_bad_idx]
    mov     ecx, ODBIO_BAD_IDX_LEN
    rep     movsb
    mov     rdi, [oi_noeol_guard]
    sub     rdi, ODBIO_NOEOL_LEN
    lea     rsi, [odbio_noeol_idx]
    mov     ecx, ODBIO_NOEOL_LEN
    rep     movsb
    ; пустое хранилище под запись: в запросе odb_put одно поле контекста,
    ; поэтому оба callback'а получают один контекст с двумя счётчиками;
    ; длины с нуля, буферы кончаются на guard-странице
    mov     rax, [oi_putbin_guard]
    sub     rax, ODBIO_BIN_LEN
    mov     [oi_ctx], rax
    mov     qword [oi_ctx + 8], 0
    mov     qword [oi_ctx + 16], ODBIO_BIN_LEN
    mov     rax, [oi_putidx_guard]
    sub     rax, ODBIO_IDX_LEN
    mov     [oi_ctx + 24], rax
    mov     qword [oi_ctx + 32], 0
    mov     qword [oi_ctx + 40], ODBIO_IDX_LEN
    mov     byte [rbx + r13], '.'   ; oi_store: файлы хранилища прочитались
    inc     r13d
    jmp     .oi_open_start
.oi_store_broken:
    mov     byte [rbx + r13], 'F'
    inc     r14d
    inc     r13d
    jmp     finish

.oi_open_start:
    ; odb_open: число корректных строк индекса
    call    oi_use_file_idx
    lea     rdi, [oi_open_req]
    mov     rax, [oi_cur_idx]
    mov     [rdi], rax
    mov     rax, [oi_cur_idx_len]
    mov     [rdi + 8], rax
    call    odb_open
    cmp     rax, ODBIO_COUNT
    jne     .o_oi_open_fail
    OCHECK oi_open

    ; odb_open: битая строка -> -1
    lea     rdi, [oi_open_req]
    mov     rax, [oi_bad_guard]
    sub     rax, ODBIO_BAD_IDX_LEN
    mov     [rdi], rax
    mov     qword [rdi + 8], ODBIO_BAD_IDX_LEN
    call    odb_open
    cmp     rax, -1
    jne     .o_oi_bad_fail
    OCHECK oi_bad

    ; odb_open: пустой индекс -> 0 строк
    mov     qword [oi_open_req], 0
    mov     qword [oi_open_req + 8], 0
    lea     rdi, [oi_open_req]
    call    odb_open
    test    rax, rax
    jnz     .o_oi_empty_fail
    OCHECK oi_empty

    ; odb_open: индекс без '\n' в конце — последняя строка корректна
    lea     rdi, [oi_open_req]
    mov     rax, [oi_noeol_guard]
    sub     rax, ODBIO_NOEOL_LEN
    mov     [rdi], rax
    mov     qword [rdi + 8], ODBIO_NOEOL_LEN
    call    odb_open
    cmp     rax, ODBIO_COUNT
    jne     .o_oi_noeol_fail
    OCHECK oi_noeol

    ; odb_get: каждый SHA из индекса даёт тело git cat-file побайтно
    lea     r15, [odbio_rec_table]
    xor     r12d, r12d
.oi_get_next:
    cmp     r12d, ODBIO_COUNT
    jae     .oi_absent_start
    call    oi_use_file_idx
    call    oi_bin_ctx
    mov     rdi, [r15]              ; 40 hex
    mov     rsi, [oi_get_guard]
    sub     rsi, [r15 + 40]         ; тело кончается на guard-странице
    mov     rdx, [r15 + 40]         ; вместимость = размер
    lea     rcx, [oi_cb_read]
    lea     r8, [oi_read_ctx]
    call    oi_get_req_fill
    lea     rdi, [oi_get_req]
    call    odb_get
    cmp     rax, [r15 + 40]
    jne     .o_oi_get_fail
    mov     rdi, [oi_get_req + 40]
    mov     rsi, [r15 + 8]
    mov     edx, [r15 + 40]
    call    pi_cmp
    test    eax, eax
    jz      .o_oi_get_fail
    cmp     qword [oi_read_ctx + 16], 1
    jne     .o_oi_get_fail          ; callback обязан быть вызван ровно раз
    OCHECK oi_get
    add     r15, 96
    inc     r12d
    jmp     .oi_get_next

    ; odb_get: отсутствующий SHA -> 0, callback не зовётся
.oi_absent_start:
    lea     r15, [odbio_absent_table]
    xor     r12d, r12d
.oi_absent_next:
    cmp     r12d, ODBIO_ABSENT_COUNT
    jae     .oi_emptyobj_start
    mov     rdi, [oi_absent_guard]
    sub     rdi, 40
    mov     rsi, [r15]
    mov     ecx, 40
    rep     movsb
    call    oi_use_file_idx
    call    oi_bin_ctx
    mov     rdi, [oi_absent_guard]
    sub     rdi, 40
    mov     rsi, [oi_get_guard]
    mov     edx, 40
    lea     rcx, [oi_cb_read]
    lea     r8, [oi_read_ctx]
    call    oi_get_req_fill
    lea     rdi, [oi_get_req]
    call    odb_get
    cmp     rax, -4
    jne     .o_oi_absent_fail       ; объекта нет — это -4
    cmp     qword [oi_read_ctx + 16], 0
    jne     .o_oi_absent_fail
    OCHECK oi_absent
    add     r15, 8
    inc     r12d
    jmp     .oi_absent_next

    ; odb_get: пустой blob — 0 байт тела (отличается от -4 «объекта нет»)
.oi_emptyobj_start:
    call    oi_use_file_idx
    call    oi_bin_ctx
    lea     r15, [odbio_rec_table + ODBIO_EMPTY_REC * 96]
    mov     rdi, [r15]
    mov     rsi, [oi_get_guard]
    xor     edx, edx                ; вместимость 0 = размер пустого тела
    lea     rcx, [oi_cb_read]
    lea     r8, [oi_read_ctx]
    call    oi_get_req_fill
    lea     rdi, [oi_get_req]
    call    odb_get
    test    rax, rax
    jnz     .o_oi_emptyobj_fail
    cmp     qword [oi_read_ctx + 16], 1
    jne     .o_oi_emptyobj_fail     ; callback позван ровно один раз
    OCHECK oi_emptyobj

    ; odb_get: неверная строка индекса -> -1
.oi_badget_start:
    call    oi_bin_ctx
    mov     rax, [oi_bad_guard]
    sub     rax, ODBIO_BAD_IDX_LEN
    mov     [oi_cur_idx], rax
    mov     qword [oi_cur_idx_len], ODBIO_BAD_IDX_LEN
    mov     rdi, [odbio_rec_table]  ; 40 hex первого объекта
    mov     rsi, [oi_get_guard]
    mov     edx, 64
    lea     rcx, [oi_cb_read]
    lea     r8, [oi_read_ctx]
    call    oi_get_req_fill
    lea     rdi, [oi_get_req]
    call    odb_get
    cmp     rax, -1
    jne     .o_oi_badget_fail
    OCHECK oi_badget

    ; odb_get: отказ callback'а чтения -> -2
    call    oi_use_file_idx
    call    oi_bin_ctx
    lea     r15, [odbio_rec_table + ODBIO_FIRST_FULL * 96]
    mov     rdi, [r15]
    mov     rsi, [oi_get_guard]
    sub     rsi, [r15 + 40]
    mov     rdx, [r15 + 40]
    lea     rcx, [oi_cb_read_refuse]
    lea     r8, [oi_read_ctx]
    call    oi_get_req_fill
    lea     rdi, [oi_get_req]
    call    odb_get
    cmp     rax, -2
    jne     .o_oi_refuse_fail
    OCHECK oi_refuse

    ; odb_get: callback читает на байт меньше -> -2
    mov     rdi, [r15]
    mov     rsi, [oi_get_guard]
    sub     rsi, [r15 + 40]
    mov     rdx, [r15 + 40]
    lea     rcx, [oi_cb_read_short]
    lea     r8, [oi_read_ctx]
    call    oi_get_req_fill
    lea     rdi, [oi_get_req]
    call    odb_get
    cmp     rax, -2
    jne     .o_oi_short_fail
    OCHECK oi_short

    ; odb_get: вместимость на байт меньше размера -> -3, callback НЕ вызван
    ; (callback отказа: если бы его позвали, вышло бы -2, а не -3)
    mov     qword [oi_read_ctx + 16], 0
    mov     rax, [r15 + 40]
    dec     rax
    mov     rdi, [r15]
    mov     rsi, [oi_get_guard]
    sub     rsi, rax
    mov     rdx, rax
    lea     rcx, [oi_cb_read_refuse]
    lea     r8, [oi_read_ctx]
    call    oi_get_req_fill
    lea     rdi, [oi_get_req]
    call    odb_get
    cmp     rax, -3
    jne     .o_oi_small_fail
    cmp     qword [oi_read_ctx + 16], 0
    jne     .o_oi_small_fail
    OCHECK oi_small

    ; odb_put: каждый объект в пустое хранилище, строка — как у make_store.py
    lea     r15, [odbio_rec_table]
    xor     r12d, r12d
.oi_put_next:
    cmp     r12d, ODBIO_COUNT
    jae     .oi_put_check
    mov     rax, [oi_ctx + 32]
    mov     [oi_before], rax
    mov     rbp, [oi_ctx + 8]
    mov     rdi, r15
    lea     rsi, [oi_cb_bin]
    lea     rdx, [oi_cb_idx]
    lea     rcx, [oi_ctx + 8]
    lea     r8, [oi_ctx]
    call    oi_put_fill
    lea     rdi, [oi_put_req]
    call    odb_put
    cmp     eax, 1
    jne     .o_oi_put_fail
    ; строка индекса дословно совпала со строкой make_store.py
    mov     rdi, [oi_ctx + 24]
    add     rdi, [oi_before]
    mov     rsi, [r15 + 48]
    mov     edx, [r15 + 56]
    call    pi_cmp
    test    eax, eax
    jz      .o_oi_put_fail
    ; длина индекса выросла ровно на строку
    mov     rax, [oi_ctx + 32]
    sub     rax, [oi_before]
    cmp     rax, [r15 + 56]
    jne     .o_oi_put_fail
    ; тело легло в bin: длина и байты
    mov     rax, [oi_ctx + 8]
    sub     rax, rbp
    cmp     rax, [r15 + 16]
    jne     .o_oi_put_fail
    mov     rdi, [oi_ctx]
    add     rdi, rbp
    mov     rsi, [r15 + 8]
    mov     edx, [r15 + 16]
    call    pi_cmp
    test    eax, eax
    jz      .o_oi_put_fail
    OCHECK oi_put
    add     r15, 96
    inc     r12d
    jmp     .oi_put_next

.oi_put_check:
    ; построенный bin дословно равен objects.bin
    cmp     qword [oi_ctx + 8], ODBIO_BIN_LEN
    jne     .o_oi_putbin_fail
    mov     rdi, [oi_ctx]
    mov     rsi, [oi_bin_guard]
    sub     rsi, [oi_bin_len]
    mov     edx, ODBIO_BIN_LEN
    call    pi_cmp
    test    eax, eax
    jz      .o_oi_putbin_fail
    OCHECK oi_putbin
    ; построенный idx дословно равен objects.idx
    cmp     qword [oi_ctx + 32], ODBIO_IDX_LEN
    jne     .o_oi_putidx_fail
    mov     rdi, [oi_ctx + 24]
    mov     rsi, [oi_idx_guard]
    sub     rsi, [oi_idx_len]
    mov     edx, ODBIO_IDX_LEN
    call    pi_cmp
    test    eax, eax
    jz      .o_oi_putidx_fail
    OCHECK oi_putidx

    ; odb_get из построенного хранилища возвращает исходное тело
    call    oi_use_sink_idx
    lea     r15, [odbio_rec_table]
    xor     r12d, r12d
.oi_back_next:
    cmp     r12d, ODBIO_COUNT
    jae     .oi_neg_start
    mov     rdi, [oi_ctx]
    mov     rsi, [oi_ctx + 8]
    call    oi_ctx_set
    mov     rdi, [r15]
    mov     rsi, [oi_get_guard]
    sub     rsi, [r15 + 40]
    mov     rdx, [r15 + 40]
    lea     rcx, [oi_cb_read]
    lea     r8, [oi_read_ctx]
    call    oi_get_req_fill
    lea     rdi, [oi_get_req]
    call    odb_get
    cmp     rax, [r15 + 40]
    jne     .o_oi_back_fail
    mov     rdi, [oi_get_req + 40]
    mov     rsi, [r15 + 8]
    mov     edx, [r15 + 40]
    call    pi_cmp
    test    eax, eax
    jz      .o_oi_back_fail
    OCHECK oi_back
    add     r15, 96
    inc     r12d
    jmp     .oi_back_next

.oi_neg_start:
    ; отказы записи: счётчики длин — с нуля
    mov     qword [oi_ctx + 8], 0
    mov     qword [oi_ctx + 32], 0

    ; odb_put без адреса текущей длины bin: смещение вернул callback
    lea     r15, [odbio_rec_table]
    mov     rdi, r15
    lea     rsi, [oi_cb_bin]
    lea     rdx, [oi_cb_idx]
    xor     ecx, ecx                ; поля 56 нет
    lea     r8, [oi_ctx]
    call    oi_put_fill
    lea     rdi, [oi_put_req]
    call    odb_put
    cmp     eax, 1
    jne     .o_oi_putoff_fail
    cmp     qword [oi_ctx + 32], 0   ; строка должна появиться
    je      .o_oi_putoff_fail
    mov     rdi, [oi_ctx + 24]
    mov     rsi, [r15 + 48]          ; строка make_store со смещением 0
    mov     edx, [r15 + 56]
    call    pi_cmp
    test    eax, eax
    jz      .o_oi_putoff_fail
    OCHECK oi_putoff
    mov     qword [oi_ctx + 8], 0
    mov     qword [oi_ctx + 32], 0

    ; callback bin вернул чужое смещение -> -2 (строка соврала бы о теле)
    mov     rdi, r15
    lea     rsi, [oi_cb_bin_lie]
    lea     rdx, [oi_cb_idx]
    lea     rcx, [oi_ctx + 8]
    lea     r8, [oi_ctx]
    call    oi_put_fill
    lea     rdi, [oi_put_req]
    call    odb_put
    cmp     eax, -2
    jne     .o_oi_binlie_fail
    cmp     qword [oi_ctx + 32], 0   ; до строки дело не дошло
    jne     .o_oi_binlie_fail
    OCHECK oi_binlie

    ; отказ callback'а bin -> -2: ни тела, ни строки
    lea     r15, [odbio_rec_table]
    mov     rdi, r15
    lea     rsi, [oi_cb_bin_refuse]
    lea     rdx, [oi_cb_idx]
    lea     rcx, [oi_ctx + 8]
    lea     r8, [oi_ctx]
    call    oi_put_fill
    lea     rdi, [oi_put_req]
    call    odb_put
    cmp     eax, -2
    jne     .o_oi_binfail_fail
    cmp     qword [oi_ctx + 8], 0
    jne     .o_oi_binfail_fail
    cmp     qword [oi_ctx + 32], 0
    jne     .o_oi_binfail_fail
    OCHECK oi_binfail

    ; отказ callback'а idx -> -2: тело уже дописано (порядок), строки нет
    mov     rdi, r15
    lea     rsi, [oi_cb_bin]
    lea     rdx, [oi_cb_idx_refuse]
    lea     rcx, [oi_ctx + 8]
    lea     r8, [oi_ctx]
    call    oi_put_fill
    lea     rdi, [oi_put_req]
    call    odb_put
    cmp     eax, -2
    jne     .o_oi_idxfail_fail
    mov     rax, [oi_ctx + 8]
    cmp     rax, [r15 + 16]
    jne     .o_oi_idxfail_fail
    cmp     qword [oi_ctx + 32], 0
    jne     .o_oi_idxfail_fail
    OCHECK oi_idxfail

    ; неверный тип -> -1
    mov     qword [oi_put_req], 0
    lea     rdi, [oi_put_req]
    call    odb_put
    cmp     rax, -1
    jne     .o_oi_type0_fail
    OCHECK oi_type0
    mov     qword [oi_put_req], 5
    lea     rdi, [oi_put_req]
    call    odb_put
    cmp     rax, -1
    jne     .o_oi_type5_fail
    OCHECK oi_type5

    ; нулевой запрос -> -1
    xor     edi, edi
    call    odb_put
    cmp     rax, -1
    jne     .o_oi_null_fail
    OCHECK oi_null

    ; строка индекса с 19-значным смещением: *длина bin = 2^63-1
    ; (ответ callback'а знаковый: большее смещение значило бы отказ)
    mov     qword [oi_ctx_big], 0
    mov     rax, ODBIO_BIG_OFFSET   ; 19 цифр: imm32 здесь не годится
    mov     [oi_ctx_big + 8], rax
    mov     qword [oi_ctx_big + 16], 0
    mov     rax, [oi_ctx + 24]            ; общий буфер строки индекса
    mov     [oi_ctx_big + 24], rax
    mov     qword [oi_ctx_big + 32], 0    ; строка уйдёт в начало буфера
    mov     qword [oi_ctx_big + 40], ODBIO_IDX_LEN
    lea     rdi, [odbio_rec_table]
    lea     rsi, [oi_cb_bin_offset]
    lea     rdx, [oi_cb_idx]
    lea     rcx, [oi_ctx_big + 8]
    lea     r8, [oi_ctx_big]
    call    oi_put_fill
    lea     rdi, [oi_put_req]
    call    odb_put
    cmp     eax, 1
    jne     .o_oi_big_fail
    mov     rdi, [oi_line_guard]
    sub     rdi, ODBIO_LINE_BUF
    mov     rsi, [odbio_big_line_ptr]
    mov     edx, ODBIO_BIG_LINE_LEN
    call    pi_cmp
    test    eax, eax
    jz      .o_oi_big_fail
    OCHECK oi_big

    ; object_sha: для каждого объекта равен SHA git
    lea     r15, [odbio_rec_table]
    xor     r12d, r12d
.oi_sha_next:
    cmp     r12d, ODBIO_COUNT
    jae     .oi_sha_empty
    mov     rax, [r15 + 24]         ; тип
    mov     [oi_sha_req], rax
    mov     rax, [r15 + 8]          ; тело
    mov     [oi_sha_req + 8], rax
    mov     rax, [r15 + 16]         ; длина
    mov     [oi_sha_req + 16], rax
    lea     rax, [oi_sha_out]
    mov     [oi_sha_req + 24], rax
    lea     rdi, [oi_sha_req]
    call    object_sha
    cmp     eax, 1
    jne     .o_oi_sha_fail
    lea     rdi, [oi_sha_out]
    lea     rsi, [r15 + 72]         ; 20 байт SHA из git
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_oi_sha_fail
    OCHECK oi_sha
    add     r15, 96
    inc     r12d
    jmp     .oi_sha_next

.oi_sha_empty:
    ; пустой blob: известная SHA git
    mov     qword [oi_sha_req], 3
    mov     qword [oi_sha_req + 8], 0
    mov     qword [oi_sha_req + 16], 0
    lea     rax, [oi_sha_out]
    mov     [oi_sha_req + 24], rax
    lea     rdi, [oi_sha_req]
    call    object_sha
    cmp     eax, 1
    jne     .o_oi_shaempty_fail
    lea     rdi, [oi_sha_out]
    lea     rsi, [odbio_empty_sha]
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_oi_shaempty_fail
    OCHECK oi_shaempty

    ; типы вне 1..4 -> 0
    lea     r15, [odbio_neg_types]
    xor     r12d, r12d
.oi_sha_neg_next:
    cmp     r12d, ODBIO_NEG_TYPE_COUNT
    jae     .idxhash_start
    movzx   eax, byte [r15 + r12]
    mov     [oi_sha_req], rax
    lea     rdi, [oi_sha_req]
    call    object_sha
    test    rax, rax
    jnz     .o_oi_shaneg_fail
    OCHECK oi_shaneg
    inc     r12d
    jmp     .oi_sha_neg_next

; --- IDXHASH: хеш-таблица строк objects.idx и обёртки ядра для C ---
; Таблица — 8 байт на гнездо: смещение начала строки в байтах от начала
; индекса (0 — первая строка) или -1; гнездо — первые 8 байт SHA big-endian,
; младшие n бит; коллизии — линейное пробирование, сверка ключа — все 40
; байт. Проверяется: сборка по настоящему индексу хранилища и по синтетике с
; двумя кластерами коллизий (кластер A — 16 разных строк с общим первые 16 hex,
; кластер B — 12 строк с разными первыми 16 hex при общих младших 9 битах;
; повторы A не вставляются, строки вне кластеров — по разным свободным гнёздам,
; битая строка посередине), содержимое таблицы против модели, поиск каждого
; объекта против odb_idx_find, чужие ключи, малая таблица (-2) и таблица от
; другого индекса (-1: смещение за концом данных, смещение в середину строки,
; неразбираемая строка), odb_get_hashed против odb_get на всех объектах и
; кодах, обёртки со структурным выходом против регистровых функций. Таблица
; синтетики, синтетический индекс, его испорченный вариант и индекс со
; сдвигом на байт прижаты к guard-страницам или лежат в .rodata. Отказ в
; петлях ведёт на следующую запись (одна F), поэтому бесконечных F нет.
;
; Разрежение: все 335 поисков сверяются с моделью и через odb_idx_hash_find /
; odb_idx_hash_find_s (O(1) по смещению из гнезда). С ЛИНЕЙНЫМ odb_idx_find
; (проход по строкам индекса — на синтетике до 300 строк) сверяется только
; выборка из 71 записи (флаги idxhash_linear_flags, условия — в
; tools/vectors.py): все строки хранилища, все отрицательные случаи, первые
; 20 строк синтетики (16 A + 4 B), кластер A со всеми 16 повторами, строка без
; '\n' в конце. Обёртка odb_idx_find_s по-прежнему сверяется с регистровым
; odb_idx_find на одной и той же выборке — всех 29 векторах odb_find_table
; (ниже, .ih_idxs_loop).
.idxhash_start:
    ; guard-области раздела: таблица синтетики, синтетический индекс, он же
    ; с битой строкой и индекс хранилища с испорченной первой строкой
    mov     edi, 8 << IDXHASH_SYNTH_BITS
    call    guard_map
    mov     [ih_grd_table], rax
    mov     edi, IDXHASH_SYNTH_LEN
    call    guard_map
    mov     [ih_synth_grd], rax
    mov     edi, IDXHASH_SYNTH_BAD_LEN
    call    guard_map
    mov     [ih_bad_grd], rax
    mov     edi, IDXHASH_BROKEN_LEN
    call    guard_map
    mov     [ih_broken_grd], rax
    lea     rdi, [idxhash_synth_idx]
    mov     esi, IDXHASH_SYNTH_LEN
    mov     rdx, [ih_synth_grd]
    call    pi_copy_in
    lea     rdi, [idxhash_synth_bad]
    mov     esi, IDXHASH_SYNTH_BAD_LEN
    mov     rdx, [ih_bad_grd]
    call    pi_copy_in
    lea     rdi, [idxhash_store_broken]
    mov     esi, IDXHASH_BROKEN_LEN
    mov     rdx, [ih_broken_grd]
    call    pi_copy_in
    ; таблица синтетики — тем же адресом у guard-страницы (до сборки она
    ; ещё и черновая для битого и малого индексов)
    mov     rax, [ih_grd_table]
    sub     rax, 8 << IDXHASH_SYNTH_BITS
    mov     [ih_synth_table], rax
    mov     byte [rbx + r13], '.'   ; guard-области раздела готовы
    inc     r13d

    ; битая строка посередине синтетики: сборка -> -1
    mov     rax, [ih_bad_grd]
    sub     rax, IDXHASH_SYNTH_BAD_LEN
    mov     [ih_req_build], rax
    mov     qword [ih_req_build + 8], IDXHASH_SYNTH_BAD_LEN
    mov     rax, [ih_synth_table]
    mov     [ih_req_build + 16], rax
    mov     qword [ih_req_build + 24], IDXHASH_SYNTH_BITS
    lea     rdi, [ih_req_build]
    call    odb_idx_hash_build
    cmp     rax, -1
    jne     .o_ih_build_bad_fail
    OCHECK ih_build_bad

    ; заведомо малая таблица (2^n меньше числа строк): сборка -> -2
    mov     rax, [ih_synth_grd]
    sub     rax, IDXHASH_SYNTH_LEN
    mov     [ih_req_build], rax
    mov     qword [ih_req_build + 8], IDXHASH_SYNTH_LEN
    mov     rax, [ih_synth_table]
    mov     [ih_req_build + 16], rax
    mov     qword [ih_req_build + 24], IDXHASH_SMALL_BITS
    lea     rdi, [ih_req_build]
    call    odb_idx_hash_build
    cmp     rax, -2
    jne     .o_ih_build_small_fail
    OCHECK ih_build_small

    ; сборка по индексу хранилища: число вставленных строк
    mov     rax, [oi_idx_guard]
    sub     rax, [oi_idx_len]
    mov     [ih_req_build], rax
    mov     rax, [oi_idx_len]
    mov     [ih_req_build + 8], rax
    lea     rax, [ih_store_table]
    mov     [ih_req_build + 16], rax
    mov     qword [ih_req_build + 24], IDXHASH_STORE_BITS
    lea     rdi, [ih_req_build]
    call    odb_idx_hash_build
    cmp     rax, IDXHASH_STORE_INSERTED
    jne     .o_ih_store_build_fail
    OCHECK ih_store_build

    ; гнездо за гнездом — как в модели
    lea     rdi, [ih_store_table]
    lea     rsi, [idxhash_store_table_model]
    mov     ecx, 1 << IDXHASH_STORE_BITS
.ih_store_slot:
    mov     rax, [rdi]
    cmp     rax, [rsi]
    jne     .o_ih_store_table_fail
    add     rdi, 8
    add     rsi, 8
    dec     ecx
    jnz     .ih_store_slot
    OCHECK ih_store_table

    ; сборка по синтетике: кластеры A и B, повторы A не вставлены
    mov     rax, [ih_synth_grd]
    sub     rax, IDXHASH_SYNTH_LEN
    mov     [ih_req_build], rax
    mov     qword [ih_req_build + 8], IDXHASH_SYNTH_LEN
    mov     rax, [ih_synth_table]
    mov     [ih_req_build + 16], rax
    mov     qword [ih_req_build + 24], IDXHASH_SYNTH_BITS
    lea     rdi, [ih_req_build]
    call    odb_idx_hash_build
    cmp     rax, IDXHASH_SYNTH_INSERTED
    jne     .o_ih_synth_build_fail
    OCHECK ih_synth_build

    mov     rdi, [ih_synth_table]
    lea     rsi, [idxhash_synth_table_model]
    mov     ecx, 1 << IDXHASH_SYNTH_BITS
.ih_synth_slot:
    mov     rax, [rdi]
    cmp     rax, [rsi]
    jne     .o_ih_synth_table_fail
    add     rdi, 8
    add     rsi, 8
    dec     ecx
    jnz     .ih_synth_slot
    OCHECK ih_synth_table

    ; поиск по таблице: каждый объект хранилища и синтетики, отсутствующие,
    ; таблица от другого индекса. Поля находки сверяются с моделью; с
    ; линейным odb_idx_find — только записи выборки (флаг 1..3), обёртка со
    ; структурным выходом — с ответом odb_idx_hash_find.
    xor     r12d, r12d
    lea     r15, [idxhash_find_table]
.ih_find_loop:
    cmp     r12d, IDXHASH_FIND_COUNT
    jae     .ih_get_start
    mov     rax, [r15]             ; данные
    mov     [ih_req_find], rax
    mov     eax, [r15 + 8]
    mov     [ih_req_find + 8], rax
    mov     eax, [r15 + 12]        ; число бит
    mov     [ih_req_find + 24], rax
    mov     eax, [r15 + 16]        ; таблица: 0 — хранилища, 1 — синтетики
    test    eax, eax
    jz      .ih_find_store_tbl
    mov     rax, [ih_synth_table]
    jmp     .ih_find_tbl_set
.ih_find_store_tbl:
    lea     rax, [ih_store_table]
.ih_find_tbl_set:
    mov     [ih_req_find + 16], rax
    mov     rax, [r15 + 24]        ; 40 hex
    mov     [ih_req_find + 32], rax
    lea     rdi, [ih_req_find]
    call    odb_idx_hash_find
    mov     r11d, [r15 + 20]       ; ожидание: 1, 0 или -1
    cmp     r11d, 1
    je      .ih_find_want
    cmp     r11d, -1
    je      .ih_find_want_bad
    test    rax, rax               ; ждали «объекта нет»
    jnz     .o_ih_find_fail
    jmp     .ih_find_pass
.ih_find_want_bad:
    cmp     rax, -1
    jne     .o_ih_find_fail
    jmp     .ih_find_pass
.ih_find_want:
    cmp     rax, 1
    jne     .o_ih_find_fail
    cmp     rdx, [r15 + 32]        ; тип
    jne     .o_ih_find_fail
    cmp     rcx, [r15 + 40]        ; смещение
    jne     .o_ih_find_fail
    cmp     r8, [r15 + 48]         ; размер
    jne     .o_ih_find_fail
.ih_find_pass:
    ; линейная сверка — только для записей выборки: флаг в idxhash_linear_flags
    ; (0 — вне выборки, 1 — odb_idx_find обязан найти, 2 — ответить 0,
    ; 3 — ответить -1; выборку задаёт tools/vectors.py, см. комментарий там).
    ; Все 335 записей при этом уже сверены с моделью и через хеш-таблицу.
    movzx   eax, byte [idxhash_linear_flags + r12]
    test    eax, eax
    jz      .ih_linear_done
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 24]
    call    odb_idx_find
    movzx   r11d, byte [idxhash_linear_flags + r12]
    cmp     r11d, 1
    je      .ih_linear_found
    cmp     r11d, 2
    je      .ih_linear_none
    cmp     rax, -1                ; флаг 3: ждали неверную строку
    jne     .o_ih_find_fail
    jmp     .ih_linear_done
.ih_linear_none:
    test    rax, rax               ; флаг 2: объекта нет
    jnz     .o_ih_find_fail
    jmp     .ih_linear_done
.ih_linear_found:
    cmp     rax, 1
    jne     .o_ih_find_fail
    cmp     dword [r15 + 20], 1    ; модель тоже нашла — сверить и поля
    jne     .ih_linear_done
    cmp     rdx, [r15 + 32]        ; тип
    jne     .o_ih_find_fail
    cmp     rcx, [r15 + 40]        ; смещение
    jne     .o_ih_find_fail
    cmp     r8, [r15 + 48]         ; размер
    jne     .o_ih_find_fail
.ih_linear_done:
    ; обёртка со структурным выходом: запрос — поля 0..32 плюс адрес выхода
    mov     rax, [ih_req_find]
    mov     [ih_req_hash_s], rax
    mov     rax, [ih_req_find + 8]
    mov     [ih_req_hash_s + 8], rax
    mov     rax, [ih_req_find + 16]
    mov     [ih_req_hash_s + 16], rax
    mov     rax, [ih_req_find + 24]
    mov     [ih_req_hash_s + 24], rax
    mov     rax, [ih_req_find + 32]
    mov     [ih_req_hash_s + 32], rax
    lea     rax, [ih_out]
    mov     [ih_req_hash_s + 40], rax
    lea     rdi, [ih_req_hash_s]
    call    odb_idx_hash_find_s
    mov     r11d, [r15 + 20]
    cmp     r11d, 1
    je      .ih_hashs_want
    cmp     r11d, -1
    je      .ih_hashs_bad
    test    rax, rax               ; ожидание 0
    jnz     .o_ih_find_fail
    cmp     qword [ih_out], 0
    jne     .o_ih_find_fail
    jmp     .ih_find_pass_ok
.ih_hashs_bad:
    cmp     rax, -1
    jne     .o_ih_find_fail
    cmp     qword [ih_out], -1
    jne     .o_ih_find_fail
    jmp     .ih_find_pass_ok
.ih_hashs_want:
    cmp     rax, 1
    jne     .o_ih_find_fail
    cmp     qword [ih_out], 1
    jne     .o_ih_find_fail
    mov     rax, [ih_out + 8]
    cmp     rax, [r15 + 32]
    jne     .o_ih_find_fail
    mov     rax, [ih_out + 16]
    cmp     rax, [r15 + 40]
    jne     .o_ih_find_fail
    mov     rax, [ih_out + 24]
    cmp     rax, [r15 + 48]
    jne     .o_ih_find_fail
.ih_find_pass_ok:
    OCHECK ih_find
    add     r15, 56
    inc     r12d
    jmp     .ih_find_loop

.ih_get_start:
    ; odb_get_hashed: тело каждого объекта хранилища — как в objects.bin,
    ; callback позван ровно раз, ответ равен odb_get на тех же данных
    lea     r15, [odbio_rec_table]
    xor     r12d, r12d
.ih_get_loop:
    cmp     r12d, ODBIO_COUNT
    jae     .ih_get_empty
    call    .ih_get_fill
    lea     rdi, [ih_req_get]
    call    odb_get_hashed
    cmp     rax, [r15 + 40]
    jne     .o_ih_get_fail
    cmp     qword [oi_read_ctx + 16], 1
    jne     .o_ih_get_fail
    mov     rdi, [ih_req_get + 40]
    mov     rsi, [r15 + 8]
    mov     edx, [r15 + 40]
    call    pi_cmp
    test    eax, eax
    jz      .o_ih_get_fail
    call    .ih_get_linear
    cmp     rax, [r15 + 40]
    jne     .o_ih_get_fail
    mov     rdi, [oi_get_req + 40]
    mov     rsi, [r15 + 8]
    mov     edx, [r15 + 40]
    call    pi_cmp
    test    eax, eax
    jz      .o_ih_get_fail
    OCHECK ih_get
    add     r15, 96
    inc     r12d
    jmp     .ih_get_loop

.ih_get_empty:
    ; пустой объект: 0 байт тела (а не -4), callback позван один раз
    lea     r15, [odbio_rec_table + ODBIO_EMPTY_REC * 96]
    call    .ih_get_fill
    lea     rdi, [ih_req_get]
    call    odb_get_hashed
    test    rax, rax
    jnz     .o_ih_getempty_fail
    cmp     qword [oi_read_ctx + 16], 1
    jne     .o_ih_getempty_fail
    OCHECK ih_getempty

    ; отсутствующий SHA: -4, callback не зовётся
    lea     r15, [odbio_absent_table]
    xor     r12d, r12d
.ih_get_absent:
    cmp     r12d, ODBIO_ABSENT_COUNT
    jae     .ih_get_codes
    mov     rdi, [oi_absent_guard]
    sub     rdi, 40
    mov     rsi, [r15]
    mov     ecx, 40
    rep     movsb
    call    oi_use_file_idx
    mov     rax, [oi_cur_idx]
    mov     [ih_req_get], rax
    mov     rax, [oi_cur_idx_len]
    mov     [ih_req_get + 8], rax
    mov     rax, [oi_absent_guard]
    sub     rax, 40
    mov     [ih_req_get + 16], rax
    lea     rax, [oi_cb_read]
    mov     [ih_req_get + 24], rax
    lea     rax, [oi_read_ctx]
    mov     [ih_req_get + 32], rax
    mov     rax, [oi_get_guard]
    mov     [ih_req_get + 40], rax
    mov     qword [ih_req_get + 48], 64
    lea     rax, [ih_store_table]
    mov     [ih_req_get + 56], rax
    mov     qword [ih_req_get + 64], IDXHASH_STORE_BITS
    mov     qword [oi_read_ctx + 16], 0
    lea     rdi, [ih_req_get]
    call    odb_get_hashed
    cmp     rax, -4
    jne     .o_ih_getabsent_fail
    cmp     qword [oi_read_ctx + 16], 0
    jne     .o_ih_getabsent_fail
    OCHECK ih_getabsent
    add     r15, 8
    inc     r12d
    jmp     .ih_get_absent

.ih_get_codes:
    ; отказы и коды odb_get_hashed — как у odb_get
    lea     r15, [odbio_rec_table + ODBIO_FIRST_FULL * 96]
    ; отказ callback'а -> -2
    mov     rax, [oi_get_guard]
    sub     rax, [r15 + 40]
    mov     [ih_req_get + 40], rax
    mov     rax, [r15 + 40]
    mov     [ih_req_get + 48], rax
    mov     rax, [r15]
    mov     [ih_req_get + 16], rax
    lea     rax, [oi_cb_read_refuse]
    mov     [ih_req_get + 24], rax
    mov     qword [oi_read_ctx + 16], 0
    lea     rdi, [ih_req_get]
    call    odb_get_hashed
    cmp     rax, -2
    jne     .o_ih_getrefuse_fail
    OCHECK ih_getrefuse
    ; короткое чтение -> -2
    lea     rax, [oi_cb_read_short]
    mov     [ih_req_get + 24], rax
    mov     qword [oi_read_ctx + 16], 0
    lea     rdi, [ih_req_get]
    call    odb_get_hashed
    cmp     rax, -2
    jne     .o_ih_getshort_fail
    OCHECK ih_getshort
    ; вместимость на байт меньше размера -> -3, callback НЕ зван
    lea     rax, [oi_cb_read_refuse]
    mov     [ih_req_get + 24], rax
    mov     rax, [r15 + 40]
    dec     rax
    mov     [ih_req_get + 48], rax
    mov     qword [oi_read_ctx + 16], 0
    lea     rdi, [ih_req_get]
    call    odb_get_hashed
    cmp     rax, -3
    jne     .o_ih_getsmall_fail
    cmp     qword [oi_read_ctx + 16], 0
    jne     .o_ih_getsmall_fail
    OCHECK ih_getsmall
    ; неверная строка индекса -> -1
    lea     rax, [oi_cb_read]
    mov     [ih_req_get + 24], rax
    mov     rax, [r15 + 40]
    mov     [ih_req_get + 48], rax
    mov     rax, [oi_bad_guard]
    sub     rax, ODBIO_BAD_IDX_LEN
    mov     [ih_req_get], rax
    mov     qword [ih_req_get + 8], ODBIO_BAD_IDX_LEN
    lea     rdi, [ih_req_get]
    call    odb_get_hashed
    cmp     rax, -1
    jne     .o_ih_getbadidx_fail
    OCHECK ih_getbadidx
    ; таблица от другого индекса -> -1: первая строка испорчена, а таблица
    ; построена по чистому индексу и указывает на неё
    mov     rax, [ih_broken_grd]
    sub     rax, IDXHASH_BROKEN_LEN
    mov     [ih_req_get], rax
    mov     qword [ih_req_get + 8], IDXHASH_BROKEN_LEN
    lea     rax, [idxhash_mismatch_hex]
    mov     [ih_req_get + 16], rax
    mov     qword [oi_read_ctx + 16], 0
    lea     rdi, [ih_req_get]
    call    odb_get_hashed
    cmp     rax, -1
    jne     .o_ih_getforeign_fail
    cmp     qword [oi_read_ctx + 16], 0
    jne     .o_ih_getforeign_fail
    OCHECK ih_getforeign

    ; --- odb_idx_find_s: равен odb_idx_find на всех векторах поиска ---
    lea     r15, [odb_find_table]
    xor     r12d, r12d
.ih_idxs_loop:
    cmp     r12d, ODB_FIND_COUNT
    jae     .ih_tree_start
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 16]
    call    odb_idx_find
    mov     [ih_out], rax          ; найдено (1/0/-1)
    mov     [ih_out + 8], rdx      ; тип
    mov     [ih_out + 16], rcx     ; смещение
    mov     [ih_out + 24], r8      ; размер
    mov     rax, [r15]
    mov     [ih_req_idx_s], rax
    mov     eax, [r15 + 8]
    mov     [ih_req_idx_s + 8], rax
    mov     rax, [r15 + 16]
    mov     [ih_req_idx_s + 16], rax
    lea     rax, [ih_req_hash_s]
    mov     [ih_req_idx_s + 24], rax
    lea     rdi, [ih_req_idx_s]
    call    odb_idx_find_s
    mov     r11, [ih_out]
    cmp     rax, r11
    jne     .o_ih_idxs_fail
    mov     r11, [ih_req_hash_s]
    cmp     r11, rax
    jne     .o_ih_idxs_fail
    mov     r11, [ih_out + 8]
    cmp     [ih_req_hash_s + 8], r11
    jne     .o_ih_idxs_fail
    mov     r11, [ih_out + 16]
    cmp     [ih_req_hash_s + 16], r11
    jne     .o_ih_idxs_fail
    mov     r11, [ih_out + 24]
    cmp     [ih_req_hash_s + 24], r11
    jne     .o_ih_idxs_fail
    OCHECK ih_idxs
    add     r15, 56
    inc     r12d
    jmp     .ih_idxs_loop

    ; --- tree_next_entry_s: равен tree_next_entry на всех деревьях ---
.ih_tree_start:
    lea     r15, [odb_tree_table]
    xor     r12d, r12d
.ih_tree_loop:
    cmp     r12d, TREE_COUNT
    jae     .ih_tree_bad_start
    mov     qword [ih_cursor], 0
    mov     qword [ih_entries], 0
.ih_tree_entry:
    ; регистровая функция: имя, длина, режим, SHA, курсор
    mov     rax, [ih_cursor]
    mov     [ih_req_cursor], rax   ; тот же вход для обёртки
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, rax
    call    tree_next_entry
    mov     [ih_out], rax
    mov     [ih_out + 8], rcx
    mov     [ih_out + 16], r8
    mov     [ih_out + 24], r9
    mov     [ih_cursor], rdx       ; курсор следующего вызова
    mov     rax, [r15]
    mov     [ih_req_tree], rax
    mov     eax, [r15 + 8]
    mov     [ih_req_tree + 8], rax
    lea     rax, [ih_req_cursor]
    mov     [ih_req_tree + 16], rax
    lea     rax, [ih_req_hash_s]
    mov     [ih_req_tree + 24], rax
    lea     rdi, [ih_req_tree]
    call    tree_next_entry_s
    mov     r11, [ih_out]
    cmp     r11, -1
    je      .ih_tree_entry_bad
    test    r11, r11
    jz      .ih_tree_end
    cmp     rax, 1
    jne     .o_ih_tree_fail
    mov     r11, [ih_req_hash_s]
    cmp     r11, [ih_out]
    jne     .o_ih_tree_fail
    mov     r11, [ih_req_hash_s + 8]
    cmp     r11, [ih_out + 8]
    jne     .o_ih_tree_fail
    mov     r11, [ih_req_hash_s + 16]
    cmp     r11, [ih_out + 16]
    jne     .o_ih_tree_fail
    mov     r11, [ih_req_hash_s + 24]
    cmp     r11, [ih_out + 24]
    jne     .o_ih_tree_fail
    mov     r11, [ih_req_cursor]
    cmp     r11, [ih_cursor]
    jne     .o_ih_tree_fail
    inc     qword [ih_entries]
    jmp     .ih_tree_entry
.ih_tree_entry_bad:
    ; тело не дерево: обёртка отвечает тем же -1
    mov     r11, [ih_req_hash_s]
    cmp     r11, -1
    jne     .o_ih_tree_fail
    cmp     rax, -1
    jne     .o_ih_tree_fail
    jmp     .ih_tree_pass
.ih_tree_end:
    cmp     rax, 0
    jne     .o_ih_tree_fail
    mov     r11d, [r15 + 12]       ; записей у дерева по ls-tree
    cmp     [ih_entries], r11
    jne     .o_ih_tree_fail
.ih_tree_pass:
    OCHECK ih_tree
    add     r15, 40
    inc     r12d
    jmp     .ih_tree_loop

.ih_tree_bad_start:
    ; битые тела деревьев: обёртка отвечает -1
    lea     r15, [odb_bad_tree_table]
    xor     r12d, r12d
.ih_tree_bad_loop:
    cmp     r12d, TREE_BAD_COUNT
    jae     .hist_start
    mov     rax, [r15]
    mov     [ih_req_tree], rax
    mov     eax, [r15 + 8]
    mov     [ih_req_tree + 8], rax
    mov     qword [ih_req_cursor], 0
    lea     rax, [ih_req_cursor]
    mov     [ih_req_tree + 16], rax
    lea     rax, [ih_req_hash_s]
    mov     [ih_req_tree + 24], rax
    lea     rdi, [ih_req_tree]
    call    tree_next_entry_s
    cmp     rax, -1
    jne     .o_ih_treebad_fail
    cmp     qword [ih_req_hash_s], -1
    jne     .o_ih_treebad_fail
    OCHECK ih_treebad
    add     r15, 16
    inc     r12d
    jmp     .ih_tree_bad_loop

; .ih_get_fill: запрос odb_get_hashed по записи odbio_rec_table в R15.
; Индекс — прочитанный objects.idx, тело — в буфер у guard-страницы,
; callback — oi_cb_read со счётчиком вызовов с нуля.
.ih_get_fill:
    push    rbx
    call    oi_use_file_idx
    call    oi_bin_ctx
    mov     rax, [oi_cur_idx]
    mov     [ih_req_get], rax
    mov     rax, [oi_cur_idx_len]
    mov     [ih_req_get + 8], rax
    mov     rax, [r15]
    mov     [ih_req_get + 16], rax
    lea     rax, [oi_cb_read]
    mov     [ih_req_get + 24], rax
    lea     rax, [oi_read_ctx]
    mov     [ih_req_get + 32], rax
    mov     rax, [oi_get_guard]
    sub     rax, [r15 + 40]
    mov     [ih_req_get + 40], rax
    mov     rax, [r15 + 40]
    mov     [ih_req_get + 48], rax
    lea     rax, [ih_store_table]
    mov     [ih_req_get + 56], rax
    mov     qword [ih_req_get + 64], IDXHASH_STORE_BITS
    pop     rbx
    ret

; .ih_get_linear: тот же объект через odb_get (линейный поиск) в oi_get_req.
.ih_get_linear:
    mov     rax, [oi_cur_idx]
    mov     [oi_get_req], rax
    mov     rax, [oi_cur_idx_len]
    mov     [oi_get_req + 8], rax
    mov     rax, [r15]
    mov     [oi_get_req + 16], rax
    lea     rax, [oi_cb_read]
    mov     [oi_get_req + 24], rax
    lea     rax, [oi_read_ctx]
    mov     [oi_get_req + 32], rax
    mov     rax, [oi_get_guard]
    sub     rax, [r15 + 40]
    mov     [oi_get_req + 40], rax
    mov     rax, [r15 + 40]
    mov     [oi_get_req + 48], rax
    lea     rdi, [oi_get_req]
    jmp     odb_get


; --- HISTORY: родители, время коммитера, обход в порядке git rev-list ---
; Репозитории А, Б и В строит настоящий git (tools/vectors.py), хранилище
; каждого собирает make_store.py и кладёт рядом с .rodata: тел коммитов
; харнесс подаёт odb_get через свой callback из памяти, файлов ему читать не
; нужно. Обход — цикл: стартовый SHA в очередь, затем pop, тело через
; odb_get, каждый ещё не виданный родитель помечается в hist_seen и встаёт в
; очередь с временем коммитера (метка — при постановке, как флаг SEEN у
; git: иначе коммит, достижимый двумя путями, попал бы в очередь дважды).
; Порядок сверяется с `git rev-list` целиком (одна точка на
; старт), родители — с `rev-list --parents` (точка на коммит), время — с
; `git log --format=%ct` (точка на коммит). Предел шагов в обходе —
; гистограмма на случай сломанной реализации: тест обязан кончиться.
.hist_start:
    ; --- hist_seen: вставка, повтор, второй ключ ---
    lea     rdi, [hi_seen_table]
    mov     esi, HIST_SEEN_BITS
    call    hi_seen_setup
    mov     rsi, [hist_seen_table_shas]
    call    hi_seen_key
    cmp     rax, 0
    jne     .o_hi_seen_fail         ; первый ключ обязан вставиться
    OCHECK hi_seen

    mov     rsi, [hist_seen_table_shas]
    call    hi_seen_key
    cmp     rax, 1
    jne     .o_hi_seen2_fail        ; повтор обязан найтись
    OCHECK hi_seen2

    mov     rsi, [hist_seen_table_shas + 8]
    call    hi_seen_key
    cmp     rax, 0
    jne     .o_hi_seen3_fail
    mov     rsi, [hist_seen_table_shas + 8]
    call    hi_seen_key
    cmp     rax, 1
    jne     .o_hi_seen3_fail        ; второй ключ тоже находится
    OCHECK hi_seen3

    ; --- hist_seen: таблица на 4 гнезда заполняется, пятый ключ — -1 ---
    lea     rdi, [hi_seen_small]
    mov     esi, HIST_COLL_BITS
    call    hi_seen_setup
    xor     r12d, r12d
.his_full:
    cmp     r12d, 1 << HIST_COLL_BITS
    jae     .his_full_over
    mov     rsi, [hist_seen_full_table + r12 * 8]
    call    hi_seen_key
    test    rax, rax
    jnz     .o_hi_full_fail         ; четыре разных ключа влезают
    inc     r12d
    jmp     .his_full
.his_full_over:
    mov     rsi, [hist_seen_full_table + 4 * 8]
    call    hi_seen_key
    cmp     rax, -1
    jne     .o_hi_full_fail         ; пятому места нет
    mov     rsi, [hist_seen_full_table + 8]
    call    hi_seen_key
    cmp     rax, 1
    jne     .o_hi_full_fail         ; заполненная таблица всё ещё ищет
    OCHECK hi_full

    ; --- hist_seen: пара с общим гнездом занимает соседнее (пробирование) ---
    lea     rdi, [hi_seen_small]
    mov     esi, HIST_COLL_BITS
    call    hi_seen_setup
    mov     rsi, [hist_seen_coll_table]
    call    hi_seen_key
    cmp     rax, 0
    jne     .o_hi_coll_fail
    mov     rax, [hist_seen_coll_table]
    mov     rax, [rax]              ; первые 8 байт ключа как big-endian
    bswap   rax
    and     eax, (1 << HIST_COLL_BITS) - 1
    mov     r12, rax                ; гнездо первого ключа
    mov     rsi, [hist_seen_coll_table + 8]
    call    hi_seen_key
    cmp     rax, 0
    jne     .o_hi_coll_fail
    ; первый ключ остался в своём гнезде
    imul    rdx, r12, 24
    add     rdx, [hi_seen_req]      ; запись таблицы
    lea     rdi, [rdx]
    mov     rsi, [hist_seen_coll_table]
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_hi_coll_fail
    ; второй ключ лёг в соседнее гнездо
    mov     rax, r12
    inc     rax
    and     eax, (1 << HIST_COLL_BITS) - 1
    imul    rdx, rax, 24
    add     rdx, [hi_seen_req]
    mov     rdi, rdx
    mov     rsi, [hist_seen_coll_table + 8]
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_hi_coll_fail
    ; и оба ключа находятся по пробированию
    mov     rsi, [hist_seen_coll_table + 8]
    call    hi_seen_key
    cmp     rax, 1
    jne     .o_hi_coll_fail
    mov     rsi, [hist_seen_coll_table]
    call    hi_seen_key
    cmp     rax, 1
    jne     .o_hi_coll_fail
    OCHECK hi_coll

    ; --- hist_seen: нулевой запрос — -1 ---
    xor     edi, edi
    call    hist_seen
    cmp     rax, -1
    jne     .o_hi_seen_null_fail
    OCHECK hi_seen_null

    ; --- hist_pq: порядок по времени, равные — в порядке постановки ---
    lea     rdi, [hi_queue_small]
    mov     esi, 4
    call    hi_q_init
    mov     rdi, 9
    mov     rsi, [hist_seen_full_table]
    call    hi_pq_put
    cmp     rax, 1
    jne     .o_hi_pq_fail
    mov     rdi, 7
    mov     rsi, [hist_seen_full_table + 8]
    call    hi_pq_put
    cmp     rax, 1
    jne     .o_hi_pq_fail
    mov     rdi, 1
    mov     rsi, [hist_seen_full_table + 16]
    call    hi_pq_put
    cmp     rax, 1
    jne     .o_hi_pq_fail
    mov     rdi, 9
    mov     rsi, [hist_seen_full_table]
    call    hi_expect_pop
    test    eax, eax
    jz      .o_hi_pq_fail
    mov     rdi, 7
    mov     rsi, [hist_seen_full_table + 8]
    call    hi_expect_pop
    test    eax, eax
    jz      .o_hi_pq_fail
    mov     rdi, 1
    mov     rsi, [hist_seen_full_table + 16]
    call    hi_expect_pop
    test    eax, eax
    jz      .o_hi_pq_fail
    lea     rdi, [hi_pop_req]
    call    hist_pq_pop
    test    rax, rax
    jnz     .o_hi_pq_fail          ; очередь опустела
    OCHECK hi_pq

    ; --- hist_pq: равные времена выходят в порядке постановки ---
    lea     rdi, [hi_queue_small]
    mov     esi, 4
    call    hi_q_init
    mov     rdi, 5
    mov     rsi, [hist_seen_full_table]
    call    hi_pq_put
    mov     rdi, 5
    mov     rsi, [hist_seen_full_table + 8]
    call    hi_pq_put
    mov     rdi, 6
    mov     rsi, [hist_seen_full_table + 16]
    call    hi_pq_put
    cmp     rax, 1
    jne     .o_hi_tie_fail
    mov     rdi, 6
    mov     rsi, [hist_seen_full_table + 16]
    call    hi_expect_pop
    test    eax, eax
    jz      .o_hi_tie_fail
    mov     rdi, 5
    mov     rsi, [hist_seen_full_table]        ; первый из равных — первым
    call    hi_expect_pop
    test    eax, eax
    jz      .o_hi_tie_fail
    mov     rdi, 5
    mov     rsi, [hist_seen_full_table + 8]
    call    hi_expect_pop
    test    eax, eax
    jz      .o_hi_tie_fail
    OCHECK hi_tie

    ; --- hist_pq: переполнение — 0, очередь при этом цела ---
    lea     rdi, [hi_queue_small]
    mov     esi, 2
    call    hi_q_init
    mov     rdi, 3
    mov     rsi, [hist_seen_full_table]
    call    hi_pq_put
    mov     rdi, 4
    mov     rsi, [hist_seen_full_table + 8]
    call    hi_pq_put
    cmp     rax, 1
    jne     .o_hi_pqfull_fail
    mov     rdi, 5
    mov     rsi, [hist_seen_full_table + 16]
    call    hi_pq_put
    test    rax, rax
    jnz     .o_hi_pqfull_fail      ; третьему места нет
    cmp     qword [hi_queue_small + 8], 2
    jne     .o_hi_pqfull_fail      ; переполнение не сдвинуло записи
    mov     rdi, 4
    mov     rsi, [hist_seen_full_table + 8]
    call    hi_expect_pop
    test    eax, eax
    jz      .o_hi_pqfull_fail
    mov     rdi, 3
    mov     rsi, [hist_seen_full_table]
    call    hi_expect_pop
    test    eax, eax
    jz      .o_hi_pqfull_fail
    lea     rdi, [hi_pop_req]
    call    hist_pq_pop
    test    rax, rax
    jnz     .o_hi_pqfull_fail
    OCHECK hi_pqfull

    ; --- hist_pq: нулевые запросы — -1 при постановке, 0 при извлечении ---
    xor     edi, edi
    call    hist_pq_push
    cmp     rax, -1
    jne     .o_hi_pqnull_fail
    xor     edi, edi
    call    hist_pq_pop
    test    rax, rax
    jnz     .o_hi_pqnull_fail
    OCHECK hi_pqnull

    ; --- границы: тело коммита, запрос hist_seen и очередь ---
    ; Буферы кладутся вплотную к PROT_NONE: чтение и запись за переданными
    ; буферами падают, а не проходят молча.
    mov     edi, HIST_BODY_MAX + 64
    call    guard_map
    mov     rdi, rax
    sub     rdi, HIST_BOUND_LEN
    mov     [hi_grd_body], rdi
    lea     rsi, [hist_bound_body]
    mov     ecx, HIST_BOUND_LEN
    rep     movsb
    ; commit_next_parent: ровно один родитель, он же из вектора
    mov     rdi, [hi_grd_body]
    mov     esi, HIST_BOUND_LEN
    xor     edx, edx
    call    commit_next_parent
    test    rax, rax
    jz      .o_hi_guard_par_fail
    mov     [hi_cursor], rdx        ; второй вызов — с этого курсора
    mov     rdi, rax
    lea     rsi, [hist_bound_parent]
    mov     edx, 40
    call    pi_cmp
    test    eax, eax
    jz      .o_hi_guard_par_fail
    mov     rdi, [hi_grd_body]
    mov     esi, HIST_BOUND_LEN
    mov     rdx, [hi_cursor]
    call    commit_next_parent
    test    rax, rax
    jnz     .o_hi_guard_par_fail     ; второго родителя нет
    ; commit_committer_time: время из того же тела
    mov     rdi, [hi_grd_body]
    mov     esi, HIST_BOUND_LEN
    call    commit_committer_time
    cmp     rax, HIST_BOUND_TIME
    jne     .o_hi_guard_par_fail
    OCHECK hi_guard_par

    ; hist_seen: запрос на 36 байт кончается на guard-странице
    lea     rdi, [hi_seen_table]
    mov     esi, 1 << HIST_SEEN_BITS
    call    hi_seen_clear
    mov     edi, 64
    call    guard_map
    sub     rax, 36
    mov     [hi_grd_seen], rax
    lea     rdx, [hi_seen_table]
    mov     [rax], rdx
    mov     qword [rax + 8], HIST_SEEN_BITS
    mov     rsi, [hist_seen_table_shas]
    lea     rdi, [rax + 16]
    mov     ecx, 20
    rep     movsb
    mov     rdi, [hi_grd_seen]
    call    hist_seen
    test    rax, rax
    jnz     .o_hi_guard_seen_fail
    mov     rdi, [hi_grd_seen]
    call    hist_seen
    cmp     rax, 1
    jne     .o_hi_guard_seen_fail
    OCHECK hi_guard_seen

    ; hist_pq: очередь на две записи и буферы извлечения — у guard-страниц
    mov     edi, 128
    call    guard_map
    mov     rdi, rax
    sub     rdi, 16 + 28 * 2
    mov     esi, 2
    call    hi_q_init
    mov     rdi, 3
    mov     rsi, [hist_seen_full_table]
    call    hi_pq_put
    cmp     rax, 1
    jne     .o_hi_guard_pq_fail
    mov     rdi, 4
    mov     rsi, [hist_seen_full_table + 8]
    call    hi_pq_put
    cmp     rax, 1
    jne     .o_hi_guard_pq_fail
    mov     rdi, 5
    mov     rsi, [hist_seen_full_table + 16]
    call    hi_pq_put
    test    rax, rax
    jnz     .o_hi_guard_pq_fail     ; третья запись за вместимость не легла
    mov     edi, 64
    call    guard_map
    sub     rax, 28                 ; время (8) и SHA (20) вплотную к странице
    mov     [hi_pop_req + 8], rax
    add     rax, 8
    mov     [hi_pop_req + 16], rax
    mov     rdi, 4
    mov     rsi, [hist_seen_full_table + 8]
    call    hi_expect_pop
    test    eax, eax
    jz      .o_hi_guard_pq_fail
    mov     rdi, 3
    mov     rsi, [hist_seen_full_table]
    call    hi_expect_pop
    test    eax, eax
    jz      .o_hi_guard_pq_fail
    lea     rdi, [hi_pop_req]
    call    hist_pq_pop
    test    rax, rax
    jnz     .o_hi_guard_pq_fail
    OCHECK hi_guard_pq

    ; --- commit_committer_time: синтетические тела коммитов ---
    lea     r15, [hist_time_table]
    mov     qword [hi_case], 0
.hi_time_loop:
    mov     rax, [hi_case]
    cmp     rax, HIST_TIME_CASES
    jae     .hi_par_start
    imul    rax, rax, 24
    add     rax, r15
    mov     rdi, [rax]
    mov     rsi, [rax + 8]
    mov     rbp, [rax + 16]
    call    commit_committer_time
    cmp     rax, rbp
    jne     .o_hi_timecase_fail
    OCHECK hi_timecase
    inc     qword [hi_case]
    jmp     .hi_time_loop

    ; --- commit_next_parent: синтетические тела коммитов ---
.hi_par_start:
    lea     r15, [hist_par_table]
    mov     qword [hi_case], 0
.hi_par_loop:
    mov     rax, [hi_case]
    cmp     rax, HIST_PAR_CASES
    jae     .hi_repo_start
    imul    rbp, rax, 32
    add     rbp, r15                ; запись случая
    mov     qword [hi_cursor], 0
    xor     r12d, r12d
.hi_par_next:
    mov     rdi, [rbp]
    mov     rsi, [rbp + 8]
    mov     rdx, [hi_cursor]
    call    commit_next_parent
    mov     [hi_cursor], rdx
    test    rax, rax
    jz      .hi_par_end
    cmp     r12, [rbp + 16]
    jae     .o_hi_parcase_fail     ; родителей больше, чем у git
    mov     rdx, [rbp + 24]
    mov     rdx, [rdx + r12 * 8]   ; ожидаемый 40 hex
    mov     rdi, rax
    mov     rsi, rdx
    mov     edx, 40
    call    pi_cmp
    test    eax, eax
    jz      .o_hi_parcase_fail
    inc     r12d
    jmp     .hi_par_next
.hi_par_end:
    cmp     r12, [rbp + 16]
    jne     .o_hi_parcase_fail
    OCHECK hi_parcase
    inc     qword [hi_case]
    jmp     .hi_par_loop

    ; --- родители и время коммитера: каждый коммит каждого репозитория ---
.hi_repo_start:
    lea     r15, [hist_repo_table]
    mov     qword [hi_repo], 0
.hi_repo:
    cmp     qword [hi_repo], HIST_REPOS
    jae     .hist_walk
    mov     rdi, r15
    call    hi_repo_set
    mov     qword [hi_commit], 0
.hi_commit:
    mov     rax, [hi_commit]
    cmp     rax, [r15 + 40]
    jae     .hi_next_repo
    imul    rax, rax, 32
    mov     rbp, [r15 + 32]
    add     rbp, rax                ; запись коммита
    mov     rdi, [rbp]
    lea     rsi, [hi_body]
    call    hi_get
    test    rax, rax
    js      .o_hi_par_fail
    mov     [hi_len], rax
    mov     qword [hi_cursor], 0
    xor     r12d, r12d
.hc_par_next:
    lea     rdi, [hi_body]
    mov     rsi, [hi_len]
    mov     rdx, [hi_cursor]
    call    commit_next_parent
    mov     [hi_cursor], rdx
    test    rax, rax
    jz      .hc_par_done
    cmp     r12, [rbp + 16]
    jae     .o_hi_par_fail
    mov     rdx, r12
    imul    rdx, rdx, 40
    add     rdx, [rbp + 24]
    mov     rdi, rax
    mov     rsi, rdx
    mov     edx, 40
    call    pi_cmp
    test    eax, eax
    jz      .o_hi_par_fail
    inc     r12d
    jmp     .hc_par_next
.hc_par_done:
    cmp     r12, [rbp + 16]
    jne     .o_hi_par_fail          ; родителей меньше, чем у git
    OCHECK hi_par
    lea     rdi, [hi_body]
    mov     rsi, [hi_len]
    call    commit_committer_time
    cmp     rax, [rbp + 8]
    jne     .o_hi_time_fail
    OCHECK hi_time
    inc     qword [hi_commit]
    jmp     .hi_commit
.hi_next_repo:
    add     r15, 64                 ; запись репозитория — 8 qword
    inc     qword [hi_repo]
    jmp     .hi_repo

    ; --- обход: порядок SHA дословно равен git rev-list для каждого старта ---
.hist_walk:
    lea     r15, [hist_repo_table]
    mov     qword [hi_repo], 0
.hw_repo:
    cmp     qword [hi_repo], HIST_REPOS
    jae     .capi_start
    mov     rdi, r15
    call    hi_repo_set
    mov     qword [hi_start], 0
.hw_start:
    mov     rax, [hi_start]
    cmp     rax, [r15 + 56]
    jae     .hw_next_repo
    imul    rax, rax, 32
    add     rax, [r15 + 48]         ; запись старта
    mov     [hi_cur_start], rax
    lea     rdi, [hi_seen_table]
    mov     esi, HIST_SEEN_BITS
    call    hi_seen_setup           ; у каждого старта своё множество видели
    lea     rdi, [hi_queue]
    mov     esi, HIST_QUEUE_MAX
    call    hi_q_init
    ; стартовый коммит: время из тела, метка «видели», очередь
    mov     rax, [hi_cur_start]
    mov     rdi, [rax + 24]
    lea     rsi, [hi_body]
    call    hi_get
    test    rax, rax
    js      .o_hi_walk_fail
    mov     [hi_len], rax
    mov     rax, [hi_cur_start]
    mov     rdi, [rax + 24]
    lea     rsi, [hi_parent_sha]
    call    sha_hex_to_bin
    lea     rsi, [hi_parent_sha]
    call    hi_seen_key
    test    rax, rax
    jnz     .o_hi_walk_fail         ; старт не должен быть виден раньше
    lea     rdi, [hi_body]
    mov     rsi, [hi_len]
    call    commit_committer_time
    cmp     rax, -1
    je      .o_hi_walk_fail
    mov     rdi, rax
    lea     rsi, [hi_parent_sha]
    call    hi_pq_put
    cmp     rax, 1
    jne     .o_hi_walk_fail
    mov     qword [hi_outn], 0
    mov     qword [hi_steps], 0
    mov     rax, [hi_cur_start]
    mov     rax, [rax + 16]         ; ожидаемое число коммитов
    shl     rax, 3
    add     rax, 64                 ; предел шагов: обход обязан кончиться
    mov     [hi_limit], rax
.hw_pop:
    inc     qword [hi_steps]
    mov     rax, [hi_steps]
    cmp     rax, [hi_limit]
    ja      .o_hi_walk_fail
    lea     rdi, [hi_pop_req]
    call    hist_pq_pop
    test    rax, rax
    jz      .hw_end
    mov     rax, [hi_outn]
    cmp     rax, HIST_SEQ_MAX
    jae     .o_hi_walk_fail
    imul    rdx, rax, 20
    lea     rdi, [hi_seq]
    add     rdi, rdx
    lea     rsi, [hi_sha_out]
    mov     ecx, 20
    rep     movsb
    mov     rax, [hi_outn]
    mov     rdx, [hi_time_out]
    mov     [hi_seq_time + rax * 8], rdx
    inc     qword [hi_outn]
    ; тело коммита из хранилища репозитория
    lea     rdi, [hi_sha_out]
    lea     rsi, [hi_hex]
    call    sha_bin_to_hex
    lea     rdi, [hi_hex]
    lea     rsi, [hi_body]
    call    hi_get
    test    rax, rax
    js      .o_hi_walk_fail
    mov     [hi_len], rax
    mov     qword [hi_cursor], 0
.hw_parent:
    lea     rdi, [hi_body]
    mov     rsi, [hi_len]
    mov     rdx, [hi_cursor]
    call    commit_next_parent
    mov     [hi_cursor], rdx
    test    rax, rax
    jz      .hw_pop
    mov     [hi_par_hex], rax       ; 40 hex родителя в теле текущего коммита
    mov     rdi, rax
    lea     rsi, [hi_parent_sha]
    call    sha_hex_to_bin
    test    eax, eax
    jz      .o_hi_walk_fail
    lea     rsi, [hi_parent_sha]
    call    hi_seen_key
    cmp     rax, -1
    je      .o_hi_walk_fail         ; таблица «видели» переполнилась
    test    rax, rax
    jnz     .hw_parent              ; родителя уже поставили в очередь
    ; время родителя — из его тела, затем постановка в очередь
    mov     rdi, [hi_par_hex]
    lea     rsi, [hi_body2]
    call    hi_get
    test    rax, rax
    js      .o_hi_walk_fail
    mov     rsi, rax
    lea     rdi, [hi_body2]
    call    commit_committer_time
    cmp     rax, -1
    je      .o_hi_walk_fail
    mov     rdi, rax
    lea     rsi, [hi_parent_sha]
    call    hi_pq_put
    cmp     rax, 1
    jne     .o_hi_walk_fail         ; очередь переполнилась
    jmp     .hw_parent
.hw_end:
    ; длина последовательности и каждый SHA/время по порядку
    mov     rax, [hi_cur_start]
    mov     rcx, [rax + 16]
    cmp     [hi_outn], rcx
    jne     .o_hi_walk_fail
    xor     r12d, r12d
.hw_cmp:
    cmp     r12, [hi_outn]
    jae     .hw_cmp_ok
    imul    rdx, r12, 20
    lea     rdi, [hi_seq]
    add     rdi, rdx
    lea     rsi, [hi_hex]
    call    sha_bin_to_hex
    mov     rax, [hi_cur_start]
    mov     rax, [rax]
    imul    rdx, r12, 40
    add     rax, rdx
    lea     rdi, [hi_hex]
    mov     rsi, rax
    mov     edx, 40
    call    pi_cmp
    test    eax, eax
    jz      .o_hi_walk_fail
    mov     rax, [hi_cur_start]
    mov     rax, [rax + 8]
    mov     rdx, [hi_seq_time + r12 * 8]
    cmp     rdx, [rax + r12 * 8]
    jne     .o_hi_walk_fail
    inc     r12d
    jmp     .hw_cmp
.hw_cmp_ok:
    OCHECK hi_walk
    inc     qword [hi_start]
    jmp     .hw_start
.hw_next_repo:
    add     r15, 64
    inc     qword [hi_repo]
    jmp     .hw_repo

; --- CAPI (срез 11): обёртки, время с поясом, цель тега, префиксы SHA ---
; Обёртки A.1-A.5 сверяются с регистровыми функциями на ВСЕХ уже
; существующих векторах: ref_parse_loose (29 свободных ссылок),
; refs_next_packed (15 записей трёх наборов), commit_next_parent (8 случаев),
; tag_field (3 настоящих тега по 3 слова и 14 синтетических случаев),
; ref_short_name (11 имён). Новые функции ядра: ident_time — тела настоящих
; коммитов и тегов git с поясами и отрицаниями (плюс сверка секунд со
; старой commit_committer_time на её же 12 случаях — старая функция не
; менялась); tag_target — настоящие теги на commit/tree/blob/tag и
; рукописные отрицания; odb_resolve_deref — хранилище тегов make_store.py;
; odb_shortest_unique и odb_find_prefix — индекс хранилища ODB IO (25
; объектов, ожидания git) и синтетика IDXHASH (300 строк, ожидания модели).
; Тела и 40 hex лежат вплотную к guard-страницам, 20 байт результата тоже:
; чтение и запись за переданными буферами падают, а не проходят молча.
; Отказ в петле ведёт на следующую запись (одна F), бесконечных F нет.
.capi_start:
    ; guard-области раздела
    lea     rdi, [capi_ident_guard_body]
    mov     esi, CAPI_IDENT_GUARD_LEN
    call    capi_guard_copy
    mov     [capi_grd_ident], rax
    lea     rdi, [capi_tag_guard_body]
    mov     esi, CAPI_TAG_GUARD_LEN
    call    capi_guard_copy
    mov     [capi_grd_tag], rax
    lea     rdi, [capi_abbrev_sha_0]
    mov     esi, 40
    call    capi_guard_copy
    mov     [capi_grd_hex], rax
    mov     edi, 64
    call    guard_map
    sub     rax, 20                 ; 20 байт результата вплотную к странице
    mov     [capi_grd_buf], rax
    mov     byte [rbx + r13], '.'   ; guard-области раздела готовы
    inc     r13d

    ; --- A.1 ref_parse_loose_s: равен ref_parse_loose на всех 29 векторах ---
    lea     r15, [ref_loose_table]
    xor     r12d, r12d
.capi_loose_loop:
    cmp     r12d, REF_LOOSE_COUNT
    jae     .capi_packed_start
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    lea     rdx, [ref_loose_bin]
    call    ref_parse_loose
    mov     [capi_out], rax         ; вид
    mov     [capi_out + 8], rcx     ; цель символической ссылки
    mov     [capi_out + 16], r8     ; её длина
    mov     rax, [r15]
    mov     [capi_req], rax
    mov     eax, [r15 + 8]
    mov     [capi_req + 8], rax
    lea     rax, [capi_buf20]
    mov     [capi_req + 16], rax
    lea     rax, [capi_out2]
    mov     [capi_req + 24], rax
    lea     rdi, [capi_req]
    call    ref_parse_loose_s
    mov     r11, [capi_out]
    cmp     rax, r11                ; вид: RAX = RAX регистровой функции
    jne     .o_capi_loose_fail
    cmp     [capi_out2], r11
    jne     .o_capi_loose_fail
    cmp     r11, 2
    jne     .capi_loose_kind_one
    mov     r11, [capi_out + 8]     ; цель символической ссылки
    cmp     [capi_out2 + 8], r11
    jne     .o_capi_loose_fail
    mov     r11, [capi_out + 16]
    cmp     [capi_out2 + 16], r11   ; её длина
    jne     .o_capi_loose_fail
    jmp     .capi_loose_pass
.capi_loose_kind_one:
    ; у вида 0 и 1 полей цели нет
    cmp     qword [capi_out2 + 8], 0
    jne     .o_capi_loose_fail
    cmp     qword [capi_out2 + 16], 0
    jne     .o_capi_loose_fail
    ; вид 1: обёртка заполнила буфер так же, как регистровая функция
    cmp     r11, 1
    jne     .capi_loose_pass
    lea     rdi, [capi_buf20]
    lea     rsi, [ref_loose_bin]
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_loose_fail
.capi_loose_pass:
    OCHECK capi_loose
    lea     r15, [r15 + 64]
    inc     r12d
    jmp     .capi_loose_loop

    ; --- A.2 refs_next_packed_s: равен refs_next_packed записи за записью ---
.capi_packed_start:
    lea     r15, [packed_case_table]
    xor     r12d, r12d
.capi_packed_case:
    cmp     r12d, PACKED_CASE_COUNT
    jae     .capi_parent_start
    mov     qword [capi_cursor], 0
    mov     qword [capi_cursor2], 0
.capi_packed_rec:
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [capi_cursor]
    call    refs_next_packed
    mov     [capi_cursor], rdx
    mov     [capi_out], rax
    mov     [capi_out + 8], r8
    mov     [capi_out + 16], r9
    mov     rax, [r15]
    mov     [capi_req], rax
    mov     eax, [r15 + 8]
    mov     [capi_req + 8], rax
    lea     rax, [capi_cursor2]
    mov     [capi_req + 16], rax
    lea     rax, [capi_out2]
    mov     [capi_req + 24], rax
    lea     rdi, [capi_req]
    call    refs_next_packed_s
    mov     r11, [capi_out]
    test    r11, r11
    jz      .capi_packed_end
    cmp     rax, 1
    jne     .o_capi_packed_fail
    mov     r11, [capi_out2]
    cmp     r11, [capi_out]         ; 40 hex
    jne     .o_capi_packed_fail
    mov     r11, [capi_out2 + 8]
    cmp     r11, [capi_out + 8]     ; имя
    jne     .o_capi_packed_fail
    mov     r11, [capi_out2 + 16]
    cmp     r11, [capi_out + 16]    ; длина имени
    jne     .o_capi_packed_fail
    mov     r11, [capi_cursor2]
    cmp     r11, [capi_cursor]      ; курсор следующего вызова
    jne     .o_capi_packed_fail
    OCHECK capi_packed
    jmp     .capi_packed_rec
.capi_packed_end:
    test    rax, rax                ; конец: обёртка тоже обязана ответить 0
    jnz     .o_capi_packed_fail
    cmp     qword [capi_out2], 0
    jne     .o_capi_packed_fail
    cmp     qword [capi_out2 + 8], 0
    jne     .o_capi_packed_fail
    cmp     qword [capi_out2 + 16], 0
    jne     .o_capi_packed_fail
    mov     r11, [capi_cursor2]
    cmp     r11, [capi_cursor]
    jne     .o_capi_packed_fail
    OCHECK capi_packed_end
    lea     r15, [r15 + 24]
    inc     r12d
    jmp     .capi_packed_case

    ; --- A.3 commit_next_parent_s: равен commit_next_parent на 8 случаях ---
.capi_parent_start:
    lea     r15, [hist_par_table]
    xor     r12d, r12d
.capi_parent_case:
    cmp     r12d, HIST_PAR_CASES
    jae     .capi_cparent_real
    mov     qword [capi_cursor], 0
    mov     qword [capi_cursor2], 0
.capi_parent_rec:
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [capi_cursor]
    call    commit_next_parent
    mov     [capi_cursor], rdx
    mov     [capi_out], rax
    mov     rax, [r15]
    mov     [capi_req], rax
    mov     eax, [r15 + 8]
    mov     [capi_req + 8], rax
    lea     rax, [capi_cursor2]
    mov     [capi_req + 16], rax
    lea     rax, [capi_out2]
    mov     [capi_req + 24], rax
    lea     rdi, [capi_req]
    call    commit_next_parent_s
    mov     r11, [capi_out]
    test    r11, r11
    jz      .capi_parent_end
    cmp     rax, 1
    jne     .o_capi_parent_fail
    mov     r11, [capi_out2]
    cmp     r11, [capi_out]
    jne     .o_capi_parent_fail
    mov     r11, [capi_cursor2]
    cmp     r11, [capi_cursor]
    jne     .o_capi_parent_fail
    OCHECK capi_parent
    jmp     .capi_parent_rec
.capi_parent_end:
    test    rax, rax
    jnz     .o_capi_parent_fail
    cmp     qword [capi_out2], 0
    jne     .o_capi_parent_fail
    mov     r11, [capi_cursor2]
    cmp     r11, [capi_cursor]
    jne     .o_capi_parent_fail
    OCHECK capi_parent_end
    lea     r15, [r15 + 32]
    inc     r12d
    jmp     .capi_parent_case

    ; --- A.3 и ident_time на телах настоящих коммитов истории ---
    ; По одному коммиту на репозиторий: полный проход по всем 74 коммитам
    ; уже сделан разделом HISTORY, а повторный — это ещё около тысячи
    ; вызовов odb_idx_parse_line (грабля № 17).
.capi_cparent_real:
    lea     r15, [hist_repo_table]
    mov     qword [capi_case], 0
.capi_cparent_real_loop:
    mov     rax, [capi_case]
    cmp     rax, HIST_REPOS
    jae     .capi_tagf_start
    mov     rdi, r15
    call    hi_repo_set
    mov     rbp, [r15 + 32]         ; таблица коммитов репозитория
    mov     rdi, [rbp]              ; 40 hex первого коммита
    lea     rsi, [hi_body]
    call    hi_get
    test    rax, rax
    js      .o_capi_cparent_real_fail
    mov     [hi_len], rax
    mov     qword [capi_cursor], 0
    mov     qword [capi_cursor2], 0
.capi_cparent_real_rec:
    lea     rdi, [hi_body]
    mov     rsi, [hi_len]
    mov     rdx, [capi_cursor]
    call    commit_next_parent
    mov     [capi_cursor], rdx
    mov     [capi_out], rax
    lea     rax, [hi_body]
    mov     [capi_req], rax
    mov     rax, [hi_len]
    mov     [capi_req + 8], rax
    lea     rax, [capi_cursor2]
    mov     [capi_req + 16], rax
    lea     rax, [capi_out2]
    mov     [capi_req + 24], rax
    lea     rdi, [capi_req]
    call    commit_next_parent_s
    mov     r11, [capi_out]
    test    r11, r11
    jz      .capi_cparent_real_end
    cmp     rax, 1
    jne     .o_capi_cparent_real_fail
    mov     r11, [capi_out2]
    cmp     r11, [capi_out]
    jne     .o_capi_cparent_real_fail
    mov     r11, [capi_cursor2]
    cmp     r11, [capi_cursor]
    jne     .o_capi_cparent_real_fail
    jmp     .capi_cparent_real_rec
.capi_cparent_real_end:
    test    rax, rax
    jnz     .o_capi_cparent_real_fail
    cmp     qword [capi_out2], 0
    jne     .o_capi_cparent_real_fail
    mov     r11, [capi_cursor2]
    cmp     r11, [capi_cursor]
    jne     .o_capi_cparent_real_fail
    ; ident_time на том же теле: секунды те же, что у commit_committer_time
    lea     rax, [hi_body]
    mov     [capi_req], rax
    mov     rax, [hi_len]
    mov     [capi_req + 8], rax
    lea     rax, [capi_ident_kw_committer]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 9
    lea     rax, [capi_ident_out]
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    ident_time
    cmp     rax, 1
    jne     .o_capi_cparent_real_fail
    lea     rdi, [hi_body]
    mov     rsi, [hi_len]
    call    commit_committer_time
    cmp     rax, [capi_ident_out]
    jne     .o_capi_cparent_real_fail
    OCHECK capi_cparent_real
    add     r15, 64                 ; запись репозитория — 8 qword
    inc     qword [capi_case]
    jmp     .capi_cparent_real_loop

    ; --- A.4 tag_field_s: настоящие теги (3 слова) и 14 случаев ---
.capi_tagf_start:
    lea     r15, [odb_tag_table]
    xor     r12d, r12d
.capi_tagf_tag:
    cmp     r12d, TAG_COUNT
    jae     .capi_tagf_case_start
    mov     qword [capi_case], 0
.capi_tagf_kw:
    mov     rcx, [capi_case]
    cmp     rcx, 3
    jae     .capi_tagf_next_tag
    lea     r10, [odb_keywords]
    imul    r11, rcx, 16
    add     r10, r11
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r10]
    mov     ecx, [r10 + 8]
    call    tag_field
    mov     [capi_out], rax
    mov     [capi_out + 8], r8
    mov     r10, [capi_case]
    imul    r10, r10, 16
    lea     r10, [odb_keywords + r10]
    mov     rax, [r15]
    mov     [capi_req], rax
    mov     eax, [r15 + 8]
    mov     [capi_req + 8], rax
    mov     rax, [r10]
    mov     [capi_req + 16], rax
    mov     eax, [r10 + 8]
    mov     [capi_req + 24], rax
    lea     rax, [capi_out2]
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    tag_field_s
    mov     r11, [capi_out]
    test    r11, r11
    jz      .capi_tagf_none
    cmp     rax, 1
    jne     .o_capi_tagf_fail
    jmp     .capi_tagf_cmp
.capi_tagf_none:
    test    rax, rax
    jnz     .o_capi_tagf_fail
.capi_tagf_cmp:
    mov     r11, [capi_out]
    cmp     [capi_out2], r11
    jne     .o_capi_tagf_fail
    mov     r11, [capi_out + 8]
    cmp     [capi_out2 + 8], r11
    jne     .o_capi_tagf_fail
    OCHECK capi_tagf
    inc     qword [capi_case]
    jmp     .capi_tagf_kw
.capi_tagf_next_tag:
    lea     r15, [r15 + 64]
    inc     r12d
    jmp     .capi_tagf_tag

.capi_tagf_case_start:
    lea     r15, [odb_tag_case_table]
    xor     r12d, r12d
.capi_tagf_case:
    cmp     r12d, TAG_CASE_COUNT
    jae     .capi_short_start
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    mov     rdx, [r15 + 16]
    mov     ecx, [r15 + 24]
    call    tag_field
    mov     [capi_out], rax
    mov     [capi_out + 8], r8
    mov     rax, [r15]
    mov     [capi_req], rax
    mov     eax, [r15 + 8]
    mov     [capi_req + 8], rax
    mov     rax, [r15 + 16]
    mov     [capi_req + 16], rax
    mov     eax, [r15 + 24]
    mov     [capi_req + 24], rax
    lea     rax, [capi_out2]
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    tag_field_s
    mov     r11, [capi_out]
    test    r11, r11
    jz      .capi_tagf_case_none
    cmp     rax, 1
    jne     .o_capi_tagf_case_fail
    jmp     .capi_tagf_case_cmp
.capi_tagf_case_none:
    test    rax, rax
    jnz     .o_capi_tagf_case_fail
.capi_tagf_case_cmp:
    mov     r11, [capi_out]
    cmp     [capi_out2], r11
    jne     .o_capi_tagf_case_fail
    mov     r11, [capi_out + 8]
    cmp     [capi_out2 + 8], r11
    jne     .o_capi_tagf_case_fail
    OCHECK capi_tagf_case
    lea     r15, [r15 + 56]
    inc     r12d
    jmp     .capi_tagf_case

    ; --- A.5 ref_short_name_s: равен ref_short_name на 11 именах ---
.capi_short_start:
    lea     r15, [ref_short_table]
    xor     r12d, r12d
.capi_short_loop:
    cmp     r12d, REF_SHORT_COUNT
    jae     .capi_ident_start
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    call    ref_short_name
    mov     [capi_out], rax
    mov     [capi_out + 8], rdx
    mov     rax, [r15]
    mov     [capi_req], rax
    mov     eax, [r15 + 8]
    mov     [capi_req + 8], rax
    lea     rax, [capi_out2]
    mov     [capi_req + 16], rax
    lea     rdi, [capi_req]
    call    ref_short_name_s
    mov     r11, [capi_out]
    test    r11, r11
    jz      .capi_short_none
    cmp     rax, 1
    jne     .o_capi_short_fail
    jmp     .capi_short_cmp
.capi_short_none:
    test    rax, rax
    jnz     .o_capi_short_fail
.capi_short_cmp:
    mov     r11, [capi_out]
    cmp     [capi_out2], r11
    jne     .o_capi_short_fail
    mov     r11, [capi_out + 8]
    cmp     [capi_out2 + 8], r11
    jne     .o_capi_short_fail
    OCHECK capi_short
    lea     r15, [r15 + 32]
    inc     r12d
    jmp     .capi_short_loop

    ; --- ident_time: тела коммитов и тегов git с поясами ---
.capi_ident_start:
    lea     r15, [capi_ident_table]
    xor     r12d, r12d
.capi_ident_loop:
    cmp     r12d, CAPI_IDENT_COUNT
    jae     .capi_ident_ct_start
    mov     rax, [r15]
    mov     [capi_req], rax
    mov     rax, [r15 + 8]
    mov     [capi_req + 8], rax
    mov     rax, [r15 + 16]
    mov     [capi_req + 16], rax
    mov     rax, [r15 + 24]
    mov     [capi_req + 24], rax
    lea     rax, [capi_ident_out]
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    ident_time
    cmp     rax, [r15 + 32]         ; найден и разобран или нет
    jne     .o_capi_ident_fail
    mov     r11, [capi_ident_out]
    cmp     r11, [r15 + 40]         ; секунды
    jne     .o_capi_ident_fail
    mov     r11, [capi_ident_out + 8]
    cmp     r11, [r15 + 48]         ; смещение в секундах со знаком
    jne     .o_capi_ident_fail
    mov     r11, [capi_ident_out + 16]
    cmp     r11, [r15 + 56]         ; флаг присутствия пояса
    jne     .o_capi_ident_fail
    OCHECK capi_ident
    lea     r15, [r15 + 64]
    inc     r12d
    jmp     .capi_ident_loop

    ; --- commit_committer_time не изменилась: секунды ident_time те же ---
.capi_ident_ct_start:
    lea     r15, [hist_time_table]
    xor     r12d, r12d
.capi_ident_ct:
    cmp     r12d, HIST_TIME_CASES
    jae     .capi_rfp_start
    mov     rax, [r15]
    mov     [capi_req], rax
    mov     rax, [r15 + 8]
    mov     [capi_req + 8], rax
    lea     rax, [capi_ident_kw_committer]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 9
    lea     rax, [capi_ident_out]
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    ident_time
    mov     [capi_case], rax        ; строку разобрали?
    mov     rdi, [r15]
    mov     rsi, [r15 + 8]
    call    commit_committer_time
    cmp     rax, [r15 + 16]         ; старый ответ — ожидание вектора
    jne     .o_capi_ident_ct_fail
    cmp     qword [capi_case], 0
    je      .capi_ident_ct_pass      ; ident_time не разобрал — сверять нечего
    cmp     rax, [capi_ident_out]   ; секунды совпали со старой функцией
    jne     .o_capi_ident_ct_fail
.capi_ident_ct_pass:
    OCHECK capi_ident_ct
    lea     r15, [r15 + 24]
    inc     r12d
    jmp     .capi_ident_ct




    ; --- refs_find_packed (срез 18): двоичный поиск в отсортированном packed-refs ---
.capi_rfp_start:
    lea     r15, [capi_rfp_table]
    xor     r12d, r12d
.capi_rfp_loop:
    cmp     r12d, CAPI_RFP_COUNT
    jae     .capi_rfp_neg_start
    lea     rax, [capi_rfp_text]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_RFP_TEXT_LEN
    mov     rax, [r15]
    mov     [capi_req + 16], rax
    mov     rax, [r15 + 8]
    mov     [capi_req + 24], rax
    lea     rax, [capi_rfp_out]
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    refs_find_packed
    cmp     rax, [r15 + 16]         ; ожидаемый код 1 / 0
    jne     .o_capi_rfp_fail
    test    rax, rax
    jz      .capi_rfp_pass
    mov     rdi, [r15 + 24]         ; ожидаемые 40 hex
    mov     rsi, [capi_rfp_out]
    mov     edx, 40
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_rfp_fail
    mov     rdi, [r15 + 32]         ; ожидаемое имя записи
    mov     rsi, [capi_rfp_out + 8]
    mov     rdx, [r15 + 40]
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_rfp_fail
    mov     r11, [capi_rfp_out + 16]
    cmp     r11, [r15 + 40]         ; длина имени записи
    jne     .o_capi_rfp_fail
.capi_rfp_pass:
    OCHECK capi_rfp
    lea     r15, [r15 + 48]
    inc     r12d
    jmp     .capi_rfp_loop

.capi_rfp_neg_start:
    ; пустой буфер -> -1
    lea     rax, [capi_rfp_text]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], 0
    lea     rax, [capi_rfp_name_0]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 4
    lea     rax, [capi_rfp_out]
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    refs_find_packed
    cmp     rax, -1
    jne     .o_capi_rfp_empty_fail
    OCHECK capi_rfp_empty
    ; пустое имя -> -1
    lea     rax, [capi_rfp_text]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_RFP_TEXT_LEN
    lea     rax, [capi_rfp_name_0]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 0
    lea     rax, [capi_rfp_out]
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    refs_find_packed
    cmp     rax, -1
    jne     .o_capi_rfp_noname_fail
    OCHECK capi_rfp_noname
    ; строка '^' сразу после шапки: отступ назад попадает на не-запись
    lea     rax, [capi_rfp_sharp_text]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_RFP_SHARP_LEN
    lea     rax, [capi_rfp_sharp_name]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], CAPI_RFP_SHARP_NAME_LEN
    lea     rax, [capi_rfp_out]
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    refs_find_packed
    cmp     rax, 1
    jne     .o_capi_rfp_sharp_fail
    lea     rdi, [capi_rfp_sharp_hex]
    mov     rsi, [capi_rfp_out]
    mov     edx, 40
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_rfp_sharp_fail
    OCHECK capi_rfp_sharp

    ; --- odb_prefix_candidates (срез 16): кандидаты неоднозначного префикса ---
.capi_cand_start:
    lea     r15, [capi_cand_table]
    xor     r12d, r12d
.capi_cand_loop:
    cmp     r12d, CAPI_CAND_COUNT
    jae     .capi_cand_neg_start
    lea     rax, [capi_cand_keys]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_CAND_KEY_COUNT
    mov     rax, [r15]
    mov     [capi_req + 16], rax
    mov     rax, [r15 + 8]
    mov     [capi_req + 24], rax
    lea     rax, [capi_cand_buf]
    mov     [capi_req + 32], rax
    mov     rax, [r15 + 16]
    mov     [capi_req + 40], rax
    lea     rdi, [capi_req]
    call    odb_prefix_candidates
    cmp     rax, [r15 + 24]         ; ожидаемое число объектов
    jne     .o_capi_cand_fail
    mov     rdx, [r15 + 40]         ; сколько кандидатов ждём в буфере
    imul    rdx, rdx, 20
    test    rdx, rdx
    jz      .capi_cand_pass
    mov     rdi, [r15 + 32]
    lea     rsi, [capi_cand_buf]
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_cand_fail
.capi_cand_pass:
    OCHECK capi_cand
    lea     r15, [r15 + 48]
    inc     r12d
    jmp     .capi_cand_loop

.capi_cand_neg_start:
    ; не hex в префиксе -> -1
    lea     rax, [capi_cand_keys]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_CAND_KEY_COUNT
    lea     rax, [capi_cand_pref_0]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 4
    lea     rax, [capi_cand_buf]
    mov     [capi_req + 32], rax
    mov     qword [capi_req + 40], CAPI_CAND_CAP
    ; подменяем префикс на «zzzz» через буфер ключей: пишем во временную строку
    lea     rdi, [capi_cand_buf]
    mov     dword [rdi], 0x7A7A7A7A     ; «zzzz»
    mov     [capi_req + 16], rdi
    lea     rdi, [capi_req]
    call    odb_prefix_candidates
    cmp     rax, -1
    jne     .o_capi_cand_bad_fail
    OCHECK capi_cand_bad
    ; пустой набор -> -1
    lea     rax, [capi_cand_keys]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], 0
    lea     rax, [capi_cand_pref_0]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 4
    lea     rax, [capi_cand_buf]
    mov     [capi_req + 32], rax
    mov     qword [capi_req + 40], CAPI_CAND_CAP
    lea     rdi, [capi_req]
    call    odb_prefix_candidates
    cmp     rax, -1
    jne     .o_capi_cand_empty_fail
    OCHECK capi_cand_empty
    ; повтор ключа в наборе — тот же объект: 2 объекта, а не 3
    lea     rax, [capi_cand_dup_keys]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], 3
    lea     rax, [capi_cand_pref_0]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 4
    lea     rax, [capi_cand_buf]
    mov     [capi_req + 32], rax
    mov     qword [capi_req + 40], CAPI_CAND_CAP
    lea     rdi, [capi_req]
    call    odb_prefix_candidates
    cmp     rax, 2
    jne     .o_capi_cand_dup_fail
    mov     rdi, [capi_cand_table + 32]      ; ожидания случая «aaaa» (двое)
    lea     rsi, [capi_cand_buf]
    mov     edx, 40
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_cand_dup_fail
    OCHECK capi_cand_dup

    ; --- ident_calendar (срез 15): секунды + пояс -> текст даты ---
.capi_cal_start:
    lea     r15, [capi_cal_table]
    xor     r12d, r12d
.capi_cal_loop:
    cmp     r12d, CAPI_CAL_COUNT
    jae     .capi_cal_neg_start
    mov     rax, [r15]
    mov     [capi_req], rax
    mov     rax, [r15 + 8]
    mov     [capi_req + 8], rax
    mov     rax, [r15 + 16]
    mov     [capi_req + 16], rax
    lea     rax, [capi_cal_buf]
    mov     [capi_req + 24], rax
    mov     qword [capi_req + 32], CAPI_CAL_CAP
    mov     rax, [r15 + 24]
    mov     [capi_req + 40], rax
    lea     rdi, [capi_req]
    call    ident_calendar
    cmp     rax, [r15 + 40]         ; длина текста
    jne     .o_capi_cal_fail
    mov     rdi, [r15 + 32]
    lea     rsi, [capi_cal_buf]
    mov     rdx, [r15 + 40]
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_cal_fail
    OCHECK capi_cal
    lea     r15, [r15 + 48]
    inc     r12d
    jmp     .capi_cal_loop

.capi_cal_neg_start:
    ; вместимости меньше 64 -> -1
    mov     qword [capi_req], 0
    mov     qword [capi_req + 8], 0
    mov     qword [capi_req + 16], 1
    lea     rax, [capi_cal_buf]
    mov     [capi_req + 24], rax
    mov     qword [capi_req + 32], 63
    mov     qword [capi_req + 40], 0
    lea     rdi, [capi_req]
    call    ident_calendar
    cmp     rax, -1
    jne     .o_capi_cal_small_fail
    OCHECK capi_cal_small
    ; год раньше первого (выдуманный пояс) -> -2
    mov     qword [capi_req], 0
    mov     rax, -1000000000000
    mov     [capi_req + 8], rax
    mov     qword [capi_req + 16], 1
    lea     rax, [capi_cal_buf]
    mov     [capi_req + 24], rax
    mov     qword [capi_req + 32], CAPI_CAL_CAP
    mov     qword [capi_req + 40], 0
    lea     rdi, [capi_req]
    call    ident_calendar
    cmp     rax, -2
    jne     .o_capi_cal_old_fail
    OCHECK capi_cal_old

    ; --- tag_target: цель и тип annotated tag ---
.capi_tagt_start:
    lea     r15, [capi_tag_table]
    xor     r12d, r12d
.capi_tagt_loop:
    cmp     r12d, CAPI_TAG_COUNT
    jae     .capi_tagts_start
    mov     rax, [r15]
    mov     [capi_req], rax
    mov     rax, [r15 + 8]
    mov     [capi_req + 8], rax
    lea     rax, [capi_buf20]
    mov     [capi_req + 16], rax
    lea     rdi, [capi_req]
    call    tag_target
    cmp     rax, [r15 + 32]
    jne     .o_capi_tagt_fail
    test    rax, rax
    jz      .capi_tagt_pass
    cmp     rdx, [r15 + 24]         ; тип цели 1..4
    jne     .o_capi_tagt_fail
    mov     rdi, [r15 + 16]         ; ожидаемые 20 байт
    lea     rsi, [capi_buf20]
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_tagt_fail
.capi_tagt_pass:
    OCHECK capi_tagt
    lea     r15, [r15 + 40]
    inc     r12d
    jmp     .capi_tagt_loop

    ; --- tag_target_s (срез 14): то же через структуру ---
.capi_tagts_start:
    lea     r15, [capi_tag_table]
    xor     r12d, r12d
.capi_tagts_loop:
    cmp     r12d, CAPI_TAG_COUNT
    jae     .capi_deref_start
    mov     rax, [r15]
    mov     [capi_req], rax
    mov     rax, [r15 + 8]
    mov     [capi_req + 8], rax
    lea     rax, [capi_buf20]
    mov     [capi_req + 16], rax
    lea     rax, [capi_type_out]
    mov     [capi_req + 24], rax
    mov     rax, 0xAAAAAAAAAAAAAAAA
    mov     [capi_type_out], rax
    lea     rdi, [capi_req]
    call    tag_target_s
    cmp     rax, [r15 + 32]
    jne     .o_capi_tagts_fail
    test    rax, rax
    jz      .capi_tagts_pass
    mov     r11, [capi_type_out]
    cmp     r11, [r15 + 24]         ; тип из структуры
    jne     .o_capi_tagts_fail
    mov     rdi, [r15 + 16]
    lea     rsi, [capi_buf20]
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_tagts_fail
.capi_tagts_pass:
    OCHECK capi_tagts
    lea     r15, [r15 + 40]
    inc     r12d
    jmp     .capi_tagts_loop

    ; --- odb_resolve_deref: цепочки тегов в хранилище make_store.py ---
.capi_deref_start:
    lea     rax, [capi_deref_idx]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_DEREF_STORE_IDX_LEN
    lea     rax, [capi_deref_slots]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], CAPI_DEREF_BITS
    lea     rdi, [capi_req]
    call    odb_idx_hash_build
    cmp     rax, CAPI_DEREF_OBJECTS
    jne     .o_capi_deref_build_fail
    OCHECK capi_deref_build
    lea     r15, [capi_deref_table]
    xor     r12d, r12d
.capi_deref_loop:
    cmp     r12d, CAPI_DEREF_COUNT
    jae     .capi_derefs_start
    call    .capi_deref_fill
    lea     rdi, [capi_req]
    call    odb_resolve_deref
    cmp     rax, [r15 + 16]
    jne     .o_capi_deref_fail
    cmp     rax, 1
    jne     .capi_deref_pass
    cmp     rdx, [r15 + 24]         ; тип итогового объекта
    jne     .o_capi_deref_fail
    mov     rdi, [r15 + 32]         ; ожидаемые 20 байт
    lea     rsi, [capi_buf20]
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_deref_fail
.capi_deref_pass:
    OCHECK capi_deref
    lea     r15, [r15 + 40]
    inc     r12d
    jmp     .capi_deref_loop

    ; --- odb_resolve_deref_s (срез 14): то же через структуру ---
.capi_derefs_start:
    lea     r15, [capi_deref_table]
    xor     r12d, r12d
.capi_derefs_loop:
    cmp     r12d, CAPI_DEREF_COUNT
    jae     .capi_deref_neg_start
    call    .capi_deref_fill
    lea     rax, [capi_type_out]
    mov     [capi_req + 88], rax
    mov     rax, 0xAAAAAAAAAAAAAAAA
    mov     [capi_type_out], rax
    lea     rdi, [capi_req]
    call    odb_resolve_deref_s
    cmp     rax, [r15 + 16]
    jne     .o_capi_derefs_fail
    cmp     rax, 1
    jne     .capi_derefs_pass
    mov     r11, [capi_type_out]
    cmp     r11, [r15 + 24]
    jne     .o_capi_derefs_fail
    mov     rdi, [r15 + 32]
    lea     rsi, [capi_buf20]
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_derefs_fail
.capi_derefs_pass:
    OCHECK capi_derefs
    lea     r15, [r15 + 40]
    inc     r12d
    jmp     .capi_derefs_loop

.capi_deref_neg_start:
    ; отказ callback'а чтения тела -> -3
    lea     r15, [capi_deref_table + CAPI_DEREF_CHAIN_CASE * 40]
    call    .capi_deref_fill
    lea     rax, [oi_cb_read_refuse]
    mov     [capi_req + 56], rax
    lea     rdi, [capi_req]
    call    odb_resolve_deref
    cmp     rax, -3
    jne     .o_capi_deref_refuse_fail
    OCHECK capi_deref_refuse
    ; вместимость буфера тела меньше тела тега -> -4 (срез 15: отдельный код)
    call    .capi_deref_fill
    mov     qword [capi_req + 80], 8
    lea     rdi, [capi_req]
    call    odb_resolve_deref
    cmp     rax, -4
    jne     .o_capi_deref_small_fail
    OCHECK capi_deref_small
    ; неверная строка индекса -> -1
    call    .capi_deref_fill
    lea     rax, [idxhash_synth_bad]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], IDXHASH_SYNTH_BAD_LEN
    lea     rdi, [capi_req]
    call    odb_resolve_deref
    cmp     rax, -1
    jne     .o_capi_deref_badidx_fail
    OCHECK capi_deref_badidx

    ; --- odb_shortest_unique: хранилище ODB IO, ожидания git ---
.capi_abbrev_start:
    lea     r15, [capi_abbrev_table]
    xor     r12d, r12d
.capi_abbrev_loop:
    cmp     r12d, CAPI_ABBREV_COUNT
    jae     .capi_synthuniq_start
    mov     rax, [oi_idx_guard]
    sub     rax, [oi_idx_len]
    mov     [capi_req], rax
    mov     rax, [oi_idx_len]
    mov     [capi_req + 8], rax
    mov     rax, [r15]
    mov     [capi_req + 16], rax
    lea     rax, [capi_len_out]
    mov     [capi_req + 24], rax
    lea     rdi, [capi_req]
    call    odb_shortest_unique
    cmp     rax, 1
    jne     .o_capi_abbrev_fail
    mov     r11, [capi_len_out]
    cmp     r11, [r15 + 8]
    jne     .o_capi_abbrev_fail
    OCHECK capi_abbrev
    lea     r15, [r15 + 16]
    inc     r12d
    jmp     .capi_abbrev_loop

    ; --- odb_shortest_unique: синтетика IDXHASH (кластеры A и B) ---
.capi_synthuniq_start:
    lea     r15, [capi_synth_unique_table]
    xor     r12d, r12d
.capi_synthuniq_loop:
    cmp     r12d, CAPI_SYNTH_UNIQUE_COUNT
    jae     .capi_uniq_neg_start
    lea     rax, [idxhash_synth_idx]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], IDXHASH_SYNTH_LEN
    mov     rax, [r15]
    mov     [capi_req + 16], rax
    lea     rax, [capi_len_out]
    mov     [capi_req + 24], rax
    lea     rdi, [capi_req]
    call    odb_shortest_unique
    cmp     rax, [r15 + 16]
    jne     .o_capi_synthuniq_fail
    cmp     rax, 1
    jne     .capi_synthuniq_pass
    mov     r11, [capi_len_out]
    cmp     r11, [r15 + 8]
    jne     .o_capi_synthuniq_fail
.capi_synthuniq_pass:
    OCHECK capi_synthuniq
    lea     r15, [r15 + 24]
    inc     r12d
    jmp     .capi_synthuniq_loop

.capi_uniq_neg_start:
    ; неверная строка индекса -> -1
    lea     rax, [idxhash_synth_bad]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], IDXHASH_SYNTH_BAD_LEN
    lea     rax, [capi_abbrev_sha_0]
    mov     [capi_req + 16], rax
    lea     rax, [capi_len_out]
    mov     [capi_req + 24], rax
    lea     rdi, [capi_req]
    call    odb_shortest_unique
    cmp     rax, -1
    jne     .o_capi_uniqneg_fail
    OCHECK capi_uniqneg
    ; пустой индекс: объекта нет -> 0
    lea     rax, [idxhash_synth_idx]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], 0
    lea     rax, [capi_len_out]
    mov     [capi_req + 24], rax
    lea     rdi, [capi_req]
    call    odb_shortest_unique
    test    rax, rax
    jnz     .o_capi_uniqempty_fail
    OCHECK capi_uniqempty
    ; 40 hex вплотную к guard-странице: чтение кончается на границе
    mov     rax, [oi_idx_guard]
    sub     rax, [oi_idx_len]
    mov     [capi_req], rax
    mov     rax, [oi_idx_len]
    mov     [capi_req + 8], rax
    mov     rax, [capi_grd_hex]
    mov     [capi_req + 16], rax
    lea     rax, [capi_len_out]
    mov     [capi_req + 24], rax
    lea     rdi, [capi_req]
    call    odb_shortest_unique
    cmp     rax, 1
    jne     .o_capi_guard_hex_fail
    mov     r11, [capi_len_out]
    cmp     r11, [capi_abbrev_table + 8]
    jne     .o_capi_guard_hex_fail
    OCHECK capi_guard_hex

    ; --- границы разбора строки индекса: поле 2^64-1 и последняя строка ---
    ; без '\n' (odb_idx_line_chk)
    lea     rax, [capi_edge_idx]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_EDGE_IDX_LEN
    lea     rax, [capi_edge_sha]
    mov     [capi_req + 16], rax
    lea     rax, [capi_len_out]
    mov     [capi_req + 24], rax
    lea     rdi, [capi_req]
    call    odb_shortest_unique
    cmp     rax, 1
    jne     .o_capi_edge_fail
    cmp     qword [capi_len_out], CAPI_EDGE_LEN
    jne     .o_capi_edge_fail
    OCHECK capi_edge
    ; префикс первой строки: 12 hex, ровно одна строка
    lea     rax, [capi_edge_idx]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_EDGE_IDX_LEN
    lea     rax, [capi_edge_pfx]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 12
    lea     rax, [capi_buf20]
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    odb_find_prefix
    cmp     rax, 1
    jne     .o_capi_edge_pfx_fail
    lea     rdi, [capi_edge_pfx_sha]
    lea     rsi, [capi_buf20]
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_edge_pfx_fail
    OCHECK capi_edge_pfx

    ; --- odb_shortest_prefix (срез 14): хранилище ODB IO ---
.capi_sorted_store_start:
    lea     r15, [capi_sorted_store_table]
    xor     r12d, r12d
.capi_sorted_store_loop:
    cmp     r12d, CAPI_SORTED_STORE_COUNT
    jae     .capi_sorted_synth_start
    lea     rax, [capi_sorted_store_keys]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_SORTED_STORE_KEYS
    mov     rax, [r15]
    mov     [capi_req + 16], rax
    lea     rax, [capi_len_out]
    mov     [capi_req + 24], rax
    mov     rax, 0xAAAAAAAAAAAAAAAA
    mov     [capi_len_out], rax
    lea     rdi, [capi_req]
    call    odb_shortest_prefix
    cmp     rax, [r15 + 8]
    jne     .o_capi_sorted_store_fail
    mov     r11, [capi_len_out]
    cmp     r11, [r15 + 16]
    jne     .o_capi_sorted_store_fail
    OCHECK capi_sorted_store
    lea     r15, [r15 + 24]
    inc     r12d
    jmp     .capi_sorted_store_loop

    ; --- odb_shortest_prefix: синтетика IDXHASH, сортированные ключи ---
.capi_sorted_synth_start:
    lea     r15, [capi_sorted_synth_table]
    xor     r12d, r12d
.capi_sorted_synth_loop:
    cmp     r12d, CAPI_SORTED_SYNTH_COUNT
    jae     .capi_sorted_dup_start
    lea     rax, [capi_sorted_synth_keys]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_SORTED_SYNTH_KEYS
    mov     rax, [r15]
    mov     [capi_req + 16], rax
    lea     rax, [capi_len_out]
    mov     [capi_req + 24], rax
    mov     rax, 0xAAAAAAAAAAAAAAAA
    mov     [capi_len_out], rax
    lea     rdi, [capi_req]
    call    odb_shortest_prefix
    cmp     rax, [r15 + 8]
    jne     .o_capi_sorted_synth_fail
    mov     r11, [capi_len_out]
    cmp     r11, [r15 + 16]
    jne     .o_capi_sorted_synth_fail
    OCHECK capi_sorted_synth
    lea     r15, [r15 + 24]
    inc     r12d
    jmp     .capi_sorted_synth_loop

    ; повтор одного SHA в наборе: сосед совпадает целиком -> длина 40
.capi_sorted_dup_start:
    lea     rax, [capi_sorted_dup_keys]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], 2
    lea     rax, [capi_sorted_dup_hex]
    mov     [capi_req + 16], rax
    lea     rax, [capi_len_out]
    mov     [capi_req + 24], rax
    mov     rax, 0xAAAAAAAAAAAAAAAA
    mov     [capi_len_out], rax
    lea     rdi, [capi_req]
    call    odb_shortest_prefix
    cmp     rax, 1
    jne     .o_capi_sorted_dup_fail
    cmp     qword [capi_len_out], 40
    jne     .o_capi_sorted_dup_fail
    OCHECK capi_sorted_dup

    ; не hex в младшем ниббле — отказ -1
    lea     rax, [capi_sorted_store_keys]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_SORTED_STORE_KEYS
    lea     rax, [capi_sorted_junk_low]
    mov     [capi_req + 16], rax
    lea     rax, [capi_len_out]
    mov     [capi_req + 24], rax
    lea     rdi, [capi_req]
    call    odb_shortest_prefix
    cmp     rax, -1
    jne     .o_capi_sorted_neg_low_fail
    OCHECK capi_sorted_neg_low

    ; пустой набор — отказ -1
.capi_sorted_neg_start:
    lea     rax, [capi_sorted_store_keys]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], 0
    lea     rax, [capi_sorted_junk]
    mov     [capi_req + 16], rax
    lea     rax, [capi_len_out]
    mov     [capi_req + 24], rax
    lea     rdi, [capi_req]
    call    odb_shortest_prefix
    cmp     rax, -1
    jne     .o_capi_sorted_neg_empty_fail
    OCHECK capi_sorted_neg_empty

    ; не hex при непустом наборе — отказ -1
    lea     rax, [capi_sorted_store_keys]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_SORTED_STORE_KEYS
    lea     rax, [capi_sorted_junk]
    mov     [capi_req + 16], rax
    lea     rax, [capi_len_out]
    mov     [capi_req + 24], rax
    lea     rdi, [capi_req]
    call    odb_shortest_prefix
    cmp     rax, -1
    jne     .o_capi_sorted_neg_hex_fail
    OCHECK capi_sorted_neg_hex

    ; --- odb_find_prefix: хранилище ODB IO, ожидания git ---
    lea     r15, [capi_store_prefix_table]
    xor     r12d, r12d
.capi_pfx_loop:
    cmp     r12d, CAPI_STORE_PREFIX_COUNT
    jae     .capi_synthpfx_start
    mov     rax, [oi_idx_guard]
    sub     rax, [oi_idx_len]
    mov     [capi_req], rax
    mov     rax, [oi_idx_len]
    mov     [capi_req + 8], rax
    mov     rax, [r15]
    mov     [capi_req + 16], rax
    mov     rax, [r15 + 8]
    mov     [capi_req + 24], rax
    lea     rax, [capi_buf20]
    mov     [capi_req + 32], rax
    mov     rax, 0xAAAAAAAAAAAAAAAA ; буфер «не тронут» до вызова
    mov     [capi_buf20], rax
    mov     [capi_buf20 + 8], rax
    mov     dword [capi_buf20 + 16], 0xAAAAAAAA
    lea     rdi, [capi_req]
    call    odb_find_prefix
    cmp     rax, [r15 + 16]
    jne     .o_capi_pfx_fail
    cmp     rax, 1
    jne     .capi_pfx_untouched
    mov     rdi, [r15 + 24]         ; ожидаемые 20 байт
    lea     rsi, [capi_buf20]
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_pfx_fail
    jmp     .capi_pfx_pass
.capi_pfx_untouched:
    ; 0 и 2: буфер результата не заполняется
    mov     rax, 0xAAAAAAAAAAAAAAAA
    cmp     [capi_buf20], rax
    jne     .o_capi_pfx_fail
    cmp     [capi_buf20 + 8], rax
    jne     .o_capi_pfx_fail
    cmp     dword [capi_buf20 + 16], 0xAAAAAAAA
    jne     .o_capi_pfx_fail
.capi_pfx_pass:
    OCHECK capi_pfx
    lea     r15, [r15 + 32]
    inc     r12d
    jmp     .capi_pfx_loop

    ; --- odb_find_prefix: синтетика IDXHASH ---
.capi_synthpfx_start:
    lea     r15, [capi_synth_prefix_table]
    xor     r12d, r12d
.capi_synthpfx_loop:
    cmp     r12d, CAPI_SYNTH_PREFIX_COUNT
    jae     .capi_pfx_neg_start
    lea     rax, [idxhash_synth_idx]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], IDXHASH_SYNTH_LEN
    mov     rax, [r15]
    mov     [capi_req + 16], rax
    mov     rax, [r15 + 8]
    mov     [capi_req + 24], rax
    lea     rax, [capi_buf20]
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    odb_find_prefix
    cmp     rax, [r15 + 16]
    jne     .o_capi_synthpfx_fail
    cmp     rax, 1
    jne     .capi_synthpfx_pass
    mov     rdi, [r15 + 24]
    lea     rsi, [capi_buf20]
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_synthpfx_fail
.capi_synthpfx_pass:
    OCHECK capi_synthpfx
    lea     r15, [r15 + 32]
    inc     r12d
    jmp     .capi_synthpfx_loop

.capi_pfx_neg_start:
    ; префикс короче 4 hex -> -2
    lea     rax, [oi_idx_guard]
    sub     rax, [oi_idx_len]
    mov     [capi_req], rax
    mov     rax, [oi_idx_len]
    mov     [capi_req + 8], rax
    lea     rax, [capi_store_pfx_0]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 3
    lea     rax, [capi_buf20]
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    odb_find_prefix
    cmp     rax, -2
    jne     .o_capi_pfxshort_fail
    OCHECK capi_pfxshort
    ; не hex в префиксе -> -2
    lea     rax, [capi_pfx_junk]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 4
    lea     rdi, [capi_req]
    call    odb_find_prefix
    cmp     rax, -2
    jne     .o_capi_pfxjunk_fail
    OCHECK capi_pfxjunk
    ; неверная строка индекса -> -1
    lea     rax, [idxhash_synth_bad]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], IDXHASH_SYNTH_BAD_LEN
    lea     rax, [capi_abbrev_sha_0]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 40
    lea     rdi, [capi_req]
    call    odb_find_prefix
    cmp     rax, -1
    jne     .o_capi_pfxbad_fail
    OCHECK capi_pfxbad
    ; префикс длиннее 40 hex не совпадает ни с чем -> 0
    mov     rax, [oi_idx_guard]
    sub     rax, [oi_idx_len]
    mov     [capi_req], rax
    mov     rax, [oi_idx_len]
    mov     [capi_req + 8], rax
    lea     rax, [capi_pfx_long]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 41
    lea     rdi, [capi_req]
    call    odb_find_prefix
    test    rax, rax
    jnz     .o_capi_pfxlong_fail
    OCHECK capi_pfxlong
    ; заглавные hex в префиксе принимаются, как у git
    mov     rdi, [capi_store_prefix_table + CAPI_STORE_PREFIX_FULL * 32]
    lea     rsi, [capi_pfx_upper]
    call    capi_upper_hex
    mov     rax, [oi_idx_guard]
    sub     rax, [oi_idx_len]
    mov     [capi_req], rax
    mov     rax, [oi_idx_len]
    mov     [capi_req + 8], rax
    lea     rax, [capi_pfx_upper]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 12
    lea     rax, [capi_buf20]
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    odb_find_prefix
    cmp     rax, 1
    jne     .o_capi_pfxupper_fail
    mov     rdi, [capi_store_prefix_table + CAPI_STORE_PREFIX_FULL * 32 + 24]
    lea     rsi, [capi_buf20]
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_pfxupper_fail
    OCHECK capi_pfxupper

    ; --- 20 байт результата вплотную к guard-странице ---
    mov     rax, [oi_idx_guard]
    sub     rax, [oi_idx_len]
    mov     [capi_req], rax
    mov     rax, [oi_idx_len]
    mov     [capi_req + 8], rax
    mov     rax, [capi_grd_hex]      ; 40 hex у своей guard-страницы
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 40
    mov     rax, [capi_grd_buf]      ; 20 байт кончаются на PROT_NONE
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    odb_find_prefix
    cmp     rax, 1
    jne     .o_capi_guard_buf_fail
    mov     rdi, [capi_grd_hex]
    lea     rsi, [ref_hex_bin]
    call    sha_hex_to_bin           ; 40 hex -> 20 байт для сверки
    cmp     eax, 1
    jne     .o_capi_guard_buf_fail
    mov     rdi, [capi_grd_buf]
    lea     rsi, [ref_hex_bin]
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_guard_buf_fail
    OCHECK capi_guard_buf

    ; --- тело идентичности и тело тега вплотную к guard-странице ---
    mov     rax, [capi_grd_ident]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_IDENT_GUARD_LEN
    lea     rax, [capi_ident_kw_committer]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], 9
    lea     rax, [capi_ident_out]
    mov     [capi_req + 32], rax
    lea     rdi, [capi_req]
    call    ident_time
    cmp     rax, 1
    jne     .o_capi_guard_ident_fail
    mov     r11, [capi_ident_out]
    cmp     r11, CAPI_IDENT_GUARD_SEC
    jne     .o_capi_guard_ident_fail
    mov     r11, [capi_ident_out + 8]
    cmp     r11, CAPI_IDENT_GUARD_OFF
    jne     .o_capi_guard_ident_fail
    mov     r11, [capi_ident_out + 16]
    cmp     r11, CAPI_IDENT_GUARD_FLAG
    jne     .o_capi_guard_ident_fail
    OCHECK capi_guard_ident

    mov     rax, [capi_grd_tag]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_TAG_GUARD_LEN
    lea     rax, [capi_buf20]
    mov     [capi_req + 16], rax
    lea     rdi, [capi_req]
    call    tag_target
    cmp     rax, 1
    jne     .o_capi_guard_tag_fail
    cmp     rdx, CAPI_TAG_GUARD_TYPE
    jne     .o_capi_guard_tag_fail
    lea     rdi, [capi_tag_guard_sha]
    lea     rsi, [capi_buf20]
    mov     edx, 20
    call    pi_cmp
    test    eax, eax
    jz      .o_capi_guard_tag_fail
    OCHECK capi_guard_tag

    ; --- CAPI среза 21: обёртки inflate_lim_s и obj_parse_header_s ---
    ; inflate_lim_s сверяется с ядром и с ожиданиями таблицы: stored,
    ; фиксированный и динамический блоки (в том числе с ХВОСТОМ чужих байт
    ; после потока — длина входа включает хвост, а адрес «за потоком» обязан
    ; указать на первый хвостовой байт), -2 с inf_err = 9 и битые потоки с
    ; кодом из inf_err. Вход копируется вплотную к guard-странице: чтение за
    ; переданной длиной падает. obj_parse_header_s — на заголовках obj_table
    ; (тип и смещение тела) и битых obj_bad_table (тип 0, смещение 0).
    mov     edi, CAPI21_IN_MAX
    call    guard_map
    mov     [capi21_grd_in], rax

.capi21_inf_start:
    lea     r15, [capi21_inf_table]
    xor     r12d, r12d
.capi21_inf_case:
    cmp     r12d, CAPI21_INF_COUNT
    jae     .capi21_obj_start

    ; вход: zlib-поток и хвост чужих байт — копия к guard-странице
    mov     rdi, [r15]
    mov     esi, [r15 + 16]         ; длина входа целиком
    mov     rdx, [capi21_grd_in]
    call    pi_copy_in
    mov     [capi21_stream], rax

    ; запрос обёртки: поля 0..24 — как у inflate_lim, 32 — адрес результата
    mov     [capi21_req], rax
    mov     eax, [r15 + 16]
    mov     [capi21_req + 8], rax
    lea     rax, [capi21_outbuf]
    mov     [capi21_req + 16], rax
    mov     eax, [r15 + 24]         ; вместимость
    mov     [capi21_req + 24], rax
    lea     rax, [capi21_res]
    mov     [capi21_req + 32], rax

    ; структура — мусор: обёртка обязана заполнить все три поля
    mov     rax, CAPI21_SENTINEL
    mov     [capi21_res], rax
    mov     [capi21_res + 8], rax
    mov     [capi21_res + 16], rax

    lea     rdi, [capi21_req]
    call    inflate_lim_s
    test    rax, rax                ; RAX = 0 — передано
    jne     .o_capi21_inf_fail

    movsxd  r11, dword [r15 + 32]   ; ожидаемый код inflate_lim
    cmp     [capi21_res], r11
    jne     .o_capi21_inf_fail
    movsxd  r11, dword [r15 + 36]   ; ожидаемый inf_err (со знаком)
    cmp     [capi21_res + 16], r11
    jne     .o_capi21_inf_fail

    mov     r11, [capi21_res]
    test    r11, r11
    js      .capi21_inf_pass        ; у -1 и -2 конец потока не определён

    ; адрес «за потоком»: первый байт хвоста, хвост не читается
    mov     rax, [capi21_stream]
    mov     ecx, [r15 + 20]         ; длина zlib-потока
    add     rax, rcx
    cmp     [capi21_res + 8], rax
    jne     .o_capi21_inf_fail

    ; разжатые байты против эталона
    lea     rdi, [capi21_outbuf]
    mov     rsi, [r15 + 8]
    mov     edx, [r15 + 28]
    call    pi_cmp
    test    eax, eax
    jz      .o_capi21_inf_fail
.capi21_inf_pass:
    OCHECK capi21_inf
    add     r15, 48
    inc     r12d
    jmp     .capi21_inf_case

    ; --- obj_parse_header_s на настоящих заголовках объектов ---
.capi21_obj_start:
    lea     r15, [obj_table]
    xor     r12d, r12d
.capi21_obj_case:
    cmp     r12d, OBJ_COUNT
    jae     .capi21_obj_bad_start

    ; эталон: регистровая функция на том же заголовке
    mov     rdi, [r15 + 16]
    mov     esi, [r15 + 24]
    call    obj_parse_header
    mov     [capi21_ref], rax       ; тип
    mov     [capi21_ref + 8], rdx   ; смещение тела

    mov     rax, [r15 + 16]
    mov     [capi21_req], rax
    mov     eax, [r15 + 24]
    mov     [capi21_req + 8], rax
    lea     rax, [capi21_res]
    mov     [capi21_req + 16], rax
    mov     rax, CAPI21_SENTINEL
    mov     [capi21_res], rax
    mov     [capi21_res + 8], rax
    lea     rdi, [capi21_req]
    call    obj_parse_header_s
    test    rax, rax
    jne     .o_capi21_obj_fail
    mov     r11, [capi21_ref]
    cmp     [capi21_res], r11
    jne     .o_capi21_obj_fail
    mov     r11, [capi21_ref + 8]
    cmp     [capi21_res + 8], r11
    jne     .o_capi21_obj_fail
    ; тип из таблицы и смещение тела сразу после заголовка
    mov     eax, [r15 + 12]
    cmp     [capi21_res], rax
    jne     .o_capi21_obj_fail
    mov     eax, [r15 + 24]
    cmp     [capi21_res + 8], rax
    jne     .o_capi21_obj_fail
    OCHECK capi21_obj
    add     r15, 64
    inc     r12d
    jmp     .capi21_obj_case

    ; --- obj_parse_header_s на битых заголовках: тип 0 и смещение 0 ---
.capi21_obj_bad_start:
    lea     r15, [obj_bad_table]
    xor     r12d, r12d
.capi21_obj_bad_case:
    cmp     r12d, OBJ_BAD_COUNT
    jae     .capi21_badreq_start
    mov     rax, [r15]
    mov     [capi21_req], rax
    mov     eax, [r15 + 8]
    mov     [capi21_req + 8], rax
    lea     rax, [capi21_res]
    mov     [capi21_req + 16], rax
    mov     rax, CAPI21_SENTINEL
    mov     [capi21_res], rax
    mov     [capi21_res + 8], rax
    lea     rdi, [capi21_req]
    call    obj_parse_header_s
    test    rax, rax
    jne     .o_capi21_objbad_fail
    cmp     qword [capi21_res], 0   ; битый заголовок: тип 0
    jne     .o_capi21_objbad_fail
    cmp     qword [capi21_res + 8], 0 ; и смещение тела 0
    jne     .o_capi21_objbad_fail
    OCHECK capi21_objbad
    add     r15, 16
    inc     r12d
    jmp     .capi21_obj_bad_case

    ; --- битые запросы: нулевые адреса дают -1, структура не пишется ---
.capi21_badreq_start:
    ; obj_parse_header_s: нулевые данные
    mov     qword [capi21_req], 0
    mov     qword [capi21_req + 8], 4
    lea     rax, [capi21_res]
    mov     [capi21_req + 16], rax
    mov     rax, CAPI21_SENTINEL
    mov     [capi21_res], rax
    lea     rdi, [capi21_req]
    call    obj_parse_header_s
    cmp     rax, -1
    jne     .o_capi21_badreq1_fail
    cmp     qword [capi21_res], CAPI21_SENTINEL
    jne     .o_capi21_badreq1_fail
    OCHECK capi21_badreq1

    ; obj_parse_header_s: нулевой адрес результата
    lea     rax, [capi21_fill]
    mov     [capi21_req], rax
    mov     qword [capi21_req + 8], 4
    mov     qword [capi21_req + 16], 0
    lea     rdi, [capi21_req]
    call    obj_parse_header_s
    cmp     rax, -1
    jne     .o_capi21_badreq2_fail
    OCHECK capi21_badreq2

    ; inflate_lim_s: нулевой поток
    mov     qword [capi21_req], 0
    mov     qword [capi21_req + 8], 4
    lea     rax, [capi21_outbuf]
    mov     [capi21_req + 16], rax
    mov     qword [capi21_req + 24], 8
    lea     rax, [capi21_res]
    mov     [capi21_req + 32], rax
    mov     rax, CAPI21_SENTINEL
    mov     [capi21_res], rax
    mov     [capi21_res + 8], rax
    mov     [capi21_res + 16], rax
    lea     rdi, [capi21_req]
    call    inflate_lim_s
    cmp     rax, -1
    jne     .o_capi21_badreq3_fail
    cmp     qword [capi21_res], CAPI21_SENTINEL
    jne     .o_capi21_badreq3_fail
    OCHECK capi21_badreq3

    ; inflate_lim_s: нулевой буфер вывода
    lea     rax, [capi21_fill]
    mov     [capi21_req], rax
    mov     qword [capi21_req + 8], 4
    mov     qword [capi21_req + 16], 0
    mov     qword [capi21_req + 24], 8
    lea     rax, [capi21_res]
    mov     [capi21_req + 32], rax
    lea     rdi, [capi21_req]
    call    inflate_lim_s
    cmp     rax, -1
    jne     .o_capi21_badreq4_fail
    OCHECK capi21_badreq4

    ; inflate_lim_s: нулевой адрес результата
    lea     rax, [capi21_fill]
    mov     [capi21_req], rax
    mov     qword [capi21_req + 8], 4
    lea     rax, [capi21_outbuf]
    mov     [capi21_req + 16], rax
    mov     qword [capi21_req + 24], 8
    mov     qword [capi21_req + 32], 0
    lea     rdi, [capi21_req]
    call    inflate_lim_s
    cmp     rax, -1
    jne     .o_capi21_badreq5_fail
    OCHECK capi21_badreq5

    ; --- CAPI среза 25а: inflate_head_s и delta_varint_s ---
    ; inflate_head_s разжимает только начало потока: в структуре — код
    ; inflate_lim, адрес за потоком, ФАКТИЧЕСКИ дописанное и inf_err.
    ; Дописанное сверяется дважды: с ожиданием таблицы (оно посчитано по
    ; формату: stored-блок проверяется целиком до записи, поэтому не влезший
    ; даёт 0; литерал пишется по одному, поэтому 32-байтный префикс даёт ровно
    ; 32; два stored-блока по 2 байта при вместимости 3 дают 2) и с указателем
    ; вывода ядра inf_out. Вход прижат к guard-странице: за переданной длиной
    ; не читается.
    mov     edi, CAPI25_IN_MAX
    call    guard_map
    mov     [capi25_grd_in], rax

.capi25_head_start:
    lea     r15, [capi25_head_table]
    xor     r12d, r12d
.capi25_head_case:
    cmp     r12d, CAPI25_HEAD_COUNT
    jae     .capi25_varint_start

    mov     rdi, [r15]              ; поток вместе с хвостом чужих байт
    mov     esi, [r15 + 16]
    mov     rdx, [capi25_grd_in]
    call    pi_copy_in
    mov     [capi25_stream], rax

    mov     [capi25_req], rax       ; поля запроса
    mov     eax, [r15 + 16]
    mov     [capi25_req + 8], rax
    lea     rax, [capi25_outbuf]
    mov     [capi25_req + 16], rax
    mov     eax, [r15 + 24]         ; сколько байт вывода нужно
    mov     [capi25_req + 24], rax
    lea     rax, [capi25_res]
    mov     [capi25_req + 32], rax

    mov     rax, CAPI25_SENT        ; структура — мусор
    mov     [capi25_res], rax
    mov     [capi25_res + 8], rax
    mov     [capi25_res + 16], rax
    mov     [capi25_res + 24], rax

    lea     rdi, [capi25_req]
    call    inflate_head_s
    test    rax, rax                ; RAX = 0 — передано
    jne     .o_capi25_head_fail

    movsxd  r11, dword [r15 + 28]   ; ожидаемый код inflate_lim
    cmp     [capi25_res], r11
    jne     .o_capi25_head_fail
    movsxd  r11, dword [r15 + 36]   ; ожидаемый inf_err (со знаком)
    cmp     [capi25_res + 24], r11
    jne     .o_capi25_head_fail

    mov     rax, [inf_out]          ; сколько ядро реально дописало
    lea     r11, [capi25_outbuf]
    sub     rax, r11
    mov     [capi25_written], rax
    cmp     [capi25_res + 16], rax  ; обёртка отдаёт именно это число
    jne     .o_capi25_head_fail
    cmp     dword [r15 + 40], 0     ; ожидание дописанного известно?
    je      .capi25_head_end
    movsxd  r11, dword [r15 + 32]   ; дописано — как в таблице
    cmp     [capi25_res + 16], r11
    jne     .o_capi25_head_fail
    lea     rdi, [capi25_outbuf]    ; и сами байты против эталона
    mov     rsi, [r15 + 8]
    mov     rdx, [capi25_written]
    call    pi_cmp
    test    eax, eax
    jz      .o_capi25_head_fail
.capi25_head_end:
    cmp     qword [capi25_res], 0   ; у -1 и -2 конец потока не определён
    jl      .capi25_head_pass
    mov     rax, [capi25_stream]    ; адрес за потоком — первый байт хвоста
    mov     ecx, [r15 + 20]         ; длина zlib-потока без хвоста
    add     rax, rcx
    cmp     [capi25_res + 8], rax
    jne     .o_capi25_head_fail
.capi25_head_pass:
    OCHECK capi25_head
    add     r15, 56
    inc     r12d
    jmp     .capi25_head_case

    ; --- delta_varint_s: varint формата дельты по смещению ---
.capi25_varint_start:
    lea     r15, [capi25_varint_table]
    xor     r12d, r12d
.capi25_varint_case:
    cmp     r12d, CAPI25_VARINT_COUNT
    jae     .capi25_badreq_start

    mov     rdi, [r15]              ; данные — к guard-странице
    mov     esi, [r15 + 8]
    mov     rdx, [capi25_grd_in]
    call    pi_copy_in

    mov     [capi25_req], rax
    mov     eax, [r15 + 8]          ; длина данных
    mov     [capi25_req + 8], rax
    mov     eax, [r15 + 12]         ; курсор
    mov     [capi25_req + 16], rax
    lea     rax, [capi25_res]
    mov     [capi25_req + 24], rax

    mov     rax, CAPI25_SENT
    mov     [capi25_res], rax
    mov     [capi25_res + 8], rax
    mov     [capi25_res + 16], rax

    lea     rdi, [capi25_req]
    call    delta_varint_s
    test    rax, rax
    jne     .o_capi25_varint_fail
    movsxd  r11, dword [r15 + 16]   ; разобрано 1 / 0
    cmp     [capi25_res], r11
    jne     .o_capi25_varint_fail
    mov     r11, [r15 + 24]         ; значение
    cmp     [capi25_res + 8], r11
    jne     .o_capi25_varint_fail
    mov     r11, [r15 + 32]         ; курсор за числом
    cmp     [capi25_res + 16], r11
    jne     .o_capi25_varint_fail
    OCHECK capi25_varint
    add     r15, 40
    inc     r12d
    jmp     .capi25_varint_case

    ; --- битые запросы обеих обёрток: RAX = -1, структура не пишется ---
.capi25_badreq_start:
    ; inflate_head_s: нулевой поток
    mov     qword [capi25_req], 0
    mov     qword [capi25_req + 8], 4
    lea     rax, [capi25_outbuf]
    mov     [capi25_req + 16], rax
    mov     qword [capi25_req + 24], 8
    lea     rax, [capi25_res]
    mov     [capi25_req + 32], rax
    mov     rax, CAPI25_SENT
    mov     [capi25_res], rax
    lea     rdi, [capi25_req]
    call    inflate_head_s
    cmp     rax, -1
    jne     .o_capi25_headbad1_fail
    cmp     qword [capi25_res], CAPI25_SENT
    jne     .o_capi25_headbad1_fail
    OCHECK capi25_headbad1

    ; inflate_head_s: нулевой буфер вывода
    lea     rax, [capi25_fill]
    mov     [capi25_req], rax
    mov     qword [capi25_req + 8], 4
    mov     qword [capi25_req + 16], 0
    mov     qword [capi25_req + 24], 8
    lea     rax, [capi25_res]
    mov     [capi25_req + 32], rax
    mov     rax, CAPI25_SENT
    mov     [capi25_res], rax
    lea     rdi, [capi25_req]
    call    inflate_head_s
    cmp     rax, -1
    jne     .o_capi25_headbad2_fail
    cmp     qword [capi25_res], CAPI25_SENT
    jne     .o_capi25_headbad2_fail
    OCHECK capi25_headbad2

    ; inflate_head_s: нулевой адрес результата
    lea     rax, [capi25_fill]
    mov     [capi25_req], rax
    mov     qword [capi25_req + 8], 4
    lea     rax, [capi25_outbuf]
    mov     [capi25_req + 16], rax
    mov     qword [capi25_req + 24], 8
    mov     qword [capi25_req + 32], 0
    lea     rdi, [capi25_req]
    call    inflate_head_s
    cmp     rax, -1
    jne     .o_capi25_headbad3_fail
    OCHECK capi25_headbad3

    ; delta_varint_s: нулевые данные
    mov     qword [capi25_req], 0
    mov     qword [capi25_req + 8], 4
    mov     qword [capi25_req + 16], 0
    lea     rax, [capi25_res]
    mov     [capi25_req + 24], rax
    mov     rax, CAPI25_SENT
    mov     [capi25_res], rax
    lea     rdi, [capi25_req]
    call    delta_varint_s
    cmp     rax, -1
    jne     .o_capi25_varbad1_fail
    cmp     qword [capi25_res], CAPI25_SENT
    jne     .o_capi25_varbad1_fail
    OCHECK capi25_varbad1

    ; delta_varint_s: нулевой адрес результата
    lea     rax, [capi25_fill]
    mov     [capi25_req], rax
    mov     qword [capi25_req + 8], 4
    mov     qword [capi25_req + 16], 0
    mov     qword [capi25_req + 24], 0
    lea     rdi, [capi25_req]
    call    delta_varint_s
    cmp     rax, -1
    jne     .o_capi25_varbad2_fail
    OCHECK capi25_varbad2

    ; --- GITIDX (срез 23a): поиск в .idx v2 пака и обёртки чтения пака ---
    ; .idx собран настоящим git index-pack; ключи — из его же индекса: каждый
    ; объект пака, ключи на границах fanout (первый байт SHA 0x00, 0x7f, 0x80,
    ; 0xff), отсутствующие ключи, ключ с пустой корзиной fanout. Ожидания
    ; (код, флаг большой таблицы, смещение в .pack) пришли из git verify-pack.
    ; Точки: gif — поиск по настоящему индексу; gil — то же на индексе с
    ; таблицей больших смещений; gig — те же ключи, но индекс скопирован
    ; вплотную к guard-странице (чтение за переданной длиной — падение);
    ; gib — битые индексы отвергнуты кодом -1.
    lea     rbp, [gitidx_data]
    lea     r15, [gitidx_query_table]
    xor     r12d, r12d
.gitidx_case:
    cmp     r12d, GITIDX_QUERY_COUNT
    jae     .gitidx_large_start
    mov     edi, GITIDX_IDX_LEN
    call    gi_find_at
    test    eax, eax
    jnz     .o_gif_fail
    OCHECK gif
    add     r15, 24
    inc     r12d
    jmp     .gitidx_case

    ; тот же поиск на индексе, где смещение одного имени лежит в таблице
    ; больших смещений: код 1, флаг 1, смещение то же
.gitidx_large_start:
    lea     rbp, [gitidx_data_large]
    lea     r15, [gitidx_large_query_table]
    xor     r12d, r12d
.gitidx_large_case:
    cmp     r12d, GITIDX_LARGE_QUERY_COUNT
    jae     .gitidx_guard_start
    mov     edi, GITIDX_LARGE_LEN
    call    gi_find_at
    test    eax, eax
    jnz     .o_gil_fail
    OCHECK gil
    add     r15, 24
    inc     r12d
    jmp     .gitidx_large_case

    ; копия индекса кончается ровно на guard-странице
.gitidx_guard_start:
    mov     edi, GITIDX_IDX_LEN
    call    guard_map
    mov     [gi_grd], rax
    lea     rdi, [gitidx_data]
    mov     esi, GITIDX_IDX_LEN
    mov     rdx, [gi_grd]
    call    pi_copy_in
    mov     rbp, rax
    lea     r15, [gitidx_query_table]
    xor     r12d, r12d
.gitidx_guard_case:
    cmp     r12d, GITIDX_QUERY_COUNT
    jae     .gitidx_bad_start
    mov     edi, GITIDX_IDX_LEN
    call    gi_find_at
    test    eax, eax
    jnz     .o_gig_fail
    OCHECK gig
    add     r15, 24
    inc     r12d
    jmp     .gitidx_guard_case

    ; битые индексы: магия, версия, обрезка, длина, fanout, большая таблица
.gitidx_bad_start:
    lea     r15, [gitidx_variant_table]
    xor     r12d, r12d
.gitidx_bad_case:
    cmp     r12d, GITIDX_VARIANT_COUNT
    jae     .gitidx_wrap_start
    mov     rdi, [r15]
    mov     rsi, [r15 + 8]
    lea     rdx, [gitidx_key_0]
    call    odb_gitidx_find
    cmp     rax, -1
    jne     .o_gib_fail
    OCHECK gib
    add     r15, 24
    inc     r12d
    jmp     .gitidx_bad_case

    ; обёртка odb_gitidx_find_s против самой функции на всех ключах
.gitidx_wrap_start:
    lea     rbp, [gitidx_data]
    lea     r15, [gitidx_query_table]
    xor     r12d, r12d
.gitidx_wrap_case:
    cmp     r12d, GITIDX_QUERY_COUNT
    jae     .gitidx_wrap_bad_start
    mov     esi, GITIDX_IDX_LEN
    mov     rdx, [r15]
    mov     rdi, rbp
    call    odb_gitidx_find
    mov     [gi_ref], rax
    mov     [gi_ref + 8], r8
    mov     [gi_ref + 16], r9
    mov     [gi_req], rbp
    mov     qword [gi_req + 8], GITIDX_IDX_LEN
    mov     rax, [r15]
    mov     [gi_req + 16], rax
    lea     rax, [gi_res]
    mov     [gi_req + 24], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    odb_gitidx_find_s
    test    rax, rax
    jnz     .o_gis_fail
    call    gi_cmp3
    test    eax, eax
    jz      .o_gis_fail
    OCHECK gis
    add     r15, 24
    inc     r12d
    jmp     .gitidx_wrap_case

    ; битые запросы обёртки: нулевые idx, ключ и адрес результата
.gitidx_wrap_bad_start:
    call    gi_sentinel
    mov     qword [gi_req], 0
    mov     qword [gi_req + 8], GITIDX_IDX_LEN
    lea     rax, [gitidx_key_0]
    mov     [gi_req + 16], rax
    lea     rax, [gi_res]
    mov     [gi_req + 24], rax
    lea     rdi, [gi_req]
    call    odb_gitidx_find_s
    cmp     rax, -1
    jne     .o_gisbad1_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_gisbad1_fail
    OCHECK gisbad1

    lea     rax, [gitidx_data]
    mov     [gi_req], rax
    mov     qword [gi_req + 8], GITIDX_IDX_LEN
    lea     rax, [gitidx_key_0]
    mov     [gi_req + 16], rax
    mov     qword [gi_req + 24], 0
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    odb_gitidx_find_s
    cmp     rax, -1
    jne     .o_gisbad2_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_gisbad2_fail
    OCHECK gisbad2

    lea     rax, [gitidx_data]
    mov     [gi_req], rax
    mov     qword [gi_req + 8], GITIDX_IDX_LEN
    mov     qword [gi_req + 16], 0
    lea     rax, [gi_res]
    mov     [gi_req + 24], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    odb_gitidx_find_s
    cmp     rax, -1
    jne     .o_gisbad3_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_gisbad3_fail
    OCHECK gisbad3

    ; --- GITIDX PREFIX (срез 24a): диапазон имён .idx по префиксу SHA ---
    ; .idx собран настоящим git index-pack; объекты подобраны так, чтобы у
    ; префиксов было одно, два и три совпадения: модели генератора (линейный
    ; проход по именам) и git rev-parse --disambiguate. Длины 4..40, включая
    ; нечётные, полное имя и верхний регистр; границы fanout 0x00/0x7f/0x80/
    ; 0xff; пустая корзина fanout; префиксы не из пака; отказы по префиксу
    ; (короче 4, длиннее 40, не hex). Точки: gpf — регистровая функция на
    ; настоящем индексе; gpw — те же префиксы на копии индекса вплотную к
    ; guard-странице; gpb — битые индексы отвергнуты кодом -1; gpws — обёртка
    ; против регистровой функции на всех префиксах.
    lea     rbp, [gitidx_prefix_data]
    lea     r15, [gitidx_prefix_table]
    xor     r12d, r12d
.gp_case:
    cmp     r12d, GITIDX_PREFIX_COUNT
    jae     .gp_guard_start
    mov     edi, GITIDX_PREFIX_IDX_LEN
    call    gp_range_at
    test    eax, eax
    jnz     .o_gpf_fail
    OCHECK gpf
    add     r15, 40
    inc     r12d
    jmp     .gp_case

    ; копия индекса кончается ровно на guard-странице
.gp_guard_start:
    mov     edi, GITIDX_PREFIX_IDX_LEN
    call    guard_map
    mov     [gi_grd], rax
    lea     rdi, [gitidx_prefix_data]
    mov     esi, GITIDX_PREFIX_IDX_LEN
    mov     rdx, [gi_grd]
    call    pi_copy_in
    mov     rbp, rax
    lea     r15, [gitidx_prefix_table]
    xor     r12d, r12d
.gp_guard_case:
    cmp     r12d, GITIDX_PREFIX_COUNT
    jae     .gp_bad_start
    mov     edi, GITIDX_PREFIX_IDX_LEN
    call    gp_range_at
    test    eax, eax
    jnz     .o_gpw_fail
    OCHECK gpw
    add     r15, 40
    inc     r12d
    jmp     .gp_guard_case

    ; битые индексы: магия, версия, обрезка, длина, fanout
.gp_bad_start:
    lea     r15, [gitidx_prefix_bad_table]
    xor     r12d, r12d
.gp_bad_case:
    cmp     r12d, GITIDX_PREFIX_BAD_COUNT
    jae     .gp_wrap_start
    mov     rdi, [r15]
    mov     rsi, [r15 + 8]
    lea     rdx, [gitidx_prefix_bad_text]
    mov     ecx, GITIDX_PREFIX_BAD_TEXT_LEN
    call    odb_gitidx_prefix_range
    cmp     rax, -1
    jne     .o_gpb_fail
    OCHECK gpb
    add     r15, 24
    inc     r12d
    jmp     .gp_bad_case

    ; обёртка odb_gitidx_prefix_range_s против самой функции на всех префиксах
.gp_wrap_start:
    lea     rbp, [gitidx_prefix_data]
    lea     r15, [gitidx_prefix_table]
    xor     r12d, r12d
.gp_wrap_case:
    cmp     r12d, GITIDX_PREFIX_COUNT
    jae     .gp_wrap_bad_start
    mov     esi, GITIDX_PREFIX_IDX_LEN
    mov     rdx, [r15]
    mov     rcx, [r15 + 8]
    mov     rdi, rbp
    call    odb_gitidx_prefix_range
    mov     [gi_ref], rax
    mov     [gi_ref + 8], r8
    mov     [gi_ref + 16], r9
    mov     [gi_ref + 24], rdx
    mov     [gi_req], rbp
    mov     qword [gi_req + 8], GITIDX_PREFIX_IDX_LEN
    mov     rax, [r15]
    mov     [gi_req + 16], rax
    mov     rax, [r15 + 8]
    mov     [gi_req + 24], rax
    lea     rax, [gi_res]
    mov     [gi_req + 32], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    odb_gitidx_prefix_range_s
    test    rax, rax
    jnz     .o_gpws_fail
    call    gi_cmp4
    test    eax, eax
    jz      .o_gpws_fail
    OCHECK gpws
    add     r15, 40
    inc     r12d
    jmp     .gp_wrap_case

    ; битые запросы обёртки: нулевые idx, префикс и адрес результата
.gp_wrap_bad_start:
    call    gi_sentinel
    mov     qword [gi_req], 0
    mov     qword [gi_req + 8], GITIDX_PREFIX_IDX_LEN
    lea     rax, [gitidx_prefix_bad_text]
    mov     [gi_req + 16], rax
    mov     rax, GITIDX_PREFIX_BAD_TEXT_LEN
    mov     [gi_req + 24], rax
    lea     rax, [gi_res]
    mov     [gi_req + 32], rax
    lea     rdi, [gi_req]
    call    odb_gitidx_prefix_range_s
    cmp     rax, -1
    jne     .o_gpwsbad1_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_gpwsbad1_fail
    OCHECK gpwsbad1

    lea     rax, [gitidx_prefix_data]
    mov     [gi_req], rax
    mov     qword [gi_req + 8], GITIDX_PREFIX_IDX_LEN
    mov     qword [gi_req + 16], 0
    lea     rax, [gi_res]
    mov     [gi_req + 32], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    odb_gitidx_prefix_range_s
    cmp     rax, -1
    jne     .o_gpwsbad2_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_gpwsbad2_fail
    OCHECK gpwsbad2

    lea     rax, [gitidx_prefix_data]
    mov     [gi_req], rax
    mov     qword [gi_req + 8], GITIDX_PREFIX_IDX_LEN
    lea     rax, [gitidx_prefix_bad_text]
    mov     [gi_req + 16], rax
    mov     qword [gi_req + 32], 0
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    odb_gitidx_prefix_range_s
    cmp     rax, -1
    jne     .o_gpwsbad3_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_gpwsbad3_fail
    OCHECK gpwsbad3

    ; --- pack_read_header_s на векторах заголовков пака ---
    lea     r15, [packread_hdr_table]
    xor     r12d, r12d
.packhdr_wrap_case:
    cmp     r12d, PACKREAD_HDR_COUNT
    jae     .packhdr_wrap_bad_start
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    call    pack_read_header
    mov     [gi_ref], rax
    mov     [gi_ref + 8], rdx
    mov     [gi_ref + 16], rcx
    mov     rax, [r15]
    mov     [gi_req], rax
    mov     eax, [r15 + 8]
    mov     [gi_req + 8], rax
    lea     rax, [gi_res]
    mov     [gi_req + 16], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_read_header_s
    test    rax, rax
    jnz     .o_phw_fail
    call    gi_cmp0
    test    eax, eax
    jz      .o_phw_fail
    cmp     dword [r15 + 12], 1
    jne     .packhdr_wrap_pass
    call    gi_cmp_rest2
    test    eax, eax
    jz      .o_phw_fail
.packhdr_wrap_pass:
    OCHECK phw
    add     r15, 32
    inc     r12d
    jmp     .packhdr_wrap_case

    ; битые запросы pack_read_header_s: нулевой пак и нулевой результат
.packhdr_wrap_bad_start:
    mov     qword [gi_req], 0
    mov     qword [gi_req + 8], 32
    lea     rax, [gi_res]
    mov     [gi_req + 16], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_read_header_s
    cmp     rax, -1
    jne     .o_phwbad1_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_phwbad1_fail
    OCHECK phwbad1

    lea     rax, [packread_hdr_data_0]
    mov     [gi_req], rax
    mov     qword [gi_req + 8], 32
    mov     qword [gi_req + 16], 0
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_read_header_s
    cmp     rax, -1
    jne     .o_phwbad2_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_phwbad2_fail
    OCHECK phwbad2

    ; --- pack_next_header_s на векторах заголовков записей ---
    lea     r15, [packread_rec_table]
    xor     r12d, r12d
.packnext_wrap_case:
    cmp     r12d, PACKREAD_REC_COUNT
    jae     .packnext_real_start
    mov     r10, [r15]                  ; байты заголовка
    mov     [gi_req], r10
    mov     eax, [r15 + 8]
    lea     rax, [r10 + rax]
    mov     [gi_req + 8], rax           ; конец данных
    mov     [gi_req + 16], r10          ; курсор — первый байт
    lea     rax, [gi_res]
    mov     [gi_req + 24], rax
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    add     rsi, rdi
    mov     rdx, rdi
    call    pack_next_header
    mov     [gi_ref], rax
    mov     [gi_ref + 8], r8
    mov     [gi_ref + 16], rcx
    mov     [gi_ref + 24], rdx
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_next_header_s
    test    rax, rax
    jnz     .o_pnhw_fail
    call    gi_cmp0
    test    eax, eax
    jz      .o_pnhw_fail
    cmp     dword [r15 + 12], 1
    jne     .packnext_wrap_pass
    call    gi_cmp_rest3
    test    eax, eax
    jz      .o_pnhw_fail
.packnext_wrap_pass:
    OCHECK pnhw
    add     r15, 32
    inc     r12d
    jmp     .packnext_wrap_case

    ; то же на настоящем паке: все записи первого пака, конец данных —
    ; длина пака без трейлера
.packnext_real_start:
    lea     r15, [packread_pack_table]
    mov     rbp, [r15]                  ; данные пака
    mov     eax, [r15 + 8]
    lea     rax, [rbp + rax - 20]
    mov     [gi_end], rax
    xor     r12d, r12d
.packnext_real_case:
    cmp     r12d, [r15 + 20]
    jae     .packnext_real_bad_start
    mov     ecx, r12d
    imul    rcx, rcx, 40
    add     rcx, [r15 + 32]             ; запись таблицы пака
    mov     eax, [rcx]
    lea     rax, [rbp + rax]
    mov     [gi_cur], rax               ; курсор записи
    mov     rdi, rbp
    mov     rsi, [gi_end]
    mov     rdx, rax
    call    pack_next_header
    mov     [gi_ref], rax
    mov     [gi_ref + 8], r8
    mov     [gi_ref + 16], rcx
    mov     [gi_ref + 24], rdx
    mov     [gi_req], rbp
    mov     rax, [gi_end]
    mov     [gi_req + 8], rax
    mov     rax, [gi_cur]
    mov     [gi_req + 16], rax
    lea     rax, [gi_res]
    mov     [gi_req + 24], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_next_header_s
    test    rax, rax
    jnz     .o_pnhr_fail
    call    gi_cmp4
    test    eax, eax
    jz      .o_pnhr_fail
    OCHECK pnhr
    inc     r12d
    jmp     .packnext_real_case

.packnext_real_bad_start:
    mov     qword [gi_req], 0
    mov     qword [gi_req + 8], 0
    mov     qword [gi_req + 16], 0
    lea     rax, [gi_res]
    mov     [gi_req + 24], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_next_header_s
    cmp     rax, -1
    jne     .o_pnhwbad1_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_pnhwbad1_fail
    OCHECK pnhwbad1

    mov     [gi_req], rbp
    mov     qword [gi_req + 8], 0
    mov     qword [gi_req + 16], 0
    mov     qword [gi_req + 24], 0
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_next_header_s
    cmp     rax, -1
    jne     .o_pnhwbad2_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_pnhwbad2_fail
    OCHECK pnhwbad2

    ; --- pack_read_ofs_s на векторах расстояний OFS_DELTA ---
    lea     r15, [packread_ofs_table]
    xor     r12d, r12d
.packofs_wrap_case:
    cmp     r12d, PACKREAD_OFS_COUNT
    jae     .packofs_wrap_bad_start
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    add     rsi, rdi
    mov     rdx, rdi
    call    pack_read_ofs
    mov     [gi_ref], rax
    mov     [gi_ref + 8], rcx
    mov     [gi_ref + 16], rdx
    mov     r10, [r15]
    mov     [gi_req], r10
    mov     eax, [r15 + 8]
    lea     rax, [r10 + rax]
    mov     [gi_req + 8], rax
    mov     [gi_req + 16], r10
    lea     rax, [gi_res]
    mov     [gi_req + 24], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_read_ofs_s
    test    rax, rax
    jnz     .o_pow_fail
    call    gi_cmp0
    test    eax, eax
    jz      .o_pow_fail
    cmp     dword [r15 + 12], 1
    jne     .packofs_wrap_pass
    call    gi_cmp_rest2
    test    eax, eax
    jz      .o_pow_fail
.packofs_wrap_pass:
    OCHECK pow
    add     r15, 32
    inc     r12d
    jmp     .packofs_wrap_case

.packofs_wrap_bad_start:
    mov     qword [gi_req], 0
    mov     qword [gi_req + 8], 0
    mov     qword [gi_req + 16], 0
    lea     rax, [gi_res]
    mov     [gi_req + 24], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_read_ofs_s
    cmp     rax, -1
    jne     .o_powbad1_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_powbad1_fail
    OCHECK powbad1

    lea     rax, [packread_ofs_data_0]
    mov     [gi_req], rax
    mov     qword [gi_req + 8], 0
    mov     qword [gi_req + 16], 0
    mov     qword [gi_req + 24], 0
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_read_ofs_s
    cmp     rax, -1
    jne     .o_powbad2_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_powbad2_fail
    OCHECK powbad2

    ; --- pack_read_ref_delta_s на векторах SHA базы REF_DELTA ---
    lea     r15, [packread_ref_table]
    xor     r12d, r12d
.packref_wrap_case:
    cmp     r12d, PACKREAD_REF_COUNT
    jae     .packref_wrap_bad_start
    mov     rdi, [r15]
    mov     esi, [r15 + 8]
    add     rsi, rdi
    mov     eax, [r15 + 24]
    lea     rdx, [rdi + rax]
    call    pack_read_ref_delta
    mov     [gi_ref], rax
    mov     [gi_ref + 8], r9
    mov     [gi_ref + 16], rdx
    mov     r10, [r15]
    mov     [gi_req], r10
    mov     eax, [r15 + 8]
    lea     rax, [r10 + rax]
    mov     [gi_req + 8], rax
    mov     eax, [r15 + 24]
    lea     rax, [r10 + rax]
    mov     [gi_req + 16], rax
    lea     rax, [gi_res]
    mov     [gi_req + 24], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_read_ref_delta_s
    test    rax, rax
    jnz     .o_prdw_fail
    call    gi_cmp0
    test    eax, eax
    jz      .o_prdw_fail
    cmp     dword [r15 + 12], 1
    jne     .packref_wrap_pass
    call    gi_cmp_rest2
    test    eax, eax
    jz      .o_prdw_fail
.packref_wrap_pass:
    OCHECK prdw
    add     r15, 32
    inc     r12d
    jmp     .packref_wrap_case

.packref_wrap_bad_start:
    mov     qword [gi_req], 0
    mov     qword [gi_req + 8], 0
    mov     qword [gi_req + 16], 0
    lea     rax, [gi_res]
    mov     [gi_req + 24], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_read_ref_delta_s
    cmp     rax, -1
    jne     .o_prdwbad1_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_prdwbad1_fail
    OCHECK prdwbad1

    lea     rax, [packread_ref_data_0]
    mov     [gi_req], rax
    mov     qword [gi_req + 8], 0
    mov     qword [gi_req + 16], 0
    mov     qword [gi_req + 24], 0
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_read_ref_delta_s
    cmp     rax, -1
    jne     .o_prdwbad2_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_prdwbad2_fail
    OCHECK prdwbad2

    ; --- pack_inflate_entry_s на всех записях обоих паков ---
    ; Поток и граница — из таблицы записей, буфер — inf_outbuf с запасом:
    ; тело влезает, поэтому RAX, конец потока (R9) и inf_err обязаны
    ; совпасть с регистровой функцией.
    lea     r15, [packinflate_pack_table]
    xor     r12d, r12d
.packinf_wrap_pack:
    cmp     r12d, PACKINFLATE_PACK_COUNT
    jae     .packinf_wrap_bad_start
    mov     rbp, [r15]                  ; данные пака
    mov     dword [gi_ent], 0
.packinf_wrap_case:
    mov     ecx, [gi_ent]
    cmp     ecx, [r15 + 12]
    jae     .packinf_wrap_next
    imul    rcx, rcx, 40
    add     rcx, [r15 + 16]
    mov     [gi_cur], rcx
    mov     r11d, [rcx + 12]            ; размер тела из заголовка
    mov     eax, [rcx + 4]              ; граница записи
    lea     rsi, [rbp + rax]
    mov     eax, [rcx]                  ; курсор сжатого потока
    lea     rdx, [rbp + rax]
    lea     rcx, [inf_outbuf]
    mov     r8, r11
    add     r8, 8                       ; запас: тело влезает целиком
    mov     rdi, rbp
    call    pack_inflate_entry
    mov     [gi_ref], rax
    mov     [gi_ref + 8], r9
    movsxd  rax, dword [inf_err]
    mov     [gi_ref + 16], rax
    mov     r10, [gi_cur]
    mov     [gi_req], rbp
    mov     eax, [r10 + 4]
    lea     rax, [rbp + rax]
    mov     [gi_req + 8], rax
    mov     eax, [r10]
    lea     rax, [rbp + rax]
    mov     [gi_req + 16], rax
    lea     rax, [inf_outbuf]
    mov     [gi_req + 24], rax
    mov     eax, [r10 + 12]
    add     rax, 8
    mov     [gi_req + 32], rax
    lea     rax, [gi_res]
    mov     [gi_req + 40], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_inflate_entry_s
    test    rax, rax
    jnz     .o_piew_fail
    call    gi_cmp3
    test    eax, eax
    jz      .o_piew_fail
    OCHECK piew
    inc     dword [gi_ent]
    jmp     .packinf_wrap_case
.packinf_wrap_next:
    add     r15, 32
    inc     r12d
    jmp     .packinf_wrap_pack

.packinf_wrap_bad_start:
    lea     r15, [packinflate_pack_table]
    mov     rbp, [r15]
    mov     qword [gi_req], 0
    mov     qword [gi_req + 8], 0
    mov     qword [gi_req + 16], 0
    lea     rax, [inf_outbuf]
    mov     [gi_req + 24], rax
    mov     qword [gi_req + 32], 16
    lea     rax, [gi_res]
    mov     [gi_req + 40], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_inflate_entry_s
    cmp     rax, -1
    jne     .o_piewbad1_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_piewbad1_fail
    OCHECK piewbad1

    mov     [gi_req], rbp
    mov     qword [gi_req + 8], 0
    mov     qword [gi_req + 16], 0
    mov     qword [gi_req + 24], 0
    mov     qword [gi_req + 32], 16
    lea     rax, [gi_res]
    mov     [gi_req + 40], rax
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_inflate_entry_s
    cmp     rax, -1
    jne     .o_piewbad2_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_piewbad2_fail
    OCHECK piewbad2

    mov     [gi_req], rbp
    mov     qword [gi_req + 8], 0
    mov     qword [gi_req + 16], 0
    lea     rax, [inf_outbuf]
    mov     [gi_req + 24], rax
    mov     qword [gi_req + 32], 16
    mov     qword [gi_req + 40], 0
    call    gi_sentinel
    lea     rdi, [gi_req]
    call    pack_inflate_entry_s
    cmp     rax, -1
    jne     .o_piewbad3_fail
    cmp     qword [gi_res], GI_SENT
    jne     .o_piewbad3_fail
    OCHECK piewbad3
    jmp     finish

; .capi_deref_fill: заполняет запрос odb_resolve_deref по записи
; capi_deref_table в R15; контекст чтения — хранилище тегов в .rodata.
; Меняет rax, rcx, rdx, rsi, rdi.
.capi_deref_fill:
    lea     rax, [capi_deref_idx]
    mov     [capi_req], rax
    mov     qword [capi_req + 8], CAPI_DEREF_STORE_IDX_LEN
    lea     rax, [capi_deref_slots]
    mov     [capi_req + 16], rax
    mov     qword [capi_req + 24], CAPI_DEREF_BITS
    mov     rax, [r15]
    mov     [capi_req + 32], rax
    lea     rax, [capi_buf20]
    mov     [capi_req + 40], rax
    mov     rax, [r15 + 8]
    mov     [capi_req + 48], rax
    lea     rax, [oi_cb_read]
    mov     [capi_req + 56], rax
    lea     rax, [capi_ctx]
    mov     [capi_req + 64], rax
    lea     rax, [capi_body]
    mov     [capi_req + 72], rax
    mov     qword [capi_req + 80], CAPI_TAG_BODY_MAX
    lea     rax, [capi_deref_bin]
    mov     [capi_ctx], rax
    mov     qword [capi_ctx + 8], CAPI_DEREF_STORE_BIN_LEN
    mov     qword [capi_ctx + 16], 0
    ret

; capi_guard_copy: RDI = данные, ESI = длина. RAX = копия вплотную к
; guard-странице (данные кончаются ровно на PROT_NONE). Сохраняет rbx, r12.
capi_guard_copy:
    push    rbx
    push    r12
    push    r13
    mov     rbx, rdi
    mov     r12d, esi
    mov     edi, r12d
    call    guard_map
    mov     rdx, rax
    mov     rdi, rbx
    mov     esi, r12d
    call    pi_copy_in
    pop     r13
    pop     r12
    pop     rbx
    ret

; capi_upper_hex: RDI = 12 hex, RSI = буфер на 12 байт. Заглавные hex.
; Меняет rax, rcx, rdx, rdi, rsi.
capi_upper_hex:
    xor     ecx, ecx
.cuh_loop:
    cmp     ecx, 12
    jae     .cuh_done
    movzx   eax, byte [rdi + rcx]
    cmp     al, 'a'
    jb      .cuh_store
    cmp     al, 'f'
    ja      .cuh_store
    sub     eax, 32
.cuh_store:
    mov     [rsi + rcx], al
    inc     ecx
    jmp     .cuh_loop
.cuh_done:
    ret

; hi_repo_set: RDI = запись репозитория. Индекс и буфер хранилища — в
; hi_cur_idx / hi_cur_idx_len / hi_read_ctx (счётчик вызовов callback'а с нуля).
hi_repo_set:
    mov     rax, [rdi]
    mov     [hi_cur_idx], rax
    mov     rax, [rdi + 8]
    mov     [hi_cur_idx_len], rax
    mov     rax, [rdi + 16]
    mov     [hi_read_ctx], rax
    mov     rax, [rdi + 24]
    mov     [hi_read_ctx + 8], rax
    mov     qword [hi_read_ctx + 16], 0
    ret

; hi_get: RDI = 40 hex, RSI = буфер. RAX = длина тела (отрицательное — отказ).
hi_get:
    mov     [hi_get_req + 16], rdi
    mov     rax, [hi_cur_idx]
    mov     [hi_get_req], rax
    mov     rax, [hi_cur_idx_len]
    mov     [hi_get_req + 8], rax
    lea     rax, [hi_cb_read]
    mov     [hi_get_req + 24], rax
    lea     rax, [hi_read_ctx]
    mov     [hi_get_req + 32], rax
    mov     [hi_get_req + 40], rsi
    mov     qword [hi_get_req + 48], HIST_BODY_MAX
    lea     rdi, [hi_get_req]
    jmp     odb_get

; hi_seen_clear: RDI = таблица, ESI = записей. Запись — 24 байта.
hi_seen_clear:
    mov     ecx, esi
    imul    rcx, rcx, 3             ; 24 байта = 3 qword
    xor     eax, eax
    rep     stosq
    ret

; hi_seen_setup: RDI = таблица, ESI = число бит. Пустая таблица и запрос
; hi_seen_req: каждый обход начинает с чистого множества «уже видели».
hi_seen_setup:
    push    rdi
    push    rsi
    mov     ecx, esi
    mov     eax, 1
    shl     eax, cl                 ; ёмкость 2^n записей
    mov     esi, eax
    call    hi_seen_clear
    pop     rsi
    pop     rdi
    lea     rax, [hi_seen_req]
    mov     [rax], rdi
    mov     [rax + 8], rsi
    ret

; hi_seen_key: RSI = 20 байт SHA. Таблица и число бит — уже в hi_seen_req.
hi_seen_key:
    lea     rdi, [hi_seen_req + 16]
    mov     ecx, 20
    rep     movsb
    lea     rdi, [hi_seen_req]
    jmp     hist_seen

; hi_q_init: RDI = очередь, RSI = вместимость. Пустая очередь и запросы:
; на постановку — очередь в hi_pq_req, на извлечение — очередь, буферы времени
; и SHA в hi_pop_req.
hi_q_init:
    mov     [rdi], rsi
    mov     qword [rdi + 8], 0
    mov     [hi_pq_req], rdi
    mov     [hi_pop_req], rdi
    lea     rax, [hi_time_out]
    mov     [hi_pop_req + 8], rax
    lea     rax, [hi_sha_out]
    mov     [hi_pop_req + 16], rax
    ret

; hi_pq_put: RDI = время, RSI = 20 байт SHA. RAX = ответ hist_pq_push.
hi_pq_put:
    mov     [hi_pq_req + 8], rdi
    mov     rax, [rsi]
    mov     [hi_pq_req + 16], rax
    mov     rax, [rsi + 8]
    mov     [hi_pq_req + 24], rax
    mov     eax, [rsi + 16]
    mov     [hi_pq_req + 32], eax
    lea     rdi, [hi_pq_req]
    jmp     hist_pq_push

; hi_expect_pop: RDI = ожидаемое время, RSI = ожидаемые 20 байт SHA.
; Буферы времени и SHA берутся из запроса hi_pop_req. EAX = 1 — извлекли
; ровно их, 0 — нет.
hi_expect_pop:
    push    rdi
    push    rsi
    lea     rdi, [hi_pop_req]
    call    hist_pq_pop
    pop     rsi
    pop     rdi
    cmp     rax, 1
    jne     .hep_bad
    mov     rdx, [hi_pop_req + 8]
    cmp     [rdx], rdi
    jne     .hep_bad
    mov     rdi, [hi_pop_req + 16]
    mov     edx, 20
    jmp     pi_cmp
.hep_bad:
    xor     eax, eax
    ret

; hi_cb_read: чтение из хранилища в .rodata. RDI = контекст {данные, длина,
; вызовов}, RSI = смещение, RDX = буфер, RCX = длина. RAX = прочитано или -1.
hi_cb_read:
    inc     qword [rdi + 16]
    mov     rax, [rdi + 8]
    mov     r8, rsi
    add     r8, rcx
    jc      .hicr_bad
    cmp     r8, rax
    ja      .hicr_bad               ; за концом хранилища
    mov     r8, [rdi]
    add     r8, rsi
    mov     rax, rcx
    test    rcx, rcx
    jz      .hicr_done
.hicr_copy:
    mov     r9b, [r8]
    mov     [rdx], r9b
    inc     r8
    inc     rdx
    dec     rcx
    jnz     .hicr_copy
.hicr_done:
    ret
.hicr_bad:
    mov     rax, -1
    ret


; oi_load: RDI = путь, RSI = предел. RAX = guard-адрес, RDX = длина файла;
; RAX = 0 — файл не открылся, больше предела или оборвалось чтение.
; Данные ложатся вплотную к guard-странице.
oi_load:
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    mov     r12, rdi
    mov     r13, rsi
    mov     eax, 2                  ; open
    mov     rdi, r12
    xor     esi, esi                ; O_RDONLY
    xor     edx, edx
    syscall
    test    rax, rax
    js      .oil_fail
    mov     rbx, rax                ; fd
    mov     eax, 8                  ; lseek
    mov     edi, ebx
    xor     esi, esi
    mov     edx, 2                  ; SEEK_END
    syscall
    test    rax, rax
    js      .oil_close_fail
    mov     r14, rax                ; размер файла
    cmp     r14, r13
    ja      .oil_close_fail         ; больше предела
    mov     eax, 8
    mov     edi, ebx
    xor     esi, esi
    xor     edx, edx                ; SEEK_SET
    syscall
    test    rax, rax
    js      .oil_close_fail
    mov     rdi, r14
    call    guard_map
    mov     r15, rax                ; guard-страница
    mov     r8, rax
    sub     r8, r14                 ; куда читать
    xor     r9d, r9d                ; прочитано
.oil_read:
    cmp     r9, r14
    jae     .oil_done
    xor     eax, eax                ; read
    mov     edi, ebx
    lea     rsi, [r8 + r9]
    mov     rdx, r14
    sub     rdx, r9
    syscall
    test    rax, rax
    jle     .oil_close_fail         ; файл кончился раньше размера
    add     r9, rax
    jmp     .oil_read
.oil_done:
    mov     eax, 3                  ; close
    mov     edi, ebx
    syscall
    mov     rax, r15
    mov     rdx, r14
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret
.oil_close_fail:
    mov     eax, 3
    mov     edi, ebx
    syscall
.oil_fail:
    xor     eax, eax
    xor     edx, edx
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret

; oi_use_file_idx: odb_get берёт индекс из прочитанного objects.idx.
oi_use_file_idx:
    mov     rax, [oi_idx_guard]
    sub     rax, [oi_idx_len]
    mov     [oi_cur_idx], rax
    mov     rax, [oi_idx_len]
    mov     [oi_cur_idx_len], rax
    ret

; oi_use_sink_idx: odb_get берёт индекс из построенного хранилища.
oi_use_sink_idx:
    mov     rax, [oi_ctx + 24]
    mov     [oi_cur_idx], rax
    mov     rax, [oi_ctx + 32]
    mov     [oi_cur_idx_len], rax
    ret

; oi_ctx_set: RDI = данные, RSI = длина. Контекст чтения, счётчик с нуля.
oi_ctx_set:
    mov     [oi_read_ctx], rdi
    mov     [oi_read_ctx + 8], rsi
    mov     qword [oi_read_ctx + 16], 0
    ret

; oi_bin_ctx: контекст чтения — тело objects.bin с диска.
oi_bin_ctx:
    mov     rax, [oi_bin_guard]
    sub     rax, [oi_bin_len]
    mov     rdi, rax
    mov     rsi, [oi_bin_len]
    jmp     oi_ctx_set

; oi_get_req_fill: RDI = 40 hex, RSI = буфер, RDX = вместимость,
;                  RCX = callback чтения, R8 = контекст. Заполняет запрос.
oi_get_req_fill:
    mov     rax, [oi_cur_idx]
    mov     [oi_get_req], rax
    mov     rax, [oi_cur_idx_len]
    mov     [oi_get_req + 8], rax
    mov     [oi_get_req + 16], rdi
    mov     [oi_get_req + 24], rcx
    mov     [oi_get_req + 32], r8
    mov     [oi_get_req + 40], rsi
    mov     [oi_get_req + 48], rdx
    ret

; oi_put_fill: RDI = запись таблицы, RSI = callback bin, RDX = callback idx,
;              RCX = адрес текущей длины bin, R8 = контекст bin.
oi_put_fill:
    mov     rax, [rdi + 24]         ; тип
    mov     [oi_put_req], rax
    mov     rax, [rdi + 8]          ; тело
    mov     [oi_put_req + 8], rax
    mov     rax, [rdi + 16]         ; длина тела
    mov     [oi_put_req + 16], rax
    mov     [oi_put_req + 24], rsi
    mov     [oi_put_req + 32], r8
    mov     [oi_put_req + 40], rdx
    mov     rax, [oi_line_guard]
    sub     rax, ODBIO_LINE_BUF
    mov     [oi_put_req + 48], rax
    mov     [oi_put_req + 56], rcx
    ret

; oi_cb_read: чтение из буфера хранилища. RDI = контекст {данные, длина,
; вызовов}, RSI = смещение, RDX = буфер, RCX = длина. RAX = прочитано или -1.
oi_cb_read:
    inc     qword [rdi + 16]
    mov     rax, [rdi + 8]
    mov     r8, rsi
    add     r8, rcx
    jc      .oicr_bad
    cmp     r8, rax
    ja      .oicr_bad               ; за концом хранилища
    mov     r8, [rdi]
    add     r8, rsi
    mov     rax, rcx
    test    rcx, rcx
    jz      .oicr_done
.oicr_copy:
    mov     r9b, [r8]
    mov     [rdx], r9b
    inc     r8
    inc     rdx
    dec     rcx
    jnz     .oicr_copy
.oicr_done:
    ret
.oicr_bad:
    mov     rax, -1
    ret

; oi_cb_read_refuse: отказ callback'а чтения (счётчик вызовов ведётся).
oi_cb_read_refuse:
    inc     qword [rdi + 16]
    mov     rax, -1
    ret

; oi_cb_read_short: читает на байт меньше, чем просили.
oi_cb_read_short:
    dec     rcx
    jmp     oi_cb_read

; oi_cb_bin: дописать тело. RDI = контекст {begin, длина, предел; ...},
; RSI = данные, RDX = длина. RAX = смещение записанного или -1.
oi_cb_bin:
    mov     rax, [rdi + 8]          ; смещение = текущая длина
    mov     r8, rax
    add     r8, rdx
    jc      .oicb_bad
    cmp     r8, [rdi + 16]
    ja      .oicb_bad               ; не влезло в буфер у guard-страницы
    mov     r9, [rdi]
    add     r9, rax
    mov     [rdi + 8], r8
    mov     r10, rax
    test    rdx, rdx
    jz      .oicb_done
.oicb_copy:
    mov     al, [rsi]
    mov     [r9], al
    inc     rsi
    inc     r9
    dec     rdx
    jnz     .oicb_copy
.oicb_done:
    mov     rax, r10
    ret
.oicb_bad:
    mov     rax, -1
    ret

; oi_cb_bin_refuse: отказ callback'а записи тела.
oi_cb_bin_refuse:
    mov     rax, -1
    ret

; oi_cb_bin_offset: смещение без записи (строка с 19-значным смещением).
oi_cb_bin_offset:
    mov     rax, [rdi + 8]
    ret

; oi_cb_bin_lie: возвращает смещение на байт больше, чем текущая длина
; (строке индекса нельзя верить); ничего не пишет.
oi_cb_bin_lie:
    mov     rax, [rdi + 8]
    inc     rax
    ret

; oi_cb_idx: дописать строку индекса. RDI = контекст {bin: начало, длина,
; предел; idx: начало, длина, предел}, RSI = строка, RDX = длина. RAX = 0/-1.
; Контекст один на оба callback'а — так в запросе odb_put.
oi_cb_idx:
    mov     rax, [rdi + 32]         ; длина idx
    mov     r8, rax
    add     r8, rdx
    jc      .oici_bad
    cmp     r8, [rdi + 40]
    ja      .oici_bad
    mov     r9, [rdi + 24]
    add     r9, rax
    mov     [rdi + 32], r8
    test    rdx, rdx
    jz      .oici_done
.oici_copy:
    mov     al, [rsi]
    mov     [r9], al
    inc     rsi
    inc     r9
    dec     rdx
    jnz     .oici_copy
.oici_done:
    xor     eax, eax
    ret
.oici_bad:
    mov     rax, -1
    ret

; oi_cb_idx_refuse: отказ callback'а строки индекса.
oi_cb_idx_refuse:
    mov     rax, -1
    ret

; inf_rt_check: RDI = исходные байты, EDX = ожидаемая длина, R9 = полученная.
; EAX = 0 — содержимое inf_outbuf совпало, 1 — нет. Меняет rax, rcx, r8, r10.
inf_rt_check:
    cmp     r9, rdx
    jne     .irc_bad
    lea     r10, [inf_outbuf]
    xor     ecx, ecx
.irc_cmp:
    cmp     ecx, edx
    jae     .irc_good
    movzx   r8d, byte [r10 + rcx]
    movzx   eax, byte [rdi + rcx]
    cmp     r8d, eax
    jne     .irc_bad
    inc     ecx
    jmp     .irc_cmp
.irc_good:
    xor     eax, eax
    ret
.irc_bad:
    mov     eax, 1
    ret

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

; check_match: RDI = A, RSI = B, EDX = предел, ECX = ожидание.
; Ставит точку/F; callee-saved регистры харнесса не трогает.
check_match:
    push    rcx
    call    delta_match_len
    pop     rcx
    cmp     eax, ecx
    jne     .cm_fail
    mov     byte [rbx + r13], '.'
    jmp     .cm_adv
.cm_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.cm_adv:
    inc     r13d
    ret

; check_insert: RDI = источник, ESI = счётчик 1..127, RDX = буфер.
; Проверяет RAX = 1 + счётчик, байт-счётчик и сами байты; ставит точку/F.
; Меняет rax, rcx, rdi, rsi, rdx; сохраняет rbx, rbp, r12-r15.
check_insert:
    push    rbp
    push    r12
    push    r15
    mov     rbp, rdi
    mov     r12d, esi
    mov     r15, rdx
    mov     edi, r12d
    mov     rsi, rbp
    mov     rdx, r15
    call    delta_insert_instr
    mov     r10d, r12d
    inc     r10d
    cmp     eax, r10d
    jne     .ci_fail
    cmp     byte [r15], r12b
    jne     .ci_fail
    xor     ecx, ecx
.ci_cmp:
    cmp     ecx, r12d
    jae     .ci_ok
    mov     al, [rbp + rcx]
    cmp     al, [r15 + rcx + 1]
    jne     .ci_fail
    inc     ecx
    jmp     .ci_cmp
.ci_ok:
    mov     byte [rbx + r13], '.'
    jmp     .ci_adv
.ci_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.ci_adv:
    inc     r13d
    pop     r15
    pop     r12
    pop     rbp
    ret

; guard_map: RDI = сколько байт данных нужно. RAX = адрес первого байта за
; данными (guard-страница PROT_NONE); данные — ниже него, до страницы вниз.
; При сбое mmap возвращается запасной .bss-буфер без защиты: коды проверок
; продолжают проверяться, падение за границей — нет.
guard_map:
    push    rbx
    push    r12
    mov     rbx, rdi
    add     rbx, 4095
    shr     rbx, 12                 ; страниц под данные
    lea     rsi, [rbx + 1]
    shl     rsi, 12                 ; всего страниц, вместе с guard
    xor     edi, edi
    mov     edx, 3                  ; PROT_READ | PROT_WRITE
    mov     r10d, 0x22              ; MAP_PRIVATE | MAP_ANONYMOUS
    mov     r8, -1
    xor     r9d, r9d
    mov     eax, 9                  ; mmap
    syscall
    test    rax, rax
    js      .gm_fallback
    mov     r12, rax
    shl     rbx, 12
    lea     rdi, [r12 + rbx]        ; guard-страница
    mov     rsi, 4096
    xor     edx, edx                ; PROT_NONE
    mov     eax, 10                 ; mprotect (сбой оставляет страницу RW)
    syscall
    lea     rax, [r12 + rbx]
    pop     r12
    pop     rbx
    ret
.gm_fallback:
    ; mmap не удался: отдельные области без защиты (запас 4 КБ на вылет),
    ; размер области — самая большая из всех разделов (vectors.py)
    mov     eax, [pi_fb_used]
    inc     dword [pi_fb_used]
    imul    rax, rax, GUARD_FALLBACK_REGION
    lea     rdx, [pi_fallback]
    add     rax, rdx
    add     rax, GUARD_FALLBACK_REGION
    pop     r12
    pop     rbx
    ret

; pi_copy_in: RDI = источник, ESI = длина, RDX = адрес guard.
; RAX = начало копии: данные кончаются ровно на guard-странице.
; Меняет rax, rcx, rdi, rsi.
pi_copy_in:
    mov     ecx, esi                ; длина
    mov     rax, rdx
    sub     rax, rcx                ; копия — вплотную к guard-странице
    mov     rsi, rdi
    mov     rdi, rax
    rep movsb
    ret

; pi_cmp: RDI = A, RSI = B, EDX = длина. EAX = 1, если байты совпали.
; Меняет rax, rcx, r8.
pi_cmp:
    xor     eax, eax
    xor     ecx, ecx
.pc_loop:
    cmp     ecx, edx
    jae     .pc_ok
    mov     r8b, [rdi + rcx]
    cmp     r8b, [rsi + rcx]
    jne     .pc_done
    inc     ecx
    jmp     .pc_loop
.pc_ok:
    mov     eax, 1
.pc_done:
    ret


; gi_find_at: RBP = байты .idx пака, EDI = длина idx, R15 = запись таблицы
; gitidx_query_table. EAX = 0 — ответ odb_gitidx_find совпал с ожиданием
; (код, флаг большой таблицы, смещение), 1 — нет.
; Меняет rax, rcx, rdx, rsi, rdi, r8-r11; callee-saved не трогает.
gi_find_at:
    mov     rsi, rdi                ; длина idx
    mov     rdx, [r15]              ; 20 байт ключа
    mov     rdi, rbp                ; байты idx
    call    odb_gitidx_find
    cmp     dword [r15 + 8], 1
    je      .gfa_want
    cmp     dword [r15 + 8], 0
    je      .gfa_absent
    cmp     rax, -1                 ; ожидался отказ
    jne     .gfa_bad
    xor     eax, eax
    ret
.gfa_absent:
    test    rax, rax                ; ожидалось «ключа нет»
    jnz     .gfa_bad
    xor     eax, eax
    ret
.gfa_want:
    cmp     rax, 1
    jne     .gfa_bad
    mov     r10d, [r15 + 12]        ; ожидаемый флаг большой таблицы
    cmp     r9d, r10d
    jne     .gfa_bad
    mov     r10, [r15 + 16]         ; ожидаемое смещение в .pack
    cmp     r8, r10
    jne     .gfa_bad
    xor     eax, eax
    ret
.gfa_bad:
    mov     eax, 1
    ret

; gp_range_at: RBP = байты .idx пака, EDI = длина idx, R15 = запись таблицы
; gitidx_prefix_table (40 байт: текст префикса, его длина, код, номер первого
; имени, номер за последним). EAX = 0 — ответ odb_gitidx_prefix_range совпал с
; ожиданием (код, первое имя, за последним и число совпадений = R9 - R8),
; 1 — нет. Меняет rax, rcx, rdx, rsi, rdi, r8-r11; callee-saved не трогает.
gp_range_at:
    mov     rsi, rdi                ; длина idx
    mov     rdi, rbp                ; байты idx
    mov     rdx, [r15]              ; текст префикса
    mov     rcx, [r15 + 8]          ; длина префикса
    call    odb_gitidx_prefix_range
    cmp     rax, [r15 + 16]         ; код: 1 / 0 / -1
    jne     .gpr_bad
    cmp     r8, [r15 + 24]          ; номер первого совпадающего имени
    jne     .gpr_bad
    cmp     r9, [r15 + 32]          ; номер за последним
    jne     .gpr_bad
    mov     r10, r9
    sub     r10, r8
    cmp     rdx, r10                ; RDX = число совпадений
    jne     .gpr_bad
    xor     eax, eax
    ret
.gpr_bad:
    mov     eax, 1
    ret

; gi_sentinel: заполняет структуру результата обёртки мусором (4 поля).
gi_sentinel:
    mov     rax, GI_SENT
    mov     [gi_res], rax
    mov     [gi_res + 8], rax
    mov     [gi_res + 16], rax
    mov     [gi_res + 24], rax
    ret

; gi_cmp0: EAX = 1, если поле 0 структуры равно эталону.
gi_cmp0:
    xor     eax, eax
    mov     r10, [gi_res]
    cmp     r10, [gi_ref]
    jne     .gc0_done
    mov     eax, 1
.gc0_done:
    ret

; gi_cmp3: EAX = 1, если поля 0, 8 и 16 структуры равны эталону.
gi_cmp3:
    call    gi_cmp0
    test    eax, eax
    jz      .gc3_done
    call    gi_cmp_rest2
.gc3_done:
    ret

; gi_cmp_rest2: EAX = 1, если поля 8 и 16 структуры равны эталону.
gi_cmp_rest2:
    xor     eax, eax
    mov     r10, [gi_res + 8]
    cmp     r10, [gi_ref + 8]
    jne     .gcr2_done
    mov     r10, [gi_res + 16]
    cmp     r10, [gi_ref + 16]
    jne     .gcr2_done
    mov     eax, 1
.gcr2_done:
    ret

; gi_cmp_rest3: EAX = 1, если поля 8, 16 и 24 структуры равны эталону.
gi_cmp_rest3:
    call    gi_cmp_rest2
    test    eax, eax
    jz      .gcr3_done
    xor     eax, eax
    mov     r10, [gi_res + 24]
    cmp     r10, [gi_ref + 24]
    jne     .gcr3_done
    mov     eax, 1
.gcr3_done:
    ret

; gi_cmp4: EAX = 1, если все четыре поля структуры равны эталону.
gi_cmp4:
    call    gi_cmp3
    test    eax, eax
    jz      .gc4_done
    xor     eax, eax
    mov     r10, [gi_res + 24]
    cmp     r10, [gi_ref + 24]
    jne     .gc4_done
    mov     eax, 1
.gc4_done:
    ret

; pi_save: RDI = тело, ESI = длина. Копирует в арену и запоминает тело под
; номером записи pi_idx: по нему цепочка дельт берёт тело базы.
; Меняет rax, rcx, rdx, rsi, rdi, r9, r10, r11.
pi_save:
    mov     eax, [pi_idx]
    mov     r11, [pi_used]
    lea     r9, [pi_arena]
    add     r9, r11                 ; место в арене
    lea     r10, [pi_ptr]
    mov     [r10 + rax * 8], r9
    mov     ecx, esi
    mov     [pi_len + rax * 8], rcx
    add     r11, rcx
    mov     [pi_used], r11
    mov     rsi, rdi
    mov     rdi, r9
    rep movsb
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

; Модели дельт двух пар таблицы delta_table (tools/vectors.py:delta_model).
; Пара 0: «hello world, git!» -> varint(18) varint(18) copy(0, 18).
; Пара 1: база «0123456789», цель пустая -> varint(10) varint(0), инструкций нет.
delta_gen_model_a: db 0x12, 0x12, 0x90, 0x12
delta_gen_model_b: db 0x0A, 0x00

; check_chain: RDI = база данных, RSI = конец данных (абсолютная позиция),
; RDX = позиция кандидата, RCX = позиция поиска. Ожидания — в cf_exp_len и
; cf_exp_dist. Вставляет кандидата, ищет совпадение и ставит точку/F.
; Сохраняет rbx, rbp, r12-r15 (r13/r14 — счётчики харнесса).
check_chain:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    mov     rbx, rdi                ; база для hash_at/chain_find
    mov     r12, rsi                ; конец данных
    mov     r13, rdx                ; кандидат
    mov     r14, rcx                ; позиция поиска
    call    chain_reset
    mov     rdi, r13
    call    chain_insert
    mov     rbp, r12
    mov     rdi, r14
    call    chain_find
    mov     dword [cf_ok], 0
    mov     eax, [best_len]
    cmp     eax, [cf_exp_len]
    jne     .cfc_adv
    mov     eax, [best_dist]
    cmp     eax, [cf_exp_dist]
    jne     .cfc_adv
    mov     dword [cf_ok], 1
.cfc_adv:
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    cmp     dword [cf_ok], 1
    jne     .cfc_fail
    mov     byte [rbx + r13], '.'
    jmp     .cfc_done
.cfc_fail:
    mov     byte [rbx + r13], 'F'
    inc     r14d
.cfc_done:
    inc     r13d
    ret

