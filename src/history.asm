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
;   ident_time (срез 11): RDI = запрос {0: тело коммита или тега, 8: длина,
;               16: ключевое слово («committer», «author», «tagger»), 24: его
;               длина, 32: адрес результата}. Результат — три поля по 8 байт:
;               {0: секунды Unix (int64), 8: смещение пояса в секундах со
;               знаком (+0300 -> +10800, -0530 -> -19800), 16: 1 — в строке
;               было смещение, 0 — нет}. RAX = 1 — строка найдена и
;               разобрана; 0 — строки нет или она не разбирается (результат
;               тогда обнулён). Разбор как у commit_committer_time плюс пояс:
;               цифры пояса делятся на 100 (часы) и по модулю 100 (минуты),
;               смещение = часы*3600 + минуты*60 — дословно правило git
;               (опыт: «+054500» git 2.53.0 читает как +545 ч 00 мин, «+05»
;               как +0 ч 05 мин, «+9999» как +99 ч 99 мин; байты после цифр
;               пояса не разбираются: «+0545x» = +0545). Пояс может быть
;               длиннее четырёх цифр; знак без цифр, секунды не цифрами,
;               переполнение int64 и байты после секунд не по формату «знак
;               и цифры» — отказ. Строки сообщения (после первой пустой) не
;               разбираются. Для коммита без пояса git считает дату
;               неразбираемой (%ct пуст), здесь такую строку отдаёт флаг 0:
;               контракт различает «пояса нет» и «строку не разобрать».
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
global ident_time
global ident_time_end
global ident_calendar
global ident_calendar_end
global hist_seen
global hist_seen_end
global hist_pq_push
global hist_pq_push_end
global hist_pq_pop
global hist_pq_pop_end

extern commit_next_sha

; Таблицы имён для ident_calendar: по три байта на запись, без NUL.
section .rodata align=16
ic_weekdays: db "SunMonTueWedThuFriSat"
ic_months:   db "JanFebMarAprMayJunJulAugSepOctNovDec"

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

; Секунды и пояс из строки идентичности: RAX = 1 / 0, три поля в результате.
; Ключевое слово сверяется в начале строки, за ним ровно один пробел; строки
; разбираются до первой пустой, как и в commit_committer_time.
ident_time:
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    mov     rbx, [rdi]             ; тело коммита или тега
    mov     r12, [rdi + 8]         ; длина
    mov     r13, [rdi + 16]        ; ключевое слово
    mov     r14, [rdi + 24]        ; его длина
    mov     r15, [rdi + 32]        ; адрес результата
    lea     r10, [rbx + r12]       ; конец тела
    mov     r11, rbx               ; начало текущей строки
.it_line:
    cmp     r11, r10
    jae     .it_zero               ; строк не осталось
    mov     r9, r11
.it_eol:
    cmp     r9, r10
    jae     .it_eol_end
    cmp     byte [r9], 10
    je      .it_eol_end
    inc     r9
    jmp     .it_eol
.it_eol_end:
    cmp     r9, r11
    je      .it_zero               ; пустая строка — заголовки кончились
    mov     rcx, r9
    sub     rcx, r11               ; длина строки
    cmp     rcx, r14
    jbe     .it_next               ; короче "слово " ключевого слова нет
    xor     edx, edx
.it_kw:
    cmp     rdx, r14
    jae     .it_kw_end
    mov     al, [r11 + rdx]
    cmp     al, [r13 + rdx]
    jne     .it_next               ; строка начинается с другого слова
    inc     rdx
    jmp     .it_kw
.it_kw_end:
    cmp     byte [r11 + r14], ' '
    jne     .it_next               ; за словом не пробел
    lea     rsi, [r11 + r14 + 1]   ; поле имени
.it_gt:
    cmp     rsi, r9
    jae     .it_bad                ; '>' нет — строку не разобрать
    cmp     byte [rsi], '>'
    je      .it_gt_found
    inc     rsi
    jmp     .it_gt
