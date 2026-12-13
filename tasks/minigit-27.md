# Задача: срез 27 — чтение конфигурации git (закрыть долг C-1)

Дерево: ~/Projects/git-on-cloudflare-nasm. НЕ коммитить, не пушить. make gate не запускать.

## Зачем

docs/DEBTS.md C-1: драйвер не читает файлы конфигурации, единственный источник — -c.
Для «того же поведения, что у git» нужно: system (/etc/gitconfig), global (~/.gitconfig и
$XDG_CONFIG_HOME/git/config), local (.git/config), worktree-конфиг; приоритеты как у git
(system < global < local < worktree < -c), include.path и includeIf.gitdir (минимально).

## Что нужно

1. Пробы git 2.53.0 (LC_ALL=C, HOME/GIT_CONFIG_NOSYSTEM под контролем): формат config
   (секции/подсекции, кавычки, экранирование, комментарии, true/false/числа/пути с ~),
   порядок приоритетов, include и цикл include (что делает git), битый файл (код и текст),
   какие ключи влияют на наш набор команд: init.defaultBranch, user.name/email, author.*,
   committer.*, core.bare, core.worktree, receive.denyCurrentBranch, gc.pruneExpire,
   gc.cruftPacks, gc.reflogExpire/reflogExpireUnreachable, core.filemode; определить, что
   драйвер обязан уважать, что осознанно игнорирует.
2. Реализация в minigit/minigit.c: слоистая карта конфигурации (файлы → -c), интеграция:
   init (init.defaultBranch), commit-tree/mktree/fast-import (идентичность), приёмник
   (receive.denyCurrentBranch), gc (pruneExpire?), core.bare/core.worktree определение.
   include.path с ограничением глубины и обнаружением цикла.
3. Стенд (minigit/verify.sh): новый раздел — одинаковые репозитории с одинаковыми файлами
   конфигурации, разные -c; сверка кода/stdout/stderr/состояния; битый config; цикл include;
   приоритеты; ~ и XDG; отсутствие файлов; поведение с GIT_CONFIG_NOSYSTEM/GIT_CONFIG_GLOBAL.
4. Документация: PROTOCOL (новый раздел), MINIGIT (состояние), DEBTS (C-1 закрыть).

## Приёмка

- make minigit — 0 предупреждений при -O2; make test — 3224/0 F; make check-c-call — 0;
- make verify-minigit — PASS, сверок больше 5527; make bench-minigit — 27/0;
- tools/minigit_negctl.sh — OK; git status --short — только разрешённые файлы;
- ядро (src/*) не трогать.