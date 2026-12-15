; inflate: разжатие потоков zlib (RFC 1950/1951).
; Поддержаны блоки «как есть» (BTYPE=00), фиксированные (BTYPE=01) и
; динамические (BTYPE=10).
;
; Контракты (docs/CONTRACT.md):
;   inflate:        RDI = сжатый поток, RSI = длина потока, RDX = буфер вывода.
;                   RAX = число записанных байт; -1 при ошибке формата,
;                   код ошибки остаётся в переменной inf_err.
;   inflate_lim:    то же, плюс RCX = вместимость буфера вывода.
;                   RAX = число байт; -1 — ошибка формата (код в inf_err);
;                   -2 — вывод не влез в вместимость (перед записью за
;                   границу проверяется inf_out_end, inf_err = 9).
;                   R9 = адрес первого байта за zlib-потоком: за трейлером
;                   в буфере могут идти чужие байты (следующая запись пака),
;                   они не читаются. inflate возвращает R9 тем же общим
;                   телом; на старый контракт inflate это не влияет.
;   get_bits:       ESI = число бит (1..31) -> EAX = биты, младший бит первым.
;                   Меняет rax, rcx, rdx, rsi, r8.
;   huff_decode:    RDI = счётчики длин (dword на длину, 16 штук),
;                   RSI = символы в каноническом порядке -> EAX = символ.
;                   Меняет rax, rcx, rdx, rsi, rdi, r8-r11.
;   inf_fixed_tables: строит таблицы фиксированного блока в .bss.
;   inf_dynamic_tables: читает заголовок динамического блока (HLIT, HDIST,
;                   HCLEN, алфавит кодов длин, длины) и строит таблицы
;                   литералов/длин и расстояний в .bss.
;   inf_stored:     разжимает блок BTYPE=00 от текущей битовой позиции;
;                   данные копируются куском (rep movsq и хвост rep movsb),
;                   а не побайтово (срез 25а).
;   inf_copy_match: EDI = длина, ESI = расстояние; копирование с перекрытием:
;                   по 8 байт при расстоянии не меньше 8, иначе побайтово.
;   inf_fast_build: RDI = счётчики длин (16 dword, индексы 1..15),
;                   RSI = символы (dword, канонический порядок),
;                   RDX = таблица 512 записей по 4 байта (срез 47): биты
;                   0..8 — символ, 9..12 — длина кода, 13..27 — база,
;                   28..31 — добавочные биты; база и добавка берутся из
;                   таблицы метаданных inf_meta (её ставит inflate; у прямых
;                   вызовов харнесса она нулевая). Длина кода 0 — запись
;                   свободна (код длиннее 9 бит или символов 286/287 нет).
;                   RAX = 1; 0 — счётчики переполняют Крафта (таблица
;                   обнуляется, все коды уходят в медленный путь).
;   inf_fast_decode: RDI = таблица, RSI = символы, RDX = счётчики длин.
;                   В горячем цикле символов его тело встроено (срез 25а, с
;                   среза 47 горячий цикл разбирает символ и совпадение сам):
;                   состояние битового входа и указатели вывода и входа живут
;                   в регистрах, а inf_fast_decode зовётся только на медленном
;                   пути (хвост короче 9 бит, исчерпанный вход, код длиннее
;                   9 бит).
;                   Один просмотр таблицы после просмотра до 9 бит без
;                   расхода; код длиннее 9 бит и хвост короче 9 бит — прежний
;                   канонический huff_decode с НЕизрасходованными битами.
;                   RAX = символ; -1 — код не найден (inf_err = 5) или вход
;                   исчерпан (inf_err = 4).
;   inf_peek:       RAX = до 9 бит потока (младший бит первым), ECX = сколько
;                   их реально есть; биты не расходуются, за inf_in_end не
;                   читается.
;   inf_skip:       ESI = сколько бит израсходовать (догружает байты из входа;
;                   при исчерпании ставит inf_err = 4 и тратит остаток).
;
; Состояние лежит в .bss: inf_in, inf_in_end, inf_acc, inf_cnt, inf_out,
; inf_out_start, inf_out_end, inf_err. Биты читаются младшим первым; коды
; Хаффмана собираются старшим битом первым, как требует DEFLATE.
;
; inf_in, inf_in_end, inf_acc, inf_cnt — состояние битового входа; оно
; экспортировано, чтобы харнесс мог задать поток и сверить израсходованные
; биты (8 * загруженных байт - остаток в inf_cnt) у двух декодеров.
; Инвариант: биты выше inf_cnt в inf_acc нулевые, поэтому inf_peek и inf_skip
; догружают байты сдвигом на inf_cnt и логическим ИЛИ. Значение inf_cnt после
; просмотра может быть больше 8 (до 16).
; inf_out (адрес первого свободного байта вывода) экспортирован срезом 25а: по
; нему обёртка inflate_head_s (src/capi.asm) отдаёт ФАКТИЧЕСКИ дописанное —
; предел проверяется до записи, поэтому при -2 в буфере может лежать меньше
; байт, чем вместимость.
;
; Коды ошибок inf_err (срез 50: коды разведены по zlib 1.3.1, чтобы текст
; fsk_zlib_msg совпал с текстом zlib на порче потока, а 44-й случай матрицы
; стенда 50 стал дословным):
;   1 — заголовок zlib (zlib различает incorrect header check, unknown
;       compression method, invalid window size, unknown header flags set —
;       здесь они одним кодом),
;   2 — BTYPE=3 (invalid block type),
;   3 — NLEN не равен ~LEN (invalid stored block lengths),
;   4 — вход исчерпан (у zlib на этом текста нет),
;   5 — неверный код Хаффмана сам по себе: huff_decode не нашёл код за 15
;       бит, прогон загоняет его в 5. Вызывающие уточняют код до 11/15/16
;       по месту разбора (см. .if_sym_slow, .if_match_dist, .idt_len_loop),
;   6 — расстояние дальше начала вывода (invalid distance too far back),
;   7 — не совпал Adler-32 (incorrect data check),
;   8 — заголовок динамического блока: HLIT > 29 или HDIST > 30 (too many
;       length or distance symbols),
;   9 — вывод не влез в предел inflate_lim (возврат -2),
;   10 — повтор длины за пределы набора или без предыдущей длины (invalid
;       bit length repeat),
;   11 — набор кодов длин неполон или переполнен (invalid code lengths set:
;       inflate_table(CODES) у zlib),
;   12 — набор длин литералов/длин неполон или переполнен (invalid
;       literal/lengths set: inflate_table(LENS)),
;   13 — набор расстояний неполон или переполнен (invalid distances set:
;       inflate_table(DISTS)),
;   14 — в наборе литералов/длин нет кода конца блока (invalid code --
;       missing end-of-block),
;   15 — неверный код литерала/длины при разборе символов (invalid
;       literal/length code; сюда же символы 286/287 фиксированного блока),
;   16 — неверный код расстояния при разборе символов (invalid distance
;       code).
; Проверки 10..14 — те же, что делает zlib в inflate.c: полнота набора длин
; по Крафту (переполнение — отказ; неполный набор — отказ, кроме набора
; расстояний и литералов/длин с единственной длиной 1, как в inflate_table:
; там неполнота допустима только при max == 1) — стоят там же, где zlib их
; делает: при сборке таблиц динамического блока (inf_dyn_kraft), до разбора
; символов. Момент исчерпания входа и побитовое поведение побитово прежние.
;
; Предел вывода: inf_out_end — адрес первого байта за буфером (вывод пишется
; только по адресам ниже него). inflate ставит inf_out_end = -1, то есть
; предела нет; inflate_lim — RDX + RCX. Проверка стоит в каждой из трёх точек
; записи (литерал, совпадение, блок BTYPE=00) и срабатывает до записи за
; границу буфера. Тело у inflate и inflate_lim общее (метка inflate_body):
; входы различаются только установкой inf_out_end.

default rel

global inflate
global inflate_end
global inflate_lim
global inflate_lim_end
global get_bits
global get_bits_end
global huff_decode
global huff_decode_end
global inf_fixed_tables
global inf_fixed_tables_end
global inf_dynamic_tables
global inf_dynamic_tables_end
global inf_stored
global inf_stored_end
global inf_copy_match
global inf_copy_match_end
global inf_fast_build
global inf_fast_build_end
global inf_fast_decode
global inf_fast_decode_end
global inf_peek
global inf_peek_end
global inf_skip
global inf_skip_end
global inf_err
global inf_in
global inf_in_end
global inf_acc
global inf_cnt
global inf_out
global inf_out_start
global inf_out_end
global inf_meta

extern adler32_update
extern len_base
extern len_extra
extern dist_base
extern dist_extra

section .bss
align 64
; Быстрые таблицы разбора кодов (срез 19): 512 записей по 4 байта на
; литералы/длины и на расстояния. Стоят в начале .bss — так они выровнены
; на 64 байта. Перестраиваются после inf_fixed_tables/inf_dynamic_tables.
inf_fast_lit:   resd 512
inf_fast_dist:  resd 512
inf_in:         resq 1
inf_in_end:     resq 1
inf_acc:        resq 1
inf_cnt:        resq 1
inf_out:        resq 1
inf_out_start:  resq 1
inf_out_end:    resq 1
inf_err:        resd 1
; Указатель на метаданные символов текущей сборки быстрой таблицы: его
; ставит inflate; 0 (до первого inflate) — нулевые метаданные.
inf_meta:       resq 1
inf_final:      resd 1
inf_lit_counts: resd 16
inf_dist_counts: resd 16
inf_lit_sym:    resd 288
inf_dist_sym:   resd 30
inf_lens:       resb 288
inf_dyn_lens:   resb 320
inf_idx:        resd 17
inf_cl_counts:  resd 16
inf_cl_sym:     resd 19
inf_cl_lens:    resb 19
; Быстрая таблица алфавита кодов длин (срез 47): по ней разбираются длины
; литералов и расстояний — вместо канонического huff_decode по биту.
inf_cl_fast:    resd 512
inf_ncl:        resd 1
fx_len:         resd 1

; Порядок полей алфавита кодов длин (RFC 1951, раздел 3.2.7).
section .rodata align=16
inf_cl_order:
    db 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15

; Обращение восьми бит: inf_rev8[i] — байт i старшим битом вперёд. Биты в
; inf_acc лежат младшим первым, поэтому просмотренных 9 бит дают код в
; обратном порядке; inf_fast_build обращает код при раскладке в таблицу
; (rev9(v) = (rev8(v & 0xFF) << 1) | (v >> 8)), и в горячем пути обращения нет.
align 16
inf_rev8:
%assign inf_rev_i 0
%rep 256
  %assign inf_rev_v inf_rev_i
  %assign inf_rev_r 0
  %rep 8
    %assign inf_rev_r inf_rev_r * 2 + (inf_rev_v & 1)
    %assign inf_rev_v inf_rev_v / 2
  %endrep
  db inf_rev_r
  %assign inf_rev_i inf_rev_i + 1
%endrep

; Таблицы фиксированного блока (срез 47): длины 0..287, счётчики длин, их
; начальные индексы (в том виде, какой оставлял прежний код после
; раскладки), символы канонического порядка и тридцать расстояний. Сверены
; с дампом прежнего inf_fixed_tables пробой build/minigit-47/cmp_fixed.py
; (build/minigit-47/old_fixed_tables.txt).
align 16
fx_lens:
    db 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8
    db 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8
    db 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8
    db 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8
    db 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8
    db 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8
    db 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8
    db 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8
    db 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8
    db 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9
    db 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9
    db 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9
    db 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9
    db 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9
    db 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9
    db 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9
    db 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7
    db 7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8
align 16
fx_lit_counts:
    dd 0, 0, 0, 0, 0, 0, 0, 24
    dd 152, 112, 0, 0, 0, 0, 0, 0
align 16
fx_idx:
    dd 0, 0, 0, 0, 0, 0, 0, 24
    dd 176, 288, 288, 288, 288, 288, 288, 288
    dd 288
align 16
fx_lit_sym:
    dd 256, 257, 258, 259, 260, 261, 262, 263, 264, 265, 266, 267
    dd 268, 269, 270, 271, 272, 273, 274, 275, 276, 277, 278, 279
    dd 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11
    dd 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23
    dd 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35
    dd 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47
    dd 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59
    dd 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71
    dd 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83
    dd 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95
    dd 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107
    dd 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119
    dd 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131
    dd 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143
    dd 280, 281, 282, 283, 284, 285, 286, 287, 144, 145, 146, 147
    dd 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159
    dd 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171
    dd 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183
    dd 184, 185, 186, 187, 188, 189, 190, 191, 192, 193, 194, 195
    dd 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207
    dd 208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218, 219
    dd 220, 221, 222, 223, 224, 225, 226, 227, 228, 229, 230, 231
    dd 232, 233, 234, 235, 236, 237, 238, 239, 240, 241, 242, 243
    dd 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255
align 16
fx_dist_counts:
    dd 0, 0, 0, 0, 0, 30, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
align 16
fx_dist_sym:
    dd 0, 1, 2, 3, 4, 5, 6, 7, 8, 9
    dd 10, 11, 12, 13, 14, 15, 16, 17, 18, 19
    dd 20, 21, 22, 23, 24, 25, 26, 27, 28, 29
; Метаданные символов быстрой таблицы (срез 47): слово на символ —
; (база << 13) | (добавка << 28). База и добавочные биты длины для
; символов 257..285 и расстояния для 0..29 (RFC 1951, 3.2.5); значения те
; же, что у len_base/len_extra/dist_base/dist_extra из deflate.asm, и
; сверены с ними пробой build/minigit-47/genmeta.py (побайтно).
align 16
inf_lit_meta:
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 0, 0, 0, 0, 0, 0, 0
    dd 0, 24576, 32768, 40960, 49152, 57344, 65536, 73728
    dd 81920, 268525568, 268541952, 268558336, 268574720, 537026560, 537059328, 537092096
    dd 537124864, 805593088, 805658624, 805724160, 805789696, 1074290688, 1074421760, 1074552832
    dd 1074683904, 1343250432, 1343512576, 1343774720, 1344036864, 2113536, 0, 0
align 16
inf_dist_meta:
    dd 8192, 16384, 24576, 32768, 268476416, 268492800, 536944640, 536977408
    dd 805445632, 805511168, 1074012160, 1074143232, 1342709760, 1342971904, 1611669504, 1612193792
    dd 1881153536, 1882202112, 2151686144, 2153783296, 2424315904, 2428510208, 2701139968, 2709528576
    dd 2986352640, 3003129856, 3288342528, 3321896960, 3623886848, 3690995712
; Нулевые метаданные: их получают прямые вызовы inf_fast_build (харнесс),
; когда inf_meta ещё не поставлен.
align 4
inf_zero_meta:
    times 288 dd 0

section .text align=16

; Читает ESI бит из потока: EAX = значение, младший бит первым.
; Быстрый путь (срез 25а): если в аккумуляторе уже лежит не меньше ESI бит,
; значение снимается двумя сдвигами, без цикла по биту. Это путь всех «лишних»
; бит длин и расстояний и полей заголовка динамического блока — в профиле
; cat-file --batch петля по биту занимала 13 процентов времени.
; Медленный путь (бит не хватает) — прежний цикл с догрузкой байтов.
get_bits:
    xor     eax, eax
    mov     ecx, esi
    cmp     [inf_cnt], rcx
    jb      .gb_slow
    mov     rax, [inf_acc]
    mov     rdx, rax
    shr     rdx, cl                 ; аккумулятор без снятых бит
    mov     [inf_acc], rdx
    shl     rdx, cl
    sub     rax, rdx                ; снятые биты = младшие ESI бит
    sub     [inf_cnt], rcx
    ret
.gb_slow:
    xor     r8d, r8d
.gb_loop:
    test    esi, esi
    jz      .gb_done
    cmp     qword [inf_cnt], 0
    jne     .gb_have
    mov     rdx, [inf_in]
    cmp     rdx, [inf_in_end]
    jae     .gb_short
    movzx   ecx, byte [rdx]
    inc     rdx
    mov     [inf_in], rdx
    mov     [inf_acc], rcx
    mov     qword [inf_cnt], 8
    jmp     .gb_have
.gb_short:
    mov     dword [inf_err], 4
.gb_have:
    mov     rdx, [inf_acc]
    and     rdx, 1
    mov     rcx, r8
    shl     rdx, cl
    or      rax, rdx
    shr     qword [inf_acc], 1
    dec     qword [inf_cnt]
    inc     r8d
    dec     esi
    jmp     .gb_loop
.gb_done:
    ret
get_bits_end:

; Каноническое декодирование по счётчикам длин: бит за битом, как в puff.
huff_decode:
    push    r12
    xor     r12d, r12d               ; код
    xor     r9d, r9d                 ; первый код этой длины
    xor     r10d, r10d               ; индекс в массиве символов
    mov     r11d, 1                  ; длина
.hd_loop:
    cmp     dword [inf_err], 0
    jne     .hd_err
    push    rdi
    push    rsi
    mov     esi, 1
    call    get_bits
    pop     rsi
    pop     rdi
    shl     r12d, 1
    or      r12d, eax
    mov     eax, [rdi + r11 * 4]
    mov     ecx, r12d
    sub     ecx, r9d
    cmp     ecx, eax
    jb      .hd_found
    add     r10d, eax
    add     r9d, eax
    shl     r9d, 1
    inc     r11d
    cmp     r11d, 15
    jbe     .hd_loop
    mov     dword [inf_err], 5
.hd_err:
    xor     eax, eax
    pop     r12
    ret
.hd_found:
    mov     eax, r10d
    add     eax, ecx
    mov     eax, [rsi + rax * 4]
    pop     r12
    ret
huff_decode_end:

; --- Быстрая таблица разбора кодов (срез 19) ---
;
; Один просмотр таблицы вместо канонического цикла «до 15 итераций»:
; inf_fast_build раскладывает канонические коды в таблицу 512 записей по
; 4 байта (по записи на каждое 9-битное значение), inf_fast_decode берёт
; 9 бит без расхода и по записи узнаёт символ и длину кода.

; inf_peek: RAX = до 9 бит потока (младший бит первым), ECX = сколько их
; реально есть (0..9). Биты не расходуются; за inf_in_end не читается.
; Меняет rax, rcx, rdx, r8.
inf_peek:
    mov     r8d, 9
.pk_fill:
    cmp     qword [inf_cnt], 9
    jae     .pk_have
    mov     rdx, [inf_in]
    cmp     rdx, [inf_in_end]
    jae     .pk_have
    movzx   eax, byte [rdx]
    inc     rdx
    mov     [inf_in], rdx
    mov     rcx, [inf_cnt]
    shl     rax, cl
    or      [inf_acc], rax
    add     qword [inf_cnt], 8
    jmp     .pk_fill
.pk_have:
    mov     rax, [inf_acc]
    and     rax, 0x1FF
    mov     rcx, [inf_cnt]
    cmp     rcx, 9
    jb      .pk_ret
    mov     ecx, r8d
.pk_ret:
    ret
inf_peek_end:

; inf_skip: израсходовать ESI бит; при исчерпании входа inf_err = 4, и
; тратится столько, сколько осталось.
; Меняет rax, rcx, rdx, rsi, r8.
inf_skip:
    mov     r8d, esi
.sk_fill:
    cmp     qword [inf_cnt], r8
    jae     .sk_take
    mov     rdx, [inf_in]
    cmp     rdx, [inf_in_end]
    jae     .sk_short
    movzx   eax, byte [rdx]
    inc     rdx
    mov     [inf_in], rdx
    mov     rcx, [inf_cnt]
    shl     rax, cl
    or      [inf_acc], rax
    add     qword [inf_cnt], 8
    jmp     .sk_fill
.sk_short:
    mov     dword [inf_err], 4
.sk_take:
    mov     rcx, r8
    cmp     qword [inf_cnt], rcx
    jae     .sk_shift
    mov     rcx, [inf_cnt]
.sk_shift:
    shr     qword [inf_acc], cl
    sub     qword [inf_cnt], rcx
    ret
inf_skip_end:

; inf_fast_build: RDI = счётчики длин (16 dword, индексы 1..15),
; RSI = символы в каноническом порядке (dword), RDX = таблица (512 dword).
; Запись: младшие 16 бит — символ, биты 16..23 — длина кода L, остальное 0.
; Таблица индексируется 9 просмотренными битами, а они лежат в inf_acc младшим
; битом первым: код в девятибитном значении s идёт обратным порядком, поэтому
; код длины L < 9 занимает записи s = reverse_L(code) + t * (1 << L) — блок с
; шагом 1 << L. Это и есть rev9(code << (9-L)) из контракта среза, записанный
; так, как биты реально читаются. При L > 9 записи не заполняются (длина 0 —
; медленный путь).
; RAX = 1; 0 — счётчики переполняют Крафта (таблица обнуляется целиком).
; Меняет rax, rcx, rdx, rsi, rdi, r8-r11.
inf_fast_build:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    mov     r12, rdi                ; счётчики длин
    mov     r13, rsi                ; символы
    mov     r14, rdx                ; таблица
    mov     rbp, [inf_meta]         ; метаданные символов
    test    rbp, rbp
    lea     rax, [inf_zero_meta]    ; ноль — нулевые метаданные
    cmovz   rbp, rax
    mov     rdi, r14
    xor     eax, eax
    mov     ecx, 512
    rep     stosd                   ; незанятые записи остаются с длиной 0
    xor     r15d, r15d              ; канонический код
    xor     r8d, r8d                ; индекс в массиве символов
    mov     r9d, 1                  ; длина кода
.fb_len:
    mov     r10d, [r12 + r9 * 4]    ; сколько кодов этой длины
    mov     ecx, r9d
    mov     r11, 1
    shl     r11, cl                 ; предел Крафта: 1 << длина
    mov     rax, r15
    add     rax, r10
    cmp     rax, r11
    ja      .fb_overflow
    test    r10d, r10d
    jz      .fb_next_len
.fb_sym:
    mov     edi, [r13 + r8 * 4]    ; символ
    cmp     edi, 286                ; символов 286/287 в DEFLATE нет
    jae     .fb_long                ; запись для них не кладётся
    cmp     r9d, 9
    ja      .fb_long
    mov     rax, r15                ; код
    and     eax, 0xFF
    movzx   edx, byte [inf_rev8 + rax]
    shl     edx, 8                  ; rev8(младший байт кода)
    mov     eax, r15d
    shr     eax, 8
    shl     eax, 7                  ; 0x80, если девятый бит кода установлен
    or      edx, eax                ; rev16(код)
    mov     ecx, 16
    sub     ecx, r9d
    shr     edx, cl                 ; первая запись: rev9(код << (9 - длина))
    mov     ecx, r9d
    shl     ecx, 9
    lea     eax, [rdi + rcx]        ; запись: символ | длина << 9
    or      eax, [rbp + rdi * 4]    ; база << 13 | добавка << 28
    mov     ecx, r9d
    mov     ebx, 1
    shl     ebx, cl                 ; шаг: 1 << длина
    ; Записей у кода длины L ровно 512 >> L, и они идут с шагом 1 << L.
    ; Для L <= 7 записей не меньше четырёх и их число кратно четырём —
    ; раскладка идёт по четыре записи за оборот (как в ядре AArch64).
    cmp     r9d, 7
    ja      .fb_fill1
.fb_fill4:
    mov     [r14 + rdx * 4], eax
    add     rdx, rbx
    mov     [r14 + rdx * 4], eax
    add     rdx, rbx
    mov     [r14 + rdx * 4], eax
    add     rdx, rbx
    mov     [r14 + rdx * 4], eax
    add     rdx, rbx
    cmp     rdx, 512
    jb      .fb_fill4
    jmp     .fb_long
.fb_fill1:                          ; длина 8 или 9: одна-две записи
    mov     [r14 + rdx * 4], eax
    add     rdx, rbx
    cmp     rdx, 512
    jb      .fb_fill1
.fb_long:
    inc     r15                     ; следующий канонический код
    inc     r8d                     ; следующий символ
    dec     r10d
    jnz     .fb_sym
.fb_next_len:
    shl     r15, 1                  ; первый код следующей длины
    inc     r9d
    cmp     r9d, 15
    jbe     .fb_len
    mov     eax, 1
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
.fb_overflow:
    mov     rdi, r14                ; записи до места ошибки уже заполнены
    xor     eax, eax
    mov     ecx, 512
    rep     stosd
    xor     eax, eax
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
inf_fast_build_end:

; inf_fast_decode: RDI = таблица, RSI = символы, RDX = счётчики длин.
; RAX = символ; -1 — код не найден (inf_err = 5) или вход исчерпан (inf_err = 4).
; Медленный путь — прежний канонический huff_decode с НЕизрасходованными
; битами: запись с длиной 0 (код длиннее 9 бит, незанятое значение) и хвост
; короче 9 бит.
; Меняет rax, rcx, rdx, rsi, rdi, r8-r11.
inf_fast_decode:
    ; Тела inf_peek и inf_skip встроены: в горячем пути три вызова (peek, skip,
    ; возврат) и сохранение регистров дороже самого просмотра таблицы. Замер
    ; A/B на build/prof_copy: text 184 -> 199, rep 244 -> 258, mixed 240 -> 253
    ; МБ/с. Сами inf_peek и inf_skip остаются вызываемыми и проверяются
    ; харнессом напрямую.
.fd_fill:
    cmp     qword [inf_cnt], 9
    jae     .fd_have
    mov     r11, [inf_in]
    cmp     r11, [inf_in_end]
    jae     .fd_slow
    movzx   eax, byte [r11]
    inc     r11
    mov     [inf_in], r11
    mov     rcx, [inf_cnt]
    shl     rax, cl
    or      [inf_acc], rax
    add     qword [inf_cnt], 8
    jmp     .fd_fill
.fd_have:
    mov     rax, [inf_acc]
    and     eax, 0x1FF
    mov     r8d, [rdi + rax * 4]     ; запись таблицы для этих 9 бит
    mov     r9d, r8d
    shr     r9d, 9
    and     r9d, 0x0F                ; длина кода
    test    r9d, r9d
    jz      .fd_slow
    mov     rcx, r9
    shr     qword [inf_acc], cl      ; израсходовать длину кода
    sub     qword [inf_cnt], rcx
    mov     eax, r8d
    and     eax, 0x1FF               ; символ
    ret
.fd_slow:
    mov     rdi, rdx                 ; счётчики длин
    call    huff_decode              ; символы остались в rsi, биты не тронуты
    cmp     dword [inf_err], 0
    jne     .fd_err
    ret
.fd_err:
    mov     eax, -1
    ret
inf_fast_decode_end:

; Таблицы фиксированного блока: длины литералов 0..287 по RFC 1951. Символы
; 286 и 287 получают восьмибитные коды 0xC6 и 0xC7: без них канонические коды
; литералов 144..255 съезжают на четыре. Сами символы в корректных потоках не
; встречаются и отвергаются в inflate как неверный код.
; Расстояния — тридцать пятибитных кодов.
; Срез 47: таблицы ПОСТОЯННЫ, поэтому лежат в .rodata готовыми, а функция
; заливает их куском (rep movsb/movsd) — счётных циклов по 288 символам
; больше нет. Байт в байт это те же массивы, какие собирал прежний вариант
; (сверено дампом build/minigit-47/old_fixed_tables.txt). Меняет rax, rcx,
; rsi, rdi; callee-saved регистры не трогает.
inf_fixed_tables:
    lea     rsi, [fx_lens]          ; длины литералов и длин
    lea     rdi, [inf_lens]
    mov     ecx, 288
    rep     movsb
    lea     rsi, [fx_lit_counts]    ; счётчики длин
    lea     rdi, [inf_lit_counts]
    mov     ecx, 16
    rep     movsd
    lea     rsi, [fx_idx]           ; начальные индексы раскладки
    lea     rdi, [inf_idx]
    mov     ecx, 17
    rep     movsd
    lea     rsi, [fx_lit_sym]       ; символы канонического порядка
    lea     rdi, [inf_lit_sym]
    mov     ecx, 288
    rep     movsd
    lea     rsi, [fx_dist_counts]   ; счётчики расстояний
    lea     rdi, [inf_dist_counts]
    mov     ecx, 16
    rep     movsd
    lea     rsi, [fx_dist_sym]      ; тридцать пятибитных кодов
    lea     rdi, [inf_dist_sym]
    mov     ecx, 30
    rep     movsd
    ret
inf_fixed_tables_end:

; Динамический блок (BTYPE=10): заголовок по RFC 1951, раздел 3.2.7.
; Читает HLIT, HDIST, HCLEN, алфавит кодов длин, затем длины литералов/длин
; и расстояний; строит канонические таблицы в .bss. Нулевые длины в таблицу
; символов не попадают: huff_decode начинает индексацию с длины 1.
; Коды ошибок: 8 — HLIT > 29 или HDIST > 30 (zlib: too many length or
; distance symbols), 4 — вход исчерпан (ставит get_bits), 10 — повтор длины
; вне набора или без предыдущей длины, 11 — набор кодов длин неполон или
; переполнен (CODES), 14 — нет кода конца блока, 12 — набор литералов/длин
; (LENS), 13 — набор расстояний (DISTS); 5 — неверный код в алфавите длин
; (уточняется до 11 по месту разбора). Проверки 10..14 срез 50 взял у zlib
; (inflate.c/inftrees.c, версия 1.3.1).
inf_dynamic_tables:
    push    r12
    push    r13
    push    r14
    push    r15

    mov     esi, 5
    call    get_bits
    cmp     dword [inf_err], 0
    jne     .idt_done
    add     eax, 257
    cmp     eax, 286
    ja      .idt_hdr
    mov     r12d, eax                ; число литералов/длин

    mov     esi, 5
    call    get_bits
    cmp     dword [inf_err], 0
    jne     .idt_done
    add     eax, 1
    cmp     eax, 30
    ja      .idt_hdr
    mov     r13d, eax                ; число расстояний

    mov     esi, 4
    call    get_bits
    cmp     dword [inf_err], 0
    jne     .idt_done
    add     eax, 4
    mov     [inf_ncl], eax

    ; длины алфавита кодов длин: HCLEN+4 трёхбитных значений в порядке cl_order
    xor     eax, eax
    lea     rdi, [inf_cl_lens]
    mov     ecx, 19
.idt_cl_zero:
    mov     [rdi], al
    inc     rdi
    dec     ecx
    jnz     .idt_cl_zero
    xor     r14d, r14d
.idt_cl_read:
    cmp     r14d, [inf_ncl]
    jae     .idt_cl_build
    cmp     dword [inf_err], 0
    jne     .idt_done
    mov     esi, 3
    call    get_bits
    lea     rcx, [inf_cl_order]
    movzx   ecx, byte [rcx + r14]
    mov     [inf_cl_lens + rcx], al
    inc     r14d
    jmp     .idt_cl_read
.idt_cl_build:
    cmp     dword [inf_err], 0
    jne     .idt_done
    lea     rdi, [inf_cl_counts]
    lea     rsi, [inf_cl_sym]
    lea     rdx, [inf_cl_lens]
    mov     ecx, 19
    call    inf_dyn_table
    ; полнота набора кодов длин: zlib зовёт здесь inflate_table(CODES) и при
    ; переполнении или неполном наборе отвечает «invalid code lengths set».
    ; У нас до среза 50 проверки не было, и такой поток разбирался дальше
    ; (давал 4 или 5 вместо своего кода); текст zlib при этом тот же, что у
    ; кода 5, поэтому коды 5 и 11 в драйвере дают одно сообщение.
    lea     rdi, [inf_cl_counts]
    mov     esi, 1
    call    inf_dyn_kraft
    test    eax, eax
    jnz     .idt_cl_set
    ; быстрая таблица алфавита кодов длин (срез 47): разбор длин идёт по ней
    ; одним просмотром, а не каноническим huff_decode по биту
    lea     rdi, [inf_cl_counts]
    lea     rsi, [inf_cl_sym]
    lea     rdx, [inf_cl_fast]
    lea     rax, [inf_zero_meta]
    mov     [inf_meta], rax
    call    inf_fast_build

    ; длины литералов и расстояний: HLIT+257+HDIST+1 значений
    mov     r15d, r12d
    add     r15d, r13d
    xor     r14d, r14d
.idt_len_loop:
    cmp     r14d, r15d
    jae     .idt_lens_done
    cmp     dword [inf_err], 0
    jne     .idt_done
    lea     rdi, [inf_cl_fast]
    lea     rsi, [inf_cl_sym]
    lea     rdx, [inf_cl_counts]
    call    inf_fast_decode
    cmp     eax, -1                 ; ошибка: код уже в inf_err
    je      .idt_done
    cmp     eax, 15
    ja      .idt_repeat
    mov     [inf_dyn_lens + r14], al
    inc     r14d
    jmp     .idt_len_loop
.idt_repeat:
    cmp     eax, 16
    je      .idt_rep16
    cmp     eax, 17
    je      .idt_rep17
    mov     esi, 7                   ; 18: нули, 11..138 раз
    call    get_bits
    cmp     dword [inf_err], 0
    jne     .idt_done
    add     eax, 11
    jmp     .idt_fill_zero
.idt_rep17:
    mov     esi, 3                   ; 17: нули, 3..10 раз
    call    get_bits
    cmp     dword [inf_err], 0
    jne     .idt_done
    add     eax, 3
.idt_fill_zero:
    mov     ecx, eax
    mov     eax, r14d
    add     eax, ecx
    cmp     eax, r15d
    ja      .idt_rep_bad             ; повтор вылез за набор длин (zlib: invalid bit length repeat)
    xor     eax, eax
.idt_zero_loop:
    test    ecx, ecx
    jz      .idt_len_loop
    mov     [inf_dyn_lens + r14], al
    inc     r14d
    dec     ecx
    jmp     .idt_zero_loop
.idt_rep16:
    test    r14d, r14d
    jz      .idt_rep_bad             ; повтор без предыдущей длины (invalid bit length repeat)
    movzx   eax, byte [inf_dyn_lens + r14 - 1]
    push    rax
    mov     esi, 2
    call    get_bits
    pop     rdx                     ; предыдущая длина
    cmp     dword [inf_err], 0
    jne     .idt_done
    add     eax, 3                   ; повтор предыдущей длины 3..6 раз
    mov     ecx, eax
    mov     eax, r14d
    add     eax, ecx
    cmp     eax, r15d
    ja      .idt_rep_bad             ; повтор вылез за набор длин (invalid bit length repeat)
.idt_rep_loop:
    test    ecx, ecx
    jz      .idt_len_loop
    mov     [inf_dyn_lens + r14], dl
    inc     r14d
    dec     ecx
    jmp     .idt_rep_loop
.idt_lens_done:
    ; конца блока в наборе нет — отказ до сборки таблиц, как у zlib
    ; («invalid code -- missing end-of-block»)
    cmp     byte [inf_dyn_lens + 256], 0
    je      .idt_no_eob
    ; таблицы литералов/длин и расстояний по общему массиву длин
    lea     rdi, [inf_lit_counts]
    lea     rsi, [inf_lit_sym]
    lea     rdx, [inf_dyn_lens]
    mov     ecx, r12d
    call    inf_dyn_table
    ; полнота набора литералов/длин: inflate_table(LENS) у zlib
    lea     rdi, [inf_lit_counts]
    xor     esi, esi
    call    inf_dyn_kraft
    test    eax, eax
    jnz     .idt_lit_set
    lea     rdi, [inf_dist_counts]
    lea     rsi, [inf_dist_sym]
    lea     rdx, [inf_dyn_lens]
    add     rdx, r12
    mov     ecx, r13d
    call    inf_dyn_table
    ; полнота набора расстояний: inflate_table(DISTS) у zlib
    lea     rdi, [inf_dist_counts]
    xor     esi, esi
    call    inf_dyn_kraft
    test    eax, eax
    jnz     .idt_dist_set
    jmp     .idt_done
.idt_hdr:
    mov     dword [inf_err], 8       ; слишком много символов длин/расстояний
    jmp     .idt_done
.idt_rep_bad:
    mov     dword [inf_err], 10      ; повтор длины (invalid bit length repeat)
    jmp     .idt_done
.idt_no_eob:
    mov     dword [inf_err], 14      ; нет кода конца блока
    jmp     .idt_done
.idt_cl_set:
    mov     dword [inf_err], 11      ; набор кодов длин (invalid code lengths set)
    jmp     .idt_done
.idt_lit_set:
    mov     dword [inf_err], 12      ; набор литералов/длин (invalid literal/lengths set)
    jmp     .idt_done
.idt_dist_set:
    mov     dword [inf_err], 13      ; набор расстояний (invalid distances set)
.idt_done:
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    ret

; inf_dyn_kraft: полнота набора длин по Крафту — ровно как проверка в
; inflate_table (inftrees.c) zlib 1.3.1:
;     left = 1; для len = 1..15: left = left * 2 - count[len]; left < 0 —
;     переполнен;
;     неполный набор (left > 0) — отказ, кроме наборов расстояний и
;     литералов/длин с единственной длиной кода 1 (max == 1);
;     набор без единой длины (max == 0) zlib не отвергает (таблица получает
;     «неверный код», ошибка всплывает при разборе символа) — не отвергаем и
;     мы.
; RDI = счётчики длин (16 dword, индексы 0..15), ESI = 1 у набора кодов длин
; (CODES: неполнота — всегда отказ), 0 у наборов литералов/длин и расстояний.
; EAX = 0 — набор годен, 1 — отказ. Меняет eax, ecx, edx, r8d.
inf_dyn_kraft:
    mov     ecx, 15
.kr_max:
    cmp     dword [rdi + rcx * 4], 0
    jne     .kr_have_max
    dec     ecx
    jnz     .kr_max
    xor     eax, eax                 ; длин нет вовсе — не отказ (как у zlib)
    ret
.kr_have_max:
    mov     edx, 1                   ; left
    mov     r8d, 1                   ; длина кода
.kr_loop:
    add     edx, edx
    sub     edx, [rdi + r8 * 4]
    js      .kr_bad                  ; переполненный набор
    inc     r8d
    cmp     r8d, 15
    jbe     .kr_loop
    test    edx, edx
    jz      .kr_ok                   ; полный набор
    test    esi, esi
    jnz     .kr_bad                  ; неполный набор кодов длин
    cmp     ecx, 1
    jne     .kr_bad                  ; неполный набор с длиной кода больше 1
.kr_ok:
    xor     eax, eax
    ret
.kr_bad:
    mov     eax, 1
    ret

; inf_dyn_table: каноническая таблица из массива длин.
; RDI = счётчики (16 dword), RSI = символы (dword), RDX = длины (byte),
; ECX = число длин. Меняет rax, rcx, rdx, rsi, rdi, r8-r11.
inf_dyn_table:
    mov     r9, rdi
    xor     eax, eax
    mov     r10d, 16
.idtb_zero:
    mov     [r9], eax
    add     r9, 4
    dec     r10d
    jnz     .idtb_zero
    xor     r8d, r8d
.idtb_count:
    movzx   eax, byte [rdx + r8]
    inc     dword [rdi + rax * 4]
    inc     r8d
    cmp     r8d, ecx
    jb      .idtb_count
    xor     eax, eax
    mov     r11d, 1
.idtb_index:
    mov     [inf_idx + r11 * 4], eax
    add     eax, [rdi + r11 * 4]
    inc     r11d
    cmp     r11d, 16
    jbe     .idtb_index
    xor     r8d, r8d
.idtb_place:
    movzx   eax, byte [rdx + r8]
    test    eax, eax
    jz      .idtb_skip
    mov     r10d, [inf_idx + rax * 4]
    mov     [rsi + r10 * 4], r8d
    inc     r10d
    mov     [inf_idx + rax * 4], r10d
.idtb_skip:
    inc     r8d
    cmp     r8d, ecx
    jb      .idtb_place
    ret
inf_dynamic_tables_end:

; Блок «как есть»: выравнивание к границе байта, LEN, NLEN, LEN байт данных.
; Данные копируются куском, а не побайтово через get_bits(8) (срез 25а).
; После выравнивания inf_cnt кратен 8, а два поля по 16 бит добираются до
; нуля, поэтому к потоку применим инвариант: inf_cnt = 0 и inf_acc = 0, то
; есть первый байт блока лежит ровно по inf_in. Копия идёт 8 байт за раз
; (rep movsq и хвост rep movsb), предел вывода проверяется ДО неё — как и
; прежде, весь блок обязан влезть целиком.
; Обрезанный блок (во входе меньше LEN байт) остаётся на прежнем побайтовом
; пути .is_copy: он один в один повторяет старое поведение (дописывает один
; нулевой байт за концом входа и ставит inf_err = 4), а стоит только на
; битых потоках.
; Замер build/25a_bench на срезе 25a: stored 1 МиБ 57,7 -> 1100+ МБ/с.
inf_stored:
    mov     rcx, [inf_cnt]
    and     rcx, 7
    shr     qword [inf_acc], cl
    sub     qword [inf_cnt], rcx
    mov     esi, 16
    call    get_bits
    mov     r10d, eax               ; LEN: get_bits не трогает r10
    mov     esi, 16
    call    get_bits
    cmp     dword [inf_err], 0
    jne     .is_done
    xor     eax, 0xFFFF             ; NLEN — поле в 16 бит, инверсия в пределах слова
    cmp     r10d, eax
    jne     .is_nlen
    mov     edi, r10d
    mov     eax, edi                ; конец блока не должен выйти за предел
    add     rax, [inf_out]
    cmp     rax, [inf_out_end]
    ja      .is_full
    mov     rax, [inf_in]           ; сколько байт блока есть во входе
    mov     rdx, [inf_in_end]
    sub     rdx, rax
    cmp     rdx, rdi                ; во входе меньше, чем LEN, — блок обрезан
    jb      .is_copy
    test    edi, edi                ; пустой блок: копировать нечего
    jz      .is_done
    cmp     qword [inf_cnt], 0      ; биты выше байта: страховка инварианта
    jne     .is_copy
    cmp     qword [inf_acc], 0
    jne     .is_copy
    mov     rsi, rax                ; источник — первый байт блока
    mov     rdi, [inf_out]          ; приёмник
    mov     ecx, r10d
    add     [inf_in], rcx
    add     [inf_out], rcx
    mov     rdx, rcx                ; остаток на хвост
    shr     rcx, 3
    rep movsq                       ; 8 байт за раз
    mov     rcx, rdx
    and     ecx, 7
    rep movsb                       ; хвост блока (0..7 байт)
.is_done:
    ret
.is_nlen:
    mov     dword [inf_err], 3
    ret
.is_full:
    mov     dword [inf_err], 9      ; вывод не влез в предел inflate_lim
    ret
.is_copy:
    test    edi, edi
    jz      .is_done
    cmp     dword [inf_err], 0
    jne     .is_done
    mov     esi, 8
    call    get_bits
    mov     rdx, [inf_out]
    mov     [rdx], al
    inc     qword [inf_out]
    dec     edi
    jmp     .is_copy
inf_stored_end:

; Копирование совпадения: EDI = длина, ESI = расстояние.
; Совпадение с расстоянием не меньше 8 байт копируется по 8 байт: за один шаг
; копия не догоняет источник (приёмник отстаёт от него ровно на расстояние,
; а оно не меньше восьми), перекрытие не мешает. Ближе восьми — прежний
; побайтовый путь, в нём перекрытие работает само. Приёмник держится в
; регистре и записывается в inf_out один раз, а не на каждый байт (срез 25а).
; Замер build/25a_bench: текст 1 МиБ 219 -> 300+ МБ/с.
inf_copy_match:
    mov     r8d, edi                ; конец совпадения не должен выйти за предел
    add     r8, [inf_out]
    cmp     r8, [inf_out_end]
    ja      .cm_full
    mov     rax, [inf_out]
    sub     rax, rsi
    cmp     rax, [inf_out_start]
    jb      .cm_far
    mov     r11, [inf_out]          ; приёмник в регистре на всё копирование
    cmp     esi, 8                  ; расстояние меньше восьми — побайтово
    jb      .cm_byte
.cm_qloop:
    cmp     edi, 8
    jb      .cm_tail
    mov     rdx, [rax]              ; источник ещё не догнан: чтение по 8 байт
    mov     [r11], rdx              ; безопасно
    add     rax, 8
    add     r11, 8
    sub     edi, 8
    jmp     .cm_qloop
.cm_tail:
    test    edi, edi                ; хвост совпадения 0..7 байт
    jz      .cm_done
.cm_tail_loop:
    movzx   edx, byte [rax]
    mov     [r11], dl
    inc     rax
    inc     r11
    dec     edi
    jnz     .cm_tail_loop
    jmp     .cm_done
.cm_byte:
    test    edi, edi
    jz      .cm_done
.cm_byte_loop:
    movzx   edx, byte [rax]
    mov     [r11], dl
    inc     rax
    inc     r11
    dec     edi
    jnz     .cm_byte_loop
.cm_done:
    mov     [inf_out], r11
    ret
.cm_far:
    mov     dword [inf_err], 6
    ret
.cm_full:
    mov     dword [inf_err], 9      ; вывод не влез в предел inflate_lim
    ret
inf_copy_match_end:

; inflate_lim: разжатие с пределом вывода (RCX = вместимость буфера).
; Тело общее с inflate (метка inflate_body); здесь только inf_out_end =
; RDX + RCX. Больше вместимости вывод не пишется: каждая из трёх точек
; записи сверяется с пределом до записи и при превышении даёт RAX = -2.
inflate_lim:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 8                  ; выравнивание: перед call RSP кратен 16
    mov     rax, rdx
    add     rax, rcx                ; первый байт за буфером
    mov     [inf_out_end], rax
    jmp     inflate_body
inflate_lim_end:

; Разжатие целиком: заголовок zlib, блоки, трейлер Adler-32.
inflate:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 8                  ; выравнивание: перед call RSP кратен 16
    mov     qword [inf_out_end], -1 ; предела нет: старый контракт не меняется
inflate_body:
    mov     [inf_in], rdi
    mov     rax, rdi
    add     rax, rsi
    mov     [inf_in_end], rax
    mov     qword [inf_acc], 0
    mov     qword [inf_cnt], 0
    mov     dword [inf_err], 0
    mov     [inf_out], rdx
    mov     [inf_out_start], rdx
    mov     r15, rdx
    cmp     rsi, 2
    jb      .if_hdr_err
    movzx   ecx, byte [rdi]         ; CMF
    movzx   eax, byte [rdi + 1]     ; FLG
    mov     r9d, ecx
    and     r9d, 0xF
    cmp     r9d, 8
    jne     .if_hdr_err
    mov     r9d, ecx
    shr     r9d, 4
    cmp     r9d, 7
    ja      .if_hdr_err
    test    eax, 0x20               ; FDICT
    jnz     .if_hdr_err
    shl     ecx, 8
    or      ecx, eax
    mov     eax, ecx
    xor     edx, edx
    mov     r9d, 31
    div     r9d
    test    edx, edx
    jnz     .if_hdr_err
    add     qword [inf_in], 2
.if_block:
    mov     esi, 1
    call    get_bits
    mov     [inf_final], eax
    mov     esi, 2
    call    get_bits
    cmp     eax, 0
    je      .if_stored
    cmp     eax, 1
    je      .if_fixed
    cmp     eax, 2
    je      .if_dyn
    jmp     .if_btype3
.if_stored:
    call    inf_stored
    jmp     .if_next
.if_fixed:
    call    inf_fixed_tables
    jmp     .if_tables
; Быстрые таблицы по тем же счётчикам и символам, что собрали построители.
; Запись таблицы (срез 47) несёт всё, что нужно символу: биты 0..8 — символ,
; 9..12 — длина кода, 13..27 — база (длина совпадения или расстояние),
; 28..31 — добавочные биты. Метаданные символа берутся из inf_meta — таблицы,
; которую inflate ставит перед вызовом (литералы/длины или расстояния);
; харнесс зовёт inf_fast_build напрямую и получает нулевые метаданные.
.if_tables:
    lea     rdi, [inf_lit_counts]
    lea     rsi, [inf_lit_sym]
    lea     rdx, [inf_fast_lit]
    lea     rax, [inf_lit_meta]
    mov     [inf_meta], rax
    call    inf_fast_build
    lea     rdi, [inf_dist_counts]
    lea     rsi, [inf_dist_sym]
    lea     rdx, [inf_fast_dist]
    lea     rax, [inf_dist_meta]
    mov     [inf_meta], rax
    call    inf_fast_build
    ; адреса таблиц, предел вывода минус восемь и начало вывода — в
    ; callee-saved регистрах на весь блок: горячий цикл их не перезагружает
    lea     r12, [inf_fast_lit]
    lea     r13, [inf_fast_dist]
    mov     r14, [inf_out_end]
    sub     r14, 8                  ; меньше девяти байт места — хвост вывода
    mov     r15, [inf_out_start]
; --- горячий цикл символов (срез 47) ---
; Регистры цикла: rbx = указатель входа, rbp = конец входа минус восемь,
; r8 = аккумулятор бит, r9 = сколько в нём бит, r10 = указатель вывода,
; r11 = предел вывода в хвостовом цикле, r12 = таблица литералов и длин,
; r13 = таблица расстояний, r14 = предел вывода минус восемь, r15 = начало
; вывода. Рабочие: rax, rcx, rdx, rsi, rdi. Точный путь (.if_sym_slow и
; .if_match_dist) живёт в .bss и зовётся прежним кодом.
.if_sym:
    cmp     dword [inf_err], 0
    jne     .if_bad
    mov     r8, [inf_acc]           ; битовый аккумулятор, его длина, указатель
    mov     r9, [inf_cnt]           ; вывода и указатель входа — в регистрах,
    mov     r10, [inf_out]          ; а не в .bss: на символ было четыре
    mov     rbx, [inf_in]           ; обмена с памятью
    mov     rbp, [inf_in_end]
    sub     rbp, 8                  ; дозаправка четырьмя байтами безопасна,
    cmp     rbx, rbp                ; пока за указателем входа восемь байт
    ja      .if_sym_slow
    jmp     .if_loop

; Цикл символа. Место под литерал и под короткое совпадение (до восьми байт)
; проверено здесь ДО разбора: r10 < предел - 8. Осталось меньше девяти байт
; места — разбор тот же, но каждая запись сверяется с пределом (.if_tail).
; Инвариант .if_decode: в аккумуляторе не меньше 32 бит.
.if_loop:
    cmp     r10, r14
    jae     .if_tail
    cmp     r9, 32
    jae     .if_decode
    cmp     rbx, rbp
    ja      .if_sym_slow            ; входа меньше восьми байт — точный путь
    mov     eax, [rbx]
    add     rbx, 4
    mov     ecx, r9d
    shl     rax, cl
    or      r8, rax
    add     r9, 32
.if_decode:
    mov     eax, r8d
    and     eax, 0x1FF
    mov     edx, [r12 + rax * 4]    ; запись таблицы литералов и длин
    mov     ecx, edx
    shr     ecx, 9
    and     ecx, 0x0F               ; длина кода
    jz      .if_sym_slow            ; код длиннее девяти бит — точный путь
    shr     r8, cl                  ; код израсходован
    sub     r9, rcx
    test    edx, 0x100              ; бит 8: конец блока (256) и длины (257..285)
    jz      .if_lit
    ; --- совпадение целиком в горячем цикле ---
    mov     esi, edx
    shr     esi, 13
    mov     edi, esi
    and     edi, 0x7FFF             ; база: ноль только у конца блока
    jz      .if_end_block
    shr     esi, 15                 ; добавочные биты длины (0..5)
    mov     ecx, esi
    mov     rdx, 1
    shl     rdx, cl
    dec     rdx                     ; маска добавки
    and     rdx, r8
    shr     r8, cl
    sub     r9, rcx
    add     rdi, rdx                ; длина совпадения
    cmp     r9, 28                  ; хватает на код расстояния и добавку?
    jae     .if_dist
    cmp     rbx, rbp
    ja      .if_match_fail          ; длина разобрана, расстояние — точным путём
    mov     eax, [rbx]
    add     rbx, 4
    mov     ecx, r9d
    shl     rax, cl
    or      r8, rax
    add     r9, 32
.if_dist:
    mov     eax, r8d
    and     eax, 0x1FF
    mov     edx, [r13 + rax * 4]    ; запись таблицы расстояний
    mov     ecx, edx
    shr     ecx, 9
    and     ecx, 0x0F
    jz      .if_match_fail          ; код расстояния длиннее девяти бит
    shr     r8, cl
    sub     r9, rcx
    shr     edx, 13
    mov     eax, edx
    and     eax, 0x7FFF             ; база расстояния
    shr     edx, 15                 ; добавочные биты расстояния (0..13)
    mov     ecx, edx
    mov     rdx, 1
    shl     rdx, cl
    dec     rdx
    and     rdx, r8
    shr     r8, cl
    sub     r9, rcx
    add     rax, rdx                ; расстояние
    mov     rdx, r10
    sub     rdx, rax                ; источник
    cmp     rdi, 8
    jae     .if_copy_long
    cmp     rdx, r15                ; расстояние дальше начала вывода?
    jb      .if_dist_far
    cmp     eax, 8
    jb      .if_copy_byte
.if_c4:                             ; хвост копии 0..7 байт ступенями 4/2/1
    test    edi, 4
    jz      .if_c2
    mov     ecx, [rdx]
    mov     [r10], ecx
    add     rdx, 4
    add     r10, 4
.if_c2:
    test    edi, 2
    jz      .if_c1
    movzx   ecx, word [rdx]
    mov     [r10], cx
    add     rdx, 2
    add     r10, 2
.if_c1:
    test    edi, 1
    jz      .if_loop
    movzx   ecx, byte [rdx]
    mov     [r10], cl
    inc     r10
    jmp     .if_loop
.if_copy_long:                      ; длина не меньше восьми
    mov     rcx, r10
    add     rcx, rdi
    cmp     rcx, [inf_out_end]      ; совпадение должно влезть целиком
    ja      .if_sym_full
    cmp     rdx, r15
    jb      .if_dist_far
    cmp     eax, 8
    jb      .if_copy_byte
    cmp     eax, 16
    jb      .if_cp8
.if_cp16:
    cmp     rdi, 16
    jb      .if_cp8
    movdqu  xmm0, [rdx]
    movdqu  [r10], xmm0
    add     rdx, 16
    add     r10, 16
    sub     rdi, 16
    jmp     .if_cp16
.if_cp8:
    cmp     rdi, 8
    jb      .if_c4
    mov     rcx, [rdx]
    mov     [r10], rcx
    add     rdx, 8
    add     r10, 8
    sub     rdi, 8
    jmp     .if_cp8
.if_copy_byte:                      ; расстояние меньше восьми: побайтово
    test    rdi, rdi
    jz      .if_loop
.if_cb_loop:
    movzx   ecx, byte [rdx]
    mov     [r10], cl
    inc     rdx
    inc     r10
    dec     rdi
    jnz     .if_cb_loop
    jmp     .if_loop
; --- хвост вывода: места меньше девяти байт ---
; Разбор тот же по быстрой таблице, но предел вывода сверяется перед литералом
; (до записи байта). Литерал пишется здесь же, а код расстояния и копирование
; совпадения уходят в точный путь (.if_match_fail -> .if_match_dist): хвост
; вывода — это последние байты потока, и лишний дублированный разбор
; расстояния (с редкой ветвью дозаправки середины) там не нужен. Порядок
; проверок прежний: сначала «не влезло» (ошибка 9, ни байта не записано),
; потом «расстояние дальше начала вывода» (ошибка 6).
.if_tail:
    lea     r11, [r14 + 8]          ; предел вывода без вычета восьми
    cmp     r9, 32
    jae     .if_tl_decode
    cmp     rbx, rbp
    ja      .if_sym_slow
    mov     eax, [rbx]
    add     rbx, 4
    mov     ecx, r9d
    shl     rax, cl
    or      r8, rax
    add     r9, 32
.if_tl_decode:
    mov     eax, r8d
    and     eax, 0x1FF
    mov     edx, [r12 + rax * 4]
    mov     ecx, edx
    shr     ecx, 9
    and     ecx, 0x0F
    jz      .if_sym_slow
    shr     r8, cl
    sub     r9, rcx
    test    edx, 0x100
    jnz     .if_tl_match
.if_tl_lit:
    cmp     r10, r11                ; литерал пишется только ниже предела
    jae     .if_sym_full
    mov     [r10], dl
    inc     r10
    jmp     .if_tail
.if_tl_match:                      ; длина совпадения; расстояние — точным путём
    mov     esi, edx
    shr     esi, 13
    mov     edi, esi
    and     edi, 0x7FFF
    jz      .if_end_block
    shr     esi, 15
    mov     ecx, esi
    mov     rdx, 1
    shl     rdx, cl
    dec     rdx
    and     rdx, r8
    shr     r8, cl
    sub     r9, rcx
    add     rdi, rdx
    jmp     .if_match_fail          ; расстояние и копия — прежним кодом
; Дальше — общий путь символа: литерал из точного разбора, конец блока,
; совпадение из точного разбора и точки отказа.
.if_end_block:                      ; символ 256: блок кончился
    mov     [inf_acc], r8
    mov     [inf_cnt], r9
    mov     [inf_out], r10
    mov     [inf_in], rbx
    jmp     .if_next
.if_match_fail:                     ; длина разобрана, расстояние — точным путём
    mov     [fx_len], edi
    mov     [inf_acc], r8
    mov     [inf_cnt], r9
    mov     [inf_out], r10
    mov     [inf_in], rbx
    jmp     .if_match_dist
.if_dist_far:
    mov     [inf_out], r10
    mov     dword [inf_err], 6
    jmp     .if_bad
.if_lit:                            ; литерал: запись байта и провал в цикл
    mov     [r10], dl
    inc     r10
    jmp     .if_loop
.if_match:                          ; совпадение из точного разбора
    sub     eax, 257
    mov     r9d, eax                ; индекс символа длины
    movzx   esi, byte [len_extra + r9]
    call    get_bits
    movzx   edx, word [len_base + r9 * 2]
    add     eax, edx
    mov     [fx_len], eax
.if_match_dist:
    lea     rdi, [inf_fast_dist]
    lea     rsi, [inf_dist_sym]
    lea     rdx, [inf_dist_counts]
    call    inf_fast_decode
    cmp     dword [inf_err], 0
    je      .if_dist_got
    ; неверный код расстояния — свой код (16, как zlib «invalid distance
    ; code»); исчерпание входа (4) остаётся прежним
    cmp     dword [inf_err], 5
    jne     .if_bad
    mov     dword [inf_err], 16
    jmp     .if_bad
.if_dist_got:
    mov     r9d, [dist_base + rax * 4]
    movzx   esi, byte [dist_extra + rax]
    call    get_bits
    add     eax, r9d
    mov     esi, eax
    mov     edi, [fx_len]
    call    inf_copy_match
    jmp     .if_sym
.if_sym_slow:
    ; прежний путь inf_fast_decode: вход кончился, код длиннее девяти бит
    ; или хвост короче девяти бит. Состояние возвращается в .bss.
    mov     [inf_acc], r8
    mov     [inf_cnt], r9
    mov     [inf_out], r10
    mov     [inf_in], rbx
    lea     rdi, [inf_fast_lit]
    lea     rsi, [inf_lit_sym]
    lea     rdx, [inf_lit_counts]
    call    inf_fast_decode
    cmp     eax, -1                 ; ошибка: код уже в inf_err
    jne     .if_slow_got
    ; неверный код литерала/длины — свой код (15, как zlib «invalid
    ; literal/length code»); исчерпание входа (4) остаётся прежним
    cmp     dword [inf_err], 5
    jne     .if_bad
    mov     dword [inf_err], 15
    jmp     .if_bad
.if_slow_got:
    cmp     eax, 256
    je      .if_next
    jb      .if_slow_lit
    cmp     eax, 286
    jae     .if_lit_bad
    jmp     .if_match
.if_slow_lit:                       ; литерал точного разбора: предел до записи
    mov     rdx, [inf_out]
    cmp     rdx, [inf_out_end]
    jae     .if_full
    mov     [rdx], al
    inc     qword [inf_out]
    jmp     .if_sym
.if_sym_full:
    mov     [inf_out], r10          ; вывод не влез в предел inflate_lim
    mov     [inf_in], rbx
.if_full:                           ; та же точка и у литерала точного разбора
    mov     dword [inf_err], 9
    jmp     .if_bad
.if_dyn:
    call    inf_dynamic_tables
    jmp     .if_tables
.if_lit_bad:
    mov     dword [inf_err], 15      ; символы 286/287: invalid literal/length code
    jmp     .if_bad
.if_btype3:
    mov     dword [inf_err], 2
    jmp     .if_bad
.if_next:
    cmp     dword [inf_err], 0
    jne     .if_bad
    cmp     dword [inf_final], 0
    je      .if_block
    ; выравнивание к байту и чтение трейлера Adler-32, старшим байтом первым
    mov     rcx, [inf_cnt]
    and     rcx, 7
    shr     qword [inf_acc], cl
    sub     qword [inf_cnt], rcx
    mov     edi, 1
    mov     rsi, r15
    xor     edx, edx
    mov     rcx, [inf_out]
    sub     rcx, r15
    call    adler32_update
    push    rax
    xor     r9d, r9d
    mov     r10d, 4
.if_adler:
    mov     esi, 8
    call    get_bits
    shl     r9d, 8
    or      r9d, eax
    dec     r10d
    jnz     .if_adler
    pop     rax
    cmp     dword [inf_err], 0
    jne     .if_bad
    cmp     eax, r9d
    jne     .if_adler_bad
    mov     rax, [inf_out]
    sub     rax, r15
    mov     r9, [inf_in]            ; первый байт за zlib-потоком
    ; За потоком аккумулятор мог прихватить лишние ЦЕЛЫЕ байты (горячий цикл
    ; догружает по четыре байта): их и есть остаток inf_cnt, а поток кончается
    ; на inf_in - inf_cnt / 8 (выравнивание перед трейлером и сам трейлер в 32
    ; бита держат inf_cnt кратным восьми).
    mov     rcx, [inf_cnt]
    shr     rcx, 3
    sub     r9, rcx
    add     rsp, 8
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
.if_adler_bad:
    mov     dword [inf_err], 7
.if_bad:
    mov     rax, -1
    cmp     dword [inf_err], 9      ; 9 — вывод не влез в предел inflate_lim
    jne     .if_bad_ret
    mov     rax, -2
.if_bad_ret:
    add     rsp, 8
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
.if_hdr_err:
    mov     dword [inf_err], 1
    jmp     .if_bad
inflate_end:
