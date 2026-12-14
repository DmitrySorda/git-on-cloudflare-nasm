# Задача: срез 44 — долг D-9: разбор находок анализаторов и снижение базового уровня

Дерево: основной проект. НЕ коммитить, не пушить, не `git add`. Ядро src/*.asm не трогать (`make gate` не запускать).

## Зачем

`make analyze` (`tools/analyzers.sh`) ввёл все анализаторы в обязательную проверку; известные находки
зафиксированы в `tools/analyzer-baseline.txt` (рост = провал MUST). Долг D-9 — разобрать эти находки:
для каждой решить «настоящая / ложная», настоящие исправить, ложные сделать невидимыми для инструмента
(аннотация, проверка, перестройка кода — не подавление без пояснения), и СНИЗИТЬ базовый уровень.

## Что разобрать (числа на 2026-12-14, `build/analyze/report.md`)

1. `clang --analyze`: `core.*/deadcode.*` — 22 (NonNullParamChecker 8, UndefinedBinaryOperatorResult 5,
   NullDereference 5, DeadStores 3, uninitialized.Assign 1). Список — `build/analyze/clang-analyze.log`.
   Начать с NullDereference (`body`, `p`, `buf`) и UndefinedBinaryOperatorResult (garbage value):
   проверить инварианты вызывающих; где инвариант верен — сделать его видимым (проверка/атрибут),
   где нет — исправить. DeadStores — или убрать присваивание, или объяснить, почему оно нужно.
2. `clang --analyze` `unix.Malloc` — 14 (утечки до выхода процесса) — классифицировать: если это
   действительно «до выхода», описать это в комментарии у места и исключить из счёта; если утечка
   в цикле/на повторном вызове — исправить.
3. `clang-tidy` — 908; из них 822 — `clang-analyzer-security.insecureAPI.*` (sprintf/strcpy). Решить:
   либо точечно убрать небезопасные вызовы (проверять границы), либо обосновать в комментарии и
   исключить класс из целевого набора в `tools/analyzers.sh` с пояснением; остальные 86 — разобрать.
4. `flawfinder` ≥ 4 — 37 (в т.ч. `strcpy` в minigit.c:24417 — проверить буфер и заменить).
5. `LeakSanitizer` — 47 команд с утечками (структуры `objects_open`/`refset`/`store_open_writable`,
   `xstrdup` конфигурации, `format_*` буферы) — это «до выхода процесса»; подтвердить и описать;
   после снижения базового уровня — уменьшить ASAN_OPTIONS или оставить `detect_leaks=1` с пояснением.
6. Мелочь: `sparse` 2, `shfmt` 7, `bandit` 18, `pylint` 1764 (1344 — f-строки), `mypy` 4 — по силам
   уменьшить или обосновать.

## Обязательные правила

* Память: тяжёлое (прогон analyze, verify, bench, сборка) — только по одной команде через
  `tools/memguard.sh run <метка> <сек> -- ...`; вывод анализаторов — в файлы; `analyze` идёт ~8 минут,
  его запускать через `tools/memguard.sh run 'analyze' 900 -- make analyze > build/analyze/... 2>&1`
  один раз на итерацию. `shellcheck` по `verify.sh` НЕ запускать (падает по памяти: пик 1,37 ГБ).
* Каждое исключение из находок (подавление, атрибут) — с письменным пояснением в коде или в скрипте.
* Базовый уровень обновляется ТОЛЬКО вниз (или с письменным объяснением, почему вырос).

## Приёмка

`make minigit` — 0 предупреждений; `make test` — 3224/0 F; `make check-c-call` — 21/0;
`make analyze` — PASS, итог в `build/analyze/report.md` (базовый уровень ниже исходного, все MUST PASS);
`make verify-minigit` — PASS 8256/0; `make bench-minigit` — 27/0; `tools/minigit_negctl.sh` — OK;
`git status --short` — только minigit/*, tools/*, docs/*. Документы: PROTOCOL (раздел 99+), DEBTS —
строка D-9 с новыми числами, MINIGIT при необходимости.

ОТЧЁТ: build/minigit-44-progress.md и текстом. Без schemaJson.