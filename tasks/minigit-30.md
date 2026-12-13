# Задача: срез 30 — init: шаблоны git, merge config, filemode, usage (долг C-6)

Дерево: ~/Projects/git-on-cloudflare-nasm. НЕ коммитить, не пушить. make gate не запускать (драйвер).

## Зачем

docs/DEBTS.md C-6: наши расхождения init против git: содержимое hooks/*.sample — заглушки;
существующий .git/config при повторном init не дописывается (что делает git — снять пробой);
повторный init --bare не переписывает core.bare; core.filemode=true пишется всегда (без пробы ФС);
usage-текст короче; путь в сообщении нормализуется лексически, а не через реальные симлинки.

## Пробы git 2.53.0 (LC_ALL=C, HOME пустой)

1. Точное содержимое шаблонов: /usr/share/git-core/templates (hooks/*.sample 14 файлов, description,
   info/exclude) — байты, права; init копирует их как есть; что при GIT_TEMPLATE_DIR и --template;
2. Повторный init: снимается ли в config недостающие ключи (например, удалён core.repositoryformatversion),
   что при --bare на неголом и наоборот, что с core.filemode при повторном init;
3. core.filemode: как git определяет (пробой ФС: создать исполняемый файл), что пишет на ФС без exec;
4. usage-текст `git init -h`/неизвестный флаг — полный список опций;
5. Путь в сообщении при симлинкованном каталоге (создать симлинк на каталог, init через него) —
   печатает ли git реальный путь или как передано; проверить, что реально делает git (и не выдумывать,
   что realpath недоступен — в glibc он есть).

## Что сделать (только драйвер minigit/minigit.c + build-генерация)

A. Шаблоны hooks: сгенерировать minigit/templates.h из настоящих шаблонов git (tools/gen_templates.py,
   Makefile-правило, зависимость $(MINIGIT)); init пишет их байт в байт; если шаблонов на машине нет —
   прежние заглушки + предупреждение в отчёте. description/info/exclude — те же байты.
B. Повторный init: как у git по пробе (merge недостающих ключей / core.bare);
C. core.filemode: проба ФС (создать временный исполняемый файл и проверить) — значение как у git;
D. usage текст init — как у git (полный список опций, включая --separate-git-dir? только то, что
   принимаем; остальное — «не поддержано 129» с причиной);
E. Путь в сообщении — как git по пробе (симлинки).
F. Стенд 41: одинаковые каталоги/симлинки, init (в т.ч. повторный), полная сверка дерева и байтов
   файлов, config; usage; отказы.

## Приёмка (строки дословно)

- make minigit — 0 предупреждений при -O2; make test — 3224/0 F; make check-c-call — 0;
- make verify-minigit — PASS, сверок больше 6641; make bench-minigit — 27/0;
- tools/minigit_negctl.sh — OK; git status --short — только minigit/*, tools/*, docs/*, build/ (ignore);
- документация: PROTOCOL (новый раздел), MINIGIT, DEBTS (C-6 закрыть/уточнить).

ОТЧЁТ: build/minigit-30-progress.md и текстом. Без schemaJson.