; Хеш-таблица строк objects.idx и чтение объекта через неё.
; Слой работает только с буферами в памяти: системных вызовов и файлов здесь
; нет, состояния в .bss тоже — вся память вызывающего (таблица гнёзд и буфер
; тела). Поэтому слой переносим на aarch64 и вызывается из C-обвязки.
;
; Контракты (docs/CONTRACT.md, срез 9):
;   odb_idx_hash_build: RDI = запрос {0: objects.idx, 8: длина, 16: таблица,
;               24: число бит n}. Запись таблицы — 8 байт: смещение начала
;               строки в байтах от начала индекса (u64) или -1 «пусто».
;               Таблица целиком заполняется «пусто», затем каждая корректная
;               строка вставляется: гнездо — первые 8 байт SHA big-endian,
;               младшие n бит; коллизии — линейное пробирование; сверка
;               ключа — полное сравнение 40 байт. Повторный SHA второй раз не
;               вставляется (остаётся первая строка). RAX = число вставленных
;               строк; -1 — неверная строка индекса; -2 — таблица мала
;               (вставка не нашла гнезда).
;   odb_idx_hash_find: RDI = запрос {0: idx, 8: длина idx, 16: таблица,
;               24: число бит n, 32: 40 hex}. RAX = 1 — найдено: RDX = тип,
;               RCX = смещение, R8 = размер; 0 — объекта нет; -1 — запись
;               таблицы не годна для этого индекса (таблица строилась не по
;               нему): смещение за пределами данных, не начало строки (не 0 и
;               перед ним не '\n') или строка не разбирается.
;   odb_get_hashed: RDI = запрос {0: idx, 8: длина idx, 16: 40 hex,
;               24: callback чтения, 32: контекст, 40: буфер, 48: вместимость,
;               56: таблица, 64: число бит n}. Чтение тела — тот же callback,
;               что у odb_get; поиск строки — через таблицу, а не линейным
;               проходом. RAX = длина тела, тело — в буфере; -1 — неверный
;               индекс; -4 — объекта нет (callback не вызывается); 0 — тело
;               пустое; -2 — отказ callback или дочитано не столько, сколько
;               просили; -3 — вместимость меньше размера (callback не
;               вызывается).
;
; В таблице хранится смещение начала строки, а не номер строки: поиск идёт к
; строке прямо по смещению (адрес индекса плюс смещение), без прохода по
; строкам. Строка индекса — текст переменной длины, поэтому смещение и есть
; её адрес; разбор строки (odb_idx_parse_line) — только для той строки,
; которую указала таблица. Перед разбором смещение проверяется: оно меньше
; длины данных, и это начало строки — 0 или байт перед ним равен '\n'. Хеш —
; те же 8 байт, что у hist_seen: первые 8 байт SHA как big-endian, младшие n
; бит; в индексе SHA записан hex, поэтому первые 16 hex-символов переводятся в
; это число (регистр букв на гнездо не влияет: сверка ключа идёт байтами, как
; у odb_idx_find).
;
; Callee-saved регистры (RBX, RBP, R12-R15) не изменяются. Стек — точечными
; push/pop и подрезкой под запрос odb_idx_hash_find и под сохранения типа,
; смещения и размера найденной строки. Байты за пределами переданных буферов
; не читаются: idx — до [idx, idx + длина), таблица — до ёмкости 2^n записей,
; тело — до [буфер, буфер + вместимость). Проверка «начало строки» читает
; idx[смещение - 1] только при 0 < смещение < длина, то есть внутри данных.

default rel

global odb_idx_hash_build
global odb_idx_hash_build_end
global odb_idx_hash_find
global odb_idx_hash_find_end
global odb_get_hashed
global odb_get_hashed_end

extern odb_idx_parse_line

section .text align=16

; Таблица гнёзд по objects.idx: RAX = вставленных строк / -1 / -2.
odb_idx_hash_build:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 24                ; [0] 40 hex текущей строки, [8] её адрес
    mov     rbx, [rdi]             ; начало индекса
    mov     r12, rbx
    add     r12, [rdi + 8]         ; конец данных
    mov     r13, [rdi + 16]        ; таблица
    mov     ecx, [rdi + 24]        ; число бит n
    mov     r14, 1
    shl     r14, cl                ; ёмкость 2^n записей
    dec     r14                    ; маска младших n бит
    mov     rdi, r13
    mov     rax, -1
    lea     rcx, [r14 + 1]
    rep     stosq                  ; таблица целиком «пусто»
    xor     ebp, ebp               ; вставленных строк
    mov     r15, rbx               ; начало текущей строки
.oihb_line:
    cmp     r15, r12
    jae     .oihb_done             ; строк не осталось
    mov     rdi, r15
    mov     rsi, r12
    call    odb_idx_parse_line
    test    rax, rax
    jz      .oihb_bad              ; неверная строка индекса
    mov     [rsp], rax             ; 40 hex текущей строки
    mov     [rsp + 8], r15         ; её адрес: в гнездо пойдёт смещение
    mov     rdi, rax
    call    idxhash_slot
    and     rax, r14               ; гнездо
    mov     r10, rax
    xor     r11d, r11d             ; просмотрено гнёзд
.oihb_probe:
    mov     rax, [r13 + r10 * 8]
    cmp     rax, -1
    je      .oihb_insert           ; свободное гнездо
    mov     rsi, r12
    sub     rsi, rbx
    cmp     rax, rsi               ; смещение за данными: ключ не тот
    jae     .oihb_next
    lea     rdi, [rbx + rax]       ; строка, записанная в гнезде
    mov     rsi, [rsp]
    mov     ecx, 40
    repe    cmpsb                  ; ключ целиком: 40 байт одной инструкцией
    jne     .oihb_next             ; ключ другой — линейное пробирование
    jmp     .oihb_skip             ; повторный SHA: остаётся первая строка
.oihb_next:
    inc     r11
    inc     r10
    and     r10, r14
    cmp     r11, r14
    jbe     .oihb_probe            ; просмотрены ещё не все гнёзда
    jmp     .oihb_small            ; таблица мала
.oihb_insert:
    mov     rax, [rsp + 8]
    sub     rax, rbx               ; смещение начала строки
    mov     [r13 + r10 * 8], rax   ; смещение строки (вместо номера)
    inc     rbp
.oihb_skip:
    mov     rdi, r15
    mov     rsi, r12
    call    idx_line_end
    mov     r15, rax               ; начало следующей строки
    jmp     .oihb_line
.oihb_done:
    mov     rax, rbp
    jmp     .oihb_ret
.oihb_bad:
    mov     rax, -1
    jmp     .oihb_ret
.oihb_small:
    mov     rax, -2
.oihb_ret:
    add     rsp, 24
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
odb_idx_hash_build_end:

; Поиск строки по таблице: RAX = 1 / 0 / -1, поля — в RDX, RCX, R8.
odb_idx_hash_find:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 40                ; [0] тип, [8] смещение, [16] размер,
                                   ; [24] просмотрено гнёзд, [32] гнездо
    mov     rbx, [rdi]             ; начало индекса
    mov     r12, rbx
    add     r12, [rdi + 8]         ; конец данных
    mov     r13, [rdi + 16]        ; таблица
    mov     ecx, [rdi + 24]        ; число бит n
    mov     r14, 1
    shl     r14, cl                ; ёмкость 2^n записей
    dec     r14                    ; маска младших n бит
    mov     r15, [rdi + 32]        ; 40 hex запроса
    mov     rdi, r15
    call    idxhash_slot
    and     rax, r14
    mov     [rsp + 32], rax        ; гнездо запроса
    mov     qword [rsp + 24], 0    ; просмотрено гнёзд
.oihf_probe:
    mov     r10, [rsp + 32]
    add     r10, [rsp + 24]
    and     r10, r14               ; гнездо с учётом пробирования
    mov     rbp, [r13 + r10 * 8]   ; смещение строки
    cmp     rbp, -1
    je      .oihf_none             ; свободное гнездо: объекта нет
    mov     rax, r12
    sub     rax, rbx               ; длина данных
    cmp     rbp, rax
    jae     .oihf_bad              ; смещение за данными: таблица от другого
    test    rbp, rbp
    jz      .oihf_line             ; 0 — начало первой строки
    cmp     byte [rbx + rbp - 1], 10
    jne     .oihf_bad              ; перед смещением не '\n': не начало строки
.oihf_line:
    lea     rdi, [rbx + rbp]       ; строка — сразу по смещению
    mov     rsi, r12
    call    odb_idx_parse_line
    test    rax, rax
    jz      .oihf_bad              ; неверная строка индекса по пути
    mov     [rsp], rdx             ; тип
    mov     [rsp + 8], rcx         ; смещение
    mov     [rsp + 16], r8         ; размер
    mov     rdi, rax
    mov     rsi, r15
.oihf_cmp:
    mov     ecx, 40
    repe    cmpsb                  ; ключ целиком: 40 байт одной инструкцией
    jne     .oihf_next             ; ключ другой — дальше по пробированию
    mov     rdx, [rsp]             ; найдено: тип, смещение, размер
    mov     rcx, [rsp + 8]
    mov     r8, [rsp + 16]
    mov     eax, 1
    jmp     .oihf_ret
.oihf_next:
    inc     qword [rsp + 24]
    mov     r10, [rsp + 24]
    cmp     r10, r14
    jbe     .oihf_probe            ; просмотрены ещё не все гнёзда
.oihf_none:
    xor     eax, eax               ; объекта нет
    jmp     .oihf_ret
.oihf_bad:
    mov     rax, -1
.oihf_ret:
    add     rsp, 40
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
odb_idx_hash_find_end:

; Объект по 40 hex через таблицу: RAX = длина тела или -1 / -2 / -3 / -4.
odb_get_hashed:
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 48                ; запрос odb_idx_hash_find (40 байт)
    mov     rbx, rdi               ; запрос odb_get с таблицей
    mov     rax, [rbx]
    mov     [rsp], rax
    mov     rax, [rbx + 8]
    mov     [rsp + 8], rax
    mov     rax, [rbx + 56]
    mov     [rsp + 16], rax        ; таблица
    mov     rax, [rbx + 64]
    mov     [rsp + 24], rax        ; число бит n
    mov     rax, [rbx + 16]
    mov     [rsp + 32], rax        ; 40 hex
    mov     rdi, rsp
    call    odb_idx_hash_find
    cmp     rax, -1
    je      .oigh_bad              ; неверная строка индекса
    test    rax, rax
    jz      .oigh_none             ; объекта нет
    mov     r14, r8                ; размер из индекса
    mov     r12, [rbx + 48]        ; вместимость
    cmp     r12, r14
    jb      .oigh_small            ; не влезло: тело не читается
    mov     r13, rcx               ; смещение в objects.bin
    mov     r15, [rbx + 24]        ; callback чтения
    mov     rdi, [rbx + 32]        ; контекст
    mov     rsi, r13
    mov     rdx, [rbx + 40]        ; буфер
    mov     rcx, r14
    call    r15
    test    rax, rax
    js      .oigh_fail             ; отказ callback
    cmp     rax, r14
    jne     .oigh_fail             ; дочитано не столько, сколько просили
    mov     rax, r14
    jmp     .oigh_ret
.oigh_none:
    mov     rax, -4
    jmp     .oigh_ret
.oigh_bad:
    mov     rax, -1
    jmp     .oigh_ret
.oigh_small:
    mov     rax, -3
    jmp     .oigh_ret
.oigh_fail:
    mov     rax, -2
.oigh_ret:
    add     rsp, 48
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret
odb_get_hashed_end:

; Первые 8 байт SHA как big-endian: RDI = 40 hex → RAX = это число.
; Читает ровно 16 байт и меняет только RAX, RCX, RDX.
idxhash_slot:
    xor     eax, eax
    xor     ecx, ecx
.is_hex:
    movzx   edx, byte [rdi + rcx]
    or      dl, 0x20               ; 'A'-'F' считаем как строчные
    sub     edx, '0'
    cmp     edx, 10
    jb      .is_digit
    sub     edx, 39                ; 'a' - '0' - 10
.is_digit:
    shl     rax, 4
    or      rax, rdx
    inc     ecx
    cmp     ecx, 16
    jb      .is_hex
    ret
idxhash_slot_end:

; Начало следующей строки: RDI = начало текущей, RSI = конец данных.
; RAX = адрес за '\n' (или конец данных, если '\n' нет). Меняет RAX, RCX,
; RDX, RDI; DF не трогает. repne scasb ищет '\n' одной инструкцией, а не
; побайтным циклом: цена строки — один проход, а не остановка на каждом байте.
idx_line_end:
    mov     rdx, rsi               ; без '\n' — конец данных
    mov     rcx, rsi
    sub     rcx, rdi               ; остаток данных
    mov     al, 10
    repne   scasb                  ; RDI — за найденным '\n'
    mov     rax, rdx
    cmove   rax, rdi               ; '\n' найден: RDI уже за ним
    ret
idx_line_end_end:
