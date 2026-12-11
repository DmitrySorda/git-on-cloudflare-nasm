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
;                   RDX = таблица 512 записей по 4 байта (символ в младших
;                   16 битах, длина кода в битах 16..23, 0 — длиннее 9 бит).
;                   RAX = 1; 0 — счётчики переполняют Крафта (таблица
;                   обнуляется, все коды уходят в медленный путь).
;   inf_fast_decode: RDI = таблица, RSI = символы, RDX = счётчики длин.
;                   В горячем цикле символов его тело встроено (срез 25а):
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
; Коды ошибок inf_err: 1 — заголовок zlib, 2 — BTYPE=3, 3 — NLEN не равен
; ~LEN, 4 — вход исчерпан, 5 — неверный код Хаффмана, 6 — расстояние дальше
; начала вывода, 7 — не совпал Adler-32, 8 — сломанный заголовок
; динамического блока, 9 — вывод не влез в предел inflate_lim (возврат -2).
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
    push    r12
    push    r13
    push    r14
    push    r15
    mov     r12, rdi                ; счётчики длин
    mov     r13, rsi                ; символы
    mov     r14, rdx                ; таблица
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
    movzx   eax, word [r13 + r8 * 4]
    cmp     r9d, 9
    ja      .fb_long
    mov     rdx, r15                ; код
    and     edx, 0xFF
    movzx   edx, byte [inf_rev8 + rdx]
    shl     edx, 8                  ; rev8(младший байт кода)
    mov     ecx, r15d
    shr     ecx, 8
    shl     ecx, 7                  ; 0x80, если девятый бит кода установлен
    or      edx, ecx                ; rev16(код)
    mov     ecx, 16
    sub     ecx, r9d
    shr     edx, cl                 ; первая запись: rev9(код << (9 - длина))
    mov     ecx, r9d
    mov     ebx, 1
    shl     ebx, cl                 ; шаг: 1 << длина
    mov     ecx, r9d
    shl     ecx, 16
    or      eax, ecx                ; запись: символ | длина << 16
.fb_fill:
    mov     [r14 + rdx * 4], eax
    add     rdx, rbx
    cmp     rdx, 512
    jb      .fb_fill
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
    shr     r9d, 16
    movzx   r9d, r9b                 ; длина кода
    test    r9d, r9d
    jz      .fd_slow
    mov     rcx, r9
    shr     qword [inf_acc], cl      ; израсходовать длину кода
    sub     qword [inf_cnt], rcx
    movzx   eax, r8w                 ; символ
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
inf_fixed_tables:
    xor     r8d, r8d
.ft_lens:
    cmp     r8d, 144
    jb      .ft_l8
    cmp     r8d, 256
    jb      .ft_l9
    cmp     r8d, 280
    jb      .ft_l7
    jmp     .ft_l8b
.ft_l8:
    mov     byte [inf_lens + r8], 8
    jmp     .ft_next
.ft_l9:
    mov     byte [inf_lens + r8], 9
    jmp     .ft_next
.ft_l7:
    mov     byte [inf_lens + r8], 7
    jmp     .ft_next
.ft_l8b:
    mov     byte [inf_lens + r8], 8
.ft_next:
    inc     r8d
    cmp     r8d, 288
    jb      .ft_lens

    lea     rdi, [inf_lit_counts]
    xor     eax, eax
    mov     ecx, 16
.ft_zero_lit:
    mov     [rdi], eax
    add     rdi, 4
    dec     ecx
    jnz     .ft_zero_lit

    xor     r8d, r8d
.ft_count:
    movzx   eax, byte [inf_lens + r8]
    inc     dword [inf_lit_counts + rax * 4]
    inc     r8d
    cmp     r8d, 288
    jb      .ft_count

    xor     eax, eax
    mov     r11d, 1
.ft_index:
    mov     [inf_idx + r11 * 4], eax
    add     eax, [inf_lit_counts + r11 * 4]
    inc     r11d
    cmp     r11d, 16
    jbe     .ft_index

    xor     r8d, r8d
.ft_place:
    movzx   eax, byte [inf_lens + r8]
    mov     ecx, [inf_idx + rax * 4]
    mov     [inf_lit_sym + rcx * 4], r8d
    inc     ecx
    mov     [inf_idx + rax * 4], ecx
    inc     r8d
    cmp     r8d, 288
    jb      .ft_place

    lea     rdi, [inf_dist_counts]
    xor     eax, eax
    mov     ecx, 16
.ft_zero_dist:
    mov     [rdi], eax
    add     rdi, 4
    dec     ecx
    jnz     .ft_zero_dist

    mov     dword [inf_dist_counts + 5 * 4], 30
    xor     r8d, r8d
.ft_dist:
    mov     [inf_dist_sym + r8 * 4], r8d
    inc     r8d
    cmp     r8d, 30
    jb      .ft_dist
    ret
inf_fixed_tables_end:

; Динамический блок (BTYPE=10): заголовок по RFC 1951, раздел 3.2.7.
; Читает HLIT, HDIST, HCLEN, алфавит кодов длин, затем длины литералов/длин
; и расстояний; строит канонические таблицы в .bss. Нулевые длины в таблицу
; символов не попадают: huff_decode начинает индексацию с длины 1.
; Коды ошибок: 8 — сломанный заголовок динамического блока, 5 — неверный код
; Хаффмана, 4 — вход исчерпан (ставит get_bits).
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

    ; длины литералов и расстояний: HLIT+257+HDIST+1 значений
    mov     r15d, r12d
    add     r15d, r13d
    xor     r14d, r14d
.idt_len_loop:
    cmp     r14d, r15d
    jae     .idt_lens_done
    cmp     dword [inf_err], 0
    jne     .idt_done
    lea     rdi, [inf_cl_counts]
    lea     rsi, [inf_cl_sym]
    call    huff_decode
    cmp     dword [inf_err], 0
    jne     .idt_done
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
    ja      .idt_hdr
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
    jz      .idt_hdr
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
    ja      .idt_hdr
.idt_rep_loop:
    test    ecx, ecx
    jz      .idt_len_loop
    mov     [inf_dyn_lens + r14], dl
    inc     r14d
    dec     ecx
    jmp     .idt_rep_loop
.idt_lens_done:
    ; таблицы литералов/длин и расстояний по общему массиву длин
    lea     rdi, [inf_lit_counts]
    lea     rsi, [inf_lit_sym]
    lea     rdx, [inf_dyn_lens]
    mov     ecx, r12d
    call    inf_dyn_table
    lea     rdi, [inf_dist_counts]
    lea     rsi, [inf_dist_sym]
    lea     rdx, [inf_dyn_lens]
    add     rdx, r12
    mov     ecx, r13d
    call    inf_dyn_table
    jmp     .idt_done
.idt_hdr:
    mov     dword [inf_err], 8
.idt_done:
    pop     r15
    pop     r14
    pop     r13
    pop     r12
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
.if_tables:
    ; быстрые таблицы по тем же счётчикам и символам, что собрали построители
    lea     rdi, [inf_lit_counts]
    lea     rsi, [inf_lit_sym]
    lea     rdx, [inf_fast_lit]
    call    inf_fast_build
    lea     rdi, [inf_dist_counts]
    lea     rsi, [inf_dist_sym]
    lea     rdx, [inf_fast_dist]
    call    inf_fast_build
    ; адреса таблиц и символов литералов — в callee-saved регистрах на весь
    ; блок: горячий цикл символов их не перезагружает (срез 25а)
    lea     r12, [inf_fast_lit]
    lea     r13, [inf_lit_sym]
    lea     r14, [inf_lit_counts]
.if_sym:
    cmp     dword [inf_err], 0
    jne     .if_bad
    mov     r8, [inf_acc]           ; битовый аккумулятор, его длина, указатель
    mov     r9, [inf_cnt]           ; вывода и указатель входа — в регистрах,
    mov     r10, [inf_out]          ; а не в .bss: на символ было четыре
    mov     rbx, [inf_in]           ; обмена с памятью
    mov     rbp, [inf_in_end]
    jmp     .if_sym_fill
    ; Цикл символа: таблица на 9 бит, литерал пишется прямо в вывод.
.if_sym_loop:
    mov     rax, r8
    and     eax, 0x1FF
    mov     r11d, [r12 + rax * 4]   ; запись таблицы литералов и длин
    mov     ecx, r11d
    shr     ecx, 16                 ; длина кода (выше 24 бит в записи нули)
    test    cl, cl
    jz      .if_sym_slow            ; код длиннее девяти бит — медленный путь
    shr     r8, cl                  ; код израсходован
    sub     r9, rcx
    movzx   eax, r11w               ; символ — младшие 16 бит записи
    cmp     eax, 256
    jae     .if_sym_other
    cmp     r10, [inf_out_end]      ; литерал пишется только ниже предела
    jae     .if_sym_full
    mov     [r10], al
    inc     r10
    ; догрузка: пока в аккумуляторе меньше девяти бит. Четыре байта берутся
    ; одним чтением — тогда догрузка случается раз на пять символов, а не на
    ; каждый (восьмибитные коды фиксированного блока съедают по восемь бит).
.if_sym_fill:
    cmp     r9, 9
    jae     .if_sym_loop
    mov     rax, rbp
    sub     rax, rbx                ; сколько байт входа осталось
    jbe     .if_sym_slow            ; вход исчерпан — прежний медленный путь
    cmp     rax, 4
    jb      .if_sym_fill1
    mov     eax, [rbx]
    add     rbx, 4
    mov     rcx, r9
    shl     rax, cl
    or      r8, rax
    add     r9, 32
    jmp     .if_sym_loop
.if_sym_fill1:
    movzx   eax, byte [rbx]         ; у конца входа — по байту
    inc     rbx
    mov     rcx, r9
    shl     rax, cl
    or      r8, rax
    add     r9, 8
    jmp     .if_sym_loop
.if_sym_other:                      ; 256 — конец блока, 257..285 — длина
    mov     [inf_acc], r8           ; дальше — общий путь по .bss
    mov     [inf_cnt], r9
    mov     [inf_out], r10
    mov     [inf_in], rbx
    cmp     eax, 256
    je      .if_next
    cmp     eax, 286
    jae     .if_lit_bad
.if_match:
    sub     eax, 257
    mov     r9d, eax                ; индекс символа длины
    movzx   esi, byte [len_extra + r9]
    call    get_bits
    movzx   edx, word [len_base + r9 * 2]
    add     eax, edx
    mov     [fx_len], eax
    lea     rdi, [inf_fast_dist]
    lea     rsi, [inf_dist_sym]
    lea     rdx, [inf_dist_counts]
    call    inf_fast_decode
    cmp     dword [inf_err], 0
    jne     .if_bad
    mov     r9d, [dist_base + rax * 4]
    movzx   esi, byte [dist_extra + rax]
    call    get_bits
    add     eax, r9d
    mov     esi, eax
    mov     edi, [fx_len]
    call    inf_copy_match
    jmp     .if_sym
.if_sym_slow:
    ; прежний путь inf_fast_decode: хвост короче девяти бит, исчерпанный вход
    ; или код длиннее девяти бит. Состояние возвращается в .bss.
    mov     [inf_acc], r8
    mov     [inf_cnt], r9
    mov     [inf_out], r10
    mov     [inf_in], rbx
    mov     rdi, r12
    mov     rsi, r13
    mov     rdx, r14
    call    inf_fast_decode
    cmp     eax, -1                 ; ошибка: код уже в inf_err
    je      .if_bad
    cmp     eax, 256
    je      .if_next
    jb      .if_lit
    cmp     eax, 286
    jae     .if_lit_bad
    jmp     .if_match
.if_sym_full:
    mov     [inf_out], r10          ; вывод не влез в предел inflate_lim
    mov     [inf_in], rbx
.if_full:                           ; та же точка и у литерала медленного пути
    mov     dword [inf_err], 9
    jmp     .if_bad
.if_lit:
    mov     rdx, [inf_out]
    cmp     rdx, [inf_out_end]      ; литерал пишется только ниже предела
    jae     .if_full
    mov     [rdx], al
    inc     qword [inf_out]
    jmp     .if_sym
.if_dyn:
    call    inf_dynamic_tables
    jmp     .if_tables
.if_lit_bad:
    mov     dword [inf_err], 5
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
