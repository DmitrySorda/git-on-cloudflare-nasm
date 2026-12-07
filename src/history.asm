; История коммитов: поля заголовка (родители, время коммитера), таблица
; «уже видели» и очередь обхода в том порядке, что даёт `git rev-list`.
; Слой работает только с буферами вызывающего: системных вызовов и файлов
; здесь нет, состояния в .bss тоже, вся память — вызывающего. Поэтому слой
; переносим на aarch64 и вызывается из C-обвязки.
;
; Контракты (docs/CONTRACT.md, срез 7):
;   commit_next_parent: RDI = тело коммита, RSI = длина, RDX = курсор (0 в
;               первый раз). RAX = указатель на 40 hex родителя, RDX = курсор
;               следующего вызова (при RAX = 0 — длина тела, как у
;               commit_next_sha); RAX = 0 — родителей не осталось. Разбор —
;               до первой пустой строки: заголовки коммита кончаются там, и
;               ложный "parent <sha>" из сообщения родителем не считается.
;               Родители возвращаются в порядке строк файла коммита.
;   commit_committer_time: RDI = тело коммита, RSI = длина. RAX = время
;               коммитера в секундах Unix из строки «committer Name <email>
;               <секунды> <смещение>»; -1 — строки нет или секунды не
;               десятичные. Секунды — цифры, за которыми конец строки или
;               пробел (само смещение не разбирается); несколько пробелов
;               после '>' и перед секундами допускаются, знак у секунд и
;               переполнение int64 — отказ. Строки сообщения (после первой
;               пустой) не разбираются.
;   hist_seen:  RDI = запрос {0: таблица, 8: число бит n (ёмкость 2^n
;               записей), 16: 20 байт SHA}. Запись таблицы — 24 байта: 20
;               байт SHA и dword-признак занятости. RAX = 1 — уже был;
;               0 — вставлен; -1 — таблица полна (и при нулевом запросе).
;               Номер гнезда — первые 8 байт SHA как big-endian, младшие n
;               бит; коллизии — линейное пробирование, сверка ключа — полное
;               сравнение 20 байт.
;   hist_pq_push: RDI = запрос {0: очередь, 8: время, 16: 20 байт SHA}.
;               Очередь — {0: вместимость (число записей), 8: число занятых},
;               далее записи по 28 байт (время — 8, SHA — 20). RAX = 1 —
;               добавлено; 0 — очередь полна; -1 — нулевой запрос.
;   hist_pq_pop: RDI = запрос {0: очередь, 8: буфер времени (8 байт),
;               16: буфер SHA (20 байт)}. RAX = 1 — достали; 0 — пусто (и при
;               нулевом запросе).
;
; Порядок очереди — это порядок `git rev-list` без флагов: первым выходит
; коммит с наибольшим временем коммитера, при равных временах — тот, что
; встал в очередь раньше. Так устроен список git: commit_list_insert_by_date
; останавливается перед первым элементом со СТРОГО меньшей датой, то есть
; новый элемент встаёт после всех равных по дате, а pop_commit берёт голову
; (git 2.53.0; опыт — build/exp_order.py, отчёт среза). Отсюда и устройство
; hist_pq: не двоичная куча, а список с вставкой по дате — 28-байтная запись
; не оставляет места для счётчика вставок, а порядок равных по дате сам
; собой кодируется местом в списке. Сравнение времени — как у git, знаковое.
; Метка «видели» в обходе ставится при постановке в очередь (hist_seen), как
; флаг SEEN у git: иначе коммит, достижимый двумя путями, попал бы в очередь
; дважды.
;
; Callee-saved регистры (RBX, RBP, R12-R15) не изменяются, в том числе
; вокруг вызова commit_next_sha из objmodel.asm. Стек — точечными push/pop.
; Байты за пределами переданных буферов не читаются: тело коммита — до
; [тело, тело + длина), таблица и очередь — в пределах вместимости запроса.

default rel

global commit_next_parent
global commit_next_parent_end
global commit_committer_time
global commit_committer_time_end
global hist_seen
global hist_seen_end
global hist_pq_push
global hist_pq_push_end
global hist_pq_pop
global hist_pq_pop_end

extern commit_next_sha

section .text align=16

; Следующий родитель коммита: RAX = 40 hex или 0, RDX = курсор.
commit_next_parent:
    push    rbx
    push    r12
    push    r13
    mov     rbx, rdi               ; тело коммита
    mov     r12, rsi               ; длина
    mov     r13, rdx               ; курсор
.cnp_loop:
    mov     rdi, rbx
    mov     rsi, r12
    mov     rdx, r13
    call    commit_next_sha
    mov     r13, rdx               ; курсор следующей строки
    test    rax, rax
    jz      .cnp_none              ; заголовки коммита кончились
    cmp     r8d, 2
    jne     .cnp_loop              ; "tree " — не родитель
    pop     r13
    pop     r12
    pop     rbx
    ret
.cnp_none:
    xor     eax, eax
    mov     rdx, r12               ; курсор за концом тела
    pop     r13
    pop     r12
    pop     rbx
    ret
commit_next_parent_end:

; Время коммитера: RAX = секунды Unix или -1.
commit_committer_time:
    mov     r9, rdi                ; тело коммита
    mov     r10, rsi               ; длина
    xor     r11d, r11d             ; начало строки
.cct_line:
    cmp     r11, r10
    jae     .cct_none              ; строк не осталось
    mov     rcx, r11
.cct_eol:
    cmp     rcx, r10
    jae     .cct_eol_end
    cmp     byte [r9 + rcx], 10
    je      .cct_eol_end
    inc     rcx
    jmp     .cct_eol
.cct_eol_end:
    cmp     rcx, r11
    je      .cct_none              ; пустая строка — заголовки кончились
    mov     rdx, rcx
    sub     rdx, r11
    cmp     rdx, 11                ; короче "committer " ключевого слова нет
    jb      .cct_next
    cmp     dword [r9 + r11], 0x6D6D6F63        ; "comm"
    jne     .cct_next
    cmp     dword [r9 + r11 + 4], 0x65747469    ; "itte"
    jne     .cct_next
    cmp     word [r9 + r11 + 8], 0x2072         ; "r "
    jne     .cct_next
    lea     rsi, [r11 + 10]        ; поле имени
.cct_gt:
    cmp     rsi, rcx
    jae     .cct_bad               ; '>' нет — строку не разобрать
    cmp     byte [r9 + rsi], '>'
    je      .cct_gt_found
    inc     rsi
    jmp     .cct_gt
.cct_gt_found:
    inc     rsi
.cct_space:
    cmp     rsi, rcx
    jae     .cct_bad               ; за '>' пусто
    cmp     byte [r9 + rsi], ' '
    jne     .cct_digits
    inc     rsi
    jmp     .cct_space
.cct_digits:
    xor     eax, eax               ; секунды
    xor     edi, edi               ; число цифр
.cct_digit:
    cmp     rsi, rcx
    jae     .cct_after             ; строка кончилась на цифрах
    movzx   edx, byte [r9 + rsi]
    sub     edx, '0'
    cmp     edx, 9
    ja      .cct_after             ; не цифра
    imul    rax, rax, 10
    jo      .cct_bad               ; секунды не влезли в int64
    add     rax, rdx
    jo      .cct_bad
    inc     edi
    inc     rsi
    jmp     .cct_digit
.cct_after:
    test    edi, edi
    jz      .cct_bad               ; цифр нет — секунды не десятичные
    cmp     rsi, rcx
    jae     .cct_done              ; строка кончилась ровно на цифрах
    cmp     byte [r9 + rsi], ' '
    jne     .cct_bad               ; за секундами не смещение
.cct_done:
    ret
.cct_bad:
    mov     rax, -1
    ret
.cct_none:
    mov     rax, -1
    ret
.cct_next:
    mov     r11, rcx
    cmp     r11, r10
    jae     .cct_none              ; последняя строка без '\n'
    inc     r11                    ; через '\n'
    jmp     .cct_line
commit_committer_time_end:

; Таблица «уже видели»: RAX = 1 был / 0 вставлен / -1 полна.
hist_seen:
    test    rdi, rdi
    jz      .hs_none               ; нулевой запрос
    mov     r9, [rdi]              ; таблица
    mov     rcx, [rdi + 8]         ; число бит
    mov     r8, 1
    shl     r8, cl                 ; ёмкость 2^n записей
    mov     r10, r8
    dec     r10                    ; маска младших n бит
    mov     rax, [rdi + 16]        ; первые 8 байт SHA как big-endian
    bswap   rax
    and     rax, r10               ; номер гнезда
    xor     r11d, r11d             ; просмотрено гнёзд
.hs_probe:
    imul    rdx, rax, 24
    add     rdx, r9                ; запись таблицы
    cmp     dword [rdx + 20], 0
    je      .hs_insert             ; свободное гнездо
    mov     rsi, [rdi + 16]        ; ключ: полное сравнение 20 байт
    cmp     [rdx], rsi
    jne     .hs_next
    mov     rsi, [rdi + 24]
    cmp     [rdx + 8], rsi
    jne     .hs_next
    mov     esi, [rdi + 32]
    cmp     [rdx + 16], esi
    jne     .hs_next
    mov     eax, 1                 ; уже был
    ret
.hs_next:
    inc     rax
    and     rax, r10               ; линейное пробирование
    inc     r11
    cmp     r11, r8
    jb      .hs_probe
.hs_none:
    mov     rax, -1                ; таблица полна
    ret
.hs_insert:
    mov     rsi, [rdi + 16]
    mov     [rdx], rsi
    mov     rsi, [rdi + 24]
    mov     [rdx + 8], rsi
    mov     esi, [rdi + 32]
    mov     [rdx + 16], esi
    mov     dword [rdx + 20], 1    ; занято
    xor     eax, eax
    ret
hist_seen_end:

; Постановка в очередь: RAX = 1 добавлено / 0 полна / -1 нулевой запрос.
hist_pq_push:
    test    rdi, rdi
    jz      .hp_null               ; нулевой запрос
    mov     rsi, [rdi]             ; очередь
    mov     r8, [rsi + 8]          ; занято записей
    cmp     r8, [rsi]
    jae     .hp_full               ; места нет
    mov     r9, [rdi + 8]          ; время нового коммита
    lea     r10, [rsi + 16]        ; записи по 28 байт
    xor     ecx, ecx               ; гнездо под вставку
.hp_find:
    cmp     rcx, r8
    jae     .hp_shift              ; все старше — в конец
    imul    rdx, rcx, 28
    cmp     [r10 + rdx], r9
    jl      .hp_shift              ; первый, кто старше — сюда
    inc     rcx
    jmp     .hp_find
.hp_shift:
    mov     rax, r8
.hp_move:
    cmp     rax, rcx
    jbe     .hp_place
    imul    rdx, rax, 28
    add     rdx, r10               ; &запись[rax]
    mov     r11, [rdx - 28]
    mov     [rdx], r11
    mov     r11, [rdx - 20]
    mov     [rdx + 8], r11
    mov     r11, [rdx - 12]
    mov     [rdx + 16], r11
    mov     r11d, [rdx - 4]
    mov     [rdx + 24], r11d
    dec     rax
    jmp     .hp_move
.hp_place:
    imul    rdx, rcx, 28
    add     rdx, r10               ; &запись[гнездо]
    mov     [rdx], r9
    mov     r11, [rdi + 16]
    mov     [rdx + 8], r11
    mov     r11, [rdi + 24]
    mov     [rdx + 16], r11
    mov     r11d, [rdi + 32]
    mov     [rdx + 24], r11d
    inc     r8
    mov     [rsi + 8], r8          ; занято стало на одну больше
    mov     eax, 1
    ret
.hp_full:
    xor     eax, eax
    ret
.hp_null:
    mov     rax, -1
    ret
hist_pq_push_end:

; Извлечение из очереди: RAX = 1 достали / 0 пусто.
hist_pq_pop:
    test    rdi, rdi
    jz      .hq_empty              ; нулевой запрос
    mov     rsi, [rdi]             ; очередь
    mov     r8, [rsi + 8]          ; занято записей
    test    r8, r8
    jz      .hq_empty              ; очередь пуста
    lea     r10, [rsi + 16]        ; записи по 28 байт
    mov     rax, [r10]             ; время головы
    mov     rdx, [rdi + 8]
    mov     [rdx], rax
    mov     rdx, [rdi + 16]        ; буфер SHA на 20 байт
    mov     rax, [r10 + 8]
    mov     [rdx], rax
    mov     rax, [r10 + 16]
    mov     [rdx + 8], rax
    mov     eax, [r10 + 24]
    mov     [rdx + 16], eax
    dec     r8
    mov     [rsi + 8], r8          ; занято стало на одну меньше
    xor     ecx, ecx
.hq_move:
    cmp     rcx, r8
    jae     .hq_done
    imul    rdx, rcx, 28
    add     rdx, r10               ; &запись[rcx]
    mov     rax, [rdx + 28]
    mov     [rdx], rax
    mov     rax, [rdx + 36]
    mov     [rdx + 8], rax
    mov     rax, [rdx + 44]
    mov     [rdx + 16], rax
    mov     eax, [rdx + 52]
    mov     [rdx + 24], eax
    inc     rcx
    jmp     .hq_move
.hq_done:
    mov     eax, 1
    ret
.hq_empty:
    xor     eax, eax
    ret
hist_pq_pop_end:
