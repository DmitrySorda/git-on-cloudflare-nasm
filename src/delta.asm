; Дельта git: из базового объекта строит целевой потоком инструкций copy/insert.
;
; Формат (git delta):
;   varint(размер базы) varint(размер цели) инструкции...
;   copy:   0x80|биты присутствия, затем необязательные байты смещения и размера;
;           размер 0 означает 65536;
;   insert: 1..127, затем столько же байт.
;
; Контракты:
;   delta_varint:       RDI = значение (u32), RSI = буфер. RAX = длина (1..5).
;   delta_insert_instr: EDI = счётчик 1..127, RSI = байты, RDX = буфер. RAX = 1 + счётчик.
;   delta_copy_instr:   EDI = смещение (u32), ESI = длина 1..65536, RDX = буфер.
;                       RAX = длина записи (2..8).
;   delta_emit_copies:  EDI = смещение (u32), ESI = длина (u32, не 0), RDX = буфер.
;                       RAX = записано байт; длины больше 65536 режутся на несколько copy.
;   delta_flush_literals: RDI = байты, ESI = сколько (u32), RDX = буфер.
;                       RAX = записано байт; блоки режутся по 127 байт.
;   delta_match_len:    RDI = база+позиция, RSI = цель+позиция, EDX = предел.
;                       RAX = сколько байт совпало (не больше предела).
;   delta_hash4:        EDI = четыре байта (первый в младшем), EAX = хеш 0..65535.
;   delta_create:       RDI = база, ESI = длина базы, RDX = цель, ECX = длина цели,
;                       R8 = буфер вывода, R9D = предел вывода max_size
;                       (0 — предела нет, старый вызов работает как прежде).
;                       RAX = длина дельты; 0 — база длиннее предела ИЛИ вывод
;                       не влез в max_size (срез 50: как у git, create_delta с
;                       max_size обрывает построение и отвечает «дельты нет»).
;                       Предел сверяется после заголовка и после каждой
;                       выписанной порции (литералы, копии): как только
;                       записано больше max_size байт, вызов прекращается.
;                       Равенство max_size дельте допустимо (git: outpos >
;                       max_size — отказ, outpos == max_size — нет).
;                       Если RDI и ESI совпали с предыдущим вызовом, индекс базы
;                       переиспользуется (см. «Кэш последней базы» ниже).
;
; Жадный поиск совпадений: индекс окон по четыре байта (хеш-таблица на 65536
; гнёзд плюс цепочки предыдущих позиций), просмотр не более DEPTH кандидатов.
; Хеш-таблица между вызовами не чистится: у каждого вызова своё поколение, и
; оно лежит в самом гнезде рядом с позицией (старшие 13 бит слова). Гнездо
; считается пустым, если его поколение не равно текущему. Цепочкам поколение
; не нужно: каждая вставка переписывает delta_next своей позиции.
;
; Кэш последней базы: модуль помнит пару (указатель, длина) последней
; проиндексированной базы и её поколение. Одно поколение закрепляет одну базу.
; Если следующий вызов delta_create пришёл с той же парой, индекс не
; перестраивается и поколение не инкрементируется — таблица действует.
; Условие корректности целиком на вызывающем: содержимое базы по этому
; указателю между такими вызовами не меняется. Сервер условие выполняет:
; binbuf неизменен в течение сборки пака, а каждое соединение обслуживает
; отдельный процесс (кэш не переживает смену содержимого binbuf).
; Регистры, которые функции вправе менять, перечислены в комментарии каждой из них.

default rel

global delta_varint
global delta_varint_end
global delta_insert_instr
global delta_insert_instr_end
global delta_copy_instr
global delta_copy_instr_end
global delta_emit_copies
global delta_emit_copies_end
global delta_flush_literals
global delta_flush_literals_end
global delta_match_len
global delta_match_len_end
global delta_hash4
global delta_hash4_end
global delta_create
global delta_create_end
global delta_index_builds
global delta_index_reuses
global delta_gen_resets

DELTA_MAX_BASE  equ 262144     ; больше этого базу в индекс не берём
DELTA_MIN_MATCH equ 4          ; короче этого совпадение не считаем
DELTA_DEPTH     equ 6          ; сколько кандидатов цепочки смотрим
DELTA_HASH_MUL  equ 0x9E3779B1

