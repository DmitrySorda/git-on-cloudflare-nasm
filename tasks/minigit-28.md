# Задача: срез 28 — reflog: запись журналов ссылок и expire в gc (долг C-2)

Дерево: ~/Projects/git-on-cloudflare-nasm. НЕ коммитить, не пушить. make gate не запускать (ядро не меняется).

## Зачем

docs/DEBTS.md C-2: мини-гит не пишет reflog при изменении ссылок, а gc не делает reflog expire.
gitsignals журналы не читает, но для «того же поведения, что у git» это нужно, и от этого зависит,
какие объекты переживают gc (сейчас в корни идут ВСЕ записи журналов — объекты живут дольше, чем у git).

## Что снять пробами git 2.53.0 (LC_ALL=C, даты задавать через GIT_COMMITTER_DATE/GIT_AUTHOR_DATE)

1. Формат строки журнала: «<old> <new> <ident> <ts> <tz>\t<msg>\n» — точные байты; ident = 
   «Имя <email>», при пустом имени/email что пишет git; как экранируются переводы строк в msg;
   пустой old = 40 нулей; символическая ссылка (HEAD) — формат записи при symbolic-ref.
2. Когда пишется: update-ref <ref> <new> (с -m и без), update-ref -d, update-ref --stdin (update/create/delete),
   ref: symbolic ref обновление (HEAD), fetch (обновление локальных ссылок и FETCH_HEAD — пишет ли reflog
   только для локальных refs), push (запись в приёмнике: core.logAllRefUpdates — умолчание для
   bare/non-bare, ключ в config), unpack/pack-refs (не пишет), gc (expire);
3. core.logAllRefUpdates: значения true/false/always/always-logReachables? (снять точно, что есть в git 2.53);
   влияние на head refs, refs/heads, refs/remotes, tags; кто создаёт файл logs/HEAD и logs/refs/...;
4. reflog expire (gc) — точные правила: порог для достижимых от ref и недостижимых (gc.reflogExpire,
   gc.reflogExpireUnreachable; умолчания 90/30 дней?), какие записи удаляются (старые? только недостижимые?),
   переписываются ли файлы (пустой файл / удаление), что печатает gc при этом; повторная проверка
   матрицы возрастов (5/20/40/60/100/200 суток) — какое правило на самом деле действует;
5. Как это меняет корни gc: что переживает gc, если объект живёт только в (а) свежем журнале,
   (б) старом журнале, (в) после явного `git reflog expire --expire=now --all`.

## Что сделать

A. Запись журналов: update_ref в .git (срез 30) и в своём хранилище — по тем же правилам, что git,
   включая core.logAllRefUpdates и -m. То же для приёмника push (если его config велит) и для
   локальных ссылок fetch. Байт в байт как git на одинаковых последовательностях (даты фиксированы).
B. gc: reflog expire — по правилам пробы, с переписыванием файлов; затем корни gc — только
   оставшиеся записи. Ключи gc.reflogExpire/gc.reflogExpireUnreachable уже есть в конфигурации
   (срез 71 читает файлы).
C. (если дёшево) команда `reflog expire [--expire=...] [--all]` — по контракту git; иначе 129 с причиной
   и запись в «не поддержано».
D. Стенд 39: одинаковые репозитории, одинаковые последовательности update-ref/fetch/push; сверка
   кодов/stdout/stderr и содержимого .git/logs (байт в байт); матрица expire; влияние на gc (что живёт,
   git fsck --strict 0).

## Приёмка

- make minigit — 0 предупреждений при -O2; make test — 3224/0 F; make check-c-call — 0;
- make verify-minigit — PASS, сверок больше 5810; make bench-minigit — 27/0;
- tools/minigit_negctl.sh — OK; git status --short — только minigit/*, docs/*;
- документация: PROTOCOL (новый раздел), MINIGIT (состояние), DEBTS (C-2 закрыть/уточнить).