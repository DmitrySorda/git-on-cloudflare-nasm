; Ссылки git и строка индекса объектов: имена, свободные файлы ссылок,
; packed-refs и разбор строк objects.idx.
; Слой работает только с буферами в памяти: системных вызовов и файлов нет,
; изменяемого состояния в .bss нет — каждая функция полностью определяется
; аргументами (перечисление packed-refs — курсором).
;
; Контракты (docs/CONTRACT.md):
;   ref_name_valid:     RDI = имя, RSI = длина. RAX = 1 / 0. Правила — как
;                       check_refname_format без флагов: хотя бы один '/',
;                       компонент не начинается с '.', не кончается ".lock",
;                       нет "..", "@{", '*', управляющих байт, пробела, '~',
;                       '^', ':', '?', '[', '\', имя не кончается '.', и имя
;                       не равно "@". Байты 128..255 разрешены, как у git.
;   ref_parse_loose:    RDI = содержимое файла ссылки, RSI = длина, RDX = буфер
;                       на 20 байт. RAX = 0 — не ссылка; 1 — RDX заполнен
;                       (40 hex, за которыми только концевые пробелы и
;                       переводы строк); 2 — символическая ссылка: RCX =
;                       указатель на имя цели после "ref:", R8 = длина.
;                       Как и parse_loose_ref_contents git, "ref:" без цели
;                       остаётся символической ссылкой с длиной 0; имя цели
;                       здесь не проверяется — это делает вызывающий.
;   ref_short_name:     RDI = полное имя, RSI = длина. RAX = указатель на
;                       последний компонент после '/', RDX = его длина;
;                       RAX = 0, если имя неверно или компонент пуст.
;   refs_next_packed:   RDI = содержимое packed-refs, RSI = длина,
;                       RDX = курсор (0 в первый раз). RAX = указатель на
;                       40 hex, R8 = указатель на имя, R9 = длина имени,
;                       RDX = курсор следующего вызова; RAX = 0 — записей не
;                       осталось. Строки '#' и '^' и пустые строки
;                       пропускаются; строка без 40 hex, пробела и имени
;                       тоже пропускается.
;   odb_idx_parse_line: RDI = начало строки, RSI = конец данных. RAX = 0 —
;                       строка неверна; иначе RAX = указатель на 40 hex,
;                       RDX = тип (1..4), RCX = смещение, R8 = размер.
;                       Неверна: sha не 40 hex, нет пробелов между полями,
;                       число не десятичное или больше 2^64-1, тип вне 1..4,
;                       после размера не конец строки и не '\n'.
;
; Callee-saved регистры (RBX, RBP, R12-R15) не изменяются; байты за пределами
; [вход, вход + длина) не читаются. Стек трогают только пара push/pop вокруг
; вызова ref_name_valid в ref_short_name и сам вызов sha_hex_to_bin в
; ref_parse_loose; кадров и подрезки стека нет.

default rel

global ref_name_valid
global ref_name_valid_end
global ref_parse_loose
global ref_parse_loose_end
global ref_short_name
global ref_short_name_end
global refs_next_packed
global refs_next_packed_end
global odb_idx_parse_line
global odb_idx_parse_line_end

extern sha_hex_to_bin

section .rodata align=16

; Разряды символов имени как в refs.c git: 0 — обычный, 1 — конец компонента
; '/', 2 — '.', 3 — '{', 4 — запрещённый, 5 — '*'. Индекс 0 — NUL: в argv git
; его не бывает, а по документации управляющие байты запрещены. Байты
; 128..255 в таблице git не заполнены и потому разрешены.
ref_disp:
    db 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4       ; 0x00-0x0F
    db 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4       ; 0x10-0x1F
    db 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 2, 1       ; 0x20-0x2F
    db 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 4       ; 0x30-0x3F
    db 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0       ; 0x40-0x4F
    db 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 4, 0, 4, 0       ; 0x50-0x5F
    db 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0       ; 0x60-0x6F
    db 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 4, 4       ; 0x70-0x7F
    times 128 db 0                                          ; 0x80-0xFF

; 1 — hex-символ, 0 — не hex. Нужна проверке sha в packed-refs и objects.idx.
ref_hex:
    times 48 db 0                                           ; 0x00-0x2F
    db 1, 1, 1, 1, 1, 1, 1, 1, 1, 1                         ; '0'-'9'
    times 7 db 0                                            ; 0x3A-0x40
    db 1, 1, 1, 1, 1, 1                                     ; 'A'-'F'
    times 26 db 0                                           ; 0x47-0x60
    db 1, 1, 1, 1, 1, 1                                     ; 'a'-'f'
    times 153 db 0                                          ; 0x67-0xFF

; 1 — пробел в смысле isspace git: только '\t', '\n', '\r' и ' '.
; У git \v и \f — управляющие байты, а не пробелы (ctype.c: GIT_CNTRL).
ref_space:
    times 9 db 0                                            ; 0x00-0x08
    db 1, 1, 0, 0, 1                                        ; 0x09-0x0D
    times 18 db 0                                           ; 0x0E-0x1F
    db 1                                                    ; 0x20
    times 223 db 0                                          ; 0x21-0xFF

; Десятичное поле без знака: разбирает из R11 до RSI, пишет в %1.
; Переполнение 2^64-1 и пустое поле — переход на .oip_bad.
%macro IDX_DECIMAL 1
    xor     %1, %1
    xor     edi, edi               ; число цифр
%%digits:
    cmp     r11, rsi
    jae     %%end
    movzx   eax, byte [r11]
    cmp     al, '0'
    jb      %%end
    cmp     al, '9'
    ja      %%end
    mov     rdx, 0x1999999999999999   ; (2^64-1) / 10
    cmp     %1, rdx
    ja      .oip_bad
    jne     %%multiply
    cmp     al, '5'                ; 0x1999999999999999 * 10 + 5 = 2^64-1
    ja      .oip_bad
%%multiply:
    imul    %1, %1, 10
    sub     eax, '0'
    add     %1, rax
    inc     r11
    inc     edi
    jmp     %%digits
%%end:
    test    edi, edi
    jz      .oip_bad               ; пустое поле
%endmacro

section .text align=16

; Имя ссылки по правилам check_refname_format без флагов: RAX = 1 / 0.
ref_name_valid:
    test    rsi, rsi
    jz      .rnv_bad
    cmp     rsi, 1
    jne     .rnv_init
    cmp     byte [rdi], '@'
    je      .rnv_bad
.rnv_init:
    lea     r10, [ref_disp]
    xor     ecx, ecx               ; позиция в имени
    xor     r8d, r8d               ; длина текущего компонента
    xor     r9d, r9d               ; встретился ли '/'
.rnv_loop:
    cmp     rcx, rsi
    jae     .rnv_end
    movzx   eax, byte [rdi + rcx]
    movzx   eax, byte [r10 + rax]
    cmp     eax, 1
    je      .rnv_slash
    cmp     eax, 2
    je      .rnv_dot
    cmp     eax, 3
    je      .rnv_lbrace
    test    eax, eax
    jz      .rnv_char
    jmp     .rnv_bad               ; 4 — запрещённый, 5 — '*'
.rnv_dot:
    test    r8, r8
    jz      .rnv_bad               ; компонент начинается с '.'
    cmp     byte [rdi + rcx - 1], '.'
    je      .rnv_bad               ; в компоненте ".."
    jmp     .rnv_char
.rnv_lbrace:
    test    r8, r8
    jz      .rnv_char
    cmp     byte [rdi + rcx - 1], '@'
    je      .rnv_bad               ; в имени "@{"
.rnv_char:
    inc     r8
    inc     rcx
    jmp     .rnv_loop
.rnv_slash:
    test    r8, r8
    jz      .rnv_bad               ; пустой компонент: "//", ведущий или хвостовой '/'
    cmp     r8, 5
    jb      .rnv_slash_next
    lea     r11, [rdi + rcx - 5]
    cmp     byte [r11], '.'
    jne     .rnv_slash_next
    cmp     dword [r11 + 1], 0x6B636F6C   ; "lock"
    je      .rnv_bad               ; компонент кончается на ".lock"
.rnv_slash_next:
    xor     r8d, r8d
    mov     r9d, 1
    inc     rcx
    jmp     .rnv_loop
.rnv_end:
    test    r8, r8
    jz      .rnv_bad               ; хвостовой '/'
    cmp     r8, 5
    jb      .rnv_end_dot
    lea     r11, [rdi + rsi - 5]
    cmp     byte [r11], '.'
    jne     .rnv_end_dot
    cmp     dword [r11 + 1], 0x6B636F6C
    je      .rnv_bad               ; имя кончается на ".lock"
.rnv_end_dot:
    cmp     byte [rdi + rsi - 1], '.'
    je      .rnv_bad               ; имя кончается на '.'
    test    r9d, r9d
    jz      .rnv_bad               ; нет ни одного '/'
    mov     eax, 1
    ret
.rnv_bad:
    xor     eax, eax
    ret
ref_name_valid_end:

; Свободный файл ссылки: RAX = 0 / 1 / 2, как в контракте.
ref_parse_loose:
    lea     r10, [ref_space]
    mov     r8, rsi                ; конец содержимого без хвостовых пробелов
.rpl_trim:
    test    r8, r8
    jz      .rpl_bad
    movzx   eax, byte [rdi + r8 - 1]
    movzx   eax, byte [r10 + rax]
    test    eax, eax
    jz      .rpl_trim_done
    dec     r8
    jmp     .rpl_trim
.rpl_trim_done:
    cmp     r8, 4
    jb      .rpl_sha
    cmp     dword [rdi], 0x3A666572       ; "ref:"
    jne     .rpl_sha
    mov     r9, 4
.rpl_skip:
    cmp     r9, r8
    jae     .rpl_sym
    movzx   eax, byte [rdi + r9]
    movzx   eax, byte [r10 + rax]
    test    eax, eax
    jz      .rpl_sym
    inc     r9
    jmp     .rpl_skip
.rpl_sym:
    lea     rcx, [rdi + r9]
    sub     r8, r9
    mov     eax, 2
    ret
.rpl_sha:
    cmp     r8, 40
    jne     .rpl_bad
    mov     rsi, rdx
    call    sha_hex_to_bin
    ret
.rpl_bad:
    xor     eax, eax
    ret
ref_parse_loose_end:

; Последний компонент полного имени: RAX = указатель, RDX = длина; 0 — имя неверно.
ref_short_name:
    push    rdi
    push    rsi
    call    ref_name_valid
    pop     rsi
    pop     rdi
    test    eax, eax
    jz      .rsn_bad
    xor     ecx, ecx
    xor     r8d, r8d               ; позиция последнего '/'
.rsn_loop:
    cmp     rcx, rsi
    jae     .rsn_found
    cmp     byte [rdi + rcx], '/'
    jne     .rsn_next
    mov     r8, rcx
.rsn_next:
    inc     rcx
    jmp     .rsn_loop
.rsn_found:
    lea     rax, [rdi + r8 + 1]
    mov     rdx, rsi
    sub     rdx, r8
    dec     rdx
    ret
.rsn_bad:
    xor     eax, eax
    xor     edx, edx
    ret
ref_short_name_end:

; Следующая запись packed-refs: RAX, R8, R9, RDX по контракту.
refs_next_packed:
    lea     r10, [rdi + rsi]       ; конец содержимого
    mov     r11, rdx
    test    r11, r11
    jnz     .rnp_cursor
    mov     r11, rdi               ; первый вызов: курсор 0 — начало
.rnp_cursor:
    lea     rdi, [ref_hex]
.rnp_check:
    cmp     r11, r10
    jae     .rnp_none
    mov     r9, r11
.rnp_eol:
    cmp     r9, r10
    jae     .rnp_eol_done
    cmp     byte [r9], 10
    je      .rnp_eol_done
    inc     r9
    jmp     .rnp_eol
.rnp_eol_done:
    mov     rcx, r9
    cmp     r9, r10
    jae     .rnp_next
    inc     rcx                    ; курсор следующей строки
.rnp_next:
    cmp     r9, r11
    je      .rnp_skip              ; пустая строка
    movzx   eax, byte [r11]
    cmp     al, '#'
    je      .rnp_skip
    cmp     al, '^'
    je      .rnp_skip
    mov     rax, r9
    sub     rax, r11
    cmp     rax, 42                ; 40 hex + пробел + имя
    jb      .rnp_skip
    xor     edx, edx
.rnp_hex:
    cmp     edx, 40
    jae     .rnp_hex_ok
    movzx   eax, byte [r11 + rdx]
    movzx   eax, byte [rdi + rax]
    test    eax, eax
    jz      .rnp_skip
    inc     edx
    jmp     .rnp_hex
.rnp_hex_ok:
    cmp     byte [r11 + 40], ' '
    jne     .rnp_skip
    lea     r8, [r11 + 41]
    sub     r9, r8
    mov     rax, r11
    mov     rdx, rcx
    ret
.rnp_skip:
    mov     r11, rcx
    jmp     .rnp_check
.rnp_none:
    xor     eax, eax
    mov     rdx, r10
    ret
refs_next_packed_end:

; Строка objects.idx "<sha40> <тип> <смещение> <размер>": RAX, RDX, RCX, R8.
odb_idx_parse_line:
    mov     r10, rdi               ; начало строки и 40 hex
    lea     r11, [rdi + 40]
    cmp     r11, rsi
    ja      .oip_bad               ; короче 40 байт
    lea     rdi, [ref_hex]
    xor     ecx, ecx
.oip_hex:
    movzx   eax, byte [r10 + rcx]
    movzx   eax, byte [rdi + rax]
    test    eax, eax
    jz      .oip_bad               ; sha не 40 hex
    inc     ecx
    cmp     ecx, 40
    jb      .oip_hex
    cmp     r11, rsi
    jae     .oip_bad               ; нет пробела после sha
    cmp     byte [r11], ' '
    jne     .oip_bad
    inc     r11
    IDX_DECIMAL r9                 ; тип
    cmp     r11, rsi
    jae     .oip_bad               ; нет пробела после типа
    cmp     byte [r11], ' '
    jne     .oip_bad
    inc     r11
    IDX_DECIMAL rcx                ; смещение
    cmp     r11, rsi
    jae     .oip_bad               ; нет пробела после смещения
    cmp     byte [r11], ' '
    jne     .oip_bad
    inc     r11
    IDX_DECIMAL r8                 ; размер
    cmp     r11, rsi
    jae     .oip_valid
    cmp     byte [r11], 10
    jne     .oip_bad               ; после размера лишние байты
.oip_valid:
    cmp     r9, 4
    ja      .oip_bad               ; тип вне 1..4
    test    r9, r9
    jz      .oip_bad
    mov     rdx, r9
    mov     rax, r10
    ret
.oip_bad:
    xor     eax, eax
    xor     edx, edx
    ret
odb_idx_parse_line_end:
