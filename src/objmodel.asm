; Объектная модель git: заголовок объекта, sha в hex и поля коммита.
; Слой работает только с буферами в памяти: системных вызовов и файлов нет.
;
; Контракты (docs/CONTRACT.md):
;   obj_parse_header:   RDI = данные объекта, RSI = длина.
;                       RAX = тип (1 commit, 2 tree, 3 blob, 4 tag; 0 — битый
;                       заголовок), RDX = смещение тела (после "\0").
;                       Битый: тип вне 1..4, размер не десятичный, нет пробела
;                       или "\0", размер с ведущими нулями или знаком.
;   obj_header_encode:  EDI = тип 1..4, ESI = размер, RDX = буфер (>= 32 байт).
;                       RAX = записано байт; 0 — неверный тип.
;   sha_hex_to_bin:     RDI = 40 hex-символов, RSI = буфер на 20 байт.
;                       RAX = 1 при успехе, 0 — не hex. Без стека.
;   sha_bin_to_hex:     RDI = 20 байт, RSI = буфер на 40 байт (строчные).
;                       Без стека.
;   commit_next_sha:    RDI = тело коммита, RSI = длина тела, RDX = курсор
;                       (0 в первый раз). RAX = указатель на 40 hex после
;                       "tree " или "parent " в начале строки, R8 = 1 для tree
;                       и 2 для parent, RDX = курсор для следующего вызова;
;                       RAX = 0 — строк не осталось. Заголовки коммита
;                       кончаются на первой пустой строке, поэтому ложные
;                       "tree <sha>" и "parent <sha>" из сообщения не
;                       разбираются. Строка, где после ключевого слова нет
;                       ровно 40 hex до конца строки, пропускается.
;   commit_tree_sha:    RDI = тело, RSI = длина, RDX = буфер на 20 байт.
;                       RAX = 1 и 20 байт двоичного SHA первого tree;
;                       0 — tree нет.
;
; Callee-saved регистры (RBX, RBP, R12-R15) не изменяются; байты за пределами
; [вход, вход + длина) не читаются. Стек используется только в
; commit_tree_sha, точечными push/pop.

default rel

global obj_parse_header
global obj_parse_header_end
global obj_header_encode
global obj_header_encode_end
global sha_hex_to_bin
global sha_hex_to_bin_end
global sha_bin_to_hex
global sha_bin_to_hex_end
global commit_next_sha
global commit_next_sha_end
global commit_tree_sha
global commit_tree_sha_end

section .rodata align=16
obj_hdr_commit: db "commit "
obj_hdr_tree:   db "tree "
obj_hdr_blob:   db "blob "
obj_hdr_tag:    db "tag "
hex_digits:     db "0123456789abcdef"

section .text align=16

; Разбор заголовка "<тип> <размер>\0": RAX = тип, RDX = смещение тела.
obj_parse_header:
    cmp     rsi, 6                 ; короче "tag 0\0" заголовка не бывает
    jb      .oph_bad
    mov     al, [rdi]
    cmp     al, 'c'
    je      .oph_commit
    cmp     al, 't'
    je      .oph_t
    cmp     al, 'b'
    je      .oph_blob
    jmp     .oph_bad
.oph_commit:
    cmp     rsi, 7                 ; "commit " целиком
    jb      .oph_bad
    cmp     byte [rdi + 1], 'o'
    jne     .oph_bad
    cmp     byte [rdi + 2], 'm'
    jne     .oph_bad
    cmp     byte [rdi + 3], 'm'
    jne     .oph_bad
    cmp     byte [rdi + 4], 'i'
    jne     .oph_bad
    cmp     byte [rdi + 5], 't'
    jne     .oph_bad
    cmp     byte [rdi + 6], ' '
    jne     .oph_bad
    mov     r8d, 1
    mov     r9d, 7
    jmp     .oph_size
.oph_t:
    cmp     byte [rdi + 1], 'r'
    je      .oph_tree
    cmp     byte [rdi + 1], 'a'
    jne     .oph_bad
    cmp     byte [rdi + 2], 'g'
    jne     .oph_bad
    cmp     byte [rdi + 3], ' '
    jne     .oph_bad
    mov     r8d, 4
    mov     r9d, 4
    jmp     .oph_size
.oph_tree:
    cmp     byte [rdi + 2], 'e'
    jne     .oph_bad
    cmp     byte [rdi + 3], 'e'
    jne     .oph_bad
    cmp     byte [rdi + 4], ' '
    jne     .oph_bad
    mov     r8d, 2
    mov     r9d, 5
    jmp     .oph_size
.oph_blob:
    cmp     byte [rdi + 1], 'l'
    jne     .oph_bad
    cmp     byte [rdi + 2], 'o'
    jne     .oph_bad
    cmp     byte [rdi + 3], 'b'
    jne     .oph_bad
    cmp     byte [rdi + 4], ' '
    jne     .oph_bad
    mov     r8d, 3
    mov     r9d, 5
.oph_size:
    cmp     r9, rsi
    jae     .oph_bad
    movzx   eax, byte [rdi + r9]
    cmp     al, '0'
    jb      .oph_bad               ; сюда же '+' и '-'
    cmp     al, '9'
    ja      .oph_bad
    cmp     al, '0'
    jne     .oph_digits_first
    inc     r9                     ; ноль может быть только один
    cmp     r9, rsi
    jae     .oph_bad
    cmp     byte [rdi + r9], 0
    jne     .oph_bad               ; ведущий ноль или не десятичный размер
    jmp     .oph_ok
.oph_digits_first:
    inc     r9
.oph_digits:
    cmp     r9, rsi
    jae     .oph_bad               ; до "\0" не дошли
    movzx   eax, byte [rdi + r9]
    cmp     al, '0'
    jb      .oph_after_digits
    cmp     al, '9'
    ja      .oph_after_digits
    inc     r9
    jmp     .oph_digits
.oph_after_digits:
    test    al, al
    jnz     .oph_bad               ; в размере не цифра и не конец
.oph_ok:
    lea     rdx, [r9 + 1]
    mov     eax, r8d
    ret
.oph_bad:
    xor     eax, eax
    xor     edx, edx
    ret
obj_parse_header_end:

; Сборка заголовка объекта: RAX = число байт, 0 — неверный тип.
obj_header_encode:
    mov     r9d, esi               ; размер
    cmp     edi, 1
    je      .ohe_commit
    cmp     edi, 2
    je      .ohe_tree
    cmp     edi, 3
    je      .ohe_blob
    cmp     edi, 4
    je      .ohe_tag
    xor     eax, eax
    ret
.ohe_commit:
    lea     rsi, [obj_hdr_commit]
    mov     ecx, 7
    jmp     .ohe_copy
.ohe_tree:
    lea     rsi, [obj_hdr_tree]
    mov     ecx, 5
    jmp     .ohe_copy
.ohe_blob:
    lea     rsi, [obj_hdr_blob]
    mov     ecx, 5
    jmp     .ohe_copy
.ohe_tag:
    lea     rsi, [obj_hdr_tag]
    mov     ecx, 4
.ohe_copy:
    mov     r8, rdx                ; начало вывода
    mov     rdi, rdx
    rep movsb
    mov     r10, 1                 ; старший разряд размера
.ohe_pow:
    mov     rax, r10
    imul    rax, rax, 10
    cmp     rax, r9
    ja      .ohe_digits
    mov     r10, rax
    jmp     .ohe_pow
.ohe_digits:
    mov     rax, r9
    xor     edx, edx
    div     r10
    add     al, '0'
    mov     [rdi], al
    inc     rdi
    mov     r9, rdx                ; остаток
    mov     rax, r10
    xor     edx, edx
    mov     ecx, 10
    div     rcx
    mov     r10, rax
    test    r10, r10
    jnz     .ohe_digits
    mov     byte [rdi], 0
    inc     rdi
    mov     rax, rdi
    sub     rax, r8
    ret
obj_header_encode_end:

; 40 hex-символов в 20 байт: RAX = 1 успех, 0 — не hex. Без стека.
sha_hex_to_bin:
    xor     ecx, ecx               ; позиция во входе
    xor     r8d, r8d               ; позиция в выводе
.hxb_loop:
    cmp     ecx, 40
    jae     .hxb_ok
    movzx   eax, byte [rdi + rcx]
    cmp     al, '0'
    jb      .hxb_bad
    cmp     al, '9'
    jbe     .hxb_dec
    cmp     al, 'A'
    jb      .hxb_bad
    cmp     al, 'F'
    jbe     .hxb_upper
    cmp     al, 'a'
    jb      .hxb_bad
    cmp     al, 'f'
    ja      .hxb_bad
    sub     eax, 87                ; 'a' - 10
    jmp     .hxb_have
.hxb_upper:
    sub     eax, 55                ; 'A' - 10
    jmp     .hxb_have
.hxb_dec:
    sub     eax, '0'
.hxb_have:
    test    ecx, 1
    jnz     .hxb_low
    shl     eax, 4
    mov     [rsi + r8], al
    jmp     .hxb_next
.hxb_low:
    or      byte [rsi + r8], al
    inc     r8
.hxb_next:
    inc     ecx
    jmp     .hxb_loop
.hxb_ok:
    mov     eax, 1
    ret
.hxb_bad:
    xor     eax, eax
    ret
sha_hex_to_bin_end:

; 20 байт в 40 строчных hex-символов. Без стека.
sha_bin_to_hex:
    lea     r8, [hex_digits]
    xor     ecx, ecx
.b2h_loop:
    cmp     ecx, 20
    jae     .b2h_done
    movzx   eax, byte [rdi + rcx]
    mov     edx, eax
    shr     eax, 4
    and     edx, 15
    movzx   r9d, byte [r8 + rax]
    mov     [rsi + rcx * 2], r9b
    movzx   r9d, byte [r8 + rdx]
    mov     [rsi + rcx * 2 + 1], r9b
    inc     ecx
    jmp     .b2h_loop
.b2h_done:
    mov     eax, 1
    ret
sha_bin_to_hex_end:

; Следующее поле tree/parent заголовка коммита: RAX, R8, RDX по контракту.
; Первая пустая строка закрывает блок заголовков (дальше идёт сообщение).
commit_next_sha:
    mov     r9, rdi                ; тело
    mov     r10, rsi               ; длина
    mov     r11, rdx               ; начало строки
.cns_line:
    cmp     r11, r10
    jae     .cns_none
    mov     rcx, r11
.cns_eol:
    cmp     rcx, r10
    jae     .cns_eol_end
    cmp     byte [r9 + rcx], 10
    je      .cns_eol_end
    inc     rcx
    jmp     .cns_eol
.cns_eol_end:
    mov     rsi, rcx               ; конец строки без '\n'
    mov     rdx, rsi
    sub     rdx, r11
    jz      .cns_none              ; пустая строка — заголовки кончились
    cmp     rdx, 45                ; "tree " + 40 hex
    je      .cns_tree
    cmp     rdx, 47                ; "parent " + 40 hex
    je      .cns_parent
    jmp     .cns_skip
.cns_tree:
    cmp     dword [r9 + r11], 0x65657274
    jne     .cns_skip
    cmp     byte [r9 + r11 + 4], ' '
    jne     .cns_skip
    lea     rax, [r9 + r11 + 5]
    mov     r8d, 1
    jmp     .cns_hex
.cns_parent:
    cmp     dword [r9 + r11], 0x65726170
    jne     .cns_skip
    cmp     word [r9 + r11 + 4], 0x746E
    jne     .cns_skip
    cmp     byte [r9 + r11 + 6], ' '
    jne     .cns_skip
    lea     rax, [r9 + r11 + 7]
    mov     r8d, 2
.cns_hex:
    xor     ecx, ecx
.cns_hex_loop:
    cmp     ecx, 40
    jae     .cns_found
    movzx   edx, byte [rax + rcx]
    cmp     dl, '0'
    jb      .cns_skip
    cmp     dl, '9'
    jbe     .cns_hex_next
    cmp     dl, 'a'
    jb      .cns_hex_upper
    cmp     dl, 'f'
    jbe     .cns_hex_next
    jmp     .cns_skip
.cns_hex_upper:
    cmp     dl, 'A'
    jb      .cns_skip
    cmp     dl, 'F'
    ja      .cns_skip
.cns_hex_next:
    inc     ecx
    jmp     .cns_hex_loop
.cns_found:
    mov     rdx, rsi
    cmp     rdx, r10
    jae     .cns_found_ret
    inc     rdx                    ; курсор — начало следующей строки
.cns_found_ret:
    ret
.cns_skip:
    mov     r11, rsi
    cmp     r11, r10
    jae     .cns_none
    inc     r11                    ; через '\n'
    jmp     .cns_line
.cns_none:
    xor     eax, eax
    mov     rdx, r10
    ret
commit_next_sha_end:

; Двоичный SHA первого tree коммита: RAX = 1, иначе 0.
commit_tree_sha:
    push    rdi
    push    rsi
    push    rdx
    xor     edx, edx
.cts_loop:
    mov     rdi, [rsp + 16]
    mov     rsi, [rsp + 8]
    call    commit_next_sha
    test    rax, rax
    jz      .cts_none
    cmp     r8d, 1
    jne     .cts_loop
    mov     rdi, rax
    mov     rsi, [rsp]
    call    sha_hex_to_bin
    add     rsp, 24
    ret
.cts_none:
    add     rsp, 24
    xor     eax, eax
    ret
commit_tree_sha_end:
