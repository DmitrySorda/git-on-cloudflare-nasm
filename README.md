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
| `src/inflate.asm` | `inflate`: заголовок zlib, stored, фиксированные и динамические блоки, Adler-32, коды ошибок в `inf_err` |
| `tests/harness.asm` | харнесс без libc: только системные вызовы write и exit |
| `tests/deltadump.asm` | сброс дельт в файл для независимой проверки на Python |
| `tests/inffuzz.asm` | драйвер фаззинга: поток из stdin, разжатое в stdout, код выхода = `inf_err` |
| `tools/vectors.py` | эталоны через zlib, binascii, hashlib и модель дельты, генератор `build/vectors.inc` |
| `tools/check_delta.py` | применение дельты по спецификации git и сверка с моделью |
| `tools/check_huff.py` | разжатие наших потоков стандартным zlib |
| `tools/fuzz_inflate.py` | дифференциальный фаззинг inflate против zlib: границы stored, высокие байты, случайные потоки |
| `tools/fail_map.py` | карта провалов харнесса: позиция F в выводе → имя проверки |
| `tools/coverage.py` | знаменатель из readelf и objdump, покрытие из gdb, отчёт и гейт |

## Как проверять

    make vectors          # эталонные значения (считаются скриптом)
    make build            # nasm -f elf64 и ld
    make test             # харнесс: точка на совпадение, F на провал, код выхода = число провалов
    make validate-pack    # git index-pack принимает собранный нами пак
    make validate-deltas  # дельта применяется к цели и совпадает с моделью
    make validate-huff    # поток динамического блока разжимается стандартным zlib
    make fuzz             # дифференциальный фаззинг inflate против zlib
    make coverage         # отчёт покрытия инструкций в reports/
    make gate             # то же, но с порогом 100 процентов и вердиктом PASS/FAIL

## Состояние на 2026-11-21

- Модуль собран: `nasm -f elf64` плюс `ld`, код выхода 0.
- Векторы: `make test` печатает 124 точки, провалов ноль.
- Разжатие: stored, фиксированные и динамические блоки; всякий поток, принимаемый zlib, разжимается байт в байт (`make fuzz` — 121 из 121 случая); позитивные векторы самопроверяются zlib, негативные им отвергаются.
- Покрытие: `make gate` даёт 1849 из 1849 инструкций (44 функции, чанки по 800 инструкций на gdb-прогон), вердикт PASS, код 0.
- Дельта git: применяется к цели и совпадает байт в байт с моделью (`make validate-deltas`).
- Гейт проверен негативным контролем: на непокрытой функции даёт FAIL и код 1.
- Не сделано: приём пуша receive-pack — следующий этап.