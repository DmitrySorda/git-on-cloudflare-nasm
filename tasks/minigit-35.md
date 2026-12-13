# Задача: срез 35 — слой ОС в драйвере (подготовка к iOS/macOS и Windows)

Дерево: основной проект (minigit/minigit.c). НЕ коммитить, не пушить. Ядро src/* не трогать.

## Зачем

ОС-цели (iOS/macOS, Windows/ARM64) упираются в то, что драйвер зовёт POSIX-вызовы напрямую
(pread/pwrite/mmap/munmap/rename/unlink/mkdir/rmdir/opendir/readdir/stat/lstat/readlink/getcwd/realpath).
Windows-порт требует отдельного слоя; Apple — тот же POSIX, но важно, чтобы слой был явным и
не тащил Linux-специфику (например, /proc, inotify, tm_gmtoff — проверить).

## Что сделать

1. Ввести внутренний слой ОС: функции os_* (открытие/чтение/запись по смещению, размер файла,
   mmap/munmap, rename, unlink, mkdir, rmdir, обход каталога, stat (size/mode/mtime), readlink,
   getcwd, realpath/нормализация, доступность THP/madvise). Заменить прямые вызовы в драйвере.
   Поведение Linux/Android/Apple — байт в байт прежнее (стенд 7829 без изменений).
2. docs/OS-PORT.md — таблица отображения POSIX → Win32 (CreateFileW/ReadFile+overlapped или
   SetFilePointerEx, CreateFileMapping, MoveFileEx с MOVEFILE_REPLACE_EXISTING,
   FindFirstFileW/FindNextFileW, GetFileAttributesExW, CreateSymbolicLinkW/DeviceIoControl для
   репарс-поинтов, _wgetcwd, GetFullPathNameW), список мест, где нужен ручной код (атомарная
   замена файла, симлинки в .git, права 0444, umask), и явный список «что проверить на Windows».
3. Проверить, что в драйвере нет Linux-специфики, не покрытой слоем (поиск /proc, sys/,
   epoll/inotify/tm_gmtoff/statx, prctl). Найденное — исправить или назвать.
4. Сборка: драйвер должен собираться с -DMINIGIT_OS_POSIX (по умолчанию) без предупреждений;
   Apple-заголовки не тянуть. Win32-реализацию в этом срезе НЕ писать (нет тулчейна) — только
   интерфейс и документирование; в коде — явная точка расширения (os_win32.c заготовка с
   #error "Win32 backend not implemented" не нужна; достаточно docs/OS-PORT.md).

## Приёмка (строки дословно, полные логи в build/)

- make minigit — 0 предупреждений; make test — 3224/0 F; make check-c-call — 0;
- make verify-minigit — PASS, сверок не меньше 7829; make bench-minigit — 27/0;
- tools/minigit_negctl.sh — OK; git fsck --strict — 0; git status --short — только minigit/*, docs/*;
- grep по драйверу: прямых pread/pwrite/mmap/rename/... не осталось (кроме слоя);
- документация: PROTOCOL (новый раздел, с 90), MINIGIT, docs/OS-PORT.md.

ОТЧЁТ: build/minigit-35-progress.md и текстом. Без schemaJson.
