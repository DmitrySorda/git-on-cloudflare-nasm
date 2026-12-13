# Перенос драйвера мини-гита на Apple и Windows: слой ОС (срез 35)

Документ отвечает на три вопроса: что уже сделано, чтобы драйвер можно было собрать не
только под Linux/Android; как каждая функция слоя отображается на Win32; и что придётся
написать руками и что проверить на целевой ОС. Реализации Win32 в этом срезе НЕТ (нет
тулчейна) — есть интерфейс, отображение и чек-листы.

## 1. Что внутри

Срез 35 ввёл в `minigit/minigit.c` внутренний слой ОС: любая работа с файловой системой,
каталогом, отображением в память и служебными сведениями ОС идёт через функции `os_*`, и
только внутри слоя разрешён POSIX. Заголовки `dirent.h`, `fcntl.h`, `pwd.h`, `sys/mman.h`,
`sys/stat.h`, `sys/types.h`, `sys/uio.h`, `unistd.h` подключаются тоже только там.

Границы слоя в файле: от комментария «Заголовки POSIX — только здесь» до
`#endif /* MINIGIT_OS_POSIX */`. Проверка отсутствия POSIX вне слоя — `build/s35_grep_outside.py`
(в отчёте среза: находок 0).

Выбор бэкенда — макрос сборки:

| Макрос | Что означает | Состояние |
| --- | --- | --- |
| `-DMINIGIT_OS_POSIX=1` (умолчание, если ничего не задано) | Linux, Android, Apple (iOS/macOS) — тонкие обёртки над POSIX | реализовано, поведение байт в байт прежнее |
| `-DMINIGIT_OS_WIN32` | Win32-бэкенд | НЕ реализован: `#error "…docs/OS-PORT.md"` — явная точка расширения |

Задавать `-DMINIGIT_OS_POSIX=0` (ни одного бэкенда) не нужно и нельзя: драйвер останется
без `os_*` и не соберётся (проверено: 238 ошибок «неявное объявление»). Выбор — «POSIX
(по умолчанию)» либо «WIN32» (сейчас `#error`).

Правила слоя (обязательные и для будущего бэкенда):

1. ошибка — `-1` (или `NULL`) и `errno`, как у POSIX: драйвер читает `errno`
   (`EEXIST`, `ENOENT`, `EINTR`, `EIO`) и печатает `strerror(errno)`;
2. смещения и размеры — `uint64_t` (никаких `off_t`), длины — `long`;
3. `struct os_stat` — СВОЙ тип (`size`, `blocks`, `mode`, `mtime`, `atime`,
   `mtime_nsec`, `atime_nsec`), не `struct stat`; в `mode` — POSIX-биты прав, их
   подставляет бэкенд;
4. `struct os_dir`/`struct os_dirent` — свой обход каталога, `d_name` живёт до следующего
   `os_readdir`, «.» и «..» отдаются (отбор делает драйвер);
5. тип файла — `os_is_reg`/`os_is_dir`/`os_is_link` по `const struct os_stat *`,
   а не `S_ISREG(st.st_mode)`: на Win32 битов `S_IFMT` нет;
6. флаги открытия — `OS_OPEN_*` (`READ`/`WRITE`/`RDWR` + `CREATE`/`EXCL`/`TRUNC`/`APPEND`);
7. номера стандартных потоков — `OS_STDIN_FD`/`OS_STDOUT_FD`, длина пути — `OS_PATH_MAX`.

## 2. Функции слоя и что они делают сейчас

