# git-on-cloudflare-nasm

Ассемблерная часть проекта git-on-cloudflare: ядро сборки packfile и дельт на NASM
(x86-64) с покрытием 100 процентов машинных инструкций, проверяемым через objdump и gdb.

Границы и контракт: `docs/CONTRACT.md`. Дословные выводы и дефекты по ходу: `docs/PROTOCOL.md`.

## Что внутри

| Путь | Назначение |
| --- | --- |
| `src/crc32.asm` | таблица CRC-32 в .rodata, `crc32_update`, `crc32_finish` |
| `src/adler32.asm` | `adler32_update` с приведением по модулю 65521 |
| `src/ofsdelta.asm` | `ofs_delta_distance`: расстояние до базового объекта в паке |
| `src/sha1.asm` | `sha1`: контрольная сумма пака |
| `src/deflate.asm` | `deflate_fixed`: zlib с фиксированным Хаффманом, LZ77 на цепочках хешей, отложенные совпадения |
| `src/huff.asm` | динамический Хаффман: токены, частоты, кодовые длины с пределом 15 бит, канонические коды, один или несколько блоков |
| `src/pack.asm` | `pack_header`, `pack_entry`, `pack_trailer` |
| `src/delta.asm` | `delta_create` и примитивы: varint, insert, copy, поиск совпадений |
| `tests/harness.asm` | харнесс без libc: только системные вызовы write и exit |
| `tests/deltadump.asm` | сброс дельт в файл для независимой проверки на Python |
| `tools/vectors.py` | эталоны через zlib, binascii, hashlib и модель дельты, генератор `build/vectors.inc` |
| `tools/check_delta.py` | применение дельты по спецификации git и сверка с моделью |
| `tools/check_huff.py` | разжатие наших потоков стандартным zlib |
| `tools/coverage.py` | знаменатель из readelf и objdump, покрытие из gdb, отчёт и гейт |

## Как проверять

    make vectors          # эталонные значения (считаются скриптом)
    make build            # nasm -f elf64 и ld
    make test             # харнесс: точка на совпадение, F на провал, код выхода = число провалов
    make validate-pack    # git index-pack принимает собранный нами пак
    make validate-deltas  # дельта применяется к цели и совпадает с моделью
    make validate-huff    # поток динамического блока разжимается стандартным zlib
    make coverage         # отчёт покрытия инструкций в reports/
    make gate             # то же, но с порогом 100 процентов и вердиктом PASS/FAIL

## Состояние на 2026-11-20

- Модуль собран: `nasm -f elf64` плюс `ld`, код выхода 0.
- Векторы: `make test` печатает 83 точки, провалов ноль.
- Покрытие: `make gate` даёт 1388 из 1388 инструкций (37 функций), вердикт PASS, код 0.
- Дельта git: применяется к цели и совпадает байт в байт с моделью (`make validate-deltas`).
- Гейт проверен негативным контролем: на урезанном наборе векторов даёт FAIL и код 1.
- Не сделано: запись OFS_DELTA в пак и подключение к серверу — следующий этап.