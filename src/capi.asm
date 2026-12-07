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

extern odb_idx_find
extern tree_next_entry
extern odb_idx_hash_find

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
