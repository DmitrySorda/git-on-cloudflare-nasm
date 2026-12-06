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
;   odb_idx_find:       RDI = содержимое objects.idx, RSI = длина, RDX = 40 hex.
;                       RAX = 1 — найдено: RDX = тип (1..4), RCX = смещение,
;                       R8 = размер; 0 — объекта нет; -1 — встретилась
;                       неверная строка (формат — как у odb_idx_parse_line):
;                       поиск прекращается, дальнейшие строки не смотрятся.
;                       Линейный проход по строкам; 40 hex сверяются побайтно.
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

default rel

global tree_next_entry
global tree_next_entry_end
global tree_find_entry
global tree_find_entry_end
global tag_field
global tag_field_end
global odb_idx_find
global odb_idx_find_end

extern odb_idx_parse_line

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
