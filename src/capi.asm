; Обёртки ядра со структурным выходом: результат функции, возвращаемый в
; нескольких регистрах, раскладывается в структуру вызывающего. Из C такие
; функции напрямую не вызвать (C видит только RAX), поэтому C-API ядра —
; это обёртки здесь, без ассемблерных мостов в C.
;
; Слой работает только с буферами вызывающего: системных вызовов, файлов и
; состояния в .bss нет. Обёртки ничего не считают — вызывают функцию ядра и
; перекладывают регистры в 4 поля по 8 байт.
;
; Контракты (docs/CONTRACT.md, срез 9):
;   odb_idx_find_s: RDI = запрос {0: objects.idx, 8: длина, 16: 40 hex,
;               24: адрес результата}. Результат — 4 поля по 8 байт:
;               {0: найдено (RAX: 1/0, -1 — неверная строка), 8: тип,
;               16: смещение, 24: размер}. RAX = 1 — найдено; 0 — объекта
;               нет; -1 — неверная строка индекса. Вызывает odb_idx_find.
;   tree_next_entry_s: RDI = запрос {0: тело дерева, 8: длина,
;               16: адрес курсора (u64, вход и выход), 24: адрес результата}.
;               Результат — 4 поля по 8 байт: {0: имя (указатель),
;               8: длина имени, 16: режим, 24: 20 байт SHA (указатель)}.
;               RAX = 1 — запись; 0 — записей не осталось; -1 — не дерево.
;               Вызывает tree_next_entry; курсор следующего вызова
;               записывается по адресу 16 запроса.
;   odb_idx_hash_find_s: RDI = запрос {0: idx, 8: длина idx, 16: таблица,
;               24: число бит n, 32: 40 hex, 40: адрес результата}. Поля
;               результата и коды — как у odb_idx_find_s, хеш-таблица — как в
;               src/idxhash.asm. Нужна тем же C-обвязкам: odb_idx_hash_find
;               тоже возвращает четыре регистра, а без таблицы cat-file из C
;               искал бы строку линейно и цель по скорости была бы недостижима
;               (сверх пяти функций контракта среза; см. отчёт среза 9).
;
; Контракты среза 11 (пять функций, чей результат C не видит):
;   ref_parse_loose_s: RDI = запрос {0: содержимое, 8: длина, 16: буфер 20,
;               24: адрес результата}. Результат — 3 поля: {0: вид (0/1/2,
;               как RAX у ref_parse_loose), 8: указатель на цель
;               символической ссылки, 16: длина цели}. RAX = вид. Для вида 1
;               (40 hex в буфере) и 0 поля 8 и 16 нулевые.
;   refs_next_packed_s: RDI = запрос {0: packed-refs, 8: длина, 16: адрес
;               курсора (вход и выход, как у tree_next_entry_s), 24: адрес
;               результата}. Результат — 3 поля: {0: 40 hex, 8: имя,
;               16: длина имени}. RAX = 1 — запись; 0 — конец (поля нулевые).
;   commit_next_parent_s: RDI = запрос {0: тело, 8: длина, 16: адрес курсора
;               (вход и выход), 24: адрес результата}. Результат — 1 поле:
;               {0: указатель на 40 hex родителя}. RAX = 1 — родитель; 0 —
;               родителей не осталось (поле нулевое).
;   tag_field_s: RDI = запрос {0: тело, 8: длина, 16: ключевое слово, 24: его
;               длина, 32: адрес результата}. Результат — 2 поля: {0: значение,
;               8: длина значения}. RAX = 1 — поле есть; 0 — нет (поля
;               нулевые).
;   ref_short_name_s: RDI = запрос {0: имя, 8: длина, 16: адрес результата}.
;               Результат — 2 поля: {0: указатель на последний компонент,
;               8: его длина}. RAX = 1 — имя верно; 0 — нет (поля нулевые).
;
; Контракты среза 21 (две функции, чей результат C тоже не видит):
;   inflate_lim_s: RDI = запрос {0: сжатый поток, 8: длина потока,
;               16: буфер вывода, 24: вместимость, 32: адрес результата}.
;               Результат — 3 поля по 8 байт: {0: RAX от inflate_lim (число
;               байт, -1, -2), 8: адрес первого байта за zlib-потоком (R9),
;               16: inf_err (dword со знаковым расширением в 8 байт)}.
;               RAX = 0 — передано; -1 — битый запрос (нулевой адрес потока,
;               буфера вывода или результата). Нужна чтению свободных
;               объектов .git: тело объекта сжато zlib, а за ним в том же
;               буфере могут идти чужие байты.
;   obj_parse_header_s: RDI = запрос {0: данные объекта, 8: длина,
;               16: адрес результата}. Результат — 2 поля по 8 байт:
;               {0: тип (1..4, 0 — битый заголовок), 8: смещение тела после
;               "\0"}. RAX = 0 — передано; -1 — битый запрос (нулевой адрес
;               данных или результата).
;
; Обёртки по-прежнему ничего не считают: один call ядра и перекладывание
; регистров в структуру. Курсор (поле 16 запросов refs_next_packed_s и
; commit_next_parent_s) записывается обратно по адресу из запроса — так же,
; как это делает tree_next_entry_s.
;
; Callee-saved регистры (RBX, RBP, R12-R15) не изменяются, в том числе вокруг
; вызовов ядра. Стек — точечными push/pop, выравнивание System V держится:
; перед call RSP кратен 16. Байты за пределами переданных буферов не читаются.

default rel

global odb_idx_find_s
global odb_idx_find_s_end
global tree_next_entry_s
global tree_next_entry_s_end
global odb_idx_hash_find_s
global odb_idx_hash_find_s_end
global ref_parse_loose_s
global ref_parse_loose_s_end
global refs_next_packed_s
global refs_next_packed_s_end
global commit_next_parent_s
global commit_next_parent_s_end
global tag_field_s
global tag_field_s_end
global ref_short_name_s
global ref_short_name_s_end
global tag_target_s
global tag_target_s_end
global odb_resolve_deref_s
global odb_resolve_deref_s_end
global inflate_lim_s
global inflate_lim_s_end
global obj_parse_header_s
global obj_parse_header_s_end

extern odb_idx_find
extern tree_next_entry
extern tag_target
extern odb_resolve_deref
extern odb_idx_hash_find
extern ref_parse_loose
extern refs_next_packed
extern commit_next_parent
extern tag_field
extern ref_short_name
extern inflate_lim
extern inf_err
extern obj_parse_header

section .text align=16

; odb_idx_find в структуру: RAX = 1 / 0 / -1, поля — по адресу 24 запроса.
odb_idx_find_s:
    push    rbx
    mov     rbx, [rdi + 24]        ; адрес результата
    mov     rdx, [rdi + 16]        ; 40 hex
    mov     rsi, [rdi + 8]         ; длина индекса
    mov     rdi, [rdi]             ; objects.idx
    call    odb_idx_find
    mov     [rbx], rax             ; найдено
    mov     [rbx + 8], rdx         ; тип
    mov     [rbx + 16], rcx        ; смещение
    mov     [rbx + 24], r8         ; размер
    pop     rbx
    ret
odb_idx_find_s_end:

; tree_next_entry в структуру и курсор: RAX = 1 / 0 / -1.
tree_next_entry_s:
    push    rbx
    push    r12
    push    r13
    mov     r12, [rdi + 16]        ; адрес курсора (вход и выход)
    mov     rbx, [rdi + 24]        ; адрес результата
    mov     r13, [rdi]             ; тело дерева
    mov     rdx, [r12]             ; курсор прошлого вызова (0 — первый)
    mov     rsi, [rdi + 8]         ; длина тела
    mov     rdi, r13
    call    tree_next_entry
    mov     [r12], rdx             ; курсор следующего вызова
    mov     [rbx], rax             ; имя (0 — конец, -1 — не дерево)
    mov     [rbx + 8], rcx         ; длина имени
    mov     [rbx + 16], r8         ; режим
    mov     [rbx + 24], r9         ; 20 байт SHA
    cmp     rax, -1
    je      .otnes_bad
    test    rax, rax
    jz      .otnes_none
    mov     eax, 1                 ; запись дерева
    jmp     .otnes_ret
.otnes_none:
    xor     eax, eax               ; записей не осталось
    jmp     .otnes_ret
.otnes_bad:
    mov     rax, -1                ; тело не дерево
.otnes_ret:
    pop     r13
    pop     r12
    pop     rbx
    ret
tree_next_entry_s_end:

; odb_idx_hash_find в структуру: RAX = 1 / 0 / -1, поля — по адресу 40.
odb_idx_hash_find_s:
    push    rbx
    mov     rbx, [rdi + 40]        ; адрес результата
    call    odb_idx_hash_find      ; запрос тот же: поля 0..32 совпадают
    mov     [rbx], rax             ; найдено
    mov     [rbx + 8], rdx         ; тип
    mov     [rbx + 16], rcx        ; смещение
    mov     [rbx + 24], r8         ; размер
    pop     rbx
    ret
odb_idx_hash_find_s_end:

; ref_parse_loose в структуру: RAX = вид, поля — по адресу 24 запроса.
; Регистры ядра: RCX = цель символической ссылки, R8 = её длина.
ref_parse_loose_s:
    push    rbx
    mov     rbx, rdi               ; запрос: после call берём из него адреса
    mov     rsi, [rbx + 8]         ; длина содержимого
    mov     rdi, [rbx]             ; содержимое файла ссылки
    mov     rdx, [rbx + 16]        ; буфер на 20 байт
    call    ref_parse_loose
    mov     r10, [rbx + 24]        ; адрес результата
    mov     [r10], rax             ; вид
    cmp     rax, 2
    jne     .orpl_none             ; вид 1 и 0: цели-имени нет
    mov     [r10 + 8], rcx         ; указатель на цель
    mov     [r10 + 16], r8         ; длина цели
    jmp     .orpl_ret
.orpl_none:
    mov     qword [r10 + 8], 0
    mov     qword [r10 + 16], 0
.orpl_ret:
    pop     rbx
    ret
ref_parse_loose_s_end:

; refs_next_packed в структуру и курсор: RAX = 1 / 0.
refs_next_packed_s:
    push    rbx
    mov     rbx, rdi               ; запрос
    mov     r10, [rbx + 16]        ; адрес курсора (вход и выход)
    mov     rdx, [r10]             ; курсор прошлого вызова (0 — первый)
    mov     rsi, [rbx + 8]         ; длина packed-refs
    mov     rdi, [rbx]             ; содержимое packed-refs
    call    refs_next_packed
    mov     r10, [rbx + 16]
    mov     [r10], rdx             ; курсор следующего вызова
    mov     r10, [rbx + 24]        ; адрес результата
    mov     [r10], rax             ; 40 hex записи
    test    rax, rax
    jz      .ornp_none
    mov     [r10 + 8], r8          ; имя
    mov     [r10 + 16], r9         ; длина имени
    mov     eax, 1                 ; запись
    jmp     .ornp_ret
.ornp_none:
    mov     qword [r10 + 8], 0
    mov     qword [r10 + 16], 0
    xor     eax, eax               ; записей не осталось
.ornp_ret:
    pop     rbx
    ret
refs_next_packed_s_end:

; commit_next_parent в структуру и курсор: RAX = 1 / 0.
commit_next_parent_s:
    push    rbx
    mov     rbx, rdi               ; запрос
    mov     r10, [rbx + 16]        ; адрес курсора (вход и выход)
    mov     rdx, [r10]             ; курсор прошлого вызова (0 — первый)
    mov     rsi, [rbx + 8]         ; длина тела
    mov     rdi, [rbx]             ; тело коммита
    call    commit_next_parent
    mov     r10, [rbx + 16]
    mov     [r10], rdx             ; курсор следующего вызова
    mov     r10, [rbx + 24]        ; адрес результата
    mov     [r10], rax             ; 40 hex родителя
    test    rax, rax
    jz      .ocnp_none
    mov     eax, 1                 ; родитель есть
    jmp     .ocnp_ret
.ocnp_none:
    xor     eax, eax               ; родителей не осталось
.ocnp_ret:
    pop     rbx
    ret
commit_next_parent_s_end:

; tag_field в структуру: RAX = 1 / 0, значение — по адресу 32 запроса.
tag_field_s:
    push    rbx
    mov     rbx, rdi               ; запрос
    mov     rdx, [rbx + 16]        ; ключевое слово
    mov     rcx, [rbx + 24]        ; его длина
    mov     rsi, [rbx + 8]         ; длина тела
    mov     rdi, [rbx]             ; тело
    call    tag_field
    mov     r10, [rbx + 32]        ; адрес результата
    mov     [r10], rax             ; значение
    mov     [r10 + 8], r8          ; длина значения
    test    rax, rax
    jz      .otfs_none
    mov     eax, 1                 ; поле есть
    jmp     .otfs_ret
.otfs_none:
    xor     eax, eax               ; поля нет
.otfs_ret:
    pop     rbx
    ret
tag_field_s_end:

; ref_short_name в структуру: RAX = 1 / 0.
ref_short_name_s:
    push    rbx
    mov     rbx, rdi               ; запрос
    mov     rsi, [rbx + 8]         ; длина имени
    mov     rdi, [rbx]             ; полное имя
    call    ref_short_name
    mov     r10, [rbx + 16]        ; адрес результата
    mov     [r10], rax             ; указатель на последний компонент
    mov     [r10 + 8], rdx         ; его длина
    test    rax, rax
    jz      .orsn_none
    mov     eax, 1                 ; имя верно
    jmp     .orsn_ret
.orsn_none:
    xor     eax, eax               ; имени нет
.orsn_ret:
    pop     rbx
    ret
ref_short_name_s_end:

; tag_target в структуру (срез 14): тип цели (RDX) кладётся по адресу из
; поля 24 запроса. Буфер 20 байт по полю 16 заполняет сама tag_target.
tag_target_s:
    push    rbx
    push    r12
    mov     r12, [rdi + 24]        ; адрес результата (тип цели)
    call    tag_target
    mov     [r12], rdx             ; тип 1..4 (при отказе — мусор, RAX=0)
    pop     r12
    pop     rbx
    ret
tag_target_s_end:

; odb_resolve_deref в структуру (срез 14): тип итогового объекта (RDX)
; кладётся по адресу из поля 88 запроса (поля 0..80 — как у самой функции).
odb_resolve_deref_s:
    push    rbx
    push    r12
    mov     r12, [rdi + 88]        ; адрес результата (тип объекта)
    call    odb_resolve_deref
    mov     [r12], rdx
    pop     r12
    pop     rbx
    ret
odb_resolve_deref_s_end:

; inflate_lim в структуру (срез 21): RAX, конец потока (R9) и inf_err.
; Поля 0..24 запроса — как у inflate_lim, поле 32 — адрес результата.
; Битый запрос (нулевой адрес потока, вывода или результата) — RAX = -1,
; структура не пишется. Значение inf_err читается dword и расширяется со
; знаком в 8 байт; коды 0..9 положительны, но расширение в контракте.
inflate_lim_s:
    push    rbx
    push    r12
    sub     rsp, 8                 ; выравнивание: перед call RSP кратен 16
    mov     rbx, rdi               ; запрос
    mov     r12, [rbx + 32]        ; адрес результата
    mov     rdi, [rbx]             ; сжатый поток
    test    rdi, rdi
    jz      .oils_bad
    mov     rdx, [rbx + 16]        ; буфер вывода
    test    rdx, rdx
    jz      .oils_bad
    test    r12, r12
    jz      .oils_bad
    mov     rsi, [rbx + 8]         ; длина потока
    mov     rcx, [rbx + 24]        ; вместимость буфера вывода
    call    inflate_lim
    mov     [r12], rax             ; число байт, -1, -2
    mov     [r12 + 8], r9          ; первый байт за zlib-потоком
    movsxd  rcx, dword [inf_err]
    mov     [r12 + 16], rcx        ; код ошибки со знаком
    xor     eax, eax               ; передано
    jmp     .oils_ret
.oils_bad:
    mov     rax, -1                ; битый запрос
.oils_ret:
    add     rsp, 8
    pop     r12
    pop     rbx
    ret
inflate_lim_s_end:

; obj_parse_header в структуру (срез 21): тип (RAX) и смещение тела (RDX)
; кладутся по адресу из поля 16 запроса. Битый заголовок — тип 0 и
; смещение 0: RAX обёртки 0 значит «передано», а не «верный заголовок».
obj_parse_header_s:
    push    rbx
    push    r12
    sub     rsp, 8                 ; выравнивание: перед call RSP кратен 16
    mov     rbx, rdi               ; запрос
    mov     r12, [rbx + 16]        ; адрес результата
    mov     rdi, [rbx]             ; данные объекта
    test    rdi, rdi
    jz      .oophs_bad
    test    r12, r12
    jz      .oophs_bad
    mov     rsi, [rbx + 8]         ; длина
    call    obj_parse_header
    mov     [r12], rax             ; тип 1..4 (0 — битый заголовок)
    mov     [r12 + 8], rdx         ; смещение тела после "\0"
    xor     eax, eax               ; передано
    jmp     .oophs_ret
.oophs_bad:
    mov     rax, -1                ; битый запрос
.oophs_ret:
    add     rsp, 8
    pop     r12
    pop     rbx
    ret
obj_parse_header_s_end:
