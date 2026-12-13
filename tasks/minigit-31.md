# Задача: срез 31 — приём флагов git, которые git поддерживает (долг C-7)

Дерево: ~/Projects/git-on-cloudflare-nasm. НЕ коммитить, не пушить. make gate не запускать.

## Зачем

docs/DEBTS.md C-7: часть форм git у нас 129/128, хотя git их поддерживает. Нужно реализовать то, что
реализуемо разумной ценой, и оставить честный 129 с причиной там, где нет (с записью в стенде).

## Пробы git 2.53.0 (герметично) — что именно означают и что печатают

1. hash-object: --stdin-paths (список путей из stdin, по строке; с -w, -t, --no-filters?);
   --literally; --path; -t <битое> -w — пишет ли git объект (сверка с нашей прошлой находкой);
2. mktree: --batch (несколько деревьев подряд из stdin; пустые строки?), -z, --missing (что с
   отсутствующими объектами);
3. commit-tree: -Q (что подавляет), -S/--gpg-sign (отказ), -F <файл>;
4. update-ref: -z (нуль-терминированный --stdin), --create-reflog (создать журнал без записи?),
   --no-deref;
5. bundle: list-heads (печать ссылок бандла: формат строк), unbundle (что делает; можно ли 129);
6. gc: --detach/--auto/--force (поведение), --max-cruft-size (смысл, что печатает), --expire-to;
   --prune=<абсолютная дата> (2020-01-01, RFC-строка) — какие форматы git принимает;
7. init: сокращения длинных опций (единственный префикс, неоднозначный префикс — тексты);
8. fetch/push: --tags, --follow-tags (уже push.followTags), --force-with-lease (129?), --atomic;
9. rev-parse/for-each-ref/cat-file: нет ли ещё флагов, которые gitsignals мог бы звать, но мы 129?
   (спека — приоритет тому, что перечислено в C-7; остальное — только если дёшево).

## Что сделать

A. Реализовать: hash-object --stdin-paths, mktree --batch (+-z, --missing), commit-tree -F/-Q, 
   update-ref -z и --create-reflog, bundle list-heads, gc --prune с абсолютными датами (форматы из пробы),
   init: сокращения длинных опций. Каждое — байт в байт по коду/stdout/stderr с git.
B. Остальное — 129/128 с причиной по стилю git; в стенде записать, что не поддержано и почему.
C. Стенд 42: пары «git против мини-гита» на реализованных формах (включая отказы) — код, stdout,
   stderr, состояние; плюс прежние стенды остаются.

## Приёмка (строки дословно)

- make minigit — 0 предупреждений при -O2; make test — 3224/0 F; make check-c-call — 0;
- make verify-minigit — PASS, сверок больше 6915; make bench-minigit — 27/0;
- tools/minigit_negctl.sh — OK; git status --short — только minigit/*, docs/*, tasks/*;
- документация: PROTOCOL (новый раздел), MINIGIT, DEBTS (C-7 закрыть частично — с перечнем).

ОТЧЁТ: build/minigit-31-progress.md и текстом: что реализовано, что нет и почему, сверки, git status.