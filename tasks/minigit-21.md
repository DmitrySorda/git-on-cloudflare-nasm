# Задача: мини-git, срез 32 — транспорт (1): remote (get-url/add/-v) и bundle (create/verify)

Дерево: ~/Projects/git-on-cloudflare-nasm (HEAD 480d393, дерево чистое).
НЕ коммитить и НЕ пушить. make gate НЕ запускать (ядро не меняется).

## Контекст

Чтение, запись объектов, ссылок, fast-import, count-objects и fsck закрыты (срезы 15–31).
Из замера остался ТРАНСПОРТ (10 вызовов): remote (5: get-url, add, -v), bundle (3: create,
verify, --glob), fetch (1), push (1). Этот срез — remote и bundle; fetch/push по локальному
пути — следующий. Сетевые протоколы (ssh/http) мини-гит НЕ реализует: отказ 129 с причиной.

## Что снять пробами и сделать (только драйвер: minigit/*, build/)

1. `remote -v`, `remote get-url <имя>`, `remote add <имя> <url>`:
   - формат .git/config (INI, секция [remote "имя"], ключ url) — как git его пишет
     (пробелы, кавычки, порядок ключей, наличие fetch = +refs/heads/*:refs/remotes/…);
   - `remote -v` печатает «<имя>\t<url> (fetch)» и «(push)» (снять дословно, табы/пробелы);
   - `get-url` без такого remote — код и текст git; `add` существующего — код и текст;
   - чтение ЧУЖОГО config (созданного git) и правка существующего без потери прочих секций;
   - URL с пробелами/кавычками — как git цитирует в config и печатает в -v.
2. `bundle create <файл> <ref>...` и `bundle create <файл> --glob='<шаблон>'`:
   - формат бандла (v2/v3): шапка «# v2 git bundle», строки «<sha> <имя>» для включённых
     ссылок, строки «-<sha> <комментарий>» для предпосылок (нужны, если не все объекты
     включены), пустая строка, затем ПАК-файл;
   - снять, что именно включает git (какие объекты: все достижимые от ссылок? дедупликация?),
     как печатает «Enumerating…/Counting…» в stderr без --quiet и что с --quiet (флаг у
     gitsignals нет — но поведение вывода снять);
   - ПАК писать ЯДРОМ: pack_header + pack_obj_header/pack_entry (объекты можно БЕЗ дельт —
     git такой пак принимает) + pack_trailer; zlib-поток — deflate_dyn; SHA пака — object_sha/
     sha1 из ядра; проверь, что git такого пака не отвергает (см. приёмку);
   - `--glob` — включить все ссылки по шаблону; что при пустом наборе (код/текст).
3. `bundle verify <файл>`: что проверяет git (шапка, предпосылки в текущем репозитории,
   целостность пака?), что печатает при успехе (ничего? «The bundle records a complete
   history»?), коды и тексты при битом файле/отсутствующих предпосылках/несуществующем пути.
4. Всё на обоих бэкендах (своё хранилище и .git), в рабочем дереве и голом репозитории.
   Сетевые URL (ssh/http) в create/verify — вне среза; fetch/push — следующий срез (пока 129).

## Пробы git 2.53.0 (LC_ALL=C, логи build/minigit-21_probe_*.log)

remote: -v/get-url/add на чистом репозитории, повторный add, get-url к несуществующему,
URL с пробелами; config после add — od -c. bundle: create с одним ref, с --glob, с двумя
refs, пустой набор, в голом репозитории; verify нашего и испорченного бандла; шапка бандла
од -c; затем — ключевое — `git bundle verify` и `git clone` ИЗ БАНДЛА, собранного нами.

## Стенд (minigit/verify.sh)

Стенд 34: наш bundle create сравнивается с git bundle create (тот же набор ссылок) по ШАПКЕ
(v2, строки ссылок, предпосылки) и по ПРИЁМКЕ: `git bundle verify` нашего файла — код 0 и
пустой вывод, `git clone` из нашего бандла даёт те же коммиты, что из бандла git; remote —
config и -v дословно как у git. Прежние 4588 сверок сохраняются. Отрицательный контроль.

## Обязательные проверки (строки дословно)

- `make minigit` — 0 предупреждений; `make test` — 3224 точки, 0 F;
- `make check-c-call` — 0; `make verify-minigit` — PASS и число сверок;
- `make bench-minigit` — 27 сверок бюджета, 0 провалов;
- `tools/minigit_negctl.sh` — итог OK; `git status --short` — только minigit/*;
- `git bundle verify` нашего бандла — код 0 (вывод приведи);
- замеры remote/bundle против git (медиана 5).

## Прогресс и отчёт: build/minigit-21-progress.md; отчёт — пробы, что сделано, стенд 34 и
итог verify, приёмка `git bundle verify`/`git clone`, замеры, что не поддержано, негативный
контроль, git status --short.

## Границы: разрешено minigit/*, build/*; запрещено src/*, tests/*, tools/*, docs/*,
README.md, Makefile, дерево gitsignals, git commit/push, make gate.
