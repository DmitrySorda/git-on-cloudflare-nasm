; Применение дельты git: база плюс поток инструкций copy/insert дают целевой
; объект. Обратная операция к src/delta.asm, формат один и тот же.
;
; Формат (git delta):
;   varint(размер базы) varint(размер результата) инструкции...
;   copy:   0x80 | биты присутствия, затем байты смещения (биты 0..3) и
;           размера (биты 4..6) только у присутствующих полей; размер 0
;           означает 65536;
;   insert: 1..127, затем столько же байт.
;
; Контракт (docs/CONTRACT.md):
;   delta_apply: RDI = база, RSI = длина базы, RDX = дельта, RCX = длина
;                дельты, R8 = буфер, R9 = вместимость. RAX = число записанных
;                байт; -1 — дельта неверна: заголовок не varint или обрезан,
;                размер базы не равен длине базы, copy за пределами базы,
;                байты счётчика/смещения обрезаны, varint длиннее 64 бит,
;                результат не равен заявленному размеру, лишние байты в
;                конце, нулевой литерал;
;                -2 — не влезло в буфер (проверяется до записи за границу).
;
; Чтение — только в пределах [база, база + длина базы) и
; [дельта, дельта + длина дельты); запись — только ниже R8 + R9. Callee-saved
; регистры (RBX, RBP, R12-R15) не изменяются; стек — точечными push/pop
; вокруг rep movsb (в нём заняты RSI/RDI, а RSI хранит длину базы).
; Вспомогательная da_varint стоит сразу за телом delta_apply и входит в
; границы delta_apply..delta_apply_end, как inf_dyn_table у inflate. Она же
; обслуживает delta_varint_at — отдельную функцию того же разбора по смещению
; (срез 25а): той же логики в ядре по-прежнему одна копия, а обёртка
; delta_varint_s в src/capi.asm даёт её драйверу из C.
;
; Контракт (срез 25а, docs/CONTRACT.md):
;   delta_varint_at: RDI = данные, RSI = длина, RDX = курсор (смещение от
;                    начала данных, 0 — сначала).
;                    RAX = 1 — число разобрано: R8 = значение, RDX = курсор
;                    за числом; RAX = 0 — обрыв или переполнение 64 бит:
;                    R8 = 0, RDX не сдвинут.

default rel

global delta_apply
global delta_apply_end
global delta_varint_at
global delta_varint_at_end

section .text align=16

; delta_apply: RDI = база, RSI = длина базы, RDX = дельта, RCX = длина дельты,
; R8 = буфер, R9 = вместимость. RAX = число байт, -1 — дельта неверна,
; -2 — не влезло в буфер.
delta_apply:
    push    rbx
    push    rbp
    push    r12
    push    r13
    mov     r10, rdx
    add     r10, rcx                ; первый байт за дельтой
    mov     r11, r8
    add     r11, r9                 ; первый байт за буфером
    mov     rbx, r8                 ; начало результата

    call    da_varint               ; размер базы
    jc      .da_bad
    cmp     rax, rsi
    jne     .da_bad                 ; база не та, к которой построена дельта
    call    da_varint               ; размер результата
    jc      .da_bad
    mov     r9, rax                 ; заявленный размер результата

.da_loop:
    cmp     rdx, r10
    jae     .da_done
    movzx   eax, byte [rdx]         ; байт инструкции
    inc     rdx
    test    al, 0x80
    jz      .da_insert

    ; --- copy: необязательные байты смещения (0..3) и размера (4..6) ---
    xor     r12d, r12d              ; смещение в базе
    xor     r13d, r13d              ; длина копии
    test    al, 0x01
    jz      .da_c2
    cmp     rdx, r10
    jae     .da_bad
    movzx   r12d, byte [rdx]
    inc     rdx
.da_c2:
    test    al, 0x02
    jz      .da_c3
    cmp     rdx, r10
    jae     .da_bad
    movzx   ecx, byte [rdx]
    inc     rdx
    shl     ecx, 8
    or      r12d, ecx
.da_c3:
    test    al, 0x04
    jz      .da_c4
    cmp     rdx, r10
    jae     .da_bad
    movzx   ecx, byte [rdx]
    inc     rdx
    shl     ecx, 16
    or      r12d, ecx
.da_c4:
    test    al, 0x08
    jz      .da_c5
    cmp     rdx, r10
    jae     .da_bad
    movzx   ecx, byte [rdx]
    inc     rdx
    shl     ecx, 24
    or      r12d, ecx
.da_c5:
    test    al, 0x10
    jz      .da_c6
    cmp     rdx, r10
    jae     .da_bad
    movzx   ecx, byte [rdx]
    inc     rdx
    mov     r13d, ecx
.da_c6:
    test    al, 0x20
    jz      .da_c7
    cmp     rdx, r10
    jae     .da_bad
    movzx   ecx, byte [rdx]
    inc     rdx
    shl     ecx, 8
    or      r13d, ecx
.da_c7:
    test    al, 0x40
    jz      .da_copy
    cmp     rdx, r10
    jae     .da_bad
    movzx   ecx, byte [rdx]
    inc     rdx
    shl     ecx, 16
    or      r13d, ecx
.da_copy:
    test    r13, r13
    jnz     .da_copy_len
    mov     r13d, 0x10000           ; размер 0 означает 65536
.da_copy_len:
    mov     rax, r12                ; копия не должна выйти за базу
    add     rax, r13
    cmp     rax, rsi
    ja      .da_bad
    mov     rax, r8                 ; и за буфер вывода
    add     rax, r13
    cmp     rax, r11
    ja      .da_full
    push    rsi
    push    rdi
    lea     rsi, [rdi + r12]        ; источник в базе
    mov     rdi, r8                 ; приёмник — результат
    mov     rcx, r13
    rep movsb
    mov     r8, rdi
    pop     rdi
    pop     rsi
    jmp     .da_loop

    ; --- insert: счётчик 1..127 и столько же байт ---
.da_insert:
    mov     ecx, eax
    test    ecx, ecx
    jz      .da_bad                 ; нулевой литерал недопустим
    mov     rax, r10                ; байты литерала должны быть в дельте
    sub     rax, rdx
    cmp     rax, rcx
    jb      .da_bad
    mov     rax, r8                 ; и влезть в буфер
    add     rax, rcx
    cmp     rax, r11
    ja      .da_full
    push    rsi
    push    rdi
    mov     rsi, rdx                ; литерал из дельты
    mov     rdi, r8
    rep movsb
    mov     rdx, rsi                ; курсор дельты за литералом
    mov     r8, rdi
    pop     rdi
    pop     rsi
    jmp     .da_loop

.da_done:
    mov     rax, r8                 ; результат должен совпасть с заявленным
    sub     rax, rbx
    cmp     rax, r9
    jne     .da_bad
    jmp     .da_ret
.da_bad:
    mov     rax, -1
    jmp     .da_ret
.da_full:
    mov     rax, -2
.da_ret:
    pop     r13
    pop     r12
    pop     rbp
    pop     rbx
    ret

; varint из дельты: RDX = курсор, R10 = конец дельты.
; RAX = значение, RDX = курсор за числом; CF = 1 — обрыв или переполнение.
; Меняет rax, rcx, r12, r13; r10, rdx — по смыслу.
da_varint:
    xor     eax, eax
    xor     ecx, ecx                ; сдвиг следующей семёрки бит
.dv_loop:
    cmp     rdx, r10
    jae     .dv_bad                 ; конец дельты раньше конца числа
    movzx   r12d, byte [rdx]
    inc     rdx
    mov     r13, r12
    and     r13, 0x7F
    cmp     ecx, 63
    jne     .dv_shift
    test    r13b, 0x7E              ; старше 64 бит: размер не помещается
    jnz     .dv_bad
.dv_shift:
    shl     r13, cl
    or      rax, r13
    test    r12b, 0x80
    jz      .dv_ok
    add     ecx, 7
    cmp     ecx, 64
    jb      .dv_loop
.dv_bad:
    stc
    ret
.dv_ok:
    clc
    ret
delta_apply_end:

; delta_varint_at: разбор varint формата дельты по смещению (срез 25а).
; RDI = данные, RSI = длина, RDX = курсор (смещение от начала данных).
; RAX = 1 — число разобрано: R8 = значение, RDX = курсор за числом;
; RAX = 0 — обрыв или переполнение 64 бит: R8 = 0, RDX не сдвинут.
; Читает только байты [0, длина) — за концом данных не читается. Callee-saved
; (R12, R13 в da_varint) сохраняются; стек — точечными push/pop.
; Меняет rax, rcx, r8, r9, r10, r11, rdx.
delta_varint_at:
    push    r12
    push    r13
    sub     rsp, 8                  ; выравнивание: перед call RSP кратен 16
    mov     r11, rdi                ; начало данных
    mov     r9, rdx                 ; переданный курсор — на случай отказа
    mov     r10, rdi
    add     r10, rsi                ; первый байт за данными
    add     rdx, rdi                ; курсор-указатель
    call    da_varint
    jc      .dva_bad
    sub     rdx, r11                ; курсор за числом — снова смещение
    mov     r8, rax                 ; значение
    mov     eax, 1                  ; разобрано
    jmp     .dva_ret
.dva_bad:
    mov     rdx, r9                 ; курсор не сдвинут
    xor     r8d, r8d                ; значения нет
    xor     eax, eax
.dva_ret:
    add     rsp, 8
    pop     r13
    pop     r12
    ret
delta_varint_at_end:
