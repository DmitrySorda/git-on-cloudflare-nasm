# Мини-git: цели и состояние

Цели зафиксированы по решению владельца 2026-12-10. До этого они жили
только в задачах срезов (tasks/minigit-*.md) и разделах 37–43 PROTOCOL.
Этот файл — единственное место, где цель проекта записана целиком.

## 1. Цель проекта (со слов владельца)

1. Кросс-платформенное приложение: не только Linux x86-64, но и мобильные
   платформы (aarch64/ARM, Android, iOS).
2. Меньше и быстрее git.
3. Тот же семантический функционал, что у git, с теми же названиями
   команд и подкоманд.
4. Объём функционала задаёт фактическое потребление первого потребителя —
   скрипта ~/Projects/gitsignals/gitsignals.sh (5391 строка, 348 КБ).

## 2. Что и сколько зовёт gitsignals (замер 2026-12-10)

Скан сохраняемыми скриптами build/scan_git_usage.py и
build/scan_git_forms.py с учётом продолжений строк по обратному слешу; строки
комментариев и echo/printf из счёта исключены: 149 вызовов git,
23 подкоманды.

| подкоманда | вызовов | состояние в мини-гите |
| --- | --- | --- |
| cat-file | 33 | есть; нет -e, --batch-check, <тип> <объект>, <rev>:<path> |
| for-each-ref | 27 | есть; нет %(contents:subject) |
| rev-parse | 18 | есть |
| update-ref | 13 | нет |
| rev-list | 11 | есть; нет --no-merges |
| log | 7 | нет |
| merge-base | 7 | нет |
| hash-object | 5 | есть |
| remote | 5 | нет |
| mktree | 4 | нет |
| init | 3 | есть; нет --bare |
| bundle | 3 | нет |
| commit-tree | 2 | нет |
| count-objects | 2 | нет |
| fast-import | 1 | нет |
| pack-refs | 1 | нет |
| gc | 1 | нет |
| check-ref-format | 1 | есть |
| show | 1 | нет |
| ls-tree | 1 | нет |
| fetch | 1 | нет |
| push | 1 | нет |
| fsck | 1 | нет |
| **итого** | **149** | 7 подкоманд, 98 вызовов |

Поля for-each-ref: %(refname) 24, %(objectname) 8, %(contents:subject) 2,
%(committerdate:unix) 1, %(refname:short) 1, %(objectname:short) 1.
Формы rev-parse: --verify -q 14, без флагов 4. cat-file: -p 16, -s 4,
без флагов 4, -t 3, --batch 3, -e 2, --batch-check 1. update-ref: --stdin 7,
без флагов 5, -d 1. hash-object: -w --stdin 3, -w 2. init: -q 2, --bare 1.

## 3. Состояние на 2026-12-10

- Команды: init (-q, --bare), hash-object (-t, -w), cat-file (-t|-s|-p|-e|
  --batch|--batch-check|<тип> <объект>, <rev>:<path>, ^{…}), check-ref-format,
  rev-parse (--verify, -q, --short, ^{tree}/^{commit}, сокращённый SHA,
  <rev>:<path>), for-each-ref (--format с %(contents)/%(contents:body)/
  %(contents:subject), --sort, --count, --points-at), rev-list (--count,
  --parents, -n, --max-count, --no-merges, ^rev, A..B), update-ref (<ref> <new>,
  <ref> <new> <old> (CAS), -d, --stdin с update/create/delete, одна транзакция),
  pack-refs (--all, без флагов — только теги; packed-refs байт в байт как у git).
- Покрытие потребления: 9 подкоманд из 23 — 112 вызовов из 149 (75,2 %); все
  поддержаны дословно: срез 16 закрыл cat-file -e/--batch-check/<тип>,
  rev-list --no-merges, %(contents:subject), init --bare; срез 17 — <rev>:<path>,
  <rev>^{commit}, init -q, %(contents); срез 18 — update-ref (13 вызовов);
  срез 19 — pack-refs (1). Остаются 14 подкоманд и 37 вызовов.
- Разрыв с .git закрывается поэтапно: срез 20 дал опцию `-C` и ЧТЕНИЕ .git в
  режиме read-only — ссылки (рабочее дерево, голый репозиторий, worktree с
  файлом .git, commondir, packed-refs, отсоединённый HEAD, unborn); на .git
  работают for-each-ref (%(refname), %(refname:short), %(objectname)),
  rev-parse по именам/HEAD/40 hex и check-ref-format; срез 22 добавил ЧТЕНИЕ
  СВОБОДНЫХ ОБЪЕКТОВ .git (objects/<xx>/<38 hex> через zlib, SHA-1 сверяется) —
  на .git заработали cat-file (все формы), rev-list, rev-parse (^{…},
  <rev>:<path>, --short, сокращённый SHA), поля объектов в for-each-ref и
  hash-object без -w. Срез 23b добавил УПАКОВАННЫЕ объекты: поиск по всем
  objects/pack/*.idx через ядро, чтение записи пака и цепочек дельт
  (OFS_DELTA и REF_DELTA через delta_apply, глубина до 64, LRU-кэш 32 МиБ) —
  теперь читается настоящий репозиторий целиком, как его читает git. Запись в
  .git запрещена. Срез 24b включил сокращённый SHA на упакованных репозиториях
  (rev-parse --short/--short=N, %(objectname:short), --verify <8hex>, неоднозначный
  префикс с диагностикой git) и <rev>~N/<rev>^N — из чтения gitsignals не осталось
  неподдержанных форм. Скорость
  (срезы 23c–23d) доведена почти до git: --batch-check на 741 упакованном
  объекте 6 мс (git 3,5), на СМЕШАННОМ репозитории 15 мс (git 13–26), одиночный
  -t 1,0–1,3 мс; -t/-s/-e работают как у git (только заголовок, без SHA-1),
  а -p/--batch у свободного объекта дополнительно сверяют SHA-1 — наша
  документированная строгость. Хранилище мини-гита (objects.idx + objects.bin +
  refs.list) продолжает работать как раньше.
- Платформа: ядро — NASM, -f elf64, System V AMD64 (5595 инструкций);
  драйвер — portable C без __asm__, ввод-вывод через pread/pwrite; сборка
  make + nasm -f elf64; бинарник build/minigit — 217 408 байт, ELF x86-64,
  glibc. Целей под aarch64, Android, iOS, Windows, macOS нет ни одной.
- Стенд и проверки: make verify-minigit — PASS 3570 сверок (стенды срезов
  16–24); make test — 3168 точек, 0 F; make check-c-call — 21/0; make gate по
  reports/coverage.md — 6267 из 6267 инструкций, 120 функций, PASS.
- Скорость — ВЕДЁТСЯ инструментом tools/bench_read.py (`make bench-minigit`).
  Три фикстуры (упакованный клон, свободные объекты, синтетика с дельтами),
  9 команд, медиана 5 прогонов, бюджеты наш/git: точечные 2,0x,
  --batch-check 2,5x, --batch 3,5x; нарушение — код 1. Снимок 2026-12-11
  (27 сверок бюджета, 0 провалов): точечные команды 0,39–0,66x (быстрее git),
  --batch-check 0,68–1,70x, --batch 0,63–2,34x. Главный остаток — материализация
  цепочек дельт и скорость inflate в ядре (75 МБ/с против ~300 у zlib).
  Пороги есть и в стенде 27 (`make verify-minigit`): --batch-check 1460 упакованных
  объектов ≤ 300 мс, -t/-s одного свободного объекта ≤ 5 мс, смешанный ≤ 40 мс.
  Кто ведёт: оркестратор при приёмке каждого среза — прогон `make bench-minigit`
  и запись снимка в этот раздел; история чисел — docs/PROTOCOL.md §55, §57, §58.
- Дерево git: коммиты 92d3e84 (срезы 15–17), 63cb966 (18), 59fb2c2 (19),
  46fac19 (20), b55379b (21), 9490ad8 (22), 8089af3 (23a), 8bf516f (23b),
  2d8026e (23c–23d), 41f2224 (24a) и 6fc913f (24b); поверх — снимок показателя
  скорости (tools/bench_read.py, `make bench-minigit`); документация — разделы
  44–58 PROTOCOL.

## 4. Порядок закрытия разрыва

1. Формы внутри уже готовых команд — ВЫПОЛНЕНО срезами 16 и 17: все 98 вызовов
   реализованных семи подкоманд поддержаны (docs/PROTOCOL.md, разделы 46–47).
2. Запись ссылок — ВЫПОЛНЕНО срезами 18 и 19: update-ref (13 вызовов, раздел
   48) и pack-refs (1, раздел 49); packed-refs мини-гита побайтово равен
   файлу git в четырёх раскладках хранилища.
3. Чтение настоящего .git: ссылки и опция -C — ВЫПОЛНЕНО срезом 20 (раздел
   50); обёртки ядра для объектов (inflate_lim_s, obj_parse_header_s) — срезом 21
   (раздел 51). Осталось: свободные объекты .git в драйвере (objects/xx/yyyy) —
   срезы 22, 23a и 23b — ВЫПОЛНЕНЫ (разделы 52–54): настоящий .git читается
   целиком, включая упакованные объекты и цепочки дельт. Осталось: сокращённый
   SHA при наличии паков (нужна функция ядра prefix-поиска по .idx) — срез 24;
   производительность на паках — срезы 23c–23d (ВЫПОЛНЕНО, раздел 55).
   Ядро под сокращения — срез 24a (раздел 56), драйвер сокращений при паках и
   ~N/^N — срез 24b (раздел 57). ИЗ ЧТЕНИЯ GITSIGNALS НЕ ОСТАЛОСЬ НЕПОДДЕРЖАННЫХ
   ФОРМ. Осталось вне чтения: log, merge-base, show/ls-tree, mktree/commit-tree,
   транспорт, запись в .git, кросс-платформа; .idx v1; скорость inflate в ядре.
4. История и вывод: log (7), merge-base --is-ancestor (6), show (1),
   ls-tree (1).
5. Сборка объектов: mktree (4), commit-tree (2), fast-import (1).
6. Транспорт и обслуживание: remote (5), bundle (3), fetch (1), push (1),
   gc (1), count-objects (2), fsck (1).
7. Кросс-платформа: порт ядра и цели сборки под aarch64, Android, iOS,
   Windows, macOS — без этого цель «кросс-платформенное» не выполнена.

## 5. Как проверяется

Каждая новая форма — стендом «мы против git» (minigit/verify.sh):
дословная сверка stdout и кода выхода с git 2.53.0 на настоящем git.
Покрытие ядра — make gate (100 % инструкций); нагрузки — tools/heat_count.py;
отрицательные контроли — tools/minigit_negctl.sh.
