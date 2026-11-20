# git-on-cloudflare-nasm

Ассемблерная часть проекта git-on-cloudflare. Этап 1: CRC-32 и Adler-32 на NASM (x86-64)
с покрытием 100 процентов машинных инструкций, проверяемым через objdump и gdb.

Границы и контракт: `docs/CONTRACT.md`.

## Что внутри

| Путь | Назначение |
| --- | --- |
| `src/crc32.asm` | таблица CRC-32 в .rodata, `crc32_update`, `crc32_finish` |
| `src/adler32.asm` | `adler32_update` с приведением по модулю 65521 |
| `tests/harness.asm` | харнесс без libc: только системные вызовы write и exit |
| `tools/vectors.py` | эталонные значения через zlib и binascii, генератор `build/vectors.inc` |
| `tools/coverage.py` | знаменатель из readelf и objdump, покрытие из gdb, отчёт и гейт |

## Как проверять

    make vectors     # эталонные значения (считаются скриптом)
    make build       # nasm -f elf64 и ld
    make test        # харнесс: точка на совпадение, F на провал, код выхода = число провалов
    make coverage    # отчёт покрытия инструкций в reports/
    make gate        # то же, но с порогом 100 процентов и вердиктом PASS/FAIL

## Состояние на 2026-11-19

- Созданы исходники, харнесс, генератор векторов, измеритель покрытия, Makefile.
- Сборка и прогон не выполнялись: на машине отсутствует NASM.
- Конвейер измерения проверен отдельно на объекте, собранном gcc (см. `docs/PROTOCOL.md`).