.it_gt_found:
    inc     rsi
.it_space:
    cmp     rsi, r9
    jae     .it_bad                ; за '>' пусто
    cmp     byte [rsi], ' '
    jne     .it_digits
    inc     rsi
    jmp     .it_space
.it_digits:
    xor     eax, eax               ; секунды
    xor     edi, edi               ; число цифр
.it_digit:
    cmp     rsi, r9
    jae     .it_after
    movzx   edx, byte [rsi]
    sub     edx, '0'
    cmp     edx, 9
    ja      .it_after
    imul    rax, rax, 10
    jo      .it_bad                ; секунды не влезли в int64
    add     rax, rdx
    jo      .it_bad
    inc     edi
    inc     rsi
    jmp     .it_digit
.it_after:
    test    edi, edi
    jz      .it_bad                ; цифр нет — секунды не десятичные
    mov     [r15], rax             ; секунды
    mov     qword [r15 + 8], 0     ; пояса пока нет
    mov     qword [r15 + 16], 0
    cmp     rsi, r9
    jae     .it_ok                 ; строка кончилась ровно на секундах
.it_gap:
    cmp     byte [rsi], ' '
    jne     .it_sign
    inc     rsi
    cmp     rsi, r9
    jb      .it_gap
    jmp     .it_ok                 ; только пробелы до конца — пояса нет
.it_sign:
    movzx   edx, byte [rsi]
    cmp     dl, '+'
    je      .it_plus
    cmp     dl, '-'
    jne     .it_bad                ; за секундами не знак пояса
    mov     r8d, 1
    jmp     .it_tz
.it_plus:
    xor     r8d, r8d
.it_tz:
    inc     rsi                    ; первая цифра пояса
    xor     eax, eax               ; число пояса без знака
    xor     ecx, ecx               ; его цифр
.it_tz_digit:
    cmp     rsi, r9
    jae     .it_tz_done
    movzx   edx, byte [rsi]
    sub     edx, '0'
    cmp     edx, 9
    ja      .it_tz_done            ; за цифрами пояса разбор кончился: как git
    imul    rax, rax, 10
    jo      .it_bad
    add     rax, rdx
    jo      .it_bad
    inc     ecx
    inc     rsi
    jmp     .it_tz_digit
.it_tz_done:
    test    ecx, ecx
    jz      .it_bad                ; знак без цифр
    mov     rcx, 100
    xor     edx, edx
    div     rcx                    ; часы и минуты пояса, как в git
    imul    rax, rax, 3600
    jo      .it_bad
    imul    rdx, rdx, 60
    jo      .it_bad
    add     rax, rdx
    jo      .it_bad
    test    r8d, r8d
    jz      .it_tz_store
    neg     rax
.it_tz_store:
    mov     [r15 + 8], rax         ; смещение в секундах со знаком
    mov     qword [r15 + 16], 1    ; пояс в строке был
.it_ok:
    mov     eax, 1
    jmp     .it_ret
.it_next:
    mov     r11, r9
    cmp     r11, r10
    jae     .it_zero
    inc     r11                    ; через '\n'
    jmp     .it_line
.it_zero:
.it_bad:
    xor     eax, eax               ; строки нет или она не разбирается
    mov     qword [r15], 0
    mov     qword [r15 + 8], 0
    mov     qword [r15 + 16], 0
.it_ret:
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret
ident_time_end:


; --- ident_calendar (срез 15): секунды + пояс -> текст календарной даты ---
;
; Запрос: {0: секунды (int64, неотрицательные — как у ident_time),
;          8: пояс в секундах (int64, со знаком), 16: 1 — пояс был,
;          24: буфер, 32: вместимость (нужна не меньше 64), 40: вид:
;            0 — «Www Mmm D HH:MM:SS YYYY +hhmm»;
;            1 — «YYYY-MM-DD»;
;            2 — только пояс, «+hhmm»}.
; RAX = длина текста без NUL (NUL пишется); -1 — вместимости меньше 64;
; -2 — дату не представить: локальное время раньше эпохи (git 2.53.0 в этом
; случае пишет «fatal: Timestamp before Unix epoch») или год раньше первого
; (только у выдуманного пояса из тела, собранного в обход git).
;
; Правила git 2.53.0 (пробы build/minigit3_probe5.log, LC_ALL=C): локальное
; время = секунды + пояс, календарь — по UTC от локального времени; день
; недели: 1970-01-01 — четверг; день месяца печатается без заполнения нулём
; («Jan 5»), год — без заполнения (вид 0) и с заполнением до 4 цифр (вид 1);
; пояс — «%+05d» от числа hhmm (часы = n/100, минуты = n%100), у нуля знак
; «+»; коммит без пояса даёт «+0000».

%define IC_FRAME 192

; Записать rax десятичным без заполнения нулями (минимум одна цифра).
%macro IC_EMIT_DEC_PLAIN 0
    lea     r9, [rsp + 188]
    xor     r8d, r8d
    mov     r10, 10
%%digits:
    xor     edx, edx
    div     r10
    add     edx, '0'
    dec     r9
    mov     [r9], dl
    inc     r8d
    test    rax, rax
    jnz     %%digits
    inc     r8d
%%copy_loop:
    dec     r8d
    jz      %%done
    mov     al, [r9]
    mov     [r12 + r14], al
    inc     r14
    inc     r9
    jmp     %%copy_loop
%%done:
%endmacro

; Записать rax десятичным, минимум ecx цифр (заполнение «0»), в буфер по
; [r12 + r14]; r14 растёт. Портит rax, rcx, rdx, r8, r9, r10.
%macro IC_EMIT_DEC 0
    lea     r9, [rsp + 188]        ; конец заготовки (20 байт в кадре)
    xor     r8d, r8d               ; цифр пока нет
    mov     r10, 10
%%digits:
    xor     edx, edx
    div     r10
    add     edx, '0'
    dec     r9
    mov     [r9], dl
    inc     r8d
    test    rax, rax
    jnz     %%digits
%%pad:
    cmp     r8d, ecx
    jae     %%copy
    dec     r9
    mov     byte [r9], '0'
    inc     r8d
    jmp     %%pad
%%copy:
    inc     r8d                    ; счётчик цифр + 1: цикл do-while
%%copy_loop:
    dec     r8d
    jz      %%done
    mov     al, [r9]
    mov     [r12 + r14], al
    inc     r14
    inc     r9
    jmp     %%copy_loop
%%done:
%endmacro

ident_calendar:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, IC_FRAME
    mov     rbx, rdi
    mov     r12, [rbx + 24]        ; буфер
    mov     r13, [rbx + 32]        ; вместимость
    xor     r14d, r14d             ; курсор
    cmp     r13, 64
    jb      .ic_small
    mov     rax, [rbx + 40]        ; вид
    mov     [rsp + 24], rax
    cmp     rax, 2
    je      .ic_off_only
    ; локальное время = секунды + (пояс, если он был)
    mov     rax, [rbx]
    xor     ecx, ecx
    cmp     qword [rbx + 16], 0
    je      .ic_no_offset
    mov     rcx, [rbx + 8]
.ic_no_offset:
    add     rax, rcx
    js      .ic_unrepresentable    ; до эпохи git пишет fatal (см. шапку)
    ; дни = локальное / 86400, секунды суток = остаток
    xor     edx, edx
    mov     rcx, 86400
    div     rcx
    mov     [rsp + 0], rax         ; дни от 1970-01-01
    mov     [rsp + 8], rdx         ; секунды суток
    ; гражданская дата из числа дней (Hinnant): z = дни + 719468
    add     rax, 719468
    js      .ic_unrepresentable
    xor     edx, edx
    mov     rcx, 146097
    div     rcx
    mov     [rsp + 16], rax        ; era
    mov     [rsp + 32], rdx        ; doe
    ; yoe = (doe - doe/1460 + doe/36524 - doe/146096) / 365
    mov     r8, [rsp + 32]
    mov     rax, r8
    xor     edx, edx
    mov     rcx, 1460
    div     rcx
    mov     r9, r8
    sub     r9, rax
    mov     rax, r8
    xor     edx, edx
    mov     rcx, 36524
    div     rcx
    add     r9, rax
    mov     rax, r8
    xor     edx, edx
    mov     rcx, 146096
    div     rcx
    sub     r9, rax
    mov     rax, r9
    xor     edx, edx
    mov     rcx, 365
    div     rcx
    mov     [rsp + 40], rax        ; yoe
    ; год = yoe + era*400
    mov     rcx, [rsp + 16]
    imul    rcx, rcx, 400
    add     rcx, rax
    mov     [rsp + 48], rcx
    ; doy = doe - (365*yoe + yoe/4 - yoe/100)
    mov     r8, [rsp + 40]         ; yoe
    imul    rcx, r8, 365
    mov     rax, r8
    shr     rax, 2                 ; yoe/4
    add     rcx, rax
    mov     rax, r8
    xor     edx, edx
    mov     r9, 100
    div     r9                     ; yoe/100
    sub     rcx, rax
    mov     rax, [rsp + 32]        ; doe
    sub     rax, rcx
    mov     [rsp + 56], rax        ; doy
    ; mp = (5*doy + 2)/153
    imul    rcx, rax, 5
    add     rcx, 2
    mov     rax, rcx
    xor     edx, edx
    mov     r9, 153
    div     r9
    mov     [rsp + 64], rax        ; mp
    ; день = doy - (153*mp + 2)/5 + 1
    imul    rcx, rax, 153
    add     rcx, 2
    mov     rax, rcx
    xor     edx, edx
    mov     r9, 5
    div     r9
    mov     rcx, [rsp + 56]
    sub     rcx, rax
    inc     rcx
    mov     [rsp + 72], rcx        ; день месяца
    ; месяц = mp + (mp < 10 ? 3 : -9); год += (месяц <= 2)
    mov     rax, [rsp + 64]
    cmp     rax, 10
    jb      .ic_mp_early
    sub     rax, 9
    jmp     .ic_mp_done
.ic_mp_early:
    add     rax, 3
.ic_mp_done:
    mov     [rsp + 80], rax        ; месяц
    mov     rcx, [rsp + 48]
    cmp     rax, 2
    ja      .ic_year_done
    inc     rcx
.ic_year_done:
    mov     [rsp + 88], rcx        ; год
    ; день недели: (дни + 4) mod 7 (1970-01-01 — четверг)
    mov     rax, [rsp + 0]
    add     rax, 4
    xor     edx, edx
    mov     rcx, 7
    div     rcx
    mov     [rsp + 96], rdx
    ; --- вид 1: «YYYY-MM-DD» ---
    cmp     qword [rsp + 24], 1
    jne     .ic_full
    mov     rax, [rsp + 88]
    IC_EMIT_DEC_PLAIN
    mov     byte [r12 + r14], '-'
    inc     r14
    mov     rax, [rsp + 80]
    mov     ecx, 2
    IC_EMIT_DEC
    mov     byte [r12 + r14], '-'
    inc     r14
    mov     rax, [rsp + 72]
    mov     ecx, 2
    IC_EMIT_DEC
    jmp     .ic_finish
    ; --- вид 0: «Www Mmm D HH:MM:SS YYYY +hhmm» ---
.ic_full:
    lea     r11, [ic_weekdays]
    mov     rax, [rsp + 96]
    lea     rax, [rax + rax * 2]
    mov     cx, [r11 + rax]
    mov     [r12 + r14], cx
    mov     cl, [r11 + rax + 2]
    mov     [r12 + r14 + 2], cl
    add     r14, 3
    mov     byte [r12 + r14], ' '
    inc     r14
    lea     r11, [ic_months]
    mov     rax, [rsp + 80]
    dec     rax
    lea     rax, [rax + rax * 2]
    mov     cx, [r11 + rax]
    mov     [r12 + r14], cx
    mov     cl, [r11 + rax + 2]
    mov     [r12 + r14 + 2], cl
    add     r14, 3
    mov     byte [r12 + r14], ' '
    inc     r14
    mov     rax, [rsp + 72]
    IC_EMIT_DEC_PLAIN
    mov     byte [r12 + r14], ' '
    inc     r14
    ; часы, минуты, секунды суток
    mov     rax, [rsp + 8]
    xor     edx, edx
    mov     rcx, 3600
    div     rcx
    mov     [rsp + 104], rax       ; часы
    mov     rax, rdx
    xor     edx, edx
    mov     rcx, 60
    div     rcx
    mov     [rsp + 112], rax       ; минуты
    mov     [rsp + 120], rdx       ; секунды
    mov     rax, [rsp + 104]
    mov     ecx, 2
    IC_EMIT_DEC
    mov     byte [r12 + r14], ':'
    inc     r14
    mov     rax, [rsp + 112]
    mov     ecx, 2
    IC_EMIT_DEC
    mov     byte [r12 + r14], ':'
    inc     r14
    mov     rax, [rsp + 120]
    mov     ecx, 2
    IC_EMIT_DEC
    mov     byte [r12 + r14], ' '
    inc     r14
    mov     rax, [rsp + 88]
    IC_EMIT_DEC_PLAIN
    ; --- пояс: «%+05d» от числа hhmm ---
.ic_offset_part:
    mov     byte [r12 + r14], ' '
    inc     r14
.ic_off_only:
    mov     rax, [rbx + 8]         ; пояс в секундах
    mov     r15, [rbx + 16]        ; был ли пояс
    test    r15, r15
    jz      .ic_off_zero
    cqo
    mov     rcx, 3600
    idiv    rcx                    ; часы (к нулю), остаток
    mov     r8, rax                ; часы со знаком
    mov     rax, rdx
    cqo
    mov     rcx, 60
    idiv    rcx                    ; минуты со знаком
    mov     r9, rax                ; минуты со знаком
    imul    rcx, r8, 100
    add     rcx, r9                ; число hhmm со знаком
    jmp     .ic_off_sign
.ic_off_zero:
    xor     ecx, ecx               ; пояса нет — «+0000»
    xor     r8d, r8d
    xor     r9d, r9d
.ic_off_sign:
    test    rcx, rcx
    jns     .ic_off_plus
    mov     byte [r12 + r14], '-'
    jmp     .ic_off_sign_done
.ic_off_plus:
    mov     byte [r12 + r14], '+'
.ic_off_sign_done:
    inc     r14
    mov     rax, r8
    test    rax, rax
    jns     .ic_off_h_ok
    neg     rax
.ic_off_h_ok:
    mov     [rsp + 128], rax        ; |часы| (макрос портит r8/r9)
    mov     rax, r9
    test    rax, rax
    jns     .ic_off_m_ok
    neg     rax
.ic_off_m_ok:
    mov     [rsp + 136], rax        ; |минуты|
    mov     rax, [rsp + 128]
    mov     ecx, 2
    IC_EMIT_DEC
    mov     rax, [rsp + 136]
    mov     ecx, 2
    IC_EMIT_DEC
.ic_finish:
    mov     byte [r12 + r14], 0    ; NUL после текста
    mov     rax, r14
    jmp     .ic_ret
.ic_small:
    mov     rax, -1
    jmp     .ic_ret
.ic_unrepresentable:
    mov     rax, -2
.ic_ret:
    add     rsp, IC_FRAME
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
ident_calendar_end:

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