| Функция слоя | Смысл | Прежний прямой вызов |
| --- | --- | --- |
| `os_open(path, flags, mode)` | открыть/создать файл | `open(2)` |
| `os_close(fd)` | закрыть | `close(2)` |
| `os_pread` / `os_pwrite` | чтение/запись по смещению | `pread`/`pwrite` |
| `os_read` / `os_write` | чтение/запись подряд | `read`/`write` |
| `os_writev` | одна запись из ≤ 8 кусков | `writev` |
| `os_getline` | строка потока целиком | `getline` |
| `os_map_read` / `os_map_anon` | отображение файла / анонимная область | `mmap` + `MAP_PRIVATE`/`MAP_ANONYMOUS` |
| `os_unmap` | снять отображение | `munmap` |
| `os_huge_advise` | подсказка THP (ошибку глотает) | `madvise(MADV_HUGEPAGE)` |
| `os_opendir`/`os_readdir`/`os_closedir` | обход каталога | `opendir`/`readdir`/`closedir` |
| `os_stat` / `os_lstat` / `os_fstat` | сведения о файле (размер, права, время) | `stat`/`lstat`/`fstat` |
| `os_is_reg`/`os_is_dir`/`os_is_link` | тип файла | `S_ISREG`/`S_ISDIR`/`S_ISLNK` |
| `os_mkdir` / `os_rmdir` | создать/снять каталог | `mkdir`/`rmdir` |
| `os_rename` | атомарная подмена файла | `rename` |
| `os_unlink` | удалить файл | `unlink` |
| `os_symlink` / `os_readlink` | символическая ссылка | `symlink`/`readlink` |
| `os_getcwd` / `os_chdir` | текущий каталог | `getcwd`/`chdir` |
| `os_realpath` | абсолютный путь с развёрнутыми симлинками (память — malloc) | `realpath(path, NULL)` |
| `os_set_times` | atime+mtime с наносекундами | `utimensat`, `utimes` |
| `os_page_size` | размер страницы | `sysconf(_SC_PAGESIZE)` |
| `os_pid` | номер процесса (имена временных файлов) | `getpid` |
| `os_user_login` / `os_user_gecos` | имя входа / поле gecos | `getpwuid(getuid())` |
| `os_hostname` | имя машины (адрес <user>@<host>.(none)) | `gethostname` |
| `os_localtime` / `os_gmtime` | местное/UTC время момента | `localtime_r`/`gmtime_r` |

## 3. Таблица POSIX → Win32

Столбец «Отличия» — то, что бэкенд обязан учесть; именно эти строки порождают ручной код
из §4.

| Слой (`os_*`) | POSIX сейчас | Win32-аналог | Отличия, которые надо закрыть в бэкенде |
| --- | --- | --- | --- |
| `os_open` | `open` | `CreateFileW` (`GENERIC_READ`/`GENERIC_WRITE`, `OPEN_EXISTING`/`CREATE_NEW`/`CREATE_ALWAYS`) | `O_EXCL` → `CREATE_NEW`; разделяемый доступ обязателен: `FILE_SHARE_READ\|FILE_SHARE_WRITE\|FILE_SHARE_DELETE`, иначе «файл занят» ломает `unlink`/`rename` рядом |
| `os_close` | `close` | `CloseHandle` | дескриптор слоя — не `HANDLE`, а номер в таблице слоя (или CRT `_open`): драйвер всюду держит `int fd` и сравнивает с `-1` |
| `os_pread` | `pread` | `ReadFile` с `OVERLAPPED.Offset`/`OffsetHigh` | `off_t` → два `DWORD`; 64-битное смещение только так (`SetFilePointerEx` + `ReadFile` не атомарно при общем дескрипторе) |
| `os_pwrite` | `pwrite` | `WriteFile` с `OVERLAPPED` | запись за конец файла удлиняет его (дыра читается нулями — как на ext4); `FlushFileBuffers` вместо `fsync` (сейчас не зовём вовсе) |
| `os_read`/`os_write` | `read`/`write` | `ReadFile`/`WriteFile` | у консоли и каналов другие правила: бинарный режим `_setmode(_fileno(stdin), _O_BINARY)`, иначе `\r\n` → `\n` и `0x1A` = EOF |
| `os_writev` | `writev` | нет аналога для файлов (`WSASend` — только сокеты) | цикл `WriteFile` по кускам; склейка в буфер для stdio запрещена: `cat-file --batch` держит порядок с `fflush` |
| `os_getline` | `getline` | нет | свой цикл: буфер + `fgets`/`ReadFile`, перевод строки оставить в строке |
| `os_map_read` | `mmap(PROT_READ)` | `CreateFileMappingW(PAGE_READONLY)` + `MapViewOfFile(FILE_MAP_READ)` | нужны ДВА ресурса (mapping и view): `os_unmap` обязан закрыть оба; снять один view мало |
| `os_map_anon` | `mmap(MAP_ANONYMOUS)` | `CreateFileMappingW(INVALID_HANDLE_VALUE, PAGE_READWRITE)` | размер арены кратен `BODY_CHUNK`, выравнивание view — `dwAllocationGranularity` (64 КиБ), а не 4 КиБ |
| `os_unmap` | `munmap` | `UnmapViewOfFile` + `CloseHandle(mapping)` | пока view открыт, файл нельзя удалить и переименовать — `gc` и запись объектов обязаны снимать отображения ДО `unlink` |
| `os_huge_advise` | `madvise(MADV_HUGEPAGE)` | нет | большие страницы (`MEM_LARGE_PAGES`) требуют привилегии `SeLockMemoryPrivilege`; в слое — пустая функция, арена живёт страницами 4 КиБ |
| `os_opendir`/`os_readdir`/`os_closedir` | `opendir`/`readdir`/`closedir` | `FindFirstFileW`/`FindNextFileW`/`FindClose` | имена приходят в UTF-16 (`WIN32_FIND_DATAW.cFileName`) — конвертировать в UTF-8 внутри слоя; «.» и «..» `FindFirstFileW` отдаёт так же; `d_name` живёт в слое |
| `os_stat`/`os_lstat`/`os_fstat` | `stat`/`lstat`/`fstat` | `GetFileAttributesExW` (`WIN32_FILE_ATTRIBUTE_DATA`) и открытие по дескриптору | `stat` = открыть по цели (без `FILE_FLAG_OPEN_REPARSE_POINT`), `lstat` = с этим флагом (`FILE_ATTRIBUTE_REPARSE_POINT`); `mode` синтезировать: каталог `0040755`, файл `0100644`, исполняемый `0100755`; время — `FILETIME` (100 нс от 1601) → секунды/наносекунды от эпохи |
| `os_is_reg`/`os_is_dir`/`os_is_link` | `S_ISREG`/… | `dwFileAttributes` | проверять `FILE_ATTRIBUTE_DIRECTORY` и `FILE_ATTRIBUTE_REPARSE_POINT`; `S_IFMT`-битов нет |
| `os_mkdir` | `mkdir` | `CreateDirectoryW` | рекурсию `mkdir -p` делает драйвер (`mkdir_p`), у Win32 её тоже нет — менять не надо |
| `os_rmdir` | `rmdir` | `RemoveDirectoryW` | отказ, если каталог не пуст или открыт как текущий |
| `os_rename` | `rename` | `MoveFileExW(MOVEFILE_REPLACE_EXISTING)` | атомарна в пределах тома (NTFS), на FAT/SMB — нет; поверх ОТКРЫТОГО файла нельзя: `CloseHandle`/`UnmapViewOfFile` раньше; при отказе — вернуть `errno` |
| `os_unlink` | `unlink` | `DeleteFileW` | удаление требует `FILE_SHARE_DELETE` у всех открывших; при атрибуте `FILE_ATTRIBUTE_READONLY` — сначала `SetFileAttributesW(NORMAL)` |
| `os_symlink` | `symlink` | `CreateSymbolicLinkW` или `DeviceIoControl(FSCTL_SET_REPARSE_POINT)` | нужна привилегия `SeCreateSymbolicLinkPrivilege` (или Developer Mode) — поведение при отказе см. §4.2 |
| `os_readlink` | `readlink` | `DeviceIoControl(FSCTL_GET_REPARSE_POINT)` | разбирать `IO_REPARSE_TAG_SYMLINK` (смещение относительно точки) и `IO_REPARSE_TAG_MOUNT_POINT`; UTF-16 → UTF-8 |
| `os_getcwd` | `getcwd` | `GetCurrentDirectoryW` или `_wgetcwd` | UTF-16 → UTF-8; буфер `OS_PATH_MAX` |
| `os_chdir` | `chdir` | `SetCurrentDirectoryW` | текущий каталог — свойство ПРОЦЕССА: `-C` в прогонах один |
| `os_realpath` | `realpath(path, NULL)` | `GetFinalPathNameByHandleW` (`VOLUME_NAME_DOS`) | даёт канонический путь с префиксом `\\?\` — его надо снять; `GetFullPathNameW` сам симлинки НЕ разворачивает (пробы P7 требуют развёртывания) |
| `os_set_times` | `utimensat`/`utimes` | `SetFileTime` (`FILE_WRITE_ATTRIBUTES`) | точность 100 нс; `tv_nsec` округлять до 100 нс; нужен открытый handle, а не путь |
| `os_page_size` | `sysconf(_SC_PAGESIZE)` | `GetSystemInfo().dwPageSize` | 4096 на x86-64 и ARM64 Win |
| `os_pid` | `getpid` | `GetCurrentProcessId` | — |
| `os_user_login` | `getpwuid(getuid())->pw_name` | `GetUserNameW` (или `USERNAME`) | понятия uid нет; домен и имя — DOMAIN\user |
| `os_user_gecos` | `pw_gecos` | нет аналога | git for Windows имя не угадывает — берёт `user.name`/`EMAIL`; наш `ident_auto_name` на Win32 вернёт `NULL` — ручное место §4.5 |
| `os_hostname` | `gethostname` | `GetComputerNameExW(ComputerNameDnsHostname)` | UTF-16 → UTF-8 |
| `os_localtime`/`os_gmtime` | `localtime_r`/`gmtime_r` | `localtime_s`/`gmtime_s` | у CRT порядок аргументов обратный; `time_t` 64-битный (не включать `_USE_32BIT_TIME_T`) |

## 4. Где нужен ручной код (сверх механического отображения)

### 4.1. Атомарная подмена файла (`rename` поверх существующего)

Сейчас запись ссылки — временный `<ref>.lock`, затем `rename` поверх `<ref>`
(`ref_lock_commit`, `packed-refs.lock`, `objects/<xx>/tmp_obj_*`). На Win32
`MoveFileExW` с `MOVEFILE_REPLACE_EXISTING` делает то же, НО:

- отказ, если целевой файл кем-то открыт без `FILE_SHARE_DELETE` — нужен повтор с
  ожиданием (у git for Windows — до 100 попыток с паузой 1–10 мс);
- `MOVEFILE_WRITE_THROUGH` у git не ставится; на NTFS метаданные и так журналируются;
- на FAT32 и сетевых шарах атомарность не гарантируется — `.lock` остаётся, отказ идёт
  текстом git («Unable to create … .lock»). Наш драйвер так и поступает, но проверка
  `EEXIST` на Windows может прийти как `ERROR_ACCESS_DENIED` → маппинг кодов (§4.9).

### 4.2. Симлинки в `.git` (шаблоны init, `HEAD`, `hooks/`)

POSIX-ветка копирует симлинки шаблона ссылкой (`init_tpl_copy_file`, `os_readlink` +
`os_symlink`). На Windows:

- ссылку можно создать только с привилегией; по умолчанию `CreateSymbolicLinkW` откажет;
- поведение git при этом — `core.symlinks=false`: вместо ссылки пишется обычный файл, в
  котором лежит цель; `readlink` эмулируется чтением файла;
- значит `os_symlink`/`os_readlink` Win32-бэкенда — не тонкие обёртки, а пара «ссылка
  или файл-указатель», и выбор режима должен быть виден драйверу. Сейчас драйвер считает
  `EEXIST` единственным «уже есть» — этого достаточно.

### 4.3. Права 0444 у свободных объектов и 0777 у каталогов

Запись объекта в `.git` пишет временный файл с правами `0444` и подменяет им
`objects/<xx>/<38hex>`; `init` создаёт каталоги `0777` (их урезает umask).

- на NTFS прав POSIX нет: эквивалент «только чтение» — `FILE_ATTRIBUTE_READONLY`
  (`SetFileAttributesW`); git for Windows именно так и делает и снимает атрибут перед
  перезаписью объекта;
- umask на Windows нет (права наследуются по ACL от родителя) — `os_mkdir` игнорирует `mode`;
- значит в бэкенде нужны: установка атрибута «только чтение», снятие его перед `MoveFileEx`,
  и документированное «поведение как у git for Windows».

### 4.4. Бит исполнения и проба `core.filemode` (`init`)

`init_filemode_probe` создаёт файл `0777` и смотрит `OS_MODE_IXUSR`
(`st.mode & OS_MODE_IXUSR`). На NTFS бита нет: проба обязана вернуть `false` (у git
for Windows `core.filemode=false` по умолчанию). Значит в Win32-бэкенде `mode` для
обычного файла — `0100644`, для каталога — `0040755`, и `OS_MODE_IXUSR` не
выставляется НИКОГДА. Шаблоны `hooks/*.sample` копируются с битом исполнения
(`(mode & 0111) != 0`) — на Windows он теряется, и это ожидаемо (PROTOCOL, срез 30 про
шаблоны).

### 4.5. Имя и адрес автора

`ident_auto_name` берёт поле gecos (`os_user_gecos`), `ident_fatal` и автодетект
адреса — имя входа и имя машины (`os_user_login`, `os_hostname`). На Windows gecos нет:
`os_user_gecos` возвращает `NULL`, имя не угадывается, и `commit-tree` без
`GIT_AUTHOR_NAME`/`user.name` должен отказать так же, как git for Windows. Решение — в
бэкенде: `os_user_login` из `GetUserNameW`, `os_user_gecos` — `NULL` (осознанно).

### 4.6. `blocks` и `count-objects --disk-usage`

`count_objects_git` считает `size-garbage` по `st.blocks * 512` (диск), `size` —
по размеру файла. На Windows `blocks` нет; git for Windows отдаёт 0. Значит бэкенд ставит
`blocks = 0`, и наш вывод совпадёт с git for Windows (на Linux — по-прежнему блоки).

### 4.7. Кодировка путей и имён

Драйвер всюду держит пути в `char *` (байты). На Linux/Android/Apple это UTF-8, и так и
остаётся. На Windows «родной» путь — UTF-16: конвертация живёт ВНУТРИ слоя
(`WideCharToMultiByte(CP_UTF8)` для вызовов и `MultiByteToWideChar` на входе), драйвер
не меняется. Ограничение: 32 767 символов в `\\?\`-форме и 260 — без префикса; `OS_PATH_MAX`
в слое равен `PATH_MAX` (4096 у Linux, 1024 у Apple) — на Win32 ставить 32 768.

### 4.8. `\\?\`-пути и разделители

`join_path` склеивает через `/` и проверяет `dir[len-1] != '/'`. Win32 API принимает
`/`, но `\\?\`-пути — НЕТ (только `\`) и не понимает «.» и «..». Значит бэкенд
приводит `/` → `\` перед вызовом и добавляет `\\?\` только для длинных путей; правки
в драйвере не нужны — он продолжает склеивать через `/`.

### 4.9. `errno` и коды ошибок

Драйвер различает только `EEXIST`, `ENOENT`, `EINTR`, `EIO`. Бэкенд обязан
отобразить `GetLastError()` в эти коды сам (`ERROR_FILE_EXISTS`/`ERROR_ALREADY_EXISTS`
→ `EEXIST`, `ERROR_FILE_NOT_FOUND`/`ERROR_PATH_NOT_FOUND` → `ENOENT`,
`ERROR_ACCESS_DENIED` → `EACCES`, прочее → `EIO`). Тексты `strerror` у CRT
отличаются от glibc — сообщения наших отказов на Windows будут иными, их придётся сверять с
git for Windows отдельно.

### 4.10. Удаление паков при открытых отображениях (`gc`)

Паки и `.idx` живут в отображении весь запуск (`map_path`), `gc` их удаляет. На POSIX
`unlink` отображённого файла работает; на Windows `DeleteFileW` откажет, пока view
открыт. Значит Win32-бэкенд `os_unmap` обязан закрывать и view, и mapping, а `gc` перед
удалением пака — снимать отображение (в драйвере снятие уже есть перед чисткой; на Windows
проверить порядок).

### 4.11. Что НЕ понадобится

`fork`/`exec`/`popen`/`system` в драйвере не зовутся (записано в шапке файла);
`/proc`, `inotify`, `epoll`, `statx`, `prctl`, `tm_gmtoff`, `renameat2`,
`linkat`, `openat`, `fallocate`, `sendfile`, `O_TMPFILE` не используются —
проверено поиском (§7). Блокировки (`flock`/`fcntl`) не используются, `/dev/*` не
открывается, сокетов нет.

## 5. Что проверить на Windows (когда бэкенд появится)

1. Сборка MSVC и mingw-w64 с `-DMINIGIT_OS_WIN32`: 0 предупреждений `/W4` (эквивалент
   наших `-Wall -Wextra`); ядро (`src/*.asm`) — NASM `win64`, ABI вызывающего кода
   другой.
2. Стенд `make verify-minigit` под git for Windows: 7829 сверок, тексты и коды совпадают —
   это главный критерий «дроп-ин».
3. `init`: раскладка `.git`, повторный `init` (слепок путей, размеров и mtime ДО и
   ПОСЛЕ), симлинки шаблонов при отсутствии привилегии (§4.2).
4. `hash-object -w`: временный файл + `MoveFileEx`, атрибут «только чтение» (§4.3),
   идемпотентность повторной записи того же объекта.
5. Ссылки: `<ref>.lock` + `MoveFileEx` поверх существующего, `packed-refs` при
   открытом файле (§4.1), журналы ссылок (`reflog`) и `reflog expire`.
6. `gc`: удаление паков и свободных объектов при снятых отображениях (§4.10), `.mtimes`
   cruft-пака.
7. `cat-file --batch` через пайп и консоль: бинарный режим потоков, `os_writev` циклом (§3).
8. Юникод: имена веток и файлов в UTF-8 (кириллица, эмодзи), пути длиннее 260 (§4.7, §4.8).
9. `core.filemode=false` и проба прав (§4.4); `count-objects --disk-usage` при
   `blocks = 0` (§4.6).
10. Время: пояса и переход на летнее время (`localtime_s`), даты до 1970 и после 2038,
    `FILETIME` → секунды без потери (сейчас сверяется до секунды).
11. Отказы: коды `errno` по таблице §4.9 и тексты сообщений против git for Windows.
12. Регистронезависимость ФС: `HEAD` и `head`, конфликт ссылок `refs/heads/Foo` и
    `refs/heads/foo` (у git for Windows — отказ при создании).

## 6. Что проверить на Apple (iOS/macOS)

POSIX-бэкенд там работает как есть, но отличия проверить обязательно:

1. `MAP_ANONYMOUS` у Apple зовётся `MAP_ANON` — слой берёт его, если макроса нет
   (`#ifdef MAP_ANON`), иначе значение Linux. THP (`MADV_HUGEPAGE`) у Apple нет:
   `madvise` вернёт `EINVAL`, результат слой игнорирует — арена живёт страницами
   (проверить, что `MINIGIT_THP=1` не ломает вывод).
2. `PATH_MAX` у macOS 1024 (у нас `OS_PATH_MAX = PATH_MAX`) — длинные пути в пробах
   стенда урезать, `realpath` на них вернёт `ENAMETOOLONG`.
3. `realpath`/`utimensat`/`readlink`/`symlink` есть; в старых SDK
   `utimensat` нет — тогда `utimes` с микросекундами и наносекунды теряются (слепок
   стенда сверяет mtime до секунды, так что пройдёт).
4. `getpwuid(getuid())` в песочнице iOS возвращает `NULL`: имя не угадывается (как на
   Windows, §4.5), адрес `user@host.(none)` берёт `unknown` — проверить текст отказа.
   `gethostname` в песочнице iOS отдаёт имя устройства — на адрес это влияет, но адрес
   виден только в отказе.
5. ФС по умолчанию РЕГИСТРОНЕЗАВИСИМА (APFS case-insensitive): сверки имён ссылок должны
   вести себя как на Windows (§5.12).
6. `blocks` у Apple есть — `count-objects --disk-usage` считается как на Linux.
7. `chmod 0444` и umask есть; симлинки в песочнице разрешены.
8. `stdin`/`stdout` в iOS-приложении — не терминал: `cat-file --batch` читает пайп,
   ядро всё равно работает.
9. Сборка: ядро `src/*` — NASM под `macho64`/`aarch64` (это отдельная работа:
   AArch64 уже портирован для Android, объектники под Apple — нет).

## 7. Доказательства «поведение прежнее» на Linux/Android

- `make verify-minigit` — PASS, сверок 7829, провалов 0 (до и после среза: полные логи в
  `build/s35_verify.log`);
- `make test` — векторы ядра, вывод тот же, что в срезе 34;
- `make bench-minigit` — 27/0 (снимок в `build/s35_bench_minigit.log`);
- `build/s35_grep_outside.py` — прямых POSIX-вызовов и POSIX-типов вне слоя 0: 275
  вызовов и 213 упоминаний POSIX-типов (`struct stat`, `DIR *`, `S_IS*`, `ssize_t`,
  `off_t`, `PATH_MAX`, `STD*_FILENO`, флаги `open(2)`) переписаны на `os_*`; внутри
  слоя остались 38 прямых POSIX-вызовов — это и есть реализация;
- поиск Linux-специфики (`/proc`, `sys/`, `epoll`, `inotify`, `statx`,
  `prctl`, `tm_gmtoff`, `renameat2`, `linkat`, `openat`, `faccessat`,
  `sendfile`, `mremap`, `syscall`, `io_uring`) — одно совпадение, и то слово
  `popen` в шапке файла («ни exec*, ни system, ни popen здесь нет»);
- `nm -u build/minigit` — набор внешних символов тот же, что до среза: POSIX-вызовы ушли
  внутрь файла (слой в том же объекте), линковка не изменилась.
