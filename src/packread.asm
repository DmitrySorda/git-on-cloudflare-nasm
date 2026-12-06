; Чтение packfile: заголовок пака, заголовки записей и база дельты.
; Слой работает только с буферами в памяти: системных вызовов и файлов нет,
; изменяемого состояния в .bss нет — каждая функция полностью определяется
; аргументами (проход по паку — курсором).
;
; Контракты (docs/CONTRACT.md):
;   pack_read_header:    RDI = пак, RSI = длина. RAX = 1 — заголовок верен:
;                        RDX = версия (2 или 3), RCX = число объектов
;                        (32 бита); RAX = 0 — сигнатура не PACK, версия не
;                        2/3 или длина меньше 32 байт (12 байт заголовка и
;                        20 байт трейлера).
;   pack_next_header:    RDI = пак, RSI = конец данных, RDX = курсор (адрес
;                        первого байта заголовка записи). RAX = 1: R8 = тип
;                        записи (1 commit, 2 tree, 3 blob, 4 tag, 6
;                        OFS_DELTA, 7 REF_DELTA), RCX = размер из заголовка
;                        (для дельты — длина тела дельты), RDX = курсор сразу
;                        за заголовком; RAX = 0 — тип 0 или 5 либо заголовок
;                        не кончается до конца данных.
;   pack_read_ofs:       RDI = пак, RSI = конец данных, RDX = курсор (первый
;                        байт расстояния OFS_DELTA). RAX = 1: RCX = расстояние
;                        до базового объекта (положительное число, как в
;                        index-pack), RDX = курсор за числом; RAX = 0 —
;                        число не кончается до конца данных.
;   pack_read_ref_delta: RDI = пак, RSI = конец данных, RDX = курсор (первый
;                        байт SHA базы). RAX = 1: R9 = указатель на 20 байт
;                        SHA базы, RDX = курсор за ними; RAX = 0 — до конца
;                        данных меньше 20 байт.
;   pack_inflate_entry:  RDI = пак, RSI = граница записи (адрес первого байта
;                        следующей записи или трейлера), RDX = курсор (первый
;                        байт сжатого потока), RCX = буфер, R8 = вместимость.
;                        RAX = число байт тела; -1 — ошибка формата (код в
;                        inf_err); -2 — тело не влезло в вместимость; -3 —
;                        курсор за границей. R9 = адрес первого байта за
;                        zlib-потоком (он же граница следующей записи).
;                        Читаются только байты [курсор, граница): байты
;                        между концом потока и границей не читаются.
;
; Формат — gitformat-pack. Заголовок пака: сигнатура "PACK", версия и число
; объектов big-endian. Заголовок записи: тип в битах 4..6 первого байта,
; размер — 7-битными группами, младшие 4 бита в первом байте; для дельты это
; длина несжатого тела дельты. Расстояние OFS_DELTA кодируется теми же
; группами, но перед прибавлением следующей группы к накопленному числу
; прибавляется единица и делается сдвиг на 7 (get_delta_base в git), поэтому
; расстояние восстанавливается как разность смещений запись-база. Байты за
; пределами [начало, конец) не читаются: конец — RSI, для заголовка пака —
; длина буфера.
;
; Callee-saved регистры (RBX, RBP, R12-R15) не изменяются; стек не
; используется. Разжатие тела записи (pack_inflate_entry) делегируется
; inflate_lim из src/inflate.asm переходом без возврата: состояние чтения
; и стек — заботы вызываемого, у самих функций этого файла их нет.

default rel

global pack_read_header
global pack_read_header_end
global pack_next_header
global pack_next_header_end
global pack_read_ofs
global pack_read_ofs_end
global pack_read_ref_delta
global pack_read_ref_delta_end
global pack_inflate_entry
global pack_inflate_entry_end

extern inflate_lim

section .text align=16

; Заголовок пака: RAX = 1 / 0, RDX = версия, RCX = число объектов.
pack_read_header:
    cmp     rsi, 32                ; 12 байт заголовка плюс 20 байт трейлера
    jb      .prh_bad
    cmp     dword [rdi], 'PACK'
    jne     .prh_bad
    mov     edx, [rdi + 4]
    bswap   edx                    ; версия big-endian
    cmp     edx, 2
    je      .prh_version_ok
    cmp     edx, 3
    jne     .prh_bad
.prh_version_ok:
    mov     ecx, [rdi + 8]
    bswap   ecx                    ; число объектов big-endian
    mov     eax, 1
    ret
.prh_bad:
    xor     eax, eax
    ret
pack_read_header_end:

; Заголовок записи: RAX = 1 / 0, R8 = тип, RCX = размер, RDX = курсор.
pack_next_header:
    cmp     rdx, rsi
    jae     .pnh_bad               ; заголовка нет: курсор на конце данных
    movzx   eax, byte [rdx]
    inc     rdx
    mov     r8d, eax
    shr     r8d, 4
    and     r8d, 7                 ; три бита типа
    test    r8d, r8d
    jz      .pnh_bad               ; тип 0 недопустим
    cmp     r8d, 5
    je      .pnh_bad               ; тип 5 зарезервирован
    mov     r11d, eax
    and     r11d, 0x0F             ; младшие 4 бита размера
    mov     r9d, 4                 ; сдвиг следующей группы
.pnh_more:
    test    al, 0x80
    jz      .pnh_done
    cmp     rdx, rsi
    jae     .pnh_bad               ; продолжение за концом данных
    movzx   eax, byte [rdx]
    inc     rdx
    mov     r10d, eax
    and     r10d, 0x7F             ; семь бит группы
    mov     ecx, r9d
    shl     r10, cl
    or      r11, r10
    add     r9d, 7
    jmp     .pnh_more
.pnh_done:
    mov     rcx, r11
    mov     eax, 1
    ret
.pnh_bad:
    xor     eax, eax
    ret
pack_next_header_end:

; Расстояние OFS_DELTA: RAX = 1 / 0, RCX = расстояние, RDX = курсор.
pack_read_ofs:
    cmp     rdx, rsi
    jae     .pro_bad               ; числа нет: курсор на конце данных
    movzx   eax, byte [rdx]
    inc     rdx
    mov     ecx, eax
    and     ecx, 0x7F              ; младшая группа
    test    al, 0x80
    jz      .pro_done
.pro_more:
    inc     rcx                    ; между группами прибавляется единица
    shl     rcx, 7
    cmp     rdx, rsi
    jae     .pro_bad               ; продолжение за концом данных
    movzx   eax, byte [rdx]
    inc     rdx
    mov     r8d, eax
    and     r8d, 0x7F              ; следующая группа
    or      rcx, r8
    test    al, 0x80
    jnz     .pro_more
.pro_done:
    mov     eax, 1
    ret
.pro_bad:
    xor     eax, eax
    ret
pack_read_ofs_end:

; SHA базы REF_DELTA: RAX = 1 / 0, R9 = 20 байт, RDX = курсор.
pack_read_ref_delta:
    cmp     rdx, rsi
    ja      .prd_bad               ; курсор за концом данных
    mov     rax, rsi
    sub     rax, rdx
    cmp     rax, 20
    jb      .prd_bad               ; до конца данных меньше 20 байт
    mov     r9, rdx
    add     rdx, 20
    mov     eax, 1
    ret
.prd_bad:
    xor     eax, eax
    ret
pack_read_ref_delta_end:

; Сжатое тело записи: RDX = первый байт потока, RSI = граница записи.
; Разжатие — inflate_lim на длине [курсор, граница); переход без возврата,
; поэтому R9 = первый байт за потоком возвращается вызывающему как есть.
pack_inflate_entry:
    cmp     rdx, rsi
    ja      .pie_far                ; курсор за границей записи
    mov     rax, rsi
    sub     rax, rdx                ; сколько байт до границы
    mov     rdi, rdx                ; сжатый поток
    mov     rsi, rax
    mov     rdx, rcx                ; буфер вывода
    mov     rcx, r8                 ; вместимость буфера
    jmp     inflate_lim
.pie_far:
    mov     rax, -3
    ret
pack_inflate_entry_end:
