; Хранилище объектов поверх драйвера ввода-вывода: открытие индекса, чтение
; и запись объекта по SHA, SHA-1 объекта git.
; Слой работает только с буферами и callback'ами вызывающего: системных
; вызовов и файлов здесь нет, состояния в .bss тоже. Тело объекта и строку
; objects.idx читает и пишет представитель (callback), поэтому слой
; переносим на aarch64 и вызывается из C-обвязки.
;
; Контракты (docs/CONTRACT.md):
;   odb_open:   RDI = запрос {0: objects.idx, 8: длина}. RAX = число
;               корректных строк индекса (формат строки — odb_idx_parse_line);
;               -1 — встретилась неверная строка.
;   odb_get:    RDI = запрос {0: objects.idx, 8: длина idx, 16: 40 hex,
;               24: callback чтения, 32: контекст, 40: буфер, 48: вместимость}.
;               callback: RDI = контекст, RSI = смещение в objects.bin,
;               RDX = буфер, RCX = длина → RAX = прочитано байт (отрицательное
;               значение — отказ). RAX = длина тела, тело — в буфере;
;               -1 — неверный индекс; -4 — объекта нет; 0 — тело пустое
;               (длина 0); -2 — отказ callback или дочитано не столько, сколько
;               просили; -3 — вместимость меньше размера (тогда callback не
;               вызывается вовсе). Долг среза iokit-1 снят: «объекта нет» — -4,
;               ноль остался только у пустого объекта.
;   odb_put:    RDI = запрос {0: тип 1..4, 8: тело, 16: длина тела, 24: callback
;               дописать в bin, 32: контекст, 40: callback дописать строку в
;               idx, 48: буфер строки (её заполняет odb_put), 56: адрес
;               текущей длины bin (u64) или 0 — тогда смещение возвращает
;               callback bin}.
;               callback bin: RDI = контекст, RSI = данные, RDX = длина →
;               RAX = смещение записанного (отрицательное — отказ);
;               callback idx: RDI = контекст, RSI = строка, RDX = длина →
;               RAX = 0 успех, отрицательное — отказ.
;               RAX = 1 — записано; -1 — неверный тип или нулевой запрос;
;               -2 — отказ callback. Порядок: сначала тело, потом строка
;               индекса (строка без тела опаснее, чем тело без строки).
;   object_sha: RDI = запрос {0: тип, 8: тело, 16: длина, 24: буфер 20}.
;               RAX = 1 — SHA-1 объекта git (sha1 от "<тип> <размер>\0" и
;               тела); 0 — неверный тип.
;
; Строка индекса — «sha40 тип смещение размер\n», как у make_store.py.
; Её длина 45 + цифры(смещение) + цифры(размер) байт: при десятизначных
; смещении и размере это 65 байт, поэтому «не меньше 64 байт» из контракта
; заведомо довольно лишь для значений покороче. Смещение и размер пишутся
; как u64 (до 19 цифр: ответ callback'а — знаковое число, отрицательное
; значение означает отказ), размер тела в заголовке SHA-1 — через
; obj_header_encode, у которого размер 32-битный (ESI): тела от 4 ГиБ слой
; не пишет.
; Если задан адрес текущей длины bin, смещение берётся оттуда и после
; удачной записи тела увеличивается на его длину; callback bin обязан
; вернуть то же смещение — иначе строка индекса соврёт о месте тела.
;
; SHA-1 объекта считается по частям: заголовок и тело лежат в разных
; буферах, а sha1 из sha1.asm ест один непрерывный буфер (и менять его в
; этом срезе нельзя). Поэтому здесь свой поточный SHA-1 — odbio_sha1_2:
; блок 64 байта, w[80], состояние и счётчики в кадре стека, без .bss.
; Заголовок для него собирается в 32-байтном буфере стека object_sha.
;
; Callee-saved регистры (RBX, RBP, R12-R15) не изменяются, в том числе
; вокруг вызовов callback'ов. Стек — точечными push/pop и подрезкой кадра
; под буферы; выравнивание System V (RSP кратен 16 перед call) держится:
; вызывающий видит RSP = 8 (mod 16) на входе. Байты за пределами переданных
; буферов не читаются: idx читается до [idx, idx + длина), тело — до
; [тело, тело + длина).

default rel

global odb_open
global odb_open_end
global odb_get
global odb_get_end
global odb_put
global odb_put_end
global object_sha
global object_sha_end

extern odb_idx_parse_line
extern odb_idx_find
extern obj_header_encode
extern sha_bin_to_hex

; Кадр поточного SHA-1: блок, расписание, состояние, счётчики и сохранения.
%define HASH_BLK     0          ; 64 байта — текущий блок
%define HASH_W       64         ; 80 dword — расписание блока
%define HASH_H       384        ; 5 dword — состояние
%define HASH_PEND    408        ; сколько байт блока уже заполнено
%define HASH_TOTAL   416        ; сколько байт скормлено всего
%define HASH_SRC     424        ; источник на время счёта блока
%define HASH_REM     432        ; остаток длины на время счёта блока
%define HASH_OUT     440        ; куда писать дайджест
%define HASH_P2PTR   448        ; вторая часть: данные
%define HASH_P2LEN   456        ; вторая часть: длина
%define HASH_PART    464        ; 1 — кормим первую часть, 2 — вторую
%define HASH_FRAME   472        ; 472 mod 16 = 8: RSP остаётся кратен 16

section .text align=16

; Число корректных строк objects.idx: RAX = число или -1.
odb_open:
    push    rbx
    push    r12
    push    r13
    mov     rbx, [rdi]             ; начало индекса
    mov     r12, [rdi + 8]
    add     r12, rbx               ; конец данных
    xor     r13d, r13d             ; корректных строк
.o_opn_line:
    cmp     rbx, r12
    jae     .o_opn_done            ; строк не осталось
    mov     rdi, rbx
    mov     rsi, r12
    call    odb_idx_parse_line
    test    rax, rax
    jz      .o_opn_bad             ; неверная строка
    inc     r13
.o_opn_eol:
    cmp     rbx, r12
    jae     .o_opn_line            ; последняя строка без '\n' — данных больше нет
    cmp     byte [rbx], 10
    je      .o_opn_next
    inc     rbx
    jmp     .o_opn_eol
.o_opn_next:
    inc     rbx                    ; через '\n'
    jmp     .o_opn_line
.o_opn_done:
    mov     rax, r13
    pop     r13
    pop     r12
    pop     rbx
    ret
.o_opn_bad:
    mov     rax, -1
    pop     r13
    pop     r12
    pop     rbx
    ret
odb_open_end:

; Объект по 40 hex: RAX = длина тела в буфере или -1 / 0 / -2 / -3.
odb_get:
    push    rbx
    push    r12
    push    r13
    push    r14
    push    r15
    mov     rbx, rdi               ; запрос
    mov     rdi, [rbx]             ; индекс
    mov     rsi, [rbx + 8]
    mov     rdx, [rbx + 16]        ; 40 hex
    call    odb_idx_find
    cmp     rax, -1
    je      .o_get_bad             ; неверная строка индекса
    test    rax, rax
    jz      .o_get_none            ; объекта нет
    mov     r14, r8                ; размер из индекса
    mov     r12, [rbx + 48]        ; вместимость
    cmp     r12, r14
    jb      .o_get_small           ; не влезло: тело не читается
    mov     r13, rcx               ; смещение в objects.bin
    mov     r15, [rbx + 24]        ; callback чтения
    mov     rdi, [rbx + 32]        ; контекст
    mov     rsi, r13
    mov     rdx, [rbx + 40]        ; буфер
    mov     rcx, r14
    call    r15
    test    rax, rax
    js      .o_get_fail            ; отказ callback
    cmp     rax, r14
    jne     .o_get_fail            ; дочитано не столько, сколько просили
    mov     rax, r14
    jmp     .o_get_ret
.o_get_none:
    mov     rax, -4
    jmp     .o_get_ret
.o_get_bad:
    mov     rax, -1
    jmp     .o_get_ret
.o_get_small:
    mov     rax, -3
    jmp     .o_get_ret
.o_get_fail:
    mov     rax, -2
.o_get_ret:
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbx
    ret
odb_get_end:

; Запись объекта: тело, затем строка индекса. RAX = 1 / -1 / -2.
odb_put:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, 88                ; запрос object_sha (32), sha (20), цифры (20)
    mov     rbx, rdi
    test    rbx, rbx
    jz      .o_put_bad             ; нулевой запрос
    mov     r14d, [rbx]            ; тип
    cmp     r14d, 1
    jb      .o_put_bad
    cmp     r14d, 4
    ja      .o_put_bad
    mov     r13, [rbx + 16]        ; длина тела
    mov     rbp, [rbx + 56]        ; адрес текущей длины bin (может быть 0)
    xor     r15d, r15d             ; 1 — смещение берём из памяти
    test    rbp, rbp
    jz      .o_put_body
    mov     r12, [rbp]             ; смещение — текущая длина bin
    mov     r15d, 1
.o_put_body:
    mov     rdi, [rbx + 32]        ; контекст
    mov     rsi, [rbx + 8]         ; тело
    mov     rdx, r13
    call    qword [rbx + 24]       ; callback: дописать тело в bin
    test    rax, rax
    js      .o_put_fail            ; отказ callback
    test    r15d, r15d
    jz      .o_put_offset
    cmp     rax, r12
    jne     .o_put_fail            ; callback записал не туда, куда покажет строка
    lea     rax, [r12 + r13]
    mov     [rbp], rax             ; текущая длина bin выросла на длину тела
    jmp     .o_put_sha
.o_put_offset:
    mov     r12, rax               ; смещение вернул callback
.o_put_sha:
    mov     [rsp], r14             ; запрос object_sha: тип, тело, длина, буфер
    mov     rax, [rbx + 8]
    mov     [rsp + 8], rax
    mov     [rsp + 16], r13
    lea     rax, [rsp + 32]
    mov     [rsp + 24], rax
    mov     rdi, rsp
    call    object_sha
    cmp     eax, 1
    jne     .o_put_bad             ; тип проверен выше, сюда не попадаем
    lea     rdi, [rsp + 32]        ; 20 байт sha
    mov     rsi, [rbx + 48]        ; буфер строки индекса
    call    sha_bin_to_hex         ; 40 строчных hex
    mov     rbp, [rbx + 48]
    mov     byte [rbp + 40], ' '
    mov     eax, r14d
    add     eax, '0'
    mov     [rbp + 41], al         ; тип — одна цифра 1..4
    mov     byte [rbp + 42], ' '
    lea     rdi, [rbp + 43]
    mov     rsi, r12               ; смещение
    lea     rdx, [rsp + 52]        ; 20 байт под цифры
    call    odbio_put_dec
    mov     byte [rax], ' '
    lea     rdi, [rax + 1]
    mov     rsi, r13               ; размер
    lea     rdx, [rsp + 52]
    call    odbio_put_dec
    mov     byte [rax], 10
    inc     rax
    sub     rax, rbp               ; длина строки
    mov     r15, rax
    mov     rdi, [rbx + 32]        ; контекст
    mov     rsi, rbp               ; строка
    mov     rdx, r15
    call    qword [rbx + 40]       ; callback: дописать строку в idx
    test    rax, rax
    js      .o_put_fail
    mov     eax, 1
    jmp     .o_put_ret
.o_put_bad:
    mov     rax, -1
    jmp     .o_put_ret
.o_put_fail:
    mov     rax, -2
.o_put_ret:
    add     rsp, 88
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
odb_put_end:

; SHA-1 объекта git: RAX = 1 (20 байт в буфере) или 0 — неверный тип.
object_sha:
    push    rbx
    sub     rsp, 32                ; заголовок "<тип> <размер>\0"
    mov     rbx, rdi               ; запрос
    mov     edi, [rbx]             ; тип
    mov     esi, [rbx + 16]        ; размер (ESI obj_header_encode, 32 бита)
    lea     rdx, [rsp]
    call    obj_header_encode
    test    rax, rax
    jz      .o_sha_bad             ; неверный тип
    mov     rdi, rsp               ; заголовок
    mov     rsi, rax               ; длина заголовка
    mov     rdx, [rbx + 8]         ; тело
    mov     rcx, [rbx + 16]        ; длина тела
    mov     r8, [rbx + 24]         ; буфер на 20 байт
    call    odbio_sha1_2
    mov     eax, 1
    add     rsp, 32
    pop     rbx
    ret
.o_sha_bad:
    xor     eax, eax
    add     rsp, 32
    pop     rbx
    ret
object_sha_end:

; Поточный SHA-1 от двух кусков подряд: RDI = данные 1, RSI = длина 1,
; RDX = данные 2, RCX = длина 2, R8 = буфер дайджеста на 20 байт.
; Второй кусок может быть пустым (длина 0). Внутренняя функция object_sha.
odbio_sha1_2:
    push    rbx
    push    rbp
    push    r12
    push    r13
    push    r14
    push    r15
    sub     rsp, HASH_FRAME
    mov     [rsp + HASH_OUT], r8
    mov     [rsp + HASH_P2PTR], rdx
    mov     [rsp + HASH_P2LEN], rcx
    mov     qword [rsp + HASH_PART], 1
    mov     qword [rsp + HASH_PEND], 0
    mov     qword [rsp + HASH_TOTAL], 0
    mov     dword [rsp + HASH_H], 0x67452301
    mov     dword [rsp + HASH_H + 4], 0xEFCDAB89
    mov     dword [rsp + HASH_H + 8], 0x98BADCFE
    mov     dword [rsp + HASH_H + 12], 0x10325476
    mov     dword [rsp + HASH_H + 16], 0xC3D2E1F0
    mov     r11, rsi               ; остаток текущей части
.o_h_feed:
    test    r11, r11
    jnz     .o_h_bytes
    cmp     qword [rsp + HASH_PART], 1
    jne     .o_h_final             ; обе части скормлены
    mov     qword [rsp + HASH_PART], 2
    mov     rdi, [rsp + HASH_P2PTR]
    mov     r11, [rsp + HASH_P2LEN]
    jmp     .o_h_feed
.o_h_bytes:
    mov     rcx, 64
    sub     rcx, [rsp + HASH_PEND] ; сколько влезет в текущий блок
    cmp     r11, rcx
    jae     .o_h_chunk
    mov     rcx, r11
.o_h_chunk:
    mov     r8, [rsp + HASH_PEND]
    lea     r9, [rsp + r8]         ; блок + заполненная часть
    mov     r10, rcx               ; длина порции
    mov     rsi, rdi
    mov     rdi, r9
    rep     movsb
    mov     rdi, rsi               ; источник за порцией
    add     [rsp + HASH_PEND], r10
    add     [rsp + HASH_TOTAL], r10
    sub     r11, r10
    cmp     qword [rsp + HASH_PEND], 64
    jne     .o_h_feed              ; блок ещё не полон
    mov     qword [rsp + HASH_PEND], 0
    mov     [rsp + HASH_SRC], rdi
    mov     [rsp + HASH_REM], r11
    mov     r9, rsp
    call    odbio_sha1_block
    mov     rdi, [rsp + HASH_SRC]
    mov     r11, [rsp + HASH_REM]
    jmp     .o_h_feed
.o_h_final:
    mov     r8, [rsp + HASH_PEND]
    mov     byte [rsp + r8], 0x80
    inc     r8
    cmp     r8, 56
    jbe     .o_h_pad               ; бит длины хватает места в блоке
    lea     rdi, [rsp + r8]
    mov     rcx, 64
    sub     rcx, r8
    xor     eax, eax
    rep     stosb                  ; добить блок нулями
    mov     r9, rsp
    call    odbio_sha1_block
    xor     r8d, r8d
.o_h_pad:
    lea     rdi, [rsp + r8]
    mov     rcx, 56
    sub     rcx, r8
    xor     eax, eax
    rep     stosb                  ; нули до бита длины
    mov     rax, [rsp + HASH_TOTAL]
    shl     rax, 3                 ; длина в битах
    bswap   rax
    mov     [rsp + 56], rax        ; старший байт первым, как у git
    mov     r9, rsp
    call    odbio_sha1_block
    mov     rdi, [rsp + HASH_OUT]
    lea     rsi, [rsp + HASH_H]
    mov     ecx, 5
.o_h_store:
    mov     eax, [rsi]
    bswap   eax
    mov     [rdi], eax
    add     rsi, 4
    add     rdi, 4
    dec     ecx
    jnz     .o_h_store
    add     rsp, HASH_FRAME
    pop     r15
    pop     r14
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret
odbio_sha1_2_end:

; Сжатие одного блока кадра: R9 = база кадра odbio_sha1_2.
; Регистры не сохраняет (кадр уже сохранён вызывающим).
odbio_sha1_block:
    xor     ecx, ecx
.o_hb_load:
    mov     eax, [r9 + rcx * 4]    ; блок
    bswap   eax
    mov     [r9 + HASH_W + rcx * 4], eax
    inc     ecx
    cmp     ecx, 16
    jb      .o_hb_load
.o_hb_extend:
    mov     eax, [r9 + HASH_W + rcx * 4 - 12]
    xor     eax, [r9 + HASH_W + rcx * 4 - 32]
    xor     eax, [r9 + HASH_W + rcx * 4 - 56]
    xor     eax, [r9 + HASH_W + rcx * 4 - 64]
    rol     eax, 1
    mov     [r9 + HASH_W + rcx * 4], eax
    inc     ecx
    cmp     ecx, 80
    jb      .o_hb_extend
    mov     ebx, [r9 + HASH_H]
    mov     ebp, [r9 + HASH_H + 4]
    mov     r12d, [r9 + HASH_H + 8]
    mov     r13d, [r9 + HASH_H + 12]
    mov     r14d, [r9 + HASH_H + 16]
    xor     r15d, r15d
.o_hb_round:
    mov     eax, ebp               ; b
    mov     ecx, r12d              ; c
    mov     edx, r13d              ; d
    cmp     r15d, 20
    jb      .o_hb_f1
    cmp     r15d, 40
    jb      .o_hb_f2
    cmp     r15d, 60
    jb      .o_hb_f3
    mov     esi, eax
    xor     esi, ecx
    xor     esi, edx
    mov     r8d, 0xCA62C1D6
    jmp     .o_hb_f_done
.o_hb_f1:
    mov     esi, eax
    and     esi, ecx
    mov     r10d, eax
    not     r10d
    and     r10d, edx
    or      esi, r10d
    mov     r8d, 0x5A827999
    jmp     .o_hb_f_done
.o_hb_f2:
    mov     esi, eax
    xor     esi, ecx
    xor     esi, edx
    mov     r8d, 0x6ED9EBA1
    jmp     .o_hb_f_done
.o_hb_f3:
    mov     esi, eax
    and     esi, ecx
    mov     r10d, eax
    and     r10d, edx
    or      esi, r10d
    mov     r10d, ecx
    and     r10d, edx
    or      esi, r10d
    mov     r8d, 0x8F1BBCDC
.o_hb_f_done:
    mov     eax, ebx               ; a
    rol     eax, 5
    add     eax, esi
    add     eax, r14d              ; e
    add     eax, r8d               ; k
    add     eax, [r9 + HASH_W + r15 * 4]
    mov     r14d, r13d             ; e = d
    mov     r13d, r12d             ; d = c
    rol     ebp, 30
    mov     r12d, ebp              ; c = rol30(b)
    mov     ebp, ebx               ; b = a
    mov     ebx, eax               ; a = temp
    inc     r15d
    cmp     r15d, 80
    jb      .o_hb_round
    add     [r9 + HASH_H], ebx
    add     [r9 + HASH_H + 4], ebp
    add     [r9 + HASH_H + 8], r12d
    add     [r9 + HASH_H + 12], r13d
    add     [r9 + HASH_H + 16], r14d
    ret
odbio_sha1_block_end:

; Десятичная запись u64: RDI = буфер, RSI = значение, RDX = 20 байт под
; цифры (пишутся с конца). RAX = адрес за последней цифрой. Деление на 10,
; поэтому переполнения разряда не бывает ни при каком u64; буфер вывода не
; трогается, пока цифры не посчитаны.
odbio_put_dec:
    lea     r9, [rdx + 19]         ; сюда ляжет последняя цифра
    mov     rax, rsi
    xor     r10d, r10d             ; число цифр
.o_dec_digit:
    xor     edx, edx
    mov     ecx, 10
    div     rcx
    add     dl, '0'
    mov     [r9], dl
    dec     r9
    inc     r10d
    test    rax, rax
    jnz     .o_dec_digit
    inc     r9                     ; первая цифра
.o_dec_copy:
    mov     al, [r9]
    mov     [rdi], al
    inc     r9
    inc     rdi
    dec     r10d
    jnz     .o_dec_copy
    mov     rax, rdi
    ret
odbio_put_dec_end:
