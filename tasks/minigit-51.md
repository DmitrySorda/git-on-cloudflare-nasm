# Задача: срез 51 — настоящий git 2.53.0 на Android (NDK) как реальный стенд на устройстве

Репозиторий: `aarch64-kernel/` (отдельный git, вложен в рабочий каталог). НЕ коммитить, не пушить, не `git add`.
Основной проект (`minigit/*`, `docs/*`, `tools/*`, `tasks/*`) только читать — в нём работают другие срезы;
исключение: дописать раздел 107 в `docs/PROTOCOL.md` основного проекта (в КОНЕЦ файла, скриптом с проверкой
якоря — файл 7000+ строк, целиком не читать).

## Зачем (решение владельца 2026-12-15)

Телефон нужен как РЕАЛЬНЫЙ СТЕНД (корректность). Замеры производительности — только на этой машине (x86-64) против
настоящего git; qemu — только сборка/функциональные прогоны, не замеры. Сейчас на телефоне настоящего git нет,
поэтому `scripts/android-build.sh --device` сравнивает наш вывод с выводом git, посчитанным НА ХОСТЕ. Нужно
поставить настоящий git 2.53.0 на Android и сравнивать на самом устройстве.

## Что сделать

1. **Сборка git 2.53.0 под Android через NDK** (путь без root и без установки приложений, бинарь в
   `/data/local/tmp`): NDK 27.3 (`/home/sorda/Android/Sdk/ndk/27.3.13750724/toolchains/llvm/prebuilt/linux-x86_64/bin/`,
   `aarch64-linux-android21-clang`, `llvm-ar`, `llvm-ranlib`). Исходники (сеть есть, проверено):
   `https://www.kernel.org/pub/software/scm/git/git-2.53.0.tar.gz` (11,9 МБ) и zlib 1.3.1
   (`https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz`).
   * zlib: статическая `libz.a` под NDK (`CC=… clang`, `-fPIC`).
   * git: минимальная конфигурация без сети/шифрования/переводов: `NO_OPENSSL`, `NO_CURL`, `NO_EXPAT`,
     `NO_GETTEXT`, `NO_TCLTK`, `NO_PERL`, `NO_PYTHON`, `NO_ICONV`, `NO_LIBPCRE1/2`, `NO_INSTALL_HARDLINKS`,
     `NO_STRLCPY`, `NO_STRCASESTR` (bionic не даёт — проверить по факту), PIE обязателен (targetSdk 21 не исполняет
     не-PIE). Всё, что упирается в bionic, — решать по факту и записывать; при необходимости — минимальный патч
     исходников, описанный в отчёте.
   * итог: один (или с нужными ей библиотеками) бинарь, который запускается на телефоне из `/data/local/tmp`
     и отвечает `git --version` → `git version 2.53.0`.
   * **скрипт сборки** — воспроизводимый: `aarch64-kernel/scripts/build-git-android.sh` (скачивает, если нет,
     собирает, пишет `aarch64-kernel/build/git-android/git` и лог), запуск — через `../tools/memguard.sh run`.
2. **Проверить, что на телефоне git работает по-настоящему** (не только --version): init, hash-object -w, mktree,
   commit-tree, update-ref, pack-refs, log, rev-list, cat-file -t/-s/-p/--batch-check, for-each-ref, merge-base,
   fsck, gc/repack, pack-objects, index-pack, verify-pack, bundle create/verify, fetch/push по ЛОКАЛЬНОМУ пути
   (сеть не нужна). Окружение: HOME/GIT_CONFIG_GLOBAL/GIT_TEMPLATE_DIR/TMPDIR — в подкаталоге на устройстве,
   `GIT_CONFIG_NOSYSTEM=1`; шаблоны init — из файлов (можно положить свои — у нас они в драйвере/на хосте).
   Шебанг-скрипты (perl/ш) не требуются, но если какая-то команда без них не идёт — назвать честно.
3. **Реальный стенд на устройстве**: новый скрипт `aarch64-kernel/scripts/git-device-stand.sh` (или расширение
   `android-build.sh` с новым ключом — решить, как чище): строит фикстуры (в т.ч. упакованные — pack-objects/gc),
   на САМОМ телефоне прогоняет НАШ `minigit_android` и НАСТОЯЩИЙ `git` 2.53.0, сравнивает код выхода, stdout и
   stderr байт в байт (нормализуя пути), состояние репозитория (`for-each-ref`, `fsck --strict`, файлы).
   Не менее 20 сверок; прогон — PASS. Дополнительно: наш `minigit_android` читает репозиторий, созданный настоящим
   git на телефоне, и наоборот (git читает созданное нами).
4. **Документы**: `aarch64-kernel/docs/PORTING.md` — раздел «настоящий git на Android: сборка и стенд» (что
   собрано, какая конфигурация, что не работает и почему, как запустить); `docs/PROTOCOL.md` основного проекта —
   раздел 107 (в конец). `docs/DEBTS.md` — строку E-4 (стенды только на x86-64) дополнить: на Android теперь есть
   настоящий git и сверки на самом устройстве.

## Обязательные правила

* **Память.** Тяжёлое (сборка git, прогоны на устройстве) — ТОЛЬКО по одной команде через
  `../tools/memguard.sh run <метка> <сек> -- команда`; параллельная сборка — не больше `-j2`. `shellcheck` по
  `minigit/verify.sh` не запускать (падает по памяти). Вывод — в файлы (`aarch64-kernel/build/minigit-51-*.log`),
  на экран только `wc -l` и хвост.
* Ядро `src/*.asm` не трогать, `make gate` не запускать (ядро не меняется).
* Проверки устройства — через `ADB=/home/sorda/Android/Sdk/platform-tools/adb`, `HOME=/home/sorda/Projects/git-on-cloudflare-nasm/build/adbhome`,
  серийный `H8HNW19C10001421`.
* Никаких замеров производительности на телефоне и под qemu (решение владельца).
* Базовый уровень `tools/analyzer-baseline.txt` — только вниз; новые находки анализаторов исправлять;
  `make analyze` в `aarch64-kernel` — PASS (цель есть, `scripts/*.sh` проверяются shellcheck/checkbashisms).

## Приёмка (строки дословно, логи в `aarch64-kernel/build/minigit-51-*.log`)

- `scripts/build-git-android.sh` — PASS, `build/git-android/git` существует;
- на устройстве: `git --version` → `git version 2.53.0`;
- `scripts/git-device-stand.sh` (или новый ключ `android-build.sh`) — PASS, не менее 20 сверок, включая
  «наш читает git-ово, git читает наше»;
- `scripts/device-test.sh` — PASS (18 харнессов); `scripts/android-build.sh --device` — PASS (17 сверок) —
  прежнее не сломано; `make analyze` в `aarch64-kernel` — PASS;
- `git status --short` в `aarch64-kernel` — только scripts/*, docs/*, Makefile (если нужен), build не в git.

ОТЧЁТ: `aarch64-kernel/build/minigit-51-progress.md` и текстом. Без schemaJson.