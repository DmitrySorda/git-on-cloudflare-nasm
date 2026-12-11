; Деревья, annotated tag и поиск по objects.idx: примитивы cat-file,
; mktree, show и ls-tree.
; Слой работает только с буферами в памяти: системных вызовов и файлов нет,
; изменяемого состояния в .bss нет — каждая функция полностью определяется
; аргументами (перечисление дерева — курсором).
;
; Контракты (docs/CONTRACT.md):
;   tree_next_entry:    RDI = тело дерева, RSI = длина, RDX = курсор (0 в
;                       первый раз). RAX = указатель на имя, RCX = длина
;                       имени, R8 = режим, R9 = указатель на 20 байт SHA,
;                       RDX = курсор следующего вызова. RAX = 0 — записей не
;                       осталось; RAX = -1 — запись не по формату
;                       "режим SP имя NUL SHA": нет пробела, NUL или 20 байт
;                       SHA до конца тела, пустое имя, режим не восьмеричное.
;                       Режим — число, разобранное из восьмеричной записи,
;                       как strtoul(..., 8) у git: "100644" даёт 0100644 =
;                       33188, "40000" — 040000 = 16384. Пустое тело —
;                       дерево без записей (RAX = 0), как у пустого дерева git.
;   tree_find_entry:    RDI = тело дерева, RSI = длина, RDX = имя, RCX = длина
;                       имени. RAX = 1 — найдено: R8 = режим, R9 = указатель
;                       на 20 байт SHA; 0 — не найдено; -1 — тело не дерево.
;                       Имя сравнивается побайтно, как в файле дерева: без
;                       учёта регистра нет, нормализации нет.
;   tag_field:          RDI = тело annotated tag, RSI = длина, RDX = ключевое
;                       слово, RCX = его длина. RAX = указатель на значение,
;                       R8 = длина значения до конца строки; RAX = 0 — поля
;                       нет. Разбор идёт до первой пустой строки (дальше тело
;                       сообщения), ключевое слово учитывается только в начале
;                       строки и только если за ним один пробел-разделитель:
;                       значение — остаток строки после него.
;   odb_gitidx_find (срез 23a): RDI = содержимое .idx пака (pack-format, версия
;                       2), RSI = длина, RDX = указатель на 20 байт ключа —
;                       двоичного SHA. RAX = 1 — найдено: R8 = смещение
;                       объекта в .pack (64 бита), R9 = 1, если смещение
;                       взято из таблицы больших смещений, иначе 0; RAX = 0 —
;                       ключа нет; RAX = -1 — данные не годятся. Проверки
;                       «не годятся», по порядку: длина меньше 8 + 256*4 + 40
;                       (магия, версия, fanout и трейлер индекса); магия не
;                       "\377tOc"; версия не 2; длина меньше
;                       8 + 1024 + 28*N + 40 при N = fanout[255]; fanout
;                       убывает (двоичный поиск без неубывающего fanout не
;                       определён); номер в таблице больших смещений выводит
;                       запись за конец файла. Поиск — двоичный: сначала
;                       диапазон по первому байту ключа из fanout, затем
;                       деление пополам по 20-байтным именам, как у git;
;                       линейного прохода нет. Байты за пределами [0, длина)
;                       не читаются.
;   odb_gitidx_prefix_range (срез 24a): RDI = содержимое .idx пака (версия 2),
;                       RSI = длина, RDX = префикс SHA в hex (ASCII), RCX =
;                       длина префикса 4..40. RAX = 1 — диапазон имён найден:
;                       R8 = номер первого совпадающего имени в таблице имён,
;                       R9 = номер за последним, RDX = число совпадений
;                       (R9 - R8); RAX = 0 — ни одного (R8, R9, RDX = 0);
;                       -1 — данные не годятся (R8, R9, RDX = 0). Проверки —
;                       те же, что у odb_gitidx_find, плюс длина префикса вне
;                       4..40 и не hex-символ. Два двоичных поиска по
;                       20-байтным именам: нижняя граница (первое имя не
;                       меньше префикса) и верхняя (первое имя больше);
;                       диапазон по первому байту префикса берётся из fanout.
;                       Сравнение побайтное по hex-символам префикса:
;                       нечётная длина — половина байта (старший nibble
;                       последнего байта), как у неполного сокращения git.
;                       Стек не используется, .bss нет, callee-saved не
;                       меняются; байты за [0, длина) не читаются.
;   odb_idx_find:       RDI = содержимое objects.idx, RSI = длина, RDX = 40 hex.
;                       RAX = 1 — найдено: RDX = тип (1..4), RCX = смещение,
;                       R8 = размер; 0 — объекта нет; -1 — встретилась
;                       неверная строка (формат — как у odb_idx_parse_line):
;                       поиск прекращается, дальнейшие строки не смотрятся.
;                       Линейный проход по строкам; 40 hex сверяются побайтно.
;   tag_target (срез 11): RDI = запрос {0: тело annotated tag, 8: длина,
;               16: буфер на 20 байт}. RAX = 1 — в буфере двоичный SHA цели
;               из строки «object <40 hex>», RDX = тип цели (1 commit, 2 tree,
;               3 blob, 4 tag) из строки «type <имя>»; 0 — это не annotated
;               tag или поля object/type нет/не разбираются. Поля ищутся
;               tag_field в заголовке до первой пустой строки (порядок строк
;               не важен); объект — ровно 40 hex до конца строки, имя типа —
;               ровно «commit»/«tree»/«blob»/«tag». git 2.53.0 тег без
;               «type» (и с неизвестным именем типа) считает неразбираемым:
;               `rev-parse <тег>^{}` — код 128 «unknown revision»,
;               `rev-list` — «fatal: bad object», `fsck --strict` —
;               «object could not be parsed», `update-ref` на такой объект
;               ссылку не создаёт («nonexistent object»), при этом
;               `cat-file -t` всё равно отвечает «tag» (опыт —
;               build/exp_capi2_git_rules.log и build/exp_capi2_tagprobe.log).
;   odb_shortest_unique (срез 11): RDI = запрос {0: objects.idx, 8: длина,
;               16: 40 hex, 24: адрес результата}. RAX = 1 — в результате
;               длина L кратчайшего однозначного префикса в hex-символах;
;               0 — объекта нет (результат обнулён); -1 — неверная строка
;               индекса (результат обнулён). Стартовая длина — правило git:
;               (msb(число объектов) + 1 + 3) / 4, но не меньше 7 (опыт
;               git 2.53.0: `rev-parse --short` и `-c core.abbrev=auto
;               rev-parse --short` дают 7 при 1..65536 объектах, где формула
;               даёт 1..5; число объектов берётся по строкам индекса, так
;               что повтор SHA считается строкой, — на стартовую длину это
;               не влияет, пока строк меньше 2^28); затем длина растёт до
;               LCP + 1, где LCP —
;               наибольший общий префикс с ДРУГИМ объектом индекса; больше
;               40 длина быть не может: у разных объектов LCP < 40, а
;               стартовая длина < 40. Сравнение hex без учёта регистра, как у git
;               (OR 0x20 достаточно для 0-9a-fA-F); повторы одной строки
;               (тот же SHA дважды) — один объект, а не два.
;   odb_prefix_candidates (срез 16): RDI = запрос {0: ключи (20 байт × N
;               по возрастанию), 8: N, 16: префикс hex, 24: длина префикса в
;               hex (4..40), 32: буфер результата (20 байт × M), 40: M}.
;               RAX = сколько ОБЪЕКТОВ начинаются с префикса (повтор ключа —
;               тот же объект); в буфер идут первые min(RAX, M) по
;               возрастанию; -1 — пустой набор, длина вне 4..40 или в
;               префиксе не hex. Кандидаты в отсортированном наборе — один
;               интервал, его и находит двоичный поиск; строки диагностики
;               печатает драйвер.
;   odb_find_prefix (срез 11): RDI = запрос {0: objects.idx, 8: длина,
;               16: префикс hex, 24: длина префикса, 32: буфер на 20 байт}.
;               RAX = число совпадений: 0 — нет, 1 — одно (буфер заполнен
;               двоичным SHA), 2 — два и больше (неоднозначно; поиск не
;               прекращается, чтобы не пропустить неверную строку); -1 —
;               неверная строка индекса; -2 — префикс короче 4 hex или
;               содержит не hex. Префикс длиннее 40 hex не совпадает ни с
;               чем (0); совпадают только разные объекты, повтор SHA в
;               индексе — одно совпадение.
;   odb_resolve_deref (срез 11): RDI = запрос {0: idx, 8: длина idx,
;               16: таблица гнёзд, 24: число бит n, 32: 40 hex, 40: буфер на
;               20 байт, 48: предел шагов, 56: callback чтения тела, 64:
;               контекст callback'а, 72: буфер тела тега, 80: вместимость}.
;               Раскладка повторяет odb_get_hashed (idx, таблица, биты,
;               40 hex, callback, контекст) и добавляет буфер тела тега:
;               тело читается тем же callback'ом, что у odb_get (RDI =
;               контекст, RSI = смещение в objects.bin, RDX = буфер, RCX =
;               длина, RAX = прочитано или отрицательное). RAX = 1 — в
;               буфере двоичный SHA итогового объекта, RDX = его тип;
;               0 — объекта нет (на любом шаге); -1 — неверные данные
;               (неверная строка индекса, неверный 40 hex, тело тега не
;               разбирается tag_target);
;               -4 — тело тега не влезло во вместимость буфера (вызывающий
;               повторяет с буфером больше; раньше сливалось с -1, срез 15);
;               -2 — предел шагов (цепочка тегов длиннее предела или цикл);
;               -3 — отказ callback'а (отрицательный ответ или дочитано не
;               столько, сколько просили). Предел шагов — наибольшее число
;               разыменований тега: цепочка из 5 тегов при пределе 2 даёт -2,
;               при пределе 5 и больше — итоговый объект. Тип из строки
;               «type» не сверяется с типом строки индекса: контракт этого
;               не требует.
;
; Порядок записей в дереве — как в файле: git сортирует записи так, что имя
; каталога сравнивается как имя с добавленным '/' (base_name_compare в
; tree-walk.c), поэтому файл "ad." стоит перед каталогом "ad", а "adz" —
; после. Функции порядок не проверяют: они перечисляют файл как есть.
;
; Callee-saved регистры (RBX, RBP, R12-R15) не изменяются; байты за пределами
; [вход, вход + длина) не читаются. Стек используется в tree_find_entry
; (сохранение аргументов на время перечисления) и в odb_idx_find (там же
; позиция строки); только точечными push/pop, без кадров.

