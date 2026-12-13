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
| `src/sha1.asm` | `sha1`: контрольная сумма пака и объектов |
| `src/sha256.asm` | `sha256`: хранение токенов аутентификации |
| `src/b64.asm` | `b64_decode`: Basic-заголовок авторизации |
| `src/deflate.asm` | `deflate_fixed`: zlib с фиксированным Хаффманом, LZ77 на цепочках хешей, отложенные совпадения |
| `src/huff.asm` | динамический Хаффман: токены, частоты, кодовые длины с пределом 15 бит, канонические коды, один или несколько блоков |
| `src/pack.asm` | `pack_header`, `pack_entry`, `pack_trailer` |
| `src/delta.asm` | `delta_create` и примитивы: varint, insert, copy, поиск совпадений |
| `src/inflate.asm` | `inflate`: заголовок zlib, stored, фиксированные и динамические блоки, Adler-32, коды ошибок в `inf_err` |
| `src/objmodel.asm` | объектная модель git: `obj_parse_header`, `obj_header_encode`, `sha_hex_to_bin`, `sha_bin_to_hex`, `commit_next_sha`, `commit_tree_sha` — только буферы, без системных вызовов |
| `src/refs.asm` | слой ссылок: `ref_name_valid`, `ref_parse_loose`, `ref_short_name`, `refs_next_packed`, `odb_idx_parse_line` — без состояния и системных вызовов |
| `src/odb.asm` | `tree_next_entry`, `tree_find_entry`, `tag_field`, `odb_idx_find`: деревья, annotated tag, поиск в objects.idx |
| `src/packread.asm` | чтение пака: `pack_read_header`, `pack_next_header`, `pack_read_ofs`, `pack_read_ref_delta`, `pack_inflate_entry` |
| `src/deltaapply.asm` | `delta_apply`: применение дельты git к базе |
| `src/odbio.asm` | `odb_open`, `odb_get`, `odb_put`, `object_sha`: хранилище объектов поверх драйвера ввода-вывода (callback), вызывается из C |
| `src/history.asm` | `commit_next_parent`, `commit_committer_time`, `hist_seen`, `hist_pq_push`, `hist_pq_pop`: обход истории в порядке `git rev-list` |
| `tests/call_from_c.c` | доказательство вызова ядра из C (`make check-c-call`) |
| `tests/harness.asm` | харнесс без libc: только системные вызовы write и exit |
| `tests/deltadump.asm` | сброс дельт в файл для независимой проверки на Python |
| `tests/inffuzz.asm` | драйвер фаззинга: поток из stdin, разжатое в stdout, код выхода = `inf_err` |
| `tools/vectors.py` | эталоны через zlib, binascii, hashlib и модель дельты, генератор `build/vectors.inc` |
| `tools/check_delta.py` | применение дельты по спецификации git и сверка с моделью |
| `tools/check_huff.py` | разжатие наших потоков стандартным zlib |
| `tools/fuzz_inflate.py` | дифференциальный фаззинг inflate против zlib: границы stored, высокие байты, случайные потоки |
| `tools/heat_count.py` | вызовы функций ядра за прогон харнесса: перегрев виден до запуска гейта |
| `tools/fail_map.py` | карта провалов харнесса: позиция F в выводе → имя проверки |
| `tools/coverage.py` | знаменатель из readelf и objdump, покрытие из gdb, отчёт и гейт |
| `tools/realrepo_check.py` | сверка команд чтения мини-гита с git на живом репозитории и на десятках тысяч синтетических объектов (скорость и дословность) |
| `tools/minigit_negctl.sh` | негативные контроли стенда мини-гита: сломанное ожидание и сломанная обёртка |
| `tools/bench_read.py` | показатель «быстрее git»: таблица наш/git на трёх фикстурах (точечные команды, --batch-check, --batch) и бюджеты; `make bench-minigit` |
| `docs/MINIGIT.md` | цели мини-гита (кросс-платформенность, паритет с git) и состояние: что зовёт gitsignals, что сделано, порядок закрытия разрыва |

## Мини-git (C поверх ядра)

Каталог `minigit/`: программа на C поверх ядра — весь объём первого
потребителя: `init` (раскладка `.git` как у git; своё хранилище — `init --server`), `hash-object`,
`cat-file`, `check-ref-format`,
`rev-parse`, `for-each-ref`, `rev-list`, `update-ref`, `pack-refs`, `log`,
`merge-base`, `show`, `ls-tree`, `mktree`, `commit-tree`, `fast-import`,
`count-objects`, `fsck`, `remote`, `bundle`, `fetch`, `push`, `gc`; хранилище —
формат сервера, системный git не нужен. Опция `-C <путь>` и настоящий `.git`
целиком: чтение (ссылки — срез 20, свободные объекты — 22, паки и цепочки
дельт — 23b) и запись тем же форматом, что у git (объекты, ссылки с лок-файлами
и транзакционным `--stdin`, `pack-refs` байт в байт, пак для бандла; срезы
29–32); транспорт — `remote`/`bundle` и `fetch`/`push` по локальному пути,
`file://` и bundle-файлу с refspec-шаблонами «+», «*» и `FETCH_HEAD` (срез 33);
сети ssh/http — осознанно вне рамок, отказ 129 с причиной. Обёртки ядра со
структурным выходом — `minigit/kernel.h`; сокращённый SHA, даты raw/unix,
разыменование annotated-тегов — ядро (docs/CONTRACT.md, п. 18). Стенд
`make verify-minigit` — 5527 сверок против git; формы вызовов первого
потребителя разбирает `tools/gitsignals_usage.py`. Цели проекта и состояние —
`docs/MINIGIT.md`; что не дословно и что ждёт ядра — docs/PROTOCOL.md, разделы
39–73 (в том числе потеря скорости на тысячах ссылок — `tools/realrepo_check.py`).

Кросс-платформа (цель владельца): порт ядра на AArch64 начат 2026-12-13 в
отдельном репозитории `aarch64-kernel/` (свой git, GNU as/ld для aarch64,
прогон под qemu-aarch64 без root). Статус и план модулей —
`aarch64-kernel/docs/PORTING.md`; спецификация среза — `tasks/minigit-26.md`;
реестр долгов — `docs/DEBTS.md`.

## Как проверять

    make vectors          # эталонные значения (считаются скриптом)
    make build            # nasm -f elf64 и ld
    make test             # харнесс: точка на совпадение, F на провал, код выхода = число провалов
    make validate-pack    # git index-pack принимает собранный нами пак
    make validate-deltas  # дельта применяется к цели и совпадает с моделью
    make validate-huff    # поток динамического блока разжимается стандартным zlib
    make fuzz             # дифференциальный фаззинг inflate против zlib
    make check-c-call     # ядро вызвано из C: структуры запроса и callback на C
    make minigit          # программа мини-гита на C поверх ядра
    make install          # установить её в $(PREFIX)/bin (по умолчанию /usr/local)
    make verify-minigit   # стенд «мы против git» для мини-гита
    make bench-minigit    # скорость мини-гита против git и бюджеты
    make coverage         # отчёт покрытия инструкций в reports/
    make gate             # то же, но с порогом 100 процентов и вердиктом PASS/FAIL

## Состояние (2026-12-12)

- 123 функции, 6596 инструкций, покрытие 100 процентов по каждой (гейт
  `make gate`; кэш по функциям: правка одной ~минуты, тёплый прогон <1 c,
  холодный ~30 минут).
- Векторы: `make test` — 3224 точки (эталоны zlib/hashlib/binascii и настоящий
  git для объектной модели, ссылок и деревьев — нужна установленная команда git; харнесс
  с guard-страницами против чтений за границей).
- Мини-git: `make verify-minigit` — 5527 сверок против git (разделы
  37–70 PROTOCOL); набор ссылок ищется за O(1) (раздел 42), сокращение SHA — по
  отсортированному представлению (раздел 43), точечные команды читают ссылки
  лениво (раздел 45), формы gitsignals в готовых командах — разделы 46–47,
  запись ссылок (update-ref) — раздел 48, упаковка ссылок (pack-refs) — раздел 49,
  чтение настоящего .git (ссылки, опция -C) — раздел 50, свободные объекты
  .git — раздел 52, ядро под паки (.idx v2) — раздел 53, упакованные объекты и
  дельты — раздел 54, скорость чтения паков — раздел 55, префиксный поиск в .idx —
  раздел 56, сокращения и ~N/^N — раздел 57, показатель скорости и его
  инструмент — раздел 58, скорость inflate в ядре — раздел 59, драйвер на новых
  обёртках и пороги массовой выдачи — раздел 60, Adler-32 блоками — раздел 61,
  команды log и merge-base --is-ancestor — раздел 62, общий предок merge-base,
  show -s и ls-tree -l — раздел 63, запись объектов в .git — раздел 64, запись
  ссылок в .git — раздел 65, fast-import/count-objects/fsck — раздел 66, remote и
  bundle — раздел 67, fetch и push — раздел 68, gc — раздел 69;
  `rev-parse HEAD` на 60 000 ссылок 0,0029 с против 0,0017 у git, `for-each-ref`
  быстрее git в 6 раз, точечные чтения — в 1,5–2,5 раза. Цели проекта и разрыв
  с git — `docs/MINIGIT.md`.
- Разжатие: весь zlib (stored, фиксированные, динамические блоки);
  фаззинг против zlib — 121 случай, 0 расхождений.
- Дельты: метка поколения вместо очистки таблицы, SIMD-сравнение
  (match_len 10-16х, chain_find до 7,5х), однопроходный ofs-кодер;
  история фальсифицированных гипотез (многогнёздный кэш, инверсия индекса,
  преселект пар) — в docs/PROTOCOL.md с числами.
- Аутентификационный фундамент: sha256 и b64_decode (дифференциально
  сверены с hashlib/base64 на 307 длинах и 211 случаях).
- Дисциплина эталонов: каждая оптимизация — с замером до/после и
  побайтовой неизменностью артефактов; отрицательные результаты
  фиксируются в протоколе, а не выбрасываются.