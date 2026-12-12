# Задача: мини-git, срез 35 — стать ДРОП-ИН `git` для gitsignals: глобальная опция -c и git-раскладка init

Дерево: ~/Projects/git-on-cloudflare-nasm (HEAD 2fe9541). НЕ коммитить, НЕ пушить. make gate не запускать.

## Что нашёл оркестратор (проверка вопроса владельца)

Ни add/commit/checkout/branch/status/diff/tag/clone/pull/reset/stash/worktree, ни log --oneline
gitsignals НЕ зовёт (проверено своим grep и build/scan_git_usage.py). Но настоящий прогон
gitsignals с мини-гитом упрётся в три других места:

1) строка 293: `git -C "$REPO" -c init.defaultBranch=main init -q` — мы отвечаем
   `unknown option: -c`, usage, 129. Глобальная опция -c не поддержана ВООБЩЕ;
2) `minigit init` создаёт СВОЁ хранилище прямо в каталоге (objects.idx/bin, refs.list),
   а git создаёт `<dir>/.git/`; gitsignals же проверяет `-d "$REPO/.git"`, берёт
   `$REPO/.git/signals-slot`, `$REPO/.git/signals-statcache` — с нашей раскладкой он
   будет инициализировать заново и писать мимо;
3) строка 4085 (gs_commit_tree): `git -C "$REPO" -c user.name=gitsignals -c user.email=gs@localhost
   commit-tree ...` — опять -c.

Наш измеритель (tools/gitsignals_usage.py, build/scan_git_usage.py) эти формы пропустил:
он считает подкомандой первое слово после `git`, а `-c`/`-C` перед ним отбрасывает.

## Что снять пробами (git 2.53.0, LC_ALL=C, build/minigit-24_probe_*)

1. `git init` (пусто/существующий каталог/с файлом), `-q`, `--bare`, `-b main`,
   `-c init.defaultBranch=main`, `-c core.bare=true`; ЧТО появляется: полный список
   файлов и каталогов .git, содержимое HEAD, config (байты), description, hooks,
   info/, refs/, objects/; сообщения (stdout/stderr) с -q и без; повторный init
   (Reinitialized); код выхода; `git -C dir -c init.defaultBranch=main init -q`
   в каталоге без .git и в каталоге, где уже есть .git;
2. HEAD по умолчанию: без настройки git 2.53.0 — master или main (снять точно, с
   предупреждением или без); `-b`/init.defaultBranch меняют HEAD;
3. глобальные опции: `-c name=value` повторяемый (последний побеждает), порядок с -C,
   `-c` без `=`, неизвестный ключ (git принимает молча), `-c` у commit-tree
   (user.name/user.email против GIT_AUTHOR_*/*GIT_COMMITTER_*; что побеждает),
   `-c user.name` без email; что git пишет в коммит (author/committer байты);
4. что значит для наших читателей: `git -C dir rev-parse --git-dir` на нашей git-раскладке;
   `git fsck --strict` на пустом репо; `git status` на пустом (нужен worktree).

## Что сделать

A. Глобальные опции в драйвере: `minigit [-C <path>] [-c name=value]... <command> ...` —
   повторяемо, в любом порядке с -C (как git: порядок применения к репозиторию — после -C),
   без `=` → 129 с текстом git («fatal: -c expects a configuration string»? снять пробой).
   Хранить как карту подмен; использовать там, где нужны: init (init.defaultBranch),
   commit-tree (user.name/user.email — фолбэк после GIT_AUTHOR_*/GIT_COMMITTER_*, как у git).
   Прочие ключи принимать и игнорировать (git так и делает для неизвестных).
B. `init` в GIT-РАСКЛАДКЕ по умолчанию: `<dir>/.git/{HEAD,config,objects/{info,pack},
   refs/{heads,tags},description,...}` — ровно то, что создаёт git (байты config и HEAD
   сверять с пробой); `--bare` — раскладка голого репозитория; `-q` — тишина; HEAD по
   умолчанию — как git 2.53.0, `-b` и `-c init.defaultBranch=…` меняют; `-b` добавить.
   Своё хранилище (objects.idx/bin + refs.list) остаётся, но по ЯВНОМУ флагу `--server`
   (или сохранять старое поведение для каталога, где уже лежит своё хранилище — решить,
   но `git init`-семантика важнее).
C. Стенды: все места, где verify.sh/инструменты создают своё хранилище через `init`,
   перевести на `--server`; стенд для init — сверка ВСЕГО дерева файлов с git init на
   одинаковых каталогах (список путей, HEAD, config байт в байт), для -b/-c/--bare.
D. Измеритель: tools/gitsignals_usage.py и build/scan_git_usage.py должны понимать
   глобальные опции (-C, -c, --git-dir, --work-tree, --no-pager, --exec-path, -p, -P)
   и считать подкомандой первое НЕопционное слово; пересчитать инвентарь; если число
   форм вырастет — обновить и сообщение о неподдержанных формах в minigit.c (оно
   перечисляет, что зовёт gitsignals).
E. Приёмка «как настоящий пользователь»: шим `git` → minigit в PATH и реальный прогон
   gitsignals на нём (запись, чтение, snap/undo, sync между двумя каталогами по
   локальному пути, bundle-архив, gc/fsck), затем НАСТОЯЩИЙ git на результате:
   for-each-ref, git log, git fsck --strict 0. То же с настоящим git для сравнения.

## Обязательные проверки (строки дословно)

- `make minigit` — 0 предупреждений; `make test` — 3224 точки, 0 F;
- `make check-c-call` — 0; `make verify-minigit` — PASS и число сверок;
- `make bench-minigit` — 27 сверок бюджета, 0 провалов;
- `tools/minigit_negctl.sh` — итог OK; `git status --short` — только minigit/*, tools/*;
- прогон gitsignals через шим: код 0, реальный git читает результат (fsck --strict 0).

## Прогресс и отчёт: build/minigit-24-progress.md; отчёт — пробы, что сделано (A–E), стенд,
итог verify, прогон gitsignals с шимом и сверка с настоящим git, что не поддержано,
негативный контроль, git status --short.

## Границы: разрешено minigit/*, build/*; tools/gitsignals_usage.py — МОЖНО (измеритель);
запрещено src/*, tests/*, docs/*, README.md, Makefile, дерево gitsignals, git commit/push,
make gate. Запускать git только с -C во временных каталогах.