; Слово гнезда: старшие 13 бит — номер поколения, младшие 19 — позиция + 1.
; DELTA_MAX_BASE + 1 = 262145 укладывается в 19 бит, поколений — 8191.
DELTA_GEN_BITS  equ 19
DELTA_POS_MASK  equ (1 << DELTA_GEN_BITS) - 1
DELTA_GEN_LIMIT equ 1 << (32 - DELTA_GEN_BITS)

%if (DELTA_MAX_BASE + 1) > DELTA_POS_MASK
    %error "позиция + 1 не помещается в младшие биты слова гнезда"
%endif

section .bss

align 64
delta_head: resd 65536         ; 256 КБ: поколение << 19 | позиция в базе + 1
align 64
delta_next: resd DELTA_MAX_BASE ; 1 МБ: предыдущая позиция с тем же хешем + 1
delta_gen: resd 1              ; поколение текущего вызова delta_create (1..8191)
; Кэш последней базы: поколение закрепляет одну базу.
delta_last_base: resq 1        ; указатель последней проиндексированной базы
delta_last_len:  resd 1        ; её длина (0 и указатель 0 — кэша нет)
; Счётчики для проверок и замеров (наблюдаемость, на результаты не влияют).
delta_index_builds: resd 1     ; сколько раз строился индекс базы
delta_index_reuses: resd 1     ; сколько вызовов переиспользовали индекс
delta_gen_resets:   resd 1     ; сколько раз срабатывал полный сброс таблицы

section .text align=16

; --- varint: семь бит на байт, старший бит — признак продолжения ---
delta_varint:
    mov     eax, edi
    xor     ecx, ecx
.again:
    mov     edx, eax
    and     edx, 0x7F
    shr     eax, 7
    jz      .last
    or      edx, 0x80
    mov     [rsi + rcx], dl
    inc     rcx
    jmp     .again
.last:
    mov     [rsi + rcx], dl
    inc     rcx
    mov     rax, rcx
    ret
delta_varint_end:

; --- insert: байт-счётчик и сами байты; меняет rax, rcx, r9, r10 ---
; Копирование — кусками по 8 байт, хвост побайтово. И источник, и приёмник
; остаются в пределах [0, счётчик): полная восьмёрка берётся только когда до
; конца счётчика остаётся не меньше 8 байт (обязательство 3 контракта).
delta_insert_instr:
    mov     [rdx], dil
    mov     eax, edi              ; счётчик 1..127
    mov     ecx, eax
    xor     r9d, r9d              ; сдвиг в источнике и приёмнике
    shr     ecx, 3                ; полных восьмёрок
    jz      .tail
.chunk:
    mov     r10, [rsi + r9]
    mov     [rdx + r9 + 1], r10
    add     r9, 8
    dec     ecx
    jnz     .chunk
.tail:
    cmp     r9d, eax
    jae     .done
    mov     r10b, [rsi + r9]
    mov     [rdx + r9 + 1], r10b
    inc     r9d
    jmp     .tail
.done:
    inc     rax
    ret
delta_insert_instr_end:

; --- copy: заголовок с битами присутствия и минимально короткие поля ---
; Меняет rax, rcx, r8, r9; rbx сохраняет.
delta_copy_instr:
    push    rbx
    xor     ebx, ebx              ; сколько байт записано после заголовка
    mov     ecx, 0x80             ; собираемый заголовок
    mov     r8d, 1                ; маска бита для байтов смещения
    mov     r9d, edi              ; смещение
.off_loop:
    test    r9d, r9d
    jz      .off_done
    or      ecx, r8d
    mov     [rdx + rbx + 1], r9b
    inc     ebx
    shl     r8d, 1
    shr     r9d, 8
    jmp     .off_loop
.off_done:
    mov     r8d, 0x10             ; маска бита для байтов размера
    mov     r9d, esi              ; размер
    cmp     r9d, 0x10000
    jne     .size_loop
    xor     r9d, r9d              ; 65536 кодируется отсутствием поля размера
.size_loop:
    test    r9d, r9d
    jz      .size_done
    or      ecx, r8d
    mov     [rdx + rbx + 1], r9b
    inc     ebx
    shl     r8d, 1
    shr     r9d, 8
    jmp     .size_loop
.size_done:
    mov     [rdx], cl
    lea     rax, [rbx + 1]
    pop     rbx
    ret
delta_copy_instr_end:

; --- emit_copies: одна или несколько copy, если совпадение длиннее 65536 ---
; Меняет rax, rcx, r8, r9, r10; rbx, r12, r13, r14 сохраняет.
delta_emit_copies:
    push    rbx
    push    r12
    push    r13
    push    r14
    mov     r12, rdx              ; буфер
    mov     r13d, edi             ; текущее смещение
    mov     r14d, esi             ; остаток длины
    xor     ebx, ebx              ; записано байт
.loop:
    mov     r10d, 65536
    cmp     r14d, r10d
    jbe     .have
    jmp     .emit
.have:
    mov     r10d, r14d
.emit:
    mov     edi, r13d
    mov     esi, r10d
    lea     rdx, [r12 + rbx]
    call    delta_copy_instr
    add     rbx, rax
    add     r13d, r10d
    sub     r14d, r10d
    jnz     .loop
    mov     rax, rbx
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret
delta_emit_copies_end:

; --- flush_literals: литералы блоками не длиннее 127 байт ---
; Меняет rax, rcx, r8, r9; rbx, r12, r13, r14 сохраняет.
delta_flush_literals:
    push    rbx
    push    r12
    push    r13
    push    r14
    mov     r8, rdi               ; источник
    mov     r12, rdx              ; буфер
    mov     r14d, esi             ; сколько всего
    xor     ebx, ebx              ; сдвиг в источнике
    xor     r13d, r13d            ; записано байт
.loop:
    cmp     ebx, r14d
    jae     .done
    mov     eax, r14d
    sub     eax, ebx
    cmp     eax, 127
    jbe     .have
    mov     eax, 127
.have:
    mov     edi, eax
    mov     rsi, r8
    add     rsi, rbx
    lea     rdx, [r12 + r13]
    call    delta_insert_instr
    add     r13, rax
    lea     rbx, [rbx + rax - 1]
    jmp     .loop
.done:
    mov     rax, r13
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret
delta_flush_literals_end:

; --- match_len: сколько байт совпало, не больше предела ---
; Блок по 16 байт (SSE2: movdqu/pcmpeqb/pmovmskb/bsf) сравнивается только
; когда до предела остаётся не меньше 16 байт; иначе и в хвосте — побайтово.
; За предел не читается ни один байт (обязательство 3 контракта).
; Меняет rax, rcx, xmm0, xmm1.
delta_match_len:
    xor     eax, eax
.block:
    mov     ecx, edx
    sub     ecx, eax              ; сколько байт осталось до предела
    cmp     ecx, 16
    jb      .tail
    movdqu  xmm0, [rdi + rax]
    movdqu  xmm1, [rsi + rax]
    pcmpeqb xmm0, xmm1
    pmovmskb ecx, xmm0
    cmp     ecx, 0xFFFF
    jne     .diff
    add     eax, 16
    jmp     .block
.diff:
    xor     ecx, 0xFFFF           ; единицы — несовпавшие байты
    bsf     ecx, ecx              ; первый несовпавший; он всегда есть
    add     eax, ecx
    ret
.tail:
    cmp     eax, edx
    jae     .done
    mov     cl, [rdi + rax]
    cmp     cl, [rsi + rax]
    jne     .done
    inc     eax
    jmp     .tail
.done:
    ret
delta_match_len_end:

; --- hash4: перемешивание четырёх байт в 16-битный номер гнезда ---
delta_hash4:
    mov     eax, edi
    mov     ecx, DELTA_HASH_MUL
    imul    eax, ecx
    shr     eax, 16
    and     eax, 0xFFFF
    ret
delta_hash4_end:

; --- create: заголовок, индекс базы, жадный проход по цели ---
; Меняет rax, rcx, rdx, rsi, rdi, r8, r9, r10, r11;
; rbx, rbp, r12-r15 сохраняет. Кадр стека (64 байта):
;   [rsp+0]  позиция в цели
;   [rsp+8]  начало ещё не выписанных литералов
;   [rsp+16] лучшая длина совпадения
;   [rsp+24] лучшая позиция в базе
delta_create:
    push    rbp
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 64
    mov     rbp, r8               ; буфер вывода
    mov     r12, rdi              ; база
    mov     r13, rdx              ; цель
    mov     r14d, esi             ; длина базы
    mov     r15d, ecx             ; длина цели

    ; Предел вывода (срез 50): R9D = max_size, 0 — предела нет. Потолок лежит
    ; в кадре ([rsp + 32]) уже развёрнутым: ноль превращается в 0xFFFFFFFFFFFFFFFF,
    ; поэтому сверка на каждом выписывании — два чтения и переход, без ветки
    ; «предел задан ли». Смысл как у git: вывод больше max_size — дельты нет,
    ; ровно max_size — дельта ещё годится (create_delta: outpos > max_size).
    mov     r10d, r9d             ; предел вывода, 0 — без предела
    test    r10d, r10d
    jnz     .limit_set
    mov     r10, -1               ; без предела: потолок недостижим
.limit_set:
    mov     [rsp + 32], r10

    ; поколение вызова: чужие гнёзда становятся пустыми, таблица не чистится.
    ; В r8d живёт поколение, уже сдвинутое в старшие биты слова гнезда
    ; (r8d = поколение << DELTA_GEN_BITS); слова всех прошлых поколений строго
    ; меньше r8d, слова текущего — строго больше.
    ;
    ; Кэш последней базы: если пришла та же пара (указатель, длина), что у
    ; предыдущего вызова, поколение не растёт и индекс не перестраивается —
    ; в r9d уходит признак «индекс готов». Иначе — обычный инкремент
    ; поколения (с полным сбросом таблицы раз в DELTA_GEN_LIMIT вызовов).
    mov     r8d, [delta_gen]
    xor     r9d, r9d               ; 0 — индекс строить, 1 — переиспользовать
    cmp     r12, [delta_last_base]
    jne     .gen_bump
    cmp     r14d, [delta_last_len]
    jne     .gen_bump
    inc     dword [delta_index_reuses]
    mov     r9d, 1
    jmp     .gen_ready
.gen_bump:
    ; новое поколение отменяет закрепление прежней базы: её гнёзда станут
    ; чужими. Кэш сбрасывается на любом вызове, который не переиспользовал
    ; последнюю базу (включая слишком длинную и короткую базу).
    mov     qword [delta_last_base], 0
    inc     r8d
    cmp     r8d, DELTA_GEN_LIMIT
    jb      .gen_ready
    lea     rdi, [delta_head]      ; 13 бит исчерпаны: один полный сброс
    xor     eax, eax
    mov     ecx, 65536
    rep     stosd
    mov     r8d, 1
    inc     dword [delta_gen_resets]
.gen_ready:
    mov     [delta_gen], r8d
    shl     r8d, DELTA_GEN_BITS

    cmp     r14d, DELTA_MAX_BASE
    ja      .too_big

    ; заголовок: размер базы и размер цели
    mov     edi, r14d
    mov     rsi, rbp
    call    delta_varint
    mov     rbx, rax
    mov     edi, r15d
    lea     rsi, [rbp + rbx]
    call    delta_varint
    add     rbx, rax
    cmp     rbx, [rsp + 32]       ; заголовок уже больше предела — дельты нет
    ja      .too_big

    mov     qword [rsp + 0], 0    ; позиция в цели
    mov     qword [rsp + 8], 0    ; начало литералов

    cmp     r14d, DELTA_MIN_MATCH
    jb      .tail                 ; короткая база: индексировать нечего
    test    r9d, r9d
    jnz     .index_done           ; кэш: индекс этой базы уже построен

    ; индекс базы: гнёзда помечаются текущим поколением, затем цепочки позиций
    inc     dword [delta_index_builds]
    xor     r9d, r9d
.build:
    lea     rax, [r9 + DELTA_MIN_MATCH]
    mov     ecx, r14d
    cmp     rax, rcx
    ja      .index_done
    lea     rcx, [r12 + r9]
    mov     edi, [rcx]
    call    delta_hash4
    lea     rcx, [delta_head]
    mov     edx, [rcx + rax * 4]   ; слово гнезда: поколение | позиция + 1
    xor     r10d, r10d
    cmp     edx, r8d
    jbe     .stale_slot
    mov     r10d, edx
    and     r10d, DELTA_POS_MASK
.stale_slot:
    lea     rcx, [delta_next]
    mov     [rcx + r9 * 4], r10d   ; цепочка чужого поколения не продолжается
    lea     edx, [r9 + 1]
    or      edx, r8d               ; новое слово гнезда
    lea     rcx, [delta_head]
    mov     [rcx + rax * 4], edx
    inc     r9d
    jmp     .build

    ; индекс базы готов (построен или взят из кэша): закрепляем базу за
    ; текущим поколением, повтор этой пары не станет перестраивать индекс
.index_done:
    mov     [delta_last_base], r12
    mov     [delta_last_len], r14d

    ; проход по цели
.scan:
    mov     r9, [rsp + 0]
    lea     rax, [r9 + DELTA_MIN_MATCH]
    mov     ecx, r15d
    cmp     rax, rcx
    ja      .tail
    lea     rcx, [r13 + r9]
    mov     edi, [rcx]
    call    delta_hash4
    lea     rcx, [delta_head]
    mov     r11d, [rcx + rax * 4]  ; слово гнезда: поколение | позиция + 1
    cmp     r11d, r8d
    ja      .head_live
    xor     r11d, r11d             ; гнездо прошлого поколения — пусто
    jmp     .head_done
.head_live:
    sub     r11d, r8d              ; кандидат: позиция в базе + 1
.head_done:
    mov     qword [rsp + 16], 0
    mov     qword [rsp + 24], 0
    mov     r10d, DELTA_DEPTH
.chain:
    test    r11d, r11d
    jz      .chain_done
    dec     r11d
    mov     eax, r14d
    sub     eax, r11d             ; база: сколько осталось
    mov     ecx, r15d
    sub     ecx, r9d              ; цель: сколько осталось
    cmp     eax, ecx
    jbe     .limit_ok
    mov     eax, ecx
.limit_ok:
    mov     rdi, r12
    add     rdi, r11
    mov     rsi, r13
    add     rsi, r9
    mov     edx, eax
    call    delta_match_len
    cmp     eax, DELTA_MIN_MATCH
    jb      .chain_next
    cmp     rax, [rsp + 16]
    jbe     .chain_next
    mov     [rsp + 16], rax
    mov     [rsp + 24], r11
.chain_next:
    lea     rax, [delta_next]
    mov     r11d, [rax + r11 * 4]
    dec     r10d
    jnz     .chain
.chain_done:
    mov     rax, [rsp + 16]
    cmp     eax, DELTA_MIN_MATCH
    jb      .advance

    ; выписать литералы, накопленные до позиции
    mov     rsi, [rsp + 0]
    sub     rsi, [rsp + 8]
    jz      .no_literals
    mov     rdi, r13
    add     rdi, [rsp + 8]
    lea     rdx, [rbp + rbx]
    call    delta_flush_literals
    add     rbx, rax
    cmp     rbx, [rsp + 32]       ; литералы перевалили за max_size
    ja      .too_big
.no_literals:
    mov     edi, [rsp + 24]
    mov     esi, [rsp + 16]
    lea     rdx, [rbp + rbx]
    call    delta_emit_copies
    add     rbx, rax
    cmp     rbx, [rsp + 32]       ; копии перевалили за max_size
    ja      .too_big
    mov     r8d, [delta_gen]      ; вызовы копирования r8 портят: вернуть метку
    shl     r8d, DELTA_GEN_BITS
    mov     rax, [rsp + 16]
    add     [rsp + 0], rax
    mov     rax, [rsp + 0]
    mov     [rsp + 8], rax
    jmp     .scan
.advance:
    inc     qword [rsp + 0]
    jmp     .scan

.tail:
    mov     eax, r15d
    mov     [rsp + 0], rax
    mov     rsi, [rsp + 0]
    sub     rsi, [rsp + 8]
    jz      .done
    mov     rdi, r13
    add     rdi, [rsp + 8]
    lea     rdx, [rbp + rbx]
    call    delta_flush_literals
    add     rbx, rax
    cmp     rbx, [rsp + 32]       ; хвост литералов перевалил за max_size
    ja      .too_big
.done:
    mov     rax, rbx
    jmp     .ret
.too_big:
    xor     eax, eax
.ret:
    add     rsp, 64
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    pop     rbp
    ret
delta_create_end:
