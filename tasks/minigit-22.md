# Задача: мини-git, срез 33 — транспорт (2): fetch и push по локальному пути и из бандла

Дерево: ~/Projects/git-on-cloudflare-nasm (HEAD 1e6bc17, дерево чистое).
НЕ коммитить и НЕ пушить. make gate НЕ запускать (ядро не меняется).

## Контекст — точные формы из gitsignals (я их выписал)

  fetch:  git -C "$REPO" fetch --quiet --no-tags "$spec" '+<src>:<dst>' ...
          refspecs: '+refs/signals/node/todo__*:refs/signals-sync/node/todo__*',
          '+refs/signals/node/meta__*:refs/signals-sync/node/meta__*',
          '+refs/signals/node/todo_ids*:refs/signals-sync/node/todo_ids*',
          '+refs/signals/node/views*:refs/signals-sync/node/views*',
          '+refs/signals/dct/*:refs/signals-sync/dct/*', '+refs/signals/ver/*:refs/signals-sync/ver/*'
  push:   git -C "$REPO" push --quiet "$spec" '<ref>:<ref>' ...  (шесть тех же шаблонов,
          без +, без --no-tags)
  spec:   каталог репозитория (в т.ч. голый), bundle-файл (ТОЛЬКО для fetch), имя remote,
          либо URL. Сети (ssh/http/URL) — вне рамок: отказ 129 с причиной.

## Что снять пробами и сделать (только драйвер: minigit/*, build/)

1. `fetch [--quiet] [--no-tags] <spec> [<refspec>...]` для spec = КАТАЛОГ:
   - refspec: `<src>:<dst>` с `+` (force), шаблоны со `*`, точные имена; без dst — что
     пишет git (FETCH_HEAD?); несколько refspec'ов; `--no-tags` (теги не тянутся);
   - объекты источника копируются в приёмник (источник упакован — читать через слой паков;
     копировать можно свободными объектами — приёмник не обязан получить пак);
   - FETCH_HEAD: что пишет git (формат строк), и что при wildcard;
   - коды и тексты отказов: нет такого каталога, не репозиторий, нет совпавших ссылок
     («couldn't find remote ref»?), приёмник не репозиторий.
2. `push [--quiet] <spec> <refspec>...` для spec = КАТАЛОГ:
   - `<src>:<dst>` с шаблонами и точными именами; объекты копируются в приёмник; ссылки
     обновляются в приёмнике (через слой среза 30: лок-файлы, packed-refs);
   - НЕ-fast-forward по умолчанию ОТКЛОНЯЕТСЯ (gitsignals на это рассчитывает): сними код,
     текст и что при этом происходит с приёмником (ничего не меняется?); `+`/`--force` —
     пробой;
   - удаление `<src>:` (пустое dst) — если дёшево; иначе 129 с причиной;
   - отказы: приёмник не репозиторий, не голый с checkout? (что пишет git), нет такой ссылки.
3. `fetch` где spec — BUNDLE-ФАЙЛ (как в gitsignals: `git fetch <file> '<ref>:<ref>'`):
   - разобрать бандл (наша же запись среза 32: шапка + ПАК), распаковать пак (ядро: packread),
     уложить объекты в приёмник, обновить ссылки по refspec;
   - push в bundle — отказ 129 с причиной (в gitsignals явно запрещено).
4. Всё на обоих бэкендах приёмника (своё хранилище и .git), источник — .git (в т.ч. голый,
   упакованный) и наше хранилище. Сетевые URL — 129.

## Пробы git 2.53.0 (LC_ALL=C, логи build/minigit-22_probe_*.log)

Два репозитория (источник/приёмник): fetch шести форм gitsignals — что появилось в приёмнике
(refs/signals-sync/*), FETCH_HEAD (od -c), объекты (count-objects до/после), коды; повторный
fetch (идемпотентность); fetch без --quiet (что пишет stderr); push шести форм — что стало в
приёмнике, вывод без --quiet, non-ff отказ, --force; fetch из бандла; ошибки источников/
приёмников; голый и упакованный источник.

## Стенд (minigit/verify.sh)

Стенд 35: источник и приёмник (несколько раскладок: свободный, упакованный, голый,
смешанный). Пары команд git против мини-гита в ОДИНАКОВЫХ копиях приёмников: сравнение
КОДА, stdout/stderr и СОСТОЯНИЯ (for-each-ref, объекты count-objects, FETCH_HEAD); push —
включая non-ff отказ и --force; fetch из нашего бандла в git-репозиторий (приёмка настоящим
git: fsck --strict, for-each-ref); своё хранилище как приёмник и как источник. Прежние 4848
сверок сохраняются. Отрицательный контроль.

## Обязательные проверки (строки дословно)

- `make minigit` — 0 предупреждений; `make test` — 3224 точки, 0 F;
- `make check-c-call` — 0; `make verify-minigit` — PASS и число сверок;
- `make bench-minigit` — 27 сверок бюджета, 0 провалов;
- `tools/minigit_negctl.sh` — итог OK; `git status --short` — только minigit/*;
- `git fsck --strict` на приёмнике после нашего push/fetch — 0 ошибок (вывод приведи);
- замеры fetch/push против git (медиана 5).

## Прогресс и отчёт: build/minigit-22-progress.md; отчёт — пробы, что сделано, стенд 35 и
итог verify, fsck, замеры, что не поддержано, негативный контроль, git status --short.

## Границы: разрешено minigit/*, build/*; запрещено src/*, tests/*, tools/*, docs/*,
README.md, Makefile, дерево gitsignals, git commit/push, make gate.