; Стек нового слоя: tag_target (5 push), odb_shortest_unique (6 push и
; 24 байта кадра), odb_find_prefix (6 push и 40 байт кадра) и
; odb_resolve_deref (6 push и 136 байт кадра: 40 hex текущего объекта, запрос
; odb_idx_hash_find, запрос tag_target, смещение и размер тела тега); везде
; перед call RSP кратен 16. odb_idx_line_chk не зовёт ничего и стек не трогает.

default rel

global tree_next_entry
global tree_next_entry_end
global tree_find_entry
global tree_find_entry_end
global tag_field
global tag_field_end
global tag_target
global tag_target_end
global odb_idx_find
global odb_idx_find_end
global odb_gitidx_find
global odb_gitidx_find_end
global odb_gitidx_prefix_range
global odb_gitidx_prefix_range_end
global odb_shortest_unique
global odb_shortest_unique_end
global odb_find_prefix
global odb_find_prefix_end
global odb_prefix_candidates
global odb_prefix_candidates_end
global odb_shortest_prefix
global odb_shortest_prefix_end
global odb_resolve_deref
global odb_resolve_deref_end

extern odb_idx_parse_line
extern odb_idx_hash_find
extern sha_hex_to_bin
extern sha_bin_to_hex

section .rodata align=16

; 1 — hex-символ, 0 — не hex. Нужна проверке строки индекса в
; odb_idx_line_chk: без неё пришлось бы звать odb_idx_parse_line на каждой
; строке, а это перегревает харнесс (грабля № 17).
odb_hex_tab:
    times 48 db 0                                           ; 0x00-0x2F
    db 1, 1, 1, 1, 1, 1, 1, 1, 1, 1                         ; '0'-'9'
    times 7 db 0                                            ; 0x3A-0x40
    db 1, 1, 1, 1, 1, 1                                     ; 'A'-'F'
    times 26 db 0                                           ; 0x47-0x60
    db 1, 1, 1, 1, 1, 1                                     ; 'a'-'f'
    times 153 db 0                                          ; 0x67-0xFF

; Ключевые слова tag_target: без NUL — длина задаётся явно.
odb_tagk_object: db "object"
odb_tagk_type:   db "type"

section .text align=16

; Следующая запись дерева: RAX, RCX, R8, R9, RDX по контракту.
tree_next_entry:
    lea     r10, [rdi + rsi]       ; конец тела
    mov     r11, rdx
    test    r11, r11
    jnz     .tne_cursor
    mov     r11, rdi               ; первый вызов: курсор 0 — начало тела
.tne_cursor:
    cmp     r11, r10
    jae     .tne_none              ; записи кончились
    xor     r8d, r8d               ; режим
    xor     ecx, ecx               ; число восьмеричных цифр режима
.tne_mode:
    cmp     r11, r10
    jae     .tne_bad               ; пробела до конца тела нет
    movzx   eax, byte [r11]
    cmp     al, ' '
    je      .tne_mode_end
    cmp     al, '0'
    jb      .tne_bad               ; байт ниже '0' — не восьмеричная цифра
    cmp     al, '7'
    ja      .tne_bad               ; '8', '9' и прочее — не octal
    shl     r8, 3
    sub     eax, '0'
    add     r8, rax
    inc     ecx
    inc     r11
    jmp     .tne_mode
.tne_mode_end:
    test    ecx, ecx
    jz      .tne_bad               ; пробел в начале записи: режима нет
    lea     rax, [r11 + 1]         ; имя записи
    inc     r11
.tne_name:
    cmp     r11, r10
    jae     .tne_bad               ; NUL до конца тела нет
    cmp     byte [r11], 0
    je      .tne_name_end
    inc     r11
    jmp     .tne_name
.tne_name_end:
    mov     rcx, r11
    sub     rcx, rax               ; длина имени
    jz      .tne_bad               ; пустое имя
    inc     r11                    ; первый байт SHA
    lea     rdx, [r11 + 20]
    cmp     rdx, r10
    ja      .tne_bad               ; 20 байт SHA до конца тела нет
    mov     r9, r11
    ret
.tne_none:
    xor     eax, eax
    mov     rdx, r10
    ret
.tne_bad:
    mov     rax, -1
    mov     rdx, r10
    ret
tree_next_entry_end:

; Запись дерева по имени: RAX = 1 / 0 / -1 по контракту.
tree_find_entry:
    push    rdi                    ; тело
    push    rsi                    ; длина
    push    rdx                    ; имя
    push    rcx                    ; длина имени
    xor     edx, edx               ; курсор: 0 — первый вызов
.tfe_loop:
    mov     rdi, [rsp + 24]
    mov     rsi, [rsp + 16]
    call    tree_next_entry
    cmp     rax, -1
    je      .tfe_bad
    test    rax, rax
    jz      .tfe_none
    cmp     rcx, [rsp]             ; длины имён не равны — имя не то
    jne     .tfe_loop
    mov     r10, [rsp + 8]         ; искомое имя
    xor     r11d, r11d
.tfe_cmp:
    cmp     r11, rcx
    jae     .tfe_found
    movzx   edi, byte [rax + r11]
    cmp     dil, [r10 + r11]
    jne     .tfe_loop
    inc     r11
    jmp     .tfe_cmp
.tfe_found:
    mov     eax, 1
    add     rsp, 32
    ret
.tfe_none:
    xor     eax, eax
    add     rsp, 32
    ret
.tfe_bad:
    mov     rax, -1
    add     rsp, 32
    ret
tree_find_entry_end:

; Поле annotated tag: RAX = значение, R8 = длина; 0 — поля нет.
tag_field:
    lea     r10, [rdi + rsi]       ; конец тела
    mov     r11, rdi               ; начало текущей строки
.tgf_line:
    cmp     r11, r10
    jae     .tgf_none              ; тела кончились
    mov     r9, r11
.tgf_eol:
    cmp     r9, r10
    jae     .tgf_eol_end
    cmp     byte [r9], 10
    je      .tgf_eol_end
    inc     r9
    jmp     .tgf_eol
.tgf_eol_end:
    mov     rsi, r9
    sub     rsi, r11               ; длина строки без '\n'
    jz      .tgf_none              ; пустая строка: заголовки кончились
    cmp     rsi, rcx
    jbe     .tgf_skip              ; короче "ключевое слово + пробел"
    xor     r8d, r8d
.tgf_kw:
    cmp     r8, rcx
    jae     .tgf_kw_end
    movzx   eax, byte [r11 + r8]
    cmp     al, [rdx + r8]
    jne     .tgf_skip              ; строка начинается с другого слова
    inc     r8
    jmp     .tgf_kw
.tgf_kw_end:
    cmp     byte [r11 + rcx], ' '
    jne     .tgf_skip              ; за словом не пробел
    lea     rax, [r11 + rcx + 1]
    mov     r8, r9
    sub     r8, rax                ; значение до конца строки
    ret
.tgf_skip:
    mov     r11, r9
    cmp     r11, r10
    jae     .tgf_none
    inc     r11                    ; через '\n'
    jmp     .tgf_line
.tgf_none:
    xor     eax, eax
    xor     r8d, r8d
    ret
tag_field_end:

; Поиск 40 hex в objects.idx: RAX = 1 / 0 / -1 по контракту.
odb_idx_find:
    push    rdi                    ; начало данных
    push    rsi                    ; длина
    push    rdx                    ; 40 hex запроса
    push    rdi                    ; позиция текущей строки
.oif_loop:
    mov     rdi, [rsp]             ; начало строки
    mov     rsi, [rsp + 24]
    add     rsi, [rsp + 16]        ; конец данных
    cmp     rdi, rsi
    jae     .oif_none              ; строк не осталось
    call    odb_idx_parse_line
    test    rax, rax
    jz      .oif_bad               ; неверная строка прекращает поиск
    mov     r9, [rsp + 8]          ; 40 hex запроса
    xor     r10d, r10d
.oif_cmp:
    cmp     r10d, 40
    jae     .oif_found
    mov     r11b, [rax + r10]
    cmp     r11b, [r9 + r10]
    jne     .oif_next
    inc     r10d
    jmp     .oif_cmp
.oif_next:
    mov     r10, [rsp]             ; до '\n' или до конца данных
    mov     r11, [rsp + 24]
    add     r11, [rsp + 16]
.oif_eol:
    cmp     r10, r11
    jae     .oif_eol_end
    cmp     byte [r10], 10
    je      .oif_eol_end
    inc     r10
    jmp     .oif_eol
.oif_eol_end:
    cmp     r10, r11
    jae     .oif_store             ; '\n' нет: строка была последней
    inc     r10
.oif_store:
    mov     [rsp], r10
    jmp     .oif_loop
.oif_found:
    mov     eax, 1
    add     rsp, 32
    ret
.oif_none:
    xor     eax, eax
    add     rsp, 32
    ret
.oif_bad:
    mov     rax, -1
    add     rsp, 32
    ret
odb_idx_find_end:

; Поиск в .idx v2 пака: RAX = 1 / 0 / -1 по контракту, смещение — в R8,
; признак большой таблицы — в R9. Без стека: состояние — в регистрах,
; callee-saved не трогаются. Раскладка v2 (pack-format, «Pack Index File v2»):
; 8 байт магии и версии, fanout 256*4, N имён по 20, N CRC по 4, N смещений
; по 4 (старший бит — «смотри таблицу больших смещений») и, если есть, записи
; по 8; за ними 40 байт трейлера — SHA пака и SHA самого индекса.
%define GITIDX_HEAD 1032               ; 8 (магия, версия) + 256*4 (fanout)
%define GITIDX_TRAIL 40                ; SHA пака и SHA индекса
%define GITIDX_NAMES 1032              ; таблица имён начинается сразу за fanout
%define GITIDX_REC 28                  ; 20 (имя) + 4 (CRC) + 4 (смещение) на запись
odb_gitidx_find:
    cmp     rsi, GITIDX_HEAD + GITIDX_TRAIL
    jb      .ogif_bad              ; короче шапки с трейлером
    cmp     dword [rdi], 0x634F74FF ; магия "\377tOc"
    jne     .ogif_bad
    mov     eax, [rdi + 4]
    bswap   eax                    ; версия big-endian
    cmp     eax, 2
    jne     .ogif_bad              ; версия не 2
    mov     ecx, [rdi + GITIDX_HEAD - 4] ; fanout[255] = число объектов N
    bswap   ecx
    mov     rax, rcx
    imul    rax, GITIDX_REC        ; N*20 + N*4 + N*4
    add     rax, GITIDX_HEAD + GITIDX_TRAIL
    cmp     rax, rsi
    ja      .ogif_bad              ; длины меньше fanout + N*28 + трейлер
    ; fanout не убывает: иначе двоичный поиск по нему не определён
    mov     r11d, [rdi + 8]
    bswap   r11d                   ; fanout[0]
    mov     eax, 1
.ogif_fan:
    cmp     eax, 256
    jae     .ogif_range
    mov     r10d, [rdi + 8 + rax * 4]
    bswap   r10d
    cmp     r10, r11
    jb      .ogif_bad              ; fanout убывает
    mov     r11, r10
    inc     eax
    jmp     .ogif_fan
.ogif_range:
    ; диапазон имён по первому байту ключа: fanout[байт-1]..fanout[байт]
    movzx   eax, byte [rdx]
    test    eax, eax
    jz      .ogif_lo0
    lea     r10, [rax - 1]
    mov     r8d, [rdi + 8 + r10 * 4]
    bswap   r8d                    ; lo = fanout[байт-1]
    jmp     .ogif_hi
.ogif_lo0:
    xor     r8d, r8d               ; байт 0x00: lo = 0
.ogif_hi:
    mov     r9d, [rdi + 8 + rax * 4]
    bswap   r9d                    ; hi = fanout[байт]
.ogif_loop:
    cmp     r8, r9
    jae     .ogif_none             ; диапазон пуст: ключа нет
    mov     r10, r9
    sub     r10, r8
    shr     r10, 1
    add     r10, r8                ; середина диапазона
    imul    r11, r10, 20
    lea     r11, [rdi + r11 + GITIDX_NAMES] ; имя по середине
    xor     ecx, ecx
.ogif_cmp:
    cmp     ecx, 20
    jae     .ogif_hit              ; 20 байт совпали
    mov     al, [r11 + rcx]
    cmp     al, [rdx + rcx]
    jb      .ogif_less             ; имя меньше ключа
    ja      .ogif_greater          ; имя больше ключа
    inc     ecx
    jmp     .ogif_cmp
.ogif_less:
    lea     r8, [r10 + 1]          ; искать правее
    jmp     .ogif_loop
.ogif_greater:
    mov     r9, r10                ; искать левее
    jmp     .ogif_loop
.ogif_hit:
    mov     ecx, [rdi + GITIDX_HEAD - 4] ; N — для адресов таблиц за именами
    bswap   ecx
    mov     r11, rcx
    imul    r11, 24                ; 20 (имена) + 4 (CRC) на запись
    lea     r11, [rdi + r11 + GITIDX_NAMES] ; таблица 32-битных смещений
    mov     eax, [r11 + r10 * 4]
    bswap   eax
    test    eax, eax
    js      .ogif_large            ; старший бит: смещение в большой таблице
    mov     r8d, eax               ; смещение в .pack
    xor     r9d, r9d               ; не из большой таблицы
    mov     eax, 1
    ret
.ogif_large:
    and     eax, 0x7FFFFFFF        ; номер записи большой таблицы
    mov     r9, rcx
    imul    r9, GITIDX_REC
    add     r9, GITIDX_HEAD + 8 + GITIDX_TRAIL ; шапка, запись и трейлер
    lea     r9, [r9 + rax * 8]
    cmp     r9, rsi
    ja      .ogif_bad              ; большая таблица за границей файла
    lea     r11, [r11 + rcx * 4]   ; начало таблицы больших смещений
    mov     r8, [r11 + rax * 8]    ; 8 байт big-endian
    bswap   r8
    mov     r9d, 1                 ; смещение из большой таблицы
    mov     eax, 1
    ret
.ogif_none:
    xor     eax, eax
    ret
.ogif_bad:
    mov     rax, -1
    ret
odb_gitidx_find_end:

; Диапазон имён .idx v2 по префиксу SHA (срез 24a): RAX = 1 / 0 / -1,
; R8 = номер первого имени, R9 = номер за последним, RDX = число совпадений.
; Два двоичных поиска (нижняя и верхняя граница) по 20-байтным именам;
; сравнение — побайтное по hex-символам префикса, нечётная длина — половина
; байта. Ни стека, ни .bss: состояние — в регистрах (RDI — база .idx,
; R8/R10 — окно поиска, R9 — конец области полных пар префикса, RDX — конец
; окна и первое имя на время поисков, RSI — имя, R11 — курсор hex,
; RAX (AX) — значение hex-символов), callee-saved не трогаются.
;
; GITIDX_HEXVAL: значение hex-символа (0..15) на месте. Символ заведомо hex:
; OR 0x20 переводит 'A'..'F' в 'a'..'f' и не портит '0'..'9' (у цифр бит 0x20
; уже стоит), дальше '0'..'9' отличимы от 'a'..'f' по результату вычитания.
; Регистр — параметр макроса (al или ah).
%macro GITIDX_HEXVAL 1
    or      %1, 0x20
    sub     %1, '0'
    cmp     %1, 9
    jbe     %%digit
    sub     %1, 0x27               ; 'a' - '0' - 10
%%digit:
%endmacro

; GITIDX_CMPNAME: сравнение имени .idx с префиксом. Вход: RSI = имя (20 байт),
; RCX = длина префикса в hex, R9 = начало + 2*floor(длина/2) — конец области
; полных пар префикса. Выход — переход на %1 (имя меньше префикса), %2 (имя
; больше), %3 (первые символы совпали). Меняет RAX и R11; RSI продвигается на
; число сверенных байт.
%macro GITIDX_CMPNAME 3
    mov     eax, ecx
    and     eax, -2
    neg     rax
    lea     r11, [r9 + rax]        ; курсор hex: начало полных пар
%%pair:
    cmp     r11, r9
    jae     %%tail
    mov     ax, word [r11]         ; al = старший hex-символ, ah = младший
    GITIDX_HEXVAL al
    GITIDX_HEXVAL ah
    shl     al, 4
    or      ah, al                 ; ожидаемый байт имени
    cmp     ah, byte [rsi]
    ja      %1                     ; байт префикса больше — имя меньше
    jb      %2                     ; байт префикса меньше — имя больше
    inc     rsi
    add     r11, 2
    jmp     %%pair
%%tail:
    test    cl, 1
    jz      %3                     ; чётная длина: все байты совпали
    movzx   eax, byte [r11]        ; непарный последний hex-символ
    GITIDX_HEXVAL al
    shl     al, 4
    movzx   eax, al                ; ожидаемый старший nibble: 0x00..0xF0
    movzx   r11d, byte [rsi]       ; байт имени; курсор hex больше не нужен
    cmp     r11d, eax
    jb      %1                     ; nibble имени меньше
    add     eax, 0x10              ; 0x10..0x100 — за любым байтом при 0xF0
    cmp     r11d, eax
    jae     %2                     ; nibble имени больше
    jmp     %3
%endmacro

odb_gitidx_prefix_range:
    ; префикс: длина 4..40 hex и только hex-символы
    cmp     rcx, 4
    jb      .ogipr_bad             ; короче минимального сокращения git
    cmp     rcx, 40
    ja      .ogipr_bad             ; длиннее полного имени
    xor     eax, eax
.ogipr_hex:
    cmp     rax, rcx
    jae     .ogipr_head
    movzx   r10d, byte [rdx + rax]
    lea     r11d, [r10 - '0']
    cmp     r11d, 9
    jbe     .ogipr_hex_next        ; '0'..'9'
    or      r10b, 0x20             ; 'A'..'F' → 'a'..'f'
    sub     r10b, 'a'
    cmp     r10b, 5
    ja      .ogipr_bad             ; не hex-символ
.ogipr_hex_next:
    inc     rax
    jmp     .ogipr_hex
.ogipr_head:
    ; проверки файла — те же, что у odb_gitidx_find
    cmp     rsi, GITIDX_HEAD + GITIDX_TRAIL
    jb      .ogipr_bad             ; короче шапки с трейлером
    cmp     dword [rdi], 0x634F74FF ; магия "\377tOc"
    jne     .ogipr_bad
    mov     eax, [rdi + 4]
    bswap   eax                    ; версия big-endian
    cmp     eax, 2
    jne     .ogipr_bad             ; версия не 2
    mov     eax, [rdi + GITIDX_HEAD - 4] ; fanout[255] = число объектов N
    bswap   eax
    mov     r8d, eax
    imul    rax, rax, GITIDX_REC
    add     rax, GITIDX_HEAD + GITIDX_TRAIL
    cmp     rax, rsi
    ja      .ogipr_bad             ; длины меньше fanout + N*28 + трейлер
    mov     r11d, [rdi + 8]
    bswap   r11d                   ; fanout[0]
    mov     eax, 1
.ogipr_fan:
    cmp     eax, 256
    jae     .ogipr_first
    mov     r10d, [rdi + 8 + rax * 4]
    bswap   r10d
    cmp     r10, r11
    jb      .ogipr_bad             ; fanout убывает
    mov     r11, r10
    inc     eax
    jmp     .ogipr_fan
.ogipr_first:
    ; конец области полных пар префикса: начало + 2*floor(длина/2)
    mov     rax, rcx
    and     rax, -2
    lea     r9, [rdx + rax]
    ; первый байт префикса: (nib(hex[0]) << 4) | nib(hex[1])
    movzx   eax, byte [rdx]
    GITIDX_HEXVAL al
    shl     al, 4
    mov     ah, al
    mov     al, [rdx + 1]
    GITIDX_HEXVAL al
    or      ah, al
    movzx   eax, ah
    ; диапазон имён по первому байту: fanout[байт-1]..fanout[байт]
    test    eax, eax
    jz      .ogipr_lo0
    lea     r11, [rax - 1]
    mov     r8d, [rdi + 8 + r11 * 4]
    bswap   r8d                    ; lo
    jmp     .ogipr_hi0
.ogipr_lo0:
    xor     r8d, r8d               ; байт 0x00: lo = 0
.ogipr_hi0:
    mov     r10d, [rdi + 8 + rax * 4]
    bswap   r10d                   ; hi
    mov     rdx, r10               ; hi0 переживёт первый поиск
    ; нижняя граница: первое имя не меньше префикса
.ogipr_lower:
    cmp     r8, r10
    jae     .ogipr_lower_done
    mov     r11, r8
    add     r11, r10
    shr     r11, 1                 ; середина окна
    imul    r11, r11, 20
    lea     rsi, [rdi + r11 + GITIDX_NAMES] ; имя по середине
    GITIDX_CMPNAME .ogipr_l_less, .ogipr_l_high, .ogipr_l_high
.ogipr_l_less:                     ; имя меньше префикса: искать правее
    mov     rax, r8
    add     rax, r10
    shr     rax, 1
    lea     r8, [rax + 1]
    jmp     .ogipr_lower
.ogipr_l_high:                     ; имя не меньше: граница не правее середины
    mov     rax, r8
    add     rax, r10
    shr     rax, 1
    mov     r10, rax
    jmp     .ogipr_lower
.ogipr_lower_done:
    shl     rdx, 32
    or      rdx, r8                ; RDX = нижняя граница | hi0 << 32
    mov     r10, rdx
    shr     r10, 32                ; окно верхнего поиска: [граница, hi0)
    ; верхняя граница: первое имя больше префикса
.ogipr_upper:
    cmp     r8, r10
    jae     .ogipr_upper_done
    mov     r11, r8
    add     r11, r10
    shr     r11, 1
    imul    r11, r11, 20
    lea     rsi, [rdi + r11 + GITIDX_NAMES]
    GITIDX_CMPNAME .ogipr_u_low, .ogipr_u_high, .ogipr_u_low
.ogipr_u_low:                      ; имя не больше префикса: искать правее
    mov     rax, r8
    add     rax, r10
    shr     rax, 1
    lea     r8, [rax + 1]
    jmp     .ogipr_upper
.ogipr_u_high:                     ; имя больше префикса
    mov     rax, r8
    add     rax, r10
    shr     rax, 1
    mov     r10, rax
    jmp     .ogipr_upper
.ogipr_upper_done:
    mov     r8d, edx               ; первое совпадающее имя
    mov     r9, r10                ; номер за последним
    mov     rdx, r9
    sub     rdx, r8                ; число совпадений
    test    rdx, rdx
    jz      .ogipr_none
    mov     eax, 1
    ret
.ogipr_none:
    xor     r8d, r8d
    xor     r9d, r9d
    xor     edx, edx
    xor     eax, eax
    ret
.ogipr_bad:
    xor     r8d, r8d
    xor     r9d, r9d
    xor     edx, edx
    mov     rax, -1
    ret
odb_gitidx_prefix_range_end:

; Цель annotated tag: RAX = 1 / 0, RDX = тип цели 1..4.
tag_target:
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    mov     rbx, [rdi]             ; тело тега
    mov     r12, [rdi + 8]         ; длина
    mov     r13, [rdi + 16]        ; буфер на 20 байт
    mov     rdi, rbx
    mov     rsi, r12
    lea     rdx, [odb_tagk_object]
    mov     ecx, 6
    call    tag_field
    test    rax, rax
    jz      .tt_bad                ; строки object нет
    cmp     r8, 40
    jne     .tt_bad                ; не ровно 40 hex до конца строки
    mov     r14, rax               ; 40 hex цели
    mov     rdi, rbx
    mov     rsi, r12
    lea     rdx, [odb_tagk_type]
    mov     ecx, 4
    call    tag_field
    test    rax, rax
    jz      .tt_bad                ; строки type нет
    cmp     r8, 6
    je      .tt_commit
    cmp     r8, 4
    je      .tt_short
    cmp     r8, 3
    je      .tt_tag
    jmp     .tt_bad                ; имя типа другой длины
.tt_commit:
    cmp     dword [rax], 0x6D6D6F63         ; "comm"
    jne     .tt_bad
    cmp     word [rax + 4], 0x7469          ; "it"
    jne     .tt_bad
    mov     r15d, 1
    jmp     .tt_sha
.tt_short:
    cmp     dword [rax], 0x65657274         ; "tree"
    je      .tt_tree
    cmp     dword [rax], 0x626F6C62         ; "blob"
    jne     .tt_bad
    mov     r15d, 3
    jmp     .tt_sha
.tt_tree:
    mov     r15d, 2
    jmp     .tt_sha
.tt_tag:
    cmp     word [rax], 0x6174              ; "ta"
    jne     .tt_bad
    cmp     byte [rax + 2], 'g'
    jne     .tt_bad
    mov     r15d, 4
.tt_sha:
    mov     rdi, r14
    mov     rsi, r13
    call    sha_hex_to_bin
    test    eax, eax
    jz      .tt_bad                ; в строке object не 40 hex
    mov     eax, 1
    mov     rdx, r15
    jmp     .tt_ret
.tt_bad:
    xor     eax, eax
    xor     edx, edx
.tt_ret:
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret
tag_target_end:

; Проверка строки objects.idx и начало следующей: RDI = начало строки,
; RSI = конец данных. RAX = начало следующей строки (за '\n' или конец
; данных), 0 — строка неверна. Правила те же, что у odb_idx_parse_line, но
; поля не переводятся в числа: функция нужна там, где 40 hex сравниваются
; прямо по буферу, а odb_idx_parse_line на каждой строке перегрел бы харнесс.
; Меняет RAX, RCX, RDX, R8, R9, R10, R11; стек не трогает.
odb_idx_line_chk:
    lea     r10, [rdi + 40]
    cmp     r10, rsi
    ja      .oilc_bad              ; короче 40 байт
    lea     r11, [odb_hex_tab]
    xor     ecx, ecx
.oilc_hex:
    movzx   eax, byte [rdi + rcx]
    movzx   eax, byte [r11 + rax]
    test    eax, eax
    jz      .oilc_bad              ; sha не 40 hex
    inc     ecx
    cmp     ecx, 40
    jb      .oilc_hex
    cmp     r10, rsi
    jae     .oilc_bad              ; нет пробела после sha
    cmp     byte [r10], ' '
    jne     .oilc_bad
    inc     r10
    mov     r9d, 1                 ; номер десятичного поля
.oilc_field:
    xor     r8d, r8d               ; число цифр
    xor     edx, edx               ; значение
.oilc_digit:
    cmp     r10, rsi
    jae     .oilc_digits_done
    movzx   eax, byte [r10]
    cmp     al, '0'
    jb      .oilc_digits_done
    cmp     al, '9'
    ja      .oilc_digits_done
    mov     rcx, 0x1999999999999999    ; (2^64-1) / 10
    cmp     rdx, rcx
    ja      .oilc_bad              ; число больше 2^64-1
    jne     .oilc_mul
    cmp     al, '5'                ; 0x1999999999999999 * 10 + 5 = 2^64-1
    ja      .oilc_bad
.oilc_mul:
    imul    rdx, rdx, 10
    sub     eax, '0'
    add     rdx, rax
    inc     r8d
    inc     r10
    jmp     .oilc_digit
.oilc_digits_done:
    test    r8d, r8d
    jz      .oilc_bad              ; пустое поле
    cmp     r9d, 1
    jne     .oilc_after_type
    test    rdx, rdx
    jz      .oilc_bad              ; тип 0 вне 1..4
    cmp     rdx, 4
    ja      .oilc_bad              ; тип вне 1..4
.oilc_after_type:
    cmp     r9d, 3
    je      .oilc_end
    cmp     r10, rsi
    jae     .oilc_bad              ; нет пробела после поля
    cmp     byte [r10], ' '
    jne     .oilc_bad
    inc     r10
    inc     r9d
    jmp     .oilc_field
.oilc_end:
    cmp     r10, rsi
    jae     .oilc_last             ; строка была последней
    cmp     byte [r10], 10
    jne     .oilc_bad              ; после размера лишние байты
    lea     rax, [r10 + 1]         ; начало следующей строки
    ret
.oilc_last:
    mov     rax, rsi               ; '\n' нет: данные кончились
    ret
.oilc_bad:
    xor     eax, eax
    ret
odb_idx_line_chk_end:

; Кратчайший однозначный префикс: RAX = 1 / 0 / -1, длина — в результате.
odb_shortest_unique:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 24                ; [0] LCP, [8] найден, [16] следующая строка
    mov     rbx, [rdi]             ; начало индекса
    mov     r12, rbx
    add     r12, [rdi + 8]         ; конец данных
    mov     r13, [rdi + 16]        ; 40 hex запроса
    mov     r14, [rdi + 24]        ; адрес результата
    mov     qword [rsp], 0
    mov     qword [rsp + 8], 0
    xor     ebp, ebp               ; строк индекса
    mov     r15, rbx               ; начало текущей строки
.us_line:
    cmp     r15, r12
    jae     .us_scan_done
    mov     rdi, r15
    mov     rsi, r12
    call    odb_idx_line_chk
    test    rax, rax
    jz      .us_bad                ; неверная строка индекса
    mov     [rsp + 16], rax
    xor     ecx, ecx
.us_cmp:
    movzx   eax, byte [r15 + rcx]
    or      al, 0x20               ; 'A'-'F' считаем как строчные
    movzx   edx, byte [r13 + rcx]
    or      dl, 0x20
    cmp     al, dl
    jne     .us_diff
    inc     ecx
    cmp     ecx, 40
    jb      .us_cmp
    mov     qword [rsp + 8], 1     ; объект запроса найден
    jmp     .us_next
.us_diff:
    cmp     rcx, [rsp]
    jbe     .us_next
    mov     [rsp], rcx             ; общий префикс с другим объектом
.us_next:
    mov     r15, [rsp + 16]
    inc     rbp
    jmp     .us_line
.us_scan_done:
    cmp     qword [rsp + 8], 0
    je      .us_none               ; объекта нет
    bsr     rcx, rbp               ; msb(числа объектов); rbp >= 1
    add     rcx, 4
    shr     rcx, 2                 ; (msb + 1 + 3) / 4 — стартовая длина git
    cmp     rcx, 7
    jae     .us_floor_done         ; 7 — нижняя граница git (опыт)
    mov     ecx, 7
.us_floor_done:
    mov     rax, [rsp]
    inc     rax                    ; LCP + 1 — префикс уже однозначен
    cmp     rax, rcx
    jae     .us_len_star
    mov     rax, rcx
.us_len_star:
    mov     [r14], rax             ; у разных объектов общий префикс короче 40
    mov     eax, 1
    jmp     .us_ret
.us_none:
    xor     eax, eax
    mov     qword [r14], 0
    jmp     .us_ret
.us_bad:
    mov     rax, -1
    mov     qword [r14], 0
.us_ret:
    add     rsp, 24
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
odb_shortest_unique_end:

; Совпадения префикса в индексе: RAX = 0 / 1 / 2 / -1 / -2.
odb_find_prefix:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 40                ; [0] следующая строка, [8] первый SHA,
                                   ; [16] совпадений
    mov     rbx, [rdi]             ; начало индекса
    mov     r12, rbx
    add     r12, [rdi + 8]         ; конец данных
    mov     r13, [rdi + 16]        ; префикс hex
    mov     r14, [rdi + 24]        ; длина префикса
    mov     r15, [rdi + 32]        ; буфер на 20 байт
    cmp     r14, 4
    jb      .ufp_short             ; префикс короче 4 hex
    xor     ecx, ecx
.ufp_hex:
    cmp     rcx, r14
    jae     .ufp_hex_ok
    movzx   eax, byte [r13 + rcx]
    or      al, 0x20               ; 'A'-'F' считаем как строчные
    sub     eax, '0'
    cmp     eax, 9
    jbe     .ufp_hex_next
    sub     eax, 39                ; 'a' - '0' - 10
    cmp     eax, 15
    ja      .ufp_short             ; в префиксе не hex
.ufp_hex_next:
    inc     ecx
    jmp     .ufp_hex
.ufp_hex_ok:
    cmp     r14, 40
    ja      .ufp_none              ; префикс длиннее SHA не совпадает ни с чем
    mov     qword [rsp + 8], 0     ; первый совпавший SHA
    mov     qword [rsp + 16], 0    ; совпадений
    mov     rbp, rbx               ; начало текущей строки
.ufp_line:
    cmp     rbp, r12
    jae     .ufp_scan_done
    mov     rdi, rbp
    mov     rsi, r12
    call    odb_idx_line_chk
    test    rax, rax
    jz      .ufp_bad               ; неверная строка индекса
    mov     [rsp], rax
    xor     ecx, ecx
.ufp_cmp:
    cmp     rcx, r14
    jae     .ufp_match
    movzx   eax, byte [rbp + rcx]
    or      al, 0x20
    movzx   edx, byte [r13 + rcx]
    or      dl, 0x20
    cmp     al, dl
    jne     .ufp_next              ; префикс другой
    inc     ecx
    jmp     .ufp_cmp
.ufp_match:
    mov     r9, [rsp + 8]          ; первый совпавший SHA
    test    r9, r9
    jz      .ufp_first             ; первое совпадение
    ; второй и следующие: тот же объект или другой?
    xor     ecx, ecx
.ufp_same:
    movzx   eax, byte [rbp + rcx]
    or      al, 0x20
    movzx   edx, byte [r9 + rcx]
    or      dl, 0x20
    cmp     al, dl
    jne     .ufp_second            ; другой объект — неоднозначно
    inc     ecx
    cmp     ecx, 40
    jb      .ufp_same
    jmp     .ufp_next              ; повтор того же SHA — всё ещё одно
.ufp_first:
    mov     [rsp + 8], rbp
    mov     qword [rsp + 16], 1
    jmp     .ufp_next
.ufp_second:
    mov     qword [rsp + 16], 2    ; два и больше
.ufp_next:
    mov     rbp, [rsp]
    jmp     .ufp_line
.ufp_scan_done:
    mov     rax, [rsp + 16]
    cmp     rax, 1
    jne     .ufp_ret               ; 0 или 2
    mov     rdi, [rsp + 8]
    mov     rsi, r15
    call    sha_hex_to_bin
    test    eax, eax
    jz      .ufp_bad               ; hex строки не перевёлся (не должно быть)
    mov     eax, 1
    jmp     .ufp_ret
.ufp_none:
    xor     eax, eax
    jmp     .ufp_ret
.ufp_bad:
    mov     rax, -1
    jmp     .ufp_ret
.ufp_short:
    mov     rax, -2
.ufp_ret:
    add     rsp, 40
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
odb_find_prefix_end:

; --- odb_prefix_candidates (срез 16): весь интервал объектов с префиксом ---
;
; RDI = запрос {0: ключи (20 байт × N, по возрастанию), 8: N,
;               16: префикс hex, 24: длина префикса в hex (4..40),
;               32: буфер результата (20 байт × M), 40: M — его вместимость}.
; RAX = сколько ОБЪЕКТОВ начинаются с префикса (повтор ключа в наборе — тот же
; объект, считается один раз); в буфер записаны первые min(RAX, M) из них в
; порядке возрастания ключей. -1 — неверные данные: пустой набор, длина
; префикса вне 4..40 или в префиксе не hex.
;
; Зачем: git 2.53.0 в диагностике неоднозначного префикса печатает
; «hint: The candidates are:» и по строке на кандидата («hint:   <7 hex> <тип>»,
; все кандидаты, по возрастанию SHA). Кандидаты в отсортированном наборе идут
; подряд — это интервал, его и находит двоичный поиск; форматирование строк —
; дело драйвера.

odb_prefix_candidates:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 128               ; [0..20] префикс байтами, [24] полных байт,
                                   ; [32] нечётный ниббл, [40] lo, [48] hi,
                                   ; [56] совпадений, [64] буфер, [72] M,
                                   ; [80..99] предыдущий кандидат
    mov     r12, [rdi]             ; ключи
    mov     r13, [rdi + 8]         ; N
    mov     r14, [rdi + 16]        ; префикс hex
    mov     r15, [rdi + 24]        ; его длина
    test    r13, r13
    jz      .opc_bad               ; пустой набор
    cmp     r15, 4
    jb      .opc_bad               ; короче 4 hex
    cmp     r15, 40
    ja      .opc_bad               ; длиннее SHA
    mov     rbx, [rdi + 32]        ; буфер результата
    mov     rbp, [rdi + 40]        ; его вместимость
    ; hex -> байты в [rsp]
    xor     ecx, ecx               ; номер hex-символа
.opc_hex:
    mov     rax, rcx
    shr     rax, 1                 ; байт префикса: номер hex / 2
    movzx   edx, byte [r14 + rcx]
    or      dl, 0x20               ; 'A'-'F' как строчные
    sub     edx, '0'
    cmp     edx, 9
    jbe     .opc_nib
    sub     edx, 39                ; 'a' - '0' - 10
    cmp     edx, 15
    ja      .opc_bad               ; не hex
.opc_nib:
    test    cl, 1
    jnz     .opc_low
    shl     edx, 4                 ; старший ниббл
    mov     [rsp + rax], dl
    jmp     .opc_hex_next
.opc_low:
    or      [rsp + rax], dl
.opc_hex_next:
    inc     ecx
    cmp     rcx, r15
    jb      .opc_hex
    mov     rax, r15
    shr     rax, 1
    mov     [rsp + 24], rax        ; полных байт
    mov     rcx, r15
    and     rcx, 1
    mov     [rsp + 32], rcx        ; нечётный ниббл
    ; двоичный поиск нижней границы [lo, hi)
    mov     qword [rsp + 40], 0
    mov     [rsp + 48], r13
.opc_bs:
    mov     rax, [rsp + 40]
    cmp     rax, [rsp + 48]
    jae     .opc_scan              ; lo == hi — интервал найден
    add     rax, [rsp + 48]
    shr     rax, 1                 ; mid
    mov     [rsp + 104], rax
    imul    r9, rax, 20
    lea     r9, [r12 + r9]         ; ключ mid
    xor     ecx, ecx
.opc_cmp:
    cmp     rcx, [rsp + 24]
    jae     .opc_cmp_odd
    movzx   eax, byte [r9 + rcx]
    movzx   edx, byte [rsp + rcx]
    cmp     eax, edx
    jb      .opc_less
    ja      .opc_greater
    inc     ecx
    jmp     .opc_cmp
.opc_cmp_odd:
    cmp     qword [rsp + 32], 0
    je      .opc_greater           ; префикс покрыл ключ целиком — ключ больше
    movzx   eax, byte [r9 + rcx]
    and     eax, 0xF0              ; ниббл ключа
    movzx   edx, byte [rsp + rcx]
    cmp     eax, edx
    jb      .opc_less
    ; равенство нибблов: ключ не меньше префикса
.opc_greater:
    mov     rax, [rsp + 104]
    mov     [rsp + 48], rax
    jmp     .opc_bs
.opc_less:
    mov     rax, [rsp + 104]
    inc     rax
    mov     [rsp + 40], rax
    jmp     .opc_bs
    ; перебор интервала
.opc_scan:
    mov     qword [rsp + 56], 0    ; совпадений
    mov     qword [rsp + 112], 0   ; был ли предыдущий кандидат
.opc_scan_loop:
    mov     rax, [rsp + 40]
    cmp     rax, r13
    jae     .opc_done
    imul    r9, rax, 20
    lea     r9, [r12 + r9]
    xor     ecx, ecx
.opc_match:
    cmp     rcx, [rsp + 24]
    jae     .opc_match_odd
    movzx   eax, byte [r9 + rcx]
    movzx   edx, byte [rsp + rcx]
    cmp     eax, edx
    jne     .opc_done              ; префикс кончился
    inc     ecx
    jmp     .opc_match
.opc_match_odd:
    cmp     qword [rsp + 32], 0
    je      .opc_hit
    movzx   eax, byte [r9 + rcx]
    and     eax, 0xF0
    movzx   edx, byte [rsp + rcx]
    cmp     eax, edx
    jne     .opc_done
.opc_hit:
    ; повтор того же ключа — тот же объект
    cmp     qword [rsp + 112], 0
    je      .opc_new
    xor     ecx, ecx
.opc_same:
    movzx   eax, byte [r9 + rcx]
    cmp     al, [rsp + 80 + rcx]
    jne     .opc_new
    inc     ecx
    cmp     ecx, 20
    jb      .opc_same
    jmp     .opc_next             ; тот же объект — пропускаем
.opc_new:
    mov     qword [rsp + 112], 1
    xor     ecx, ecx
.opc_keep:
    mov     al, [r9 + rcx]
    mov     [rsp + 80 + rcx], al
    inc     ecx
    cmp     ecx, 20
    jb      .opc_keep
    mov     rax, [rsp + 56]
    inc     rax
    mov     [rsp + 56], rax        ; совпадений стало на одно больше
    dec     rax                    ; номер записи (с нуля)
    cmp     rax, rbp
    jae     .opc_next              ; буфер полон — считаем дальше, но не пишем
    imul    rax, rax, 20
    add     rax, rbx
    xor     ecx, ecx
.opc_store:
    mov     dl, [r9 + rcx]
    mov     [rax + rcx], dl
    inc     ecx
    cmp     ecx, 20
    jb      .opc_store
.opc_next:
    mov     rax, [rsp + 40]
    inc     rax
    mov     [rsp + 40], rax
    jmp     .opc_scan_loop
.opc_done:
    mov     rax, [rsp + 56]
    jmp     .opc_ret
.opc_bad:
    mov     rax, -1
.opc_ret:
    add     rsp, 128
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
odb_prefix_candidates_end:

; Кратчайший однозначный префикс по ОТСОРТИРОВАННОМУ набору ключей (срез 14):
; RDI = запрос {0: ключи (20 байт * N, по возрастанию), 8: N, 16: 40 hex,
; 24: адрес результата}. Двоичный поиск находит объект, затем префикс
; удлиняется до общего с соседями (LCP) плюс один hex; стартовая длина —
; правило git, как в odb_shortest_unique.
; RAX = 1 — найдено (в результате длина L, hex-символов); 0 — объекта нет;
; -1 — неверные данные (пустой набор или не hex).
odb_shortest_prefix:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 64                ; [0..19] ключ запроса, [24] lo, [32] hi,
                                   ; [40] лучший LCP, [48] позиция
    mov     r12, [rdi]             ; ключи
    mov     r13, [rdi + 8]         ; N
    mov     r14, [rdi + 16]        ; 40 hex
    mov     r15, [rdi + 24]        ; адрес результата
    mov     qword [r15], 0
    test    r13, r13
    jz      .usp_bad               ; пустой набор
    ; 40 hex -> 20 байт в [rsp]
    xor     ebx, ebx               ; номер байта
.usp_byte:
    lea     rax, [rbx + rbx]       ; позиция первого hex байта
    movzx   edx, byte [r14 + rax]
    or      dl, 0x20               ; 'A'-'F' считаем строчными
    sub     edx, '0'
    cmp     edx, 9
    jbe     .usp_hi
    sub     edx, 39                ; 'a' - '0' - 10
    cmp     edx, 15
    ja      .usp_bad               ; не hex
.usp_hi:
    shl     edx, 4
    mov     ebp, edx
    movzx   edx, byte [r14 + rax + 1]
    or      dl, 0x20
    sub     edx, '0'
    cmp     edx, 9
    jbe     .usp_lo
    sub     edx, 39
    cmp     edx, 15
    ja      .usp_bad
.usp_lo:
    or      ebp, edx
    mov     [rsp + rbx], bpl
    inc     ebx
    cmp     ebx, 20
    jb      .usp_byte
    ; двоичный поиск в [lo, hi)
    mov     qword [rsp + 24], 0    ; lo
    mov     [rsp + 32], r13        ; hi
.usp_bs:
    mov     rax, [rsp + 24]
    cmp     rax, [rsp + 32]
    jae     .usp_none              ; объекта нет
    add     rax, [rsp + 32]
    shr     rax, 1                 ; mid
    mov     [rsp + 48], rax
    imul    r9, rax, 20
    lea     r9, [r12 + r9]         ; ключ mid
    xor     ecx, ecx
.usp_cmp:
    movzx   eax, byte [r9 + rcx]
    movzx   edx, byte [rsp + rcx]
    cmp     eax, edx
    jb      .usp_less              ; ключ меньше запроса
    ja      .usp_greater           ; ключ больше запроса
    inc     ecx
    cmp     ecx, 20
    jb      .usp_cmp
    jmp     .usp_found             ; точное совпадение
.usp_less:
    mov     rax, [rsp + 48]
    inc     rax
    mov     [rsp + 24], rax
    jmp     .usp_bs
.usp_greater:
    mov     rax, [rsp + 48]
    mov     [rsp + 32], rax
    jmp     .usp_bs
.usp_found:
    mov     qword [rsp + 40], 0
    lea     rsi, [rsp]             ; ключ запроса для LCP
    mov     rax, [rsp + 48]
    test    rax, rax
    jz      .usp_right
    dec     rax
    imul    rax, rax, 20           ; левый сосед
    lea     rdi, [r12 + rax]
    call    .usp_lcp
    mov     [rsp + 40], rax
.usp_right:
    mov     rcx, [rsp + 48]
    inc     rcx
    cmp     rcx, r13
    jae     .usp_len
    imul    rcx, rcx, 20           ; правый сосед
    lea     rdi, [r12 + rcx]
    call    .usp_lcp
    cmp     rax, [rsp + 40]
    jbe     .usp_len
    mov     [rsp + 40], rax
.usp_len:
    bsr     rcx, r13               ; msb(числа объектов)
    add     rcx, 4
    shr     rcx, 2                 ; (msb + 1 + 3) / 4 — стартовая длина git
    cmp     rcx, 7
    jae     .usp_floor
    mov     ecx, 7                 ; нижняя граница git
.usp_floor:
    mov     rax, [rsp + 40]
    inc     rax                    ; LCP + 1 — префикс уже однозначен
    cmp     rax, rcx
    jae     .usp_cap
    mov     rax, rcx
.usp_cap:
    cmp     rax, 40
    jbe     .usp_store
    mov     eax, 40
.usp_store:
    mov     [r15], rax
    mov     eax, 1
    jmp     .usp_ret
.usp_none:
    xor     eax, eax
    jmp     .usp_ret
.usp_bad:
    mov     rax, -1
    mov     qword [r15], 0
.usp_ret:
    add     rsp, 64
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret

; Общий префикс ключа rdi с ключом запроса rsi в hex-символах; RAX — длина.
.usp_lcp:
    xor     ecx, ecx
.usp_lcp_byte:
    movzx   eax, byte [rdi + rcx]
    movzx   edx, byte [rsi + rcx]
    cmp     eax, edx
    jne     .usp_lcp_diff
    inc     ecx
    cmp     ecx, 20
    jb      .usp_lcp_byte
    mov     eax, 40                ; совпали полностью
    ret
.usp_lcp_diff:
    lea     eax, [rcx + rcx]       ; 2 * совпавших байт
    movzx   edx, byte [rsi + rcx]
    shr     edx, 4                 ; старший ниббл запроса
    movzx   r9d, byte [rdi + rcx]
    shr     r9d, 4                 ; старший ниббл ключа
    cmp     edx, r9d
    jne     .usp_lcp_ret           ; старшие нибблы разные — префикс кончился
    inc     eax                    ; старшие нибблы совпали: ещё один hex
.usp_lcp_ret:
    ret
odb_shortest_prefix_end:


; Разыменование цепочки annotated tag: RAX = 1 / 0 / -1 / -2 / -3.
; Кадр: [0..39] 40 hex текущего объекта, [48..87] запрос odb_idx_hash_find,
; [88..111] запрос tag_target, [112] смещение тела, [120] размер тела.
odb_resolve_deref:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 136
    mov     rbx, rdi               ; запрос
    mov     r12, [rbx + 32]        ; 40 hex текущего объекта
    xor     r13d, r13d             ; разыменований тега сделано
    mov     r14, [rbx + 72]        ; буфер тела тега
    mov     r15, [rbx + 80]        ; его вместимость
.odr_step:
    mov     rax, [rbx]
    mov     [rsp + 48], rax
    mov     rax, [rbx + 8]
    mov     [rsp + 56], rax
    mov     rax, [rbx + 16]
    mov     [rsp + 64], rax
    mov     rax, [rbx + 24]
    mov     [rsp + 72], rax
    mov     [rsp + 80], r12
    lea     rdi, [rsp + 48]
    call    odb_idx_hash_find
    cmp     rax, -1
    je      .odr_bad               ; неверная строка индекса
    test    rax, rax
    jz      .odr_none              ; объекта нет
    mov     rbp, rdx               ; тип объекта
    mov     [rsp + 112], rcx       ; смещение в objects.bin
    mov     [rsp + 120], r8        ; размер тела
    cmp     rbp, 4
    je      .odr_tag
    mov     rdi, r12
    mov     rsi, [rbx + 40]
    call    sha_hex_to_bin
    test    eax, eax
    jz      .odr_bad
    mov     eax, 1
    mov     rdx, rbp
    jmp     .odr_ret
.odr_tag:
    cmp     r13, [rbx + 48]
    jae     .odr_limit             ; предел шагов исчерпан
    mov     r8, [rsp + 120]
    cmp     r8, r15
    ja      .odr_short             ; тело тега не влезло в переданный буфер
    mov     rdi, [rbx + 64]        ; контекст callback'а
    mov     rsi, [rsp + 112]       ; смещение тела
    mov     rdx, r14               ; буфер тела
    mov     rcx, r8                ; длина
    call    qword [rbx + 56]       ; чтение тела
    test    rax, rax
    js      .odr_refuse            ; отказ callback'а
    cmp     rax, [rsp + 120]
    jne     .odr_refuse            ; дочитано не столько, сколько просили
    mov     [rsp + 88], r14        ; запрос tag_target
    mov     rax, [rsp + 120]
    mov     [rsp + 96], rax
    mov     rax, [rbx + 40]
    mov     [rsp + 104], rax
    lea     rdi, [rsp + 88]
    call    tag_target
    test    rax, rax
    jz      .odr_bad               ; тело тега не разбирается
    mov     rdi, [rbx + 40]
    mov     rsi, rsp
    call    sha_bin_to_hex         ; цель тега — 40 hex для следующего шага
    mov     r12, rsp
    inc     r13
    jmp     .odr_step
.odr_none:
    xor     eax, eax
    jmp     .odr_ret
.odr_limit:
    mov     rax, -2
    jmp     .odr_ret
.odr_short:
    mov     rax, -4                ; «не влезло» — отдельный код (срез 15)
    jmp     .odr_ret
.odr_bad:
    mov     rax, -1
    jmp     .odr_ret
.odr_refuse:
    mov     rax, -3
.odr_ret:
    add     rsp, 136
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
odb_resolve_deref_end:
