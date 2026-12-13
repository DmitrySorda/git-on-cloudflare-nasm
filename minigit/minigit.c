/* minigit — мини-git на C поверх ассемблерного ядра git-on-cloudflare-nasm.
 *
 * Девять команд над хранилищем формата сервера (objects.idx + objects.bin,
 * а не .git):
 *   minigit init [-q|--quiet] [--bare] [-b <ветка>] [--server] [<каталог>]
 *            — НАСТОЯЩАЯ раскладка git в <каталог>/.git (HEAD, config,
 *            description, hooks/<имя>.sample, info/exclude,
 *            objects/{info,pack}, refs/{heads,tags}), --bare — та же
 *            раскладка прямо в <каталоге>, -b/--initial-branch и
 *            -c init.defaultBranch меняют имя начальной ветки, повторный
 *            init — «Reinitialized existing …» (срез 35); --server —
 *            прежнее СВОЁ хранилище (objects.idx + objects.bin + refs.list);
 *   minigit hash-object [-t <тип>] [-w] <файл>...     — SHA-1 объекта git;
 *   minigit cat-file (-t|-s|-p|-e) <объект>...        — чтение объекта;
 *   minigit cat-file (--batch | --batch-check)        — потоковый опрос;
 *   minigit cat-file <тип> <объект>                   — тело в сыром виде;
 *   minigit cat-file … «<rev>:<path>» / «<rev>^{commit}» — путь по дереву
 *            ревизии и разыменование по типу (срез 17);
 *   minigit check-ref-format <имя>                    — проверка имени ссылки;
 *   minigit rev-parse [--verify] [-q] <ревизия>...    — разрешение в 40 hex;
 *   minigit for-each-ref [--format/--count/--points-at/--sort] — перечисление
 *            (поля %(refname), %(objectname)[:short], %(objecttype),
 *             %(*objectname), %(*objecttype), %(contents), %(contents:body),
 *             %(contents:subject),
 *             даты creatordate/committerdate/taggerdate);
 *   minigit rev-list [--count] [--parents] [--no-merges] [-n] <коммит>...
 *                                                     — обход истории;
 *   minigit log [-N|-n <n>|--max-count=<n>] [--no-merges] [--merges]
 *            [--max-parents=<n>] [--min-parents=<n>] [--reverse]
 *            [--date-order] --format=<формат> [<ревизия>...]
 *            — история коммитов: тема, родители, время и автор; поля %H %h
 *            %T %t %P %p %s %b %B %an %ae %cn %ce %at %ct %n %% %xNN (срез 27);
 *   minigit merge-base --is-ancestor <a> <b>
 *            — предок ли a для b: код 0/1, тишина в stdout и stderr (срез 27);
 *   minigit mktree [-z] [--missing]                 — дерево из строк stdin
 *            «<режим> <тип> <sha>\t<имя>»: записи сортируются, объект
 *            пишется в хранилище, печатается SHA (срез 29);
 *   minigit commit-tree [-p <родитель>]... [-m <текст>]... [-F <файл>]... <дерево>
 *            — объект коммита: автор и коммитер из GIT_AUTHOR_… и GIT_COMMITTER_…,
 *            даты из GIT_*_DATE, сообщение из -m/-F или stdin; если
 *            переменных нет — из -c user.name/user.email (и <роль>.name/.email),
 *            как у git (срезы 29 и 35);
 *   minigit update-ref <ref> <new> [<old>] | -d <ref> [<old>] | --stdin
 *            — запись ссылок: свободный файл, refs.list, packed-refs; --stdin
 *            со строками update/create/delete — одна транзакция (срез 18).
 *   minigit pack-refs [--all] [--prune|--no-prune]
 *            — упаковка ссылок: свободные файлы refs/… уезжают в packed-refs
 *            (байт в байт как у git) и сносятся; HEAD и символические
 *            ссылки остаются (срез 19).
 *   minigit -C <путь> <команда>                      — как у git: команда
 *            выполняется в другом каталоге (chdir, несколько -C подряд);
 *   minigit -c <имя>=<значение> <команда>            — подмена конфигурации
 *            на один вызов: повторяема, побеждает последнее значение,
 *            читают её init (init.defaultBranch) и commit-tree
 *            (user.*, author.*, committer.*), прочие ключи принимаются и
 *            игнорируются — как у git (срез 35).
 *   minigit -C <путь> <любая команда чтения> на НАСТОЯЩЕМ .git
 *            — чтение ссылок из git-каталога: .git каталогом или файлом
 *            «gitdir: …», голый репозиторий, сам .git, связанный worktree
 *            (HEAD из своего каталога метаданных, refs/ и packed-refs — из
 *            commondir), чтение СВОБОДНЫХ объектов objects/<xx>/<38 hex>
 *            (zlib через inflate_lim_s, заголовок через obj_parse_header_s,
 *            SHA-1 сверяется с именем файла) и УПАКОВАННЫХ объектов
 *            (файлы .idx и .pack из objects/pack, цепочки дельт OFS/REF,
 *            LRU-кэш):
 *            cat-file во всех формах, rev-list, rev-parse с «^{…}»,
 *            «<rev>:<path>», сокращённым SHA и навигацией к родителям
 *            («<rev>~N», «<rev>^N»), поля объектов в for-each-ref (включая
 *            %(objectname:short) при паках), hash-object без -w.
 *            Срез 29 снял запрет на ЗАПИСЬ ОБЪЕКТОВ: hash-object -w,
 *            mktree и commit-tree пишут свободные объекты objects/<xx>/…
 *            (zlib ядром, SHA-1 через object_sha, временный файл + rename).
 *            Ссылки и index по-прежнему не трогаются: update-ref на .git —
 *            отказ 129.
 *
 * Ссылки читаются из раскладки сервера: свободные файлы refs/…, сводный
 * refs.list и packed-refs (приоритет источников — в этом же порядке:
 * refs.list — индекс сервера, packed-refs — кэш упакованного),
 * HEAD — символическая ссылка. Обход истории идёт
 * очередью ядра (hist_pq_push/hist_pq_pop) — своего порядка в C нет.
 *
 * Ядро вызывается только через свои функции (minigit/kernel.h): SHA-1 и
 * заголовок объекта считает object_sha, тело читает odb_get_hashed, пишет
 * odb_put, индекс разбирает odb_open, строку индекса ищет odb_idx_hash_find_s
 * по хеш-таблице, дерево перечисляет tree_next_entry_s, hex печатает
 * sha_bin_to_hex. Своих SHA-1, разбора объектов и строк индекса здесь нет,
 * ассемблерных мостов тоже нет: обёртки со структурным выходом живут в ядре
 * (src/capi.asm), поэтому обвязка переносима на aarch64.
 *
 * Драйвер ввода-вывода — на C: чтение идёт pread по objects.bin, запись —
 * pwrite в конец bin и дописывание строки в idx (odb_put сам пишет тело
 * раньше строки). Индекс читается в память один раз; хеш-таблица строк
 * (2^n гнёзд по 8 байт) строится при открытии хранилища один раз, а после
 * записи объекта индекс перечитывается и таблица перестраивается целиком:
 * запись — редкая операция, зато поиск каждого объекта в cat-file идёт по
 * таблице, а не линейным проходом по строкам.
 *
 * Функции ядра, у которых часть результата приходит в регистрах, не видных
 * из C (ref_parse_loose, refs_next_packed, commit_next_parent, tag_field,
 * ref_short_name), вызываются так, что из результата берётся только RAX и
 * буферы, а остальное выводится из входных данных (minigit/kernel.h, отчёт
 * среза 10: обёртки со структурным выходом для них — отдельная задача ядра).
 *
 * Программа не вызывает системный git ни при каких обстоятельствах:
 * ни exec*, ни system, ни popen здесь нет.
 */
#define _POSIX_C_SOURCE 200809L
/* Срез 36: madvise (MADV_HUGEPAGE) и MAP_ANONYMOUS glibc объявляет только
 * при _DEFAULT_SOURCE; он — надмножество POSIX-набора выше и ничего не
 * отнимает (проверено сборкой: 0 предупреждений -Wall -Wextra). */
#define _DEFAULT_SOURCE 1
#define _FILE_OFFSET_BITS 64

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <pwd.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>

/* Срез 36: арена тел объектов — анонимное отображение и большие страницы.
 * При _POSIX_C_SOURCE 200809L glibc не объявляет ни MAP_ANONYMOUS, ни
 * MADV_HUGEPAGE (оба под _DEFAULT_SOURCE). Значения — те же, что в Linux;
 * на другой системе madvise просто вернёт ошибку и арена будет работать
 * страницами по 4 КиБ, а если и mmap не выйдет — тела возьмёт malloc. */
#ifndef MAP_ANONYMOUS
#define MAP_ANONYMOUS 0x20
#endif
#ifndef MADV_HUGEPAGE
#define MADV_HUGEPAGE 14
#endif

#include "kernel.h"
/* Срез 30 (долг C-6): шаблоны init — из шаблонов настоящего git, вшиты
 * на сборке (tools/gen_templates.py). Без шаблонов на машине там прежние
 * заглушки, отметка — MINIGIT_TPL_ORIGIN/MINIGIT_TPL_BUILTIN_STUBS. */
#include "templates.h"

#define PROGRAM "minigit"
#define LINE_BUF 128            /* строка objects.idx: 45 + цифры(смещение) + цифры(размер) */

#if defined(__GNUC__)
#define MG_NORETURN __attribute__((noreturn))
#else
#define MG_NORETURN
#endif

/* Хранилище: два файла, индекс в памяти и хеш-таблица его строк. */
struct store {
    char *idx_path;
    char *bin_path;
    int idx_fd;
    int bin_fd;
    unsigned char *idx;     /* содержимое objects.idx целиком */
    uint64_t idx_len;
    uint64_t idx_file_len;  /* длина файла индекса: сюда дописывается строка */
    uint64_t bin_len;       /* длина objects.bin: сюда пишется тело */
    uint64_t *table;        /* 2^table_bits гнёзд по 8 байт (смещение строки/-1) */
    unsigned int table_bits;/* число бит n таблицы */
    long idx_lines;         /* корректных строк индекса (odb_open) */
    unsigned char *sorted_keys; /* срез 14: SHA объектов по 20 байт, по возрастанию */
    size_t sorted_count;    /* число ключей представления */
};

static void store_sorted_keys(struct store *store);

/* --------------------------------------------------- .git (срез 20) ----
 *
 * Два бэкенда хранилища: своё (objects.idx + objects.bin) и настоящий
 * git-каталог — .git каталогом, .git файлом «gitdir: <путь>», голый
 * репозиторий или сам .git. На git-бэкенде срез 20 читает ссылки, а срез 22
 * читает и ОБЪЕКТЫ (свободные objects/<xx>/<38 hex> через zlib, срез 22, и
 * упакованные через .idx + .pack с цепочками дельт, срез 23b): cat-file во
 * всех формах, rev-list, rev-parse с ^{…}, <rev>:<path>, сокращённым SHA и
 * ~N/^N (срез 24b), поля объектов в for-each-ref (включая
 * %(objectname:short) при паках), hash-object без -w. Срез 29 добавил запись
 * ОБЪЕКТОВ (hash-object -w, mktree, commit-tree) — свободные объекты в
 * objects/ общего каталога; ссылки и index не трогаются.
 *
 * Каталог ссылок и каталог HEAD разведены: у связанного worktree HEAD лежит
 * в своём каталоге метаданных (.git/worktrees/<имя>), а refs/ и packed-refs —
 * в общем каталоге репозитория, названном в файле «commondir» (пробы
 * build/minigit8_probe_c.log, C9).
 */
enum backend_kind { BACKEND_STORE = 0, BACKEND_GIT = 1 };

static int backend = BACKEND_STORE;
static int option_dir_given;    /* был -C: он отменяет MINIGIT_DIR */
static char *git_dir;           /* каталог метаданных: HEAD, objects/, refs/ */
static char *git_common;        /* общий каталог ссылок (commondir или git_dir) */
/* Срез 33: каталог «чужого» хранилища при обмене (fetch/push); пока он
 * задан, store_dir() отдаёт его — клиент работает в cwd, пир лежит рядом. */
static char *repo_override_dir;

/* ------------------------------------- глобальная опция -c (срез 35) ----
 *
 * У git перед командой можно повторить «-c <имя>=<значение>»: это подмена
 * конфигурации на время одного вызова. Формы сняты пробами
 * build/minigit-24_probe_c.log (K1-K9, P19-P22, Z1-Z2):
 *   * повторы допустимы, побеждает ПОСЛЕДНЕЕ значение (P19, K8);
 *   * «-c <имя>» без «=» — то же, что «-c <имя>=true» (P20);
 *   * пустое имя — «error: empty config key» и 128 (P22, K3);
 *   * имя без точки — «error: key does not contain a section: <имя>» и 128
 *     (K1, K2), с пробелами — «error: invalid key: <имя>» и 128 (K6);
 *   * «-c» в конце строки — «-c expects a configuration string» и 129 (Z2);
 *   * слипшаяся форма «-cимя=значение» у git НЕ работает: «unknown option:
 *     -cимя=значение», 129 (Z1) — у нас так же;
 *   * ключи сравниваются без учёта регистра (Z11: init.defaultbranch=low
 *     меняет HEAD), неизвестные ключи принимаются молча (P21);
 *   * порядок с -C не важен: подмены применяются к тому каталогу, в котором
 *     команда оказалась после всех -C (Z9).
 * Срез 71 добавил ЧТЕНИЕ ФАЙЛОВ конфигурации (system → global → local →
 * config.worktree → «-c», с include/includeIf): теперь это НИЖНИЕ слои, а
 * карта подмен «-c» — верхний, см. «файлы конфигурации git (срез 71)» ниже. */
struct cfg_override {
    char *name;
    char *value;
};

static struct cfg_override *cfg_overrides;
static size_t cfg_override_count;
static size_t cfg_override_cap;

/* Разбор «-c <строка>»; отказ печатает текст git и выходит с кодом 128. */
static void cfg_override_add(const char *arg);
/* Последнее значение ключа (регистр не важен) или NULL. */
static const char *cfg_get(const char *name);
/* Срез 34: разбор целого с суффиксами k/m/g, как у git (config.c). 1 —
 * разобрано, 0 — отказ; *range = 1, если отказ по переполнению. */
static int cfg_parse_size(const char *value, uint64_t *out, int *range);

static void repo_detect(const char *base);
static char *git_dir_at(const char *level);
static const char *refs_root(void);
static const char *head_root(const char *dir);

/* Формы cat-file, которые открывают ссылки (объявлены до своего описания:
 * cmd_cat_file разбирает аргументы раньше, чем описаны resolve_rev и ленивое
 * чтение ссылок). Набор ссылок каждая из них открывает сама. */
static int cat_exists(struct store *store, const char *dir, const char *name);
static void cat_typed(struct store *store, const char *dir, int want,
                      const char *name, unsigned char **buf, size_t *cap);
static void cat_batch_check(struct store *store, const char *dir);

static void cat_batch(struct store *store, const char *dir,
                      unsigned char **buf, size_t *cap);
static void cat_bad_name(struct store *store, const char *name) MG_NORETURN;

/* Срез 29: запись объекта в хранилище (свободный файл .git или строка
 * objects.idx) — описана ниже, рядом с mktree и commit-tree; hash-object -w
 * зовёт её раньше по файлу. */
static void object_write(struct store *store, int type,
                         const unsigned char *body, uint64_t len,
                         const char *hex);
static void git_object_cache_reset(void);
static void store_open_writable(struct store *store, const char *dir);
static void store_close(struct store *store);

/* Срез 17: имя вида «<rev>:<path>» или «<rev>^{…}» в 40 hex. Объявлено
 * здесь, а описано рядом с object_hex: cat-file -t/-s/-p разбирает
 * аргументы раньше, чем в файле появляются ссылки и resolve_rev. */
static int cat_name_hex(struct store *store, const char *dir, const char *name,
                        char out[41]);

static void fatal(const char *fmt, ...) MG_NORETURN;

static void fatal(const char *fmt, ...)
{
    va_list ap;

    fputs("fatal: ", stderr);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(128);
}

static void *xmalloc(size_t size)
{
    void *p = malloc(size ? size : 1);

    if (p == NULL)
        fatal("out of memory");
    return p;
}

static void *xrealloc(void *ptr, size_t size)
{
    void *p = realloc(ptr, size ? size : 1);

    if (p == NULL)
        fatal("out of memory");
    return p;
}

static char *xstrdup(const char *s)
{
    size_t len = strlen(s);
    char *p = xmalloc(len + 1);

    memcpy(p, s, len + 1);
    return p;
}

static void usage_hash_object(void)
{
    fputs("usage: " PROGRAM " hash-object [-t <type>] [-w] [--stdin]"
          " [--] <file>...\n", stderr);
}

/* Полный текст git 2.53.0 (проба build/s31probe_s.log: `git hash-object -h`
 * печатает 690 байт в STDOUT и код 129). Отступ продолжения у git — 23
 * пробела (по длине «usage: git hash-object »); у нас он на четыре больше,
 * потому что имя программы длиннее, — так же выровнены прочие формы usage
 * мини-гита (срез 30). Печатается в двух случаях несовместимости флагов,
 * где git вслед за строкой `error:` показывает ровно этот блок. */
static void usage_hash_object_full(FILE *out)
{
    fputs("usage: " PROGRAM " hash-object [-t <type>] [-w]"
          " [--path=<file> | --no-filters]\n"
          "                           [--stdin [--literally]]"
          " [--] <file>...\n"
          "   or: " PROGRAM " hash-object [-t <type>] [-w] --stdin-paths"
          " [--no-filters]\n"
          "\n"
          "    -t <type>             object type\n"
          "    -w                    write the object into the object"
          " database\n"
          "    --[no-]stdin          read the object from stdin\n"
          "    --[no-]stdin-paths    read file names from stdin\n"
          "    --no-filters          store file as is without filters\n"
          "    --filters             opposite of --no-filters\n"
          "    --[no-]literally      just hash any random garbage to"
          " create corrupt objects for debugging Git\n"
          "    --[no-]path <file>    process file as it were from this"
          " path\n"
          "\n", out);
}

static void usage_cat_file(void)
{
    fputs("usage: " PROGRAM " cat-file (-t | -s | -p | -e) <object>\n"
          "   or: " PROGRAM " cat-file (--batch | --batch-check)\n"
          "   or: " PROGRAM " cat-file <type> <object>\n", stderr);
}

/* usage init — ДВЕ формы, как у git 2.53.0 (пробы P4a, P4b, P13, P14):
 *   * полная (21 строка: шапка и блок описаний опций) — у «-h» в STDOUT и у
 *     незнакомого флага в stderr после строки ошибки; отступ продолжения
 *     шапки — 16 пробелов, ровно как печатает git (в исходнике git там
 *     девять, парсер git их выравнивает по «usage: git init »);
 *   * короткая (пять строк, отступ продолжения 9) — у лишнего аргумента:
 *     у git это отдельная строка usage без блока опций и без строки ошибки.
 * Текст отличается от git только именем программы. */
static void usage_init_short(void)
{
    fputs("usage: " PROGRAM " init [-q | --quiet] [--bare]"
          " [--template=<template-directory>]\n"
          "         [--separate-git-dir <git-dir>] [--object-format=<format>]\n"
          "         [--ref-format=<format>]\n"
          "         [-b <branch-name> | --initial-branch=<branch-name>]\n"
          "         [--shared[=<permissions>]] [<directory>]\n", stderr);
}

static void usage_init_full(FILE *out)
{
    fputs("usage: " PROGRAM " init [-q | --quiet] [--bare]"
          " [--template=<template-directory>]\n"
          "                [--separate-git-dir <git-dir>]"
          " [--object-format=<format>]\n"
          "                [--ref-format=<format>]\n"
          "                [-b <branch-name> | --initial-branch=<branch-name>]\n"
          "                [--shared[=<permissions>]] [<directory>]\n"
          "\n"
          "    --[no-]template <template-directory>\n"
          "                          directory from which templates will be"
          " used\n"
          "    --[no-]bare           create a bare repository\n"
          "    --shared[=<permissions>]\n"
          "                          specify that the git repository is to be"
          " shared amongst several users\n"
          "    -q, --[no-]quiet      be quiet\n"
          "    --[no-]separate-git-dir <gitdir>\n"
          "                          separate git dir from working tree\n"
          "    -b, --[no-]initial-branch <name>\n"
          "                          override the name of the initial branch\n"
          "    --[no-]object-format <hash>\n"
          "                          specify the hash algorithm to use\n"
          "    --[no-]ref-format <format>\n"
          "                          specify the reference format to use\n"
          "\n", out);
}

static void usage_main(void)
{
    fputs("usage: " PROGRAM " [-C <path>] [-c <name>=<value>] <command> [<args>]\n"
          "\n"
          "commands:\n"
          "   init              Create an empty object store\n"
          "   hash-object       Compute object ID\n"
          "   cat-file          Provide content of repository objects\n"
          "   check-ref-format  Check a reference name\n"
          "   rev-parse         Pick out and massage parameters\n"
          "   for-each-ref      Output information on each ref\n"
          "   rev-list          List commit objects in reverse chronological order\n"
          "   log               Show commit logs\n"
          "   show              Show various types of objects\n"
          "   ls-tree           List the contents of a tree object\n"
          "   merge-base        Find as good common ancestors as possible for a merge\n"
          "   mktree            Build a tree-object from ls-tree formatted text\n"
          "   commit-tree       Create a new commit object\n"
          "   update-ref        Update the object name stored in a ref safely\n"
          "   pack-refs         Pack heads and tags for efficient repository access\n"
          "   fast-import       Backend for fast Git data importers\n"
          "   count-objects     Count unpacked number of objects and their disk consumption\n"
          "   fsck              Verifies the connectivity and validity of the objects in the database\n"
          "   remote            Manage set of tracked repositories\n"
          "   bundle            Create, unpack, and manipulate bundle files\n"
          "   fetch             Download objects and refs from another repository\n"
          "   push              Update remote refs along with associated objects\n"
          "   gc                Cleanup unnecessary files and optimize the local repository\n"
          "\n"
          "with -C <path> the repository is searched from that directory, as git\n"
          "does; a real .git is read and written (slices 20-35).  Configuration\n"
          "is read from FILES as git does (system, global, .git/config,\n"
          "config.worktree, include/includeIf), and -c <name>=<value> overrides\n"
          "them for one run.  Looked at: init.defaultBranch (init),\n"
          "user.*/author.*/committer.* (commit-tree, fast-import),\n"
          "receive.denyCurrentBranch and core.bare (push receiver),\n"
          "gc.pruneExpire/gc.cruftPacks (gc), push.followTags (push); other keys\n"
          "are accepted and ignored, as git ignores unknown ones.\n"
          "init writes a real git layout (<dir>/.git) by default; --server creates\n"
          "minigit's own store (objects.idx + objects.bin + refs.list).\n",
          stderr);
}

/* Имя незнакомого флага без ведущих дефисов — как печатает git. */
static const char *skip_dashes(const char *arg)
{
    while (*arg == '-')
        arg++;
    return arg;
}

/* Текст отказа на незнакомый флаг — дословно как у git 2.53.0: для
 * однобуквенного ключа «unknown switch `X'», для длинного — «unknown
 * option `имя'» (проба build/minigit-17_probe_extra.sh: merge-base -Q,
 * ls-tree -Q). */
static void unknown_flag(const char *arg)
{
    if (arg[0] == '-' && arg[1] != '-' && arg[2] == '\0')
        fprintf(stderr, "error: unknown switch `%c'\n", arg[1]);
    else
        fprintf(stderr, "error: unknown option `%s'\n", skip_dashes(arg));
}

/* Код типа по имени; 0 — типа нет (как type_from_string_gently у git). */
static int type_code(const char *name)
{
    if (strcmp(name, "commit") == 0)
        return (int)OBJ_COMMIT;
    if (strcmp(name, "tree") == 0)
        return (int)OBJ_TREE;
    if (strcmp(name, "blob") == 0)
        return (int)OBJ_BLOB;
    if (strcmp(name, "tag") == 0)
        return (int)OBJ_TAG;
    return 0;
}

/* Имя типа по коду из objects.idx (odb_idx_parse_line, src/refs.asm). */
static const char *type_name(uint64_t type)
{
    switch (type) {
    case OBJ_COMMIT:
        return "commit";
    case OBJ_TREE:
        return "tree";
    case OBJ_BLOB:
        return "blob";
    case OBJ_TAG:
        return "tag";
    default:
        fatal("objects.idx: unknown object type %" PRIu64, type);
    }
    return "?";
}

/* Тип записи дерева по режиму — как object_type(mode) у git: каталог —
 * tree, gitlink 160000 — commit, всё остальное — blob. Режим разобрало
 * ядро (tree_next_entry); здесь только имя типа для вывода. */
static const char *tree_mode_type(uint64_t mode)
{
    uint64_t kind = mode & 0170000u;

    if (kind == 0040000u)
        return "tree";
    if (kind == 0160000u)
        return "commit";
    return "blob";
}

/* 40 hex в нижнем регистре; 0 — не 40 hex. */
static int normalize_hex(const char *in, char out[41])
{
    size_t i;

    if (strlen(in) != 40)
        return 0;
    for (i = 0; i < 40; i++) {
        char c = in[i];

        if (c >= '0' && c <= '9')
            out[i] = c;
        else if (c >= 'a' && c <= 'f')
            out[i] = c;
        else if (c >= 'A' && c <= 'F')
            out[i] = (char)(c - 'A' + 'a');
        else
            return 0;
    }
    out[40] = '\0';
    return 1;
}

/* Весь поток в память (файл или stdin; растёт по мере чтения). */
static unsigned char *read_fd_all(int fd, uint64_t *out_len)
{
    size_t cap = 1u << 16;
    size_t len = 0;
    unsigned char *buf = xmalloc(cap);

    for (;;) {
        ssize_t n;

        if (len == cap) {
            cap *= 2;
            buf = xrealloc(buf, cap);
        }
        n = read(fd, buf + len, cap - len);
        if (n < 0) {
            int saved = errno;

            if (saved == EINTR)
                continue;
            free(buf);
            errno = saved;
            return NULL;
        }
        if (n == 0)
            break;
        len += (size_t)n;
    }
    *out_len = len;
    return buf;
}

/* Тело файла (или stdin для "-") целиком; NULL — ошибка, errno сохранён. */
static unsigned char *read_path(const char *path, uint64_t *out_len)
{
    unsigned char *buf;
    int fd;

    if (strcmp(path, "-") == 0)
        return read_fd_all(STDIN_FILENO, out_len);
    fd = open(path, O_RDONLY);
    if (fd < 0)
        return NULL;
    buf = read_fd_all(fd, out_len);
    if (buf == NULL) {
        int saved = errno;

        close(fd);
        errno = saved;
        return NULL;
    }
    close(fd);
    return buf;
}

/* Файл, отображённый в память (mmap, MAP_PRIVATE). Срез 23c: пак и .idx
 * читаются отображением, а не read_path — при 732 КБ пака read_path стоил
 * 0,59 мс (startup одиночного cat-file -t), отображение — сотые доли.
 * *len — длина файла, *mapped = 1 — память отображена (munmap на выходе не
 * нужен: пак живёт до конца запуска). NULL — файла нет, он пуст или
 * отображение не удалось: пара .idx + .pack тогда пропускается, как раньше
 * пропускался пустой файл. */
static unsigned char *map_path(const char *path, uint64_t *len, int *mapped)
{
    struct stat st;
    void *p;
    int fd;

    *len = 0;
    *mapped = 0;
    fd = open(path, O_RDONLY);
    if (fd < 0)
        return NULL;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0) {
        close(fd);
        return NULL;
    }
    p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (p == MAP_FAILED)
        return NULL;
    *len = (uint64_t)st.st_size;
    *mapped = 1;
    return (unsigned char *)p;
}

static char *join_path(const char *dir, const char *name)
{
    size_t dir_len = strlen(dir);
    size_t name_len = strlen(name);
    int slash = dir_len > 0 && dir[dir_len - 1] != '/';
    char *path = xmalloc(dir_len + (size_t)slash + name_len + 1);

    memcpy(path, dir, dir_len);
    if (slash)
        path[dir_len] = '/';
    memcpy(path + dir_len + (size_t)slash, name, name_len + 1);
    return path;
}

static uint64_t file_size(int fd, const char *path)
{
    struct stat st;

    if (fstat(fd, &st) != 0)
        fatal("cannot stat '%s': %s", path, strerror(errno));
    if (st.st_size < 0)
        fatal("'%s': negative size", path);
    return (uint64_t)st.st_size;
}

/* Чтение ровно len байт с offset; 0 — успех, -1 — ошибка (errno). */
static int pread_all(int fd, void *buf, uint64_t len, uint64_t offset)
{
    uint64_t done = 0;

    while (done < len) {
        ssize_t n = pread(fd, (char *)buf + done, (size_t)(len - done),
                          (off_t)(offset + done));

        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0) {
            errno = EIO;
            return -1;
        }
        done += (uint64_t)n;
    }
    return 0;
}

/* Callback чтения odb_get: pread по objects.bin. */
static long read_callback(void *ctx, uint64_t offset, void *buf, uint64_t len)
{
    struct store *store = (struct store *)ctx;

    if (len > (uint64_t)LONG_MAX)
        return -1;
    if (pread_all(store->bin_fd, buf, len, offset) != 0)
        return -1;
    return (long)len;
}

/* Callback записи тела odb_put: pwrite в конец objects.bin, возвращает
 * смещение, куда легло тело (bin_len запроса — 0, смещение решает он). */
static long write_callback(void *ctx, const void *data, uint64_t len)
{
    struct store *store = (struct store *)ctx;
    uint64_t offset = store->bin_len;
    uint64_t done = 0;

    if (offset > (uint64_t)LONG_MAX || len > (uint64_t)LONG_MAX - offset)
        return -1;
    while (done < len) {
        ssize_t n = pwrite(store->bin_fd, (const char *)data + done,
                           (size_t)(len - done), (off_t)(offset + done));

        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            return -1;
        done += (uint64_t)n;
    }
    store->bin_len = offset + len;
    return (long)offset;
}

/* Callback строки odb_put: дописать строку в конец objects.idx. */
static long idx_callback(void *ctx, const char *line, uint64_t len)
{
    struct store *store = (struct store *)ctx;
    uint64_t offset = store->idx_file_len;
    uint64_t done = 0;

    if (len > (uint64_t)LONG_MAX || offset > UINT64_MAX - len)
        return -1;
    while (done < len) {
        ssize_t n = pwrite(store->idx_fd, line + done, (size_t)(len - done),
                           (off_t)(offset + done));

        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            return -1;
        done += (uint64_t)n;
    }
    store->idx_file_len = offset + len;
    return 0;
}

/* -------------------------------------- свободные объекты .git (срез 22) ---
 *
 * Объекты настоящего .git лежат по одному файлу objects/<xx>/<остальные 38
 * hex>, тело сжато zlib. Читаются они здесь, в драйвере, на обёртках ядра
 * среза 21: inflate_lim_s (поток → байты, адрес за потоком и inf_err) и
 * obj_parse_header_s (тип объекта и смещение тела), а SHA-1 объекта считает
 * object_sha — та же функция, что у hash-object. Своего разбора zlib и
 * своего SHA-1 в C нет.
 *
 * Правила сняты пробами настоящего git 2.53.0 (build/minigit9_probe_*.log):
 *   * ИМЯ ФАЙЛА — это имя объекта: прочитанные байты вместе с заголовком
 *     обязаны дать ровно этот SHA-1. Сам git в cat-file хеш НЕ сверяет
 *     (проба C2: испорченное тело печатается как ни в чём не бывало),
 *     сверяет fsck — «<вычисленный>: hash-path mismatch, found at: <путь>».
 *     Мини-гит сверяет всегда (требование среза), и хвост текста взят у
 *     fsck дословно; расходятся префикс (fatal: вместо error:) и код
 *     (128 вместо 3 у fsck) — названо в отчёте;
 *   * пустой файл объекта у git — «error: object file <путь> is empty»,
 *     битый zlib — «error: inflate: data stream error», мусорный тип в
 *     заголовке — «fatal: invalid object type»: у мини-гита на всё это
 *     свой отказ 128 с путём файла (тексты git перечислены в отчёте);
 *   * объекта нет свободным файлом — он может лежать в паке: срез 23b
 *     ищет его по всем индексам из objects/pack (см. блок «упакованные объекты»
 *     ниже) и читает запись пака с цепочками дельт; не нашли нигде —
 *     тихое «объекта нет», как у git (отказ 129 на паки снят);
 *   * сокращённый SHA требует однозначности по ВСЕМ объектам: пока есть
 *     .idx пака, множество свободных объектов неполно, и сокращение остаётся
 *     отказом 129 — для него нужен поиск диапазона префикса по именам .idx
 *     в ядре (обязательство следующего среза, контракт — в отчёте 23b).
 *     Фикстуры стенда 25 без gc: все объекты свободные.
 *
 * Вместимость буфера разжатия растёт до успеха: сначала размер файла ×4
 * (несжимаемые данные выходят почти 1:1), затем удвоение. Предел —
 * GIT_OBJ_CAP_MAX = 256 МиБ: заголовок сжатого потока может объявить любую
 * длину, и без предела один файл в 3 КБ разжался бы до памяти целиком.
 * Файлов с телом больше 256 МиБ у git не бывает в разумной работе, а
 * читателю такого объекта честнее отказать, чем съесть память.
 */
#define GIT_OBJ_MIN_CAP 4096u          /* первая вместимость для малых файлов */
#define GIT_OBJ_CAP_MAX (256u << 20)   /* предел роста: 256 МиБ */

static char *git_objects_path;   /* <общий каталог>/objects */
static unsigned char *git_keys;  /* SHA свободных объектов по возрастанию */
static size_t git_keys_count;
static int git_keys_ready;       /* 1 — перепись сделана (даже пустая) */

/* Один объект в кэше: соседние чтения в драйвере парные — сначала тип и
 * размер (store_lookup), затем тело (store_body). Кэш снимает второе
 * разжатие и вторую проверку SHA-1; размер кэша — один объект. */
static char git_cache_hex[41];
static int git_cache_ready;
static unsigned git_cache_type;
static uint64_t git_cache_size;
static unsigned char *git_cache_body;

static char *join_path(const char *dir, const char *name);
static unsigned char *read_path(const char *path, uint64_t *out_len);
static void store_open(struct store *store, const char *dir, int writable);

/* Предел разыменования цепочки тегов — тот же, что у PEEL_STEPS ниже
 * (своя копия числа: этот блок лежит в файле раньше). */
#define GIT_PEEL_STEPS 64

/* Ровно два hex-символа — имя подкаталога objects/<xx>. */
static int git_hex2(const char *text, char out[3])
{
    size_t i;

    for (i = 0; i < 2; i++) {
        char c = text[i];

        if (c >= 'A' && c <= 'F')
            c = (char)(c - 'A' + 'a');
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return 0;
        out[i] = c;
    }
    out[2] = '\0';
    return 1;
}

/* 40 hex в нижнем регистре — имя файла объекта; 1 — годное имя. */
static int git_hex_ok(const char *hex, char out[41])
{
    size_t i;

    for (i = 0; i < 40; i++) {
        char c = hex[i];

        if (c >= 'A' && c <= 'F')
            c = (char)(c - 'A' + 'a');
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return 0;
        out[i] = c;
    }
    out[40] = '\0';
    return 1;
}

/* Каталог объектов: у связанного worktree объекты лежат в ОБЩЕМ каталоге
 * репозитория (commondir), а не в каталоге метаданных. */
static const char *git_objects_root(void)
{
    if (git_objects_path == NULL)
        git_objects_path = join_path(git_common != NULL ? git_common : ".",
                                     "objects");
    return git_objects_path;
}

/* Путь свободного объекта: <objects>/<xx>/<38 hex>. */
static char *git_object_path(const char *lower_hex)
{
    char dir[3];
    char *base;
    char *path;

    dir[0] = lower_hex[0];
    dir[1] = lower_hex[1];
    dir[2] = '\0';
    base = join_path(git_objects_root(), dir);
    path = join_path(base, lower_hex + 2);
    free(base);
    return path;
}

/* Путь файла объекта в ТЕКСТЕ сообщения — как печатает git: относительный от
 * текущего каталога и без ведущего «./» (git: «error: object file
 * .git/objects/2d/… is empty»). У нас путь собран от каталога метаданных,
 * поэтому отрезаем префикс текущего каталога. Только для текстов — на чтение
 * файлов это не влияет. */
static const char *git_msg_path(const char *path)
{
    static char buf[4096];
    const char *rel = path;
    char cwd[PATH_MAX];
    size_t n;

    if (getcwd(cwd, sizeof(cwd)) != NULL && cwd[0] != '\0') {
        n = strlen(cwd);
        if (n < sizeof(buf) && strncmp(path, cwd, n) == 0) {
            rel = path + n;
            while (*rel == '/')
                rel++;
        }
    }
    while (rel[0] == '.' && rel[1] == '/')
        rel += 2;
    snprintf(buf, sizeof(buf), "%s", rel);
    return buf;
}

/* Сколько байт сжатого файла читать, чтобы разжать ТОЛЬКО заголовок
 * объекта: заголовок «<тип> <размер>\0» — это первые байты потока, 4 КиБ
 * сжатых данных дают их с любым запасом (таблицы Хаффмана дефлята — сотни
 * байт). */
#define LOOSE_HEAD_BYTES 4096u
/* Окна вывода для заголовка. Первое — 32 байта, как hdrbuf у git 2.53.0
 * (самый длинный осмысленный заголовок — «commit 18446744073709551615\0» =
 * 28 байт). Меньшее окно не всегда годно: у ядра блок «как есть» и
 * совпадение пишутся ЦЕЛИКОМ, и блок, не влезающий в окно, не пишет ничего
 * (zlib в такой ситуации отдаёт сколько влезло), поэтому неудачный разбор
 * заголовка повторяется с окном 4 КиБ и 64 КиБ. Повтор — редкость (только
 * объекты, чей вывод начинается блоком «как есть» или длинным совпадением),
 * обычный объект укладывается в первое окно. */
#define LOOSE_HEAD_CAP_SMALL 32u
#define LOOSE_HEAD_CAP_MID   4096u
#define LOOSE_HEAD_CAP_BIG   65536u

/* Испорченный свободный объект: свой текст с путём файла (тексты git на
 * каждую из порч — в отчёте среза), код 128. */
static void MG_NORETURN git_object_corrupt(const char *hex, const char *what,
                                           const char *path)
{
    fprintf(stderr, "fatal: object %s: %s: %s\n", hex, what, path);
    exit(128);
}

/* Расхождение SHA-1 с именем файла: хвост дословно из git fsck. */
static void MG_NORETURN git_object_hash_mismatch(const char *computed,
                                                 const char *path)
{
    fprintf(stderr, "fatal: %s: hash-path mismatch, found at: %s\n",
            computed, path);
    exit(128);
}

/* ------------- срез 23b: упакованные объекты (.idx + .pack) -------------
 *
 * Реальные репозитории почти всегда упакованы, поэтому чтение без паков
 * бесполезно. Всё чтение записи пака — ядром: pack_next_header_s,
 * pack_read_ofs_s, pack_read_ref_delta_s, pack_inflate_entry_s (срез 23a),
 * применение дельты — delta_apply, поиск ключа в индексе — odb_gitidx_find_s.
 * Ассемблерных мостов и разбора форматов пака в C нет.
 *
 * ГРАБЛИ среза 23a (приёмка): у функций и обёрток packread «конец данных» и
 * «курсор» — АДРЕСА в буфере пака, а не смещения. У ядра границы пака нет,
 * поэтому смещение из .idx проверяется «внутри пака» ЗДЕСЬ: 12 байт
 * заголовка (PACK, версия, число объектов) и 20 байт трейлера — границы.
 *
 * Все пары .idx + .pack из objects/pack читаются целиком в память при первом
 * обращении и живут до конца запуска (mmap и потоковое чтение — отдельный
 * срез скорости). Порядок поиска объекта: свободный файл -> паки (каждый
 * .idx) -> «объекта нет»; для смешанного репозитория порядок не важен: SHA у
 * объекта один, а содержимое git не расходится.
 *
 * Цепочки дельт:
 *   * тип 6 OFS_DELTA — расстояние pack_read_ofs_s, база по адресу
 *     «смещение - расстояние» в том же паке;
 *   * тип 7 REF_DELTA — 20 байт SHA базы (pack_read_ref_delta_s), база
 *     ищется С НУЛЯ: любой пак (в том числе другой) или свободный файл;
 *   * предел глубины — 64 (у git по умолчанию ~50; проба
 *     build/minigit10_probe_g.log дала настоящие цепочки до 26), превышение
 *     и цикл — отказ 128;
 *   * защита от циклов — стек (пак, смещение) по текущей цепочке;
 *   * тело результата дельты неизвестной длины: вместимость стартует с
 *     «размер базы + размер дельты» и удваивается до успеха, общий предел —
 *     256 МиБ, как у свободных объектов (срез 22).
 *
 * Кэш разжатых объектов — LRU по ключу (пак, смещение): 2048 гнёзд и 64 МиБ
 * суммарного тела. Записи, которые сейчас читает цепочка (refs > 0), не
 * вытесняются: база живёт, пока к ней применяют дельту. Кэш нужен потому,
 * что цепочки длинные, а базы соседних объектов часто перекрываются.
 *
 * Срез 34 (долг A-3): предел кэша задаётся ключом core.deltaBaseCacheLimit
 * (как у git: байты, суффиксы k/m/g), а число гнёзд — производное от него:
 * байты / 32 КиБ, не меньше 512 и не больше 8192. При умолчании (64 МиБ)
 * выходит ровно 2048 гнёзд — поведение среза 36 не меняется; таблицы кэша
 * теперь берутся с кучи (гнёзд может быть меньше или больше), а не статикой.
 */
#define PACK_HEADER_LEN  12u      /* PACK, версия, число объектов */
#define PACK_TRAILER_LEN 20u      /* SHA-1 пака в конце файла */
#define PACK_DEPTH_MAX   64u      /* предел глубины цепочки дельт */
#define PACK_OBJ_CAP_MAX ((uint64_t)256 << 20)  /* предел тела, как в срезе 22 */
#define PACK_CACHE_BYTES_DEFAULT ((uint64_t)64 << 20) /* предел, как в срезе 36 */
#define PACK_CACHE_SLOTS_DEFAULT 2048u          /* гнёзд при умолчании */
#define PACK_CACHE_SLOTS_MIN     512u           /* пол гнёзд (срез 34) */
#define PACK_CACHE_SLOTS_MAX     8192u          /* потолок гнёзд (срез 34) */
#define PACK_CACHE_SLOT_BYTES    ((uint64_t)32 << 10) /* байт на гнездо */

/* Одна пара .idx + .pack в памяти. */
struct git_pack {
    char *idx_path;         /* путь .idx (для текстов отказов) */
    char *pack_path;        /* путь .pack */
    unsigned char *idx;     /* содержимое .idx целиком */
    uint64_t idx_len;
    unsigned char *pack;    /* .pack целиком: mmap или буфер чтения */
    uint64_t pack_len;
    uint64_t objects;       /* число объектов из заголовка .pack */
    int idx_mapped;         /* 1 — .idx отображён mmap, 0 — прочитан read */
    int pack_mapped;        /* 1 — .pack отображён mmap */
};

static struct git_pack *git_packs;
static size_t git_packs_count;
static size_t git_packs_cap;
static int git_packs_ready;
static uint64_t git_packed_objects;   /* сумма objects по всем пакам */

/* Запись кэша разжатого объекта; ключ — (пак, смещение). */
struct git_pobj {
    size_t pack;            /* номер пака */
    uint64_t offset;        /* смещение объекта в .pack */
    unsigned type;          /* 1 commit, 2 tree, 3 blob, 4 tag */
    uint64_t size;          /* длина тела */
    unsigned char *body;    /* тело: size байт и NUL */
    unsigned refs;          /* сколько читателей держат запись */
    unsigned long long tick;/* номер обращения: для LRU */
    int live;               /* 1 — запись лежит в таблице кэша */
    int arena;              /* 1 — тело из body_alloc, 0 — из malloc */
};

static struct git_pobj **git_pobj_slots;   /* таблицы кэша — с кучи (срез 34) */
static uint64_t git_pobj_bytes;
static unsigned long long git_pobj_tick;
static size_t git_pobj_slot_count = PACK_CACHE_SLOTS_DEFAULT;
static uint64_t git_pobj_limit = PACK_CACHE_BYTES_DEFAULT;

/* ---------- срез 36: арена тел упакованных объектов -----------------------
 *
 * Тело раньше бралось malloc'ом, а glibc на 128 КиБ и выше отвечает mmap:
 * каждая выдача — свежая область, которую ядро обнуляет и заселяет по 4 КиБ.
 * На фикстуре build/pkfix (1203 объекта, 57 МБ тел) это давало 14333
 * страничных отказа и 411 mmap на 59 мс прогона — около 13 мс в ядре.
 *
 * Здесь тела берутся из арены: области по BODY_CHUNK (2 МиБ — страница THP)
 * через mmap + MADV_HUGEPAGE, раздача — bump-указателем, освобождённые блоки
 * ложатся в списки свободных по ёмкости, округлённой до BODY_ALIGN. Тот же
 * объём тел даёт ~28 отказов вместо 14333 (в 512 раз меньше) и десятки
 * вызовов отображения вместо 411.
 *
 * Каждый блок несёт 16-байтовый заголовок: ёмкость и метку «арена». По метке
 * body_free отличает блок арены от malloc-блока (тело свободного объекта и
 * буферы вызывающего приходят из malloc) и решает, что с ним делать.
 *
 * Отказ mmap, отсутствие THP (ядро без MADV_HUGEPAGE, не Linux) или рост
 * арены выше предела — не повод менять поведение: блок берётся обычным
 * malloc и метится как чужой. Вывод и коды при этом те же.
 *
 * Срез 34 (долг A-3): предел арены и THP-подсказка настраиваются окружением —
 * MINIGIT_ARENA_MAX (байты, суффиксы k/m/g; 0 — арена выключена, все тела
 * через malloc) и MINIGIT_THP (0/1 — MADV_HUGEPAGE). Умолчания прежние:
 * 256 МиБ и включённый THP; незнакомое значение переменной игнорируется.
 */
#define BODY_ALIGN        64u                   /* выравнивание ёмкости */
#define BODY_HDR_LEN      16u                   /* заголовок перед телом */
#define BODY_CHUNK        ((size_t)2 << 20)     /* область арены = THP-страница */
#define BODY_ARENA_MAX_DEFAULT ((size_t)256 << 20) /* предел по умолчанию */
#define BODY_FREE_BUCKETS 256u
#define BODY_MAGIC        0xB0D1B0D1B0D1B0D1ull /* метка блока арены */

struct body_block {
    size_t cap;             /* ёмкость без заголовка, кратна BODY_ALIGN */
    size_t magic;           /* BODY_MAGIC — арена, прочее — malloc */
};

static unsigned char *body_bump;        /* начало неразданной части области */
static size_t body_bump_left;           /* сколько в ней осталось байт */
static size_t body_arena_bytes;         /* всего занято ареной */
static void *body_free_heads[BODY_FREE_BUCKETS];
static size_t body_arena_limit = BODY_ARENA_MAX_DEFAULT; /* предел (срез 34) */
static int body_thp = 1;                /* MADV_HUGEPAGE (срез 34) */
static int body_env_done;               /* окружение уже прочитано */

/* Срез 34: предел арены и THP — из окружения. Мусор не меняет умолчаний. */
static void body_env_init(void)
{
    const char *max;
    const char *thp;

    if (body_env_done)
        return;
    body_env_done = 1;
    max = getenv("MINIGIT_ARENA_MAX");
    if (max != NULL) {
        uint64_t bytes = 0;
        int range = 0;

        if (cfg_parse_size(max, &bytes, &range) && bytes <= (uint64_t)SIZE_MAX)
            body_arena_limit = (size_t)bytes;
    }
    thp = getenv("MINIGIT_THP");
    if (thp != NULL) {
        if (strcmp(thp, "0") == 0 || strcmp(thp, "1") == 0)
            body_thp = thp[0] == '1';
    }
}

/* Область арены, выровненная по BODY_CHUNK: только у выровненной области
 * ядро вправе отдавать большие страницы (THP в режиме madvise). NULL — не
 * вышло (тогда блок берётся из malloc). */
static unsigned char *body_map(size_t len)
{
    size_t want = len + BODY_CHUNK;
    uintptr_t base;
    size_t head;
    size_t tail;
    void *raw = mmap(NULL, want, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (raw == MAP_FAILED)
        return NULL;
    base = ((uintptr_t)raw + (BODY_CHUNK - 1u)) & ~(uintptr_t)(BODY_CHUNK - 1u);
    head = (size_t)(base - (uintptr_t)raw);
    tail = want - head - len;
    if (head > 0)
        munmap(raw, head);
    if (tail > 0)
        munmap((void *)(base + len), tail);
    /* Без THP арена работает так же, просто страницами по 4 КиБ.
     * Срез 34: MINIGIT_THP=0 снимает подсказку (поведение то же). */
    if (body_thp)
        (void)madvise((void *)base, len, MADV_HUGEPAGE);
    return (unsigned char *)base;
}

/* Блок под тело длины need (need >= 1). Возвращает указатель на тело;
 * освобождать обязательно body_free. */
static void *body_alloc(size_t need)
{
    size_t cap = (need + BODY_ALIGN - 1u) & ~(size_t)(BODY_ALIGN - 1u);
    size_t bucket = (cap >> 6) & (BODY_FREE_BUCKETS - 1u);
    struct body_block **link = (struct body_block **)&body_free_heads[bucket];
    struct body_block *block;

    body_env_init();
    while (*link != NULL) {
        block = *link;
        if (block->cap == cap) {
            *link = *(void **)(block + 1);      /* снять из списка */
            return (void *)(block + 1);
        }
        link = (struct body_block **)(block + 1);
    }
    if (cap <= BODY_CHUNK - BODY_HDR_LEN
        && body_bump_left >= BODY_HDR_LEN + cap) {
        block = (struct body_block *)body_bump;
        body_bump += BODY_HDR_LEN + cap;
        body_bump_left -= BODY_HDR_LEN + cap;
        block->cap = cap;
        block->magic = BODY_MAGIC;
        return (void *)(block + 1);
    }
    /* Срез 34: предел из MINIGIT_ARENA_MAX (0 — арена выключена). */
    if (body_arena_limit >= BODY_CHUNK
        && body_arena_bytes <= body_arena_limit - BODY_CHUNK) {
        size_t len = BODY_CHUNK;
        unsigned char *chunk;

        /* Тело больше области — своя область ровно под него. */
        if (cap > BODY_CHUNK - BODY_HDR_LEN)
            len = (BODY_HDR_LEN + cap + BODY_CHUNK - 1u)
                  & ~(BODY_CHUNK - 1u);
        chunk = body_map(len);
        if (chunk != NULL) {
            body_arena_bytes += len;
            if (len != BODY_CHUNK) {
                block = (struct body_block *)chunk;
                block->cap = cap;
                block->magic = BODY_MAGIC;
                return (void *)(block + 1);
            }
            body_bump = chunk;
            body_bump_left = len;
            return body_alloc(need);
        }
    }
    block = xmalloc(BODY_HDR_LEN + cap);
    block->cap = cap;
    block->magic = 0;
    return (void *)(block + 1);
}

/* Вернуть блок арене: тело того же размера переиспользуется без обращения к
 * ядру. Чужой (malloc'ный) блок возвращается в malloc. */
static void body_free(void *ptr)
{
    struct body_block *block;

    if (ptr == NULL)
        return;
    block = (struct body_block *)ptr - 1;
    if (block->magic != BODY_MAGIC) {
        free(block);
        return;
    }
    {
        size_t bucket = (block->cap >> 6) & (BODY_FREE_BUCKETS - 1u);

        *(void **)(block + 1) = body_free_heads[bucket];
        body_free_heads[bucket] = block;
    }
}

/* Срез 23c: индекс кэша по ключу (пак, смещение) — цепочки в гнёздах.
 * Раньше поиск был линейным проходом по 512 гнёздам на КАЖДОЕ обращение и на
 * каждую вставку: на цепочках дельт это давало 5 мс из 35 (фикстура big). */
#define PACK_CACHE_BUCKETS 4096u
static size_t *git_pobj_bucket;                     /* гнездо + 1, 0 — пусто */
static size_t *git_pobj_next;                       /* гнездо + 1, 0 — конец */

/* Срез 36: порядок вытеснения — нитями по гнёздам, а не проходом по всем
 * 2048 гнёздам на каждую вставку. Тот проход (искал и пустое гнездо, и самый
 * старый tick) давал 2,5 млн обращений к разным строкам кэша на 1203 объекта
 * — 10 % прогона в git_pobj_acquire. Здесь тот же точный LRU: голова —
 * самая старая запись, хвост — самая свежая; вставка, обращение и снятие —
 * за O(1). Как и у цепочек гнёзд, значения хранятся «гнездо + 1», 0 — нет. */
static size_t *git_pobj_lru_prev;
static size_t *git_pobj_lru_next;
static size_t git_pobj_lru_head;   /* гнездо+1 самой старой записи, 0 — пусто */
static size_t git_pobj_lru_tail;   /* гнездо+1 самой свежей записи */
static size_t git_pobj_free_hint;  /* с какого гнезда искать пустое */

/* Срез 34: число гнёзд — производное от предела кэша (байты / 32 КиБ),
 * зажатое в [512, 8192]: при 64 МиБ выходит прежние 2048. */
static void pack_cache_limits(uint64_t bytes, size_t *slots)
{
    uint64_t n = bytes / PACK_CACHE_SLOT_BYTES;

    if (n < PACK_CACHE_SLOTS_MIN)
        n = PACK_CACHE_SLOTS_MIN;
    if (n > PACK_CACHE_SLOTS_MAX)
        n = PACK_CACHE_SLOTS_MAX;
    *slots = (size_t)n;
}

/* Таблицы кэша под текущий предел: заводятся при первом обращении и после
 * сброса (gc_cache_drop) — заводятся снова. */
static void pack_cache_ensure(void)
{
    size_t slots;

    if (git_pobj_slots != NULL)
        return;
    pack_cache_limits(git_pobj_limit, &slots);
    git_pobj_slot_count = slots;
    git_pobj_slots = xmalloc(slots * sizeof(*git_pobj_slots));
    memset(git_pobj_slots, 0, slots * sizeof(*git_pobj_slots));
    git_pobj_next = xmalloc(slots * sizeof(*git_pobj_next));
    memset(git_pobj_next, 0, slots * sizeof(*git_pobj_next));
    git_pobj_lru_prev = xmalloc(slots * sizeof(*git_pobj_lru_prev));
    memset(git_pobj_lru_prev, 0, slots * sizeof(*git_pobj_lru_prev));
    git_pobj_lru_next = xmalloc(slots * sizeof(*git_pobj_lru_next));
    memset(git_pobj_lru_next, 0, slots * sizeof(*git_pobj_lru_next));
    git_pobj_bucket = xmalloc(PACK_CACHE_BUCKETS * sizeof(*git_pobj_bucket));
    memset(git_pobj_bucket, 0, PACK_CACHE_BUCKETS * sizeof(*git_pobj_bucket));
}

static size_t git_pobj_bucket_of(size_t pack, uint64_t offset)
{
    uint64_t h = offset * 0x9E3779B97F4A7C15ull;

    h ^= ((uint64_t)pack + 1u) * 0xC2B2AE3D27D4EB4Full;
    h ^= h >> 33;
    return (size_t)h & (PACK_CACHE_BUCKETS - 1u);
}

/* Гнездо записи (пак, смещение): PACK_CACHE_SLOTS — нет. */
static size_t git_pobj_find_slot(size_t pack, uint64_t offset)
{
    size_t node = git_pobj_bucket[git_pobj_bucket_of(pack, offset)];

    while (node != 0) {
        const struct git_pobj *obj = git_pobj_slots[node - 1];

        if (obj != NULL && obj->pack == pack && obj->offset == offset)
            return node - 1;
        node = git_pobj_next[node - 1];
    }
    return git_pobj_slot_count;
}

static void git_pobj_link(size_t slot, size_t pack, uint64_t offset)
{
    size_t bucket = git_pobj_bucket_of(pack, offset);

    git_pobj_next[slot] = git_pobj_bucket[bucket];
    git_pobj_bucket[bucket] = slot + 1;
}

static void git_pobj_unlink(size_t slot, size_t pack, uint64_t offset)
{
    size_t bucket = git_pobj_bucket_of(pack, offset);
    size_t node = git_pobj_bucket[bucket];

    if (node == slot + 1) {
        git_pobj_bucket[bucket] = git_pobj_next[slot];
        git_pobj_next[slot] = 0;
        return;
    }
    while (node != 0) {
        if (git_pobj_next[node - 1] == slot + 1) {
            git_pobj_next[node - 1] = git_pobj_next[slot];
            git_pobj_next[slot] = 0;
            return;
        }
        node = git_pobj_next[node - 1];
    }
}

/* Метка стека текущей цепочки дельт: (пак, смещение). */
struct git_pack_mark {
    size_t pack;
    uint64_t offset;
};

static void git_pobj_acquire(const char *hex, size_t pack_index,
                             uint64_t offset, struct git_pack_mark *stack,
                             unsigned depth, struct git_pobj **out);
static void git_objects_scan(void);
static int git_loose_possible(void);
static int git_object_exists(const char *hex);
static int git_object_load(const char *hex, int want_body,
                           struct kernel_idx_entry *entry,
                           unsigned char **buf, size_t *cap);

/* Перепись всех пар .idx + .pack из objects/pack. Пара без второго файла
 * пропускается: .idx без .pack бесполезен. */
static void git_packs_scan(void)
{
    char *base;
    DIR *dir;
    struct dirent *entry;

    if (git_packs_ready)
        return;
    base = join_path(git_objects_root(), "pack");
    dir = opendir(base);
    if (dir != NULL) {
        while ((entry = readdir(dir)) != NULL) {
            size_t len = strlen(entry->d_name);
            char *pair;
            char *idx_path;
            char *pack_path;
            struct stat st;
            unsigned char *idx;
            unsigned char *pack;
            uint64_t idx_len = 0;
            uint64_t pack_len = 0;
            int idx_mapped = 0;
            int pack_mapped = 0;
            pack_read_header_s_request request;
            struct kernel_pack_header header;

            if (len < 5 || strcmp(entry->d_name + len - 4, ".idx") != 0)
                continue;
            /* Имя пака той же пары: ".idx" -> ".pack" (на символ длиннее
             * и с нулём: буфер на len + 2 байта). */
            pair = xmalloc(len + 2);
            memcpy(pair, entry->d_name, len + 1);
            memcpy(pair + len - 4, ".pack", 6);
            idx_path = join_path(base, entry->d_name);
            pack_path = join_path(base, pair);
            free(pair);
            if (stat(idx_path, &st) != 0 || !S_ISREG(st.st_mode)
                || stat(pack_path, &st) != 0 || !S_ISREG(st.st_mode)) {
                free(idx_path);
                free(pack_path);
                continue;
            }
            idx = map_path(idx_path, &idx_len, &idx_mapped);
            pack = map_path(pack_path, &pack_len, &pack_mapped);
            if (idx == NULL || pack == NULL || idx_len == 0 || pack_len == 0) {
                free(idx);
                free(pack);
                free(idx_path);
                free(pack_path);
                continue;
            }
            memset(&header, 0, sizeof(header));
            request.pack = (uint64_t)(uintptr_t)pack;
            request.len = pack_len;
            request.out = (uint64_t)(uintptr_t)&header;
            if (pack_read_header_s(&request) != 0)
                fatal("pack_read_header_s: bad request");
            if (git_packs_count == git_packs_cap) {
                git_packs_cap = git_packs_cap > 0 ? git_packs_cap * 2 : 4;
                git_packs = xrealloc(git_packs,
                                     git_packs_cap * sizeof(*git_packs));
            }
            memset(&git_packs[git_packs_count], 0,
                   sizeof(git_packs[git_packs_count]));
            git_packs[git_packs_count].idx_path = idx_path;
            git_packs[git_packs_count].pack_path = pack_path;
            git_packs[git_packs_count].idx = idx;
            git_packs[git_packs_count].idx_len = idx_len;
            git_packs[git_packs_count].pack = pack;
            git_packs[git_packs_count].pack_len = pack_len;
            git_packs[git_packs_count].idx_mapped = idx_mapped;
            git_packs[git_packs_count].pack_mapped = pack_mapped;
            /* Число объектов нужно только для размеров таблиц обхода
             * (rev-list): битый заголовок даёт 0 и ничего не ломает. */
            if (header.ok == 1)
                git_packed_objects += header.objects;
            git_packs_count++;
        }
        closedir(dir);
    }
    free(base);
    git_packs_ready = 1;
}

/* Все объекты .git: свободные файлы плюс объекты всех паков (по заголовкам
 * .pack). Нужно таблицам обхода истории: у упакованного репозитория
 * свободных файлов может не быть вовсе. */
static uint64_t git_object_total(void)
{
    git_objects_scan();
    git_packs_scan();
    return (uint64_t)git_keys_count + git_packed_objects;
}

/* Поиск 20 байт ключа по всем .idx: 1 — найден (номер пака и смещение),
 * 0 — нет. Битый .idx — отказ 128 с путём файла: у ядра (-1) пути нет. */
static int git_pack_find_index(const unsigned char key[20], size_t *pack_index,
                               uint64_t *offset)
{
    size_t i;

    git_packs_scan();
    for (i = 0; i < git_packs_count; i++) {
        odb_gitidx_find_s_request request;
        struct kernel_gitidx_find found;

        memset(&found, 0, sizeof(found));
        request.idx = (uint64_t)(uintptr_t)git_packs[i].idx;
        request.idx_len = git_packs[i].idx_len;
        request.key = (uint64_t)(uintptr_t)key;
        request.out = (uint64_t)(uintptr_t)&found;
        if (odb_gitidx_find_s(&request) != 0)
            fatal("odb_gitidx_find_s: bad request");
        if (found.found == (uint64_t)-1)
            git_object_corrupt("pack index", "bad index file",
                               git_packs[i].idx_path);
        if (found.found == 1) {
            *pack_index = i;
            *offset = found.offset;
            return 1;
        }
    }
    return 0;
}

static void git_pobj_dispose(struct git_pobj *obj)
{
    /* Срез 36: тело пака живёт в арене, тело свободного объекта — в malloc. */
    if (obj->arena)
        body_free(obj->body);
    else
        free(obj->body);
    free(obj);
}

/* Отпустить таблицы кэша целиком (срез 34: они с кучи). Записи
 * освобождаются, порядок и индексы забываются; следующее обращение заводит
 * таблицы заново под текущий предел. */
static void pack_cache_drop(void)
{
    size_t i;

    if (git_pobj_slots == NULL)
        return;
    for (i = 0; i < git_pobj_slot_count; i++) {
        if (git_pobj_slots[i] != NULL) {
            git_pobj_dispose(git_pobj_slots[i]);
            git_pobj_slots[i] = NULL;
        }
    }
    free(git_pobj_slots);
    free(git_pobj_next);
    free(git_pobj_lru_prev);
    free(git_pobj_lru_next);
    free(git_pobj_bucket);
    git_pobj_slots = NULL;
    git_pobj_next = NULL;
    git_pobj_lru_prev = NULL;
    git_pobj_lru_next = NULL;
    git_pobj_bucket = NULL;
    git_pobj_slot_count = PACK_CACHE_SLOTS_DEFAULT;
    git_pobj_bytes = 0;
    git_pobj_tick = 0;
    git_pobj_lru_head = 0;
    git_pobj_lru_tail = 0;
    git_pobj_free_hint = 0;
}

/* Снять гнездо из порядка вытеснения (срез 36). */
static void git_pobj_lru_unlink(size_t slot)
{
    size_t prev = git_pobj_lru_prev[slot];
    size_t next = git_pobj_lru_next[slot];

    if (prev != 0)
        git_pobj_lru_next[prev - 1] = next;
    else
        git_pobj_lru_head = next;
    if (next != 0)
        git_pobj_lru_prev[next - 1] = prev;
    else
        git_pobj_lru_tail = prev;
    git_pobj_lru_prev[slot] = 0;
    git_pobj_lru_next[slot] = 0;
}

/* Сделать гнездо самым свежим (обращение к записи или её вставка). */
static void git_pobj_lru_touch(size_t slot)
{
    if (git_pobj_lru_tail == slot + 1)
        return;
    if (git_pobj_lru_prev[slot] != 0 || git_pobj_lru_next[slot] != 0
        || git_pobj_lru_head == slot + 1)
        git_pobj_lru_unlink(slot);
    git_pobj_lru_prev[slot] = git_pobj_lru_tail;
    git_pobj_lru_next[slot] = 0;
    if (git_pobj_lru_tail != 0)
        git_pobj_lru_next[git_pobj_lru_tail - 1] = slot + 1;
    else
        git_pobj_lru_head = slot + 1;
    git_pobj_lru_tail = slot + 1;
}

/* Пустое гнездо: подсказка бежит вперёд, при её исчерпании — с начала.
 * Число гнёзд — свободных нет. */
static size_t git_pobj_take_free(void)
{
    size_t i = git_pobj_free_hint;

    while (i < git_pobj_slot_count && git_pobj_slots[i] != NULL)
        i++;
    if (i == git_pobj_slot_count) {
        i = 0;
        while (i < git_pobj_free_hint && git_pobj_slots[i] != NULL)
            i++;
        if (i == git_pobj_free_hint)
            return git_pobj_slot_count;
    }
    git_pobj_free_hint = i + 1;
    return i;
}

/* Гнездо под вытеснение — самая старая запись без читателей.
 * Число гнёзд — вытеснять нечего. */
static size_t git_pobj_take_victim(void)
{
    size_t node = git_pobj_lru_head;

    while (node != 0) {
        const struct git_pobj *cur = git_pobj_slots[node - 1];

        if (cur != NULL && cur->refs == 0)
            return node - 1;
        node = git_pobj_lru_next[node - 1];
    }
    return git_pobj_slot_count;
}

/* Убрать запись из таблицы кэша и освободить её. */
static void git_pobj_uncache(struct git_pobj *obj, size_t slot)
{
    git_pobj_unlink(slot, obj->pack, obj->offset);
    git_pobj_lru_unlink(slot);
    git_pobj_slots[slot] = NULL;
    if (slot < git_pobj_free_hint)
        git_pobj_free_hint = slot;
    obj->live = 0;
    git_pobj_bytes = git_pobj_bytes >= obj->size
        ? git_pobj_bytes - obj->size : 0;
    git_pobj_dispose(obj);
}

/* Положить готовую запись в кэш: 1 — легла, 0 — места нет (тогда её
 * освободит последний release). Вытесняются записи без читателей, по LRU. */
static int git_pobj_insert(struct git_pobj *obj)
{
    for (;;) {
        size_t free_slot = git_pobj_slot_count;
        size_t victim_slot;

        /* Срез 34: предел байтов — из core.deltaBaseCacheLimit. */
        if (obj->size <= git_pobj_limit
            && git_pobj_bytes <= git_pobj_limit - obj->size)
            free_slot = git_pobj_take_free();
        if (free_slot != git_pobj_slot_count) {
            git_pobj_slots[free_slot] = obj;
            obj->live = 1;
            git_pobj_bytes += obj->size;
            git_pobj_link(free_slot, obj->pack, obj->offset);
            git_pobj_lru_touch(free_slot);
            return 1;
        }
        victim_slot = git_pobj_take_victim();
        if (victim_slot == git_pobj_slot_count)
            return 0;       /* вытеснять нечего: запись останется вне кэша */
        git_pobj_uncache(git_pobj_slots[victim_slot], victim_slot);
    }
}

static void git_pobj_release(struct git_pobj *obj)
{
    if (obj == NULL)
        return;
    if (obj->refs > 0)
        obj->refs--;
    if (obj->refs == 0 && !obj->live)
        git_pobj_dispose(obj);
}

/* Разжать тело записи пака: длина из заголовка записи — want (у дельты это
 * длина тела дельты). Ошибка формата и расхождение с заголовком — отказ 128:
 * заголовок записи — единственный источник размера, расти тут некуда. */
static void git_pack_inflate(const struct git_pack *pack, uint64_t data_end,
                             uint64_t cursor, unsigned char *buf,
                             uint64_t want, const char *hex)
{
    pack_inflate_entry_s_request request;
    struct kernel_pack_inflate result;

    memset(&result, 0, sizeof(result));
    request.pack = (uint64_t)(uintptr_t)pack->pack;
    request.bound = data_end;
    request.cursor = cursor;
    request.buf = (uint64_t)(uintptr_t)buf;
    request.cap = want;
    request.out = (uint64_t)(uintptr_t)&result;
    if (pack_inflate_entry_s(&request) != 0)
        fatal("pack_inflate_entry_s: bad request");
    if (result.code == -3)
        git_object_corrupt(hex, "pack entry starts after the end of data",
                           pack->pack_path);
    if (result.code < 0) {
        fprintf(stderr, "fatal: object %s: inflate: data stream error "
                "(inf_err = %ld): %s\n", hex, (long)result.inf_err,
                pack->pack_path);
        exit(128);
    }
    if ((uint64_t)result.code != want)
        git_object_corrupt(hex, "inflated size differs from the pack header",
                           pack->pack_path);
}

/* Заголовок записи (пак, смещение) со всеми проверками «внутри пака»:
 * границы пака (12 байт заголовка и 20 байт трейлера), затем
 * pack_next_header_s. Грабли среза 23a: у ядра пака нет, поэтому смещение
 * из .idx проверяется здесь. *data_end — АДРЕС конца данных пака,
 * *cursor — АДРЕС тела записи. Проверки и тексты — те же, что были в
 * git_pack_read (срез 23b); вынесены, чтобы метаданные и тело читали
 * запись одинаково (срез 23c). */
static void git_pack_entry_header(const char *hex, size_t pack_index,
                                  uint64_t offset,
                                  struct kernel_pack_entry *header,
                                  uint64_t *data_end, uint64_t *cursor)
{
    const struct git_pack *pack = &git_packs[pack_index];
    pack_next_header_s_request request;
    uint64_t base_addr;

    if (pack->pack_len < PACK_HEADER_LEN + PACK_TRAILER_LEN)
        git_object_corrupt(hex, "pack file is too small", pack->pack_path);
    if (offset < PACK_HEADER_LEN
        || offset > pack->pack_len - PACK_TRAILER_LEN)
        git_object_corrupt(hex, "pack offset is outside of the pack",
                           pack->pack_path);
    base_addr = (uint64_t)(uintptr_t)pack->pack;
    *data_end = base_addr + pack->pack_len - PACK_TRAILER_LEN;
    memset(header, 0, sizeof(*header));
    request.pack = base_addr;
    request.end = *data_end;
    request.cursor = base_addr + offset;
    request.out = (uint64_t)(uintptr_t)header;
    if (pack_next_header_s(&request) != 0)
        fatal("pack_next_header_s: bad request");
    if (header->ok != 1)
        git_object_corrupt(hex, "bad pack entry header", pack->pack_path);
    *cursor = header->cursor;
}

/* Применить дельту к телу базы. Вместимость результата неизвестна: старт —
 * «размер базы + размер дельты», затем удвоение до успеха; предел —
 * 256 МиБ. Результат — свежий буфер (его забирает запись кэша). */
static unsigned char *git_pack_apply(const struct git_pack *pack,
                                     const char *hex,
                                     const struct git_pobj *base,
                                     const unsigned char *delta,
                                     uint64_t delta_len, uint64_t *out_len)
{
    uint64_t cap = base->size + delta_len + 1;
    unsigned char *buf;
    long got;

    if (cap < GIT_OBJ_MIN_CAP)
        cap = GIT_OBJ_MIN_CAP;
    if (cap > PACK_OBJ_CAP_MAX)
        cap = PACK_OBJ_CAP_MAX;
    /* Срез 36: результат дельты — из арены тел (копирование при росте не
     * нужно: delta_apply на -2 переписывает результат с начала). */
    buf = body_alloc((size_t)cap + 1);
    for (;;) {
        got = delta_apply(base->body, base->size, delta, delta_len, buf,
                          cap);
        if (got >= 0)
            break;
        if (got != -2)
            git_object_corrupt(hex, "delta does not apply to its base",
                               pack->pack_path);
        if (cap >= PACK_OBJ_CAP_MAX)
            git_object_corrupt(hex, "delta result is larger than the 256 MiB "
                               "limit", pack->pack_path);
        cap *= 2;
        if (cap > PACK_OBJ_CAP_MAX)
            cap = PACK_OBJ_CAP_MAX;
        body_free(buf);
        buf = body_alloc((size_t)cap + 1);
    }
    *out_len = (uint64_t)got;
    buf[got] = '\0';
    return buf;
}

/* База дельты по 20 байтам SHA: ищется С НУЛЯ — любой пак (в том числе
 * другой) или свободный файл. 1 — взята, 0 — объекта нет. */
static int git_pack_ref_base(const char *hex, const unsigned char key[20],
                             struct git_pack_mark *stack, unsigned depth,
                             struct git_pobj **out)
{
    size_t pack_index = 0;
    uint64_t offset = 0;
    char name[41];
    struct kernel_idx_entry entry;
    unsigned char *buf = NULL;
    size_t cap = 0;
    struct git_pobj *loose;

    if (git_pack_find_index(key, &pack_index, &offset)) {
        git_pobj_acquire(hex, pack_index, offset, stack, depth, out);
        return 1;
    }
    /* База может лежать свободным файлом: тогда она приезжает собственной
     * записью вне кэша (refs = 1, live = 0) и освобождается в release. */
    name[40] = '\0';
    if (sha_bin_to_hex(key, name) != 1)
        return 0;
    if (!git_object_load(name, 1, &entry, &buf, &cap)) {
        free(buf);
        return 0;
    }
    loose = xmalloc(sizeof(*loose));
    memset(loose, 0, sizeof(*loose));
    loose->pack = (size_t)-1;      /* не пак: кэшу не пара */
    loose->type = (unsigned)entry.type;
    loose->size = entry.size;
    loose->body = buf;
    loose->refs = 1;
    *out = loose;
    return 1;
}

/* Позиция базы дельты по её заголовку записи (срез 23c: вынесено из
 * git_pack_read, чтобы метаданные и тело искали базу одинаково):
 *   1 — база в паке (*base_pack, *base_offset);
 *   2 — в паке её нет, но она может быть свободным файлом (*key заполнен,
 *       имя из 40 hex — в name);
 *   0 — ключ не переводится в hex (невозможно для 20 байт) — базы нет.
 * *cursor — курсор тела дельты (за расстоянием OFS или за 20 байтами SHA). */
static int git_pack_delta_base(const char *hex, size_t pack_index,
                               uint64_t offset, uint64_t data_end,
                               const struct kernel_pack_entry *header,
                               uint64_t *cursor, size_t *base_pack,
                               uint64_t *base_offset, unsigned char key[20],
                               char name[41])
{
    const struct git_pack *pack = &git_packs[pack_index];

    if (header->type == 6) {
        pack_read_ofs_s_request ofs_request;
        struct kernel_pack_ofs ofs;

        memset(&ofs, 0, sizeof(ofs));
        ofs_request.pack = (uint64_t)(uintptr_t)pack->pack;
        ofs_request.end = data_end;
        ofs_request.cursor = *cursor;
        ofs_request.out = (uint64_t)(uintptr_t)&ofs;
        if (pack_read_ofs_s(&ofs_request) != 0)
            fatal("pack_read_ofs_s: bad request");
        if (ofs.ok != 1 || ofs.distance == 0
            || ofs.distance > offset - PACK_HEADER_LEN)
            git_object_corrupt(hex, "OFS_DELTA base offset is out of bound",
                               pack->pack_path);
        *cursor = ofs.cursor;
        *base_pack = pack_index;
        *base_offset = offset - ofs.distance;
        return 1;
    }
    {
        pack_read_ref_delta_s_request ref_request;
        struct kernel_pack_ref ref;
        size_t found_pack = 0;
        uint64_t found_offset = 0;

        memset(&ref, 0, sizeof(ref));
        ref_request.pack = (uint64_t)(uintptr_t)pack->pack;
        ref_request.end = data_end;
        ref_request.cursor = *cursor;
        ref_request.out = (uint64_t)(uintptr_t)&ref;
        if (pack_read_ref_delta_s(&ref_request) != 0)
            fatal("pack_read_ref_delta_s: bad request");
        if (ref.ok != 1)
            git_object_corrupt(hex, "REF_DELTA base name is missing",
                               pack->pack_path);
        memcpy(key, (const void *)(uintptr_t)ref.sha, 20);
        *cursor = ref.cursor;
        if (git_pack_find_index(key, &found_pack, &found_offset)) {
            *base_pack = found_pack;
            *base_offset = found_offset;
            return 1;
        }
        name[40] = 0;
        if (sha_bin_to_hex(key, name) != 1)
            return 0;
        return 2;
    }
}

/* ---------- срез 23c: тип и размер объекта БЕЗ материализации тела --------
 *
 * Командам -t, -s и --batch-check тело не нужно. Тип лежит в заголовке
 * записи (у недельтовой записи) или у КОРНЯ цепочки баз (у дельты), а
 * размер результата дельты — во втором varint её заголовка (первый — размер
 * базы). Поэтому здесь: обход цепочки ТОЛЬКО заголовками записей
 * (pack_next_header_s, pack_read_ofs_s, pack_read_ref_delta_s) и разжатие
 * тела ОДНОЙ дельты — верхней (тело дельты в паках мало: десятки–сотни
 * байт против килобайт полного тела). Базы не разжимаются, дельты не
 * применяются.
 *
 * Чего здесь нет и не было у git: проверки потока инструкций дельты и
 * сверки заявленного размера базы с её настоящим размером — для этого
 * дельту нужно применять, то есть материализовать всю цепочку (git в
 * packed_object_info тоже читает только заголовки). Всё, что относится к
 * структуре пака (границы смещения, тип записи, наличие и адрес базы,
 * глубина 64, циклы), проверяется здесь теми же функциями и с теми же
 * текстами отказов, что и при чтении тела.
 *
 * Кэш (тип, размер) по ключу (пак, смещение): --batch-check спрашивает
 * каждый объект один раз, но -s/-t, обход истории и общие базы цепочек
 * спрашивают повторно. Таблица — открытая адресация, 8192 гнезда; при
 * заполнении новое гнездо занимает первое по своей цепочке (вытеснение без
 * списка: промах кэша стоит одного обхода заголовками и одной дельты).
 */
#define GIT_META_SLOTS (1u << 13)

struct git_meta {
    size_t pack;        /* номер пака */
    uint64_t offset;    /* смещение записи в .pack */
    uint64_t size;      /* длина тела объекта */
    unsigned type;      /* 1 commit, 2 tree, 3 blob, 4 tag */
    int used;           /* 1 — гнездо занято */
};

static struct git_meta git_metas[GIT_META_SLOTS];

static size_t git_meta_hash(size_t pack, uint64_t offset)
{
    uint64_t h = offset * 0x9E3779B97F4A7C15ull;

    h ^= ((uint64_t)pack + 1u) * 0xC2B2AE3D27D4EB4Full;
    h ^= h >> 31;
    h *= 0x9E3779B97F4A7C15ull;
    h ^= h >> 29;
    return (size_t)h & (GIT_META_SLOTS - 1u);
}

/* 1 — в кэше (тип и размер заполнены), 0 — нет. */
static int git_meta_get(size_t pack, uint64_t offset, unsigned *type,
                        uint64_t *size)
{
    size_t slot = git_meta_hash(pack, offset);
    size_t probes;

    for (probes = 0; probes < GIT_META_SLOTS; probes++) {
        const struct git_meta *meta = &git_metas[slot];

        if (!meta->used)
            return 0;
        if (meta->pack == pack && meta->offset == offset) {
            *type = meta->type;
            *size = meta->size;
            return 1;
        }
        slot = (slot + 1) & (GIT_META_SLOTS - 1u);
    }
    return 0;
}

static void git_meta_put(size_t pack, uint64_t offset, unsigned type,
                         uint64_t size)
{
    size_t slot = git_meta_hash(pack, offset);
    size_t probes;

    for (probes = 0; probes < GIT_META_SLOTS; probes++) {
        struct git_meta *meta = &git_metas[slot];

        if (!meta->used || (meta->pack == pack && meta->offset == offset)) {
            meta->used = 1;
            meta->pack = pack;
            meta->offset = offset;
            meta->type = type;
            meta->size = size;
            return;
        }
        slot = (slot + 1) & (GIT_META_SLOTS - 1u);
    }
    /* Таблица полна (объектов больше, чем гнёзд): кладём в первое по цепочке. */
    slot = git_meta_hash(pack, offset);
    git_metas[slot].used = 1;
    git_metas[slot].pack = pack;
    git_metas[slot].offset = offset;
    git_metas[slot].type = type;
    git_metas[slot].size = size;
}

/* Тип КОРНЯ цепочки дельт: идём по базовым ссылкам заголовками, тела не
 * разжимаются. Циклы и глубина — тот же стек, что у чтения тела. */
static unsigned git_pack_chain_type(const char *hex, size_t pack_index,
                                    uint64_t offset,
                                    struct git_pack_mark *stack,
                                    unsigned depth)
{
    for (;;) {
        struct kernel_pack_entry header;
        uint64_t data_end;
        uint64_t cursor;
        unsigned char key[20];
        char name[41];
        size_t base_pack = 0;
        uint64_t base_offset = 0;
        int kind;
        unsigned i;

        /* База, которую уже спрашивали, отвечает типом из кэша метаданных:
         * обход цепочки на этом и заканчивается. */
        {
            unsigned cached_type = 0;
            uint64_t cached_size = 0;

            if (git_meta_get(pack_index, offset, &cached_type, &cached_size))
                return cached_type;
        }
        for (i = 0; i < depth; i++) {
            if (stack[i].pack == pack_index && stack[i].offset == offset)
                git_object_corrupt(hex, "delta loop in the pack",
                                   git_packs[pack_index].pack_path);
        }
        if (depth > PACK_DEPTH_MAX)
            git_object_corrupt(hex, "delta chain is deeper than 64",
                               git_packs[pack_index].pack_path);
        stack[depth].pack = pack_index;
        stack[depth].offset = offset;

        git_pack_entry_header(hex, pack_index, offset, &header, &data_end,
                              &cursor);
        if (header.type >= 1 && header.type <= 4)
            return (unsigned)header.type;
        if (header.type != 6 && header.type != 7)
            git_object_corrupt(hex, "unexpected pack entry type",
                               git_packs[pack_index].pack_path);
        kind = git_pack_delta_base(hex, pack_index, offset, data_end, &header,
                                   &cursor, &base_pack, &base_offset, key,
                                   name);
        if (kind == 1) {
            pack_index = base_pack;
            offset = base_offset;
            depth++;
            continue;
        }
        if (kind == 2) {
            struct kernel_idx_entry entry;
            unsigned char *unused = NULL;
            size_t cap = 0;

            /* База — свободный файл: тип берётся у неё самой. Случай
             * редкий (пак, собранный с базой вне пака), но он был и в
             * срезе 23b. */
            if (!git_object_load(name, 0, &entry, &unused, &cap)) {
                free(unused);
                git_object_corrupt(hex, "REF_DELTA base object is not in the "
                                   "repository",
                                   git_packs[pack_index].pack_path);
            }
            free(unused);
            return (unsigned)entry.type;
        }
        git_object_corrupt(hex, "REF_DELTA base object is not in the "
                           "repository", git_packs[pack_index].pack_path);
    }
}

/* Два varint заголовка дельты (размер базы и размер результата) из НАЧАЛА
 * её тела: разжимается только начало — 32 байта, которых заведомо хватает
 * двум varint (по 10 байт максимум). Так же считает размер и git
 * (get_size_from_delta с буфером в 20 байт).
 *
 * Срез 25b: начало тела разжимает обёртка ядра inflate_head_s — она отдаёт
 * ФАКТИЧЕСКИ дописанное («дописано» = inf_out минус начало буфера), поэтому
 * предзаполнение буфера байтом 0x80 (приём среза 23c) больше не нужно:
 * недописанный хвост отсекается числом, а не хитростью формата, и разбор
 * идёт ровно по `written` байтам. Varint разбирает delta_varint_s — одна
 * копия логики в ядре (delta_varint_at), своя копия mg_delta_varint удалена.
 *
 * Если поток короче нужного (тело дельты больше 32 байт и её заголовок
 * кончается за пределами префикса — редкий случай), тело дельты разжимается
 * целиком, как в срезе 23b, и разбор повторяется. Отказы и их тексты —
 * прежние: граница записи, ошибка формата zlib (код 128) и «дельта не
 * ложится на базу». */
#define PACK_DELTA_HDR_CAP 32u

static void git_pack_delta_sizes(const struct git_pack *pack,
                                 uint64_t data_end, uint64_t cursor,
                                 uint64_t delta_len, const char *hex,
                                 uint64_t *base_size, uint64_t *result_size)
{
    unsigned char head[PACK_DELTA_HDR_CAP];
    inflate_head_s_request request;
    struct kernel_inflate_head result;
    delta_varint_s_request step;
    struct kernel_delta_varint number;

    /* ГРАБЛИ 23a: у ядра пака нет, границу записи проверяет драйвер — тот
     * же отказ, что pack_inflate_entry_s давал кодом -3. */
    if (cursor > data_end)
        git_object_corrupt(hex, "pack entry starts after the end of data",
                           pack->pack_path);
    memset(&result, 0, sizeof(result));
    request.stream = cursor;             /* первый байт сжатого потока */
    request.len = data_end - cursor;     /* до границы записи */
    request.out = (uint64_t)(uintptr_t)head;
    request.need = (uint64_t)PACK_DELTA_HDR_CAP;
    request.result = (uint64_t)(uintptr_t)&result;
    if (inflate_head_s(&request) != 0)
        fatal("inflate_head_s: bad request");
    if (result.code == -1) {
        fprintf(stderr, "fatal: object %s: inflate: data stream error "
                "(inf_err = %ld): %s\n", hex, (long)result.inf_err,
                pack->pack_path);
        exit(128);
    }
    /* code >= 0 — тело кончилось внутри префикса; -2 — в 32 байта не влезло.
     * В обоих случаях разбираем ровно `written` байт: остальное в буфере не
     * дописано и в разбор не попадает. */
    memset(&step, 0, sizeof(step));
    step.data = (uint64_t)(uintptr_t)head;
    step.len = result.written;
    step.cursor = 0;
    step.out = (uint64_t)(uintptr_t)&number;
    memset(&number, 0, sizeof(number));
    if (delta_varint_s(&step) != 0)
        fatal("delta_varint_s: bad request");
    if (number.ok == 1) {
        *base_size = number.value;
        step.cursor = number.cursor;
        memset(&number, 0, sizeof(number));
        if (delta_varint_s(&step) != 0)
            fatal("delta_varint_s: bad request");
        if (number.ok == 1) {
            *result_size = number.value;
            return;
        }
    }
    {
        unsigned char *raw = body_alloc((size_t)delta_len + 1);
        int have_base;

        git_pack_inflate(pack, data_end, cursor, raw, delta_len, hex);
        step.data = (uint64_t)(uintptr_t)raw;
        step.len = delta_len;
        step.cursor = 0;
        memset(&number, 0, sizeof(number));
        if (delta_varint_s(&step) != 0)
            fatal("delta_varint_s: bad request");
        have_base = number.ok == 1;
        if (have_base) {
            *base_size = number.value;
            step.cursor = number.cursor;
            memset(&number, 0, sizeof(number));
            if (delta_varint_s(&step) != 0)
                fatal("delta_varint_s: bad request");
        }
        if (!have_base || number.ok != 1)
            git_object_corrupt(hex, "delta does not apply to its base",
                               pack->pack_path);
        *result_size = number.value;
        body_free(raw);
    }
}

/* Тип и размер объекта (пак, смещение) без материализации тела. */
static void git_pack_meta(const char *hex, size_t pack_index, uint64_t offset,
                          unsigned *type, uint64_t *size)
{
    struct kernel_pack_entry header;
    uint64_t data_end;
    uint64_t cursor;

    if (git_meta_get(pack_index, offset, type, size))
        return;
    git_pack_entry_header(hex, pack_index, offset, &header, &data_end, &cursor);
    if (header.type >= 1 && header.type <= 4) {
        /* Не дельта: тип и размер — из заголовка записи, тела не трогаем. */
        if (header.size > PACK_OBJ_CAP_MAX)
            git_object_corrupt(hex, "inflated object is larger than the "
                               "256 MiB limit",
                               git_packs[pack_index].pack_path);
        *type = (unsigned)header.type;
        *size = header.size;
    } else {
        unsigned char key[20];
        char name[41];
        size_t base_pack = 0;
        uint64_t base_offset = 0;
        uint64_t base_size = 0;
        uint64_t result_size = 0;
        struct git_pack_mark marks[PACK_DEPTH_MAX + 2];

        if (header.type != 6 && header.type != 7)
            git_object_corrupt(hex, "unexpected pack entry type",
                               git_packs[pack_index].pack_path);
        if (header.size > PACK_OBJ_CAP_MAX)
            git_object_corrupt(hex, "delta is larger than the 256 MiB limit",
                               git_packs[pack_index].pack_path);
        (void)git_pack_delta_base(hex, pack_index, offset, data_end, &header,
                                  &cursor, &base_pack, &base_offset, key,
                                  name);
        /* Тело дельты — единственное, что здесь разжимается, и только его
         * начало: из него нужны два varint (размер базы и размер результата). */
        git_pack_delta_sizes(&git_packs[pack_index], data_end, cursor,
                             header.size, hex, &base_size, &result_size);
        memset(marks, 0, sizeof(marks));
        *type = git_pack_chain_type(hex, pack_index, offset, marks, 0);
        *size = result_size;
    }
    git_meta_put(pack_index, offset, *type, *size);
}

/* Прочитать объект по (пак, смещение) целиком: заголовок записи, разжатие,
 * цепочку дельт. Возвращает запись без читателей (refs = 0). */
static struct git_pobj *git_pack_read(const char *hex, size_t pack_index,
                                      uint64_t offset,
                                      struct git_pack_mark *stack,
                                      unsigned depth)
{
    const struct git_pack *pack = &git_packs[pack_index];
    uint64_t data_end;
    struct kernel_pack_entry header;
    uint64_t cursor;
    struct git_pobj *obj;
    unsigned char *raw;
    uint64_t delta_len;
    unsigned i;

    for (i = 0; i < depth; i++) {
        if (stack[i].pack == pack_index && stack[i].offset == offset)
            git_object_corrupt(hex, "delta loop in the pack",
                               pack->pack_path);
    }
    if (depth > PACK_DEPTH_MAX)
        git_object_corrupt(hex, "delta chain is deeper than 64",
                           pack->pack_path);
    stack[depth].pack = pack_index;
    stack[depth].offset = offset;

    /* ГРАБЛИ 23a: смещение из .idx проверяется «внутри пака» здесь. */
    git_pack_entry_header(hex, pack_index, offset, &header, &data_end, &cursor);
    obj = xmalloc(sizeof(*obj));
    memset(obj, 0, sizeof(*obj));
    obj->pack = pack_index;
    obj->offset = offset;

    if (header.type >= 1 && header.type <= 4) {
        /* Полное тело: размер известен из заголовка, вместимость — он. */
        if (header.size > PACK_OBJ_CAP_MAX)
            git_object_corrupt(hex, "inflated object is larger than the "
                               "256 MiB limit", pack->pack_path);
        raw = body_alloc((size_t)header.size + 1);
        git_pack_inflate(pack, data_end, cursor, raw, header.size, hex);
        raw[header.size] = '\0';
        obj->type = (unsigned)header.type;
        obj->size = header.size;
        obj->body = raw;
        obj->arena = 1;
        return obj;
    }
    if (header.type != 6 && header.type != 7)
        git_object_corrupt(hex, "unexpected pack entry type",
                           pack->pack_path);

    /* Дельты: сначала база (в стек, чтобы цикл поймать), затем тело дельты. */
    {
        struct git_pobj *base = NULL;
        unsigned char key[20];
        char name[41];
        size_t base_pack = pack_index;
        uint64_t base_offset = offset;
        int kind;

        kind = git_pack_delta_base(hex, pack_index, offset, data_end, &header,
                                   &cursor, &base_pack, &base_offset, key,
                                   name);
        name[40] = '\0';
        if (kind == 1) {
            git_pobj_acquire(hex, base_pack, base_offset, stack, depth + 1,
                             &base);
        } else if (!git_pack_ref_base(hex, key, stack, depth + 1, &base)) {
            git_object_corrupt(hex, "REF_DELTA base object is not in the "
                               "repository", pack->pack_path);
        }
        if (header.size > PACK_OBJ_CAP_MAX)
            git_object_corrupt(hex, "delta is larger than the 256 MiB limit",
                               pack->pack_path);
        delta_len = header.size;
        raw = body_alloc((size_t)delta_len + 1);
        git_pack_inflate(pack, data_end, cursor, raw, delta_len, hex);
        obj->type = base->type;
        obj->body = git_pack_apply(pack, hex, base, raw, delta_len,
                                   &obj->size);
        obj->arena = 1;
        body_free(raw);
        git_pobj_release(base);
        return obj;
    }
}

/* Взять объект по (пак, смещение): сначала кэш, иначе чтение с цепочкой
 * дельт. Запись приходит с ++refs — её обязательно вернуть release. */
static void git_pobj_acquire(const char *hex, size_t pack_index,
                             uint64_t offset, struct git_pack_mark *stack,
                             unsigned depth, struct git_pobj **out)
{
    size_t slot;
    struct git_pobj *fresh;

    /* Таблицы кэша заводятся при первом обращении (срез 34: они с кучи). */
    pack_cache_ensure();
    /* Индекс по ключу (пак, смещение) — срез 23c: раньше здесь был проход
     * по всем 512 гнёздам. */
    slot = git_pobj_find_slot(pack_index, offset);
    if (slot < git_pobj_slot_count) {
        struct git_pobj *obj = git_pobj_slots[slot];

        obj->tick = ++git_pobj_tick;
        obj->refs++;
        git_pobj_lru_touch(slot);       /* срез 36: порядок вытеснения — нитями */
        *out = obj;
        return;
    }
    fresh = git_pack_read(hex, pack_index, offset, stack, depth);
    fresh->refs = 1;
    fresh->tick = ++git_pobj_tick;
    if (!git_pobj_insert(fresh)) {
        /* не поместилась: освободит последний release */
    }
    *out = fresh;
}

/* Объект из паков: поиск по всем .idx, тип и размер.
 * 0 — объекта нет ни в одном паке (это НЕ отказ).
 *
 * Срез 23c: при want_body = 0 (это -t, -s, -e и --batch-check) тело НЕ
 * собирается — тип и размер берутся из заголовков (git_pack_meta), дельты не
 * применяются. Тело читается только тем формам, которым оно и нужно (-p,
 * <тип>, --batch, обход истории). */
static int git_packed_load(const char *hex, int want_body,
                           struct kernel_idx_entry *entry,
                           unsigned char **buf, size_t *cap)
{
    char name[41];
    unsigned char key[20];
    size_t pack_index = 0;
    uint64_t offset = 0;
    struct git_pack_mark marks[PACK_DEPTH_MAX + 2];
    struct git_pobj *obj = NULL;
    unsigned type = 0;
    uint64_t size = 0;

    if (!git_hex_ok(hex, name))
        return 0;
    if (sha_hex_to_bin(name, key) != 1)
        return 0;
    if (!git_pack_find_index(key, &pack_index, &offset))
        return 0;
    if (!want_body) {
        git_pack_meta(name, pack_index, offset, &type, &size);
        entry->found = 1;
        entry->type = type;
        entry->size = size;
        entry->offset = 0;      /* смещение в objects.bin — только у своего */
        return 1;
    }
    memset(marks, 0, sizeof(marks));
    git_pobj_acquire(name, pack_index, offset, marks, 0, &obj);
    entry->found = 1;
    entry->type = obj->type;
    entry->size = obj->size;
    entry->offset = 0;          /* смещение в objects.bin — только у своего */
    if (*cap < (size_t)obj->size + 1) {
        *cap = (size_t)obj->size + 1;
        *buf = xrealloc(*buf, *cap);
    }
    if (obj->size > 0)
        memcpy(*buf, obj->body, (size_t)obj->size);
    (*buf)[obj->size] = '\0';
    git_pobj_release(obj);
    return 1;
}

/* Тело упакованного объекта ССЫЛКОЙ: тело остаётся во владении кэша (refs
 * держит запись от вытеснения), копии нет — срез 23c, форма -p и <тип>.
 * 1 — тело есть (*body, *len, *pin — вернуть git_pobj_release), 0 — объекта
 * в паках нет. */
static int git_packed_body_ref(const char *hex, const unsigned char **body,
                               uint64_t *len, struct git_pobj **pin)
{
    char name[41];
    unsigned char key[20];
    size_t pack_index = 0;
    uint64_t offset = 0;
    struct git_pack_mark marks[PACK_DEPTH_MAX + 2];
    struct git_pobj *obj = NULL;

    if (!git_hex_ok(hex, name))
        return 0;
    if (sha_hex_to_bin(name, key) != 1)
        return 0;
    if (!git_pack_find_index(key, &pack_index, &offset))
        return 0;
    memset(marks, 0, sizeof(marks));
    git_pobj_acquire(name, pack_index, offset, marks, 0, &obj);
    *body = obj->body;
    *len = obj->size;
    *pin = obj;
    return 1;
}
/* Тип и размер свободного объекта БЕЗ разжатия тела и БЕЗ сверки SHA-1 —
 * ровно как git в loose_object_info (unpack_loose_header): читаются первые
 * 4 КиБ файла, разжимается только заголовок «<тип> <размер>\0».
 *
 * Поведение при порче — как у git 2.53.0 (пробы build/23d_probe_git_corrupt.log,
 * build/23d_probe_git_forms.log): печатается диагностика «error: …», а отказ
 * печатает сама ФОРМА (у -t/-s «fatal: git cat-file: could not get object
 * info», у --batch/--batch-check «<вход> missing», у -p «Not a valid object
 * name»). Поэтому функция возвращает 0 («объекта нет»), а не выходит. Тексты:
 *   * пустой файл — «error: object file <путь> is empty» — дословно git;
 *   * битый поток — «error: unable to unpack <sha> header» — дословно git;
 *     строку перед ней у git даёт zlib («error: inflate: data stream error
 *     (invalid distance too far back)»), у ядра сообщения zlib нет — есть
 *     код inf_err, он и печатается в скобках (названо в отчёте среза);
 *   * заголовок не разобрался (тип вне 1..4, размер не по формату) — те же
 *     две строки, что у битого потока.
 *
 * 1 — тип и размер в entry (тело НЕ читалось), 0 — объекта нет (диагностика
 * уже напечатана). */
static int loose_meta(const char *hex, const char *path, uint64_t file_len,
                      struct kernel_idx_entry *entry)
{
    /* Вход — первые 4 КиБ файла; вывод — окно из лестницы ниже. Буферы
     * статические: функция не рекурсивна, а 64 КиБ на стеке — лишний риск. */
    static unsigned char head[LOOSE_HEAD_BYTES];
    static unsigned char raw[LOOSE_HEAD_CAP_BIG];
    static const uint64_t caps[3] = {
        LOOSE_HEAD_CAP_SMALL, LOOSE_HEAD_CAP_MID, LOOSE_HEAD_CAP_BIG
    };
    size_t want;
    size_t got = 0;
    uint64_t cap;
    uint64_t len;
    uint64_t at;
    uint64_t digits_at;
    uint64_t size;
    unsigned step;
    int fd;

    if (file_len == 0) {
        fprintf(stderr, "error: object file %s is empty\n",
                git_msg_path(path));
        return 0;
    }
    fd = open(path, O_RDONLY);
    if (fd < 0)
        return 0;               /* файл исчез — объекта нет, как у git */
    want = file_len < (uint64_t)sizeof(head) ? (size_t)file_len : sizeof(head);
    if (want > sizeof(head))
        want = sizeof(head);    /* кламп: компилятор видит границу буфера */
    while (got < want) {
        ssize_t n = pread(fd, head + got, want - got, (off_t)got);

        if (n < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (n == 0)
            break;
        got += (size_t)n;
        if (got > want)
            got = want;    /* pread не отдаёт больше запрошенного; кламп — для компилятора */
    }
    close(fd);
    if (got == 0) {
        fprintf(stderr, "error: object file %s is empty\n",
                git_msg_path(path));
        return 0;
    }
    for (step = 0; step < 3; step++) {
        inflate_lim_s_request request;
        struct kernel_inflate_result result;
        obj_parse_header_s_request parse;
        struct kernel_obj_header header;
        int parsed = 0;

        cap = caps[step];
        /* Хвост окна — 0xFF: недописанный байт не может оказаться ни нулём,
         * ни цифрой, поэтому разбор не «прочитает» мусор, а не сойдётся. */
        memset(raw, 0xFF, (size_t)cap);
        memset(&result, 0, sizeof(result));
        request.stream = (uint64_t)(uintptr_t)head;
        request.len = got;
        request.out = (uint64_t)(uintptr_t)raw;
        request.cap = cap;
        request.result = (uint64_t)(uintptr_t)&result;
        if (inflate_lim_s(&request) != 0)
            fatal("inflate_lim_s: bad request");
        if (result.code >= 0) {
            len = (uint64_t)result.code;
        } else if (result.code == -2 || result.inf_err == 4) {
            /* -2 — вывод не влез в окно (заголовок короткий, дальше тело);
             * inf_err 4 — вход исчерпан: сжатый файл обрезан, но заголовок в
             * нём уже дописан, и git такой объект читает (build/23d_probe_
             * window.log: обрезанное тело → код 0). В обоих случаях разбираем
             * префикс; недописанные байты остались 0xFF и заголовком не
             * станут — ядро вернёт тип 0. */
            len = cap;
        } else {
            /* Настоящая порча потока: у git это «error: inflate: data stream
             * error (<сообщение zlib>)» + «unable to unpack <sha> header».
             * Сообщения zlib у ядра нет — печатаем его код inf_err. */
            fprintf(stderr, "error: inflate: data stream error "
                    "(inf_err = %ld)\n", (long)result.inf_err);
            fprintf(stderr, "error: unable to unpack %s header\n", hex);
            return 0;
        }
        memset(&header, 0, sizeof(header));
        parse.data = (uint64_t)(uintptr_t)raw;
        parse.len = len;
        parse.out = (uint64_t)(uintptr_t)&header;
        if (obj_parse_header_s(&parse) != 0)
            fatal("obj_parse_header_s: bad request");
        /* Формат «<тип> <размер>\0» (размер десятичный, без ведущих нулей и
         * знака) проверяет ядро: тип 1..4 и смещение тела за нулём. Здесь
         * только перевод цифр в число — такой обёртки в ядре нет (нужна
         * obj_header_size_s, контракт — в отчёте среза 23d). */
        if (header.type >= 1 && header.type <= 4 && header.offset >= 3
            && header.offset <= len) {
            digits_at = len;
            for (at = 0; at + 1 < header.offset; at++) {
                if (raw[at] == ' ') {
                    digits_at = at + 1;
                    break;
                }
            }
            if (digits_at < header.offset - 1) {
                size = 0;
                parsed = 1;
                for (at = digits_at; at + 1 < header.offset; at++) {
                    if (size > (UINT64_MAX - 9) / 10) {
                        parsed = 0;
                        break;
                    }
                    size = size * 10 + (uint64_t)(raw[at] - '0');
                }
            }
        }
        if (parsed) {
            entry->found = 1;
            entry->type = header.type;
            entry->size = size;
            entry->offset = 0;  /* смещение в objects.bin — только у своего */
            return 1;
        }
        /* Заголовок не собрался из этого окна: у ядра блок «как есть» и
         * совпадение пишутся целиком — пробуем окно больше. */
    }
    fprintf(stderr, "error: unable to unpack %s header\n", hex);
    return 0;
}

/* Разжать и проверить свободный объект по имени: 1 — прочитан (тип и длина
 * тела в entry, тело — в *buf, если want_body); 0 — файла объекта нет (это
 * НЕ отказ: вызывающий решает, что делать). Битый zlib, битый заголовок, не
 * влезшее в предел тело и расхождение SHA-1 — отказ 128 прямо здесь.
 *
 * Срез 23d: при want_body = 0 (это -t, -s, -e, --batch-check и любые
 * внутренние проверки типа/наличия) тело НЕ разжимается и SHA-1 НЕ
 * сверяется — как у git (loose_meta читает только заголовок). Полное
 * разжатие и сверка SHA-1 остались там, где нужно тело (-p, --batch,
 * <тип> <объект>): это НАША строгость, git её не делает, и стенд 25
 * проверяет её именно на -p. */
static int git_object_load(const char *hex, int want_body,
                           struct kernel_idx_entry *entry,
                           unsigned char **buf, size_t *cap)
{
    char name[41];
    char *path;
    struct stat st;
    unsigned char *file;
    unsigned char *out;
    uint64_t file_len = 0;
    uint64_t capacity;
    uint64_t total = 0;
    uint64_t body_len;
    obj_parse_header_s_request header_request;
    struct kernel_obj_header header;
    object_sha_request sha_request;
    unsigned char digest[20];
    char computed[41];

    if (!git_hex_ok(hex, name))
        return 0;               /* не 40 hex — файла объекта быть не может */
    /* Срез 23c: перепись свободных объектов (objects_open → git_objects_scan)
     * уже знает, что их нет вовсе — тогда stat по каждому объекту чистая
     * потеря времени (741 stat = 1,2 мс в замере --batch-check). Признак
     * надёжен только у готовой переписи; в смешанном репозитории (свободные
     * объекты есть) всё идёт прежним путём. */
    if (!git_loose_possible())
        return git_packed_load(hex, want_body, entry, buf, cap);
    path = git_object_path(name);
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        free(path);
        /* Срез 23b: свободного файла нет — объект может лежать в паке. */
        return git_packed_load(hex, want_body, entry, buf, cap);
    }
    if (!want_body) {
        /* Срез 23d: только заголовок, как git. Порча объекта — диагностика
         * git + «объекта нет» для формы (см. loose_meta); в пак не идём:
         * свободный файл — это и есть объект (порядок «свободный → паки»). */
        int ok;

        memset(entry, 0, sizeof(*entry));
        ok = loose_meta(name, path, (uint64_t)st.st_size, entry);
        free(path);
        return ok;
    }
    memset(entry, 0, sizeof(*entry));
    if (git_cache_ready && strcmp(name, git_cache_hex) == 0) {
        entry->found = 1;
        entry->type = git_cache_type;
        entry->size = git_cache_size;
        if (want_body) {
            if (*cap < (size_t)git_cache_size + 1) {
                *cap = (size_t)git_cache_size + 1;
                *buf = xrealloc(*buf, *cap);
            }
            if (git_cache_size > 0)
                memcpy(*buf, git_cache_body, (size_t)git_cache_size);
            (*buf)[git_cache_size] = '\0';
        }
        free(path);
        return 1;
    }
    file = read_path(path, &file_len);
    if (file_len == 0)
        git_object_corrupt(name, "object file is empty", path);
    capacity = file_len * 4;
    if (capacity < GIT_OBJ_MIN_CAP)
        capacity = GIT_OBJ_MIN_CAP;
    if (capacity > GIT_OBJ_CAP_MAX)
        capacity = GIT_OBJ_CAP_MAX;
    out = xmalloc((size_t)capacity + 1);
    for (;;) {
        inflate_lim_s_request request;
        struct kernel_inflate_result result;

        memset(&result, 0, sizeof(result));
        request.stream = (uint64_t)(uintptr_t)file;
        request.len = file_len;
        request.out = (uint64_t)(uintptr_t)out;
        request.cap = capacity;
        request.result = (uint64_t)(uintptr_t)&result;
        if (inflate_lim_s(&request) != 0)
            fatal("inflate_lim_s: bad request");
        if (result.code >= 0) {
            total = (uint64_t)result.code;
            break;
        }
        if (result.code == -1) {
            fprintf(stderr, "fatal: object %s: inflate: data stream error "
                    "(inf_err = %ld): %s\n", name, (long)result.inf_err,
                    path);
            exit(128);
        }
        /* -2: вывод не влез во вместимость — удваиваем (предел — защита от
         * бомб: длина из заголовка сжатого потока может быть любой). */
        if (capacity >= GIT_OBJ_CAP_MAX)
            git_object_corrupt(name, "inflated object is larger than the "
                               "256 MiB limit", path);
        capacity *= 2;
        if (capacity > GIT_OBJ_CAP_MAX)
            capacity = GIT_OBJ_CAP_MAX;
        out = xrealloc(out, (size_t)capacity + 1);
    }
    free(file);
    header_request.data = (uint64_t)(uintptr_t)out;
    header_request.len = total;
    header_request.out = (uint64_t)(uintptr_t)&header;
    if (obj_parse_header_s(&header_request) != 0)
        fatal("obj_parse_header_s: bad request");
    if (header.type < 1 || header.type > 4 || header.offset > total) {
        fprintf(stderr, "fatal: object %s: invalid object type or header "
                "in the zlib stream: %s\n", name, path);
        exit(128);
    }
    body_len = total - header.offset;
    sha_request.type = header.type;
    sha_request.body = (uint64_t)(uintptr_t)(out + header.offset);
    sha_request.len = body_len;
    sha_request.out = (uint64_t)(uintptr_t)digest;
    if (object_sha(&sha_request) != 1)
        fatal("object_sha failed (type %" PRIu64 ")", header.type);
    computed[40] = '\0';
    if (sha_bin_to_hex(digest, computed) != 1)
        fatal("sha_bin_to_hex failed");
    if (memcmp(computed, name, 40) != 0)
        git_object_hash_mismatch(computed, path);
    entry->found = 1;
    entry->type = header.type;
    entry->size = body_len;
    entry->offset = 0;          /* смещение в objects.bin — только у своего */
    memcpy(git_cache_hex, name, sizeof(git_cache_hex));
    git_cache_ready = 1;
    git_cache_type = header.type;
    git_cache_size = body_len;
    git_cache_body = xrealloc(git_cache_body, (size_t)body_len + 1);
    if (body_len > 0)
        memcpy(git_cache_body, out + header.offset, (size_t)body_len);
    if (want_body) {
        if (*cap < (size_t)body_len + 1) {
            *cap = (size_t)body_len + 1;
            *buf = xrealloc(*buf, *cap);
        }
        if (body_len > 0)
            memcpy(*buf, out + header.offset, (size_t)body_len);
        (*buf)[body_len] = '\0';
    }
    free(out);
    free(path);
    return 1;
}

/* Есть ли объект: как has_object_file у git — свободный файл ЕСТЬ или объект
 * лежит в паке. Тело и заголовок не читаются вовсе, SHA-1 не сверяется:
 * git для cat-file -e на испорченном, но существующем объекте отвечает 0
 * (проба build/23d_probe_git_forms.log), и мы теперь так же. */
static int git_object_exists(const char *hex)
{
    char name[41];
    unsigned char key[20];
    size_t pack_index = 0;
    uint64_t offset = 0;
    char *path;
    struct stat st;
    int exists;

    if (!git_hex_ok(hex, name))
        return 0;
    if (git_loose_possible()) {
        path = git_object_path(name);
        exists = stat(path, &st) == 0 && S_ISREG(st.st_mode);
        free(path);
        if (exists)
            return 1;
    }
    if (sha_hex_to_bin(name, key) != 1)
        return 0;
    return git_pack_find_index(key, &pack_index, &offset);
}

/* Тип и размер свободного объекта — это store_lookup на git-бэкенде. */
static void git_store_lookup(const char *hex, struct kernel_idx_entry *entry)
{
    unsigned char *unused = NULL;
    size_t cap = 0;

    if (!git_object_load(hex, 0, entry, &unused, &cap)) {
        free(unused);
        memset(entry, 0, sizeof(*entry));
    }
}

/* Тело свободного объекта — это store_body на git-бэкенде. */
static uint64_t git_store_body(const char *hex, unsigned char **buf,
                               size_t *cap)
{
    struct kernel_idx_entry entry;

    if (!git_object_load(hex, 1, &entry, buf, cap))
        fatal("cannot read object %s: no such object", hex);
    return entry.size;
}

static int git_key_cmp(const void *left, const void *right)
{
    return memcmp(left, right, 20);
}

static int git_loose_seen = -1;   /* -1 не смотрели, 0 — каталогов xx нет, 1 — есть */

/* Возможны ли свободные объекты: есть ли в objects/ хоть один каталог xx.
 * Один readdir против переписи 248 каталогов. У полностью упакованного
 * репозитория таких каталогов нет (git оставляет objects/pack и
 * objects/info), поэтому отсутствие xx доказывает, что stat по пути
 * objects/<xx>/<38 hex> обречён, и его можно не делать (срез 23c). */
static int git_loose_possible(void)
{
    DIR *dir;
    struct dirent *entry;
    char prefix[3];
    int possible = 1;      /* не смогли посмотреть — считаем, что возможны */

    if (git_loose_seen >= 0)
        return git_loose_seen;
    dir = opendir(git_objects_root());
    if (dir != NULL) {
        possible = 0;
        while ((entry = readdir(dir)) != NULL) {
            if (strlen(entry->d_name) == 2 && git_hex2(entry->d_name, prefix)) {
                possible = 1;
                break;
            }
        }
        closedir(dir);
    }
    git_loose_seen = possible;
    return possible;
}

/* Перепись свободных объектов: SHA по 20 байт, по возрастанию (короткие
 * имена файлов и каталоги info/, pack/ пропускаются). Нужна сокращениям SHA
 * (уникальность), диагностике неоднозначного префикса и размеру таблиц
 * обхода истории. */
static void git_objects_scan(void)
{
    const char *root;
    DIR *top;
    struct dirent *sub;
    size_t capacity = 0;

    if (git_keys_ready)
        return;
    root = git_objects_root();
    top = opendir(root);
    if (top == NULL) {
        git_keys_ready = 1;
        return;
    }
    while ((sub = readdir(top)) != NULL) {
        char *subpath;
        DIR *dir;
        struct dirent *file;
        char prefix[3];

        if (strlen(sub->d_name) != 2 || !git_hex2(sub->d_name, prefix))
            continue;       /* не каталог objects/<xx> */
        subpath = join_path(root, sub->d_name);
        dir = opendir(subpath);
        if (dir == NULL) {
            free(subpath);
            continue;
        }
        while ((file = readdir(dir)) != NULL) {
            char hex[41];
            unsigned char bin[20];

            if (strlen(file->d_name) != 38)
                continue;
            hex[0] = prefix[0];
            hex[1] = prefix[1];
            memcpy(hex + 2, file->d_name, 39);   /* 38 hex и нуль */
            if (!git_hex_ok(hex, hex))
                continue;
            if (sha_hex_to_bin(hex, bin) != 1)
                continue;
            if (git_keys_count == capacity) {
                capacity = capacity > 0 ? capacity * 2 : 64;
                git_keys = xrealloc(git_keys, capacity * 20);
            }
            memcpy(git_keys + 20 * git_keys_count, bin, 20);
            git_keys_count++;
        }
        closedir(dir);
        free(subpath);
    }
    closedir(top);
    if (git_keys_count > 1)
        if (git_keys_count > 1)          /* qsort(NULL, 0) — UB по стандарту */
            qsort(git_keys, git_keys_count, 20, git_key_cmp);
    git_keys_ready = 1;
}

/* ---- срез 24b: сокращённый SHA на упакованном .git ---------------------
 *
 * Кандидаты по префиксу — свободные объекты (перепись objects/<xx>, уже
 * отсортированная) ПЛЮС объекты ВСЕХ паков: диапазон имён в .idx находит ядро
 * (odb_gitidx_prefix_range_s — срез 24a), а сами имена по 20 байт лежат в
 * .idx по смещению 8 + 1024 + 20*номер. Ничего не материализуется: в буфер
 * попадают только совпадения, поэтому на большом репозитории цена одного
 * сокращения — два двоичных поиска в .idx, а не 20 байт на каждый объект.
 *
 * Правило длины — как у git 2.53.0 (пробы build/minigit-12_probe_b.log и
 * build/minigit-12_probe_c.log на 733 упакованных объектах): старт
 * max((msb(n)+1+3)/4, 7), удлинение до первого однозначного префикса
 * (LCP+1), потолок 40; n — свободные плюс fanout[255] всех .idx. Явная
 * длина --short=N у git тоже УДЛИНЯЕТСЯ при неоднозначности (--short=7 у пары
 * с общим префиксом в 7 hex даёт 8), а у отсутствующего 40 hex остаётся
 * ровно запрошенной (кандидатов ноль). */

/* Число имён в .idx версии 2 (fanout[255]); 0 — .idx не той версии (v1 у
 * мини-гита не поддержан — откажет сам поиск). */
static uint64_t git_idx_names(const struct git_pack *pack)
{
    const unsigned char *idx = pack->idx;
    const unsigned char *fan;

    if (idx == NULL || pack->idx_len < 8 + 1024 + 40)
        return 0;
    if (idx[0] != 0xFF || idx[1] != 't' || idx[2] != 'O' || idx[3] != 'c')
        return 0;
    if (idx[4] != 0 || idx[5] != 0 || idx[6] != 0 || idx[7] != 2)
        return 0;
    fan = idx + 8 + 255 * 4;
    return ((uint64_t)fan[0] << 24) | ((uint64_t)fan[1] << 16)
           | ((uint64_t)fan[2] << 8) | (uint64_t)fan[3];
}

/* Число объектов .git для правила длины: свободные (если каталоги xx есть)
 * плюс объекты всех паков. */
static uint64_t git_abbrev_objects(void)
{
    uint64_t total = 0;
    size_t i;

    git_packs_scan();
    if (git_loose_possible()) {
        git_objects_scan();
        total = (uint64_t)git_keys_count;
    }
    for (i = 0; i < git_packs_count; i++)
        total += git_idx_names(&git_packs[i]);
    return total;
}

/* Префикс из одних hex-символов (строчные и заглавные)? */
static int git_hex_prefix_ok(const char *prefix, size_t len)
{
    size_t i;

    for (i = 0; i < len; i++) {
        char c = prefix[i];

        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')
              || (c >= 'A' && c <= 'F')))
            return 0;
    }
    return 1;
}

/* Сравнение 20-байтного ключа с hex-префиксом: -1 — ключ меньше, 0 — ключ
 * начинается с префикса, 1 — больше. Нечётная длина сравнивает старший
 * ниббл последнего байта. Вызывается только для hex-префикса. */
static int git_prefix_cmp(const unsigned char *key, const char *prefix,
                          size_t len)
{
    size_t i;

    for (i = 0; i < len; i++) {
        char c = prefix[i];
        unsigned char want;
        unsigned char have;

        if (c >= '0' && c <= '9')
            want = (unsigned char)(c - '0');
        else if (c >= 'a' && c <= 'f')
            want = (unsigned char)(c - 'a' + 10);
        else
            want = (unsigned char)(c - 'A' + 10);
        have = (i & 1) ? (unsigned char)(key[i >> 1] & 0x0F)
                       : (unsigned char)((key[i >> 1] >> 4) & 0x0F);
        if (want > have)
            return -1;              /* ниббл префикса больше — ключ меньше */
        if (want < have)
            return 1;               /* ключ больше префикса */
    }
    return 0;
}

/* Все объекты .git, начинающиеся с префикса: по 20 байт, по возрастанию, без
 * повторов (объект бывает и свободным, и упакованным — это один объект).
 * Возврат: число совпадений; -1 — .idx не годятся (отказ 128 с путём, как у
 * git_pack_find_index: у ядра пути файла нет). Буфер отдаётся вызывающему. */
static long git_prefix_collect(const char *prefix, size_t prefix_len,
                               unsigned char **keys_out)
{
    unsigned char *keys = NULL;
    size_t count = 0;
    size_t capacity = 0;
    size_t i;

    *keys_out = NULL;
    if (prefix_len < 4 || prefix_len > 40
        || !git_hex_prefix_ok(prefix, prefix_len))
        return 0;
    if (git_loose_possible()) {
        size_t lo = 0;
        size_t hi;

        git_objects_scan();
        hi = git_keys_count;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;

            if (git_prefix_cmp(git_keys + mid * 20, prefix, prefix_len) < 0)
                lo = mid + 1;
            else
                hi = mid;
        }
        for (; lo < git_keys_count; lo++) {
            if (git_prefix_cmp(git_keys + lo * 20, prefix, prefix_len) != 0)
                break;
            if (count == capacity) {
                capacity = capacity > 0 ? capacity * 2 : 8;
                keys = xrealloc(keys, capacity * 20);
            }
            memcpy(keys + count * 20, git_keys + lo * 20, 20);
            count++;
        }
    }
    git_packs_scan();
    for (i = 0; i < git_packs_count; i++) {
        odb_gitidx_prefix_range_s_request request;
        struct kernel_gitidx_range range;
        uint64_t j;

        memset(&range, 0, sizeof(range));
        request.idx = (uint64_t)(uintptr_t)git_packs[i].idx;
        request.idx_len = git_packs[i].idx_len;
        request.prefix = (uint64_t)(uintptr_t)prefix;
        request.prefix_len = (uint64_t)prefix_len;
        request.out = (uint64_t)(uintptr_t)&range;
        if (odb_gitidx_prefix_range_s(&request) != 0)
            fatal("odb_gitidx_prefix_range_s: bad request");
        if (range.found == (uint64_t)-1)
            git_object_corrupt("pack index", "bad index file",
                               git_packs[i].idx_path);
        if (range.found != 1)
            continue;
        for (j = range.first; j < range.last; j++) {
            const unsigned char *key = git_packs[i].idx + 8 + 1024 + 20 * j;

            if (count == capacity) {
                capacity = capacity > 0 ? capacity * 2 : 8;
                keys = xrealloc(keys, capacity * 20);
            }
            memcpy(keys + count * 20, key, 20);
            count++;
        }
    }
    if (count > 1) {
        size_t unique = 0;

        qsort(keys, count, 20, git_key_cmp);
        for (i = 0; i < count; i++) {
            if (unique == 0
                || memcmp(keys + (unique - 1) * 20, keys + i * 20, 20) != 0) {
                if (unique != i)
                    memcpy(keys + unique * 20, keys + i * 20, 20);
                unique++;
            }
        }
        count = unique;
    }
    *keys_out = keys;
    return (long)count;
}

/* Стартовая длина сокращения при auto: max((msb(n)+1+3)/4, 7). */
static size_t git_abbrev_start(uint64_t objects)
{
    size_t bits = 0;
    uint64_t value = objects;
    size_t len;

    while (value > 1) {
        value >>= 1;
        bits++;
    }
    len = (bits + 4) / 4;
    return len < 7 ? 7 : len;
}

/* Длина сокращения SHA для объекта hex (40 hex): requested = 0 — как auto,
 * больше 0 — запрошенная --short=N. Удлинение до однозначности — общее для
 * обоих случаев, как у git. */
static size_t git_abbrev_length(const char *hex, int requested)
{
    size_t start;
    size_t len;

    if (requested > 0) {
        start = (size_t)requested;
        if (start < 4)
            start = 4;
        if (start > 40)
            start = 40;
    } else {
        start = git_abbrev_start(git_abbrev_objects());
    }
    for (len = start; len < 40; len++) {
        unsigned char *keys = NULL;
        long matches = git_prefix_collect(hex, len, &keys);

        free(keys);
        if (matches <= 1)
            return len;
    }
    return 40;
}

/* Длина сокращения у обоих бэкендов: у .git — свободные объекты и паки
 * (git_abbrev_length), у своего хранилища — прежний путь odb_shortest_prefix
 * по отсортированному набору (срез 14). 0 — объекта в наборе нет (у своего
 * хранилища это отдельный случай: полный SHA или 7 hex в for-each-ref). */
static size_t store_abbrev_length(struct store *store, const char *hex,
                                  int requested)
{
    odb_shortest_prefix_request request;
    uint64_t length = 0;

    if (backend == BACKEND_GIT) {
        return git_abbrev_length(hex, requested);
    }
    if (requested > 0) {
        size_t len = (size_t)requested;

        if (len < 4)
            len = 4;
        if (len > 40)
            len = 40;
        return len;
    }
    store_sorted_keys(store);
    request.keys = (uint64_t)(uintptr_t)store->sorted_keys;
    request.count = (uint64_t)store->sorted_count;
    request.hex = (uint64_t)(uintptr_t)hex;
    request.out = (uint64_t)(uintptr_t)&length;
    if (odb_shortest_prefix(&request) != 1 || length == 0 || length > 40)
        return 0;
    return (size_t)length;
}

/* Разыменование цепочки annotated tag на свободных объектах: шаг —
 * tag_target по телу тега (ядро), предел — PEEL_STEPS. Коды как у
 * регистровой odb_resolve_deref: 1 — итоговый объект в out, 0 — объекта нет,
 * -1 — битые данные, -2 — предел шагов. */
static long git_deref(const char *hex, char out[41], unsigned *type,
                      unsigned char **buf, size_t *cap)
{
    char current[41];
    unsigned steps = 0;

    memset(current, 0, sizeof(current));
    memcpy(current, hex, 40);
    for (;;) {
        struct kernel_idx_entry entry;
        uint64_t len;
        tag_target_request request;
        unsigned char bin[20];
        char next[41];

        git_store_lookup(current, &entry);
        if (entry.found != 1)
            return 0;
        *type = (unsigned)entry.type;
        if (entry.type != OBJ_TAG) {
            memcpy(out, current, sizeof(current));
            return 1;
        }
        if (steps++ >= GIT_PEEL_STEPS)
            return -2;
        len = git_store_body(current, buf, cap);
        request.body = (uint64_t)(uintptr_t)*buf;
        request.len = len;
        request.sha = (uint64_t)(uintptr_t)bin;
        if (tag_target(&request) != 1)
            return -1;
        next[40] = '\0';
        if (sha_bin_to_hex(bin, next) != 1)
            return -1;
        memcpy(current, next, sizeof(next));
    }
}

/* Открыть объекты на чтение: своё хранилище (objects.idx + objects.bin) или
 * свободные объекты .git. Число объектов нужно таблицам обхода истории и
 * диагностике префиксов: у .git это перепись objects/<xx>. */
static void objects_open(struct store *store, const char *dir)
{
    if (backend != BACKEND_GIT) {
        store_open(store, dir, 0);
        return;
    }
    memset(store, 0, sizeof(*store));
    store->idx_fd = -1;
    store->bin_fd = -1;
    store->idx = xmalloc(1);
    store->idx[0] = '\0';
    store->table = xmalloc(1);
    /* Срез 23b: число объектов — свободные файлы И объекты паков: у
     * упакованного репозитория свободных может не быть вовсе, а таблицы
     * обхода истории (rev-list) растут от этого числа.
     * Срез 23c: считается ЛЕНИВО (-1 — не считали). Перепись свободных
     * объектов — это readdir по всем objects/xx (на этом репозитории 248
     * каталогов, 3,5 мс на запуск), а нужно число только таблицам rev-list.
     * cat-file и for-each-ref его не спрашивают. */
    store->idx_lines = -1;
}

/* Число объектов .git для таблиц обхода истории (rev-list): свободные файлы
 * плюс объекты паков. Считается при первом обращении (срез 23c). */
static long store_index_lines(struct store *store)
{
    if (store->idx_lines < 0)
        store->idx_lines = (long)git_object_total();
    return store->idx_lines;
}

/* Каталог хранилища: MINIGIT_DIR или текущий. С глобальной опцией -C
 * (как у git) каталог уже тот, из которого работаем, — MINIGIT_DIR молчит
 * (спека среза 20: -C, иначе MINIGIT_DIR, иначе текущий каталог). */
static const char *store_dir(void)
{
    const char *dir;

    if (repo_override_dir != NULL)
        return repo_override_dir;
    if (option_dir_given)
        return ".";
    dir = getenv("MINIGIT_DIR");
    if (dir == NULL || dir[0] == '\0')
        return ".";
    return dir;
}

/* Ёмкость таблицы: 2^n гнёзд не меньше двух строк на гнездо (загрузка
 * 0.5 — пробирование короткое), начиная с 16 гнёзд. */
static unsigned int table_bits_for(long lines)
{
    unsigned int bits = 4;
    uint64_t want = (uint64_t)(lines > 0 ? lines : 1) * 2;

    while (((uint64_t)1 << bits) < want)
        bits++;
    return bits;
}

/* Хеш-таблица строк индекса: собирается ядром за один проход. Повторный SHA
 * в таблицу не вставляется (остаётся первая строка), поэтому число
 * вставленных строк равно числу различных SHA в индексе. */
static void build_table(struct store *store)
{
    odb_idx_hash_build_request request;
    long inserted;

    store->table_bits = table_bits_for(store->idx_lines);
    store->table = xrealloc(store->table,
                            (size_t)8 << store->table_bits);
    request.idx = (uint64_t)(uintptr_t)store->idx;
    request.idx_len = store->idx_len;
    request.table = (uint64_t)(uintptr_t)store->table;
    request.bits = store->table_bits;
    inserted = odb_idx_hash_build(&request);
    if (inserted < 0)
        fatal("'%s': cannot build index table: odb_idx_hash_build = %ld",
              store->idx_path, inserted);
}

/* Проверить индекс ядром и построить по нему хеш-таблицу строк. */
static void check_index(struct store *store)
{
    odb_open_request request;
    long lines;

    request.idx = (uint64_t)(uintptr_t)store->idx;
    request.idx_len = store->idx_len;
    lines = odb_open(&request);
    if (lines < 0)
        fatal("'%s': malformed line in objects.idx", store->idx_path);
    store->idx_lines = lines;
    build_table(store);
}

static void load_index(struct store *store)
{
    store->idx_len = file_size(store->idx_fd, store->idx_path);
    store->idx_file_len = store->idx_len;
    store->idx = xrealloc(store->idx, (size_t)store->idx_len + 1);
    if (pread_all(store->idx_fd, store->idx, store->idx_len, 0) != 0)
        fatal("cannot read '%s': %s", store->idx_path, strerror(errno));
    store->idx[store->idx_len] = '\0';   /* не часть формата, для отладки */
    check_index(store);
}

/* Открыть хранилище: индекс в память, оба файла; writable — на запись. */
static void store_open(struct store *store, const char *dir, int writable)
{
    int flags = writable ? O_RDWR : O_RDONLY;

    memset(store, 0, sizeof(*store));
    store->idx_fd = -1;
    store->bin_fd = -1;
    store->idx_path = join_path(dir, "objects.idx");
    store->bin_path = join_path(dir, "objects.bin");
    store->idx_fd = open(store->idx_path, flags);
    if (store->idx_fd < 0)
        fatal("not a " PROGRAM " repository: '%s': %s", store->idx_path,
              strerror(errno));
    store->idx = xmalloc(1);
    store->idx[0] = '\0';
    store->table = xmalloc(1);
    load_index(store);
    store->bin_fd = open(store->bin_path, flags);
    if (store->bin_fd < 0)
        fatal("not a " PROGRAM " repository: '%s': %s", store->bin_path,
              strerror(errno));
    store->bin_len = file_size(store->bin_fd, store->bin_path);
}

/* После записи индекс перечитывается: в нём новая строка, и таблица
 * строк перестраивается целиком (запись — редкая операция, одна на
 * объект; достраивать одно гнездо значило бы держать в C знание о том,
 * как ядро считает гнездо и пробирует). */
static void store_reload_index(struct store *store)
{
    load_index(store);
}

/* Строка индекса по 40 hex — через хеш-таблицу (ключ сверяется целиком). */
static void store_lookup(struct store *store, const char *hex,
                         struct kernel_idx_entry *entry)
{
    odb_idx_hash_find_s_request request;

    /* Срез 22: у .git «строка индекса» — это файл свободного объекта;
     * тип, размер и SHA-1 отдаёт та же проверка, что и тела. */
    if (backend == BACKEND_GIT) {
        git_store_lookup(hex, entry);
        return;
    }
    request.idx = (uint64_t)(uintptr_t)store->idx;
    request.idx_len = store->idx_len;
    request.table = (uint64_t)(uintptr_t)store->table;
    request.bits = store->table_bits;
    request.hex = (uint64_t)(uintptr_t)hex;
    request.out = (uint64_t)(uintptr_t)entry;
    if (odb_idx_hash_find_s(&request) < 0)
        fatal("'%s': malformed line in objects.idx", store->idx_path);
}

/* Тело объекта через odb_get_hashed; возвращает длину, буфер — в *buf. */
static uint64_t store_body(struct store *store, const char *hex, uint64_t size,
                           unsigned char **buf, size_t *cap)
{
    odb_get_hashed_request request;
    long got;

    if (backend == BACKEND_GIT)
        return git_store_body(hex, buf, cap);

    if ((uint64_t)*cap < size + 1) {
        *cap = (size_t)(size + 1);
        *buf = xrealloc(*buf, *cap);
    }
    request.idx = (uint64_t)(uintptr_t)store->idx;
    request.idx_len = store->idx_len;
    request.hex = (uint64_t)(uintptr_t)hex;
    request.cb = (uint64_t)(uintptr_t)read_callback;
    request.ctx = (uint64_t)(uintptr_t)store;
    request.buf = (uint64_t)(uintptr_t)*buf;
    request.cap = size;
    request.table = (uint64_t)(uintptr_t)store->table;
    request.bits = store->table_bits;
    got = odb_get_hashed(&request);
    if (got < 0)
        fatal("cannot read object %s: odb_get_hashed = %ld", hex, got);
    return (uint64_t)got;
}

/* Тело для вывода: у .git это ССЫЛКА на готовое тело в кэше паков (копии
 * нет — срез 23c), у своего хранилища — копия в буфере вызывающего, как
 * раньше. Освобождать обязательно через body_view_put. */
struct body_view {
    const unsigned char *data;
    uint64_t len;
    struct git_pobj *pin;   /* NULL — тело в буфере вызывающего */
};

static void store_body_view(struct store *store, const char *hex, uint64_t size,
                            unsigned char **buf, size_t *cap,
                            struct body_view *view)
{
    view->data = NULL;
    view->len = 0;
    view->pin = NULL;
    if (backend == BACKEND_GIT
        && git_packed_body_ref(hex, &view->data, &view->len, &view->pin))
        return;
    view->len = store_body(store, hex, size, buf, cap);
    view->data = *buf;
}

static void body_view_put(struct body_view *view)
{
    if (view->pin != NULL) {
        git_pobj_release(view->pin);
        view->pin = NULL;
    }
}

/* Тело и тип ОДНИМ проходом (срез 23d): формам, которым нужны и тип, и
 * тело (rev-list), иначе свободный объект читался бы дважды — сначала
 * заголовок ради типа (срез 23d), потом тело. 1 — объект есть (entry
 * заполнен, тело в *buf), 0 — объекта нет; длина тела — в entry.size. */
static int store_body_typed(struct store *store, const char *hex,
                            struct kernel_idx_entry *entry,
                            unsigned char **buf, size_t *cap)
{
    if (backend == BACKEND_GIT) {
        if (!git_object_load(hex, 1, entry, buf, cap)) {
            memset(entry, 0, sizeof(*entry));
            return 0;
        }
        return 1;
    }
    store_lookup(store, hex, entry);
    if (entry->found != 1)
        return 0;
    entry->size = store_body(store, hex, entry->size, buf, cap);
    return 1;
}

/* mkdir -p. */
static void mkdir_p(const char *path)
{
    char *copy = xstrdup(path);
    char *p;

    for (p = copy + 1; ; p++) {
        char saved;

        if (*p != '/' && *p != '\0')
            continue;
        saved = *p;
        *p = '\0';
        if (mkdir(copy, 0777) != 0 && errno != EEXIST)
            fatal("cannot create directory '%s': %s", copy, strerror(errno));
        *p = saved;
        if (saved == '\0')
            break;
    }
    free(copy);
}

/* Пустой файл, если его ещё нет (существующий не трогаем). */
static void create_empty(const char *path)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);

    if (fd >= 0) {
        close(fd);
        return;
    }
    if (errno != EEXIST)
        fatal("cannot create '%s': %s", path, strerror(errno));
}

/* Файл с содержимым, если его ещё нет. */
static void create_with(const char *path, const char *data, size_t len)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    size_t done = 0;

    if (fd < 0) {
        if (errno == EEXIST)
            return;
        fatal("cannot create '%s': %s", path, strerror(errno));
    }
    while (done < len) {
        ssize_t n = write(fd, data + done, len - done);

        if (n < 0) {
            int saved = errno;

            if (saved == EINTR)
                continue;
            close(fd);
            fatal("cannot write '%s': %s", path, strerror(saved));
        }
        done += (size_t)n;
    }
    close(fd);
}

/* ---------------------------------------------- карта подмен -c (срез 35)--- */

/* Ключи конфигурации у git регистронезависимы: «-c init.defaultbranch=low»
 * меняет HEAD так же, как init.defaultBranch (проба Z11). */
static int cfg_same(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        unsigned char ca = (unsigned char)*a;
        unsigned char cb = (unsigned char)*b;

        if (ca >= 'A' && ca <= 'Z')
            ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z')
            cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb)
            return 0;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

/* Срез 34 (долг A-3): целое из конфигурации — разбор как у git (config.c:
 * git_parse_signed + get_unit_factor). Пробы build/s34probe_git.log:
 *   * основание 0, как у strtoumax в git: «64», «0x10», «0b1», «010» (= 8);
 *   * суффикс k/m/g на ВСЁ остальное, регистр не важен; «1kb», «1.5k»,
 *     «64 m», «1e3», «2t» — отказ;
 *   * отрицательное («-1», «-0») — отказ;
 *   * переполнение 64 бит («18446744073709551616», «1g», умноженное за
 *     предел) — отказ, у git это «out of range», прочее — «invalid unit».
 * 1 — разобрано (в *out байты), 0 — отказ; *range = 1 у переполнения. */
static int cfg_parse_size(const char *value, uint64_t *out, int *range)
{
    const char *p = value;
    char *end = NULL;
    unsigned long long val;
    uint64_t factor = 1;

    *range = 0;
    if (value == NULL)
        return 0;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == '-')
        return 0;               /* у git отрицательное — «invalid unit» */
    errno = 0;
    val = strtoull(p, &end, 0);
    if (end == p)
        return 0;               /* пусто или не число */
    if (errno == ERANGE) {
        *range = 1;
        return 0;
    }
    if (*end != '\0') {
        if (cfg_same(end, "k"))
            factor = (uint64_t)1 << 10;
        else if (cfg_same(end, "m"))
            factor = (uint64_t)1 << 20;
        else if (cfg_same(end, "g"))
            factor = (uint64_t)1 << 30;
        else
            return 0;
    }
    if (factor != 1 && (uint64_t)val > UINT64_MAX / factor) {
        *range = 1;
        return 0;
    }
    *out = (uint64_t)val * factor;
    return 1;
}

/* Символы имени ключа: буквы, цифры, «.», «-», «_» (проба K6: пробел внутри
 * ключа git не принимает). */
static int cfg_key_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
           || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
}

/* Разбор строки глобальной опции «-c <имя>=<значение>»: отказы — текстами
 * git 2.53.0 (K1-K3, K6) и кодом 128. */
static void cfg_override_add(const char *arg)
{
    const char *eq = strchr(arg, '=');
    size_t key_len = eq != NULL ? (size_t)(eq - arg) : strlen(arg);
    const char *value = eq != NULL ? eq + 1 : "true";
    char *key = xmalloc(key_len + 1);
    int problem = 0;
    size_t i;

    memcpy(key, arg, key_len);
    key[key_len] = '\0';
    if (key_len == 0) {
        fputs("error: empty config key\n", stderr);
        problem = 1;
    }
    for (i = 0; problem == 0 && i < key_len; i++) {
        if (!cfg_key_char(key[i])) {
            fprintf(stderr, "error: invalid key: %s\n", key);
            problem = 1;
        }
    }
    if (problem == 0 && strchr(key, '.') == NULL) {
        fprintf(stderr, "error: key does not contain a section: %s\n", key);
        problem = 1;
    }
    if (problem != 0) {
        fputs("fatal: unable to parse command-line config\n", stderr);
        exit(128);
    }
    if (cfg_override_count == cfg_override_cap) {
        cfg_override_cap = cfg_override_cap > 0 ? cfg_override_cap * 2 : 8;
        cfg_overrides = xrealloc(cfg_overrides,
                                cfg_override_cap * sizeof(*cfg_overrides));
    }
    cfg_overrides[cfg_override_count].name = key;
    cfg_overrides[cfg_override_count].value = xstrdup(value);
    cfg_override_count++;
}

/* ================= файлы конфигурации git (срез 71) ====================
 *
 * До этого среза единственным источником настроек была глобальная опция
 * «-c». Настоящий git читает ФАЙЛЫ; порядок слоёв (побеждает последний),
 * снятый пробами build/minigit-27_probe_*.log (git 2.53.0, LC_ALL=C):
 *
 *   1. системный: $GIT_CONFIG_SYSTEM, иначе /etc/gitconfig; при заданном
 *      GIT_CONFIG_NOSYSTEM не читается вовсе — даже если GIT_CONFIG_SYSTEM
 *      назван (проба 26);
 *   2. глобальный: $GIT_CONFIG_GLOBAL, если задан, — ВМЕСТО пары ниже;
 *      иначе $XDG_CONFIG_HOME/git/config (или ~/.config/git/config), затем
 *      ~/.gitconfig: читаются оба, второй побеждает (проба 3);
 *   3. локальный: <общий каталог репозитория>/config — обычно .git/config;
 *   4. рабочего дерева: <gitdir>/config.worktree, только при
 *      extensions.worktreeConfig = true (проба 27);
 *   5. «-c» — поверх всего, что в файлах (проба 11).
 *
 * Битый файл — не мелочь: ЛЮБАЯ команда git падает РАНЬШЕ дела с текстом
 * «fatal: bad config line <N> in file <путь>» и кодом 128 (пробы 20, 21, 33).
 * Путь у локального файла относительный, от корня рабочего дерева —
 * «.git/config» даже из подкаталога (проба 28), у голого репозитория
 * «./config» (проба 41). Правила разбора — проба A: секции и подсекции
 * (секция и ключ в нижнем регистре, подсекция как написана), кавычки с
 * экранированием \n \t \b \\ \", комментарии «#» и «;» вне кавычек,
 * продолжение строки обратным слэшем, ключ без «=» — истина.
 *
 * include/includeIf: include.path читается НА МЕСТЕ директивы (порядок
 * «последний побеждает» как у git), глубина — до 10, на 11-м отказ
 * «fatal: exceeded maximum include depth (10) while including …», так же
 * ловится цикл (пробы 13, 14); отсутствующий файл молча пропускается
 * (проба 15); «~» и относительный путь считаются от каталога включающего
 * файла. Условие includeIf «gitdir:<шаблон>» сравнивается с абсолютным
 * путём git-каталога (шаблон с «/» на конце — префикс, иначе точное
 * совпадение; пробы 12, 29).
 *
 * НЕ поддержано (названо в отчёте среза): includeIf с условиями onbranch и
 * hasconfig, подстановочные знаки (*, ?, []) в gitdir, «~user»,
 * GIT_CONFIG_PARAMETERS, core.worktree/core.fileMode, gc.reflogExpire*.
 */

#define CFG_MAX_INCLUDE_DEPTH 10

static unsigned char *read_file_if_exists(const char *path, uint64_t *out_len);
static char *dir_part(const char *path);
static char *join_relative(const char *base, const char *value);

struct cfg_entry {
    char *name;                 /* «секция[.подсекция].ключ»: секция и ключ строчными */
    char *value;                /* значение; «true» — ключ без «=» */
    /* Срез 34: откуда значение — для сообщений «... in file <путь>» (у git
     * так печатаются и отказы разбора чисел), и признак «ключ без =»
     * (такому значению git в числовом сообщении печатает пустую строку). */
    char *display;
    int no_value;
};

struct cfg_table {
    struct cfg_entry *items;
    size_t count;
    size_t cap;
};

struct cfg_buf {
    char *data;
    size_t len;
    size_t cap;
};

/* Файлы одного процесса: все слои подряд, в порядке git. */
static struct cfg_table cfg_files;
static struct cfg_table *cfg_sink = &cfg_files;
static int cfg_files_done;      /* слои уже прочитаны */
static int cfg_skip_local;      /* init: config текущего каталога не читается */
static size_t cfg_global_count; /* записей до локального слоя: для приёмника */
static char *cfg_condition_gitdir; /* git-каталог init: для includeIf */
static jmp_buf cfg_fail_jmp;    /* мягкий режим: config чужого репозитория */
static int cfg_soft_error;

static int cfg_alpha(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int cfg_alnum(int c)
{
    return cfg_alpha(c) || (c >= '0' && c <= '9');
}

static int cfg_lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
}

/* Префикс и суффикс без учёта регистра: имена директив у git нечувствительны
 * к регистру, путь в условии includeIf — чувствителен. */
static int cfg_prefix_ci(const char *text, const char *prefix, size_t len)
{
    size_t i;

    for (i = 0; i < len; i++) {
        if (text[i] == '\0'
            || cfg_lower((unsigned char)text[i])
               != cfg_lower((unsigned char)prefix[i]))
            return 0;
    }
    return 1;
}

static int cfg_suffix_ci(const char *text, const char *suffix)
{
    size_t text_len = strlen(text);
    size_t suffix_len = strlen(suffix);

    if (text_len < suffix_len)
        return 0;
    return cfg_prefix_ci(text + text_len - suffix_len, suffix, suffix_len);
}

static const char *cfg_env(const char *name)
{
    const char *value = getenv(name);

    return (value != NULL && value[0] != '\0') ? value : NULL;
}

/* Логическое значение как у git: true/yes/on/1, false/no/off/0, пусто —
 * ложь, число — истина, если не ноль (проба 4). 0 — значение не булево. */
static int cfg_bool_value(const char *value, int *out)
{
    const char *p;

    if (value == NULL)
        return 0;
    if (value[0] == '\0') {
        *out = 0;
        return 1;
    }
    if (cfg_same(value, "true") || cfg_same(value, "yes")
        || cfg_same(value, "on")) {
        *out = 1;
        return 1;
    }
    if (cfg_same(value, "false") || cfg_same(value, "no")
        || cfg_same(value, "off")) {
        *out = 0;
        return 1;
    }
    if (value[0] < '0' || value[0] > '9')
        return 0;
    *out = 0;
    for (p = value; *p >= '0' && *p <= '9'; p++) {
        if (*p != '0')
            *out = 1;
    }
    return 1;
}

static void cfg_buf_init(struct cfg_buf *buf)
{
    buf->cap = 32;
    buf->len = 0;
    buf->data = xmalloc(buf->cap);
    buf->data[0] = '\0';
}

static void cfg_buf_put(struct cfg_buf *buf, int c)
{
    if (buf->len + 2 > buf->cap) {
        buf->cap *= 2;
        buf->data = xrealloc(buf->data, buf->cap);
    }
    buf->data[buf->len++] = (char)c;
    buf->data[buf->len] = '\0';
}

static void cfg_buf_add(struct cfg_buf *buf, const char *text)
{
    while (*text != '\0')
        cfg_buf_put(buf, (unsigned char)*text++);
}

static void cfg_buf_free(struct cfg_buf *buf)
{
    free(buf->data);
    buf->data = NULL;
    buf->len = 0;
    buf->cap = 0;
}

static void cfg_table_add(const char *name, const char *value,
                          const char *display, int no_value)
{
    struct cfg_table *table = cfg_sink;

    if (table->count == table->cap) {
        table->cap = table->cap > 0 ? table->cap * 2 : 16;
        table->items = xrealloc(table->items,
                                table->cap * sizeof(*table->items));
    }
    table->items[table->count].name = xstrdup(name);
    table->items[table->count].value = xstrdup(value);
    table->items[table->count].display =
        display != NULL ? xstrdup(display) : NULL;
    table->items[table->count].no_value = no_value;
    table->count++;
}

/* -------------------------------------------- разбор одного файла --- */

struct cfg_scan {
    const char *display;        /* путь в сообщениях об ошибке */
    char *dir;                  /* каталог файла: include и «./»-шаблоны */
    const char *gitdir;         /* абсолютный git-каталог для includeIf */
    const unsigned char *text;
    size_t len;
    size_t pos;
    int line;
    int depth;
    char *section;
};

static int cfg_peek(struct cfg_scan *st)
{
    return st->pos < st->len ? (int)st->text[st->pos] : -1;
}

static void cfg_step(struct cfg_scan *st)
{
    if (st->pos < st->len) {
        if (st->text[st->pos] == '\n')
            st->line++;
        st->pos++;
    }
}

/* «fatal: bad config line <N> in file <путь>» и 128 — текст git (пробы A,
 * 20). В мягком режиме (config чужого репозитория) разбор файла просто
 * бросается: push продолжается, как прежний мини-гит (расхождение названо).
 */
static void cfg_bad(struct cfg_scan *st, int line) MG_NORETURN;
static void cfg_bad(struct cfg_scan *st, int line)
{
    if (cfg_soft_error)
        longjmp(cfg_fail_jmp, 1);
    fatal("bad config line %d in file %s", line, st->display);
}

static void cfg_scan_file(const char *path, const char *display, int depth,
                          const char *gitdir);

static int cfg_escape(int c, int *out)
{
    switch (c) {
    case 'n':
        *out = '\n';
        return 1;
    case 't':
        *out = '\t';
        return 1;
    case 'b':
        *out = '\b';
        return 1;
    case '\\':
        *out = '\\';
        return 1;
    case '"':
        *out = '"';
        return 1;
    default:
        return 0;               /* прочие escape у git — та же ошибка разбора */
    }
}

/* Значение: куски в кавычках и вне них; «#» и «;» вне кавычек начинают
 * комментарий; обратный слэш перед переводом строки — продолжение строки
 * (пробы c3b, c3c, J). */
static void cfg_scan_value(struct cfg_scan *st, struct cfg_buf *out)
{
    size_t keep = 0;            /* ПРОКАВЫЧЕННАЯ часть не обрезается по краям */
    int c;

    out->len = 0;
    out->data[0] = '\0';
    while ((c = cfg_peek(st)) == ' ' || c == '\t')
        cfg_step(st);
    for (;;) {
        c = cfg_peek(st);
        if (c < 0 || c == '\n' || c == '\r' || c == '#' || c == ';')
            break;
        if (c == '"') {
            int start_line = st->line;

            cfg_step(st);
            for (;;) {
                c = cfg_peek(st);
                if (c < 0 || c == '\n')
                    cfg_bad(st, start_line);
                if (c == '"') {
                    cfg_step(st);
                    break;
                }
                if (c == '\\') {
                    int translated = 0;

                    cfg_step(st);
                    if (cfg_peek(st) == '\n') {
                        cfg_step(st);
                        continue;
                    }
                    if (!cfg_escape(cfg_peek(st), &translated))
                        cfg_bad(st, start_line);
                    cfg_buf_put(out, translated);
                    cfg_step(st);
                    continue;
                }
                cfg_buf_put(out, c);
                cfg_step(st);
            }
            keep = out->len;
            continue;
        }
        if (c == '\\') {
            cfg_step(st);
            if (cfg_peek(st) == '\n') {
                cfg_step(st);
                continue;
            }
            cfg_buf_put(out, '\\');
            continue;
        }
        cfg_buf_put(out, c);
        cfg_step(st);
    }
    while (out->len > keep) {
        char last = out->data[out->len - 1];

        if (last != ' ' && last != '\t')
            break;
        out->len--;
    }
    out->data[out->len] = '\0';
}

/* Подсекция в кавычках: до закрывающей кавычки, с экранированием. */
static void cfg_scan_quoted(struct cfg_scan *st, struct cfg_buf *out,
                            int start_line)
{
    int c;

    cfg_step(st);               /* открывающая кавычка */
    for (;;) {
        c = cfg_peek(st);
        if (c < 0 || c == '\n')
            cfg_bad(st, start_line);
        if (c == '"') {
            cfg_step(st);
            return;
        }
        if (c == '\\') {
            int translated = 0;

            cfg_step(st);
            if (cfg_peek(st) == '\n') {
                cfg_step(st);
                continue;
            }
            if (!cfg_escape(cfg_peek(st), &translated))
                cfg_bad(st, start_line);
            cfg_buf_put(out, translated);
            cfg_step(st);
            continue;
        }
        cfg_buf_put(out, c);
        cfg_step(st);
    }
}

/* Заголовок секции: «[имя]», «[имя "подсекция"]» или «[имя.подсекция]».
 * Имя секции и ключ у git строчными, подсекция — как написана (пробы A, 31). */
static void cfg_scan_section(struct cfg_scan *st)
{
    int start_line = st->line;
    struct cfg_buf name;
    int c;

    cfg_buf_init(&name);
    cfg_step(st);               /* «[» */
    while ((c = cfg_peek(st)) == ' ' || c == '\t')
        cfg_step(st);
    while ((c = cfg_peek(st)) >= 0 && (cfg_alnum(c) || c == '-')) {
        cfg_buf_put(&name, cfg_lower(c));
        cfg_step(st);
    }
    if (name.len == 0) {
        cfg_buf_free(&name);
        cfg_bad(st, start_line);
    }
    while ((c = cfg_peek(st)) == ' ' || c == '\t')
        cfg_step(st);
    if (c == '"') {
        struct cfg_buf sub;

        cfg_buf_init(&sub);
        cfg_scan_quoted(st, &sub, start_line);
        cfg_buf_put(&name, '.');
        cfg_buf_add(&name, sub.data);
        cfg_buf_free(&sub);
        while ((c = cfg_peek(st)) == ' ' || c == '\t')
            cfg_step(st);
        if (c != ']') {
            cfg_buf_free(&name);
            cfg_bad(st, start_line);
        }
        cfg_step(st);
    } else if (c == '.') {
        /* старый вид: подсекция до «]», целиком строчными */
        cfg_step(st);
        for (;;) {
            c = cfg_peek(st);
            if (c < 0 || c == '\n' || c == '"' || c == '[' || c == '#'
                || c == ';') {
                cfg_buf_free(&name);
                cfg_bad(st, start_line);
            }
            if (c == ']')
                break;
            cfg_buf_put(&name, cfg_lower(c));
            cfg_step(st);
        }
        while (name.len > 0
               && (name.data[name.len - 1] == ' '
                   || name.data[name.len - 1] == '\t')) {
            name.len--;
            name.data[name.len] = '\0';
        }
        cfg_step(st);
    } else if (c == ']') {
        cfg_step(st);
    } else {
        cfg_buf_free(&name);
        cfg_bad(st, start_line);
    }
    free(st->section);
    st->section = xstrdup(name.data);
    cfg_buf_free(&name);
}

/* ---------------------------------------------- пути и условия include --- */

/* «~» в начале → $HOME, абсолютный — как есть, относительный — от каталога
 * файла (проба 20). */
static char *cfg_expand_path(const char *dir, const char *value)
{
    const char *home = cfg_env("HOME");

    if (value[0] == '~' && (value[1] == '/' || value[1] == '\0')) {
        size_t home_len;
        size_t rest_len;
        char *out;

        if (home == NULL)
            return xstrdup(value);
        home_len = strlen(home);
        rest_len = strlen(value + 1);
        out = xmalloc(home_len + rest_len + 1);
        memcpy(out, home, home_len);
        memcpy(out + home_len, value + 1, rest_len + 1);
        return out;
    }
    if (value[0] == '/')
        return xstrdup(value);
    return join_relative(dir, value);
}

/* Лексическая нормализация абсолютного пути: «//», «/./», «/../» — чтобы
 * сравнение в includeIf не зависело от формы записи. */
static char *cfg_normalize(const char *path)
{
    char *out;
    size_t len = 0;
    size_t i = 0;

    if (path == NULL)
        return NULL;
    if (path[0] != '/')
        return xstrdup(path);
    out = xmalloc(strlen(path) + 2);
    while (path[i] != '\0') {
        size_t start;
        size_t part;

        while (path[i] == '/')
            i++;
        if (path[i] == '\0')
            break;
        start = i;
        while (path[i] != '\0' && path[i] != '/')
            i++;
        part = i - start;
        if (part == 1 && path[start] == '.')
            continue;
        if (part == 2 && path[start] == '.' && path[start + 1] == '.') {
            while (len > 0 && out[len - 1] != '/')
                len--;
            if (len > 0)
                len--;
            continue;
        }
        out[len++] = '/';
        memcpy(out + len, path + start, part);
        len += part;
    }
    if (len == 0)
        out[len++] = '/';
    out[len] = '\0';
    return out;
}

/* Абсолютный вид пути относительно текущего каталога (для сообщений init). */
static char *cfg_absolute(const char *path)
{
    char cwd[PATH_MAX];
    char *joined;
    char *out;

    if (path[0] == '/')
        return cfg_normalize(path);
    if (getcwd(cwd, sizeof(cwd)) == NULL)
        return cfg_normalize(path);
    joined = join_relative(cwd, path);
    out = cfg_normalize(joined);
    free(joined);
    return out;
}

/* «gitdir:<шаблон>» и «gitdir/i:<шаблон>»: сравнение с абсолютным путём
 * git-каталога. Шаблон с «/» на конце — префикс, иначе точное совпадение
 * (пробы 12, 29). Подстановочные знаки не поддержаны — шаблон дословный. */
static int cfg_match_gitdir(struct cfg_scan *st, const char *pattern,
                            int fold_case)
{
    char *expanded = NULL;
    int matched = 0;
    size_t n;

    if (st->gitdir == NULL)
        return 0;
    if (pattern[0] == '~' && (pattern[1] == '/' || pattern[1] == '\0'))
        expanded = cfg_expand_path(st->dir, pattern);
    else if (pattern[0] == '/')
        expanded = xstrdup(pattern);
    else if (pattern[0] == '.' && pattern[1] == '/')
        expanded = cfg_expand_path(st->dir, pattern + 2);
    else
        return 0;               /* прочие относительные шаблоны не поддержаны */
    n = strlen(expanded);
    if (n > 0 && expanded[n - 1] == '/') {
        size_t k;

        matched = 1;
        for (k = 0; k < n; k++) {
            int a = (unsigned char)st->gitdir[k];
            int b = (unsigned char)expanded[k];

            if (a == '\0') {
                matched = 0;
                break;
            }
            if (fold_case) {
                a = cfg_lower(a);
                b = cfg_lower(b);
            }
            if (a != b) {
                matched = 0;
                break;
            }
        }
    } else if (fold_case) {
        matched = cfg_same(st->gitdir, expanded);
    } else {
        matched = strcmp(st->gitdir, expanded) == 0;
    }
    free(expanded);
    return matched;
}

static void cfg_include_file(struct cfg_scan *st, const char *value)
{
    char *path = cfg_expand_path(st->dir, value);

    if (st->depth + 1 > CFG_MAX_INCLUDE_DEPTH) {
        fprintf(stderr,
                "fatal: exceeded maximum include depth (%d) while including\n"
                "\t%s\nfrom\n\t%s\nThis might be due to circular includes.\n",
                CFG_MAX_INCLUDE_DEPTH, path, st->display);
        free(path);
        exit(128);
    }
    cfg_scan_file(path, NULL, st->depth + 1, st->gitdir);
    free(path);
}

/* Директива включается СРАЗУ, на месте: так порядок «последний побеждает»
 * совпадает с git (проба 5). Условия includeIf, кроме gitdir, не
 * поддержаны — файл не читается. */
static void cfg_include_directive(struct cfg_scan *st, const char *name,
                                  const char *value)
{
    static const char *const conditions[] = {"gitdir:", "gitdir/i:"};
    size_t name_len = strlen(name);
    size_t cond_start = 10;     /* «includeif.» */
    size_t cond_len;
    size_t i;

    if (cfg_same(name, "include.path")) {
        cfg_include_file(st, value);
        return;
    }
    if (name_len <= cond_start + 5
        || !cfg_prefix_ci(name, "includeif.", cond_start)
        || !cfg_suffix_ci(name, ".path"))
        return;
    cond_len = name_len - cond_start - 5;
    for (i = 0; i < sizeof(conditions) / sizeof(conditions[0]); i++) {
        size_t prefix_len = strlen(conditions[i]);
        char *cond;

        if (cond_len <= prefix_len)
            continue;
        if (!cfg_prefix_ci(name + cond_start, conditions[i], prefix_len))
            continue;
        cond = xmalloc(cond_len - prefix_len + 1);
        memcpy(cond, name + cond_start + prefix_len, cond_len - prefix_len);
        cond[cond_len - prefix_len] = '\0';
        if (cfg_match_gitdir(st, cond, i == 1))
            cfg_include_file(st, value);
        free(cond);
        return;
    }
}

/* Строка «ключ = значение» внутри секции (и «ключ» без «=» — истина). */
static void cfg_scan_key(struct cfg_scan *st)
{
    int start_line = st->line;
    struct cfg_buf key;
    struct cfg_buf value;
    struct cfg_buf name;
    int has_value = 0;
    int c;

    cfg_buf_init(&key);
    cfg_buf_init(&value);
    cfg_buf_init(&name);
    c = cfg_peek(st);
    if (!cfg_alpha(c))
        cfg_bad(st, start_line);
    while ((c = cfg_peek(st)) >= 0 && (cfg_alnum(c) || c == '-')) {
        cfg_buf_put(&key, cfg_lower(c));
        cfg_step(st);
    }
    while ((c = cfg_peek(st)) == ' ' || c == '\t')
        cfg_step(st);
    if (c == '=') {
        cfg_step(st);
        cfg_scan_value(st, &value);
        has_value = 1;
    } else if (c < 0 || c == '\n' || c == '\r' || c == '#' || c == ';') {
        /* ключ без «=» — истина (пробы A, 32) */
    } else {
        cfg_bad(st, start_line);
    }
    cfg_buf_add(&name, st->section);
    cfg_buf_put(&name, '.');
    cfg_buf_add(&name, key.data);
    cfg_table_add(name.data, has_value ? value.data : "true", st->display,
                  has_value ? 0 : 1);
    if (has_value)
        cfg_include_directive(st, name.data, value.data);
    cfg_buf_free(&key);
    cfg_buf_free(&value);
    cfg_buf_free(&name);
}

static void cfg_scan_text(struct cfg_scan *st)
{
    for (;;) {
        int c = cfg_peek(st);

        if (c < 0)
            return;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            cfg_step(st);
            continue;
        }
        if (c == '#' || c == ';') {
            while ((c = cfg_peek(st)) >= 0 && c != '\n')
                cfg_step(st);
            continue;
        }
        if (c == '[') {
            cfg_scan_section(st);
            continue;
        }
        /* ключ вне секции git молча пропускает (проба A: «x = 1» выше секции) */
        if (st->section == NULL) {
            while ((c = cfg_peek(st)) >= 0 && c != '\n')
                cfg_step(st);
            continue;
        }
        cfg_scan_key(st);
    }
}

static void cfg_scan_file(const char *path, const char *display, int depth,
                          const char *gitdir)
{
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    struct cfg_scan st;

    if (content == NULL)
        return;                 /* нет файла — молча (проба 15) */
    memset(&st, 0, sizeof(st));
    st.display = display != NULL ? display : path;
    st.dir = dir_part(path);
    st.gitdir = gitdir;
    st.text = content;
    st.len = (size_t)len;
    st.line = 1;
    st.depth = depth;
    cfg_scan_text(&st);
    free(st.section);
    free(st.dir);
    free(content);
}

/* ------------------------------------------------ слои конфигурации --- */

static void cfg_load_file(const char *path, const char *display,
                          const char *gitdir)
{
    cfg_scan_file(path, display, 0, gitdir);
}

static const char *cfg_last_component(const char *path)
{
    const char *slash = strrchr(path, '/');

    return slash != NULL ? slash + 1 : path;
}

/* Локальный слой: config репозитория и (при extensions.worktreeConfig)
 * config.worktree. У голого репозитория путь в сообщениях — «./config», у
 * рабочего дерева — «.git/config» (пробы 28, 41). */
static void cfg_load_local_layer(void)
{
    if (backend == BACKEND_GIT && git_common != NULL) {
        char *path = join_path(git_common, "config");
        char *abs = cfg_normalize(git_dir);
        const char *display =
            strcmp(cfg_last_component(git_common), ".git") == 0
            ? ".git/config" : "./config";

        cfg_load_file(path, display, abs);
        free(path);
        if (git_dir != NULL) {
            char *wt = join_path(git_dir, "config.worktree");
            const char *flag = cfg_get("extensions.worktreeConfig");
            int enabled = 0;

            if (flag != NULL && cfg_bool_value(flag, &enabled) && enabled) {
                cfg_load_file(wt, "config.worktree", abs);
            }
            free(wt);
        }
        free(abs);
        return;
    }
    if (backend == BACKEND_STORE) {
        char *path = join_path(store_dir(), "config");

        cfg_load_file(path, "config", NULL);
        free(path);
    }
}

/* Слои в порядке git. Читаются ОДИН раз на процесс: первый cfg_get или
 * cfg_prepare. */
static void cfg_load_layers(void)
{
    const char *env;
    char *abs;

    if (cfg_files_done)
        return;
    cfg_files_done = 1;
    cfg_sink = &cfg_files;
    /* Абсолютный путь git-каталога нужен КАЖДОМУ слою: условие
     * includeIf.gitdir сравнивается с ним (проба 12, 29) — и в глобальном
     * файле тоже, а не только в локальном. */
    if (backend == BACKEND_GIT && git_dir != NULL)
        abs = cfg_normalize(git_dir);
    else if (cfg_condition_gitdir != NULL)
        abs = xstrdup(cfg_condition_gitdir);
    else
        abs = NULL;
    env = cfg_env("GIT_CONFIG_NOSYSTEM");
    {
        int skip = 0;

        if (env != NULL) {
            int flag = 0;

            skip = !cfg_bool_value(env, &flag) || flag;
        }
        if (!skip) {
            const char *sys = cfg_env("GIT_CONFIG_SYSTEM");

            cfg_load_file(sys != NULL ? sys : "/etc/gitconfig", NULL, abs);
        }
    }
    env = cfg_env("GIT_CONFIG_GLOBAL");
    if (env != NULL) {
        cfg_load_file(env, NULL, abs);
    } else {
        const char *home = cfg_env("HOME");
        const char *xdg = cfg_env("XDG_CONFIG_HOME");
        char *path;

        if (xdg != NULL) {
            path = join_path(xdg, "git/config");
            cfg_load_file(path, NULL, abs);
            free(path);
        } else if (home != NULL) {
            path = join_path(home, ".config/git/config");
            cfg_load_file(path, NULL, abs);
            free(path);
        }
        if (home != NULL) {
            path = join_path(home, ".gitconfig");
            cfg_load_file(path, NULL, abs);
            free(path);
        }
    }
    cfg_global_count = cfg_files.count;
    if (!cfg_skip_local)
        cfg_load_local_layer();
    free(abs);
}

/* Последнее значение ключа: «-c» поверх файлов, внутри файлов — последний
 * слой и последний повтор (пробы 5, 11, 19).
 */
static const char *cfg_get(const char *name)
{
    size_t i;

    cfg_load_layers();
    for (i = cfg_override_count; i > 0; i--) {
        if (cfg_same(cfg_overrides[i - 1].name, name))
            return cfg_overrides[i - 1].value;
    }
    for (i = cfg_files.count; i > 0; i--) {
        if (cfg_same(cfg_files.items[i - 1].name, name))
            return cfg_files.items[i - 1].value;
    }
    return NULL;
}

/* Срез 34: откуда взялось значение — файл для сообщения «... in file <путь>»
 * (у «-c» файла нет — NULL) и признак «ключ без =» (у git числовому ключу
 * такое значение печатается пустой строкой). */
static const char *cfg_get_file(const char *name, int *no_value)
{
    size_t i;

    cfg_load_layers();
    for (i = cfg_override_count; i > 0; i--) {
        if (cfg_same(cfg_overrides[i - 1].name, name)) {
            *no_value = 0;
            return NULL;
        }
    }
    for (i = cfg_files.count; i > 0; i--) {
        if (cfg_same(cfg_files.items[i - 1].name, name)) {
            *no_value = cfg_files.items[i - 1].no_value;
            return cfg_files.items[i - 1].display;
        }
    }
    *no_value = 0;
    return NULL;
}

/* Срез 34 (долг A-3): core.deltaBaseCacheLimit — предел кэша разжатых тел.
 * Разбор как у git (cfg_parse_size), мусор — отказ 128 с ЕГО текстом ДО
 * работы команды, как у нас с core.bare (пробы build/s34probe_git.log):
 * «bad numeric config value '<v>' for 'core.deltabasecachelimit': <unit>».
 * git часть команд (hash-object без -w, check-ref-format, remote, count-
 * objects) конфигурацию не читает вовсе и значение не проверяет — это
 * расхождение названо в PROTOCOL §90.
 * Предел байтов ставится здесь; число гнёзд (байты / 32 КиБ, в [512, 8192])
 * считает pack_cache_ensure при заводе таблиц. */
static void cfg_pack_cache_prepare(void)
{
    const char *value = cfg_get("core.deltaBaseCacheLimit");
    uint64_t bytes = 0;
    int range = 0;

    if (value == NULL)
        return;
    if (!cfg_parse_size(value, &bytes, &range)) {
        /* Текст git: из файла — «... in file <путь>:», из «-c» — без него;
         * ключу без «=» числовое сообщение печатает пустое значение. */
        int no_value = 0;
        const char *file = cfg_get_file("core.deltaBaseCacheLimit",
                                        &no_value);

        fprintf(stderr, "fatal: bad numeric config value '%s' for "
                "'core.deltabasecachelimit'%s%s: %s\n",
                no_value ? "" : value,
                file != NULL ? " in file " : "", file != NULL ? file : "",
                range ? "out of range" : "invalid unit");
        exit(128);
    }
    git_pobj_limit = bytes;
}

/* Файлы конфигурации читаются ДО работы команды, как у git: битый файл —
 * отказ 128 с текстом git (пробы 20, 21, 33). Заодно проверяется core.bare:
 * у git мусор в нём — «fatal: bad boolean config value» (проба 51). */
static void cfg_prepare(void)
{
    cfg_load_layers();
    if (backend == BACKEND_GIT && git_dir != NULL) {
        const char *bare = cfg_get("core.bare");
        int value = 0;

        if (bare != NULL && !cfg_bool_value(bare, &value))
            fatal("bad boolean config value '%s' for 'core.bare'", bare);
    }
    cfg_pack_cache_prepare();
}

/* init: слои system+global и config ЦЕЛЕВОГО каталога; config текущего
 * каталога НЕ читается (проба 40). */
static void cfg_init_target(const char *dir, int bare)
{
    char *gitdir;
    char *path;
    char *shown;

    if (cfg_files_done)
        return;
    gitdir = bare ? xstrdup(dir) : join_path(dir, ".git");
    /* Условия includeIf.gitdir у git сравниваются с каталогом, который
     * инициализируется, даже если репозитория ещё нет (проба 29). */
    free(cfg_condition_gitdir);
    cfg_condition_gitdir = cfg_absolute(gitdir);
    cfg_skip_local = 1;
    cfg_load_layers();
    path = join_path(gitdir, "config");
    shown = cfg_absolute(path);
    cfg_scan_file(path, shown, 0, NULL);
    cfg_files_done = 1;         /* локальный слой текущего каталога не нужен */
    free(shown);
    free(path);
    free(gitdir);
}

/* Значение ключа для ЧУЖОГО репозитория (приёмник push): его собственный
 * config поверх системного и глобального. Наши «-c» сюда НЕ попадают: git
 * не передаёт их приёмнику (проба 50). Ошибка разбора чужого config не
 * роняет нас — push идёт как раньше (осознанное расхождение этого среза).
 */
/* Разбор файла в мягком режиме: точка возврата setjmp вынесена в свою
 * функцию, чтобы longjmp не заставал живые переменные вызывающего. */
static void cfg_scan_file_soft(const char *path, const char *gitdir,
                               struct cfg_table *table)
{
    struct cfg_table *saved_sink = cfg_sink;
    int saved_soft = cfg_soft_error;

    cfg_sink = table;
    cfg_soft_error = 1;
    if (setjmp(cfg_fail_jmp) == 0) {
        char *norm = cfg_normalize(gitdir);

        cfg_scan_file(path, path, 0, norm);
        free(norm);
    }
    cfg_soft_error = saved_soft;
    cfg_sink = saved_sink;
}

static int cfg_peer_value(const char *root, const char *gitdir,
                          const char *name, char *out, size_t cap)
{
    struct cfg_table peer;
    char *path;
    const char *found = NULL;
    size_t i;
    int ok;

    cfg_load_layers();
    memset(&peer, 0, sizeof(peer));
    path = join_path(root, "config");
    cfg_scan_file_soft(path, gitdir, &peer);
    free(path);
    for (i = peer.count; i > 0; i--) {
        if (cfg_same(peer.items[i - 1].name, name)) {
            found = peer.items[i - 1].value;
            break;
        }
    }
    if (found == NULL) {
        for (i = cfg_global_count; i > 0; i--) {
            if (cfg_same(cfg_files.items[i - 1].name, name)) {
                found = cfg_files.items[i - 1].value;
                break;
            }
        }
    }
    ok = found != NULL;
    if (ok) {
        size_t len = strlen(found);

        if (cap == 0)
            len = 0;
        else if (len >= cap)
            len = cap - 1;
        memcpy(out, found, len);
        out[len] = '\0';
    } else {
        out[0] = '\0';
    }
    for (i = 0; i < peer.count; i++) {
        free(peer.items[i].name);
        free(peer.items[i].value);
    }
    free(peer.items);
    return ok;
}
/* ----------------------------------------------------------- init ---
 *
 * Срез 35: init создаёт НАСТОЯЩУЮ раскладку git — <dir>/.git с HEAD,
 * config, description, hooks/<имя>.sample, info/exclude, objects/{info,pack} и
 * refs/{heads,tags} (байты config и HEAD сверены с git 2.53.0 побайтово),
 * а голый репозиторий — ту же раскладку прямо в <dir>. Своё хранилище
 * (objects.idx + objects.bin + refs.list) остаётся, но только по ЯВНОМУ
 * флагу --server: gitsignals проверяет «-d $REPO/.git» и пишет свои файлы
 * внутрь .git, поэтому дроп-ин требует раскладки git, а не нашей.
 *
 * Правила git 2.53.0, снятые пробами build/minigit-24_probe_{a,b,c}.log
 * (LC_ALL=C, пустой HOME и GIT_CONFIG_NOSYSTEM=1 — иначе глобальный
 * init.defaultbranch=main этой машины подменяет встроенное имя):
 *   * встроенное имя начальной ветки — master (P23), HEAD — файл
 *     «ref: refs/heads/master\n» (P1); init.defaultBranch из -c его
 *     заменяет (P5b), -b/--initial-branch тоже (P4, P40, Z9);
 *   * без -b и без init.defaultBranch git печатает на stderr СОВЕТ из
 *     тринадцати строк (P23); -q глушит и совет, и «Initialized» (P3);
 *   * сообщение — абсолютный путь: «Initialized empty Git repository in
 *     /abs/dir/.git/\n» для рабочего каталога и «…/dir/\n» для голого
 *     (P1, P7b, P32, Z4); относительный путь и «..» приводятся к
 *     абсолютному виду;
 *   * повторный init — по наличию <gitdir>/HEAD: «Reinitialized existing
 *     Git repository in …» (P2, S2, S5), HEAD и config не переписываются
 *     (P35, R3), «-b» на существующем репозитории — предупреждение
 *     «warning: re-init: ignored --initial-branch=<имя>» и код 0 (P36);
 *     каталог .git с одним config (без HEAD) — это НОВЫЙ репозиторий (S3);
 *   * config рабочего каталога — пять строк (92 байта), голого — три
 *     (66 байт, без logallrefupdates); HEAD/config/description/exclude —
 *     0666 & ~umask, каталоги и хуки — 0777 & ~umask (P28);
 *   * имя каталога, занятое файлом, — «fatal: cannot mkdir <путь>:
 *     File exists» и 128 (P11);
 *   * «-c init.defaultBranch=» (пусто) и недопустимое имя — «fatal: invalid
 *     branch name: init.defaultBranch = <значение>», 128 (P38, P39);
 *     «init -b "a b"» — «fatal: invalid initial branch name: 'a b'», 128
 *     (P15); «-b» без значения — «error: switch `b' requires a value», 129
 *     (P41);
 *   * init без каталога — текущий каталог (P31, Z12), у мини-гита это
 *     store_dir(): -C, иначе MINIGIT_DIR, иначе «.»;
 *   * «-c core.bare=true» на config не влияет (P6b): init пишет свой
 *     config заново.
 *
 * Срез 30 (долг C-6) довёл init до git по всем четырём пунктам. Правила
 * сняты пробами build/s30probe1..14 (git 2.53.0, LC_ALL=C, пустой HOME,
 * GIT_CONFIG_NOSYSTEM=1):
 *   * ШАБЛОНЫ (A). git кладёт в новый репозиторий содержимое каталога
 *     шаблонов байт в байт: description (73 байта), info/exclude (240) и
 *     hooks/<имя>.sample (14 файлов, 25 827 байт). Права у файлов два
 *     вида: исполняемые источники — 0777 & ~umask, прочие — 0666 & ~umask
 *     (P1: хуки 775, config 664 при umask 002). Теперь это вшито на сборке
 *     (tools/gen_templates.py → minigit/templates.h); при наличии шаблонов
 *     на машине — байты git, иначе прежние заглушки и отметка
 *     MINIGIT_TPL_BUILTIN_STUBS. $GIT_TEMPLATE_DIR и --template=<каталог>
 *     заменяют шаблон целиком (P1d, P9a), пустой --template= оставляет
 *     репозиторий БЕЗ description, hooks/ и info/ (P11b), несуществующий
 *     каталог — «warning: templates not found in <путь>» и тоже без них
 *     (P1f);
 *   * ПОВТОРНЫЙ INIT (B). Существующий config не выбрасывается: git СТАВИТ
 *     четыре ключа — core.repositoryformatversion=0, core.filemode (по пробе
 *     ФС), core.bare (по флагу --bare) и core.logallrefupdates=true только
 *     если ключа ЕЩЁ НЕТ и репозиторий не голый (P2a-P2k, P3a-P3g, P8a-P8e).
 *     Найденный в секции [core] ключ переписывается канонической строкой
 *     «\tключ = значение» (P12a: «   Bare   =   false» → «\tbare = false»,
 *     комментарий в строке при этом теряется — P12b); недостающий
 *     дописывается сразу после ПОСЛЕДНЕЙ строки ключа секции, до пустых
 *     строк и комментариев (P13a-P13b), а если секции [core] нет — заводится
 *     в конце файла (P8c); файл без завершающего перевода строки получает
 *     его (P8d); повтор ключа в секции — «warning: core.<ключ> has multiple
 *     values» и «fatal: could not set 'core.<ключ>' to '<значение>'», 128
 *     (P12c); пустой файл и отсутствующий получают канонический текст
 *     (P2c, P2d);
 *   * CORE.FILEMODE (C). Проба файловой системы: создать в gitdir файл с
 *     правами 0777 и посмотреть, остался ли бит исполнения. Значение из -c и
 *     из глобального config git ИГНОРИРУЕТ (P6a, P6b), а прежнее значение в
 *     config переписывает (P2h: false → true). Замер strace (450 системных
 *     вызовов свежего init): сам git 2.53.0 на Linux пробы исполняемости НЕ
 *     делает и пишет true — у него она осталась в clone; наш драйвер пробу
 *     делает, на этой ФС результат тот же (true), а на ФС без бита
 *     исполнения мы напишем false;
 *   * ПУТЬ В СООБЩЕНИИ (E). realpath(3): символические ссылки
 *     РАЗВОРАЧИВАЮТСЯ — init через симлинк на каталог печатает реальный путь,
 *     и при свежем init (P7a), и при повторном (P7b, P7d), и у голого
 *     репозитория (P7e); «..» и «.» убираются (P7h);
 *   * USAGE (D). «git init -h» — 21 строка списка опций в stdout и код 129
 *     (P4a); незнакомый флаг — «error: unknown option `…'» и ТО ЖЕ usage в
 *     stderr (P4b); лишний аргумент — КОРОТКАЯ форма из пяти строк с
 *     отступом в девять пробелов, без блока опций и без строки ошибки
 *     (P13, P14); «--bare=1» — «error: option `bare' takes no value» (P9e);
 *     «--template» без значения — «error: option `template' requires a
 *     value» (P13); пустое имя каталога — «fatal: cannot mkdir : No such file
 *     or directory», 128 (P14).
 *
 * Осталось расхождением (названо в отчёте среза 30 и в стенде 41):
 * сокращения длинных опций (git принимает --tem=, --init=, P9c) не
 * поддержаны, они дают 129; --separate-git-dir, --object-format (кроме sha1),
 * --ref-format (кроме files) и --shared — отказ 129 с причиной; недопустимый
 * boolean в core.bare роняет git-init («fatal: bad boolean config value»,
 * P10a), у нас чтение config мягче; блокировки config.lock при правке нет.
 */

/* Каталоги раскладки git init — в порядке создания (родители раньше).
 * refs/ git создаёт сам, а info/ и hooks/ приходят из шаблона (поэтому
 * разделены); objects/ ставится ПОСЛЕ проверки имени ветки (проба
 * build/minigit-24_probe_a, случай 22-b-invalid: при недопустимом имени git
 * успевает создать .git, config, description, hooks/, info/exclude и
 * refs/{heads,tags}, а objects/ и HEAD — уже нет). */
static const char *const init_dirs_refs[] = {
    "refs", "refs/heads", "refs/tags", NULL
};

static const char *const init_dirs_objects[] = {
    "objects", "objects/info", "objects/pack", NULL
};

/* Текст config для отсутствующего или ПУСТОГО файла: 92 байта у рабочего
 * каталога, 66 у голого (пробы P1, P7b) — с подставленным filemode. */
static char *init_config_text(int bare, int filemode, size_t *out_len)
{
    const char *fm = filemode ? "true" : "false";
    char *text = xmalloc(256);
    int n;

    if (bare)
        n = snprintf(text, 256,
                     "[core]\n"
                     "\trepositoryformatversion = 0\n"
                     "\tfilemode = %s\n"
                     "\tbare = true\n", fm);
    else
        n = snprintf(text, 256,
                     "[core]\n"
                     "\trepositoryformatversion = 0\n"
                     "\tfilemode = %s\n"
                     "\tbare = false\n"
                     "\tlogallrefupdates = true\n", fm);
    *out_len = (size_t)n;
    return text;
}

/* Совет про имя начальной ветки — 586 байт, тринадцать строк (P23). */
static const char init_hint[] =
    "hint: Using 'master' as the name for the initial branch. This default branch name\n"
    "hint: will change to \"main\" in Git 3.0. To configure the initial branch name\n"
    "hint: to use in all of your new repositories, which will suppress this warning,\n"
    "hint: call:\n"
    "hint:\n"
    "hint: \tgit config --global init.defaultBranch <name>\n"
    "hint:\n"
    "hint: Names commonly chosen instead of 'master' are 'main', 'trunk' and\n"
    "hint: 'development'. The just-created branch can be renamed via this command:\n"
    "hint:\n"
    "hint: \tgit branch -m <name>\n"
    "hint:\n"
    "hint: Disable this message with \"git config set advice.defaultBranchName false\"\n";

/* Лексическая нормализация абсолютного пути: «.» и «..» убираются, ничего
 * больше не трогается. Это ЗАПАСНОЙ путь — realpath не смог (например,
 * каталога ещё нет). */
static char *init_lexical_path(const char *path)
{
    char cwd[PATH_MAX];
    char *full;
    char **parts = NULL;
    size_t count = 0;
    size_t cap = 0;
    char *cursor;
    char *out;
    size_t len = 1;
    size_t pos = 0;
    size_t i;

    if (path[0] == '/') {
        full = xstrdup(path);
    } else {
        size_t cwd_len;
        size_t path_len = strlen(path);

        if (getcwd(cwd, sizeof(cwd)) == NULL)
            return xstrdup(path);
        cwd_len = strlen(cwd);
        full = xmalloc(cwd_len + path_len + 2);
        memcpy(full, cwd, cwd_len);
        full[cwd_len] = '/';
        memcpy(full + cwd_len + 1, path, path_len + 1);
    }
    cursor = full;
    while (*cursor != '\0') {
        char *start;

        while (*cursor == '/')
            cursor++;
        if (*cursor == '\0')
            break;
        start = cursor;
        while (*cursor != '\0' && *cursor != '/')
            cursor++;
        if (*cursor == '/')
            *cursor++ = '\0';
        if (strcmp(start, ".") == 0)
            continue;
        if (strcmp(start, "..") == 0) {
            if (count > 0)
                count--;
            continue;
        }
        if (count == cap) {
            cap = cap > 0 ? cap * 2 : 16;
            parts = xrealloc(parts, cap * sizeof(*parts));
        }
        parts[count++] = start;
    }
    for (i = 0; i < count; i++)
        len += strlen(parts[i]) + 1;
    out = xmalloc(len + 1);
    out[0] = '\0';
    for (i = 0; i < count; i++) {
        size_t plen = strlen(parts[i]);

        out[pos++] = '/';
        memcpy(out + pos, parts[i], plen);
        pos += plen;
        out[pos] = '\0';
    }
    if (pos == 0) {
        out[pos++] = '/';
        out[pos] = '\0';
    }
    free(parts);
    free(full);
    return out;
}

/* Абсолютный путь для сообщения git: realpath(3). Символические ссылки в
 * пути РАЗВОРАЧИВАЮТСЯ — так делает git (пробы P7a, P7b, P7d, P7e: init
 * через симлинк на каталог печатает реальный путь, а не тот, что передан),
 * «.» и «..» убираются (P7h). К моменту печати каталог уже создан, поэтому
 * realpath успевает; если всё же не смог (путь исчез, нет прав), работает
 * лексическая нормализация. */
static char *init_abs_path(const char *path)
{
    char *resolved = realpath(path, NULL);

    if (resolved != NULL)
        return resolved;
    return init_lexical_path(path);
}

/* mkdir -p с ТЕКСТОМ git init: «fatal: cannot mkdir <путь>: <причина>»
 * (без кавычек вокруг пути — проба P11/P14: «cannot mkdir : No such file or
 * directory» на пустом имени). */
static void init_mkdir_p(const char *path)
{
    char *copy;
    char *p;

    if (path[0] == '\0')
        fatal("cannot mkdir %s: %s", path, strerror(ENOENT));
    copy = xstrdup(path);
    for (p = copy + 1; ; p++) {
        char saved;

        if (*p != '/' && *p != '\0')
            continue;
        saved = *p;
        *p = '\0';
        if (mkdir(copy, 0777) != 0 && errno != EEXIST)
            fatal("cannot mkdir %s: %s", copy, strerror(errno));
        *p = saved;
        if (saved == '\0')
            break;
    }
    free(copy);
}

/* Имя начальной ветки по правилам git: refs/heads/<имя> проходит
 * ref_name_valid (правила check_refname_format без флагов), плюс git не
 * принимает одиночный «@» и пустое имя (пробы P15, P38-P40). */
static int init_branch_valid(const char *name)
{
    static const char prefix[] = "refs/heads/";
    size_t len = strlen(name);
    char *full;
    int ok;

    if (len == 0 || strcmp(name, "@") == 0)
        return 0;
    full = xmalloc(sizeof(prefix) + len);
    memcpy(full, prefix, sizeof(prefix) - 1);
    memcpy(full + sizeof(prefix) - 1, name, len + 1);
    ok = ref_name_valid(full, strlen(full)) == 1;
    free(full);
    return ok;
}

/* Файл с содержимым и правами; существующий не трогаем (у git init
 * переписывает только отсутствующее). */
static void create_with_mode(const char *path, const char *data, size_t len,
                             mode_t mode)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, mode);
    size_t done = 0;

    if (fd < 0) {
        if (errno == EEXIST)
            return;
        fatal("cannot create '%s': %s", path, strerror(errno));
    }
    while (done < len) {
        ssize_t n = write(fd, data + done, len - done);

        if (n < 0) {
            int saved = errno;

            if (saved == EINTR)
                continue;
            close(fd);
            fatal("cannot write '%s': %s", path, strerror(saved));
        }
        done += (size_t)n;
    }
    close(fd);
}

/* Строка «ref: refs/heads/<ветка>\n» в свежий буфер. */
static char *init_head_text(const char *branch, size_t *len)
{
    static const char prefix[] = "ref: refs/heads/";
    size_t plen = sizeof(prefix) - 1;
    size_t blen = strlen(branch);
    char *text = xmalloc(plen + blen + 2);

    memcpy(text, prefix, plen);
    memcpy(text + plen, branch, blen);
    text[plen + blen] = '\n';
    text[plen + blen + 1] = '\0';
    *len = plen + blen + 1;
    return text;
}

/* ------------------------------------------------- шаблоны init (срез 30)
 *
 * Содержимое шаблона (description, info/exclude, hooks/<имя>.sample) git
 * байт в байт из каталога шаблонов, а права файлов зависят от исполняемости
 * ИСТОЧНИКА: 0777 & ~umask у исполняемых, 0666 & ~umask у прочих (проба P1:
 * хуки 775 и config 664 при umask 002; P11a: файл шаблона 0600 → 664, 0700 →
 * 775). Каталоги — 0777 & ~umask; симлинки копируются симлинками (P11a).
 * Каталог info/ появляется только вместе с info/exclude, hooks/ — только со
 * своими файлами: с пустым --template= их у git НЕТ (проба P11b).
 */

/* Файл шаблона; существующий не трогаем (как git, проба P11c). */
static void init_tpl_file(const char *path, const char *data, unsigned long len,
                          int exec)
{
    create_with_mode(path, data, (size_t)len, exec ? 0777 : 0666);
}

/* info/exclude из шаблона. */
static void init_tpl_info(const char *gitdir, const char *data,
                          unsigned long len)
{
    char *dir = join_path(gitdir, "info");
    char *path;

    if (mkdir(dir, 0777) != 0 && errno != EEXIST)
        fatal("cannot mkdir %s: %s", dir, strerror(errno));
    path = join_path(dir, "exclude");
    init_tpl_file(path, data, len, 0);
    free(path);
    free(dir);
}

/* Хуки из таблицы встроенного шаблона. */
static void init_tpl_hooks(const char *gitdir, const struct mg_tpl_file *hooks)
{
    char *dir;
    char *path;
    size_t i;

    if (hooks[0].name == NULL)
        return;
    dir = join_path(gitdir, "hooks");
    if (mkdir(dir, 0777) != 0 && errno != EEXIST)
        fatal("cannot mkdir %s: %s", dir, strerror(errno));
    for (i = 0; hooks[i].name != NULL; i++) {
        path = join_path(dir, hooks[i].name);
        init_tpl_file(path, hooks[i].data, hooks[i].len, hooks[i].exec);
        free(path);
    }
    free(dir);
}

/* Встроенный шаблон: байты шаблонов git, вшитые на сборке
 * (minigit/templates.h). Пустая часть (нет description или info/exclude в
 * шаблонах машины) просто пропускается. */
static void init_tpl_builtin(const char *gitdir)
{
    char *path;

    if (MINIGIT_TPL_DESCRIPTION_LEN > 0) {
        path = join_path(gitdir, "description");
        init_tpl_file(path, mg_tpl_description, MINIGIT_TPL_DESCRIPTION_LEN, 0);
        free(path);
    }
    if (MINIGIT_TPL_EXCLUDE_LEN > 0)
        init_tpl_info(gitdir, mg_tpl_exclude, MINIGIT_TPL_EXCLUDE_LEN);
    init_tpl_hooks(gitdir, mg_tpl_hooks);
}

/* Файл целиком; NULL — файла нет (errno сохранён). */
static char *init_read_file(const char *path, size_t *out_len)
{
    struct stat st;
    char *data;
    size_t done = 0;
    int fd = open(path, O_RDONLY);

    if (fd < 0)
        return NULL;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        return NULL;
    }
    data = xmalloc((size_t)st.st_size + 1);
    while (done < (size_t)st.st_size) {
        ssize_t n = read(fd, data + done, (size_t)st.st_size - done);

        if (n < 0) {
            if (errno == EINTR)
                continue;
            close(fd);
            free(data);
            return NULL;
        }
        if (n == 0)
            break;
        done += (size_t)n;
    }
    close(fd);
    data[done] = '\0';
    *out_len = done;
    return data;
}

/* Один файл каталога шаблона → в gitdir. */
static void init_tpl_copy_file(const char *src, const char *dst)
{
    struct stat st;
    char *data;
    size_t len = 0;

    if (lstat(src, &st) != 0)
        return;
    if (S_ISLNK(st.st_mode)) {
        char *target = xmalloc((size_t)st.st_size + 2);
        ssize_t n = readlink(src, target, (size_t)st.st_size + 1);

        if (n >= 0) {
            target[n] = '\0';
            if (symlink(target, dst) != 0 && errno != EEXIST)
                fatal("cannot create symlink '%s': %s", dst, strerror(errno));
        }
        free(target);
        return;
    }
    if (!S_ISREG(st.st_mode))
        return;
    data = init_read_file(src, &len);
    if (data == NULL)
        return;
    init_tpl_file(dst, data, (unsigned long)len, (st.st_mode & 0111) != 0);
    free(data);
}

/* Каталог шаблона целиком: обход каталога, подкаталоги — рекурсивно. */
static void init_tpl_copy_dir(const char *src, const char *dst)
{
    DIR *dirp = opendir(src);
    struct dirent *de;

    if (dirp == NULL)
        return;
    if (mkdir(dst, 0777) != 0 && errno != EEXIST) {
        closedir(dirp);
        fatal("cannot mkdir %s: %s", dst, strerror(errno));
    }
    while ((de = readdir(dirp)) != NULL) {
        struct stat st;
        char *sp;
        char *dp;
        int is_dir;

        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;
        sp = join_path(src, de->d_name);
        dp = join_path(dst, de->d_name);
        is_dir = lstat(sp, &st) == 0 && S_ISDIR(st.st_mode);
        if (is_dir)
            init_tpl_copy_dir(sp, dp);
        else
            init_tpl_copy_file(sp, dp);
        free(sp);
        free(dp);
    }
    closedir(dirp);
}

/* Шаблон целиком. tpl == NULL — встроенный (сборка), "" — шаблона нет
 * (--template=; у git тогда ни description, ни hooks/, ни info/ — P11b),
 * иначе каталог: несуществующий даёт предупреждение git и тоже ничего не
 * копирует (P1f). */
static void init_write_templates(const char *gitdir, const char *tpl)
{
    struct stat st;

    if (tpl == NULL) {
        init_tpl_builtin(gitdir);
        return;
    }
    if (tpl[0] == '\0')
        return;
    if (stat(tpl, &st) != 0 || !S_ISDIR(st.st_mode)) {
        fprintf(stderr, "warning: templates not found in %s\n", tpl);
        return;
    }
    init_tpl_copy_dir(tpl, gitdir);
}

/* --------------------------------------------- повторный init: config (срез 30)
 *
 * git не выбрасывает существующий config, а ПРАВИТ его: ключи
 * core.repositoryformatversion, core.filemode и core.bare ставятся всегда,
 * core.logallrefupdates — только если его ещё нет и репозиторий не голый
 * (пробы P2a-P2k, P3a-P3g, P8a-P8e). Строка ключа в секции [core]
 * переписывается канонически — «\tключ = значение» (P12a: «   Bare   =
 * false» → «\tbare = false», комментарий в строке теряется — P12b);
 * недостающий ключ дописывается сразу ПОСЛЕ последней строки ключа секции,
 * до пустых строк и комментариев (P13a, P13b); нет секции [core] — она
 * заводится в конце файла (P8c); файл без завершающего перевода строки его
 * получает (P8d); повтор ключа — предупреждение, отказ 128, файл не меняется
 * (P12c).
 */
struct init_cfg {
    char **lines;               /* строки без '\n' */
    size_t count;
    size_t cap;
};

static void init_cfg_insert(struct init_cfg *c, size_t at, char *line)
{
    if (c->count == c->cap) {
        c->cap = c->cap > 0 ? c->cap * 2 : 16;
        c->lines = xrealloc(c->lines, c->cap * sizeof(*c->lines));
    }
    if (at < c->count)
        memmove(c->lines + at + 1, c->lines + at,
                (c->count - at) * sizeof(*c->lines));
    c->lines[at] = line;
    c->count++;
}

static void init_cfg_push(struct init_cfg *c, const char *line, size_t len)
{
    char *copy = xmalloc(len + 1);

    memcpy(copy, line, len);
    copy[len] = '\0';
    init_cfg_insert(c, c->count, copy);
}

static void init_cfg_release(struct init_cfg *c)
{
    size_t i;

    for (i = 0; i < c->count; i++)
        free(c->lines[i]);
    free(c->lines);
    c->lines = NULL;
    c->count = 0;
    c->cap = 0;
}

/* Деление файла на строки: последняя может быть без '\n'. */
static void init_cfg_parse(struct init_cfg *c, const char *data, size_t len)
{
    size_t pos = 0;

    while (pos < len) {
        const char *nl = memchr(data + pos, '\n', len - pos);
        size_t end = nl != NULL ? (size_t)(nl - data) : len;

        init_cfg_push(c, data + pos, end - pos);
        pos = end + 1;
    }
}

static int init_cfg_ci_equal(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        char ca = *a;
        char cb = *b;

        if (ca >= 'A' && ca <= 'Z')
            ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z')
            cb = (char)(cb - 'A' + 'a');
        if (ca != cb)
            return 0;
        a++;
        b++;
    }
    return *a == *b;
}

/* Заголовок секции: «[core]» → "core"; подсекция — отдельным флагом. */
static int init_cfg_header(const char *line, char *name, size_t cap, int *sub)
{
    const char *p = line;
    size_t n = 0;

    while (*p == ' ' || *p == '\t')
        p++;
    if (*p != '[')
        return 0;
    p++;
    while (*p != '\0' && *p != ']' && *p != ' ' && *p != '\t') {
        if (n + 1 < cap)
            name[n++] = *p;
        p++;
    }
    name[n] = '\0';
    *sub = *p != ']';
    return 1;
}

/* Имя ключа строки: до «=», пробела или конца строки (0 — это не ключ). */
static int init_cfg_key(const char *line, char *name, size_t cap)
{
    const char *p = line;
    size_t n = 0;

    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == '\0' || *p == '#' || *p == ';' || *p == '[')
        return 0;
    while (*p != '\0' && *p != '=' && *p != ' ' && *p != '\t') {
        if (n + 1 < cap)
            name[n++] = *p;
        p++;
    }
    name[n] = '\0';
    return n > 0;
}

/* Где ключ в секции [core] и куда дописывать недостающий. */
struct init_cfg_loc {
    int have_section;
    size_t insert_at;
    int have_key;
    size_t first;
    int multiple;
};

static void init_cfg_locate(struct init_cfg *c, const char *key,
                            struct init_cfg_loc *loc)
{
    char name[128];
    int sub = 0;
    int in_core = 0;
    size_t i;

    memset(loc, 0, sizeof(*loc));
    loc->insert_at = c->count;
    for (i = 0; i < c->count; i++) {
        if (init_cfg_header(c->lines[i], name, sizeof(name), &sub)) {
            if (in_core)
                break;                  /* секция [core] кончилась */
            if (!sub && init_cfg_ci_equal(name, "core")) {
                in_core = 1;
                loc->have_section = 1;
                loc->insert_at = i + 1; /* пустая секция: сразу за заголовком */
            }
            continue;
        }
        if (!in_core)
            continue;
        if (!init_cfg_key(c->lines[i], name, sizeof(name)))
            continue;
        loc->insert_at = i + 1;         /* после последней строки ключа */
        if (!init_cfg_ci_equal(name, key))
            continue;
        if (!loc->have_key) {
            loc->have_key = 1;
            loc->first = i;
        } else {
            loc->multiple = 1;
        }
    }
}

/* Поставить core.<key> = <value>: 0 — успех, 128 — повтор ключа (как git). */
static int init_cfg_set(struct init_cfg *c, const char *key, const char *value)
{
    struct init_cfg_loc loc;
    char *line;
    size_t need;

    init_cfg_locate(c, key, &loc);
    if (loc.have_key && loc.multiple) {
        fprintf(stderr, "warning: core.%s has multiple values\n", key);
        fprintf(stderr, "fatal: could not set 'core.%s' to '%s'\n", key, value);
        return 128;
    }
    need = strlen(key) + strlen(value) + 8;
    line = xmalloc(need);
    snprintf(line, need, "\t%s = %s", key, value);
    if (!loc.have_section) {
        init_cfg_push(c, "[core]", 6);
        init_cfg_insert(c, c->count, line);
    } else if (loc.have_key) {
        free(c->lines[loc.first]);
        c->lines[loc.first] = line;
    } else {
        init_cfg_insert(c, loc.insert_at, line);
    }
    return 0;
}

/* Запись файла целиком (существующие права сохраняются: O_TRUNC). */
static void init_write_file(const char *path, const char *data, size_t len)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    size_t done = 0;

    if (fd < 0)
        fatal("cannot create '%s': %s", path, strerror(errno));
    while (done < len) {
        ssize_t n = write(fd, data + done, len - done);

        if (n < 0) {
            int saved = errno;

            if (saved == EINTR)
                continue;
            close(fd);
            fatal("cannot write '%s': %s", path, strerror(saved));
        }
        done += (size_t)n;
    }
    close(fd);
}

/* config целиком: 0 — успех, 128 — повтор ключа. */
static int init_config_merge(const char *path, int bare, int filemode)
{
    const char *fm = filemode ? "true" : "false";
    struct init_cfg c;
    char *data;
    size_t len = 0;
    size_t i;
    int rc = 0;

    data = init_read_file(path, &len);
    if (data == NULL || len == 0) {
        size_t tlen = 0;
        char *text = init_config_text(bare, filemode, &tlen);

        if (data == NULL)
            create_with(path, text, tlen);  /* файла нет — O_EXCL */
        else
            init_write_file(path, text, tlen);
        free(text);
        free(data);
        return 0;
    }
    memset(&c, 0, sizeof(c));
    init_cfg_parse(&c, data, len);
    if ((rc = init_cfg_set(&c, "repositoryformatversion", "0")) == 0
            && (rc = init_cfg_set(&c, "filemode", fm)) == 0
            && (rc = init_cfg_set(&c, "bare", bare ? "true" : "false")) == 0
            && !bare) {
        struct init_cfg_loc loc;

        init_cfg_locate(&c, "logallrefupdates", &loc);
        if (!loc.have_key)
            rc = init_cfg_set(&c, "logallrefupdates", "true");
    }
    if (rc == 0) {
        size_t total = 0;
        size_t pos = 0;
        char *out;

        for (i = 0; i < c.count; i++)
            total += strlen(c.lines[i]) + 1;
        out = xmalloc(total + 1);
        for (i = 0; i < c.count; i++) {
            size_t l = strlen(c.lines[i]);

            memcpy(out + pos, c.lines[i], l);
            pos += l;
            out[pos++] = '\n';
        }
        out[pos] = '\0';
        /* Байты не изменились — файл не трогаем: повторный init на готовом
         * репозитории тогда не меняет .git (стенд 24 сверяет слепок). */
        if (pos != len || memcmp(out, data, len) != 0)
            init_write_file(path, out, pos);
        free(out);
    }
    init_cfg_release(&c);
    free(data);
    return rc;
}

/* Время каталога обратно: проба — временный файл, а повторный init на
 * готовом репозитории не должен менять .git (стенд 24 сверяет слепок путей,
 * размеров и mtime ДО и ПОСЛЕ). Содержимое каталога после пробы то же. */
static void init_restore_time(const char *path, const struct stat *before)
{
    struct timespec times[2];

    times[0] = before->st_atim;
    times[1] = before->st_mtim;
    utimensat(AT_FDCWD, path, times, 0);
}

/* Проба файловой системы на бит исполнения (долг C-6, пункт C): файл с
 * правами 0777 в gitdir; остался бит — filemode = true. Временный файл и
 * время каталога убираются за собой. Не удалось создать файл — считаем, что
 * бит держится (умолчание git на POSIX). */
static int init_filemode_probe(const char *gitdir)
{
    struct stat before;
    int have_before = stat(gitdir, &before) == 0;
    char name[64];
    int i;
    int result = 1;

    for (i = 0; i < 16; i++) {
        struct stat st;
        char *path;
        int fd;

        snprintf(name, sizeof(name), "fm%ld.%d", (long)getpid(), i);
        path = join_path(gitdir, name);
        fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0777);
        if (fd < 0) {
            int saved = errno;

            free(path);
            if (saved != EEXIST)
                break;
            continue;
        }
        if (fstat(fd, &st) == 0)
            result = (st.st_mode & S_IXUSR) != 0;
        close(fd);
        unlink(path);
        free(path);
        break;
    }
    if (have_before)
        init_restore_time(gitdir, &before);
    return result;
}

/* Раскладка git: <dir>/.git (или сам <dir> у голого репозитория). */
static int init_git_layout(const char *dir, const char *branch_arg,
                           const char *cfg_branch, int bare, int quiet,
                           const char *tpl)
{
    struct stat st;
    char *gitdir = bare ? xstrdup(dir) : join_path(dir, ".git");
    char *head_path;
    char *config_path;
    char *path;
    char *head_text;
    const char *branch;
    size_t head_len = 0;
    int reinit = 0;
    int show_hint = 0;
    int filemode;
    size_t i;

    /* Каталог занят файлом или висячим симлинком: у git «fatal: cannot mkdir
     * <путь>: File exists» и код 128 (пробы P11, P13f, P13g). */
    if (lstat(dir, &st) == 0 && (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode))) {
        fprintf(stderr, "fatal: cannot mkdir %s: File exists\n", dir);
        free(gitdir);
        return 128;
    }
    init_mkdir_p(dir);
    if (!bare && mkdir(gitdir, 0777) != 0 && errno != EEXIST)
        fatal("cannot mkdir %s: %s", gitdir, strerror(errno));
    head_path = join_path(gitdir, "HEAD");
    if (stat(head_path, &st) == 0)
        reinit = 1;
    /* Шаблон — как у git, ДО проверки имени ветки: байты git (или каталог
     * --template/$GIT_TEMPLATE_DIR). refs/ git создаёт сам. */
    init_write_templates(gitdir, tpl);
    for (i = 0; init_dirs_refs[i] != NULL; i++) {
        path = join_path(gitdir, init_dirs_refs[i]);
        if (mkdir(path, 0777) != 0 && errno != EEXIST)
            fatal("cannot mkdir %s: %s", path, strerror(errno));
        free(path);
    }
    /* config: канонический текст свежего репозитория либо правка
     * существующего (долг C-6, пункт B). filemode — по пробе ФС (пункт C). */
    filemode = init_filemode_probe(gitdir);
    config_path = join_path(gitdir, "config");
    if (init_config_merge(config_path, bare, filemode) != 0) {
        free(config_path);
        free(head_path);
        free(gitdir);
        return 128;
    }
    free(config_path);
    /* Имя ветки проверяется ПОСЛЕ шаблона и config, но ДО objects/ и HEAD —
     * так же, как у git (проба 22-b-invalid: часть раскладки уже на диске).
     * На готовом репозитории не проверяется вовсе: «-b» там игнорируется с
     * предупреждением (P36), а init.defaultBranch молчит (пробы 24, 25). */
    if (reinit) {
        if (branch_arg != NULL)
            fprintf(stderr, "warning: re-init: ignored --initial-branch=%s\n",
                    branch_arg);
        branch = "master";      /* HEAD уже есть: значение не используется */
    } else if (branch_arg != NULL) {
        if (!init_branch_valid(branch_arg)) {
            fprintf(stderr, "fatal: invalid initial branch name: '%s'\n",
                    branch_arg);
            free(head_path);
            free(gitdir);
            return 128;
        }
        branch = branch_arg;
    } else if (cfg_branch != NULL) {
        if (!init_branch_valid(cfg_branch)) {
            fprintf(stderr,
                    "fatal: invalid branch name: init.defaultBranch = %s\n",
                    cfg_branch);
            free(head_path);
            free(gitdir);
            return 128;
        }
        branch = cfg_branch;
    } else {
        branch = "master";
        show_hint = 1;
    }
    for (i = 0; init_dirs_objects[i] != NULL; i++) {
        path = join_path(gitdir, init_dirs_objects[i]);
        if (mkdir(path, 0777) != 0 && errno != EEXIST)
            fatal("cannot mkdir '%s': %s", path, strerror(errno));
        free(path);
    }
    head_text = init_head_text(branch, &head_len);
    create_with(head_path, head_text, head_len);
    free(head_text);
    if (!quiet) {
        char *abs = init_abs_path(gitdir);

        printf("%s Git repository in %s/\n",
               reinit ? "Reinitialized existing" : "Initialized empty", abs);
        free(abs);
    }
    /* Совет про имя ветки — только у СВЕЖЕГО репозитория и только когда имя
     * не задано ни -b, ни init.defaultBranch; -q глушит и его (P3, S1). */
    if (show_hint && !quiet)
        fputs(init_hint, stderr);
    free(head_path);
    free(gitdir);
    return 0;
}

/* Своё хранилище мини-гита (objects.idx + objects.bin + refs.list) — только
 * по ЯВНОМУ флагу --server: срез 35 сделал главной раскладку git. */
static int init_store_layout(const char *dir, const char *branch, int quiet)
{
    struct stat st;
    char *idx_path = join_path(dir, "objects.idx");
    char *bin_path = join_path(dir, "objects.bin");
    char *head_path = join_path(dir, "HEAD");
    char *refs_path = join_path(dir, "refs");
    char *list_path = join_path(dir, "refs.list");
    char *head_text;
    size_t head_len = 0;
    int rc = 0;

    /* Чужое непустое хранилище не трогаем: отказ до любых mkdir/write. */
    if (stat(idx_path, &st) == 0) {
        if (st.st_size > 0) {
            fprintf(stderr, "fatal: '%s' already exists and is not empty\n",
                    idx_path);
            rc = 1;
        }
    } else if (errno != ENOENT) {
        /* stat не смог: путь нечитаем — это тоже отказ, но код 1. */
        fprintf(stderr, "fatal: cannot stat '%s': %s\n", idx_path,
                strerror(errno));
        rc = 1;
    }
    if (rc == 0) {
        mkdir_p(dir);
        if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
            fprintf(stderr, "fatal: '%s' is not a directory\n", dir);
            rc = 1;
        }
    }
    if (rc == 0) {
        head_text = init_head_text(branch, &head_len);
        create_empty(idx_path);
        create_empty(bin_path);
        create_with(head_path, head_text, head_len);
        if (mkdir(refs_path, 0777) != 0 && errno != EEXIST)
            fatal("cannot create directory '%s': %s", refs_path,
                  strerror(errno));
        create_empty(list_path);
        free(head_text);
        if (!quiet)
            printf("Initialized empty " PROGRAM " repository in %s/\n", dir);
    }
    free(idx_path);
    free(bin_path);
    free(head_path);
    free(refs_path);
    free(list_path);
    return rc;
}

static void unsupported(const char *what, const char *why) MG_NORETURN;

/* Опция, которая принимает значение: «--имя=значение» или «--имя значение».
 * Возвращает 1, если аргумент ей соответствует; значение кладётся в value.
 * Без значения — одна строка ошибки и код 129, без usage (проба P13). */
static int init_opt_value(const char *arg, int argc, char **argv, int *index,
                          const char *name, const char **value)
{
    size_t len = strlen(name);

    if (strncmp(arg, name, len) != 0)
        return 0;
    if (arg[len] == '=') {
        *value = arg + len + 1;
        return 1;
    }
    if (arg[len] != '\0')
        return 0;
    if (*index + 1 >= argc) {
        fprintf(stderr, "error: option `%s' requires a value\n", name + 2);
        exit(129);
    }
    *value = argv[++*index];
    return 1;
}

/* boolean-опция с «=значением»: у git «error: option <имя> takes no value»
 * и код 129 без usage (проба P9e). */
static int init_opt_has_value(const char *arg, const char *name)
{
    size_t len = strlen(name);

    return strncmp(arg, name, len) == 0 && arg[len] == '=';
}

/* minigit init [-q|--quiet] [--bare] [--template=<каталог>]
 *               [-b <ветка>] [--object-format=sha1] [--ref-format=files]
 *               [--server] [<каталог>]
 *
 * -q/--quiet (срез 17) подавляет печать: у git — и «Initialized empty …», и
 * «Reinitialized existing …», и совет про имя ветки (P3, P36, S1);
 * --no-quiet его снимает (P9f: git принимает --[no-]quiet).
 * --bare/--no-bare — раскладка голого репозитория прямо в <каталоге> (без
 * слоя .git); --no-bare то же, что отсутствие флага (пробы P2g, P14).
 * -b/--initial-branch и -c init.defaultBranch меняют имя начальной ветки,
 * встроенное имя — master (P4, P5b, P23, P40).
 * --template=<каталог>, --no-template и $GIT_TEMPLATE_DIR — источник
 * шаблонов (срез 30): флаг перекрывает переменную, переменная — встроенные
 * шаблоны; «--template=» — БЕЗ шаблона (P11b), --no-template ничего не
 * меняет (P9b).
 * --object-format и --ref-format принимаются только со значениями, которые
 * мини-гит умеет (sha1 и files); прочие — «не поддержано» 129.
 * --server — СВОЁ хранилище мини-гита (objects.idx + objects.bin +
 * refs.list) вместо раскладки git: им пользуются стенды и инструменты,
 * которые работают с хранилищем сервера.
 */
/* ---- срез 31: сокращения длинных опций init ----------------------------
 *
 * Долг C-7. git (parse-options) принимает любой ОДНОЗНАЧНЫЙ префикс длинной
 * опции, а на неоднозначный отвечает отдельным текстом. Пробы
 * build/s31probe_m.log, n, o, p:
 *   * «--tem=», «--temp=», «--te=», «--t=» — это --template; «--init=»,
 *     «--ini=», «--i=» — --initial-branch; «--b=», «--ba=» — --bare;
 *     «--q» — --quiet; «--sh=», «--sha=» — --shared; «--sep=» —
 *     --separate-git-dir; «--o=» — --object-format; «--r=», «--re=» —
 *     --ref-format (уникальный префикс каждого);
 *   * неоднозначный префикс: «error: ambiguous option: <текст после -->» +
 *     «(could be --A or --B)», затем ПОЛНЫЙ usage в STDOUT и код 129 (M11);
 *     список — два последних совпадения в порядке таблицы (так у git выходит
 *     «--shared or --separate-git-dir» для «--s» и «--no-object-format or
 *     --no-ref-format» для «--n»);
 *   * незнакомый префикс: «error: unknown option `<текст>'» и полный usage в
 *     STDERR, код 129 (M18, M20, O1);
 *   * значение у boolean-опции: «error: option `<имя>' takes no value» и 129
 *     БЕЗ usage (M6, M17); у отрицательной формы в имя входит «no-»
 *     («--no-t=1» → «option `no-template' takes no value»);
 *   * «--no-<опция>» — сокращаемая отрицательная форма (--no-t, --no-o);
 *     у --shared отрицания нет: «--no-shared» — unknown option (P);
 *   * «--h» и «--he» — НЕ сокращение справки: unknown option (M18, M19).
 * Отличие от git: у «--no» и «--no-» (голый префикс отрицания) git печатает
 * в сообщении одно и то же имя дважды; у нас — обычная пара последних
 * совпадений. В стенде эти две формы не сверяются (названо в отчёте). */

struct init_long_opt {
    const char *name;           /* имя без «no-» */
    int takes_value;
    int negatable;
};

static const struct init_long_opt init_long_opts[] = {
    {"template", 1, 1},
    {"bare", 0, 1},
    {"shared", 1, 0},
    {"quiet", 0, 1},
    {"separate-git-dir", 1, 1},
    {"initial-branch", 1, 1},
    {"object-format", 1, 1},
    {"ref-format", 1, 1}
};

struct init_cand {
    char name[32];              /* «template» или «no-template» */
    const struct init_long_opt *opt;
    int unset;
};

/* Все совпадения префикса: положительные имена и, если опция это допускает,
 * отрицательные. Порядок — порядок таблицы, как у git. */
static int init_candidates(const char *token, size_t head,
                           struct init_cand *list)
{
    size_t k;
    int count = 0;

    for (k = 0; k < sizeof(init_long_opts) / sizeof(init_long_opts[0]); k++) {
        const struct init_long_opt *opt = &init_long_opts[k];
        size_t name_len = strlen(opt->name);
        int negative;

        for (negative = 0; negative < 2; negative++) {
            size_t full_len;

            if (negative && !opt->negatable)
                continue;
            full_len = name_len + (size_t)(negative ? 3 : 0);
            if (head == 0 || head > full_len)
                continue;
            if (negative)
                snprintf(list[count].name, sizeof(list[count].name),
                         "no-%s", opt->name);
            else
                snprintf(list[count].name, sizeof(list[count].name), "%s",
                         opt->name);
            if (strncmp(list[count].name, token, head) != 0)
                continue;
            list[count].opt = opt;
            list[count].unset = negative;
            count++;
        }
    }
    return count;
}

/* Развернуть одно «--<префикс>[=<значение>]» в каноническую форму и положить
 * в out. Отказы печатаются здесь же (коды и тексты как у git). */
static void init_expand_one(const char *arg, char **out, int *n,
                            int *skip_next)
{
    const char *token = arg + 2;
    const char *eq = strchr(token, '=');
    size_t head = eq != NULL ? (size_t)(eq - token) : strlen(token);
    struct init_cand list[16];
    int count = init_candidates(token, head, list);
    char *text;
    size_t need;

    if (count == 0) {
        fprintf(stderr, "error: unknown option \140%s'\n", token);
        usage_init_full(stderr);
        exit(129);
    }
    if (count > 1) {
        fprintf(stderr, "error: ambiguous option: %s (could be --%s or --%s)\n",
                token, list[count - 2].name, list[count - 1].name);
        usage_init_full(stdout);
        exit(129);
    }
    if (eq != NULL && (list[0].unset || !list[0].opt->takes_value)) {
        fprintf(stderr, "error: option \140%s' takes no value\n",
                list[0].name);
        exit(129);
    }
    need = strlen(list[0].name) + 3 + (eq != NULL ? strlen(eq) : 0);
    text = xmalloc(need);
    snprintf(text, need, "--%s%s", list[0].name, eq != NULL ? eq : "");
    out[(*n)++] = text;
    if (eq == NULL && !list[0].unset && list[0].opt->takes_value)
        *skip_next = 1;
}

/* Массив аргументов с каноническими именами длинных опций. «-h» и всё после
 * него копируется как есть: у git справка печатается сразу. */
static char **init_expand_long(int argc, char **argv, int *out_argc)
{
    char **out = xmalloc(sizeof(char *) * (size_t)(argc > 0 ? argc : 1));
    int n = 0;
    int i;
    int end_opts = 0;
    int skip_next = 0;

    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (skip_next) {
            out[n++] = argv[i];
            skip_next = 0;
            continue;
        }
        if (end_opts || strcmp(arg, "--") == 0 || arg[0] != '-'
            || arg[1] != '-' || arg[2] == '\0') {
            if (!end_opts && strcmp(arg, "--") == 0)
                end_opts = 1;
            out[n++] = argv[i];
            continue;
        }
        if (strcmp(arg, "-h") == 0) {
            while (i < argc)
                out[n++] = argv[i++];
            break;
        }
        /* «--server» — своя опция мини-гита, в таблице git её нет. */
        if (strcmp(arg, "--server") == 0) {
            out[n++] = argv[i];
            continue;
        }
        init_expand_one(arg, out, &n, &skip_next);
    }
    *out_argc = n;
    return out;
}
static int cmd_init(int argc, char **argv)
{
    int expanded_argc;
    char **expanded;
    const char *dir_arg = NULL;
    const char *branch_arg = NULL;
    const char *cfg_branch;
    const char *dir;
    const char *branch;
    const char *tpl_arg = NULL;
    const char *value;
    int tpl_given = 0;
    int bare = 0;
    int quiet = 0;
    int server = 0;
    int end_opts = 0;
    int i;

    /* Срез 31 (долг C-7): сокращения длинных опций разворачиваются в
     * канонические имена ДО разбора — сам разбор от этого не меняется. */
    expanded = init_expand_long(argc, argv, &expanded_argc);
    argc = expanded_argc;
    argv = expanded;

    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "-h") == 0) {
            /* У git usage уходит в STDOUT и код 129 (проба P4a). */
            usage_init_full(stdout);
            return 129;
        }
        if (!end_opts && strcmp(arg, "--bare") == 0) {
            bare = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--no-bare") == 0) {
            bare = 0;
            continue;
        }
        if (!end_opts && strcmp(arg, "--server") == 0) {
            server = 1;
            continue;
        }
        if (!end_opts && (strcmp(arg, "-q") == 0
                          || strcmp(arg, "--quiet") == 0)) {
            quiet = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--no-quiet") == 0) {
            quiet = 0;
            continue;
        }
        if (!end_opts && strcmp(arg, "--no-template") == 0) {
            /* Как у git: шаблон по умолчанию, поведение не меняется (P9b). */
            tpl_arg = NULL;
            tpl_given = 0;
            continue;
        }
        /* Срез 31: отрицательные формы опций, которые мини-гит принимает
         * только в значениях по умолчанию. Снять object-format/ref-format —
         * значит вернуться к sha1/files, то есть к тому, что и так есть;
         * снять separate-git-dir — к раскладке .git внутри каталога. У git все
         * эти формы работают (пробы P: --no-o, --no-r, --no-s, --no-i). */
        if (!end_opts && (strcmp(arg, "--no-object-format") == 0
                          || strcmp(arg, "--no-ref-format") == 0
                          || strcmp(arg, "--no-separate-git-dir") == 0))
            continue;
        if (!end_opts && strcmp(arg, "--no-initial-branch") == 0) {
            branch_arg = NULL;
            continue;
        }
        if (!end_opts && (init_opt_has_value(arg, "--bare")
                          || init_opt_has_value(arg, "--no-bare")
                          || init_opt_has_value(arg, "--quiet")
                          || init_opt_has_value(arg, "--no-quiet")
                          || init_opt_has_value(arg, "--no-template"))) {
            /* У git — одна строка ошибки без usage (пробы P9e, P9f). */
            size_t n = 0;

            while (arg[2 + n] != '=')
                n++;
            fprintf(stderr, "error: option `%.*s' takes no value\n",
                    (int)n, arg + 2);
            return 129;
        }
        if (!end_opts && init_opt_value(arg, argc, argv, &i, "--template",
                                        &value)) {
            tpl_arg = value;
            tpl_given = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "-b") == 0) {
            if (i + 1 >= argc) {
                /* У git — только эта строка и код 129, без usage (P41). */
                fputs("error: switch `b' requires a value\n", stderr);
                return 129;
            }
            branch_arg = argv[++i];
            continue;
        }
        if (!end_opts && init_opt_value(arg, argc, argv, &i,
                                        "--initial-branch", &value)) {
            branch_arg = value;
            continue;
        }
        if (!end_opts && strncmp(arg, "--initial-branch=", 17) == 0) {
            branch_arg = arg + 17;
            continue;
        }
        if (!end_opts && init_opt_value(arg, argc, argv, &i, "--object-format",
                                        &value)) {
            if (strcmp(value, "sha1") != 0)
                unsupported("--object-format=<hash>",
                            "ядро считает SHA-1: формат объекта пишется в "
                            "config и меняет всю базу объектов");
            continue;
        }
        if (!end_opts && init_opt_value(arg, argc, argv, &i, "--ref-format",
                                        &value)) {
            if (strcmp(value, "files") != 0)
                unsupported("--ref-format=<format>",
                            "ссылки лежат файлами (refs/ и packed-refs): "
                            "reftable требует своего формата базы");
            continue;
        }
        if (!end_opts && init_opt_value(arg, argc, argv, &i,
                                        "--separate-git-dir", &value))
            unsupported("--separate-git-dir",
                        "раскладка .git внутри каталога: файл-указатель .git "
                        "и вынесенный gitdir не поддержаны");
        if (!end_opts && strncmp(arg, "--shared", 8) == 0
                && (arg[8] == '\0' || arg[8] == '='))
            unsupported("--shared",
                        "права группы и core.sharedRepository не меняются: "
                        "файлы пишутся по umask");
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            unknown_flag(arg);
            usage_init_full(stderr);
            return 129;
        }
        if (dir_arg != NULL) {
            /* У git — короткая форма usage без строки ошибки (P14). */
            usage_init_short();
            return 129;
        }
        dir_arg = arg;
    }
    /* Каталог не назван — «здесь»: у git это текущий каталог (P31, Z12), а у
     * мини-гита его роль играет store_dir() (-C, иначе MINIGIT_DIR, иначе
     * «.»), иначе «-C <каталог> init» без аргумента (как у gitsignals) не
     * совпал бы с местом, куда смотрит остальная программа. */
    dir = dir_arg != NULL ? dir_arg : store_dir();
    /* Срез 71: init.defaultBranch берётся из ФАЙЛОВ (system, global и config
     * целевого каталога), «-c» по-прежнему поверх, «-b» — поверх всего. */
    cfg_init_target(dir, bare || server);
    cfg_branch = cfg_get("init.defaultBranch");
    /* Источник шаблонов: --template (флаг) → $GIT_TEMPLATE_DIR → встроенные
     * байты шаблонов git, вшитые при сборке. Пустая строка флага —
     * «без шаблона» (P11b). */
    if (!tpl_given) {
        const char *env = getenv("GIT_TEMPLATE_DIR");

        tpl_arg = env;
    }
    if (!server)
        return init_git_layout(dir, branch_arg, cfg_branch, bare, quiet,
                               tpl_arg);
    /* Своё хранилище: повторный init здесь по-прежнему отказ (правило среза
     * 8), поэтому имя ветки проверяется всегда. */
    if (branch_arg != NULL) {
        if (!init_branch_valid(branch_arg)) {
            fprintf(stderr, "fatal: invalid initial branch name: '%s'\n",
                    branch_arg);
            return 128;
        }
        branch = branch_arg;
    } else if (cfg_branch != NULL) {
        if (!init_branch_valid(cfg_branch)) {
            fprintf(stderr,
                    "fatal: invalid branch name: init.defaultBranch = %s\n",
                    cfg_branch);
            return 128;
        }
        branch = cfg_branch;
    } else {
        branch = "master";
    }
    return init_store_layout(dir, branch, quiet);
}

/* ---------- Срез 32 (долг C-8): fsck-проверка тела перед записью ----------
 *
 * git 2.53.0 проверяет тело ЛЮБОГО объекта, кроме blob, — ДО хеша и ДО
 * записи, причём и с -w, и без него (пробы build/s32probe_a.log, часть 2):
 * «hash-object -t tree -w --stdin» с мусорным телом отвечает 128, печатает
 * в stderr строки проверки и «fatal: refusing to create malformed object»,
 * SHA в stdout НЕ печатает, а в objects/ ничего не появляется. Порядок
 * проверен strace (проба E): при отказе — ни одного открытия внутри
 * .git/objects, у записываемого объекта tmp_obj_* открывается ПОСЛЕ
 * проверки. --literally проверку снимает (A11: пишет и мусор, git fsck
 * после этого ругается).
 *
 * Повторяются только достижимые на записи проверки, с теми же
 * идентификаторами, текстами и порядком строк (PROTOCOL, раздел 88).
 * fsck считает все отказы ошибками (как строгий режим: у git на этой
 * дорожке и предупреждения fsck роняют запись).
 *
 * Общий для трёх типов признак отказа — строка git
 *   error: object fails fsck: <id>: <текст>
 * у дерева перед ней бывает ещё строка разбора записи («error: too-short
 * tree object» и т. п.), у коммита и тега — нет. */

/* Строка отказа fsck у git: «object fails fsck: <id>: <текст>». */
static void fsck_error(const char *id, const char *text)
{
    fprintf(stderr, "error: object fails fsck: %s: %s\n", id, text);
}

/* Отказ разбора дерева: строка разбора записи плюс badTree, как у git. */
static int fsck_bad_tree(const char *inner)
{
    fprintf(stderr, "error: %s\n", inner);
    fsck_error("badTree", "cannot be parsed as a tree");
    return -1;
}

static int fsck_hex_digit(unsigned char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')
           || (c >= 'A' && c <= 'F');
}

static int fsck_sha1_hex40(const unsigned char *p)
{
    int i;

    for (i = 0; i < 40; i++)
        if (!fsck_hex_digit(p[i]))
            return 0;
    return 1;
}

/* Строка автора/теггера: «<имя> <email> <дата> <пояс>». Правила и порядок
 * проверок сняты с git 2.53.0 (пробы build/s32probe_{e,f,h,k}.log):
 *   * «<» в начале строки и «<» не после пробела — missingNameBeforeEmail и
 *     missingSpaceBeforeEmail (текст у них один и тот же);
 *   * «>» раньше «<» (или «>» без «<») — badName, а без обеих скобок —
 *     missingEmail; незакрытая скобка и скобки внутри email — badEmail;
 *   * после «>» обязателен пробел (missingSpaceBeforeDate);
 *   * дата: ведущий «0» при следующем не-пробеле — zeroPaddedDate; больше
 *     INT64_MAX — badDateOverflow; без цифр или без пробела после цифр —
 *     badDate (так git отвечает и на «1700000000» без пояса);
 *   * пояс: ровно «+|-» и четыре цифры до конца строки, иначе badTimezone.
 * *pp переводится за завершающий «\n» строки. */
static int fsck_ident(const unsigned char **pp, uint64_t *pleft)
{
    const unsigned char *p = *pp;
    uint64_t left = *pleft;
    uint64_t eol = 0;
    uint64_t lt = 0;
    uint64_t gt = 0;
    uint64_t i;
    uint64_t start;
    uint64_t value = 0;
    int have_lt = 0;
    int have_gt = 0;
    int overflow = 0;

    while (eol < left && p[eol] != '\n')
        eol++;
    if (eol >= left) {
        fsck_error("unterminatedHeader", "unterminated header");
        return -1;
    }
    if (p[0] == '<') {
        fsck_error("missingNameBeforeEmail",
                   "invalid author/committer line - missing space before "
                   "email");
        return -1;
    }
    for (i = 0; i < eol; i++) {
        if (!have_lt && p[i] == '<') {
            have_lt = 1;
            lt = i;
        }
        if (!have_gt && p[i] == '>') {
            have_gt = 1;
            gt = i;
        }
    }
    if (!have_lt) {
        if (have_gt) {
            fsck_error("badName", "invalid author/committer line - bad name");
            return -1;
        }
        fsck_error("missingEmail",
                   "invalid author/committer line - missing email");
        return -1;
    }
    if (have_gt && gt < lt) {
        fsck_error("badName", "invalid author/committer line - bad name");
        return -1;
    }
    /* lt > 0: случай p[0] == '<' разобран строкой выше. */
    if (p[lt - 1] != ' ') {
        fsck_error("missingSpaceBeforeEmail",
                   "invalid author/committer line - missing space before "
                   "email");
        return -1;
    }
    if (!have_gt) {
        fsck_error("badEmail", "invalid author/committer line - bad email");
        return -1;
    }
    for (i = lt + 1; i < gt; i++) {
        if (p[i] == '<' || p[i] == '>') {
            fsck_error("badEmail", "invalid author/committer line - bad email");
            return -1;
        }
    }
    if (gt + 1 >= eol || p[gt + 1] != ' ') {
        fsck_error("missingSpaceBeforeDate",
                   "invalid author/committer line - missing space before "
                   "date");
        return -1;
    }
    i = gt + 2;
    if (i < eol && p[i] == '0' && (i + 1 >= eol || p[i + 1] != ' ')) {
        fsck_error("zeroPaddedDate",
                   "invalid author/committer line - zero-padded date");
        return -1;
    }
    start = i;
    while (i < eol && p[i] >= '0' && p[i] <= '9') {
        uint64_t digit = (uint64_t)(p[i] - '0');

        if (value > (9223372036854775807ULL - digit) / 10)
            overflow = 1;
        else
            value = value * 10 + digit;
        i++;
    }
    if (i == start) {
        fsck_error("badDate", "invalid author/committer line - bad date");
        return -1;
    }
    if (overflow) {
        fsck_error("badDateOverflow",
                   "invalid author/committer line - date causes integer "
                   "overflow");
        return -1;
    }
    if (p[i] != ' ') {
        fsck_error("badDate", "invalid author/committer line - bad date");
        return -1;
    }
    i++;
    if (i >= eol || (p[i] != '+' && p[i] != '-')) {
        fsck_error("badTimezone",
                   "invalid author/committer line - bad time zone");
        return -1;
    }
    for (start = 1; start <= 4; start++) {
        if (i + start >= eol || p[i + start] < '0' || p[i + start] > '9') {
            fsck_error("badTimezone",
                       "invalid author/committer line - bad time zone");
            return -1;
        }
    }
    if (i + 5 != eol) {
        fsck_error("badTimezone",
                   "invalid author/committer line - bad time zone");
        return -1;
    }
    *pp = p + eol + 1;
    *pleft = left - eol - 1;
    return 0;
}

/* Значение строки «type» тега: ровно одно из blob/tree/commit/tag. */
static int fsck_tag_type_ok(const unsigned char *p, uint64_t len)
{
    if (len == 6 && memcmp(p, "commit", 6) == 0)
        return 1;
    if (len == 4 && memcmp(p, "blob", 4) == 0)
        return 1;
    if (len == 4 && memcmp(p, "tree", 4) == 0)
        return 1;
    if (len == 3 && memcmp(p, "tag", 3) == 0)
        return 1;
    return 0;
}

/* Имя тега git проверяет как имя ссылки с разрешённым одним уровнем
 * (check_refname_format + REFNAME_ALLOW_ONELEVEL): префикс refs/tags/
 * даёт те же правила компонентов, и проба K (24 формы) совпала с git
 * формой в форму. */
static int fsck_tag_name_ok(const unsigned char *name, uint64_t len)
{
    char *full;
    int ok;

    if (len == 0 || len > (uint64_t)INT_MAX - 10)
        return 0;
    full = xmalloc((size_t)len + 11);
    memcpy(full, "refs/tags/", 10);
    memcpy(full + 10, name, (size_t)len);
    full[10 + (size_t)len] = '\0';
    ok = ref_name_valid(full, len + 10) == 1;
    free(full);
    return ok;
}

/* Тег: object, type, tag, tagger — в этом порядке, дальше заголовки не
 * смотрятся (проба E: лишний «type» в хвосте не мешает). */
static int fsck_body_tag(const unsigned char *body, uint64_t len)
{
    const unsigned char *p = body;
    uint64_t left = len;
    uint64_t eol;

    if (len == 0 || body[len - 1] != '\n') {
        fsck_error("unterminatedHeader", "unterminated header");
        return -1;
    }
    if (left < 7 || memcmp(p, "object ", 7) != 0) {
        fsck_error("missingObject", "invalid format - expected 'object' line");
        return -1;
    }
    p += 7;
    left -= 7;
    if (left < 41 || !fsck_sha1_hex40(p) || p[40] != '\n') {
        fsck_error("badObjectSha1", "invalid 'object' line format - bad sha1");
        return -1;
    }
    p += 41;
    left -= 41;
    if (left < 5 || memcmp(p, "type ", 5) != 0) {
        fsck_error("missingTypeEntry", "invalid format - expected 'type' line");
        return -1;
    }
    p += 5;
    left -= 5;
    eol = 0;
    while (eol < left && p[eol] != '\n')
        eol++;
    if (!fsck_tag_type_ok(p, eol)) {
        fsck_error("badType", "invalid 'type' value");
        return -1;
    }
    p += eol + 1;
    left -= eol + 1;
    if (left < 4 || memcmp(p, "tag ", 4) != 0) {
        fsck_error("missingTagEntry", "invalid format - expected 'tag' line");
        return -1;
    }
    p += 4;
    left -= 4;
    eol = 0;
    while (eol < left && p[eol] != '\n')
        eol++;
    if (!fsck_tag_name_ok(p, eol)) {
        fprintf(stderr, "error: object fails fsck: badTagName: invalid "
                        "'tag' name: %.*s\n", (int)eol, (const char *)p);
        return -1;
    }
    p += eol + 1;
    left -= eol + 1;
    if (left < 7 || memcmp(p, "tagger ", 7) != 0) {
        fsck_error("missingTaggerEntry",
                   "invalid format - expected 'tagger' line");
        return -1;
    }
    p += 7;
    left -= 7;
    return fsck_ident(&p, &left);
}

/* Коммит: tree, parent*, author, committer. Второй author подряд — ошибка,
 * второй committer и любые строки после committer — нет (проба E). */
static int fsck_body_commit(const unsigned char *body, uint64_t len)
{
    const unsigned char *p = body;
    uint64_t left = len;

    if (len == 0 || body[len - 1] != '\n') {
        fsck_error("unterminatedHeader", "unterminated header");
        return -1;
    }
    if (left < 5 || memcmp(p, "tree ", 5) != 0) {
        fsck_error("missingTree", "invalid format - expected 'tree' line");
        return -1;
    }
    p += 5;
    left -= 5;
    if (left < 41 || !fsck_sha1_hex40(p) || p[40] != '\n') {
        fsck_error("badTreeSha1", "invalid 'tree' line format - bad sha1");
        return -1;
    }
    p += 41;
    left -= 41;
    while (left >= 7 && memcmp(p, "parent ", 7) == 0) {
        p += 7;
        left -= 7;
        if (left < 41 || !fsck_sha1_hex40(p) || p[40] != '\n') {
            fsck_error("badParentSha1",
                       "invalid 'parent' line format - bad sha1");
            return -1;
        }
        p += 41;
        left -= 41;
    }
    if (left < 7 || memcmp(p, "author ", 7) != 0) {
        fsck_error("missingAuthor", "invalid format - expected 'author' line");
        return -1;
    }
    p += 7;
    left -= 7;
    if (fsck_ident(&p, &left) != 0)
        return -1;
    if (left >= 7 && memcmp(p, "author ", 7) == 0) {
        fsck_error("multipleAuthors",
                   "invalid format - multiple 'author' lines");
        return -1;
    }
    if (left < 10 || memcmp(p, "committer ", 10) != 0) {
        fsck_error("missingCommitter",
                   "invalid format - expected 'committer' line");
        return -1;
    }
    p += 10;
    left -= 10;
    return fsck_ident(&p, &left);
}

/* Сортировка записей дерева как у git (base_name_compare): каталог
 * сравнивается так, будто его имя кончается «/». */
static int fsck_name_compare(const unsigned char *n1, uint64_t l1,
                             unsigned long m1, const unsigned char *n2,
                             uint64_t l2, unsigned long m2)
{
    uint64_t len = l1 < l2 ? l1 : l2;
    int cmp = memcmp(n1, n2, (size_t)len);
    unsigned char c1;
    unsigned char c2;

    if (cmp != 0)
        return cmp;
    c1 = l1 > len ? n1[len] : 0;
    c2 = l2 > len ? n2[len] : 0;
    if (c1 == 0 && (m1 & 0170000UL) == 0040000UL)
        c1 = '/';
    if (c2 == 0 && (m2 & 0170000UL) == 0040000UL)
        c2 = '/';
    if (c1 < c2)
        return -1;
    if (c1 > c2)
        return 1;
    return 0;
}

/* Имя «.git» в том виде, в каком его ловит git (пробы F, K): «.git» с
 * хвостом только из пробелов и точек (до разделителя NTFS ':' или слеша),
 * плюс короткое имя NTFS «git~<цифры>». HFS-варианты (невидимые символы
 * U+200C…U+200F) здесь не повторяются — в стенде их нет. */
static int fsck_name_is_dotgit(const unsigned char *name, uint64_t len)
{
    uint64_t i;

    if (len >= 4 && name[0] == '.' && (name[1] | 0x20) == 'g'
        && (name[2] | 0x20) == 'i' && (name[3] | 0x20) == 't') {
        for (i = 4; i < len; i++) {
            unsigned char c = name[i];

            if (c == ':' || c == '/' || c == '\\')
                return 1;
            if (c != ' ' && c != '.')
                return 0;
        }
        return 1;
    }
    if (len >= 3 && (name[0] | 0x20) == 'g' && (name[1] | 0x20) == 'i'
        && (name[2] | 0x20) == 't') {
        int saw_tilde = 0;

        for (i = 3; i < len; i++) {
            unsigned char c = name[i];

            if (c == ':' || c == '/' || c == '\\')
                return saw_tilde;
            if (c == '~') {
                if (saw_tilde)
                    return 0;
                saw_tilde = 1;
            } else if (c >= '0' && c <= '9') {
                if (!saw_tilde)
                    return 0;
            } else {
                return 0;
            }
        }
        return saw_tilde;
    }
    return 0;
}

/* Дерево: записи «<режим> <имя>\0<sha 20 байт>». Разбор как у git (проба
 * I/J): запись, в которой нет NUL или после NUL меньше 20 байт, — too-short;
 * режим без октальных цифр или без пробела после них — malformed mode;
 * пустое имя — empty filename. Признаки, увиденные до отказа разбора, НЕ
 * печатаются (проба J: «.git» + мусор дают только badTree). */
static int fsck_body_tree(const unsigned char *body, uint64_t len)
{
    const unsigned char *p = body;
    uint64_t left = len;
    const unsigned char *prev_name = NULL;
    uint64_t prev_len = 0;
    unsigned long prev_mode = 0;
    int have_prev = 0;
    int has_null_sha = 0;
    int has_full_path = 0;
    int has_dot = 0;
    int has_dotdot = 0;
    int has_dotgit = 0;
    int has_zero_pad = 0;
    int has_bad_mode = 0;
    int has_dup = 0;
    int not_sorted = 0;

    while (left > 0) {
        const unsigned char *nul = memchr(p, 0, (size_t)left);
        const unsigned char *name;
        uint64_t name_off;
        uint64_t name_start;
        uint64_t name_len;
        uint64_t i;
        unsigned long mode = 0;
        int digits = 0;
        int zero_sha = 1;

        if (nul == NULL)
            return fsck_bad_tree("too-short tree object");
        name_off = (uint64_t)(nul - p);
        if (name_off + 21 > left)
            return fsck_bad_tree("too-short tree object");
        for (i = 0; i < name_off; i++) {
            if (p[i] < '0' || p[i] > '7')
                break;
            mode = (mode << 3) | (unsigned long)(p[i] - '0');
            digits++;
        }
        if (digits == 0 || i >= name_off || p[i] != ' ')
            return fsck_bad_tree("malformed mode in tree entry");
        name_start = i + 1;
        name_len = name_off - name_start;
        name = p + name_start;
        if (name_len == 0)
            return fsck_bad_tree("empty filename in tree entry");
        for (i = 0; i < 20; i++) {
            if (nul[1 + i] != 0) {
                zero_sha = 0;
                break;
            }
        }
        if (zero_sha)
            has_null_sha = 1;
        if (memchr(name, '/', (size_t)name_len) != NULL)
            has_full_path = 1;
        if (name_len == 1 && name[0] == '.')
            has_dot = 1;
        if (name_len == 2 && name[0] == '.' && name[1] == '.')
            has_dotdot = 1;
        if (fsck_name_is_dotgit(name, name_len))
            has_dotgit = 1;
        if (p[0] == '0')
            has_zero_pad = 1;
        if (mode != 0100644UL && mode != 0100755UL && mode != 0120000UL
            && mode != 0040000UL && mode != 0160000UL)
            has_bad_mode = 1;
        if (have_prev) {
            if (prev_len == name_len
                && memcmp(prev_name, name, (size_t)name_len) == 0)
                has_dup = 1;
            if (fsck_name_compare(prev_name, prev_len, prev_mode, name,
                                  name_len, mode) > 0)
                not_sorted = 1;
        }
        prev_name = name;
        prev_len = name_len;
        prev_mode = mode;
        have_prev = 1;
        p = nul + 1 + 20;
        left -= name_off + 21;
    }
    /* Порядок строк — как у git (проба K): nullSha1, fullPathname, hasDot,
     * hasDotdot, hasDotgit, zeroPaddedFilemode, badFilemode,
     * duplicateEntries, treeNotSorted. */
    if (has_null_sha)
        fsck_error("nullSha1", "contains entries pointing to null sha1");
    if (has_full_path)
        fsck_error("fullPathname", "contains full pathnames");
    if (has_dot)
        fsck_error("hasDot", "contains '.'");
    if (has_dotdot)
        fsck_error("hasDotdot", "contains '..'");
    if (has_dotgit)
        fsck_error("hasDotgit", "contains '.git'");
    if (has_zero_pad)
        fsck_error("zeroPaddedFilemode", "contains zero-padded file modes");
    if (has_bad_mode)
        fsck_error("badFilemode", "contains bad file modes");
    if (has_dup)
        fsck_error("duplicateEntries", "contains duplicate file entries");
    if (not_sorted)
        fsck_error("treeNotSorted", "not properly sorted");
    if (has_null_sha || has_full_path || has_dot || has_dotdot || has_dotgit
        || has_zero_pad || has_bad_mode || has_dup || not_sorted)
        return -1;
    return 0;
}

/* Срез 32: тело проверяется ПЕРЕД хешем и записью; отказ — строки error:
 * и «fatal: refusing to create malformed object» с кодом 128, как у git. */
static void fsck_body_before_write(int type, const unsigned char *body,
                                   uint64_t len)
{
    int bad = 0;

    if (type == (int)OBJ_TREE)
        bad = fsck_body_tree(body, len);
    else if (type == (int)OBJ_COMMIT)
        bad = fsck_body_commit(body, len);
    else if (type == (int)OBJ_TAG)
        bad = fsck_body_tag(body, len);
    if (bad != 0)
        fatal("refusing to create malformed object");
}

/* SHA-1 одного тела (тип известен), печать hex и, если надо, запись в
 * хранилище — общий путь для --stdin и для файлов (срез 35). */
static void hash_one_body(struct store *store, int type, int write,
                          int literally, unsigned char *body, uint64_t len)
{
    unsigned char digest[20];
    char hex[41];
    object_sha_request sha;

    /* Срез 32: как у git — сначала проверка тела, и только потом SHA в
     * stdout и объект в objects/. --literally проверку снимает. */
    if (!literally)
        fsck_body_before_write(type, body, len);

    sha.type = (uint64_t)type;
    sha.body = (uint64_t)(uintptr_t)body;
    sha.len = len;
    sha.out = (uint64_t)(uintptr_t)digest;
    if (object_sha(&sha) != 1)
        fatal("object_sha failed (type %d)", type);
    hex[40] = '\0';
    if (sha_bin_to_hex(digest, hex) != 1)
        fatal("sha_bin_to_hex failed");
    printf("%s\n", hex);
    if (write)
        object_write(store, type, body, len, hex);
}

/* minigit hash-object [-t <тип>] [-w] [--stdin] [--] <файл>... */
static int cmd_hash_object(int argc, char **argv)
{
    const char *type_arg = "blob";
    int type;
    int write = 0;
    int use_stdin = 0;
    int stdin_paths = 0;     /* --stdin-paths: на вводе список ПУТЕЙ */
    int no_filters = 0;      /* --no-filters: наше поведение и так */
    int literally = 0;       /* --literally: у нас проверки на записи нет */
    int end_opts = 0;
    int i;
    int nfiles = 0;
    char **files = xmalloc(sizeof(char *) * (size_t)(argc > 0 ? argc : 1));
    struct store store;
    int store_ready = 0;

    for (i = 0; i < argc; i++) {
        char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "-t") == 0) {
            if (i + 1 >= argc) {
                fputs("error: switch `t' requires a value\n", stderr);
                usage_hash_object();
                return 129;
            }
            type_arg = argv[++i];
            continue;
        }
        if (!end_opts && strcmp(arg, "-w") == 0) {
            write = 1;
            continue;
        }
        /* Срез 35: gitsignals подаёт тело объекта на стандартный ввод
         * («printf %s "$map" | git -C "$REPO" hash-object -w --stdin»,
         * строки 3231, 4214, 5145). У git --stdin — одно тело, которое
         * хешируется ПЕРВЫМ, а затем идут позиционные файлы (проба H4). */
        if (!end_opts && strcmp(arg, "--stdin") == 0) {
            use_stdin = 1;
            continue;
        }
        /* Срез 31 (долг C-7): --stdin-paths — список ПУТЕЙ на stdin, по строке,
         * как у git (пробы build/s31probe_a.log: «a.txt\nb.txt\n» → два SHA;
         * строка без завершающего перевода — тоже путь). Одиночный --stdin
         * в паре с ним у git — «error: Can't use --stdin-paths with --stdin»,
         * позиционные файлы — «error: Can't specify files with --stdin-paths»,
         * в обоих случаях полный usage и код 129 (A7, A8). */
        if (!end_opts && strcmp(arg, "--stdin-paths") == 0) {
            stdin_paths = 1;
            continue;
        }
        /* --no-filters — ровно наше поведение: фильтры (clean/smudge из
         * attributes) мини-гит не применяет никогда, поэтому флаг ничего не
         * меняет ни при каких входных данных (проба A17). */
        if (!end_opts && strcmp(arg, "--no-filters") == 0) {
            no_filters = 1;
            continue;
        }
        /* --literally снимает у git проверку fsck на запись (A11). Срез 32
         * (долг C-8) эту проверку повторяет, поэтому флаг перестал быть
         * пустышкой: с ним тело хешируется и пишется как есть, даже если оно
         * не разбирается как дерево/коммит/тег (проба A: --literally -w
         * пишет объект, а git fsck --strict на нём потом ругается). */
        if (!end_opts && strcmp(arg, "--literally") == 0) {
            literally = 1;
            continue;
        }
        /* --path и --filters включают ЧТЕНИЕ attributes и clean-фильтры:
         * проба B9 показывает, что с «filter.up.clean» в .gitattributes
         * хеш с --path другой (5da849 против 8baef). Механизма attributes
         * у мини-гита нет — честный отказ, а не тихо другой хеш. */
        if (!end_opts && (strcmp(arg, "--path") == 0
                          || strncmp(arg, "--path=", 7) == 0))
            unsupported("hash-object --path",
                        "путь задаёт clean-фильтр по .gitattributes, а "
                        "разбора attributes в мини-гите нет");
        if (!end_opts && strncmp(arg, "--filters", 10) == 0
            && (arg[10] == '\0' || arg[10] == '='))
            unsupported("hash-object --filters",
                        "фильтры (clean) задаются attributes: их разбора "
                        "в мини-гите нет; --no-filters (наше поведение) "
                        "принимается");
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "error: unknown option `%s'\n",
                    skip_dashes(arg));
            usage_hash_object();
            return 129;
        }
        files[nfiles++] = arg;
    }

    /* Несовместимые наборы флагов — до всякой работы, как у git (A7, A8). */
    if (stdin_paths && use_stdin) {
        fputs("error: Can't use --stdin-paths with --stdin\n", stderr);
        usage_hash_object_full(stderr);
        return 129;
    }
    if (stdin_paths && nfiles > 0) {
        fputs("error: Can't specify files with --stdin-paths\n", stderr);
        usage_hash_object_full(stderr);
        return 129;
    }
    (void)no_filters;
    if (nfiles == 0 && !use_stdin && !stdin_paths) {
        usage_hash_object();
        return 129;
    }
    type = type_code(type_arg);
    if (type == 0) {
        /* Спека среза: неверный тип — код 129 и сообщение об использовании.
         * git 2.53.0 на это отвечает 128 и "fatal: invalid object type ...";
         * расхождение зафиксировано в отчёте verify.sh. */
        fprintf(stderr, "fatal: invalid object type \"%s\"\n", type_arg);
        usage_hash_object();
        return 129;
    }
    if (write) {
        /* Срез 29: -w пишет объект и в своё хранилище, и в настоящий .git.
         * У .git каталога objects.idx нет, поэтому хранилище открывается
         * «пустым» (store_open_writable), а запись идёт свободным объектом
         * objects/<xx>/<38 hex> — см. object_write. */
        store_open_writable(&store, store_dir());
        store_ready = 1;
    }
    if (use_stdin) {
        unsigned char *body;
        uint64_t len = 0;

        body = read_fd_all(STDIN_FILENO, &len);
        if (body == NULL)
            fatal("cannot read standard input: %s", strerror(errno));
        hash_one_body(&store, type, write, literally, body, len);
        free(body);
    }
    /* --stdin-paths: пути по строке, каждый хешируется (и пишется при -w)
     * ТЕМ ЖЕ путём, что позиционный файл. Хвостовой CR снимается — так
     * читает строку strbuf_getline у git (проба B18: «x1.txt\r\n» дал хеш
     * x1.txt). Пустая строка — путь "" и отказ git «could not open ''»
     * (A5); недостающий файл обрывает ввод, уже напечатанные SHA остаются
     * (A6). */
    if (stdin_paths) {
        unsigned char *paths;
        uint64_t paths_len = 0;
        uint64_t pos = 0;

        paths = read_fd_all(STDIN_FILENO, &paths_len);
        if (paths == NULL)
            fatal("cannot read standard input: %s", strerror(errno));
        while (pos < paths_len) {
            uint64_t start = pos;
            uint64_t end;
            char *path;
            unsigned char *body;
            uint64_t body_len = 0;

            while (pos < paths_len && paths[pos] != '\n')
                pos++;
            end = pos;
            if (pos < paths_len)
                pos++;
            if (end > start && paths[end - 1] == '\r')
                end--;
            path = xmalloc((size_t)(end - start) + 1);
            memcpy(path, paths + start, (size_t)(end - start));
            path[end - start] = '\0';
            body = read_path(path, &body_len);
            if (body == NULL)
                fatal("could not open '%s' for reading: %s", path,
                      strerror(errno));
            hash_one_body(&store, type, write, literally, body, body_len);
            free(body);
            free(path);
        }
        free(paths);
    }
    for (i = 0; i < nfiles; i++) {
        unsigned char *body;
        uint64_t len = 0;

        body = read_path(files[i], &len);
        if (body == NULL)
            fatal("could not open '%s' for reading: %s", files[i],
                  strerror(errno));
        hash_one_body(&store, type, write, literally, body, len);
        free(body);
    }
    if (store_ready)
        store_close(&store);
    return 0;
}

/* Дерево как `git cat-file -p`: <режим> <тип> <sha>\t<имя>. */
static void print_tree(const unsigned char *body, uint64_t len)
{
    uint64_t cursor = 0;
    uint64_t previous = 0;
    tree_next_entry_s_request request;
    struct kernel_tree_entry entry;
    long rc;

    request.body = (uint64_t)(uintptr_t)body;
    request.len = len;
    request.cursor = (uint64_t)(uintptr_t)&cursor;
    request.out = (uint64_t)(uintptr_t)&entry;
    for (;;) {
        char hex[41];

        previous = cursor;
        rc = tree_next_entry_s(&request);
        if (rc == 0)
            break;
        if (rc < 0)
            fatal("tree object is malformed");
        if (cursor <= previous)
            fatal("tree cursor did not advance");
        hex[40] = '\0';
        if (sha_bin_to_hex((const void *)(uintptr_t)entry.sha, hex) != 1)
            fatal("sha_bin_to_hex failed");
        printf("%06o %s %s\t", (unsigned int)entry.mode,
               tree_mode_type(entry.mode), hex);
        if (fwrite((const void *)(uintptr_t)entry.name, 1,
                   (size_t)entry.name_len, stdout)
            != (size_t)entry.name_len)
            fatal("write error: %s", strerror(errno));
        fputc('\n', stdout);
    }
}

static void cat_one(struct store *store, const char *dir, const char *name,
                    int action, unsigned char **buf, size_t *cap)
{
    char hex[41];
    struct kernel_idx_entry entry;
    uint64_t len;

    /* Срез 22: имя объекта разрешается ОДНИМ путём для всех форм — 40 hex,
     * имя ссылки, HEAD, сокращённый SHA, «<rev>:<path>» и «<rev>^{…}»
     * (cat_name_hex → resolve_rev). Раньше имена ссылок здесь не разбирались,
     * и «cat-file -t HEAD» на .git был невозможен; расхождение с git — только
     * в текстах отказов, и их печатает cat_bad_name. */
    if (!cat_name_hex(store, dir, name, hex))
        cat_bad_name(store, name);
    store_lookup(store, hex, &entry);
    if (entry.found != 1) {
        /* Тексты как у git 2.53.0: у -t/-s для 40 hex без объекта —
         * "could not get object info", у -p — "Not a valid object name";
         * для имени не из 40 hex везде "Not a valid object name". */
        if (action == 'p')
            fprintf(stderr, "fatal: Not a valid object name %s\n", name);
        else
            fputs("fatal: git cat-file: could not get object info\n", stderr);
        exit(128);
    }
    switch (action) {
    case 't':
        printf("%s\n", type_name(entry.type));
        break;
    case 's':
        printf("%" PRIu64 "\n", entry.size);
        break;
    case 'p': {
        /* Срез 23c: у упакованного объекта тело приходит ССЫЛКОЙ из кэша,
         * без копии в буфер вызывающего. */
        struct body_view view;

        store_body_view(store, hex, entry.size, buf, cap, &view);
        len = view.len;
        if (entry.type == OBJ_TREE) {
            print_tree((unsigned char *)(uintptr_t)view.data, len);
        } else if (fwrite(view.data, 1, (size_t)len, stdout) != (size_t)len) {
            fatal("write error: %s", strerror(errno));
        }
        body_view_put(&view);
        break;
    }
    }
}

/* minigit cat-file (-t|-s|-p|-e) <объект>...
 *          | cat-file (--batch | --batch-check)
 *          | cat-file <тип> <объект>
 *
 * Без флага режима git 2.53.0 понимает cat-file единственным способом:
 * <тип> <объект>, и требует ровно два аргумента (пробы
 * build/minigit4_probe_type.log: "fatal: only two arguments allowed in
 * <type> <object> mode, not 1" и "fatal: invalid object type \"bogus\""). */
static int cmd_cat_file(int argc, char **argv)
{
    int action = 0;
    const char *action_arg = NULL;
    int end_opts = 0;
    int i;
    int nobj = 0;
    char **objects = xmalloc(sizeof(char *) * (size_t)(argc > 0 ? argc : 1));
    struct store store;
    /* Каталог ссылок: у .git это общий каталог репозитория (refs_root),
     * у своего хранилища — store_dir(); ссылки ищутся вместе с объектами
     * (срез 22: cat-file читает и объекты .git). */
    const char *dir = refs_root();
    unsigned char *buf = NULL;
    size_t cap = 0;
    int exists = 0;
    int result = 0;

    for (i = 0; i < argc; i++) {
        char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            int want;

            if (strcmp(arg, "-t") == 0)
                want = 't';
            else if (strcmp(arg, "-s") == 0)
                want = 's';
            else if (strcmp(arg, "-p") == 0)
                want = 'p';
            else if (strcmp(arg, "-e") == 0)
                want = 'e';
            else if (strcmp(arg, "--batch") == 0)
                want = 'b';
            else if (strcmp(arg, "--batch-check") == 0)
                want = 'c';
            else {
                fprintf(stderr, "error: unknown option `%s'\n",
                        skip_dashes(arg));
                usage_cat_file();
                return 129;
            }
            if (action != 0) {
                /* Две batch-формы вместе — свой текст git 2.53.0. */
                if ((action == 'b' || action == 'c')
                    && (want == 'b' || want == 'c')) {
                    fputs("error: only one batch option may be specified\n",
                          stderr);
                    return 129;
                }
                fprintf(stderr,
                        "error: options '%s' and '%s' cannot be used together\n",
                        action_arg, arg);
                usage_cat_file();
                return 129;
            }
            action = want;
            action_arg = arg;
            continue;
        }
        objects[nobj++] = arg;
    }
    if (action == 0) {
        if (nobj != 2) {
            fprintf(stderr, "fatal: only two arguments allowed in <type> "
                    "<object> mode, not %d\n", nobj);
            usage_cat_file();
            return 129;
        }
        if (type_code(objects[0]) == 0) {
            fprintf(stderr, "fatal: invalid object type \"%s\"\n", objects[0]);
            return 128;
        }
        action = 'T';
    }
    if (action == 'b' || action == 'c') {
        if (nobj != 0) {
            fputs("fatal: batch modes take no arguments\n", stderr);
            usage_cat_file();
            return 129;
        }
    } else if (action == 'e') {
        if (nobj == 0) {
            fprintf(stderr, "fatal: <object> required with '%s'\n", action_arg);
            return 129;
        }
        if (nobj > 1) {
            fputs("fatal: too many arguments\n", stderr);
            usage_cat_file();
            return 129;
        }
    } else if (nobj == 0) {
        fprintf(stderr, "fatal: <object> required with '%s'\n", action_arg);
        return 129;
    }

    /* Срез 22: все формы cat-file читают объекты на ОБОИХ бэкендах — у .git
     * это свободные objects/<xx>/<38 hex> (objects_open). */
    objects_open(&store, dir);
    if (action == 'b') {
        cat_batch(&store, dir, &buf, &cap);
    } else if (action == 'c') {
        cat_batch_check(&store, dir);
    } else if (action == 'e') {
        exists = cat_exists(&store, dir, objects[0]);
    } else if (action == 'T') {
        cat_typed(&store, dir, type_code(objects[0]), objects[1], &buf, &cap);
    } else {
        for (i = 0; i < nobj; i++)
            cat_one(&store, dir, objects[i], action, &buf, &cap);
    }
    if (fflush(stdout) != 0)
        fatal("write error: %s", strerror(errno));
    free(buf);
    close(store.idx_fd);
    close(store.bin_fd);
    result = (action == 'e' && !exists) ? 1 : 0;
    return result;
}

/* ---------------------------------------------------------------- ссылки --
 *
 * Набор ссылок хранилища: свободные файлы refs/…, packed-refs и refs.list
 * (сводный файл сервера «<sha>\t<имя>»). Значения при совпадении имён
 * берутся по приоритету: свободный файл старше packed-refs (как у git),
 * refs.list младше обоих — это сводка, а не хранилище ссылок.
 *
 * Своих правил имён ссылок здесь нет: файл ссылки разбирает ref_parse_loose,
 * имя цели символической ссылки проверяет ref_name_valid, записи packed-refs
 * перечисляет refs_next_packed.
 */

struct ref_entry {
    char *name;                 /* полное имя: refs/heads/main */
    char sha[41];               /* 40 hex цели после разрешения символических */
    char *sym;                  /* имя цели символической ссылки */
    unsigned source;            /* 0 — свободный файл, 1 — packed-refs, 2 — refs.list */
    int resolved;               /* 1 — цель известна (sha заполнен) */
    int missing;                /* 1 — объекта цели нет (срез 22: for-each-ref
                                 * падает на первом поле, которому он нужен) */
    unsigned type;              /* тип объекта в базе, 0 — объекта нет */
    uint64_t size;              /* размер тела объекта */
    /* Время из строки идентификации — ядром (ident_time): у коммита это
     * committer, у annotated tag — tagger. Прочие типы дат не имеют. */
    int has_committer;          /* 1 — строка committer разобрана */
    int64_t committer_time;     /* секунды Unix */
    int64_t committer_off;      /* смещение пояса в секундах со знаком */
    int committer_off_set;      /* 1 — пояс в строке был */
    int has_tagger;             /* 1 — строка tagger разобрана */
    int64_t tagger_time;
    int64_t tagger_off;
    int tagger_off_set;
    /* Итог цепочки тегов (ядро: tag_target шаг за шагом). */
    int has_peel;               /* 1 — peel_sha заполнен */
    char peel_sha[41];
    unsigned peel_type;
    int has_short;              /* 1 — short_len посчитан ядром */
    size_t short_len;           /* %(objectname:short): длина префикса */
    /* %(contents…): сообщение коммита или annotated тега — три поля одного
     * разбора (body_split). NULL — сообщения нет (блоб, дерево, объект без
     * сообщения). */
    char *contents;     /* %(contents): всё после заголовков */
    char *subject;      /* %(contents:subject): первый абзац одной строкой */
    char *tail_body;    /* %(contents:body): всё после первого абзаца */
};

struct refset {
    struct ref_entry *items;
    size_t count;
    size_t cap;
    /* Индекс имён — открытая адресация по НОМЕРАМ в items (номер + 1, 0 —
     * ячейка пуста), вместимость — степень двойки, заполнение не выше 3/4.
     * Это структура данных драйвера (как qsort/bsearch), а не логика git:
     * ядро о наборе ссылок не знает. Номера, а не указатели: items переезжает
     * при росте и сортируется в for-each-ref, поэтому после ЛЮБОЙ перестановки
     * индекс перестраивается — refset_reindex. */
    size_t *index;
    size_t index_cap;
};

/* «Не поддержано»: не ошибка данных, а отсутствие возможности в мини-гите.
 * Код 129 — как у незнакомого флага (договорённость среза minigit-1). */
static void unsupported(const char *what, const char *why) MG_NORETURN;

static void unsupported(const char *what, const char *why)
{
    fprintf(stderr, "fatal: %s is not supported by " PROGRAM ": %s\n", what,
            why);
    exit(129);
}

/* Файл целиком и NUL в конце; NULL — файла нет (errno сохранён). */
static unsigned char *read_file_if_exists(const char *path, uint64_t *out_len)
{
    unsigned char *buf;
    int fd = open(path, O_RDONLY);

    if (fd < 0)
        return NULL;
    buf = read_fd_all(fd, out_len);
    close(fd);
    if (buf == NULL)
        return NULL;
    buf = xrealloc(buf, (size_t)*out_len + 1);
    buf[*out_len] = '\0';
    return buf;
}

/* ------------------------------------------------------------ индекс имён --
 *
 * Поиск ссылки по имени за O(1) в среднем: FNV-1a по имени, открытая
 * адресация с шагом 1, вместимость — степень двойки. В ячейке — номер
 * элемента items + 1 (0 — ячейка пуста). Индекс перестраивается после любой
 * перестановки items: qsort в refs_load и в for-each-ref, сжатие набора при
 * отборе по шаблонам и по --points-at. Иначе номера ссылались бы на чужие
 * записи: до правки поиск был линейным и перестановок не замечал.
 */

static uint64_t ref_name_hash(const char *name, size_t name_len)
{
    uint64_t hash = 1469598103934665603ULL;   /* FNV-1a, 64 бита */
    size_t i;

    for (i = 0; i < name_len; i++) {
        hash ^= (unsigned char)name[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

/* Ячейка имени: занятая с тем же именем либо первая пустая. */
static size_t refset_index_slot(const struct refset *set, const char *name,
                                size_t name_len, uint64_t hash)
{
    size_t mask = set->index_cap - 1;
    size_t slot = (size_t)hash & mask;

    while (set->index[slot] != 0) {
        const struct ref_entry *entry = &set->items[set->index[slot] - 1];

        if (strlen(entry->name) == name_len
            && memcmp(entry->name, name, name_len) == 0)
            return slot;
        slot = (slot + 1) & mask;
    }
    return slot;
}

static void refset_index_add(struct refset *set, size_t position)
{
    struct ref_entry *entry = &set->items[position];
    size_t name_len = strlen(entry->name);
    size_t slot = refset_index_slot(set, entry->name, name_len,
                                    ref_name_hash(entry->name, name_len));

    set->index[slot] = position + 1;
}

/* Перестроить индекс по текущему порядку items. Вызывать после любой
 * перестановки: сортировки, сжатия, добавления при переполнении. */
static void refset_reindex(struct refset *set)
{
    size_t cap = 16;
    size_t i;

    free(set->index);
    set->index = NULL;
    set->index_cap = 0;
    if (set->count == 0)
        return;
    while (cap < set->count * 2)
        cap *= 2;
    set->index = xmalloc(cap * sizeof(*set->index));
    memset(set->index, 0, cap * sizeof(*set->index));
    set->index_cap = cap;
    for (i = 0; i < set->count; i++)
        refset_index_add(set, i);
}

static struct ref_entry *refset_slot(struct refset *set)
{
    if (set->count == set->cap) {
        set->cap = set->cap > 0 ? set->cap * 2 : 16;
        set->items = xrealloc(set->items, set->cap * sizeof(*set->items));
    }
    return &set->items[set->count];
}

static struct ref_entry *refset_find(struct refset *set, const char *name,
                                     size_t name_len)
{
    size_t slot;

    if (set->count == 0 || set->index_cap == 0)
        return NULL;
    slot = refset_index_slot(set, name, name_len,
                             ref_name_hash(name, name_len));
    if (set->index[slot] == 0)
        return NULL;
    return &set->items[set->index[slot] - 1];
}

/* Записать ссылку; повтор с более приоритетного источника заменяет прежний. */
static void refset_put(struct refset *set, const char *name, size_t name_len,
                       const char *sha40, const char *sym, size_t sym_len,
                       unsigned source)
{
    struct ref_entry *entry = refset_find(set, name, name_len);

    if (entry != NULL) {
        if (source >= entry->source)
            return;
    } else {
        entry = refset_slot(set);
        set->count++;
        entry->name = xmalloc(name_len + 1);
        memcpy(entry->name, name, name_len);
        entry->name[name_len] = '\0';
        /* Остальные поля — сразу в ноль: отбор по шаблонам освобождает
         * contents/subject/tail_body у ОТБРОШЕННЫХ ссылок ДО ref_fill, и
         * мусор в этих указателях давал free() невыделенного указателя
         * (нашлось стендом 25 среза 22: на .git объектов стало больше и
         * первая же страница уже не была нулевой). */
        entry->sym = NULL;
        entry->sha[0] = '\0';
        entry->resolved = 0;
        entry->missing = 0;
        entry->type = 0;
        entry->size = 0;
        entry->has_committer = 0;
        entry->committer_time = -1;
        entry->committer_off = 0;
        entry->committer_off_set = 0;
        entry->has_tagger = 0;
        entry->tagger_time = -1;
        entry->tagger_off = 0;
        entry->tagger_off_set = 0;
        entry->has_peel = 0;
        entry->peel_sha[0] = '\0';
        entry->peel_type = 0;
        entry->has_short = 0;
        entry->short_len = 0;
        entry->contents = NULL;
        entry->subject = NULL;
        entry->tail_body = NULL;
        /* Новый элемент — в индекс; заполнение выше 3/4 — перестроить. */
        if (set->index_cap == 0 || (set->count + 1) * 4 > set->index_cap * 3)
            refset_reindex(set);
        else
            refset_index_add(set, set->count - 1);
    }
    entry->source = source;
    entry->resolved = 0;
    free(entry->sym);
    entry->sym = NULL;
    if (sha40 != NULL) {
        memcpy(entry->sha, sha40, 40);
        entry->sha[40] = '\0';
        entry->resolved = 1;
    }
    if (sym != NULL) {
        entry->sym = xmalloc(sym_len + 1);
        memcpy(entry->sym, sym, sym_len);
        entry->sym[sym_len] = '\0';
    }
}

/* Разбор файла ссылки обёрткой ядра (ref_parse_loose_s): вид 0/1/2 и, у
 * символической ссылки, указатель и длина имени цели. Имя цели проверяется
 * ref_name_valid — ровно так же, как это делал прежний обход файла в C;
 * своя копия «ref: …» в C больше не разбирается. */
static long parse_loose_ref(const unsigned char *content, uint64_t len,
                            unsigned char bin[20], const char **target,
                            size_t *target_len)
{
    ref_parse_loose_s_request request;
    struct kernel_loose_ref ref;

    memset(&ref, 0, sizeof(ref));
    request.content = (uint64_t)(uintptr_t)content;
    request.len = len;
    request.sha = (uint64_t)(uintptr_t)bin;
    request.out = (uint64_t)(uintptr_t)&ref;
    ref_parse_loose_s(&request);
    *target = NULL;
    *target_len = 0;
    if (ref.kind == 2 && ref.target != 0
        && ref_name_valid((const void *)(uintptr_t)ref.target,
                          ref.target_len) == 1) {
        *target = (const char *)(uintptr_t)ref.target;
        *target_len = (size_t)ref.target_len;
    }
    return (long)ref.kind;
}

/* ---------------------------------------------------------- поиск .git --
 *
 * Правила git (setup.c) сняты пробами build/minigit8_probe_{a,b,c}.log:
 * каталог хранилища ищется от начального каталога ВВЕРХ; на каждом уровне
 * сначала смотрится «.git» (каталогом или файлом «gitdir: <путь>»), затем
 * сам уровень как git-каталог (голый репозиторий или сам .git); подъём
 * кончается на «/» (git останавливается на границе файловой системы).
 * Своё хранилище (objects.idx) ищется ТОЛЬКО в начальном каталоге: это
 * прежнее поведение, срез 20 его не меняет.
 */

/* Каталог части пути: «a/b/c» → «a/b», «c» → «.», «/c» → «/». */
static char *dir_part(const char *path)
{
    const char *slash = strrchr(path, '/');
    size_t len;
    char *out;

    if (slash == NULL)
        return xstrdup(".");
    len = (size_t)(slash - path);
    if (len == 0)
        len = 1;                /* «/c» → «/», а не пустое имя */
    out = xmalloc(len + 1);
    memcpy(out, path, len);
    out[len] = '\0';
    return out;
}

/* Путь из файла «gitdir: …»/«commondir»: абсолютный — как есть,
 * относительный — от каталога, в котором лежит файл (пробы C4/C4c). */
static char *join_relative(const char *base, const char *value)
{
    size_t base_len;
    size_t value_len;
    char *out;

    if (value[0] == '/')
        return xstrdup(value);
    base_len = strlen(base);
    value_len = strlen(value);
    out = xmalloc(base_len + value_len + 2);
    memcpy(out, base, base_len);
    out[base_len] = '/';
    memcpy(out + base_len + 1, value, value_len + 1);
    return out;
}

/* Хвостовые пробельные символы — не часть пути (git их отбрасывает). */
static void trim_tail(unsigned char *content, uint64_t *len)
{
    while (*len > 0) {
        unsigned char last = content[*len - 1];

        if (last != '\n' && last != '\r' && last != ' ' && last != '\t')
            break;
        (*len)--;
    }
    content[*len] = '\0';
}

/* Файл «.git» вида «gitdir: <путь>» → каталог метаданных (NULL — не тот
 * формат; у git это «invalid gitfile format» и «no path in gitfile»). */
static char *read_gitfile(const char *path)
{
    static const char prefix[] = "gitdir: ";
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    char *base;
    char *result;

    if (content == NULL)
        return NULL;
    trim_tail(content, &len);
    if (len <= sizeof(prefix) - 1
        || memcmp(content, prefix, sizeof(prefix) - 1) != 0) {
        free(content);
        return NULL;
    }
    base = dir_part(path);
    result = join_relative(base, (const char *)content + sizeof(prefix) - 1);
    free(base);
    free(content);
    return result;
}

/* HEAD каталога разбирается ядром: «ref: <имя>» или 40 hex. Пустой и
 * мусорный HEAD git репозиторием не считает (пробы D: «HEAD=мусор» — 128).
 * Своего разбора «ref: …» в драйвере нет — ref_parse_loose_s. */
static int head_ref_ok(const char *path)
{
    char *head = join_path(path, "HEAD");
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(head, &len);
    unsigned char bin[20];
    const char *target = NULL;
    size_t target_len = 0;
    long kind;
    int ok = 0;

    if (content != NULL) {
        kind = parse_loose_ref(content, len, bin, &target, &target_len);
        ok = kind == 1 || (kind == 2 && target != NULL);
    }
    free(content);
    free(head);
    return ok;
}

/* Содержимое файла «commondir» (NULL — файла нет или он пуст). */
static char *commondir_value(const char *path)
{
    char *file = join_path(path, "commondir");
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(file, &len);
    char *result = NULL;

    free(file);
    if (content == NULL)
        return NULL;
    trim_tail(content, &len);
    if (len > 0)
        result = xstrdup((const char *)content);
    free(content);
    return result;
}

static int is_git_dir_depth(const char *path, int depth);

/* git-каталог: HEAD, каталоги objects и refs. У связанного worktree каталог
 * метаданных objects/ не имеет, зато называет общий каталог репозитория в
 * файле «commondir» — тогда проверяется он (пробы D/F: git принимает такой
 * каталог, если общий каталог — настоящий; без commondir — 128). */
static int is_git_dir_depth(const char *path, int depth)
{
    char *common;
    char *objects;
    char *refs;
    struct stat st;
    int ok;

    if (!head_ref_ok(path))
        return 0;
    common = commondir_value(path);
    if (common != NULL) {
        char *target = join_relative(path, common);

        free(common);
        ok = depth < 4 && is_git_dir_depth(target, depth + 1);
        free(target);
        return ok;
    }
    objects = join_path(path, "objects");
    refs = join_path(path, "refs");
    ok = stat(objects, &st) == 0 && S_ISDIR(st.st_mode)
         && stat(refs, &st) == 0 && S_ISDIR(st.st_mode);
    free(objects);
    free(refs);
    return ok;
}

static int is_git_dir(const char *path)
{
    return is_git_dir_depth(path, 0);
}

/* git-каталог для ПУТИ рабочего каталога: его «.git» (каталогом или файлом
 * «gitdir: …») либо он сам. Возвращает выделенный путь или NULL. */
static char *git_dir_at(const char *level)
{
    char *dotgit = join_path(level, ".git");
    struct stat st;
    char *found = NULL;

    if (lstat(dotgit, &st) == 0) {
        if (S_ISDIR(st.st_mode)) {
            if (is_git_dir(dotgit))
                found = xstrdup(dotgit);
        } else if (S_ISREG(st.st_mode)) {
            char *target = read_gitfile(dotgit);

            if (target != NULL && is_git_dir(target))
                found = target;
            else
                free(target);
        }
    }
    free(dotgit);
    if (found == NULL && is_git_dir(level)) {
        char *self = xstrdup(level);

        found = self;
    }
    return found;
}

/* Общий каталог ссылок: у связанного worktree refs/ и packed-refs лежат в
 * общем каталоге репозитория, названном в файле «commondir» («../..» от
 * каталога метаданных, пробы C9). */
static char *common_dir_for(const char *dir)
{
    char *path = join_path(dir, "commondir");
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    char *result;

    free(path);
    if (content == NULL)
        return xstrdup(dir);
    trim_tail(content, &len);
    result = len > 0 ? join_relative(dir, (const char *)content)
                     : xstrdup(dir);
    free(content);
    return result;
}

/* Определить бэкенд от начального каталога. Своё хранилище ищется только в
 * самом каталоге (прежнее поведение), git-каталог — вверх по дереву. */
static void repo_detect(const char *base)
{
    char *idx = join_path(base, "objects.idx");
    struct stat st;
    char *level;

    if (stat(idx, &st) == 0) {
        free(idx);              /* своё хранилище: бэкенд прежний */
        return;
    }
    free(idx);
    /* Абсолютный путь — от текущего каталога: подъём вверх идёт по нему. */
    if (base[0] == '/')
        level = xstrdup(base);
    else {
        char cwd[PATH_MAX];

        if (getcwd(cwd, sizeof(cwd)) != NULL)
            level = join_relative(cwd, base);
        else
            level = xstrdup(base);
    }
    for (;;) {
        char *found = git_dir_at(level);

        if (found != NULL) {
            backend = BACKEND_GIT;
            git_dir = found;
            git_common = common_dir_for(found);
            free(level);
            return;
        }
        if (strcmp(level, "/") == 0)
            break;
        {
            char *parent = dir_part(level);

            free(level);
            level = parent;
        }
    }
    free(level);
}

/* Каталог, из которого читаются refs/ и packed-refs. */
static const char *refs_root(void)
{
    return backend == BACKEND_GIT ? git_common : store_dir();
}

/* Каталог, из которого читается HEAD: у worktree он свой. */
static const char *head_root(const char *dir)
{
    return backend == BACKEND_GIT ? git_dir : dir;
}

static void refs_load_file(struct refset *set, const char *path,
                           const char *name)
{
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    unsigned char bin[20];
    const char *target;
    size_t target_len;
    long kind;

    if (content == NULL)
        return;
    kind = parse_loose_ref(content, len, bin, &target, &target_len);
    if (kind == 1) {
        char hex[41];

        hex[40] = '\0';
        if (sha_bin_to_hex(bin, hex) == 1)
            refset_put(set, name, strlen(name), hex, NULL, 0, 0);
    } else if (kind == 2 && target != NULL) {
        refset_put(set, name, strlen(name), NULL, target, target_len, 0);
    }
    free(content);
}

static void refs_load_dir(struct refset *set, const char *path,
                          const char *prefix)
{
    DIR *handle = opendir(path);
    struct dirent *item;

    if (handle == NULL)
        return;
    while ((item = readdir(handle)) != NULL) {
        char *child;
        char *name;
        struct stat st;

        if (strcmp(item->d_name, ".") == 0 || strcmp(item->d_name, "..") == 0)
            continue;
        child = join_path(path, item->d_name);
        name = prefix[0] != '\0' ? join_path(prefix, item->d_name)
                                 : xstrdup(item->d_name);
        if (lstat(child, &st) == 0) {
            if (S_ISDIR(st.st_mode))
                refs_load_dir(set, child, name);
            else if (S_ISREG(st.st_mode))
                refs_load_file(set, child, name);
        }
        free(child);
        free(name);
    }
    closedir(handle);
}

/* packed-refs: записи перечисляет ядро (refs_next_packed_s): в результате
 * 40 hex, указатель на имя и длина имени до конца строки. Курсор ядра —
 * u64, его адрес передаётся в запросе (вход и выход); C в его значение не
 * заглядывает и арифметики по нему не делает. */
static void refs_load_packed(struct refset *set, const char *dir)
{
    char *path = join_path(dir, "packed-refs");
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    uint64_t cursor = 0;

    free(path);
    if (content == NULL)
        return;
    for (;;) {
        refs_next_packed_s_request request;
        struct kernel_packed_ref packed;
        unsigned char bin[20];
        char normalized[41];

        request.packed = (uint64_t)(uintptr_t)content;
        request.len = len;
        request.cursor = (uint64_t)(uintptr_t)&cursor;
        request.out = (uint64_t)(uintptr_t)&packed;
        if (refs_next_packed_s(&request) != 1)
            break;
        if (sha_hex_to_bin((const char *)(uintptr_t)packed.hex, bin) == 1) {
            normalized[40] = '\0';
            if (sha_bin_to_hex(bin, normalized) == 1)
                refset_put(set, (const char *)(uintptr_t)packed.name,
                           (size_t)packed.name_len, normalized, NULL, 0, 1);
        }
    }
    free(content);
}

/* refs.list сервера: строки «<40 hex>\t<имя>». */
static void refs_load_list(struct refset *set, const char *dir)
{
    char *path = join_path(dir, "refs.list");
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    uint64_t pos = 0;

    free(path);
    if (content == NULL)
        return;
    while (pos < len) {
        uint64_t end = pos;

        while (end < len && content[end] != '\n')
            end++;
        if (end > pos + 41
            && (content[pos + 40] == '\t' || content[pos + 40] == ' ')) {
            unsigned char bin[20];
            char normalized[41];

            if (sha_hex_to_bin(content + pos, bin) == 1) {
                normalized[40] = '\0';
                if (sha_bin_to_hex(bin, normalized) == 1)
                    refset_put(set, (const char *)content + pos + 41,
                               (size_t)(end - pos - 41), normalized, NULL, 0,
                               1);
            }
        }
        pos = end + 1;
    }
    free(content);
}

/* Разрешение символических ссылок внутри набора (refs/… — HEAD, главным
 * образом HEAD имеет свою функцию ниже). */
static struct ref_entry *ref_resolve(struct refset *set,
                                     struct ref_entry *entry, int depth)
{
    if (entry == NULL || depth > 8)
        return NULL;
    if (entry->resolved)
        return entry;
    if (entry->sym != NULL) {
        struct ref_entry *target;

        target = refset_find(set, entry->sym, strlen(entry->sym));
        target = ref_resolve(set, target, depth + 1);
        if (target != NULL && target->resolved) {
            memcpy(entry->sha, target->sha, sizeof(entry->sha));
            entry->resolved = 1;
            return entry;
        }
    }
    return NULL;
}

static int ref_name_cmp(const void *left, const void *right)
{
    const struct ref_entry *a = (const struct ref_entry *)left;
    const struct ref_entry *b = (const struct ref_entry *)right;

    return strcmp(a->name, b->name);
}

/* Все ссылки хранилища; число ссылок. */
static size_t refs_load(struct refset *set, const char *dir)
{
    char *refs_path = join_path(dir, "refs");
    size_t i;

    memset(set, 0, sizeof(*set));
    refs_load_dir(set, refs_path, "refs");
    free(refs_path);
    /* refs.list грузится ДО packed-refs: источники делят номер 1, а при
     * равном номере refset_put оставляет первую запись — так индекс сервера
     * (refs.list) приоритетнее кэша упакованного. */
    refs_load_list(set, dir);
    refs_load_packed(set, dir);
    for (i = 0; i < set->count; i++)
        ref_resolve(set, &set->items[i], 0);
    if (set->count > 1)                  /* qsort(NULL, 0) — UB по стандарту */
        qsort(set->items, set->count, sizeof(*set->items), ref_name_cmp);
    refset_reindex(set);   /* порядок изменился: номера в индексе устарели */
    return set->count;
}

/* ---- ленивое чтение ссылок (срез 15) ----
 *
 * Точечным командам (rev-parse и rev-list) нужна ОДНА ссылка, а refs_load
 * читает весь набор: на 60 000 ссылок это 73 мс против 1,7 мс у git.
 * Ленивый путь ищет по порядку источников — свободный файл refs/<имя>,
 * refs.list сервера, packed-refs — и набор не строит; for-each-ref
 * по-прежнему читает всё (он показывает все ссылки).
 *
 * Порядок источников (срез 19): refs.list — сводный индекс сервера, он
 * приоритетнее packed-refs (тот — кэш упакованного, обновляемый только
 * pack-refs, и после записи ссылки в нём остаётся прежнее значение).
 * Прежний порядок (packed-refs выше refs.list) отдавал бы устаревшее
 * значение ссылки, обновлённой в refs.list без свободного файла.
 *
 * Разбор строк packed-refs остаётся в ядре (refs_next_packed_s): C знает
 * только поля результата, ни «hex + 41», ни курсоров. Порядок файла не
 * проверяется: сначала перебор с ранним выходом (git пишет packed-refs
 * отсортированным и сообщает это в шапке файла), а если так ничего не
 * нашлось — полный перебор без выхода. Поэтому отсортированный файл даёт
 * быстрый ответ, а любой другой — верный.
 */

#define REF_CHAIN_MAX 8

struct lazy_refs {
    const char *dir;
    unsigned char *packed;  /* содержимое packed-refs (или NULL) */
    uint64_t packed_len;
    int packed_state;       /* 0 — не открывали, 1 — прочитан, -1 — нет */
    unsigned char *list;    /* содержимое refs.list (или NULL) */
    uint64_t list_len;
    int list_state;
};

static void lazy_reset(struct lazy_refs *lazy, const char *dir)
{
    memset(lazy, 0, sizeof(*lazy));
    lazy->dir = dir;
}

static void lazy_release(struct lazy_refs *lazy)
{
    free(lazy->packed);
    free(lazy->list);
    memset(lazy, 0, sizeof(*lazy));
}

/* Сравнение имён ссылок побайтно: как strcmp, но длины известны. */
static int name_cmp(const char *left, size_t left_len, const char *right,
                    size_t right_len)
{
    size_t common = left_len < right_len ? left_len : right_len;
    int result = memcmp(left, right, common);

    if (result != 0)
        return result;
    if (left_len == right_len)
        return 0;
    return left_len < right_len ? -1 : 1;
}

/* Содержимое файла хранилища с кэшем на время команды: 1 — файл есть. */
static int lazy_file(struct lazy_refs *lazy, const char *name,
                     unsigned char **content, uint64_t *len, int *state)
{
    char *path;

    if (*state == 0) {
        path = join_path(lazy->dir, name);
        *content = read_file_if_exists(path, len);
        free(path);
        *state = *content != NULL ? 1 : -1;
    }
    return *state == 1;
}

/* 40 hex записи в out — с приведением к строчным тем же ядром, что и
 * refs_load_packed (поведение прежнего пути не меняется). */
static int copy_hex(const char *hex, char out[41])
{
    unsigned char bin[20];
    char normalized[41];

    if (sha_hex_to_bin(hex, bin) != 1)
        return 0;
    normalized[40] = '\0';
    if (sha_bin_to_hex(bin, normalized) != 1)
        return 0;
    memcpy(out, normalized, sizeof(normalized));
    return 1;
}

/* Шапка packed-refs сообщает, отсортирован ли файл: git пишет
 * «# pack-refs with: … sorted». Признак ищется в первой строке (до 200 байт);
 * без шапки или без слова «sorted» идём перебором. */
static int packed_sorted(const struct lazy_refs *lazy)
{
    static const char word[] = "sorted";
    uint64_t limit = lazy->packed_len < 200 ? lazy->packed_len : 200;
    uint64_t i;

    if (lazy->packed_len == 0 || lazy->packed[0] != '#')
        return 0;
    for (i = 0; i + sizeof(word) - 1 <= limit; i++)
        if (memcmp(lazy->packed + i, word, sizeof(word) - 1) == 0)
            return 1;
    return 0;
}

/* Поиск в packed-refs. Отсортированный файл — двоичным поиском в ядре
 * (refs_find_packed, O(log N)); иначе перебор ядром с ранним выходом по
 * порядку и, при промахе, полный перебор (верно при любом порядке). */
static int packed_find(struct lazy_refs *lazy, const char *name,
                       size_t name_len, char out[41])
{
    int pass;

    if (!lazy_file(lazy, "packed-refs", &lazy->packed, &lazy->packed_len,
                   &lazy->packed_state))
        return 0;
    if (packed_sorted(lazy)) {
        refs_find_packed_request request;
        struct kernel_packed_ref found;
        long got;

        request.packed = (uint64_t)(uintptr_t)lazy->packed;
        request.len = lazy->packed_len;
        request.name = (uint64_t)(uintptr_t)name;
        request.name_len = name_len;
        request.out = (uint64_t)(uintptr_t)&found;
        got = refs_find_packed(&request);
        if (got == 1)
            return copy_hex((const char *)(uintptr_t)found.hex, out);
        return 0;                   /* промах при отсортированном файле — точный */
    }
    for (pass = 0; pass < 2; pass++) {
        uint64_t cursor = 0;

        for (;;) {
            refs_next_packed_s_request request;
            struct kernel_packed_ref packed;
            int cmp;

            request.packed = (uint64_t)(uintptr_t)lazy->packed;
            request.len = lazy->packed_len;
            request.cursor = (uint64_t)(uintptr_t)&cursor;
            request.out = (uint64_t)(uintptr_t)&packed;
            if (refs_next_packed_s(&request) != 1)
                break;
            cmp = name_cmp(name, name_len,
                           (const char *)(uintptr_t)packed.name,
                           (size_t)packed.name_len);
            if (cmp == 0) {
                if (copy_hex((const char *)(uintptr_t)packed.hex, out))
                    return 1;
                continue;   /* строка с тем же именем, но битым hex */
            }
            if (pass == 0 && cmp < 0)
                break;          /* имя перешло за цель: файл отсортирован */
        }
    }
    return 0;
}

/* Поиск в refs.list сервера: строки «<40 hex>\t<имя>», как в refs_load_list
 * (формат сервера; своих правил имён здесь нет). Ранний выход тот же. */
static int list_find(struct lazy_refs *lazy, const char *name,
                     size_t name_len, char out[41])
{
    int pass;

    if (!lazy_file(lazy, "refs.list", &lazy->list, &lazy->list_len,
                   &lazy->list_state))
        return 0;
    for (pass = 0; pass < 2; pass++) {
        uint64_t pos = 0;

        while (pos < lazy->list_len) {
            uint64_t end = pos;

            while (end < lazy->list_len && lazy->list[end] != '\n')
                end++;
            if (end > pos + 41
                && (lazy->list[pos + 40] == '\t'
                    || lazy->list[pos + 40] == ' ')) {
                int cmp = name_cmp(name, name_len,
                                   (const char *)lazy->list + pos + 41,
                                   (size_t)(end - pos - 41));

                if (cmp == 0) {
                    if (copy_hex((const char *)lazy->list + pos, out))
                        return 1;
                    pos = end + 1;      /* строка с битым hex — дальше */
                    continue;
                }
                if (pass == 0 && cmp < 0)
                    break;      /* имя перешло за цель: файл отсортирован */
            }
            pos = end + 1;
        }
    }
    return 0;
}

/* Ссылка по полному имени без чтения всего набора. Порядок источников как у
 * refs_load: свободный файл (0), refs.list (1), packed-refs (2). Имя цели
 * символической ссылки проверяет ref_name_valid — то же ядро, что и у
 * refs_load_file; имена с «..»/без '/' до файла не доходят (иначе ленивый
 * путь открывал бы файлы вне хранилища, чего прежний путь не делал). */
static int lazy_find_depth(struct lazy_refs *lazy, const char *name,
                           size_t name_len, char out[41], int depth)
{
    char file[4096];
    unsigned char bin[20];
    const char *target;
    size_t target_len;
    long kind;

    if (depth > REF_CHAIN_MAX || name_len == 0 || name_len >= sizeof(file))
        return 0;
    memcpy(file, name, name_len);
    file[name_len] = '\0';
    if (ref_name_valid(file, name_len) == 1) {
        char *path = join_path(lazy->dir, file);
        uint64_t len = 0;
        unsigned char *content = read_file_if_exists(path, &len);

        free(path);
        if (content != NULL) {
            kind = parse_loose_ref(content, len, bin, &target, &target_len);
            if (kind == 1) {
                out[40] = '\0';
                if (sha_bin_to_hex(bin, out) == 1) {
                    free(content);
                    return 1;
                }
                free(content);
                return 0;
            }
            if (kind == 2 && target != NULL) {
                /* Имя цели смотрит в content: спускаемся, пока буфер жив. */
                int found = lazy_find_depth(lazy, target, target_len, out,
                                           depth + 1);

                free(content);
                return found;
            }
            free(content);
        }
    }
    if (list_find(lazy, name, name_len, out))
        return 1;
    return packed_find(lazy, name, name_len, out);
}

static int lazy_find(struct lazy_refs *lazy, const char *name, size_t name_len,
                     char out[41])
{
    return lazy_find_depth(lazy, name, name_len, out, 0);
}
/* Цель HEAD: 1 — 40 hex в out; 0 — HEAD нет или он не разрешается (unborn). */
static int head_target(struct refset *set, struct lazy_refs *lazy,
                       const char *dir, char out[41])
{
    char *path = join_path(head_root(dir), "HEAD");
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    unsigned char bin[20];
    const char *target;
    size_t target_len;
    long kind;
    int found = 0;

    free(path);
    if (content == NULL)
        return 0;
    kind = parse_loose_ref(content, len, bin, &target, &target_len);
    if (kind == 1) {
        out[40] = '\0';
        found = sha_bin_to_hex(bin, out) == 1;
    } else if (kind == 2 && target != NULL) {
        if (set != NULL) {
            struct ref_entry *entry = refset_find(set, target, target_len);

            entry = ref_resolve(set, entry, 0);
            if (entry != NULL && entry->resolved) {
                memcpy(out, entry->sha, sizeof(entry->sha));
                found = 1;
            }
        } else {
            found = lazy_find(lazy, target, target_len, out);
        }
    }
    free(content);
    return found;
}

/* Поиск ссылки по имени: сначала само имя, затем правила git
 * (ref_rev_parse_rules): refs/, refs/tags/, refs/heads/, refs/remotes/ и
 * refs/remotes/<имя>/HEAD. «HEAD» — файл HEAD хранилища. */
static int lookup_ref(struct refset *set, struct lazy_refs *lazy,
                      const char *dir, const char *name, size_t name_len,
                      char out[41])
{
    struct ref_entry *entry;

    if (name_len == 4 && memcmp(name, "HEAD", 4) == 0)
        return head_target(set, lazy, dir, out);
    if (set == NULL)
        return lazy_find(lazy, name, name_len, out);
    entry = refset_find(set, name, name_len);
    entry = ref_resolve(set, entry, 0);
    if (entry != NULL && entry->resolved) {
        memcpy(out, entry->sha, sizeof(entry->sha));
        return 1;
    }
    return 0;
}

/* Предел разыменований тега: у git цепочка annotated tag разыменовывается до
 * объекта, цикл отвергается. 64 — с запасом на любую разумную цепочку. */
#define PEEL_STEPS 64

/* Итоговый объект цепочки annotated tag — одним запросом к ядру
 * (odb_resolve_deref_s, срез 14): 1 — in out 40 hex итогового объекта,
 * *type — его тип из структуры результата (RDX регистровой версии C не
 * видит, поэтому второй запрос в индекс больше не нужен); 0 — объекта нет;
 * -1 — неверные данные; -2 — предел шагов; -3 — отказ чтения; -4 — тело
 * тега не влезло во вместимость (срез 15: раньше «не влезло» сливалось с
 * -1, и драйвер зря повторял запрос на битых данных). Повтор — только на
 * -4; предел повторов — 12. */
static long resolve_deref(struct store *store, const char *hex, char out[41],
                          unsigned *type, unsigned char **buf, size_t *cap)
{
    odb_resolve_deref_s_request request;
    struct kernel_idx_entry start;
    unsigned char sha[20];
    uint64_t target_type = 0;
    uint64_t tried;
    int attempts = 0;
    long got;

    /* Срез 22: на свободных объектах .git цепочку тегов разыменовывает
     * драйвер (git_deref) — регистровая odb_resolve_deref работает по
     * objects.idx, которого у .git нет. */
    if (backend == BACKEND_GIT)
        return git_deref(hex, out, type, buf, cap);

    /* Вместимость стартового буфера — по размеру тела самого объекта, если
     * это тег: тело тега маленькое, и повторов «не влезло» тогда не бывает.
     * Нужно это потому, что -1 у odb_resolve_deref значит и «данные битые»,
     * и «не влезло» (долг CONTRACT п. 19б, коды разводит срез ядра). */
    store_lookup(store, hex, &start);
    if (start.found == 1 && start.type == OBJ_TAG
        && (uint64_t)*cap < start.size + 1) {
        *cap = (size_t)(start.size + 1);
        *buf = xrealloc(*buf, *cap);
    }
    tried = (uint64_t)*cap;
    for (;;) {
        memset(&request, 0, sizeof(request));
        request.idx = (uint64_t)(uintptr_t)store->idx;
        request.idx_len = store->idx_len;
        request.table = (uint64_t)(uintptr_t)store->table;
        request.bits = store->table_bits;
        request.hex = (uint64_t)(uintptr_t)hex;
        request.sha = (uint64_t)(uintptr_t)sha;
        request.steps = PEEL_STEPS;
        request.cb = (uint64_t)(uintptr_t)read_callback;
        request.ctx = (uint64_t)(uintptr_t)store;
        request.buf = (uint64_t)(uintptr_t)*buf;
        request.cap = tried;
        request.type_out = (uint64_t)(uintptr_t)&target_type;
        got = odb_resolve_deref_s(&request);
        attempts++;
        if (got != -4 || tried >= (4u << 20) || attempts >= 12)
            break;   /* -1 (битые данные) больше не повторяется */
        tried = tried == 0 ? 4096 : tried * 4;
        *buf = xrealloc(*buf, (size_t)tried);
        *cap = (size_t)tried;
    }
    if (got != 1)
        return got;
    out[40] = '\0';
    if (sha_bin_to_hex(sha, out) != 1)
        return -1;
    *type = (unsigned)target_type;
    return 1;
}

/* ----------------------------- срез 17: ^{…} и <rev>:<path> --------------
 *
 * Две оставшиеся формы gitsignals внутри готовых команд: cat-file -p/-t/-s/-e
 * «$oid:путь» (три вызова) и cat-file -e «$nid^{commit}» (один). Правила сняты
 * пробами настоящего git 2.53.0 (build/minigit5_probe_{a,b,d,e,f,g,k,l,m,n});
 *
 * ^{commit} и родня. Суффиксы ^{…} снимаются с конца и применяются слева
 * направо. Тип требуемого объекта — commit, tree, blob, tag («object» — любой,
 * ничего не снимается; пустые скобки «^{}» — цепочка тегов разыменовывается до
 * конца ядром). Иначе объект разыменовывается ПО ОДНОМУ шагу, пока тип не
 * совпал: шаг annotated tag — его цель (ядро: tag_target), шаг коммита — его
 * дерево (ядро: commit_tree_sha). Отсюда два неочевидных правила git:
 * «avc^{tag}» отдаёт сам тег (совпал сразу), а «HEAD^{blob}» говорит
 * «dereferences to tree type» (коммит разыменовался в своё дерево).
 * Несовпадение — две строки git и код 128:
 *   error: <арг>: expected <тип> type, but the object dereferences to <факт>
 *   fatal: Not a valid object name <арг>
 * Незнакомый суффикс («HEAD^{bogus}») и обломанная цепочка тегов — просто
 * неразрешимое имя, без строки «error:».
 *
 * <rev>:<path>. Ревизия — до ПЕРВОГО двоеточия (второе и дальше — уже часть
 * пути, проба «HEAD:a.txt:x»). Цепочка annotated tag разыменовывается до
 * конца, у коммита берётся его дерево, у дерева — само дерево; у блоба пути
 * нет вовсе. Путь проходится по компонентам от дерева: ведущие «./»
 * отбрасываются («HEAD:./a.txt» работает, в сообщении об ошибке их уже нет),
 * пустой путь («HEAD:») — само дерево, хвостовой слэш («HEAD:sub/») требует,
 * чтобы последний объект был деревом. Внутренние «.», «..» и «//» НЕ
 * нормализуются: у git их в дереве тоже нет («HEAD:sub/../a.txt» — отказ).
 * Ведущий «../» — отказ «не поддержано»: у git это «'<путь>' is outside
 * repository at '<корень>':, а рабочего каталога у мини-гита нет, спросить
 * нечего. Конечный объект по режиму записи: 040000 — дерево, 160000 — коммит
 * подмодуля, остальное (100644, 100755, 120000) — блоб.
 * Ненайденный путь — отказ 128 с текстом git «fatal: path '<путь>' does not
 * exist in '<ревизия>'» для ВСЕХ форм, включая -e (у отсутствующего объекта
 * -e даёт код 1 и тишину, у отсутствующего пути — 128 и этот текст).
 * Второй текст того же места у git («path '<путь>' exists on disk, but not in
 * '<ревизия>'») выбирается по lstat рабочего каталога; рабочего каталога у
 * мини-гита нет, поэтому печатается всегда первый (см. отчёт среза 17).
 *
 * Обход дерева — на ядре: тела деревьев читает odb_get_hashed, записи
 * перечисляет tree_next_entry_s. Имя записи сравнивается memcmp здесь, в
 * драйвере: результат tree_find_entry (режим в R8, SHA в R9) из C не виден,
 * обёртки со структурным выходом у неё нет, а заводить её в ядре этот срез не
 * вправе. Сравнение побайтное и без нормализации — ровно как в tree_find_entry.
 */

static int peel_step(struct store *store, const char current[41], char next[41],
                     unsigned char **buf, size_t *cap);
static int resolve_rev(struct store *store, struct refset *set,
                       struct lazy_refs *lazy, const char *dir, const char *arg,
                       char out[41]);

/* Печаталась ли строка «error: … expected … type, but … dereferences to …».
 * Нужна потому, что rev-parse и rev-list БЕЗ --verify разрешают аргумент
 * дважды (как ревизию и как путь) и потому печатают эту строку дважды
 * (пробы build/minigit5_probe_n.log, N08 и N12). */
static int peel_mismatch;
static char peel_error[4096];

static void peel_error_again(void)
{
    if (peel_mismatch && peel_error[0] != '\0')
        fputs(peel_error, stderr);
}

/* Тип объекта по имени суффикса ^{…}; 0 — имени такого типа нет. */
static int suffix_type(const char *suffix, size_t len)
{
    if (len == 6 && memcmp(suffix, "commit", 6) == 0)
        return (int)OBJ_COMMIT;
    if (len == 4 && memcmp(suffix, "tree", 4) == 0)
        return (int)OBJ_TREE;
    if (len == 4 && memcmp(suffix, "blob", 4) == 0)
        return (int)OBJ_BLOB;
    if (len == 3 && memcmp(suffix, "tag", 3) == 0)
        return (int)OBJ_TAG;
    return 0;
}

/* Один суффикс ^{…}: 1 — объект найден и приведён к типу, 0 — нет (тогда
 * либо напечатана строка «error:», либо имя просто не разрешается).
 * arg — аргумент целиком, как его дали: он печатается в строке «error:» о
 * несовпадении типа. base — имя ревизии без суффиксов: его печатает git,
 * когда у annotated tag нет объекта-цели («error: missing object referenced
 * by '<base>'», пробы build/minigit5_probe_p.log). */
static int peel_apply(struct store *store, const char *arg, const char *base,
                      const char *suffix, size_t suffix_len, char hex[41])
{
    unsigned char *buf = NULL;
    size_t cap = 0;
    struct kernel_idx_entry idx;
    unsigned type;
    unsigned steps = 0;
    int want;

    if (suffix_len == 0) {
        /* ^{} — цепочка annotated tag разыменовывается до конца, шаг за
         * шагом: только так видно, что цель тега в хранилище отсутствует, —
         * у git это отдельная строка «error: missing object referenced by». */
        for (;;) {
            char next[41];

            store_lookup(store, hex, &idx);
            if (idx.found != 1 || idx.type != OBJ_TAG)
                break;
            if (peel_step(store, hex, next, &buf, &cap) != 1)
                break;
            store_lookup(store, next, &idx);
            if (idx.found != 1) {
                free(buf);
                snprintf(peel_error, sizeof(peel_error),
                         "error: missing object referenced by '%s'\n", base);
                fputs(peel_error, stderr);
                peel_mismatch = 1;
                return 0;
            }
            memcpy(hex, next, sizeof(next));
            if (++steps >= PEEL_STEPS)
                break;
        }
        free(buf);
        store_lookup(store, hex, &idx);
        return idx.found == 1;
    }
    if (suffix_len == 6 && memcmp(suffix, "object", 6) == 0)
        return 1;               /* «любой объект»: снимать нечего */
    want = suffix_type(suffix, suffix_len);
    if (want == 0)
        return 0;               /* у git это просто неразрешимое имя */
    store_lookup(store, hex, &idx);
    if (idx.found != 1)
        return 0;
    type = (unsigned)idx.type;
    while ((int)type != want && steps++ < PEEL_STEPS) {
        if (type == OBJ_TAG) {
            char next[41];

            if (peel_step(store, hex, next, &buf, &cap) != 1) {
                free(buf);
                return 0;
            }
            memcpy(hex, next, sizeof(next));
        } else if (type == OBJ_COMMIT) {
            unsigned char bin[20];
            uint64_t len = store_body(store, hex, idx.size, &buf, &cap);

            if (commit_tree_sha(buf, len, bin) != 1) {
                free(buf);
                return 0;
            }
            hex[40] = '\0';
            if (sha_bin_to_hex(bin, hex) != 1) {
                free(buf);
                return 0;
            }
        } else {
            break;              /* блоб и дерево дальше не разыменовываются */
        }
        store_lookup(store, hex, &idx);
        if (idx.found != 1) {
            free(buf);
            return 0;
        }
        type = (unsigned)idx.type;
    }
    free(buf);
    if ((int)type != want) {
        /* ^{tree} от не-дерева — единственное место, где ожидание стенда 14
         * («не поддержано», код 129) расходится с текстом git. Оно снимается
         * отдельным срезом вместе со своим ожиданием; здесь сохранено, чтобы
         * прежние сверки не менялись. */
        if (want == (int)OBJ_TREE) {
            char what[64];

            snprintf(what, sizeof(what), "<rev>^{tree} for %s objects",
                     type_name((uint64_t)type));
            unsupported(what, "git peels the tag chain to a blob and rejects "
                              "it (\"expected tree type, but the object "
                              "dereferences to blob type\"); only commits and "
                              "trees have a tree");
        }
        snprintf(peel_error, sizeof(peel_error),
                 "error: %s: expected %s type, but the object dereferences to "
                 "%s type\n", arg, type_name((uint64_t)want),
                 type_name((uint64_t)type));
        fputs(peel_error, stderr);
        peel_mismatch = 1;
        return 0;
    }
    return 1;
}


/* ---- срез 24b: навигация к родителям (<rev>~N, <rev>^N) ----------------
 *
 * Правила git 2.53.0, снятые пробами build/minigit-12_probe_b.log и
 * build/minigit-12_probe_c.log (упакованный репозиторий с слиянием, тегами,
 * блобом и деревом):
 *   * «^» без числа и «~» без числа — шаг 1; ведущие нули десятичные
 *     («^01» — первый родитель, «~01» — один шаг);
 *   * «^0» — не шаг, а разыменование ДО КОММИТА: у коммита он сам, у
 *     annotated тега — коммит из цепочки;
 *   * «^N» и «~N» сначала разыменовывают цепочку annotated tag до коммита,
 *     и только потом шагают («v1^1» — первый родитель коммита тега);
 *   * не-коммит (блоб, дерево) — строка «error: object <sha> is a <тип>, not a
 *     commit» (печатается ДВАЖДЫ у rev-parse/rev-list без --verify — общий
 *     механизм peel_error_again) и отказ; у тега на блоб в строке стоит SHA
 *     ЦЕЛИ, а не тега;
 *   * мало родителей/шагов (третий родитель у двуродительского коммита,
 *     «~200» за корень) и нечисловой суффикс («HEAD^x») — ТОЛЬКО отказ, без
 *     строки «error:»;
 *   * порядок суффиксов — слева направо: «HEAD~1^{tree}», «HEAD^0^{tree}»,
 *     «HEAD^2:side.txt» работают, а «HEAD^{tree}~1» падает на «не коммит».
 */

/* Тело коммита и N-й родитель (1 — первый). 0 — родителей меньше. */
static int commit_parent_n(struct store *store, const char *hex,
                           unsigned long n, char out[41])
{
    struct kernel_idx_entry idx;
    unsigned char *buf = NULL;
    size_t cap = 0;
    uint64_t len;
    uint64_t cursor = 0;
    unsigned long seen = 0;
    int found = 0;

    if (n == 0)
        return 0;
    store_lookup(store, hex, &idx);
    if (idx.found != 1 || (int)idx.type != OBJ_COMMIT)
        return 0;
    len = store_body(store, hex, idx.size, &buf, &cap);
    for (;;) {
        commit_next_parent_s_request request;
        struct kernel_parent parent;

        memset(&parent, 0, sizeof(parent));
        request.body = (uint64_t)(uintptr_t)buf;
        request.len = len;
        request.cursor = (uint64_t)(uintptr_t)&cursor;
        request.out = (uint64_t)(uintptr_t)&parent;
        if (commit_next_parent_s(&request) != 1)
            break;
        if (++seen == n) {
            memcpy(out, (const void *)(uintptr_t)parent.hex, 40);
            out[40] = '\0';
            found = 1;
            break;
        }
    }
    free(buf);
    return found;
}

/* Разыменовать цепочку annotated tag до конечного объекта. 1 — есть (hex и
 * тип обновлены), 0 — объекта нет. */
static int peel_to_target(struct store *store, char hex[41], unsigned *type)
{
    struct kernel_idx_entry idx;
    unsigned char *buf = NULL;
    size_t cap = 0;
    unsigned steps = 0;

    store_lookup(store, hex, &idx);
    if (idx.found != 1)
        return 0;
    *type = (unsigned)idx.type;
    while (*type == OBJ_TAG && steps++ < PEEL_STEPS) {
        char next[41];

        if (peel_step(store, hex, next, &buf, &cap) != 1) {
            free(buf);
            return 0;
        }
        memcpy(hex, next, sizeof(next));
        store_lookup(store, hex, &idx);
        if (idx.found != 1) {
            free(buf);
            return 0;
        }
        *type = (unsigned)idx.type;
    }
    free(buf);
    return 1;
}

/* «Не коммит»: строка git и отказ суффикса (текст повторяет вызывающий —
 * peel_error_again, как для ^{…}). */
static int not_a_commit(const char *hex, unsigned type)
{
    snprintf(peel_error, sizeof(peel_error),
             "error: object %s is a %s, not a commit\n", hex,
             type_name((uint64_t)type));
    fputs(peel_error, stderr);
    peel_mismatch = 1;
    return 0;
}

/* Шаг к родителю: 1 — в out результат, 0 — нет (текст «error:» уже
 * напечатан, если он у git есть). n = 0 — только разыменование до коммита. */
static int parent_move(struct store *store, char hex[41], unsigned long n)
{
    char next[41];
    unsigned type = 0;

    if (!peel_to_target(store, hex, &type))
        return 0;
    if (type != OBJ_COMMIT)
        return not_a_commit(hex, type);
    if (n == 0)
        return 1;
    if (!commit_parent_n(store, hex, n, next))
        return 0;
    memcpy(hex, next, sizeof(next));
    return 1;
}

/* «~N» — N шагов по первым родителям (N = 0 — только проверка «коммит»). */
static int ancestor_move(struct store *store, char hex[41], unsigned long n)
{
    unsigned type = 0;
    unsigned long step;

    if (!peel_to_target(store, hex, &type))
        return 0;
    if (type != OBJ_COMMIT)
        return not_a_commit(hex, type);
    for (step = 0; step < n; step++)
        if (!parent_move(store, hex, 1))
            return 0;
    return 1;
}

/* Суффикс ревизии в порядке текста: ^{…}, ^N, ~N. */
enum rev_op_kind { REV_OP_PEEL = 0, REV_OP_PARENT = 1, REV_OP_ANCESTOR = 2 };

struct rev_op {
    int kind;
    const char *text;       /* REV_OP_PEEL: что внутри скобок */
    size_t len;             /* REV_OP_PEEL: его длина */
    unsigned long count;    /* REV_OP_PARENT / REV_OP_ANCESTOR: N */
};

/* Тип объекта по режиму записи дерева (tree_mode_type — то же для печати). */
static unsigned mode_type(uint64_t mode)
{
    uint64_t kind = mode & 0170000u;

    if (kind == 0040000u)
        return OBJ_TREE;
    if (kind == 0160000u)
        return OBJ_COMMIT;
    return OBJ_BLOB;
}

/* Запись дерева по имени: 1 — найдено (SHA в out, режим в *mode), 0 — нет
 * или это не дерево. Тело дерева читает odb_get_hashed, записи перечисляет
 * tree_next_entry_s, имена сравниваются побайтно (см. шапку среза). */
static int tree_entry_find(struct store *store, const char *tree_hex,
                           const char *name, size_t name_len, char out[41],
                           uint64_t *mode, unsigned char **buf, size_t *cap)
{
    struct kernel_idx_entry idx;
    tree_next_entry_s_request request;
    struct kernel_tree_entry entry;
    uint64_t cursor = 0;
    uint64_t len;
    long rc;

    store_lookup(store, tree_hex, &idx);
    if (idx.found != 1 || idx.type != OBJ_TREE)
        return 0;
    len = store_body(store, tree_hex, idx.size, buf, cap);
    request.body = (uint64_t)(uintptr_t)*buf;
    request.len = len;
    request.cursor = (uint64_t)(uintptr_t)&cursor;
    request.out = (uint64_t)(uintptr_t)&entry;
    for (;;) {
        rc = tree_next_entry_s(&request);
        if (rc == 0)
            return 0;
        if (rc < 0)
            fatal("tree object is malformed");
        if (entry.name_len == (uint64_t)name_len
            && memcmp((const void *)(uintptr_t)entry.name, name,
                      name_len) == 0) {
            *mode = entry.mode;
            out[40] = '\0';
            if (sha_bin_to_hex((const void *)(uintptr_t)entry.sha, out) != 1)
                fatal("sha_bin_to_hex failed");
            return 1;
        }
    }
}

/* «Такого пути в ревизии нет» — факт, который resolve_rev сообщает
 * вызывающему: у форм одного объекта это отказ 128 с текстом git
 * «fatal: path '<путь>' does not exist in '<ревизия>'», у batch-форм —
 * «<вход> missing» и код 0, у rev-parse без --verify — сначала аргумент на
 * stdout, потом отказ, а у rev-parse --verify — «fatal: Needed a single
 * revision» БЕЗ строки про путь (пробы build/minigit5_probe_p.log). Поэтому
 * текст готовится здесь, а печатает его тот, кто знает свою форму.
 *
 * Путь печатается так, как остался после отбрасывания ведущих «./»
 * (проба: «HEAD:./nosuch» -> «path 'nosuch' does not exist in 'HEAD'»). */
static int path_missing;
static char path_error[16384];

static int path_absent(const char *path, const char *rev)
{
    snprintf(path_error, sizeof(path_error),
             "fatal: path '%s' does not exist in '%s'\n", path, rev);
    path_missing = 1;
    return 0;
}

/* <rev>:<path> в 40 hex объекта, на который указывает путь: 1 — разрешено,
 * 0 — ревизия не разрешилась (текст печатает вызывающий, как и для прочих
 * имён); ненайденный путь — отказ 128 прямо здесь (path_absent). */
static int path_resolve(struct store *store, struct refset *set,
                        struct lazy_refs *lazy, const char *dir,
                        const char *arg, char out[41])
{
    const char *colon = strchr(arg, ':');
    const char *path;
    char *rev;
    char hex[41];
    char next[41];
    unsigned char *buf = NULL;
    size_t cap = 0;
    struct kernel_idx_entry idx;
    unsigned type;
    unsigned steps = 0;

    rev = xmalloc((size_t)(colon - arg) + 1);
    memcpy(rev, arg, (size_t)(colon - arg));
    rev[colon - arg] = '\0';
    path = colon + 1;

    /* Пустая ревизия («:путь») у git — обращение к индексу, а не к ревизии. */
    if (rev[0] == '\0') {
        free(rev);
        unsupported("':<path>'",
                    "an empty <rev> means the index; minigit has no index and "
                    "gitsignals.sh does not use this form");
    }
    if (!resolve_rev(store, set, lazy, dir, rev, hex)) {
        free(rev);
        return 0;
    }
    /* От дерева ревизии: цепочка тегов — до конца, коммит — своё дерево. */
    store_lookup(store, hex, &idx);
    if (idx.found != 1) {
        free(rev);
        return 0;
    }
    type = (unsigned)idx.type;
    while (type == OBJ_TAG && steps++ < PEEL_STEPS) {
        if (peel_step(store, hex, next, &buf, &cap) != 1)
            break;
        memcpy(hex, next, sizeof(next));
        store_lookup(store, hex, &idx);
        if (idx.found != 1)
            break;
        type = (unsigned)idx.type;
    }
    if (type == OBJ_COMMIT) {
        unsigned char bin[20];
        uint64_t len = store_body(store, hex, idx.size, &buf, &cap);

        if (commit_tree_sha(buf, len, bin) != 1) {
            free(buf);
            free(rev);
            return 0;
        }
        hex[40] = '\0';
        if (sha_bin_to_hex(bin, hex) != 1) {
            free(buf);
            free(rev);
            return 0;
        }
        type = OBJ_TREE;
    }
    /* Ведущие «./» — отбрасываются, ведущий «../» — путь вне хранилища. */
    while (path[0] == '.' && path[1] == '/')
        path += 2;
    if (path[0] == '.' && path[1] == '.' && (path[2] == '/' || path[2] == '\0')) {
        char what[4096];

        free(buf);
        snprintf(what, sizeof(what), "<rev>:<path> (%s)", arg);
        free(rev);
        unsupported(what, "a leading '../' makes the path leave the work tree "
                          "(\"'<path>' is outside repository at '<root>' at "
                          "git); minigit has no work tree");
    }
    if (path[0] != '\0') {
        const char *rest = path;
        int absent = (type != OBJ_TREE);   /* у блоба пути нет вовсе */

        while (!absent) {
            const char *slash = strchr(rest, '/');
            size_t len = slash != NULL ? (size_t)(slash - rest) : strlen(rest);
            uint64_t mode = 0;
            int trailing;

            if (len == 0) {
                /* «/», «//», «sub//b.txt»: пустой компонент у git не находится */
                absent = 1;
                break;
            }
            if (!tree_entry_find(store, hex, rest, len, next, &mode, &buf,
                                 &cap)) {
                absent = 1;
                break;
            }
            trailing = (slash != NULL && slash[1] == '\0');
            if (slash == NULL || trailing) {
                /* хвостовой слэш требует дерева: «HEAD:a.txt/» — отказ */
                absent = trailing && mode_type(mode) != OBJ_TREE;
                if (!absent)
                    memcpy(hex, next, sizeof(next));
                break;
            }
            if (mode_type(mode) != OBJ_TREE) {
                /* середина пути — не дерево: «HEAD:a.txt/x» — отказ */
                absent = 1;
                break;
            }
            memcpy(hex, next, sizeof(next));
            rest = slash + 1;
        }
        if (absent) {
            int rc = path_absent(path, rev);   /* текст печатает вызывающий */

            free(buf);
            free(rev);
            return rc;
        }
    }
    free(buf);
    free(rev);
    memcpy(out, hex, 41);
    return 1;
}

/* «Короткий SHA неоднозначен» — факт, который resolve_rev сообщает
 * вызывающему: диагностику печатает он, потому что у rev-parse с --verify и
 * без него разные строки до fatal, а с -q первая строка не печатается. */
static int prefix_ambiguous;

static void ident_fill(const unsigned char *body, uint64_t len,
                       const char *keyword, int *has, int64_t *when,
                       int64_t *off, int *off_set);
static long calendar_text(int64_t seconds, int64_t offset, int has_offset,
                          int format, char out[64]);

/* Строка кандидата в диагностике неоднозначного префикса. У git для коммита она
 * длиннее, чем у блоба или дерева: после типа идёт дата автора (YYYY-MM-DD),
 * тире и тема коммита — снято пробой build/minigit-29_amb2.sh (у коммита
 * git печатает «commit 2021-04-13 - тема 84 — с тире», у блоба только «blob»). */
static void prefix_candidate_line(struct store *store, const char *hex,
                                  unsigned type, size_t abbrev)
{
    struct kernel_idx_entry entry;
    unsigned char *buf = NULL;
    size_t cap = 0;
    uint64_t body_len;
    const char *name = type_name(type);

    if (type != OBJ_COMMIT) {
        fprintf(stderr, "hint:   %.*s %s\n", (int)abbrev, hex, name);
        return;
    }
    store_lookup(store, hex, &entry);
    if (entry.found != 1) {
        fprintf(stderr, "hint:   %.*s %s\n", (int)abbrev, hex, name);
        return;
    }
    body_len = store_body(store, hex, entry.size, &buf, &cap);
    if (body_len > 0) {
        int has = 0;
        int off_set = 0;
        int64_t when = 0;
        int64_t off = 0;
        char date[64];
        uint64_t pos = 0;
        uint64_t end = 0;

        ident_fill(buf, body_len, "author", &has, &when, &off, &off_set);
        if (has && when >= 0 && calendar_text(when, off, off_set, 1, date) > 0) {
            /* тема: первый абзац после заголовков, до перевода строки */
            while (pos + 1 < body_len
                   && !(buf[pos] == '\n' && buf[pos + 1] == '\n'))
                pos++;
            if (pos + 1 < body_len) {
                pos += 2;
                while (pos < body_len && buf[pos] == '\n')
                    pos++;
                end = pos;
                while (end < body_len && buf[end] != '\n')
                    end++;
                fprintf(stderr, "hint:   %.*s %s %s - %.*s\n", (int)abbrev,
                        hex, name, date, (int)(end - pos), (const char *)buf + pos);
                free(buf);
                return;
            }
        }
    }
    free(buf);
    fprintf(stderr, "hint:   %.*s %s\n", (int)abbrev, hex, name);
}

/* Диагностика неоднозначного префикса — как у git 2.53.0:
 *   error: short object ID <префикс> is ambiguous
 *   hint: The candidates are:
 *   hint:   <abbrev> <тип>[ <YYYY-MM-DD автора> - <тема>]  (все, по SHA)
 * Кандидатов находит ядро (odb_prefix_candidates) в отсортированном наборе;
 * сокращение — odb_shortest_prefix по тому же набору. */
static void prefix_ambiguous_message(struct store *store, const char *prefix)
{
    odb_prefix_candidates_request request;
    unsigned char *candidates;
    size_t capacity = 8;
    long count;
    long i;
    size_t prefix_len = strlen(prefix);

    fprintf(stderr, "error: short object ID %s is ambiguous\n", prefix);
    /* Срез 24b: у .git кандидаты — свободные объекты плюс объекты всех паков
     * (диапазон имён .idx ядром), по возрастанию ключей, без повторов. */
    if (backend == BACKEND_GIT) {
        candidates = NULL;
        count = git_prefix_collect(prefix, prefix_len, &candidates);
        if (count < 0) {
            free(candidates);
            return;
        }
        fputs("hint: The candidates are:\n", stderr);
        for (i = 0; i < count; i++) {
            char hex[41];
            struct kernel_idx_entry entry;
            size_t length;

            hex[40] = '\0';
            if (sha_bin_to_hex(candidates + 20 * i, hex) != 1)
                continue;
            length = git_abbrev_length(hex, 0);
            store_lookup(store, hex, &entry);
            prefix_candidate_line(store, hex,
                                  entry.found == 1 ? (unsigned)entry.type : 0,
                                  length);
        }
        free(candidates);
        return;
    }
    store_sorted_keys(store);
    candidates = xmalloc(capacity * 20);
    for (;;) {
        request.keys = (uint64_t)(uintptr_t)store->sorted_keys;
        request.count = (uint64_t)store->sorted_count;
        request.prefix = (uint64_t)(uintptr_t)prefix;
        request.prefix_len = (uint64_t)strlen(prefix);
        request.out = (uint64_t)(uintptr_t)candidates;
        request.out_cap = (uint64_t)capacity;
        count = odb_prefix_candidates(&request);
        if (count < 0 || (size_t)count <= capacity)
            break;
        capacity = (size_t)count;
        candidates = xrealloc(candidates, capacity * 20);
    }
    if (count < 0) {
        free(candidates);
        return;                     /* набор уже проверен: сюда не попадаем */
    }
    fputs("hint: The candidates are:\n", stderr);
    for (i = 0; i < count; i++) {
        char hex[41];
        char name[64];
        odb_shortest_prefix_request shortest;
        struct kernel_idx_entry entry;
        uint64_t length = 0;

        hex[40] = '\0';
        if (sha_bin_to_hex(candidates + 20 * i, hex) != 1)
            continue;
        store_lookup(store, hex, &entry);
        shortest.keys = (uint64_t)(uintptr_t)store->sorted_keys;
        shortest.count = (uint64_t)store->sorted_count;
        shortest.hex = (uint64_t)(uintptr_t)hex;
        shortest.out = (uint64_t)(uintptr_t)&length;
        if (odb_shortest_prefix(&shortest) != 1 || length == 0 || length > 40)
            length = 40;
        memcpy(name, hex, (size_t)length);
        name[length] = '\0';
        fprintf(stderr, "hint:   %s %s\n", name,
                entry.found == 1 ? type_name(entry.type) : "unknown");
    }
    free(candidates);
}

/* Разрешение «<rev>» в 40 hex: 1 — разрешено, 0 — нет. Кроме имён ссылок
 * принимается полный 40 hex (git 2.53 в --verify его существование не
 * проверяет), сокращённый SHA (поиск по префиксу в ядре; у .git — свободные
 * объекты плюс паки, срез 24b), «<rev>:<path>» (path_resolve) и суффиксы
 * «^{…}» (peel_apply — срез 17), «^N»/«~N» (parent_move/ancestor_move —
 * срез 24b). Суффиксы разбираются СЛЕВА НАПРАВО и применяются в порядке
 * текста — как у git. */
static int resolve_rev(struct store *store, struct refset *set,
                       struct lazy_refs *lazy, const char *dir, const char *arg,
                       char out[41])
{
    static const char *const prefixes[] = {
        "", "refs/", "refs/tags/", "refs/heads/", "refs/remotes/",
    };
    char buffer[4096];
    char name[4096];
    size_t arg_len = strlen(arg);
    size_t name_len;
    size_t i;
    size_t pos;
    size_t op_count = 0;
    size_t peel_count = 0;
    int bad_op = 0;
    struct rev_op ops[16];

    prefix_ambiguous = 0;
    peel_mismatch = 0;
    peel_error[0] = '\0';
    path_missing = 0;
    path_error[0] = '\0';

    /* «<rev>:<path>» — путь по дереву ревизии; разделяет ПЕРВОЕ двоеточие. */
    if (strchr(arg, ':') != NULL)
        return path_resolve(store, set, lazy, dir, arg, out);

    /* Суффиксы ревизии разбираются СЛЕВА НАПРАВО и применяются в том же
     * порядке — как у git 2.53.0 (срез 24b): «HEAD~1^{tree}» — шаг, затем
     * разыменование; «HEAD^{tree}~1» — разыменование, затем шаг (падает на
     * «не коммит»). База имени — всё до первого «^» или «~». */
    pos = 0;
    while (pos < arg_len && arg[pos] != '^' && arg[pos] != '~')
        pos++;
    if (pos >= sizeof(name))
        return 0;
    memcpy(name, arg, pos);
    name[pos] = '\0';
    name_len = pos;
    while (pos < arg_len && !bad_op
           && op_count < sizeof(ops) / sizeof(ops[0])) {
        char kind = arg[pos++];

        if (kind == '^' && pos < arg_len && arg[pos] == '{') {
            size_t close = pos + 1;

            while (close < arg_len && arg[close] != '}')
                close++;
            if (close >= arg_len) {
                bad_op = 1;     /* «^{tree» — незакрытый суффикс */
                break;
            }
            ops[op_count].kind = REV_OP_PEEL;
            ops[op_count].text = arg + pos + 1;
            ops[op_count].len = close - (pos + 1);
            ops[op_count].count = 0;
            op_count++;
            peel_count++;
            pos = close + 1;
            continue;
        }
        {
            unsigned long value = 0;
            size_t digits = 0;

            while (pos < arg_len && arg[pos] >= '0' && arg[pos] <= '9') {
                if (value < 1000000ul)
                    value = value * 10 + (unsigned long)(arg[pos] - '0');
                pos++;
                digits++;
            }
            if (pos < arg_len && arg[pos] != '^' && arg[pos] != '~') {
                bad_op = 1;     /* «HEAD^x», «HEAD~1x» — не суффикс */
                break;
            }
            if (digits == 0)
                value = 1;      /* «^» и «~» без числа — шаг 1 */
            ops[op_count].kind = kind == '^' ? REV_OP_PARENT : REV_OP_ANCESTOR;
            ops[op_count].text = NULL;
            ops[op_count].len = 0;
            ops[op_count].count = value;
            op_count++;
        }
    }
    if (bad_op || pos < arg_len)
        return 0;               /* имя просто не разрешается (у git — отказ) */
    if (peel_count > 8) {
        char what[4096];

        snprintf(what, sizeof(what), "%s", arg);
        unsupported(what, "no more than 8 '^{…}' suffixes are peeled at once");
    }

    for (i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t prefix_len = strlen(prefixes[i]);
        size_t full_len = prefix_len + name_len;

        if (full_len >= sizeof(buffer))
            return 0;
        memcpy(buffer, prefixes[i], prefix_len);
        memcpy(buffer + prefix_len, name, name_len + 1);
        if (lookup_ref(set, lazy, dir, buffer, full_len, out))
            goto resolved;
        if (i + 1 == sizeof(prefixes) / sizeof(prefixes[0])
            && full_len + 5 < sizeof(buffer)) {
            memcpy(buffer + full_len, "/HEAD", 6);
            if (lookup_ref(set, lazy, dir, buffer, full_len + 5, out))
                goto resolved;
        }
    }
    if (name_len == 40 && sha_hex_to_bin(name, (void *)buffer) == 1) {
        out[40] = '\0';
        if (sha_bin_to_hex((void *)buffer, out) != 1)
            return 0;
        goto resolved;
    }
    /* Сокращённый SHA: поиск по префиксу в ядре (odb_find_prefix). Правила
     * git 2.53.0: префикс короче 4 hex не разрешается, однозначный даёт
     * полный 40 hex, неоднозначный — отказ с кодом 128 (диагностику печатает
     * вызывающий: у rev-parse до fatal разным бывает текст). */
    if (name_len >= 4 && name_len < 40) {
        odb_find_prefix_request request;
        unsigned char bin[20];
        long matches;

        /* Срез 24b: у .git кандидаты — свободные объекты плюс объекты ВСЕХ
         * паков (диапазон имён в .idx находит ядро); срез 22 отказывал 129,
         * пока паки не читались. */
        if (backend == BACKEND_GIT) {
            unsigned char *found = NULL;

            matches = git_prefix_collect(name, name_len, &found);
            if (matches == 1) {
                out[40] = '\0';
                if (sha_bin_to_hex(found, out) != 1) {
                    free(found);
                    return 0;
                }
                free(found);
                goto resolved;
            }
            free(found);
            if (matches >= 2)
                prefix_ambiguous = 1;
            return 0;
        }
        request.idx = (uint64_t)(uintptr_t)store->idx;
        request.idx_len = store->idx_len;
        request.prefix = (uint64_t)(uintptr_t)name;
        request.prefix_len = name_len;
        request.sha = (uint64_t)(uintptr_t)bin;
        matches = odb_find_prefix(&request);
        if (matches == 1) {
            out[40] = '\0';
            if (sha_bin_to_hex(bin, out) != 1)
                return 0;
            goto resolved;
        }
        if (matches >= 2)
            prefix_ambiguous = 1;
    }
    return 0;

resolved:
    /* Суффиксы применяются в порядке текста: ^{…} — peel_apply, ^N —
     * parent_move, ~N — ancestor_move (срез 24b). */
    for (i = 0; i < op_count; i++) {
        if (ops[i].kind == REV_OP_PEEL) {
            if (!peel_apply(store, arg, name, ops[i].text, ops[i].len, out))
                return 0;
        } else if (ops[i].kind == REV_OP_PARENT) {
            if (!parent_move(store, out, ops[i].count))
                return 0;
        } else if (!ancestor_move(store, out, ops[i].count)) {
            return 0;
        }
    }
    return 1;
}

/* Отказ «такого объекта/ревизии нет» — текст git 2.53.0 дословно. */
static void MG_NORETURN ambiguous_argument(const char *arg)
{
    fprintf(stderr,
            "fatal: ambiguous argument '%s': unknown revision or path not in "
            "the working tree.\n"
            "Use '--' to separate paths from revisions, like this:\n"
            "'git <command> [<revision>...] -- [<file>...]'\n", arg);
    exit(128);
}

/* Срез 22: отдельного разрешения «только по ссылкам» больше нет — свободные
 * объекты .git читаются, поэтому ревизия разрешается одной функцией
 * (resolve_rev) на обоих бэкендах: имена ссылок и HEAD, полный 40 hex,
 * сокращённый SHA (по переписи objects/<xx>), «<rev>:<path>» и «^{…}».
 */
/* ---------------------------------- cat-file: -e, --batch-check, <тип> <объект>
 *
 * Три формы cat-file, которые зовёт gitsignals. Все три сначала разрешают
 * имя объекта: полный 40 hex, имя ссылки, HEAD, сокращённый SHA — то, что
 * драйвер уже умеет (resolve_rev). Тип и размер объекта берутся из
 * objects.idx, тело — odb_get_hashed; своих правил git здесь нет.
 */

/* Имя объекта в 40 hex: полный SHA или ревизия, которую умеет resolve_rev.
 * 1 — разрешено, 0 — имени нет. */
static int object_hex(struct store *store, struct lazy_refs *lazy,
                      const char *dir, const char *name, char out[41])
{
    if (normalize_hex(name, out))
        return 1;
    return resolve_rev(store, NULL, lazy, dir, name, out);
}

/* Срез 17: имя вида «<rev>:<path>» или «<rev>^{…}» в 40 hex — через
 * resolve_rev; ленивое чтение ссылок здесь своё, как у прочих форм cat-file. */
static int cat_name_hex(struct store *store, const char *dir, const char *name,
                        char out[41])
{
    struct lazy_refs lazy;
    int got;

    lazy_reset(&lazy, dir);
    got = object_hex(store, &lazy, dir, name, out);
    lazy_release(&lazy);
    return got;
}

/* Отказ формы <тип> <объект> — как у git 2.53.0: "bad file" и код 128.
 * Печатается аргумент в том виде, в каком его дали (имя ссылки или SHA). */
static void MG_NORETURN cat_bad_file(const char *name)
{
    fprintf(stderr, "fatal: git cat-file %s: bad file\n", name);
    exit(128);
}

/* Имя, которое не разрешается ни в SHA, ни в ссылку, — отказ, как у git
 * 2.53.0 (у cat-file он один и тот же для всех форм). Срез 17: если имя было
 * «<rev>:<path>» и не нашёлся сам путь, у git другой текст — строка про путь. */
static void MG_NORETURN cat_bad_name(struct store *store, const char *name)
{
    /* Срез 24b: неоднозначный сокращённый SHA — сначала диагностика git
     * («error: short object ID … is ambiguous» и кандидаты), потом отказ. */
    if (prefix_ambiguous)
        prefix_ambiguous_message(store, name);
    if (path_missing)
        fputs(path_error, stderr);
    else
        fprintf(stderr, "fatal: Not a valid object name %s\n", name);
    exit(128);
}

/* minigit cat-file -e <объект>: 1 — объект есть (код 0, тишина), 0 — нет
 * (код 1, тишина). Так у git 2.53.0: у отсутствующего 40 hex код 1 и ни
 * строки, у неразрешимого имени — 128 и "Not a valid object name". */
static int cat_exists(struct store *store, const char *dir, const char *name)
{
    struct lazy_refs lazy;
    char hex[41];
    struct kernel_idx_entry entry;
    int exists;

    lazy_reset(&lazy, dir);
    if (!object_hex(store, &lazy, dir, name, hex))
        cat_bad_name(store, name);
    /* Срез 23d: у .git -e спрашивает только «объект есть» — как
     * has_object_file: ни заголовок, ни тело не читаются, SHA-1 не сверяется. */
    if (backend == BACKEND_GIT) {
        exists = git_object_exists(hex);
        lazy_release(&lazy);
        return exists;
    }
    store_lookup(store, hex, &entry);
    exists = entry.found == 1;
    lazy_release(&lazy);
    return exists;
}

/* minigit cat-file <тип> <объект>: тело объекта в СЫРОМ виде (дерево не
 * разворачивается, как у -p). Тип сверяется с самим объектом: у
 * "cat-file tag <annotated тег>" совпадение уже есть, и цепочка не
 * разыменовывается. Иначе цепочку annotated tag разыменовывает ядро целиком
 * (odb_resolve_deref) и тип берётся у последнего объекта цепочки, а коммит
 * для типа tree заменяется своим деревом — как у git 2.53.0 (пробы
 * build/minigit4_probe_type2.log). Всё остальное — "bad file". */
static void cat_typed(struct store *store, const char *dir, int want,
                      const char *name, unsigned char **buf, size_t *cap)
{
    struct lazy_refs lazy;
    struct kernel_idx_entry entry;
    char hex[41];
    unsigned type = 0;
    long got;

    lazy_reset(&lazy, dir);
    if (!object_hex(store, &lazy, dir, name, hex))
        cat_bad_name(store, name);
    lazy_release(&lazy);
    store_lookup(store, hex, &entry);
    if (entry.found != 1)
        cat_bad_file(name);
    type = entry.type;
    if ((int)type != want) {
        got = resolve_deref(store, hex, hex, &type, buf, cap);
        if (got != 1)
            cat_bad_file(name);
    }
    if ((int)type != want) {
        unsigned char bin[20];
        char tree_hex[41];
        uint64_t len;

        if (type != OBJ_COMMIT || want != (int)OBJ_TREE)
            cat_bad_file(name);
        store_lookup(store, hex, &entry);
        if (entry.found != 1)
            cat_bad_file(name);
        len = store_body(store, hex, entry.size, buf, cap);
        if (commit_tree_sha(*buf, len, bin) != 1)
            cat_bad_file(name);
        tree_hex[40] = '\0';
        if (sha_bin_to_hex(bin, tree_hex) != 1)
            cat_bad_file(name);
        memcpy(hex, tree_hex, sizeof(tree_hex));
    }
    store_lookup(store, hex, &entry);
    if (entry.found != 1 || (int)entry.type != want)
        cat_bad_file(name);
    {
        struct body_view view;
        uint64_t len;

        /* Срез 23c: тело упакованного объекта — ссылкой из кэша. */
        store_body_view(store, hex, entry.size, buf, cap, &view);
        len = view.len;
        if (fwrite(view.data, 1, (size_t)len, stdout) != (size_t)len)
            fatal("write error: %s", strerror(errno));
        body_view_put(&view);
    }
}

/* Строка ответа batch-форм на НЕразрешённый вход (срез 24b): у git
 * неоднозначный сокращённый SHA даёт «<вход> ambiguous» и диагностику на
 * stderr, отсутствующий — «<вход> missing» (пробы
 * build/minigit-12_probe_b.log); код выхода в обоих случаях 0. */
static void cat_batch_absent(struct store *store, const char *line)
{
    if (prefix_ambiguous) {
        prefix_ambiguous_message(store, line);
        printf("%s ambiguous\n", line);
        return;
    }
    printf("%s missing\n", line);
}

/* Срез 36: тело и его заголовок — ОДНИМ writev, тело — прямо из буфера
 * кэша (копии в stdio нет). Раньше на объект выходило два write: заголовок
 * сбрасывался из буфера stdio перед большим телом, тело писалось следом
 * (836 write на 1203 объекта фикстуры). Малые тела (меньше BATCH_IOV_MIN)
 * остаются в буфере stdio: там выгоднее копить, чем отдавать по syscall.
 * Порядок вывода держит fflush перед прямым writev — строки «missing» и
 * диагностика неоднозначности тоже идут через stdio. */
#define BATCH_IOV_MIN 4096u

static void cat_batch_body(const char *head, size_t head_len,
                           const void *body, size_t body_len)
{
    static const char nl = '\n';
    struct iovec iov[3];
    size_t count = 3;

    if (fflush(stdout) != 0)
        fatal("write error: %s", strerror(errno));
    iov[0].iov_base = (void *)(uintptr_t)head;
    iov[0].iov_len = head_len;
    iov[1].iov_base = (void *)(uintptr_t)body;
    iov[1].iov_len = body_len;
    iov[2].iov_base = (void *)(uintptr_t)&nl;
    iov[2].iov_len = 1;
    while (count > 0) {
        ssize_t put = writev(STDOUT_FILENO, iov, (int)count);

        if (put < 0) {
            if (errno == EINTR)
                continue;
            fatal("write error: %s", strerror(errno));
        }
        while (count > 0 && (size_t)put >= iov[0].iov_len) {
            put -= (ssize_t)iov[0].iov_len;
            iov[0] = iov[1];
            iov[1] = iov[2];
            count--;
        }
        if (count > 0) {
            iov[0].iov_base = (void *)((uintptr_t)iov[0].iov_base
                                       + (size_t)put);
            iov[0].iov_len -= (size_t)put;
        }
    }
}

/* minigit cat-file --batch: <sha> <тип> <размер>, тело, перевод строки.
 * Срез 17: строка входа разрешается так же, как аргумент одиночных форм
 * (object_hex: SHA, имя ссылки, «<rev>:<path>», «<rev>^{…}»); ненайденный
 * путь — «<вход> missing», а не отказ (так у git). */
static void cat_batch(struct store *store, const char *dir,
                      unsigned char **buf, size_t *cap)
{
    struct lazy_refs lazy;
    char *line = NULL;
    size_t line_cap = 0;
    ssize_t got;

    lazy_reset(&lazy, dir);
    while ((got = getline(&line, &line_cap, stdin)) != -1) {
        size_t len = (size_t)got;
        char hex[41];
        char head[80];
        int head_len;
        struct kernel_idx_entry entry;
        uint64_t body_len;
        struct body_view view;

        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        if (!object_hex(store, &lazy, dir, line, hex)) {
            cat_batch_absent(store, line);
            continue;
        }
        store_lookup(store, hex, &entry);
        if (entry.found != 1) {
            printf("%s missing\n", line);
            continue;
        }
        store_body_view(store, hex, entry.size, buf, cap, &view);
        body_len = view.len;
        head_len = snprintf(head, sizeof(head), "%s %s %" PRIu64 "\n",
                            hex, type_name(entry.type), entry.size);
        if (head_len > 0 && (size_t)head_len < sizeof(head)
            && body_len >= BATCH_IOV_MIN) {
            cat_batch_body(head, (size_t)head_len, view.data,
                           (size_t)body_len);
        } else {
            fwrite(head, 1, (size_t)head_len, stdout);
            if (body_len > 0
                && fwrite(view.data, 1, (size_t)body_len, stdout)
                   != (size_t)body_len)
                fatal("write error: %s", strerror(errno));
            fputc('\n', stdout);
        }
        body_view_put(&view);
    }
    if (fflush(stdout) != 0)
        fatal("write error: %s", strerror(errno));
    lazy_release(&lazy);
    free(line);
}

/* minigit cat-file --batch-check: на строку stdin — "<sha> <тип> <размер>",
 * а на отсутствующий или неразрешимый объект — "<строка> missing". Строка
 * повторяется дословно (с хвостовыми пробелами), код выхода 0 даже при
 * "missing" — как у git 2.53.0 (пробы build/minigit4_probe_bc.log). */
static void cat_batch_check(struct store *store, const char *dir)
{
    struct lazy_refs lazy;
    char *line = NULL;
    size_t line_cap = 0;
    ssize_t got;

    lazy_reset(&lazy, dir);
    /* Ненайденный путь здесь — «<вход> missing» и код 0, как у git: строка
     * про путь не печатается, путь просто не разрешается. */
    while ((got = getline(&line, &line_cap, stdin)) != -1) {
        size_t len = (size_t)got;
        char hex[41];
        struct kernel_idx_entry entry;

        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        if (!object_hex(store, &lazy, dir, line, hex)) {
            cat_batch_absent(store, line);
            continue;
        }
        store_lookup(store, hex, &entry);
        if (entry.found != 1) {
            printf("%s missing\n", line);
            continue;
        }
        printf("%s %s %" PRIu64 "\n", hex, type_name(entry.type), entry.size);
    }
    free(line);
    lazy_release(&lazy);
}

/* minigit check-ref-format <refname> */
static void usage_check_ref_format(void)
{
    fputs("usage: " PROGRAM " check-ref-format <refname>\n", stderr);
}

static int cmd_check_ref_format(int argc, char **argv)
{
    int i;
    int nargs = 0;
    const char *name = NULL;

    for (i = 0; i < argc; i++) {
        char *arg = argv[i];

        /* Флаги git, которых в gitsignals нет: честный отказ с причиной.
         * Остальные аргументы с '-' — как у git 2.53.0: только usage и 129. */
        if (strcmp(arg, "--allow-onelevel") == 0
            || strcmp(arg, "--no-allow-onelevel") == 0
            || strcmp(arg, "--normalize") == 0
            || strcmp(arg, "--branch") == 0
            || strcmp(arg, "--print") == 0) {
            char what[64];

            snprintf(what, sizeof(what), "option '%s'", arg);
            unsupported(what, "--normalize needs slash collapsing and --branch "
                              "needs branch-name rules; neither is in the "
                              "kernel, and gitsignals.sh uses only the plain "
                              "form");
        }
        if (arg[0] == '-') {
            usage_check_ref_format();
            return 129;
        }
        name = arg;
        nargs++;
    }
    /* git проверяет ровно одно имя; на ноль и на два и больше — 129 и usage. */
    if (nargs != 1) {
        usage_check_ref_format();
        return 129;
    }
    return ref_name_valid(name, strlen(name)) == 1 ? 0 : 1;
}

/* minigit rev-parse [--verify] [-q|--quiet] <arg>... */
static void usage_rev_parse(void)
{
    fputs("usage: " PROGRAM " rev-parse [--verify] [-q|--quiet] <arg>...\n",
          stderr);
}

/* Сокращённый SHA для rev-parse --short (срез 14). Голый --short даёт
 * длину по однозначности через odb_shortest_prefix; --short=<N> печатает
 * ровно N hex (git: не меньше 4, не больше 40) — проверено пробой на
 * git 2.53.0: --short=4 на хранилище с однозначностью 7 печатает 4 hex. */
static void print_sha_short(struct store *store, const char *hex, int abbrev)
{
    size_t length = store_abbrev_length(store, hex, abbrev > 0 ? abbrev : 0);

    if (length == 0 || length > 40)
        length = 7;             /* объекта нет в наборе — как прежние 7 hex */
    printf("%.*s\n", (int)length, hex);
}

static int cmd_rev_parse(int argc, char **argv)
{
    int verify = 0;
    int quiet = 0;
    int end_opts = 0;
    int short_abbrev = 0;   /* 0 — не просили, -1 — auto, N — не меньше N */
    int i;
    int nargs = 0;
    int paths = 0;
    char **args;
    char *path_flags;
    struct lazy_refs lazy;
    struct store store;
    const char *dir = refs_root();

    args = xmalloc(sizeof(char *) * (size_t)(argc > 0 ? argc : 1));
    path_flags = xmalloc((size_t)(argc > 0 ? argc : 1));
    for (i = 0; i < argc; i++) {
        char *arg = argv[i];

        /* "--" у git rev-parse — не конец опций, а аргумент: он печатается
         * как есть, а всё за ним считается путями (без --verify). Поэтому
         * "--" попадает в счёт аргументов: с --verify это уже не одна
         * ревизия (git 2.53.0: 128 или 1 при -q). */
        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            paths = 1;
            path_flags[nargs] = 1;
            args[nargs++] = arg;
            continue;
        }
        if (!end_opts && (strcmp(arg, "--verify") == 0)) {
            verify = 1;
            continue;
        }
        if (!end_opts && (strcmp(arg, "-q") == 0
                          || strcmp(arg, "--quiet") == 0)) {
            quiet = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--short") == 0) {
            /* Срез 22: однозначность считается по свободным объектам .git;
             * при наличии паков это отказ 129 (store_sorted_keys). */
            short_abbrev = -1;      /* auto: до однозначности */
            continue;
        }
        if (!end_opts && strncmp(arg, "--short=", 8) == 0) {
            long want = strtol(arg + 8, NULL, 10);

            if (want < 4)
                want = 4;           /* git не сокращает короче 4 hex */
            if (want > 40)
                want = 40;
            short_abbrev = (int)want;
            continue;
        }
        if (!end_opts && (strcmp(arg, "--abbrev-ref") == 0
                          || strcmp(arg, "--symbolic") == 0
                          || strcmp(arg, "--symbolic-full-name") == 0
                          || strcmp(arg, "--all") == 0
                          || strcmp(arg, "--branches") == 0
                          || strcmp(arg, "--tags") == 0
                          || strcmp(arg, "--remotes") == 0
                          || strcmp(arg, "--show-toplevel") == 0
                          || strcmp(arg, "--show-cdup") == 0
                          || strcmp(arg, "--git-dir") == 0)) {
            char what[64];

            snprintf(what, sizeof(what), "option '%s'", arg);
            unsupported(what, "abbreviating a SHA and listing refs need kernel "
                              "support; gitsignals.sh uses only --verify, -q "
                              "and plain revisions");
        }
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "error: unknown option `%s'\n", skip_dashes(arg));
            usage_rev_parse();
            return 129;
        }
        path_flags[nargs] = (char)paths;
        args[nargs++] = arg;
    }
    /* Срез 24b: у git «--short» — режим проверки: ровно одна ревизия, иначе
     * «fatal: Needed a single revision» (пробы build/minigit-12_probe_b.log:
     * «--short» без аргументов, «--short a b» и «--short -- HEAD» — код 128). */
    if (short_abbrev != 0)
        verify = 1;
    if (!verify && nargs == 0)
        return 0;   /* git rev-parse без аргументов ничего не печатает */
    objects_open(&store, dir);
    lazy_reset(&lazy, dir);
    if (verify) {
        /* Ревизии считаются до "--": "rev-parse --verify HEAD --" у git
         * работает, а "rev-parse --verify -- HEAD" — нет. */
        int revisions = 0;

        for (i = 0; i < nargs; i++) {
            if (!path_flags[i])
                revisions++;
        }
        if (revisions != 1) {
            if (quiet)
                return 1;
            fputs("fatal: Needed a single revision\n", stderr);
            return 128;
        }
        for (i = 0; i < nargs; i++) {
            if (!path_flags[i])
                break;
        }
        {
            char hex[41];

            if (!resolve_rev(&store, NULL, &lazy, dir, args[i], hex)) {
                if (prefix_ambiguous && !quiet)
                    prefix_ambiguous_message(&store, args[i]);
                if (quiet)
                    return 1;
                fputs("fatal: Needed a single revision\n", stderr);
                return 128;
            }
            if (short_abbrev != 0)
                print_sha_short(&store, hex, short_abbrev);
            else
                printf("%s\n", hex);
        }
    } else {
        for (i = 0; i < nargs; i++) {
            char hex[41];

            if (path_flags[i]) {
                /* после "--" у git путь печатается как есть */
                printf("%s\n", args[i]);
                continue;
            }
            if (!resolve_rev(&store, NULL, &lazy, dir, args[i], hex)) {
                /* git 2.53.0: строка «error: short object ID … is ambiguous»
                 * печатается только без -q; «fatal: ambiguous argument …» —
                 * всегда. Строку «error: … expected … type» git без --verify
                 * печатает ДВАЖДЫ (аргумент разрешается и как ревизия, и как
                 * путь) — peel_error_again повторяет её. */
                if (prefix_ambiguous && !quiet)
                    prefix_ambiguous_message(&store, args[i]);
                peel_error_again();
                printf("%s\n", args[i]);
                if (path_missing) {
                    /* у git rev-parse без --verify после аргумента печатает
                     * именно строку про путь, а не «ambiguous argument» */
                    fputs(path_error, stderr);
                    exit(128);
                }
                ambiguous_argument(args[i]);
            }
            if (short_abbrev != 0)
                print_sha_short(&store, hex, short_abbrev);
            else
                printf("%s\n", hex);
        }
    }
    if (fflush(stdout) != 0)
        fatal("write error: %s", strerror(errno));
    free(args);
    free(path_flags);
    lazy_release(&lazy);
    if (store.idx_fd >= 0)
        close(store.idx_fd);
    if (store.bin_fd >= 0)
        close(store.bin_fd);
    return 0;
}

/* ------------------------------------------------------- for-each-ref ---- */

enum fmt_kind {
    FMT_TEXT,
    FMT_REFNAME,
    FMT_REFNAME_SHORT,
    FMT_OBJECTNAME,
    FMT_OBJECTNAME_SHORT,   /* сокращённый SHA: odb_shortest_unique */
    FMT_OBJECTTYPE,
    FMT_CONTENTS_SUBJECT,   /* %(contents:subject): тема сообщения */
    FMT_CONTENTS,           /* %(contents): сообщение целиком */
    FMT_CONTENTS_BODY,      /* %(contents:body): всё после темы */
    FMT_PEEL_OBJECTNAME,    /* %(*objectname): итог цепочки тегов */
    FMT_PEEL_OBJECTTYPE,    /* %(*objecttype) */
    FMT_DATE_UNIX,          /* <секунды> */
    FMT_DATE_RAW,           /* <секунды> <±hhmm> */
    FMT_DATE_DEFAULT,       /* «Www Mmm D HH:MM:SS YYYY ±hhmm» */
    FMT_DATE_SHORT          /* «YYYY-MM-DD» */
};

/* Какое поле даты нужно полю формата и ключу сортировки. */
enum date_field {
    DATE_CREATOR,       /* у коммита — committer, у тега — tagger */
    DATE_COMMITTER,     /* только строка committer (тег не разыменовывается) */
    DATE_TAGGER         /* только строка tagger */
};

struct fmt_seg {
    int kind;
    int date_field;     /* только у FMT_DATE_* */
    char *text;         /* только у FMT_TEXT */
    size_t len;
};

struct format {
    struct fmt_seg *segs;
    size_t count;
    size_t cap;
    int needs_short;    /* в формате есть %(objectname:short) */
    int needs_peel;     /* в формате есть %(*objectname)/%(*objecttype) */
    int needs_subject;  /* в формате есть %(contents:subject) */
    int needs_contents; /* в формате есть %(contents) или %(contents:body) */
};

enum sort_field {
    SORT_REFNAME,
    SORT_CREATORDATE,
    SORT_COMMITTERDATE,
    SORT_TAGGERDATE
};

struct sort_key {
    int field;
    int descending;
};

/* Контекст qsort: программа однопоточная, ключи сортировки одни на процесс. */
static struct sort_key *sort_keys;
static size_t sort_key_count;

static void format_grow(struct format *format)
{
    if (format->count == format->cap) {
        format->cap = format->cap > 0 ? format->cap * 2 : 8;
        format->segs = xrealloc(format->segs,
                                format->cap * sizeof(*format->segs));
    }
}

static void format_add_text(struct format *format, const char *text,
                            size_t len)
{
    if (len == 0)
        return;
    format_grow(format);
    format->segs[format->count].kind = FMT_TEXT;
    format->segs[format->count].date_field = 0;
    format->segs[format->count].text = xmalloc(len + 1);
    memcpy(format->segs[format->count].text, text, len);
    format->segs[format->count].text[len] = '\0';
    format->segs[format->count].len = len;
    format->count++;
}

static void format_add_kind(struct format *format, int kind)
{
    format_grow(format);
    format->segs[format->count].kind = kind;
    format->segs[format->count].date_field = 0;
    format->segs[format->count].text = NULL;
    format->segs[format->count].len = 0;
    format->count++;
    if (kind == FMT_OBJECTNAME_SHORT)
        format->needs_short = 1;
    if (kind == FMT_PEEL_OBJECTNAME || kind == FMT_PEEL_OBJECTTYPE)
        format->needs_peel = 1;
    if (kind == FMT_CONTENTS_SUBJECT)
        format->needs_subject = 1;
    if (kind == FMT_CONTENTS || kind == FMT_CONTENTS_BODY)
        format->needs_contents = 1;
}

/* Поле даты: вид (unix/raw) и какое поле читать. */
static void format_add_date(struct format *format, int kind, int field)
{
    format_add_kind(format, kind);
    format->segs[format->count - 1].date_field = field;
}

/* Поле %(...): что понимаем и что нет. Незнакомое поле — как у git,
 * "unknown field name"; знакомое, но требующее пересчёта секунд в
 * календарную дату, — отказ с причиной (unsupported, код 129). */
static void format_add_atom(struct format *format, const char *atom,
                            size_t len)
{
    char name[64];
    size_t i;

    if (len >= sizeof(name))
        len = sizeof(name) - 1;
    for (i = 0; i < len; i++)
        name[i] = atom[i];
    name[len] = '\0';

    if (strcmp(name, "refname") == 0) {
        format_add_kind(format, FMT_REFNAME);
    } else if (strcmp(name, "refname:short") == 0) {
        format_add_kind(format, FMT_REFNAME_SHORT);
    } else if (strcmp(name, "objectname") == 0) {
        format_add_kind(format, FMT_OBJECTNAME);
    } else if (strcmp(name, "objectname:short") == 0) {
        format_add_kind(format, FMT_OBJECTNAME_SHORT);
    } else if (strcmp(name, "objecttype") == 0) {
        format_add_kind(format, FMT_OBJECTTYPE);
    } else if (strcmp(name, "contents:subject") == 0) {
        format_add_kind(format, FMT_CONTENTS_SUBJECT);
    } else if (strcmp(name, "contents:body") == 0) {
        format_add_kind(format, FMT_CONTENTS_BODY);
    } else if (strncmp(name, "contents:", 9) == 0) {
        /* Остальные поля %(contents:…) у git есть, здесь их нет: отказ
         * текстом git 2.53.0, а не молчаливое "unknown field name".
         * (%(contents:short) у git 2.53.0 тоже нет — та же строка, проба
         * build/minigit5_probe_f.log, I10.) */
        fprintf(stderr, "fatal: unrecognized %%(contents) argument: %s\n",
                name + 9);
        exit(128);
    } else if (strcmp(name, "contents") == 0) {
        format_add_kind(format, FMT_CONTENTS);
    } else if (strcmp(name, "*contents:subject") == 0) {
        unsupported("%(*contents:subject)",
                    "the subject of the peeled object is not used by "
                    "gitsignals; only %(contents:subject) is implemented");
    } else if (strcmp(name, "*objectname") == 0) {
        format_add_kind(format, FMT_PEEL_OBJECTNAME);
    } else if (strcmp(name, "*objecttype") == 0) {
        format_add_kind(format, FMT_PEEL_OBJECTTYPE);
    } else if (strcmp(name, "creatordate:unix") == 0) {
        format_add_date(format, FMT_DATE_UNIX, DATE_CREATOR);
    } else if (strcmp(name, "creatordate:raw") == 0) {
        format_add_date(format, FMT_DATE_RAW, DATE_CREATOR);
    } else if (strcmp(name, "committerdate:unix") == 0) {
        format_add_date(format, FMT_DATE_UNIX, DATE_COMMITTER);
    } else if (strcmp(name, "committerdate:raw") == 0) {
        format_add_date(format, FMT_DATE_RAW, DATE_COMMITTER);
    } else if (strcmp(name, "taggerdate:unix") == 0) {
        format_add_date(format, FMT_DATE_UNIX, DATE_TAGGER);
    } else if (strcmp(name, "taggerdate:raw") == 0) {
        format_add_date(format, FMT_DATE_RAW, DATE_TAGGER);
    } else if (strcmp(name, "creatordate") == 0
               || strcmp(name, "creatordate:default") == 0) {
        format_add_date(format, FMT_DATE_DEFAULT, DATE_CREATOR);
    } else if (strcmp(name, "creatordate:short") == 0) {
        format_add_date(format, FMT_DATE_SHORT, DATE_CREATOR);
    } else if (strcmp(name, "committerdate") == 0
               || strcmp(name, "committerdate:default") == 0) {
        format_add_date(format, FMT_DATE_DEFAULT, DATE_COMMITTER);
    } else if (strcmp(name, "committerdate:short") == 0) {
        format_add_date(format, FMT_DATE_SHORT, DATE_COMMITTER);
    } else if (strcmp(name, "taggerdate") == 0
               || strcmp(name, "taggerdate:default") == 0) {
        format_add_date(format, FMT_DATE_DEFAULT, DATE_TAGGER);
    } else if (strcmp(name, "taggerdate:short") == 0) {
        format_add_date(format, FMT_DATE_SHORT, DATE_TAGGER);
    } else {
        fprintf(stderr, "fatal: unknown field name: %s\n", name);
        exit(128);
    }
}

/* Разбор строки формата: текст и поля %(...). Незакрытое поле — текст. */
static void format_parse(struct format *format, const char *spec)
{
    size_t i = 0;
    size_t text_start = 0;

    memset(format, 0, sizeof(*format));
    while (spec[i] != '\0') {
        if (spec[i] == '%' && spec[i + 1] == '(') {
            size_t end = i + 2;

            while (spec[end] != '\0' && spec[end] != ')')
                end++;
            if (spec[end] == '\0')
                break;
            if (i > text_start)
                format_add_text(format, spec + text_start, i - text_start);
            format_add_atom(format, spec + i + 2, end - i - 2);
            i = end + 1;
            text_start = i;
            continue;
        }
        i++;
    }
    if (i > text_start)
        format_add_text(format, spec + text_start, i - text_start);
}

/* Все имена ссылок набора — для проверки неоднозначности %(refname:short):
 * git сверяет кандидата со ВСЕМ набором, а не с отфильтрованным выводом. */
static const char **all_ref_names;
static size_t all_ref_names_count;

static int ref_name_ptr_cmp(const void *left, const void *right)
{
    const char *a = *(const char *const *)left;
    const char *b = *(const char *const *)right;

    return strcmp(a, b);
}

static int ref_name_exists(const char *name)
{
    const char *key = name;

    if (all_ref_names == NULL || all_ref_names_count == 0)
        return 0;
    return bsearch(&key, all_ref_names, all_ref_names_count,
                   sizeof(*all_ref_names), ref_name_ptr_cmp) != NULL;
}

/* Неоднозначен ли кандидат: по другому правилу из него получается ДРУГАЯ
 * существующая ссылка (сама ссылка refname не считается). */
static int short_ambiguous(const char *candidate, size_t candidate_len,
                           const char *refname)
{
    static const char *const prefixes[] = {
        "refs/heads/", "refs/tags/", "refs/remotes/", "refs/",
    };
    char full[4096];
    size_t refname_len = strlen(refname);
    size_t i;

    for (i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t prefix_len = strlen(prefixes[i]);
        size_t full_len = prefix_len + candidate_len;

        if (full_len >= sizeof(full))
            continue;
        memcpy(full, prefixes[i], prefix_len);
        memcpy(full + prefix_len, candidate, candidate_len);
        full[full_len] = '\0';
        if (full_len == refname_len && memcmp(full, refname, full_len) == 0)
            continue;               /* это сама ссылка */
        if (ref_name_exists(full))
            return 1;
    }
    /* правило refs/remotes/<кандидат>/HEAD */
    if (13 + candidate_len + 5 < sizeof(full)) {
        size_t full_len = 13 + candidate_len + 5;

        memcpy(full, "refs/remotes/", 13);
        memcpy(full + 13, candidate, candidate_len);
        memcpy(full + 13 + candidate_len, "/HEAD", 5);
        full[full_len] = '\0';
        if (full_len != refname_len
            && ref_name_exists(full))
            return 1;
    }
    return 0;
}

/* %(refname:short) — как у git 2.53.0 (пробы build/probe_shortref{,2,3}.log):
 * кандидаты снимаются по порядку — refs/remotes/<x>/HEAD -> <x>,
 * refs/heads/X -> X, refs/tags/X -> X, refs/remotes/X -> X, refs/X -> X;
 * берётся первый, который не даёт другой существующей ссылки по правилам
 * git; если не подошёл ни один — имя печатается целиком
 * (refs/heads/x при живых refs/tags/x и refs/heads/heads/x). */
static const char *short_refname(const char *name)
{
    static char buffer[4096];
    static const char *const prefixes[] = {
        "refs/heads/", "refs/tags/", "refs/remotes/", "refs/",
    };
    size_t len = strlen(name);
    size_t i;

    /* 1. refs/remotes/<x>/HEAD -> <x> */
    if (len > 13 + 5 && strncmp(name, "refs/remotes/", 13) == 0
        && strcmp(name + len - 5, "/HEAD") == 0) {
        size_t middle = len - 13 - 5;

        if (middle > 0 && middle < sizeof(buffer)) {
            memcpy(buffer, name + 13, middle);
            buffer[middle] = '\0';
            if (!short_ambiguous(buffer, middle, name))
                return buffer;
        }
    }
    /* 2..5: heads, tags, remotes, refs — по порядку git */
    for (i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t prefix_len = strlen(prefixes[i]);

        if (len <= prefix_len || strncmp(name, prefixes[i], prefix_len) != 0)
            continue;
        if (len - prefix_len >= sizeof(buffer))
            return name;
        memcpy(buffer, name + prefix_len, len - prefix_len);
        buffer[len - prefix_len] = '\0';
        if (!short_ambiguous(buffer, len - prefix_len, name))
            return buffer;
    }
    return name;
}

/* Совпадение с шаблоном: '*' и '?' не переходят через '/', как у git
 * (wildmatch с WM_PATHNAME). Классы [..] и экранирование '\' не поддержаны. */
static int glob_match(const char *pattern, const char *name)
{
    while (*pattern != '\0') {
        if (*pattern == '*') {
            pattern++;
            for (;;) {
                if (glob_match(pattern, name))
                    return 1;
                if (*name == '\0' || *name == '/')
                    return 0;
                name++;
            }
        }
        if (*name == '\0')
            return 0;
        if (*pattern == '?') {
            if (*name == '/')
                return 0;
            pattern++;
            name++;
            continue;
        }
        if (*pattern != *name)
            return 0;
        pattern++;
        name++;
    }
    return *name == '\0';
}

/* Шаблон без '*' и '?' — это имя целиком или каталог: "refs/heads" и
 * "refs/heads/" совпадают с "refs/heads/main" (проверено на git 2.53.0). */
static int pattern_match(const char *pattern, const char *name)
{
    size_t len = strlen(pattern);

    if (len == 0)
        return 0;
    if (strpbrk(pattern, "*?") != NULL)
        return glob_match(pattern, name);
    if (strcmp(pattern, name) == 0)
        return 1;
    if (pattern[len - 1] == '/')
        return strncmp(pattern, name, len) == 0;
    return strncmp(pattern, name, len) == 0 && name[len] == '/';
}

/* Дата записи для ключа сортировки: 1 — есть, *when — секунды.
 * Правила git 2.53.0 (пробы build/minigit3_probe*.log):
 *   creatordate  — у коммита committer, у annotated tag tagger;
 *   committerdate — только строка committer, тег НЕ разыменовывается;
 *   taggerdate   — только строка tagger, у коммита даты нет. */
static int entry_date(const struct ref_entry *entry, int field, int64_t *when)
{
    if (field == DATE_CREATOR) {
        if (entry->type == OBJ_TAG) {
            if (!entry->has_tagger)
                return 0;
            *when = entry->tagger_time;
            return 1;
        }
        if (!entry->has_committer)
            return 0;
        *when = entry->committer_time;
        return 1;
    }
    if (field == DATE_COMMITTER) {
        if (!entry->has_committer)
            return 0;
        *when = entry->committer_time;
        return 1;
    }
    if (!entry->has_tagger)
        return 0;
    *when = entry->tagger_time;
    return 1;
}

/* Порядок ключей у git 2.53.0: «When more than one --sort=<key> is given, the
 * last key becomes the primary key» — ключи перебираются с конца (проба
 * build/minigit3_probe4.log: --sort=-taggerdate --sort=creatordate сортирует
 * по creatordate, а --sort=creatordate --sort=-taggerdate — по taggerdate). */
static int sort_cmp(const struct ref_entry *a, const struct ref_entry *b)
{
    size_t i;

    for (i = sort_key_count; i > 0; i--) {
        int result = 0;

        if (sort_keys[i - 1].field == SORT_REFNAME) {
            result = strcmp(a->name, b->name);
        } else {
            int field = DATE_CREATOR;
            int64_t wa = 0;
            int64_t wb = 0;
            int has_a;
            int has_b;

            if (sort_keys[i - 1].field == SORT_COMMITTERDATE)
                field = DATE_COMMITTER;
            else if (sort_keys[i - 1].field == SORT_TAGGERDATE)
                field = DATE_TAGGER;
            has_a = entry_date(a, field, &wa);
            has_b = entry_date(b, field, &wb);
            if (!has_a && !has_b) {
                result = 0;
            } else if (!has_a) {
                result = -1;        /* без даты — раньше всех (проверено) */
            } else if (!has_b) {
                result = 1;
            } else if (wa < wb) {
                result = -1;
            } else if (wa > wb) {
                result = 1;
            }
        }
        if (result != 0)
            return sort_keys[i - 1].descending ? -result : result;
    }
    /* Ничья — по имени ссылки: у git порядок вставки (отсортированный по
     * имени) сохраняется и при обратном ключе (проверено на git 2.53.0). */
    return strcmp(a->name, b->name);
}

static int sort_entry_cmp(const void *left, const void *right)
{
    const struct ref_entry *a = (const struct ref_entry *)left;
    const struct ref_entry *b = (const struct ref_entry *)right;

    return sort_cmp(a, b);
}

/* Время из строки идентификации тела объекта — ядром (ident_time). */
static void ident_fill(const unsigned char *body, uint64_t len,
                       const char *keyword, int *has, int64_t *when,
                       int64_t *off, int *off_set)
{
    ident_time_request request;
    struct kernel_ident_time time;

    *has = 0;
    *when = -1;
    *off = 0;
    *off_set = 0;
    memset(&time, 0, sizeof(time));
    request.body = (uint64_t)(uintptr_t)body;
    request.len = len;
    request.keyword = (uint64_t)(uintptr_t)keyword;
    request.keyword_len = strlen(keyword);
    request.out = (uint64_t)(uintptr_t)&time;
    if (ident_time(&request) != 1)
        return;
    *has = 1;
    *when = time.seconds;
    *off = time.offset;
    *off_set = (int)time.has_offset;
}

/* Один шаг разыменования цепочки тегов (ядро: tag_target):
 * 1 — current это annotated tag, next — его цель; 0 — не тег или объекта
 * нет; -1 — тело тега не разбирается. */
static int peel_step(struct store *store, const char current[41], char next[41],
                     unsigned char **buf, size_t *cap)
{
    struct kernel_idx_entry idx;
    tag_target_request request;
    unsigned char bin[20];

    store_lookup(store, current, &idx);
    if (idx.found != 1 || idx.type != OBJ_TAG)
        return 0;
    request.len = store_body(store, current, idx.size, buf, cap);
    request.body = (uint64_t)(uintptr_t)*buf;
    request.sha = (uint64_t)(uintptr_t)bin;
    if (tag_target(&request) != 1)
        return -1;
    next[40] = '\0';
    if (sha_bin_to_hex(bin, next) != 1)
        return -1;
    return 1;
}

/* Итог цепочки annotated tag: в peel_sha/peel_type ложится последний объект
 * цепочки (git разыменовывает теги до конца — пробы minigit3_probe3.log). */
static int entry_peel(struct store *store, struct ref_entry *entry,
                      unsigned char **buf, size_t *cap)
{
    char current[41];
    char next[41];
    unsigned steps = 0;
    int step;

    memcpy(current, entry->sha, sizeof(current));
    entry->has_peel = 0;
    while (steps < PEEL_STEPS && (step = peel_step(store, current, next, buf,
                                                   cap)) == 1) {
        memcpy(current, next, sizeof(current));
        steps++;
    }
    if (step < 0)
        return 0;
    {
        struct kernel_idx_entry idx;

        store_lookup(store, current, &idx);
        if (idx.found != 1)
            return 0;
        memcpy(entry->peel_sha, current, 41);
        entry->peel_type = (unsigned)idx.type;
        entry->has_peel = 1;
    }
    return 1;
}

/* --points-at: цель встречается в цепочке объектов ссылки? git 2.53.0
 * оставляет ссылку, если цель — любой объект цепочки (она сама, цель тега,
 * цель цели и так далее), см. build/minigit3_probe3.log. */
static int ref_points_at(struct store *store, const struct ref_entry *entry,
                         const char *target, unsigned char **buf, size_t *cap)
{
    char current[41];
    char next[41];
    unsigned steps = 0;
    int step = 0;

    memcpy(current, entry->sha, sizeof(current));
    for (;;) {
        if (strcmp(current, target) == 0)
            return 1;
        if (steps >= PEEL_STEPS)
            return 0;
        step = peel_step(store, current, next, buf, cap);
        if (step != 1)
            return 0;
        memcpy(current, next, sizeof(current));
        steps++;
    }
}

/* Сортированное представление индекса для сокращений SHA (срез 14).
 * Ключи — двоичные SHA объектов по 20 байт, по возрастанию: ядро ищет
 * позицию двоичным поиском и берёт общий префикс с соседями, поэтому один
 * поиск стоит O(log M), а не O(M). Представление строится один раз на
 * команду и только там, где формат просит сокращение. */
static int sorted_key_cmp(const void *left, const void *right)
{
    return memcmp(left, right, 20);
}

static void store_sorted_keys(struct store *store)
{
    size_t lines;               /* у .git — своя перепись, ниже */
    size_t pos = 0;
    size_t count = 0;
    size_t i;

    /* Срез 24b: у .git своего набора ключей больше нет — сокращения считает
     * store_abbrev_length (свободные объекты плюс паки, без материализации). */
    if (backend == BACKEND_GIT)
        return;
    lines = (size_t)store->idx_lines;
    if (store->sorted_keys != NULL || lines == 0)
        return;
    store->sorted_keys = xmalloc(lines * 20);
    for (i = 0; i < lines && pos + 40 <= store->idx_len; i++) {
        if (sha_hex_to_bin((const char *)store->idx + pos,
                           store->sorted_keys + count * 20) != 1)
            break;
        count++;
        while (pos < store->idx_len && store->idx[pos] != '\n')
            pos++;
        pos++;
    }
    if (count > 1)                       /* qsort(NULL, 0) — UB по стандарту */
        qsort(store->sorted_keys, count, 20, sorted_key_cmp);
    store->sorted_count = count;
}

/* Копия куска тела с NUL на конце (поля %(contents…) — это указатели). */
static char *copy_bytes(const unsigned char *from, uint64_t count)
{
    char *text = xmalloc((size_t)count + 1);

    if (count > 0)
        memcpy(text, from, (size_t)count);
    text[count] = '\0';
    return text;
}

/* Разбор сообщения объекта (коммита или annotated tag) — правила git 2.53.0,
 * снятые пробами build/minigit5_probe_{f,g,k,l,m}.log:
 *   * сообщение — байты после пустой строки, которой кончаются заголовки;
 *     ведущие ПУСТЫЕ строки (только '\n') пропускаются, а строка из одних
 *     пробелов пустой не считается (проба M-w1: у сообщения «   \n\nзаголовок»
 *     %(contents) начинается с «   \n\nзаголовок», а %(contents:body) —
 *     с «заголовок»);
 *   * %(contents) — всё оттуда до конца тела, байт в байт (хвостовые
 *     переводы строк и хвостовые пробелы сохранены);
 *   * %(contents:subject) — первый абзац: строки до первой пустой строки,
 *     склеенные ОДНИМ пробелом; хвостовые пробелы строк сохранены;
 *   * %(contents:body) — всё после этого абзаца, ведущие пустые строки
 *     пропущены; если абзац дошёл до конца тела — пусто.
 * У блоба и дерева сообщения нет: все три поля остаются NULL (печатать
 * нечего), как у git. */
static void body_split(const unsigned char *body, uint64_t len, char **contents,
                       char **subject, char **tail_body)
{
    uint64_t pos;
    uint64_t i = 0;
    uint64_t paragraph_end = len;
    size_t cap = 32;
    size_t out = 0;
    char *text;
    int started = 0;

    /* Заголовки кончаются парой переводов строки; без неё сообщения нет. */
    while (i + 1 < len && !(body[i] == '\n' && body[i + 1] == '\n'))
        i++;
    if (i + 1 >= len)
        return;
    pos = i + 2;
    while (pos < len && body[pos] == '\n')
        pos++;
    *contents = copy_bytes(body + pos, len - pos);

    text = xmalloc(cap);
    text[0] = '\0';
    for (;;) {
        uint64_t end = pos;

        if (pos >= len)
            break;
        while (end < len && body[end] != '\n')
            end++;
        if (end == pos) {           /* пустая строка — конец абзаца */
            paragraph_end = end + 1;
            break;
        }
        while (out + (size_t)(end - pos) + 2 > cap) {
            cap *= 2;
            text = xrealloc(text, cap);
        }
        if (started)
            text[out++] = ' ';
        memcpy(text + out, body + pos, (size_t)(end - pos));
        out += (size_t)(end - pos);
        text[out] = '\0';
        started = 1;
        pos = end + 1;
    }
    *subject = text;
    while (paragraph_end < len && body[paragraph_end] == '\n')
        paragraph_end++;
    *tail_body = copy_bytes(body + paragraph_end, len - paragraph_end);
}

/* Тип, даты, итог цепочки тегов и сокращение SHA — для вывода, отбора и
 * сортировки. */
static void ref_fill(struct store *store, struct ref_entry *entry,
                     unsigned char **buf, size_t *cap, const struct format *format)
{
    struct kernel_idx_entry idx;

    entry->type = 0;
    entry->size = 0;
    entry->missing = 0;
    entry->has_committer = 0;
    entry->committer_time = -1;
    entry->committer_off = 0;
    entry->committer_off_set = 0;
    entry->has_tagger = 0;
    entry->tagger_time = -1;
    entry->tagger_off = 0;
    entry->tagger_off_set = 0;
    entry->has_peel = 0;
    entry->peel_sha[0] = '\0';
    entry->peel_type = 0;
    entry->has_short = 0;
    entry->short_len = 0;
    entry->contents = NULL;
    entry->subject = NULL;
    entry->tail_body = NULL;
    if (!entry->resolved)
        return;
    store_lookup(store, entry->sha, &idx);
    if (idx.found != 1) {
        /* Срез 22: у ссылки на отсутствующий объект git падает на первом же
         * поле, которому нужен объект («fatal: missing object <sha> for
         * <ref>»), а %(objectname:short) печатает 7 hex — минимальное
         * сокращение для незнакомого объекта (проба build/minigit9_probe_e.log).
         * У своего хранилища поведение прежнее: печатается полный SHA. */
        entry->missing = 1;
        if (backend == BACKEND_GIT) {
            entry->has_short = 1;
            entry->short_len = 7;
        }
        return;
    }
    entry->type = (unsigned)idx.type;
    entry->size = idx.size;
    if (idx.type == OBJ_COMMIT || idx.type == OBJ_TAG) {
        /* Тело читается один раз: из него и дата (ident_time), и тема
         * сообщения (%(contents:subject)). */
        uint64_t len = store_body(store, entry->sha, idx.size, buf, cap);

        if (idx.type == OBJ_COMMIT)
            ident_fill(*buf, len, "committer", &entry->has_committer,
                       &entry->committer_time, &entry->committer_off,
                       &entry->committer_off_set);
        else
            ident_fill(*buf, len, "tagger", &entry->has_tagger,
                       &entry->tagger_time, &entry->tagger_off,
                       &entry->tagger_off_set);
        if (format->needs_subject || format->needs_contents)
            body_split(*buf, len, &entry->contents, &entry->subject,
                       &entry->tail_body);
    }
    if (format->needs_peel && idx.type == OBJ_TAG)
        entry_peel(store, entry, buf, cap);
    if (format->needs_short) {
        /* Срез 24b: длина — store_abbrev_length (у .git это свободные объекты
         * плюс паки). 0 — объекта в наборе нет: у своего хранилища печатается
         * полный SHA, как раньше. */
        size_t length = store_abbrev_length(store, entry->sha, 0);

        if (length > 0 && length <= 40) {
            entry->has_short = 1;
            entry->short_len = length;
        }
    }
}

/* Текст от ядра (ident_calendar): длина или отрицательный код.
 * Вид 0 — полная дата, 1 — «YYYY-MM-DD», 2 — только пояс «±hhmm». */
static long calendar_text(int64_t seconds, int64_t offset, int has_offset,
                          int format, char out[64])
{
    ident_calendar_request request;

    memset(&request, 0, sizeof(request));
    request.seconds = (uint64_t)seconds;
    request.offset = (uint64_t)offset;
    request.has_offset = (uint64_t)(has_offset != 0);
    request.buf = (uint64_t)(uintptr_t)out;
    request.cap = 64;
    request.format = (uint64_t)format;
    return ident_calendar(&request);
}

/* Отказ ядра: «до эпохи» — как у git 2.53.0 (fatal и код 128); прочее —
 * внутренняя ошибка (вместимости 64 хватает любой дате). */
static void calendar_fatal(long code)
{
    if (code == -2)
        fatal("Timestamp before Unix epoch");
    fatal("ident_calendar = %ld", code);
}

/* Печать даты записи: unix, raw (секунды + пояс от ядра), полный текст и
 * «YYYY-MM-DD». Всё, что считает календарь, — в ядре. */
static void print_date(const struct ref_entry *entry, const struct fmt_seg *seg)
{
    char text[64];
    int has = 0;
    int64_t when = 0;
    int64_t offset = 0;
    int offset_set = 0;
    long got;

    if (seg->date_field == DATE_COMMITTER
        || (seg->date_field == DATE_CREATOR && entry->type != OBJ_TAG)) {
        has = entry->has_committer;
        when = entry->committer_time;
        offset = entry->committer_off;
        offset_set = entry->committer_off_set;
    } else {
        has = entry->has_tagger;
        when = entry->tagger_time;
        offset = entry->tagger_off;
        offset_set = entry->tagger_off_set;
    }
    if (!has)
        return;                     /* даты нет — пустое поле, как у git */
    if (seg->kind == FMT_DATE_UNIX) {
        printf("%" PRId64, when);
        return;
    }
    if (seg->kind == FMT_DATE_RAW) {
        printf("%" PRId64 " ", when);
        got = calendar_text(0, offset, offset_set, 2, text);
        if (got < 0)
            calendar_fatal(got);
        fwrite(text, 1, (size_t)got, stdout);
        return;
    }
    got = calendar_text(when, offset, offset_set,
                        seg->kind == FMT_DATE_SHORT ? 1 : 0, text);
    if (got < 0)
        calendar_fatal(got);
    fwrite(text, 1, (size_t)got, stdout);
}

/* Поля формата, которым нужен САМ объект ссылки: тип, разыменование тега,
 * сообщение и даты. У ссылки на отсутствующий объект git 2.53.0 падает на
 * первом же таком поле (проба build/minigit9_probe_e.log): «fatal: missing
 * object <sha> for <ref>», код 128, а строки предыдущих ссылок уже
 * напечатаны. %(objectname) и %(objectname:short) объекта не требуют. */
static int seg_needs_object(const struct fmt_seg *seg)
{
    switch (seg->kind) {
    case FMT_TEXT:
    case FMT_REFNAME:
    case FMT_REFNAME_SHORT:
    case FMT_OBJECTNAME:
    case FMT_OBJECTNAME_SHORT:
        return 0;
    default:
        return 1;
    }
}

static void format_render(const struct format *format,
                          const struct ref_entry *entry)
{
    size_t i;

    /* Git собирает строку целиком и только потом печатает: у ссылки на
     * отсутствующий объект от неё не остаётся ничего, поэтому проверка —
     * до первой записи, а не по ходу вывода (проба minigit9_probe_e.log). */
    if (entry->missing) {
        for (i = 0; i < format->count; i++) {
            if (seg_needs_object(&format->segs[i])) {
                fprintf(stderr, "fatal: missing object %s for %s\n",
                        entry->sha, entry->name);
                exit(128);
            }
        }
    }
    for (i = 0; i < format->count; i++) {
        const struct fmt_seg *seg = &format->segs[i];

        switch (seg->kind) {
        case FMT_TEXT:
            if (fwrite(seg->text, 1, seg->len, stdout) != seg->len)
                fatal("write error: %s", strerror(errno));
            break;
        case FMT_REFNAME:
            fputs(entry->name, stdout);
            break;
        case FMT_REFNAME_SHORT:
            fputs(short_refname(entry->name), stdout);
            break;
        case FMT_OBJECTNAME:
            fputs(entry->sha, stdout);
            break;
        case FMT_OBJECTNAME_SHORT:
            if (entry->has_short) {
                if (fwrite(entry->sha, 1, entry->short_len, stdout)
                    != entry->short_len)
                    fatal("write error: %s", strerror(errno));
            } else {
                fputs(entry->sha, stdout);
            }
            break;
        case FMT_OBJECTTYPE:
            if (entry->type != 0)
                fputs(type_name(entry->type), stdout);
            break;
        case FMT_CONTENTS_SUBJECT:
            if (entry->subject != NULL)
                fputs(entry->subject, stdout);
            break;
        case FMT_CONTENTS:
            if (entry->contents != NULL)
                fputs(entry->contents, stdout);
            break;
        case FMT_CONTENTS_BODY:
            if (entry->tail_body != NULL)
                fputs(entry->tail_body, stdout);
            break;
        case FMT_PEEL_OBJECTNAME:
            if (entry->has_peel)
                fputs(entry->peel_sha, stdout);
            break;
        case FMT_PEEL_OBJECTTYPE:
            if (entry->has_peel)
                fputs(type_name(entry->peel_type), stdout);
            break;
        case FMT_DATE_UNIX:
        case FMT_DATE_RAW:
        case FMT_DATE_DEFAULT:
        case FMT_DATE_SHORT:
            print_date(entry, seg);
            break;
        }
    }
    fputc('\n', stdout);
}

/* Значение опции: "--имя=значение" или "--имя значение". */
static int option_match(const char *arg, const char *name,
                        const char **value)
{
    size_t len = strlen(name);

    if (strncmp(arg, name, len) != 0)
        return 0;
    if (arg[len] == '=') {
        *value = arg + len + 1;
        return 1;
    }
    if (arg[len] == '\0') {
        *value = NULL;
        return 1;
    }
    return 0;
}

/* Десятичное число опции; ok = 0 — не число или переполнение. */
static uint64_t option_number(const char *text, int *ok)
{
    char *end = NULL;
    unsigned long long value;

    errno = 0;
    *ok = 1;
    value = strtoull(text, &end, 10);
    if (text[0] == '\0' || end == NULL || *end != '\0' || errno != 0) {
        *ok = 0;
        return 0;
    }
    return (uint64_t)value;
}

/* Разбор одного ключа --sort: [знак]поле. */
static int sort_add(const char *value)
{
    int descending = 0;

    if (value[0] == '-') {
        descending = 1;
        value++;
    }
    if (sort_key_count >= 16)
        return 0;
    if (strcmp(value, "refname") == 0) {
        sort_keys[sort_key_count].field = SORT_REFNAME;
    } else if (strcmp(value, "committerdate") == 0) {
        sort_keys[sort_key_count].field = SORT_COMMITTERDATE;
    } else if (strcmp(value, "creatordate") == 0) {
        sort_keys[sort_key_count].field = SORT_CREATORDATE;
    } else if (strcmp(value, "taggerdate") == 0) {
        sort_keys[sort_key_count].field = SORT_TAGGERDATE;
    } else {
        fprintf(stderr, "fatal: unknown field name: %s\n", value);
        exit(128);
    }
    sort_keys[sort_key_count].descending = descending;
    sort_key_count++;
    return 1;
}

static void usage_for_each_ref(void)
{
    fputs("usage: " PROGRAM " for-each-ref [--format=<format>] "
          "[--count=<n>] [--points-at=<object>] [--sort=<key>] "
          "[<pattern>...]\n", stderr);
}


/* minigit for-each-ref [--format=…] [--count=n] [--points-at=…] [--sort=…]
 *                        [<шаблон>...] */
static int cmd_for_each_ref(int argc, char **argv)
{
    const char *format_spec = "%(objectname) %(objecttype)\t%(refname)";
    const char *points_at = NULL;
    uint64_t count = 0;
    int count_set = 0;
    int end_opts = 0;
    int i;
    int npatterns = 0;
    char **patterns;
    struct format format;
    struct refset set;
    struct store store;
    unsigned char *buf = NULL;
    size_t cap = 0;
    char points_hex[41];
    uint64_t printed = 0;
    const char *dir = refs_root();

    patterns = xmalloc(sizeof(char *) * (size_t)(argc > 0 ? argc : 1));
    sort_keys = xmalloc(sizeof(*sort_keys) * 16);
    for (i = 0; i < argc; i++) {
        char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "-") != 0 && arg[0] == '-'
            && arg[1] != '\0') {
            const char *value = NULL;

            if (option_match(arg, "--format", &value)) {
                if (value == NULL && ++i >= argc) {
                    fputs("error: option `format' requires a value\n",
                          stderr);
                    usage_for_each_ref();
                    return 129;
                }
                format_spec = value != NULL ? value : argv[i];
                continue;
            }
            if (option_match(arg, "--sort", &value)) {
                if (value == NULL && ++i >= argc) {
                    fputs("error: option `sort' requires a value\n", stderr);
                    usage_for_each_ref();
                    return 129;
                }
                sort_add(value != NULL ? value : argv[i]);
                continue;
            }
            if (option_match(arg, "--points-at", &value)) {
                if (value == NULL && ++i >= argc) {
                    fputs("error: option `points-at' requires a value\n",
                          stderr);
                    usage_for_each_ref();
                    return 129;
                }
                points_at = value != NULL ? value : argv[i];
                continue;
            }
            if (option_match(arg, "--count", &value)) {
                int ok = 1;

                if (value == NULL && ++i >= argc) {
                    fputs("error: option `count' requires a value\n", stderr);
                    usage_for_each_ref();
                    return 129;
                }
                if (value == NULL)
                    value = argv[i];
                if (value[0] == '-') {
                    /* git 2.53.0: отрицательный --count — ошибка аргумента. */
                    fprintf(stderr,
                            "error: invalid --count argument: `%s'\n", value);
                    usage_for_each_ref();
                    return 129;
                }
                count = option_number(value, &ok);
                if (!ok) {
                    /* тексты git 2.53.0: у нечисла и у минуса они разные */
                    fputs("error: option `count' expects an integer value "
                          "with an optional k/m/g suffix\n", stderr);
                    usage_for_each_ref();
                    return 129;
                }
                count_set = 1;
                continue;
            }
            fprintf(stderr, "error: unknown option `%s'\n", skip_dashes(arg));
            usage_for_each_ref();
            return 129;
        }
        patterns[npatterns++] = arg;
    }
    format_parse(&format, format_spec);

    /* Срез 22: поля объектов, --points-at и сортировка по датам читают
     * тела объектов — на git-бэкенде это свободные objects/<xx>/<38 hex>
     * (objects_open), на своём хранилище прежние objects.idx + objects.bin. */
    objects_open(&store, dir);
    refs_load(&set, dir);
    /* Имена всех ссылок — до фильтрации: %(refname:short) сверяет кандидата
     * со всем набором, как git (пробы build/probe_shortref3.log). */
    all_ref_names = xmalloc(sizeof(*all_ref_names) * (set.count ? set.count : 1));
    for (i = 0; i < (int)set.count; i++)
        all_ref_names[i] = xstrdup(set.items[i].name);
    all_ref_names_count = set.count;
    if (all_ref_names_count > 1)         /* qsort(NULL, 0) — UB по стандарту */
        qsort(all_ref_names, all_ref_names_count, sizeof(*all_ref_names),
              ref_name_ptr_cmp);
    points_hex[0] = '\0';
    if (points_at != NULL
        && !resolve_rev(&store, &set, NULL, dir, points_at, points_hex))
        ambiguous_argument(points_at);

    /* Шаблоны: ссылка остаётся, если совпала хотя бы с одним. */
    {
        size_t out = 0;
        size_t r;

        for (r = 0; r < set.count; r++) {
            int keep = npatterns == 0;

            for (i = 0; !keep && i < npatterns; i++)
                keep = pattern_match(patterns[i], set.items[r].name);
            if (keep) {
                set.items[out++] = set.items[r];
            } else {
                free(set.items[r].name);
                free(set.items[r].contents);
                free(set.items[r].subject);
                free(set.items[r].tail_body);
            }
        }
        set.count = out;
        refset_reindex(&set);   /* отбор сжал набор: номера в индексе устарели */
    }
    for (i = 0; i < (int)set.count; i++)
        ref_fill(&store, &set.items[i], &buf, &cap, &format);
    if (points_hex[0] != '\0') {
        size_t out = 0;
        size_t r;

        /* git сверяет не только SHA самой ссылки, но и всю цепочку
         * annotated tag: ссылка остаётся, если цель встречается среди
         * объектов цепочки (проверено на git 2.53.0, build/minigit3_probe3.log:
         * при t3 -> t2 -> t1 -> commit на --points-at=t1 остаются t1, t2 и t3).
         * Цепочку разыменовывает ядро (tag_target шаг за шагом). */
        for (r = 0; r < set.count; r++) {
            if (ref_points_at(&store, &set.items[r], points_hex, &buf, &cap))
                set.items[out++] = set.items[r];
        }
        set.count = out;
        refset_reindex(&set);   /* отбор сжал набор: номера в индексе устарели */
    }
    if (sort_key_count > 0) {
        if (set.count > 1)               /* qsort(NULL, 0) — UB по стандарту */
            qsort(set.items, set.count, sizeof(*set.items), sort_entry_cmp);
        refset_reindex(&set);   /* порядок изменился: номера в индексе устарели */
    }
    for (i = 0; i < (int)set.count; i++) {
        if (count_set && count != 0 && printed >= count)
            break;
        format_render(&format, &set.items[i]);
        printed++;
    }
    if (fflush(stdout) != 0)
        fatal("write error: %s", strerror(errno));
    free(buf);
    free(patterns);
    for (i = 0; i < (int)all_ref_names_count; i++)
        free((char *)all_ref_names[i]);
    free(all_ref_names);
    all_ref_names = NULL;
    all_ref_names_count = 0;
    if (store.idx_fd >= 0)
        close(store.idx_fd);
    if (store.bin_fd >= 0)
        close(store.bin_fd);
    return 0;
}

/* ------------------------------------------------------------- обход ----
 *
 * Обход истории — только ядром: очередь hist_pq_push/hist_pq_pop даёт порядок
 * `git rev-list` (наибольшее время коммитера первым, при равных — порядок
 * постановки), метка «видели» — hist_seen, родители — commit_next_parent_s,
 * тела объектов — odb_get_hashed (своё хранилище) и свободные/упакованные
 * объекты .git. Своего порядка обхода в C нет — и второй копии обхода тоже:
 * rev-list и log (срез 27) идут ОДНИМ проходом walk_history, а различаются
 * только отбором на выдаче и печатью.
 */

struct revlist {
    struct store *store;
    unsigned char *seen;        /* hist_seen: главный обход */
    unsigned seen_bits;
    unsigned char *excl_table;  /* hist_seen: обход исключений */
    unsigned excl_bits;
    unsigned char *excl;        /* 20-байтные SHA исключений, отсортированы */
    size_t excl_count;
    size_t excl_cap;
    unsigned char *stack;       /* стек обхода исключений (20-байтные SHA) */
    size_t stack_count;
    size_t stack_cap;
    unsigned char *queue;       /* hist_pq: {вместимость, занято} + записи 28 */
    uint64_t queue_cap;
    unsigned char *buf;         /* буфер тела */
    size_t buf_cap;
    unsigned char *parents;     /* родители текущего коммита (20 байт) */
    size_t parent_count;
    size_t parent_cap;
};

static void revlist_begin(struct revlist *list, struct store *store)
{
    long total = store_index_lines(store);
    uint64_t lines = total > 0 ? (uint64_t)total : 1;

    memset(list, 0, sizeof(*list));
    list->store = store;
    list->seen_bits = table_bits_for(total);
    list->seen = xmalloc((size_t)24 << list->seen_bits);
    memset(list->seen, 0, (size_t)24 << list->seen_bits);
    list->excl_bits = table_bits_for(total);
    list->excl_table = xmalloc((size_t)24 << list->excl_bits);
    memset(list->excl_table, 0, (size_t)24 << list->excl_bits);
    list->queue_cap = lines;
    list->queue = xmalloc((size_t)(16 + 28 * list->queue_cap));
    memset(list->queue, 0, 16);
    *(uint64_t *)(void *)list->queue = list->queue_cap;   /* вместимость */
}

static int seen_call(unsigned char *table, unsigned bits,
                     const unsigned char sha[20])
{
    hist_seen_request request;

    memset(&request, 0, sizeof(request));
    request.table = (uint64_t)(uintptr_t)table;
    request.bits = bits;
    memcpy(request.sha, sha, 20);
    return (int)hist_seen(&request);
}

static void queue_push(struct revlist *list, int64_t when,
                       const unsigned char sha[20])
{
    hist_pq_push_request request;

    memset(&request, 0, sizeof(request));
    request.queue = (uint64_t)(uintptr_t)list->queue;
    request.time = (uint64_t)when;
    memcpy(request.sha, sha, 20);
    if (hist_pq_push(&request) != 1)
        fatal("rev-list queue overflow");
}

static int queue_pop(struct revlist *list, int64_t *when,
                     unsigned char sha[20])
{
    hist_pq_pop_request request;
    uint64_t time = 0;
    long got;

    memset(&request, 0, sizeof(request));
    request.queue = (uint64_t)(uintptr_t)list->queue;
    request.time = (uint64_t)(uintptr_t)&time;
    request.sha = (uint64_t)(uintptr_t)sha;
    got = hist_pq_pop(&request);
    if (got != 1)
        return 0;
    *when = (int64_t)time;
    return 1;
}

static void hex_of(const unsigned char sha[20], char hex[41])
{
    hex[40] = '\0';
    if (sha_bin_to_hex(sha, hex) != 1)
        fatal("sha_bin_to_hex failed");
}

/* Тело коммита в list->buf; 128 — объект не в хранилище или не коммит. */
static uint64_t revlist_body(struct revlist *list, const char *hex)
{
    struct kernel_idx_entry entry;

    if (!store_body_typed(list->store, hex, &entry, &list->buf,
                          &list->buf_cap)
        || entry.type != OBJ_COMMIT) {
        fprintf(stderr, "fatal: bad object %s\n", hex);
        exit(128);
    }
    return entry.size;
}

static void excl_add(struct revlist *list, const unsigned char sha[20])
{
    if (list->excl_count == list->excl_cap) {
        list->excl_cap = list->excl_cap > 0 ? list->excl_cap * 2 : 32;
        list->excl = xrealloc(list->excl, list->excl_cap * 20);
    }
    memcpy(list->excl + 20 * list->excl_count, sha, 20);
    list->excl_count++;
}

static void stack_push(struct revlist *list, const unsigned char sha[20])
{
    if (list->stack_count == list->stack_cap) {
        list->stack_cap = list->stack_cap > 0 ? list->stack_cap * 2 : 32;
        list->stack = xrealloc(list->stack, list->stack_cap * 20);
    }
    memcpy(list->stack + 20 * list->stack_count, sha, 20);
    list->stack_count++;
}

static void parent_add(struct revlist *list, const unsigned char sha[20])
{
    if (list->parent_count == list->parent_cap) {
        list->parent_cap = list->parent_cap > 0 ? list->parent_cap * 2 : 8;
        list->parents = xrealloc(list->parents, list->parent_cap * 20);
    }
    memcpy(list->parents + 20 * list->parent_count, sha, 20);
    list->parent_count++;
}

/* Родители коммита из list->buf в list->parents. Перечисляет их ядро
 * (commit_next_parent_s): результат — указатель на 40 hex родителя, курсор
 * следующего вызова — u64 по адресу из запроса. C в курсор не заглядывает. */
static void collect_parents(struct revlist *list, const unsigned char *body,
                            uint64_t len)
{
    uint64_t cursor = 0;

    list->parent_count = 0;
    for (;;) {
        commit_next_parent_s_request request;
        struct kernel_parent parent;
        unsigned char bin[20];

        request.body = (uint64_t)(uintptr_t)body;
        request.len = len;
        request.cursor = (uint64_t)(uintptr_t)&cursor;
        request.out = (uint64_t)(uintptr_t)&parent;
        if (commit_next_parent_s(&request) != 1)
            break;
        if (sha_hex_to_bin((const char *)(uintptr_t)parent.hex, bin) != 1)
            break;
        parent_add(list, bin);
    }
}

/* Пометить коммит и всех его предков «исключёнными» (^<rev> и A..B). */
static void excl_mark(struct revlist *list, const unsigned char start[20])
{
    if (seen_call(list->excl_table, list->excl_bits, start) != 0)
        return;
    list->stack_count = 0;
    stack_push(list, start);
    while (list->stack_count > 0) {
        unsigned char sha[20];
        char hex[41];
        uint64_t len;
        size_t i;

        memcpy(sha, list->stack + 20 * (list->stack_count - 1), 20);
        list->stack_count--;
        excl_add(list, sha);
        hex_of(sha, hex);
        len = revlist_body(list, hex);
        collect_parents(list, list->buf, len);
        for (i = 0; i < list->parent_count; i++) {
            if (seen_call(list->excl_table, list->excl_bits,
                          list->parents + 20 * i) == 0)
                stack_push(list, list->parents + 20 * i);
        }
    }
}

static int excl_cmp(const void *left, const void *right)
{
    return memcmp(left, right, 20);
}

static int excl_has(const struct revlist *list, const unsigned char sha[20])
{
    if (list->excl_count == 0)
        return 0;
    return bsearch(sha, list->excl, list->excl_count, 20, excl_cmp) != NULL;
}

/* Отбор коммитов на выдаче. Это отбор ВЫВОДА, а не обхода: --no-merges у
 * git 2.53.0 отсеивает только печать, а до конца истории обход всё равно
 * доходит (build/minigit4_probe_nm.log).
 *
 * Полей ровно два, потому что у git это ОДНИ И ТЕ ЖЕ числа: --no-merges
 * записывает max_parents = 1, --merges — min_parents = 2, а «побеждает
 * последняя опция» (пробы build/minigit-16_probe4.log: «--max-parents=0
 * --no-merges» даёт 15 не-слияний, а «--no-merges --max-parents=0» — один
 * корень). Поэтому отдельных флагов no_merges/merges в структуре нет. */
struct walk_filter {
    int64_t max_parents;    /* --max-parents=<n> / --no-merges (=1); -1 — нет */
    int64_t min_parents;    /* --min-parents=<n> / --merges (=2); -1 — нет */
};

/* Годен ли коммит к выдаче по числу родителей. */
static int walk_wanted(const struct walk_filter *filter, size_t parents)
{
    if (filter == NULL)
        return 1;
    if (filter->max_parents >= 0 && (int64_t)parents > filter->max_parents)
        return 0;
    if (filter->min_parents >= 0 && (int64_t)parents < filter->min_parents)
        return 0;
    return 1;
}

/* Выдача одного коммита обходом. Тело и список родителей валидны только на
 * время вызова: буферы обхода после возврата переиспользуются. Возврат 0 —
 * закончить обход досрочно. */
typedef int (*walk_emit)(void *ctx, const char *hex, const unsigned char *body,
                         uint64_t len, const unsigned char *parents,
                         size_t parent_count);

/* Общий обход истории для rev-list и log (срез 27). Возвращает число выданных
 * коммитов. max_count: -1 — без предела, 0 — не выдавать ничего (обход при
 * этом всё равно идёт до первого годного коммита — ровно как было у rev-list,
 * на видимый вывод это не влияет). */
static uint64_t walk_history(struct store *store, const unsigned char *starts,
                             size_t start_count,
                             const unsigned char *excludes, size_t excl_count,
                             const struct walk_filter *filter,
                             int64_t max_count, walk_emit emit, void *ctx)
{
    struct revlist list;
    uint64_t emitted = 0;
    size_t i;

    revlist_begin(&list, store);
    for (i = 0; i < excl_count; i++)
        excl_mark(&list, excludes + 20 * i);
    if (list.excl_count > 1)        /* qsort(NULL, 0) — UB по стандарту */
        qsort(list.excl, list.excl_count, 20, excl_cmp);

    /* Стартовые коммиты — в очередь по времени коммитера. */
    for (i = 0; i < start_count; i++) {
        char hex[41];
        uint64_t len;
        long when;

        if (excl_has(&list, starts + 20 * i))
            continue;
        if (seen_call(list.seen, list.seen_bits, starts + 20 * i) != 0)
            continue;
        hex_of(starts + 20 * i, hex);
        len = revlist_body(&list, hex);
        when = commit_committer_time(list.buf, len);
        queue_push(&list, when < 0 ? 0 : (int64_t)when, starts + 20 * i);
    }

    for (;;) {
        unsigned char sha[20];
        char hex[41];
        uint64_t len;
        int64_t when = 0;

        if (!queue_pop(&list, &when, sha))
            break;
        if (excl_has(&list, sha))
            continue;
        hex_of(sha, hex);
        len = revlist_body(&list, hex);
        collect_parents(&list, list.buf, len);
        if (walk_wanted(filter, list.parent_count)) {
            if (max_count == 0)
                break;
            if (emit(ctx, hex, list.buf, len, list.parents,
                     list.parent_count) == 0)
                break;
            emitted++;
            if (max_count > 0 && emitted >= (uint64_t)max_count)
                break;
        }
        for (i = 0; i < list.parent_count; i++) {
            const unsigned char *parent = list.parents + 20 * i;
            char parent_hex[41];
            uint64_t parent_len;
            long parent_when;

            if (excl_has(&list, parent))
                continue;
            if (seen_call(list.seen, list.seen_bits, parent) != 0)
                continue;
            hex_of(parent, parent_hex);
            parent_len = revlist_body(&list, parent_hex);
            parent_when = commit_committer_time(list.buf, parent_len);
            queue_push(&list, parent_when < 0 ? 0 : (int64_t)parent_when,
                       parent);
        }
    }
    free(list.seen);
    free(list.excl_table);
    free(list.excl);
    free(list.stack);
    free(list.queue);
    free(list.buf);
    free(list.parents);
    return emitted;
}

/* Стартовый коммит или исключение: git 2.53.0 молча пропускает дерево и
 * блоб, а цепочку annotated tag разыменовывает до итогового объекта
 * (rev-list --count тега на коммит считает коммиты, на дерево/блоб — 0;
 * build/minigit3_probe3.log). Разыменование — ядром (odb_resolve_deref);
 * hex заменяется на итоговый объект цепочки. */
static int rev_accept(struct store *store, char hex[41])
{
    unsigned char *buf = NULL;
    size_t cap = 0;
    unsigned type = 0;
    long got = resolve_deref(store, hex, hex, &type, &buf, &cap);

    free(buf);
    if (got <= 0) {
        fprintf(stderr, "fatal: bad object %s\n", hex);
        exit(128);
    }
    return type == OBJ_COMMIT;
}

static void usage_rev_list(void)
{
    fputs("usage: " PROGRAM " rev-list [--count] [--parents] [--no-merges] "
          "[-n <n>|--max-count=<n>] <commit>...\n", stderr);
}

/* Отказ разбора ревизии у rev-list и log: git 2.53.0 печатает те же строки,
 * что rev-parse без --verify, — сначала диагностику неоднозначного префикса
 * (без списка кандидатов: его ядро не отдаёт), затем «fatal: ambiguous
 * argument». Проба minigit-16 (r11) подтверждает: у log текст тот же. */
static void MG_NORETURN revision_bad(struct store *store, const char *arg)
{
    if (prefix_ambiguous)
        prefix_ambiguous_message(store, arg);
    peel_error_again();     /* как у git: без --verify суффикс пробуется дважды */
    if (path_missing) {
        fputs(path_error, stderr);      /* у git rev-list — та же строка про путь */
        exit(128);
    }
    ambiguous_argument(arg);
}

/* Разбор одного аргумента-ревизии обхода: «^<rev>», «<a>..<b>» и обычная
 * ревизия. «<a>...<b>» (симметрическая разность) не поддержано — отказ 129.
 * Старт-дерево и старт-блоб молча пропускаются (пробы r9, r10: git log от
 * блоба и от дерева даёт код 0 и пустой вывод), исключение-не-коммит — тоже.
 * Разбор общий у rev-list и log, поэтому живёт здесь. */
static void walk_add_rev(struct store *store, struct lazy_refs *lazy,
                         const char *dir, const char *arg,
                         unsigned char *starts, size_t *start_count,
                         unsigned char *excludes, size_t *excl_count)
{
    char hex[41];
    unsigned char bin[20];
    const char *range;

    if (arg[0] == '^') {
        if (!resolve_rev(store, NULL, lazy, dir, arg + 1, hex))
            revision_bad(store, arg);
        if (rev_accept(store, hex)) {
            if (sha_hex_to_bin(hex, bin) != 1)
                fatal("sha_hex_to_bin failed");
            memcpy(excludes + 20 * (*excl_count), bin, 20);
            (*excl_count)++;
        }
        return;
    }
    range = strstr(arg, "..");
    if (range != NULL && strncmp(range, "...", 3) == 0)
        unsupported("range '<a>...<b>'",
                    "symmetric difference is not implemented");
    if (range != NULL) {
        char left[4096];
        size_t left_len = (size_t)(range - arg);

        if (left_len == 0 || left_len >= sizeof(left) || range[2] == '\0')
            revision_bad(store, arg);
        memcpy(left, arg, left_len);
        left[left_len] = '\0';
        if (!resolve_rev(store, NULL, lazy, dir, left, hex))
            revision_bad(store, arg);
        if (rev_accept(store, hex)) {
            if (sha_hex_to_bin(hex, bin) != 1)
                fatal("sha_hex_to_bin failed");
            memcpy(excludes + 20 * (*excl_count), bin, 20);
            (*excl_count)++;
        }
        if (!resolve_rev(store, NULL, lazy, dir, range + 2, hex))
            revision_bad(store, arg);
        if (rev_accept(store, hex)) {
            if (sha_hex_to_bin(hex, bin) != 1)
                fatal("sha_hex_to_bin failed");
            memcpy(starts + 20 * (*start_count), bin, 20);
            (*start_count)++;
        }
        return;
    }
    if (!resolve_rev(store, NULL, lazy, dir, arg, hex))
        revision_bad(store, arg);
    if (rev_accept(store, hex)) {
        if (sha_hex_to_bin(hex, bin) != 1)
            fatal("sha_hex_to_bin failed");
        memcpy(starts + 20 * (*start_count), bin, 20);
        (*start_count)++;
    }
}

/* Выдача rev-list: SHA, а по --parents — ещё и родители через пробел. */
struct revlist_out {
    int count_only;
    int with_parents;
};

static int revlist_emit(void *ctx, const char *hex, const unsigned char *body,
                        uint64_t len, const unsigned char *parents,
                        size_t parent_count)
{
    struct revlist_out *out = ctx;
    size_t p;

    (void)body;
    (void)len;
    if (out->count_only)
        return 1;
    fputs(hex, stdout);
    if (out->with_parents) {
        for (p = 0; p < parent_count; p++) {
            char parent_hex[41];

            hex_of(parents + 20 * p, parent_hex);
            fputc(' ', stdout);
            fputs(parent_hex, stdout);
        }
    }
    fputc('\n', stdout);
    return 1;
}

/* minigit rev-list [--count] [--parents] [--no-merges]
 *                    [-n <n>|--max-count=<n>] <commit>... */
static int cmd_rev_list(int argc, char **argv)
{
    int count_only = 0;
    int with_parents = 0;
    int no_merges = 0;
    int end_opts = 0;
    int i;
    int nrevs = 0;
    char **revs;
    unsigned char *starts;
    unsigned char *excludes;
    size_t start_count = 0;
    size_t excl_count = 0;
    int64_t max_count = -1;
    uint64_t printed;
    struct lazy_refs lazy;
    struct store store;
    struct walk_filter filter;
    struct revlist_out out;
    const char *dir = refs_root();   /* у .git — общий каталог репозитория */

    revs = xmalloc(sizeof(char *) * (size_t)(argc > 0 ? argc : 1));
    for (i = 0; i < argc; i++) {
        char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--count") == 0) {
            count_only = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--parents") == 0) {
            with_parents = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--no-merges") == 0) {
            no_merges = 1;
            continue;
        }
        if (!end_opts) {
            const char *value = NULL;
            const char *number = NULL;

            if (option_match(arg, "--max-count", &value)) {
                if (value == NULL && ++i >= argc) {
                    fputs("error: option `max-count' requires a value\n",
                          stderr);
                    usage_rev_list();
                    return 129;
                }
                number = value != NULL ? value : argv[i];
                {
                    int ok = 1;

                    max_count = (int64_t)option_number(number, &ok);
                    if (!ok) {
                        fprintf(stderr, "fatal: '%s': not an integer\n",
                                number);
                        return 128;
                    }
                }
                continue;
            }
            if (strncmp(arg, "-n", 2) == 0) {
                int ok = 1;

                number = arg + 2;
                if (*number == '\0') {
                    if (++i >= argc) {
                        fputs("error: option `n' requires a value\n", stderr);
                        usage_rev_list();
                        return 129;
                    }
                    number = argv[i];
                }
                max_count = (int64_t)option_number(number, &ok);
                if (!ok) {
                    fprintf(stderr, "fatal: '%s': not an integer\n", number);
                    return 128;
                }
                continue;
            }
            if (arg[0] == '-' && arg[1] != '\0') {
                fprintf(stderr, "error: unknown option `%s'\n",
                        skip_dashes(arg));
                usage_rev_list();
                return 129;
            }
        }
        revs[nrevs++] = arg;
    }
    if (nrevs == 0) {
        usage_rev_list();
        return 129;
    }
    /* Срез 22: обход истории читает тела коммитов — у .git это свободные
     * объекты (objects_open), на своём хранилище прежние objects.idx. */
    memset(&filter, 0, sizeof(filter));
    filter.max_parents = no_merges ? 1 : -1;    /* у git --no-merges = max 1 */
    filter.min_parents = -1;
    objects_open(&store, dir);
    lazy_reset(&lazy, dir);
    starts = xmalloc((size_t)nrevs * 20);
    excludes = xmalloc((size_t)nrevs * 20);
    for (i = 0; i < nrevs; i++)
        walk_add_rev(&store, &lazy, dir, revs[i], starts, &start_count,
                     excludes, &excl_count);
    /* Обход — общий с log (walk_history): порядок, отбор и предел выдачи живут
     * в одном месте, второй копии обхода в драйвере нет. */
    out.count_only = count_only;
    out.with_parents = with_parents;
    printed = walk_history(&store, starts, start_count, excludes, excl_count,
                           &filter, max_count, revlist_emit, &out);
    if (count_only)
        printf("%" PRIu64 "\n", printed);
    if (fflush(stdout) != 0)
        fatal("write error: %s", strerror(errno));
    free(starts);
    free(excludes);
    free(revs);
    lazy_release(&lazy);
    close(store.idx_fd);
    close(store.bin_fd);
    return 0;
}

/* ---------------------------------------------------------------- log ----
 *
 * gitsignals зовёт log семью вызовами (grep -n 'git -C.* log' gitsignals.sh):
 *   log -1 --format=%s <rev>                          — тема коммита;
 *   log --max-parents=0 --format='%ct %an' <ref>      — корень: время и автор;
 *   log --max-parents=0 --format='%ct' <ref>          — время корня;
 *   log -1 --format=%p <rev>                          — родители (wc -w);
 *   log --no-merges --date-order --reverse --format='%H %ct %an' <ref>
 *                                                     — история версии.
 * Все они работают на ОБОИХ бэкендах: настоящее .git (свободные и упакованные
 * объекты) и своё хранилище (objects.idx + objects.bin). Обход — общий с
 * rev-list (walk_history), порядок — по времени коммитера.
 *
 * Правила печати сняты с git 2.53.0 пробами build/minigit-16_probe_all.log и
 * build/minigit-16_probe2.log:
 *   * --format=<fmt> и --pretty=tformat:<fmt> печатают фрагмент и ДОБАВЛЯЮТ
 *     '\n', если фрагмент непустой; пустой фрагмент не печатает ничего
 *     (проба b3: «--format=» даёт 0 байт), пустой на несколько коммитов — тоже
 *     (b9);
 *   * --pretty=format:<fmt> добавленного перевода строки НЕ имеет (y6:
 *     последний коммит кончается без '\n');
 *   * %s — тема: первый абзац сообщения, строки склеены ОДНИМ пробелом (b1);
 *     правило то же, что у %(contents:subject) в for-each-ref (body_split);
 *   * %p — родители через пробел в СОКРАЩЁННОМ виде, %P — полными (g3, g4,
 *     b11); %h и %t тоже сокращённые;
 *   * порядок — по времени коммитера; --date-order даёт ровно то же, что и
 *     порядок по умолчанию (o1 == o2), а --reverse переворачивает УЖЕ
 *     ОТОБРАННОЕ (o4, o5: «-2 --reverse» печатает два самых новых в обратном
 *     порядке);
 *   * старт-дерево и старт-блоб молча пропускаются, код 0 (r9, r10).
 *
 * Не поддержано — отказ 129 с причиной, тихих пустых ответов нет: формат по
 * умолчанию (medium/short/full/raw) и --pretty=<имя>, --oneline, --graph,
 * -p/--patch, --stat, --all, --follow, --date=<что>, поля %d/%D (украшения) и
 * даты в %ad/%cd, пути после «--». Причина: gitsignals их не зовёт, а дословное
 * совпадение с git требует diff, украшений ссылок и чужих поясов дат — того,
 * чего драйвер не делает.
 *
 * «--format» без «=» git 2.53.0 молча пропускает, и следующий аргумент
 * становится ревизией (проба y1) — здесь так же, чтобы тексты совпали.
 */

/* Поля --format, которые поддержаны. Всё остальное — отказ 129 с причиной. */
enum {
    LOG_TEXT,           /* литерал формата */
    LOG_H,              /* %H — полный SHA коммита */
    LOG_h,              /* %h — сокращённый SHA коммита */
    LOG_T,              /* %T — полный SHA дерева */
    LOG_t,              /* %t — сокращённый SHA дерева */
    LOG_P,              /* %P — родители полными SHA */
    LOG_p,              /* %p — родители сокращёнными SHA */
    LOG_s,              /* %s — тема (первый абзац) */
    LOG_b,              /* %b — всё после темы */
    LOG_B,              /* %B — сообщение целиком */
    LOG_an,             /* %an — имя автора */
    LOG_ae,             /* %ae — почта автора */
    LOG_cn,             /* %cn — имя коммиттера */
    LOG_ce,             /* %ce — почта коммиттера */
    LOG_at,             /* %at — время автора в секундах Unix */
    LOG_ct              /* %ct — время коммиттера в секундах Unix */
};

/* Куски формата: литерал (LOG_TEXT) или поле. Литералы указывают либо в
 * дубликат строки формата (format->text), либо в байты %xNN (format->bytes):
 * байты лежат отдельно, потому что %x00 даёт NUL, а C-строкой его не записать. */
struct log_seg {
    int field;
    const char *text;
    size_t len;
};

struct log_format {
    char *text;                 /* дубликат строки формата */
    unsigned char *bytes;       /* байты %xNN подряд (по одному на %xNN) */
    size_t bytes_count;
    size_t bytes_cap;
    struct log_seg *segs;
    size_t count;
    size_t cap;
    int needs_short;            /* в формате есть %h, %t или %p */
    int needs_message;          /* в формате есть %s, %b или %B */
    int needs_tree;             /* в формате есть %T или %t */
};

/* Фрагмент вывода: свои байты без C-строки — %x00 проходит как есть. */
struct log_buf {
    char *data;
    size_t len;
    size_t cap;
};

/* Контекст выдачи log: фрагменты собираются по одному; --reverse заставляет
 * копить их целиком и печатать в обратном порядке. */
struct log_out {
    struct store *store;
    struct log_format *format;
    int tformat;                /* 1 — '\n' терминатор; 0 — разделитель */
    int reverse;
    int missing_newline;        /* у --pretty=format: прошлый фрагмент без '\n' */
    struct log_buf *blocks;
    size_t block_count;
    size_t block_cap;
};

/* Значение одного hex-разряда; -1 — не hex. */
static int log_hex_digit(char ch)
{
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    return -1;
}

static void log_buf_add(struct log_buf *buf, const void *data, size_t len)
{
    if (len == 0)
        return;
    while (buf->len + len + 1 > buf->cap) {
        buf->cap = buf->cap > 0 ? buf->cap * 2 : 128;
        buf->data = xrealloc(buf->data, buf->cap);
    }
    memcpy(buf->data + buf->len, data, len);
    buf->len += len;
    buf->data[buf->len] = '\0';
}

static void log_seg_add(struct log_format *format, int field, const char *text,
                        size_t len)
{
    if (format->count == format->cap) {
        format->cap = format->cap > 0 ? format->cap * 2 : 16;
        format->segs = xrealloc(format->segs,
                                format->cap * sizeof(*format->segs));
    }
    format->segs[format->count].field = field;
    format->segs[format->count].text = text;
    format->segs[format->count].len = len;
    format->count++;
}

/* Один байт %xNN в буфер байт; вместимость выделена под всю строку формата
 * заранее, поэтому указатели на байты не переезжают. */
static const char *log_byte_add(struct log_format *format, unsigned char byte)
{
    if (format->bytes_count >= format->bytes_cap)
        unsupported("%xNN", "more bytes than the format string length");
    format->bytes[format->bytes_count] = byte;
    format->bytes_count++;
    return (const char *)(format->bytes + format->bytes_count - 1);
}

static void log_format_free(struct log_format *format)
{
    free(format->text);
    free(format->bytes);
    free(format->segs);
    memset(format, 0, sizeof(*format));
}

/* Разбор строки формата. Поля вне списка (украшения %d/%D, даты %ad/%cd,
 * почта в кавычках %aE/%cE, цвета %C…) — отказ 129 с причиной: печатать
 * наугад хуже, чем честно отказаться. */
static void log_format_parse(struct log_format *format, const char *fmt)
{
    size_t length = strlen(fmt);
    const char *literal;
    size_t i = 0;

    memset(format, 0, sizeof(*format));
    format->text = xstrdup(fmt);
    format->bytes = xmalloc(length > 0 ? length : 1);
    format->bytes_cap = length;
    literal = format->text;
    while (i < length) {
        int field = -1;
        char what[8];
        char ch;

        if (format->text[i] != '%') {
            i++;
            continue;
        }
        if ((size_t)(format->text + i - literal) > 0)
            log_seg_add(format, LOG_TEXT, literal,
                        (size_t)(format->text + i - literal));
        i++;
        ch = i < length ? format->text[i] : '\0';
        i++;
        switch (ch) {
        case 'H':
            field = LOG_H;
            break;
        case 'h':
            field = LOG_h;
            format->needs_short = 1;
            break;
        case 'T':
            field = LOG_T;
            format->needs_tree = 1;
            break;
        case 't':
            field = LOG_t;
            format->needs_tree = 1;
            format->needs_short = 1;
            break;
        case 'P':
            field = LOG_P;
            break;
        case 'p':
            field = LOG_p;
            format->needs_short = 1;
            break;
        case 's':
            field = LOG_s;
            format->needs_message = 1;
            break;
        case 'b':
            field = LOG_b;
            format->needs_message = 1;
            break;
        case 'B':
            field = LOG_B;
            format->needs_message = 1;
            break;
        case 'a':
        case 'c': {
            char second = i < length ? format->text[i] : '\0';

            if (second == 'n')
                field = ch == 'a' ? LOG_an : LOG_cn;
            else if (second == 'e')
                field = ch == 'a' ? LOG_ae : LOG_ce;
            else if (second == 't')
                field = ch == 'a' ? LOG_at : LOG_ct;
            else {
                snprintf(what, sizeof(what), "%%%c%c", ch,
                         second != '\0' ? second : ' ');
                unsupported(what, "only %an %ae %at %cn %ce %ct are "
                                  "implemented from the ident fields");
                break;
            }
            i++;
            break;
        }
        case 'n':
            log_seg_add(format, LOG_TEXT, "\n", 1);
            break;
        case '%':
            log_seg_add(format, LOG_TEXT, "%", 1);
            break;
        case '\0':
            /* «%» в конце формата: git печатает сам знак процента. */
            log_seg_add(format, LOG_TEXT, "%", 1);
            break;
        case 'x': {
            int hi = i < length ? log_hex_digit(format->text[i]) : -1;
            int lo = i + 1 < length ? log_hex_digit(format->text[i + 1]) : -1;

            if (hi < 0 || lo < 0)
                unsupported("%xNN", "%x needs two hex digits (git 2.53.0 "
                                    "stops with «fatal: invalid format»)");
            log_seg_add(format, LOG_TEXT,
                        log_byte_add(format, (unsigned char)((hi << 4) | lo)),
                        1);
            i += 2;
            break;
        }
        default:
            snprintf(what, sizeof(what), "%%%c", ch);
            unsupported(what, "not implemented: only %H %h %T %t %P %p %s %b "
                              "%B %an %ae %cn %ce %at %ct %n %% %xNN are "
                              "supported; gitsignals asks for %H %s %p %ct %an");
        }
        if (field >= 0)
            log_seg_add(format, field, NULL, 0);
        literal = format->text + i;
    }
    if ((size_t)(format->text + length - literal) > 0)
        log_seg_add(format, LOG_TEXT, literal,
                    (size_t)(format->text + length - literal));
}

/* Сокращённый SHA в фрагмент. Длина — как у rev-parse --short среза 24b
 * (store_abbrev_length: у .git свободные объекты плюс паки, у своего
 * хранилища уникальный префикс по objects.idx); 0 — объекта в наборе нет,
 * тогда печатается полный SHA (правило for-each-ref). */
static void log_short_add(struct log_out *out, struct log_buf *buf,
                          const char *hex)
{
    size_t length = store_abbrev_length(out->store, hex, 0);

    if (length == 0 || length > 40)
        length = 40;
    log_buf_add(buf, hex, length);
}

/* Имя и почта из строки идентификации (author/committer) тела коммита.
 * Правило git 2.53.0 (split_ident_line): имя — байты до « <», почта — между
 * '<' и '>'. Нет угловых скобок — обе части пусты (печатать нечего). */
static void ident_parts(const unsigned char *body, uint64_t len,
                        const char *keyword, const unsigned char **name,
                        size_t *name_len, const unsigned char **email,
                        size_t *email_len)
{
    size_t keyword_len = strlen(keyword);
    size_t line = 0;

    *name = NULL;
    *name_len = 0;
    *email = NULL;
    *email_len = 0;
    while (line < len) {
        size_t end = line;
        const unsigned char *value;
        size_t value_len;
        const unsigned char *lt;
        const unsigned char *gt;

        while (end < len && body[end] != '\n')
            end++;
        if (end == line)        /* пустая строка — конец заголовков */
            return;
        if (end - line > keyword_len + 1
            && memcmp(body + line, keyword, keyword_len) == 0
            && body[line + keyword_len] == ' ') {
            value = body + line + keyword_len + 1;
            value_len = end - line - keyword_len - 1;
            lt = memchr(value, '<', value_len);
            if (lt == NULL)
                return;
            gt = memchr(lt + 1, '>', value_len - (size_t)(lt + 1 - value));
            if (gt == NULL)
                return;
            *name = value;
            *name_len = (size_t)(lt - value);
            while (*name_len > 0 && value[*name_len - 1] == ' ')
                (*name_len)--;
            *email = lt + 1;
            *email_len = (size_t)(gt - (lt + 1));
            return;
        }
        line = end + 1;
    }
}

/* Печать фрагмента. Правило git 2.53.0 (пробы b1-b9, y6, y7):
 *   * --format= и --pretty=tformat: — '\n' ТЕРМИНАТОР: он добавляется после
 *     каждого фрагмента, даже если фрагмент пуст (log -1 --format=%p у корня
 *     печатает одну пустую строку); пустая СТРОКА формата не печатает ничего
 *     вовсе (b3, b9: --format= даёт 0 байт);
 *   * --pretty=format: — '\n' РАЗДЕЛИТЕЛЬ: он появляется только между
 *     фрагментами и только если предыдущий не кончился переводом строки
 *     (y6: три темы — два перевода строки, в конце ничего). */
static void log_print_block(struct log_out *out, const struct log_buf *block)
{
    if (out->format->count == 0)
        return;                 /* пустая строка формата — ни байта */
    if (out->tformat) {
        if (block->len > 0)
            fwrite(block->data, 1, block->len, stdout);
        fputc('\n', stdout);
        return;
    }
    if (out->missing_newline)
        fputc('\n', stdout);
    if (block->len > 0)
        fwrite(block->data, 1, block->len, stdout);
    out->missing_newline = block->len == 0
                           || block->data[block->len - 1] != '\n';
}

/* Фрагмент одного коммита по формату. */
static int log_emit(void *ctx, const char *hex, const unsigned char *body,
                    uint64_t len, const unsigned char *parents,
                    size_t parent_count)
{
    struct log_out *out = ctx;
    struct log_buf block;
    char *contents = NULL;
    char *subject = NULL;
    char *tail_body = NULL;
    char tree_hex[41];
    unsigned char tree_bin[20];
    int has_tree = 0;
    size_t i;

    memset(&block, 0, sizeof(block));
    if (out->format->needs_message)
        body_split(body, len, &contents, &subject, &tail_body);
    if (out->format->needs_tree && commit_tree_sha(body, len, tree_bin) == 1) {
        hex_of(tree_bin, tree_hex);
        has_tree = 1;
    }
    for (i = 0; i < out->format->count; i++) {
        const struct log_seg *seg = &out->format->segs[i];
        char text[64];

        switch (seg->field) {
        case LOG_TEXT:
            log_buf_add(&block, seg->text, seg->len);
            break;
        case LOG_H:
            log_buf_add(&block, hex, 40);
            break;
        case LOG_h:
            log_short_add(out, &block, hex);
            break;
        case LOG_T:
            if (has_tree)
                log_buf_add(&block, tree_hex, 40);
            break;
        case LOG_t:
            if (has_tree)
                log_short_add(out, &block, tree_hex);
            break;
        case LOG_P:
        case LOG_p: {
            size_t p;

            for (p = 0; p < parent_count; p++) {
                char parent_hex[41];

                if (p > 0)
                    log_buf_add(&block, " ", 1);
                hex_of(parents + 20 * p, parent_hex);
                if (seg->field == LOG_P)
                    log_buf_add(&block, parent_hex, 40);
                else
                    log_short_add(out, &block, parent_hex);
            }
            break;
        }
        case LOG_s:
            if (subject != NULL)
                log_buf_add(&block, subject, strlen(subject));
            break;
        case LOG_b:
            if (tail_body != NULL)
                log_buf_add(&block, tail_body, strlen(tail_body));
            break;
        case LOG_B:
            if (contents != NULL)
                log_buf_add(&block, contents, strlen(contents));
            break;
        case LOG_an:
        case LOG_ae:
        case LOG_cn:
        case LOG_ce: {
            const unsigned char *name = NULL;
            const unsigned char *email = NULL;
            size_t name_len = 0;
            size_t email_len = 0;

            ident_parts(body, len,
                        seg->field == LOG_an || seg->field == LOG_ae
                            ? "author" : "committer",
                        &name, &name_len, &email, &email_len);
            if (seg->field == LOG_an || seg->field == LOG_cn) {
                if (name != NULL)
                    log_buf_add(&block, name, name_len);
            } else if (email != NULL) {
                log_buf_add(&block, email, email_len);
            }
            break;
        }
        case LOG_at:
        case LOG_ct: {
            int has = 0;
            int64_t when = -1;
            int64_t offset = 0;
            int off_set = 0;
            int length;

            ident_fill(body, len,
                       seg->field == LOG_at ? "author" : "committer", &has,
                       &when, &offset, &off_set);
            if (!has)
                break;
            length = snprintf(text, sizeof(text), "%" PRId64, when);
            log_buf_add(&block, text, (size_t)length);
            break;
        }
        }
    }
    free(contents);
    free(subject);
    free(tail_body);
    if (out->reverse) {
        if (out->block_count == out->block_cap) {
            out->block_cap = out->block_cap > 0 ? out->block_cap * 2 : 16;
            out->blocks = xrealloc(out->blocks,
                                   out->block_cap * sizeof(*out->blocks));
        }
        out->blocks[out->block_count++] = block;
    } else {
        log_print_block(out, &block);
        free(block.data);
    }
    return 1;
}

static void usage_log(void)
{
    fputs("usage: " PROGRAM " log [-N|-n <n>|--max-count=<n>] [--no-merges] "
          "[--merges] [--max-parents=<n>] [--min-parents=<n>] [--reverse] "
          "[--date-order] --format=<format> [<revision>...]\n", stderr);
}

/* Незнакомый аргумент log: git 2.53.0 отвечает 128 и этой строкой (проба
 * r12) — не так, как rev-list (там 129 и «unknown option»). */
static void MG_NORETURN log_bad_argument(const char *arg)
{
    fprintf(stderr, "fatal: unrecognized argument: %s\n", arg);
    exit(128);
}

/* minigit log [-N|-n <n>|--max-count=<n>] [--no-merges] [--merges]
 *            [--max-parents=<n>] [--min-parents=<n>] [--reverse] [--date-order]
 *            --format=<format> [<revision>...] */
static int cmd_log(int argc, char **argv)
{
    int end_opts = 0;
    int have_paths = 0;
    int reverse = 0;
    int tformat = 1;
    int have_format = 0;
    int i;
    int nrevs = 0;
    char **revs;
    unsigned char *starts;
    unsigned char *excludes;
    size_t start_count = 0;
    size_t excl_count = 0;
    int64_t max_count = -1;
    struct log_format format;
    struct walk_filter filter;
    struct log_out out;
    struct lazy_refs lazy;
    struct store store;
    const char *dir = refs_root();   /* у .git — общий каталог репозитория */

    memset(&format, 0, sizeof(format));
    memset(&filter, 0, sizeof(filter));
    filter.max_parents = -1;
    filter.min_parents = -1;
    revs = xmalloc(sizeof(char *) * (size_t)(argc + 1));
    for (i = 0; i < argc; i++) {
        char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (end_opts) {
            /* Путь после «--» отбирал бы коммиты по путям — этого у драйвера
             * нет; молча отдать всю историю нельзя (ниже отказ 129). */
            have_paths = 1;
            continue;
        }
        {
            const char *value = NULL;
            const char *number = NULL;

            if (strcmp(arg, "--reverse") == 0) {
                reverse = 1;
                continue;
            }
            if (strcmp(arg, "--date-order") == 0) {
                /* Пробы o1/o2: порядок git по умолчанию и есть --date-order
                 * (очередь по времени коммитера) — сворачивать нечего. */
                continue;
            }
            if (strcmp(arg, "--no-merges") == 0) {
                /* У git это то же самое число, что --max-parents=1, и
                 * побеждает последняя опция (пробы minigit-16_probe4). */
                filter.max_parents = 1;
                continue;
            }
            if (strcmp(arg, "--merges") == 0) {
                filter.min_parents = 2;
                continue;
            }
            if (option_match(arg, "--max-parents", &value)) {
                int ok = 1;

                if (value == NULL && ++i >= argc) {
                    fputs("error: option `max-parents' requires a value\n",
                          stderr);
                    usage_log();
                    return 129;
                }
                number = value != NULL ? value : argv[i];
                filter.max_parents = (int64_t)option_number(number, &ok);
                if (!ok) {
                    fprintf(stderr, "fatal: '%s': not an integer\n", number);
                    return 128;
                }
                continue;
            }
            if (option_match(arg, "--min-parents", &value)) {
                int ok = 1;

                if (value == NULL && ++i >= argc) {
                    fputs("error: option `min-parents' requires a value\n",
                          stderr);
                    usage_log();
                    return 129;
                }
                number = value != NULL ? value : argv[i];
                filter.min_parents = (int64_t)option_number(number, &ok);
                if (!ok) {
                    fprintf(stderr, "fatal: '%s': not an integer\n", number);
                    return 128;
                }
                continue;
            }
            if (option_match(arg, "--max-count", &value)) {
                int ok = 1;

                if (value == NULL && ++i >= argc) {
                    fputs("error: option `max-count' requires a value\n",
                          stderr);
                    usage_log();
                    return 129;
                }
                number = value != NULL ? value : argv[i];
                max_count = (int64_t)option_number(number, &ok);
                if (!ok) {
                    fprintf(stderr, "fatal: '%s': not an integer\n", number);
                    return 128;
                }
                continue;
            }
            if (option_match(arg, "--format", &value)) {
                if (value == NULL) {
                    /* Проба y1: «--format» без «=» git пропускает молча, и
                     * следующий аргумент становится ревизией. */
                    continue;
                }
                log_format_free(&format);
                log_format_parse(&format, value);
                have_format = 1;
                tformat = 1;
                continue;
            }
            if (option_match(arg, "--pretty", &value)) {
                if (value == NULL)
                    unsupported("--pretty without a value",
                                "the default pretty formats (medium/short/"
                                "full/raw) are not implemented; pass "
                                "--format=<fmt>");
                if (strncmp(value, "tformat:", 8) == 0) {
                    log_format_free(&format);
                    log_format_parse(&format, value + 8);
                    tformat = 1;
                } else if (strncmp(value, "format:", 7) == 0) {
                    log_format_free(&format);
                    log_format_parse(&format, value + 7);
                    tformat = 0;
                } else {
                    unsupported("--pretty=<name>",
                                "only --pretty=format:<fmt> and "
                                "--pretty=tformat:<fmt> are implemented; "
                                "gitsignals passes --format=<fmt>");
                }
                have_format = 1;
                continue;
            }
            if (strncmp(arg, "-n", 2) == 0) {
                int ok = 1;

                number = arg + 2;
                if (*number == '\0') {
                    if (++i >= argc) {
                        fputs("error: option `n' requires a value\n", stderr);
                        usage_log();
                        return 129;
                    }
                    number = argv[i];
                }
                max_count = (int64_t)option_number(number, &ok);
                if (!ok) {
                    fprintf(stderr, "fatal: '%s': not an integer\n", number);
                    return 128;
                }
                continue;
            }
            if (arg[0] == '-' && arg[1] >= '0' && arg[1] <= '9') {
                int ok = 1;

                max_count = (int64_t)option_number(arg + 1, &ok);
                if (!ok) {
                    fprintf(stderr, "fatal: '%s': not an integer\n", arg + 1);
                    return 128;
                }
                continue;
            }
            if (strcmp(arg, "--oneline") == 0
                || strcmp(arg, "--graph") == 0
                || strcmp(arg, "-p") == 0
                || strcmp(arg, "--patch") == 0
                || strcmp(arg, "--stat") == 0
                || strcmp(arg, "--all") == 0
                || strcmp(arg, "--follow") == 0)
                unsupported(arg, "not implemented: gitsignals asks only for "
                                 "--format, -N/--max-count, --no-merges, "
                                 "--max-parents/--min-parents, --reverse and "
                                 "--date-order");
            if (option_match(arg, "--date", &value))
                unsupported("--date=<what>",
                            "date display is needed only by the default pretty "
                            "formats, which are not implemented");
            if (arg[0] == '-' && arg[1] != '\0')
                log_bad_argument(arg);
        }
        revs[nrevs++] = arg;
    }
    if (have_paths)
        unsupported("pathspec after '--'",
                    "history filtering by paths is not implemented; "
                    "gitsignals passes no paths to log");
    if (nrevs == 0)
        revs[nrevs++] = "HEAD";     /* как git log без ревизий (r15) */
    objects_open(&store, dir);
    lazy_reset(&lazy, dir);
    starts = xmalloc((size_t)nrevs * 20);
    excludes = xmalloc((size_t)nrevs * 20);
    for (i = 0; i < nrevs; i++)
        walk_add_rev(&store, &lazy, dir, revs[i], starts, &start_count,
                     excludes, &excl_count);
    /* «--format» без «=» git пропускает молча (проба y1), поэтому отказ на
     * отсутствие формата идёт ПОСЛЕ разбора ревизий: «log --format %s HEAD»
     * у git падает на ревизии «%s», а не на формате. */
    if (!have_format)
        unsupported("log without --format",
                    "the default pretty format is not implemented; pass "
                    "--format=<fmt> (gitsignals always does)");
    memset(&out, 0, sizeof(out));
    out.store = &store;
    out.format = &format;
    out.tformat = tformat;
    out.reverse = reverse;
    walk_history(&store, starts, start_count, excludes, excl_count, &filter,
                 max_count, log_emit, &out);
    if (out.reverse) {
        size_t k = out.block_count;

        out.missing_newline = 0;
        while (k > 0) {
            k--;
            log_print_block(&out, &out.blocks[k]);
            free(out.blocks[k].data);
        }
        free(out.blocks);
    }
    if (fflush(stdout) != 0)
        fatal("write error: %s", strerror(errno));
    free(starts);
    free(excludes);
    free(revs);
    log_format_free(&format);
    lazy_release(&lazy);
    close(store.idx_fd);
    close(store.bin_fd);
    return 0;
}

/* ---------------------------------------------------------- merge-base --
 *
 * gitsignals зовёт ровно одну форму — «merge-base --is-ancestor <a> <b>»
 * (6 вызовов, строки 4300-4573 gitsignals.sh): код 0, если a — предок b или
 * равен ему, 1 — если нет; stdout и stderr пусты (пробы m1-m9). Обход —
 * ядром: hist_seen, hist_pq_push/hist_pq_pop, commit_next_parent_s, тела через
 * odb_get_hashed; системный git не зовётся.
 *
 * Отказы сняты с git 2.53.0 дословно:
 *   * неразрешимая ревизия — «fatal: Not a valid object name <arg>», 128
 *     (m10-m12, x1, x2);
 *   * блоб или дерево вместо коммита — «error: object <sha> is a blob, not a
 *     commit» и «fatal: Not a valid commit name <arg>», 128 (m13, m14, x4, x5);
 *   * больше двух ревизий — «fatal: --is-ancestor takes exactly two commits»,
 *     128 (m17); меньше двух — usage и 129 (m16);
 *   * незнакомый флаг — «error: unknown option `имя'» и usage, 129 (m19).
 *
 * Срез 28 закрыл названный пробел: обычная форма «merge-base <a> <b>»
 * (строка 4338 gitsignals) и --all/-a работают на обоих бэкендах — правила
 * см. в блоке «общий предок» выше. Что осталось отказом 129 с причиной:
 * --octopus, --independent, --fork-point и октопус-форма (три ревизии и
 * больше) — в gitsignals их нет.
 */

/* Лучшие общие предки: метки обхода, как PARENT1/PARENT2/STALE у git
 * (commit-reach.c, paint_down_to_common). Метки хранятся в своей таблице:
 * у hist_seen метка одна на ключ, а обходу merge-base нужно три. */
#define MB_ONE    0x01u     /* достижим от первого аргумента */
#define MB_TWO    0x02u     /* достижим от второго */
#define MB_STALE  0x04u     /* найденный предок: в список уже отдан */

/* Таблица «SHA -> байт меток»: открытая адресация, линейное пробирование. */
struct mb_table {
    unsigned char *keys;    /* по 20 байт на гнездо */
    unsigned char *marks;   /* по байту меток */
    unsigned char *used;    /* по байту: 0 — гнездо свободно */
    size_t slots;           /* степень двойки */
    size_t count;
};

/* Гнездо ключа: младшие биты произведения по байтам SHA. */
static size_t mb_hash(const unsigned char sha[20], size_t slots)
{
    uint64_t hash = 0;
    size_t i;

    for (i = 0; i < 20; i++)
        hash = hash * 1000003u + sha[i];
    return (size_t)(hash & (uint64_t)(slots - 1));
}

static void mb_table_alloc(struct mb_table *table, size_t slots)
{
    table->keys = xmalloc(slots * 20);
    table->marks = xmalloc(slots);
    table->used = xmalloc(slots);
    memset(table->keys, 0, slots * 20);
    memset(table->marks, 0, slots);
    memset(table->used, 0, slots);
    table->slots = slots;
}

/* Перестроение таблицы вдвое: ключи переезжают, метки — с ними. */
static void mb_table_grow(struct mb_table *table)
{
    struct mb_table grown;
    size_t i;

    memset(&grown, 0, sizeof(grown));
    grown.count = table->count;
    mb_table_alloc(&grown, table->slots * 2);
    for (i = 0; i < table->slots; i++) {
        size_t slot;

        if (table->used[i] == 0)
            continue;
        slot = mb_hash(table->keys + 20 * i, grown.slots);
        while (grown.used[slot] != 0)
            slot = (slot + 1) & (grown.slots - 1);
        memcpy(grown.keys + 20 * slot, table->keys + 20 * i, 20);
        grown.marks[slot] = table->marks[i];
        grown.used[slot] = 1;
    }
    free(table->keys);
    free(table->marks);
    free(table->used);
    *table = grown;
}

static void mb_table_begin(struct mb_table *table)
{
    memset(table, 0, sizeof(*table));
    mb_table_alloc(table, 64);
}

static void mb_table_free(struct mb_table *table)
{
    free(table->keys);
    free(table->marks);
    free(table->used);
    memset(table, 0, sizeof(*table));
}

/* Метки коммита: гнездо заводится при первом обращении. Указатель годен
 * до следующего вызова mb_marks (таблица может переехать). */
static unsigned char *mb_marks(struct mb_table *table,
                               const unsigned char sha[20])
{
    size_t slot;

    if (table->count * 2 >= table->slots)
        mb_table_grow(table);
    slot = mb_hash(sha, table->slots);
    while (table->used[slot] != 0) {
        if (memcmp(table->keys + 20 * slot, sha, 20) == 0)
            return table->marks + slot;
        slot = (slot + 1) & (table->slots - 1);
    }
    memcpy(table->keys + 20 * slot, sha, 20);
    table->marks[slot] = 0;
    table->used[slot] = 1;
    table->count++;
    return table->marks + slot;
}

/* Лёгкий старт обхода merge-base: у revlist_begin таблицы hist_seen строятся
 * по числу объектов, а это на свободном .git стоит переписи всего каталога
 * objects (замер: 10,7 мс против 1,7 мс у упакованного на ответе расстояния
 * 1). Обходу merge-base эти таблицы не нужны — метки он держит в своей
 * таблице, — поэтому здесь заводится только очередь с буферами. */
static void mb_list_begin(struct revlist *list, struct store *store,
                          uint64_t cap)
{
    memset(list, 0, sizeof(*list));
    list->store = store;
    list->queue_cap = cap;
    list->queue = xmalloc((size_t)(16 + 28 * cap));
    memset(list->queue, 0, 16);
    *(uint64_t *)(void *)list->queue = cap;
}

/* Очередь обхода: у revlist вместимость — число строк индекса, а paint
 * ставит коммит в очередь ПОВТОРНО, когда у него прибавляются метки, поэтому
 * здесь очередь своя и удваивается по мере надобности. */
static void mb_queue_reserve(struct revlist *list, uint64_t cap)
{
    uint64_t have = *(const uint64_t *)(const void *)list->queue;

    if (cap <= have)
        return;
    list->queue = xrealloc(list->queue, (size_t)(16 + 28 * cap));
    *(uint64_t *)(void *)list->queue = cap;
    list->queue_cap = cap;
}

static void mb_push(struct revlist *list, int64_t when,
                    const unsigned char sha[20])
{
    hist_pq_push_request request;

    if (*(const uint64_t *)(const void *)(list->queue + 8) + 1
        > *(const uint64_t *)(const void *)list->queue) {
        uint64_t cap = *(const uint64_t *)(const void *)list->queue;

        mb_queue_reserve(list, cap * 2);
    }
    memset(&request, 0, sizeof(request));
    request.queue = (uint64_t)(uintptr_t)list->queue;
    request.time = (uint64_t)when;
    memcpy(request.sha, sha, 20);
    if (hist_pq_push(&request) != 1)
        fatal("merge-base queue overflow");
}

/* Постановка коммита в очередь с его временем коммитера (его читает ядро:
 * commit_committer_time). */
static void mb_push_commit(struct revlist *list, const unsigned char sha[20])
{
    char hex[41];
    uint64_t len;
    long when;

    hex_of(sha, hex);
    len = revlist_body(list, hex);
    when = commit_committer_time(list->buf, len);
    mb_push(list, when < 0 ? 0 : (int64_t)when, sha);
}

/* Список лучших предков в порядке строк: время коммитера плюс 20 байт SHA. */
struct mb_bases {
    unsigned char *sha;
    int64_t *when;
    size_t count;
    size_t cap;
};

/* Вставка по дате — как commit_list_insert_by_date у git: новый встаёт после
 * всех предков с ТЕМ ЖЕ временем, то есть равные по дате сохраняют порядок
 * находки (проба probe2 C). */
static void mb_base_add(struct mb_bases *bases, const unsigned char sha[20],
                        int64_t when)
{
    size_t at;

    if (bases->count == bases->cap) {
        bases->cap = bases->cap > 0 ? bases->cap * 2 : 4;
        bases->sha = xrealloc(bases->sha, bases->cap * 20);
        bases->when = xrealloc(bases->when,
                               bases->cap * sizeof(*bases->when));
    }
    at = bases->count;
    while (at > 0 && bases->when[at - 1] < when)
        at--;
    if (at < bases->count) {
        memmove(bases->sha + 20 * (at + 1), bases->sha + 20 * at,
                20 * (bases->count - at));
        memmove(bases->when + at + 1, bases->when + at,
                sizeof(*bases->when) * (bases->count - at));
    }
    memcpy(bases->sha + 20 * at, sha, 20);
    bases->when[at] = when;
    bases->count++;
}

/* Достижим ли target от start (сам start считается): лёгкий обход той же
 * очередью ядра и своей таблицей меток — БЕЗ таблиц hist_seen, которые у
 * свободного .git тянут перепись всего каталога objects (замер: 10,7 мс
 * против 1,7 мс на ответе merge-base). Нужен только отбрасыванию лишних баз. */
static int mb_reaches(struct store *store, const unsigned char target[20],
                      const unsigned char start[20])
{
    struct revlist list;
    struct mb_table table;
    int found = 0;

    if (memcmp(target, start, 20) == 0)
        return 1;
    mb_list_begin(&list, store, 256);
    mb_table_begin(&table);
    *mb_marks(&table, start) = 1;
    mb_push_commit(&list, start);
    for (;;) {
        unsigned char sha[20];
        char hex[41];
        uint64_t len;
        int64_t when = 0;
        size_t i;

        if (!queue_pop(&list, &when, sha))
            break;
        if (memcmp(sha, target, 20) == 0) {
            found = 1;
            break;
        }
        hex_of(sha, hex);
        len = revlist_body(&list, hex);
        collect_parents(&list, list.buf, len);
        for (i = 0; i < list.parent_count; i++) {
            unsigned char *marks = mb_marks(&table, list.parents + 20 * i);

            if (*marks != 0)
                continue;
            *marks = 1;
            mb_push_commit(&list, list.parents + 20 * i);
        }
    }
    mb_table_free(&table);
    free(list.queue);
    free(list.buf);
    free(list.parents);
    return found;
}

/* Все лучшие общие предки двух коммитов в порядке git. Возвращает их число;
 * 0 — общих предков нет (у git это код 1 и пустой вывод). */
static size_t merge_bases(struct store *store, const unsigned char one[20],
                          const unsigned char two[20],
                          struct mb_bases *bases)
{
    struct revlist list;
    struct mb_table table;
    size_t i;

    memset(bases, 0, sizeof(*bases));
    if (memcmp(one, two, 20) == 0) {
        /* Общий предок коммита с самим собой — он сам (пробы mb4, mb5):
         * без обхода, иначе на большой истории он стоил бы всего достижимого
         * (замер: 53 мс против 1,9 мс у git до этой правки). */
        mb_base_add(bases, one, 0);
        return bases->count;
    }
    mb_list_begin(&list, store, 256);
    mb_table_begin(&table);
    *mb_marks(&table, one) |= MB_ONE;
    *mb_marks(&table, two) |= MB_TWO;
    mb_push_commit(&list, one);
    mb_push_commit(&list, two);
    for (;;) {
        unsigned char sha[20];
        unsigned char *marks;
        unsigned cur;
        int64_t when = 0;
        char hex[41];
        uint64_t len;

        if (!queue_pop(&list, &when, sha))
            break;
        marks = mb_marks(&table, sha);
        cur = (unsigned)(*marks & (MB_ONE | MB_TWO | MB_STALE));
        if ((cur & (MB_ONE | MB_TWO)) == (MB_ONE | MB_TWO)) {
            /* Найденный общий предок: в список (если ещё не там) и ВСЁ —
             * родителей обход не трогает. Так же поступает git: у попавшего
             * в результат ставится STALE и стоит continue, поэтому предок
             * найденного предка лучшим стать не может, а обход на
             * положительном ответе кончается сразу (замеры: 53 мс против
             * 2 мс у git до этой правки). */
            if ((cur & MB_STALE) == 0) {
                *marks |= MB_STALE;
                mb_base_add(bases, sha, when);
            }
            continue;
        }
        hex_of(sha, hex);
        len = revlist_body(&list, hex);
        collect_parents(&list, list.buf, len);
        for (i = 0; i < list.parent_count; i++) {
            unsigned char *parent = list.parents + 20 * i;
            unsigned char *parent_marks = mb_marks(&table, parent);

            if ((*parent_marks & cur) == cur)
                continue;
            *parent_marks |= cur;
            mb_push_commit(&list, parent);
        }
    }
    mb_table_free(&table);
    /* Отбрасывание «лишних» баз: предок другой найденной базы лучшим не
     * является. У git это отдельный шаг после paint_down_to_common
     * (remove_redundant): обход кончается на первой найденной базе и НЕ
     * спускается под неё, поэтому дальний общий предок может попасть в
     * список через другую ветку. Проверка запускается только когда баз
     * больше одной — на обычном ответе (одна база) лишних обходов нет. */
    if (bases->count > 1) {
        size_t keep = 0;
        size_t at;

        for (at = 0; at < bases->count; at++) {
            size_t other;
            int redundant = 0;

            for (other = 0; other < bases->count; other++) {
                if (other == at)
                    continue;
                if (mb_reaches(store, bases->sha + 20 * at,
                               bases->sha + 20 * other)) {
                    redundant = 1;
                    break;
                }
            }
            if (redundant)
                continue;
            if (keep != at) {
                memmove(bases->sha + 20 * keep, bases->sha + 20 * at, 20);
                bases->when[keep] = bases->when[at];
            }
            keep++;
        }
        bases->count = keep;
    }
    free(list.queue);
    free(list.buf);
    free(list.parents);
    return bases->count;
}


static void usage_merge_base(void)
{
    /* Первой строкой остаётся форма --is-ancestor: её текст проверяет стенд
     * 29, а git первым делом упоминает формулы с --all. */
    fputs("usage: " PROGRAM " merge-base --is-ancestor <commit> <commit>\n"
          "   or: " PROGRAM " merge-base [-a|--all] <commit> <commit>\n",
          stderr);
}

/* Слово типа объекта в сообщении git. */
static const char *object_type_word(unsigned type)
{
    switch (type) {
    case OBJ_TREE:
        return "tree";
    case OBJ_BLOB:
        return "blob";
    case OBJ_TAG:
        return "tag";
    case OBJ_COMMIT:
        return "commit";
    }
    return "unknown";
}

/* Аргумент merge-base в коммит: hex — итоговый коммит. Отказы — текстами git
 * (пробы m10-m14, x1-x5), код 128. */
static void merge_base_commit(struct store *store, struct lazy_refs *lazy,
                              const char *dir, const char *arg, char hex[41])
{
    char resolved[41];
    unsigned char *buf = NULL;
    size_t cap = 0;
    unsigned type = 0;
    long got;

    if (!resolve_rev(store, NULL, lazy, dir, arg, resolved)) {
        /* У merge-base отказ проще, чем у log и rev-parse: одна строка
         * «Not a valid object name», без «ambiguous argument» (x1, x2). */
        fprintf(stderr, "fatal: Not a valid object name %s\n", arg);
        exit(128);
    }
    got = resolve_deref(store, resolved, hex, &type, &buf, &cap);
    free(buf);
    if (got <= 0) {
        /* 40 hex git принимает за имя объекта, не проверяя его наличия
         * (в отличие от короткого префикса), и падает уже на коммите:
         * «Not a valid commit name» (проба build/minigit-16_probe3.log). */
        fprintf(stderr, "fatal: Not a valid commit name %s\n", arg);
        exit(128);
    }
    if (type != OBJ_COMMIT) {
        fprintf(stderr, "error: object %s is a %s, not a commit\n", hex,
                object_type_word(type));
        fprintf(stderr, "fatal: Not a valid commit name %s\n", arg);
        exit(128);
    }
}

/* Есть ли target среди start и его предков. Порядок — общий с историей
 * (hist_pq по времени коммитера), поэтому положительный ответ находится сразу;
 * отрицательный требует осмотреть всё достижимое от start: индекса детей и
 * номеров поколений у нас нет, короче честно не выходит (числа — в отчёте). */
static int ancestry_reach(struct store *store, const unsigned char target[20],
                          const unsigned char start[20])
{
    struct revlist list;
    int found = 0;
    size_t i;

    revlist_begin(&list, store);
    {
        char hex[41];
        uint64_t len;
        long when;

        hex_of(start, hex);
        len = revlist_body(&list, hex);
        when = commit_committer_time(list.buf, len);
        seen_call(list.seen, list.seen_bits, start);
        queue_push(&list, when < 0 ? 0 : (int64_t)when, start);
    }
    for (;;) {
        unsigned char sha[20];
        char hex[41];
        uint64_t len;
        int64_t when = 0;

        if (!queue_pop(&list, &when, sha))
            break;
        if (memcmp(sha, target, 20) == 0) {
            found = 1;
            break;
        }
        hex_of(sha, hex);
        len = revlist_body(&list, hex);
        collect_parents(&list, list.buf, len);
        for (i = 0; i < list.parent_count; i++) {
            const unsigned char *parent = list.parents + 20 * i;
            char parent_hex[41];
            uint64_t parent_len;
            long parent_when;

            if (seen_call(list.seen, list.seen_bits, parent) != 0)
                continue;
            hex_of(parent, parent_hex);
            parent_len = revlist_body(&list, parent_hex);
            parent_when = commit_committer_time(list.buf, parent_len);
            queue_push(&list, parent_when < 0 ? 0 : (int64_t)parent_when,
                       parent);
        }
    }
    free(list.seen);
    free(list.excl_table);
    free(list.excl);
    free(list.stack);
    free(list.queue);
    free(list.buf);
    free(list.parents);
    return found;
}

/* minigit merge-base [--all|-a] <commit> <commit>
 *                    | merge-base --is-ancestor <commit> <commit> */
static int cmd_merge_base(int argc, char **argv)
{
    int is_ancestor = 0;
    int show_all = 0;
    int end_opts = 0;
    int count = 0;
    int i;
    size_t found = 0;
    size_t k;
    const char *first = NULL;
    const char *second = NULL;
    char one[41];
    char two[41];
    unsigned char bin_one[20];
    unsigned char bin_two[20];
    struct mb_bases bases;
    struct lazy_refs lazy;
    struct store store;
    const char *dir = refs_root();   /* у .git — общий каталог репозитория */

    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--is-ancestor") == 0) {
            is_ancestor = 1;
            continue;
        }
        if (!end_opts && (strcmp(arg, "--all") == 0
                          || strcmp(arg, "-a") == 0)) {
            show_all = 1;
            continue;
        }
        if (!end_opts && (strcmp(arg, "--octopus") == 0
                          || strcmp(arg, "--independent") == 0
                          || strcmp(arg, "--fork-point") == 0))
            unsupported(arg, "gitsignals asks only for the common ancestor "
                             "of two commits and for --is-ancestor; this "
                             "merge-base form is not implemented");
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            unknown_flag(arg);
            usage_merge_base();
            return 129;
        }
        if (count == 0)
            first = arg;
        else if (count == 1)
            second = arg;
        count++;
    }
    /* Проба mb36: --all и --is-ancestor вместе git не принимает. */
    if (is_ancestor && show_all) {
        fputs("fatal: options '--is-ancestor' and '--all' cannot be used "
              "together\n", stderr);
        return 128;
    }
    if (count < 2) {
        usage_merge_base();
        return 129;
    }
    if (is_ancestor && count > 2) {
        fputs("fatal: --is-ancestor takes exactly two commits\n", stderr);
        return 128;
    }
    if (!is_ancestor && count > 2)
        unsupported("merge-base of more than two revisions (octopus form)",
                    "gitsignals asks for the common ancestor of exactly two "
                    "commits");
    objects_open(&store, dir);
    lazy_reset(&lazy, dir);
    /* Оба аргумента проверяются по порядку и текстами git (mb18-mb25). */
    merge_base_commit(&store, &lazy, dir, first, one);
    merge_base_commit(&store, &lazy, dir, second, two);
    if (sha_hex_to_bin(one, bin_one) != 1)
        fatal("sha_hex_to_bin failed");
    if (sha_hex_to_bin(two, bin_two) != 1)
        fatal("sha_hex_to_bin failed");
    if (is_ancestor) {
        i = ancestry_reach(&store, bin_one, bin_two);
        lazy_release(&lazy);
        close(store.idx_fd);
        close(store.bin_fd);
        return i ? 0 : 1;
    }
    found = merge_bases(&store, bin_one, bin_two, &bases);
    /* Без --all печатается ПЕРВАЯ база списка, как у git (gb_1). */
    for (k = 0; k < found; k++) {
        char hex[41];

        if (!show_all && k > 0)
            break;
        hex_of(bases.sha + 20 * k, hex);
        printf("%s\n", hex);
    }
    free(bases.sha);
    free(bases.when);
    if (fflush(stdout) != 0)
        fatal("write error: %s", strerror(errno));
    lazy_release(&lazy);
    close(store.idx_fd);
    close(store.bin_fd);
    return found > 0 ? 0 : 1;   /* общих предков нет — у git код 1 */
}

/* ---------------------------------------------------- show -s (срез 28) --
 *
 * gitsignals зовёт ровно одну форму — "git show -s --format=%ct <oid>"
 * (sync_ts, строка 4135): время коммиттера одной строкой. Правила git 2.53.0
 * сняты пробами build/minigit-17_probe{,3}.log:
 *   * коммит печатается форматом --format с '\n' ТЕРМИНАТОРОМ — тот же
 *     разбор формата и та же печать блока, что у log (sh1, sh12, sh20, sh22);
 *   * annotated тег печатает СНАЧАЛА шапку тега ("tag <имя>", "Tagger: <имя>
 *     <почта>", пустая строка, сообщение), а ЗАТЕМ цель: коммит — форматом,
 *     дерево — «tree <аргумент>» и имена, блоб — содержимым (sh5, sh7, sh8;
 *     точные байты — probe3);
 *   * блоб печатается содержимым, дерево — «tree <аргумент>», пустая строка и
 *     имена записей (каталог с «/» на конце); формат к ним НЕ применяется
 *     (sh9, sh10, sh24);
 *   * --format=%ct без ревизии — HEAD (sh11); несколько ревизий — блок на
 *     каждую (sh13), одинаковые цели печатаются один раз (probe3);
 *   * -s/--no-patch/--quiet отменяют патч (sh16, sh23);
 *   * неразрешимая ревизия — «fatal: ambiguous argument …», три строки, 128
 *     (sh17); отсутствующий 40 hex — «fatal: bad object …», 128 (sh18);
 *   * незнакомая опция — «fatal: unrecognized argument: --bogus», 128 (sh25).
 *
 * Не поддержано — отказ 129 с причиной: show БЕЗ -s/--no-patch (патч, diff,
 * статистика) и show БЕЗ --format (формат git по умолчанию): в gitsignals нет
 * ни того, ни другого — там всегда "show -s --format=%ct".
 */


/* Строка «tagger <имя> <почта> <время> <пояс>» в «Tagger: <имя> <почта>» —
 * как печатает git show (probe3: имя без хвостовых пробелов, почта в
 * угловых скобках). */
static void show_tagger_line(const unsigned char *value, size_t len)
{
    const unsigned char *lt = memchr(value, '<', len);
    const unsigned char *gt = NULL;
    size_t name_len;

    fputs("Tagger: ", stdout);
    if (lt == NULL) {
        fwrite(value, 1, len, stdout);
        fputc('\n', stdout);
        return;
    }
    gt = memchr(lt + 1, '>', len - (size_t)(lt + 1 - value));
    name_len = (size_t)(lt - value);
    while (name_len > 0 && value[name_len - 1] == ' ')
        name_len--;
    fwrite(value, 1, name_len, stdout);
    fputc(' ', stdout);
    if (gt != NULL)
        fwrite(lt, 1, (size_t)(gt - lt) + 1, stdout);
    fputc('\n', stdout);
}

/* Шапка annotated тега: строки заголовка, пустая строка и сообщение как есть. */
static void show_tag_header(const unsigned char *body, uint64_t len)
{
    size_t line = 0;
    int have = 0;

    while (line < len) {
        size_t end = line;

        while (end < len && body[end] != '\n')
            end++;
        if (end == line) {
            fputc('\n', stdout);
            if (len > end + 1)
                fwrite(body + end + 1, 1, (size_t)(len - end - 1), stdout);
            return;
        }
        if (end - line > 4 && memcmp(body + line, "tag ", 4) == 0) {
            fputs("tag ", stdout);
            fwrite(body + line + 4, 1, end - line - 4, stdout);
            fputc('\n', stdout);
            have = 1;
        } else if (end - line > 7
                   && memcmp(body + line, "tagger ", 7) == 0) {
            show_tagger_line(body + line + 7, end - line - 7);
            have = 1;
        }
        line = end + 1;
    }
    if (have)
        fputc('\n', stdout);
}

/* Дерево так, как его печатает git show: «tree <аргумент>», пустая строка и
 * имена записей (каталог — с «/» на конце); режимов и SHA нет (probe3).
 * blank_line — лишняя пустая строка ПЕРЕД «tree»: у тега на дерево она есть,
 * у дерева-аргумента её нет (probe3, sh7 против sh10). */
static void show_tree_listing(struct store *store, const char *name,
                              const char *hex, int blank_line)
{
    struct kernel_idx_entry idx;
    tree_next_entry_s_request request;
    struct kernel_tree_entry entry;
    unsigned char *buf = NULL;
    size_t cap = 0;
    uint64_t cursor = 0;
    uint64_t len;

    if (blank_line)
        fputc('\n', stdout);
    printf("tree %s\n\n", name);
    store_lookup(store, hex, &idx);
    if (idx.found != 1 || idx.type != OBJ_TREE) {
        free(buf);
        return;
    }
    len = store_body(store, hex, idx.size, &buf, &cap);
    request.body = (uint64_t)(uintptr_t)buf;
    request.len = len;
    request.cursor = (uint64_t)(uintptr_t)&cursor;
    request.out = (uint64_t)(uintptr_t)&entry;
    for (;;) {
        long rc = tree_next_entry_s(&request);

        if (rc == 0)
            break;
        if (rc < 0)
            fatal("tree object is malformed");
        if (fwrite((const void *)(uintptr_t)entry.name, 1,
                   (size_t)entry.name_len, stdout)
            != (size_t)entry.name_len)
            fatal("write error: %s", strerror(errno));
        if ((entry.mode & 0170000u) == 0040000u)
            fputc('/', stdout);
        fputc('\n', stdout);
    }
    free(buf);
}

/* Показ одного аргумента show: тег — шапкой и дальше целью, коммит — блоком
 * формата, дерево и блоб — своим видом (см. шапку среза выше). */
static void show_one(struct store *store, const char *arg, const char *start,
                     struct log_out *out)
{
    char hex[41];
    struct kernel_idx_entry entry;
    int tagged = 0;

    snprintf(hex, sizeof(hex), "%s", start);
    for (;;) {
        store_lookup(store, hex, &entry);
        if (entry.found != 1) {
            fprintf(stderr, "fatal: bad object %s\n", arg);
            exit(128);
        }
        if (entry.type != OBJ_TAG)
            break;
        {
            unsigned char *body = NULL;
            size_t cap = 0;
            uint64_t len = store_body(store, hex, entry.size, &body, &cap);
            unsigned char sha[20];
            uint64_t target_type = 0;
            tag_target_s_request request;

            show_tag_header(body, len);
            memset(&request, 0, sizeof(request));
            request.body = (uint64_t)(uintptr_t)body;
            request.len = len;
            request.sha = (uint64_t)(uintptr_t)sha;
            request.type_out = (uint64_t)(uintptr_t)&target_type;
            if (tag_target_s(&request) != 1) {
                free(body);
                fprintf(stderr, "fatal: bad object %s\n", arg);
                exit(128);
            }
            free(body);
            hex_of(sha, hex);
            tagged = 1;
        }
    }
    switch (entry.type) {
    case OBJ_COMMIT: {
        unsigned char *body = NULL;
        size_t cap = 0;
        uint64_t len = store_body(store, hex, entry.size, &body, &cap);
        unsigned char parents[20 * 32];
        size_t parent_count = 0;
        char parent_hex[41];

        while (parent_count < 32
               && commit_parent_n(store, hex,
                                  (unsigned long)parent_count + 1,
                                  parent_hex)) {
            if (sha_hex_to_bin(parent_hex,
                               parents + 20 * parent_count) != 1)
                break;
            parent_count++;
        }
        log_emit(out, hex, body, len, parents, parent_count);
        free(body);
        break;
    }
    case OBJ_TREE:
        show_tree_listing(store, arg, hex, tagged);
        break;
    case OBJ_BLOB: {
        unsigned char *body = NULL;
        size_t cap = 0;
        uint64_t len = store_body(store, hex, entry.size, &body, &cap);

        if (len > 0 && fwrite(body, 1, (size_t)len, stdout) != (size_t)len)
            fatal("write error: %s", strerror(errno));
        free(body);
        break;
    }
    default:
        fatal("'%s': object is not a commit, tree or blob", hex);
    }
}

/* minigit show [-s|--no-patch] [--pretty=format:]<--format=> [<rev>...] */
static int cmd_show(int argc, char **argv)
{
    int end_opts = 0;
    int have_paths = 0;
    int no_patch = 0;
    int have_format = 0;
    int tformat = 1;
    int i;
    int nrevs = 0;
    char **revs;
    char **hexes;
    struct log_format format;
    struct log_out out;
    struct lazy_refs lazy;
    struct store store;
    unsigned char *seen = NULL;
    size_t seen_count = 0;
    const char *dir = refs_root();

    memset(&format, 0, sizeof(format));
    revs = xmalloc(sizeof(char *) * (size_t)(argc + 1));
    for (i = 0; i < argc; i++) {
        char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (end_opts) {
            /* Путь после «--» отбирал бы коммиты по путям — этого у драйвера
             * нет; молча отдать все ревизии нельзя (у git «show -s
             * --format=%ct HEAD -- f.txt» печатает ПУСТО, проба
             * minigit-17_probe_extra.sh), поэтому отказ 129. */
            have_paths = 1;
            continue;
        }
        {
            const char *value = NULL;

            if (strcmp(arg, "-s") == 0 || strcmp(arg, "--no-patch") == 0
                || strcmp(arg, "--quiet") == 0) {
                no_patch = 1;
                continue;
            }
            if (option_match(arg, "--format", &value)) {
                if (value == NULL)
                    continue;
                log_format_free(&format);
                log_format_parse(&format, value);
                have_format = 1;
                tformat = 1;
                continue;
            }
            if (option_match(arg, "--pretty", &value)) {
                if (value == NULL)
                    unsupported("--pretty without a value",
                                "the default pretty formats are not "
                                "implemented; pass --format=<fmt>");
                if (strncmp(value, "tformat:", 8) == 0) {
                    log_format_free(&format);
                    log_format_parse(&format, value + 8);
                    tformat = 1;
                } else if (strncmp(value, "format:", 7) == 0) {
                    log_format_free(&format);
                    log_format_parse(&format, value + 7);
                    tformat = 0;
                } else {
                    unsupported("--pretty=<name>",
                                "only --pretty=format:<fmt> and "
                                "--pretty=tformat:<fmt> are implemented; "
                                "gitsignals passes --format=<fmt>");
                }
                have_format = 1;
                continue;
            }
            if (strcmp(arg, "-p") == 0 || strcmp(arg, "-u") == 0
                || strcmp(arg, "--patch") == 0
                || strcmp(arg, "--stat") == 0
                || strcmp(arg, "--name-only") == 0
                || strcmp(arg, "--oneline") == 0
                || strcmp(arg, "--graph") == 0)
                unsupported(arg, "patch and stat output is not implemented; "
                                 "gitsignals asks for -s --format=%ct");
            if (arg[0] == '-' && arg[1] != '\0')
                log_bad_argument(arg);
        }
        revs[nrevs++] = arg;
    }
    if (have_paths)
        unsupported("pathspec after '--'",
                    "history filtering by paths is not implemented; "
                    "gitsignals passes no paths to show");
    if (nrevs == 0)
        revs[nrevs++] = "HEAD";     /* как git show без ревизий (sh11) */
    objects_open(&store, dir);
    lazy_reset(&lazy, dir);
    hexes = xmalloc(sizeof(char *) * (size_t)nrevs);
    for (i = 0; i < nrevs; i++) {
        hexes[i] = xmalloc(41);
        if (!resolve_rev(&store, NULL, &lazy, dir, revs[i], hexes[i]))
            revision_bad(&store, revs[i]);
    }
    /* Отказы идут ПОСЛЕ разбора ревизий: у git дурная ревизия важнее (sh17). */
    if (!have_format)
        unsupported("show without --format",
                    "the default pretty format is not implemented; pass "
                    "--format=<fmt> (gitsignals uses -s --format=%ct)");
    if (!no_patch)
        unsupported("show without -s/--no-patch",
                    "patch and stat output is not implemented; gitsignals "
                    "uses -s --format=%ct");
    memset(&out, 0, sizeof(out));
    out.store = &store;
    out.format = &format;
    out.tformat = tformat;
    for (i = 0; i < nrevs; i++) {
        unsigned char *buf = NULL;
        size_t cap = 0;
        unsigned type = 0;
        char final[41];
        size_t j;
        int already = 0;

        unsigned char bin[20];

        if (resolve_deref(&store, hexes[i], final, &type, &buf, &cap) <= 0)
            goto bad;
        free(buf);
        (void)type;
        /* Сравнение — по ИТОГОВОМУ объекту: у git «show ta HEAD», где тег
         * указывает на HEAD, печатает одну цель (probe3). */
        if (sha_hex_to_bin(final, bin) != 1) {
            fprintf(stderr, "fatal: bad object %s\n", hexes[i]);
            exit(128);
        }
        for (j = 0; j < seen_count; j++) {
            if (memcmp(seen + 20 * j, bin, 20) == 0) {
                already = 1;
                break;
            }
        }
        if (!already) {
            seen = xrealloc(seen, 20 * (seen_count + 1));
            memcpy(seen + 20 * seen_count, bin, 20);
            seen_count++;
            show_one(&store, revs[i], hexes[i], &out);
        }
        free(hexes[i]);
        continue;
bad:
        free(buf);
        fprintf(stderr, "fatal: bad object %s\n", hexes[i]);
        exit(128);
    }
    if (fflush(stdout) != 0)
        fatal("write error: %s", strerror(errno));
    free(seen);
    free(hexes);
    free(revs);
    log_format_free(&format);
    lazy_release(&lazy);
    close(store.idx_fd);
    close(store.bin_fd);
    return 0;
}

/* ---------------------------------------------------- ls-tree -l (срез 28)
 *
 * gitsignals зовёт "git ls-tree -l <oid>" один раз (строка 4266) и разбирает
 * строки как «режим тип sha размер ИМЯ». Правила git 2.53.0 сняты пробами
 * build/minigit-17_probe{,3}.log:
 *   * формат строки — "%06o %s %s\t<имя>\n"; с -l между SHA и именем
 *     добавляется размер, ВЫРОВНЕННЫЙ ПО ПРАВОМУ КРАЮ в поле ширины 7:
 *     у блоба это размер объекта, у дерева и подмодуля (gitlink 160000) —
 *     дефис (lt2, lt5; байты — lt25/probe3);
 *   * порядок записей — порядок дерева (git его же и печатает);
 *   * коммит и annotated тег разыменовываются до дерева (lt3, lt11, lt13);
 *   * блоб и тег на блоб — «fatal: not a tree object», 128 (lt10, lt12);
 *     отсутствующий объект — тем же текстом (lt21);
 *   * неразрешимое имя — «fatal: Not a valid object name <аргумент>», 128
 *     (lt20); без аргумента — 129 и usage (lt6).
 *
 * Не поддержано — отказ 129 с причиной: пути после <tree-ish> (у git это
 * путь-шаблон: точное имя, «каталог/» с содержимым, полные пути — probe3) и
 * опции -r/-d/-t/-z/--name-only/--name-status/--object-only/--full-name/
 * --full-tree/--abbrev/--format — в gitsignals их нет.
 */

static void usage_ls_tree(void)
{
    fputs("usage: " PROGRAM " ls-tree [-l|--long] <tree-ish>\n", stderr);
}

/* Дерево по имени: коммит и тег разыменовываются до дерева, прочее — не
 * дерево (текст и код git). */
static void ls_tree_object(struct store *store, char hex[41],
                           struct kernel_idx_entry *entry)
{
    for (;;) {
        unsigned char *body = NULL;
        size_t cap = 0;
        uint64_t len;

        store_lookup(store, hex, entry);
        if (entry->found != 1) {
            fputs("fatal: not a tree object\n", stderr);
            exit(128);
        }
        if (entry->type == OBJ_COMMIT) {
            unsigned char bin[20];

            len = store_body(store, hex, entry->size, &body, &cap);
            if (commit_tree_sha(body, len, bin) != 1) {
                free(body);
                fputs("fatal: not a tree object\n", stderr);
                exit(128);
            }
            free(body);
            hex_of(bin, hex);
            continue;
        }
        if (entry->type == OBJ_TAG) {
            unsigned char sha[20];
            uint64_t target_type = 0;
            tag_target_s_request request;

            len = store_body(store, hex, entry->size, &body, &cap);
            memset(&request, 0, sizeof(request));
            request.body = (uint64_t)(uintptr_t)body;
            request.len = len;
            request.sha = (uint64_t)(uintptr_t)sha;
            request.type_out = (uint64_t)(uintptr_t)&target_type;
            if (tag_target_s(&request) != 1) {
                free(body);
                fputs("fatal: not a tree object\n", stderr);
                exit(128);
            }
            free(body);
            hex_of(sha, hex);
            continue;
        }
        break;
    }
    if (entry->type != OBJ_TREE) {
        fputs("fatal: not a tree object\n", stderr);
        exit(128);
    }
}

/* minigit ls-tree [-l|--long] <tree-ish> */
static int cmd_ls_tree(int argc, char **argv)
{
    int long_format = 0;
    int end_opts = 0;
    int i;
    int nargs = 0;
    const char *treeish = NULL;
    char hex[41];
    struct kernel_idx_entry entry;
    struct lazy_refs lazy;
    struct store store;
    const char *dir = refs_root();
    unsigned char *buf = NULL;
    size_t cap = 0;
    uint64_t len;

    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && (strcmp(arg, "-l") == 0
                          || strcmp(arg, "--long") == 0)) {
            long_format = 1;
            continue;
        }
        if (!end_opts && (strcmp(arg, "-r") == 0 || strcmp(arg, "-d") == 0
                          || strcmp(arg, "-t") == 0 || strcmp(arg, "-z") == 0
                          || strcmp(arg, "--name-only") == 0
                          || strcmp(arg, "--name-status") == 0
                          || strcmp(arg, "--object-only") == 0
                          || strcmp(arg, "--full-name") == 0
                          || strcmp(arg, "--full-tree") == 0
                          || strcmp(arg, "--abbrev") == 0
                          || strncmp(arg, "--format", 8) == 0))
            unsupported(arg, "gitsignals asks only for ls-tree -l <tree-ish>; "
                             "other ls-tree options are not implemented");
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            unknown_flag(arg);
            usage_ls_tree();
            return 129;
        }
        if (nargs == 0)
            treeish = arg;
        nargs++;
    }
    if (nargs == 0) {
        usage_ls_tree();
        return 129;
    }
    if (nargs > 1)
        unsupported("ls-tree <tree-ish> <path>...",
                    "pathspec filtering is not implemented; gitsignals "
                    "passes no paths");
    objects_open(&store, dir);
    lazy_reset(&lazy, dir);
    if (!resolve_rev(&store, NULL, &lazy, dir, treeish, hex)) {
        fprintf(stderr, "fatal: Not a valid object name %s\n", treeish);
        exit(128);
    }
    ls_tree_object(&store, hex, &entry);
    len = store_body(&store, hex, entry.size, &buf, &cap);
    {
        tree_next_entry_s_request request;
        struct kernel_tree_entry item;
        uint64_t cursor = 0;

        request.body = (uint64_t)(uintptr_t)buf;
        request.len = len;
        request.cursor = (uint64_t)(uintptr_t)&cursor;
        request.out = (uint64_t)(uintptr_t)&item;
        for (;;) {
            char oid[41];
            long rc = tree_next_entry_s(&request);

            if (rc == 0)
                break;
            if (rc < 0)
                fatal("tree object is malformed");
            oid[40] = '\0';
            if (sha_bin_to_hex((const void *)(uintptr_t)item.sha, oid) != 1)
                fatal("sha_bin_to_hex failed");
            if (long_format) {
                char size_text[32];

                if (strcmp(tree_mode_type(item.mode), "blob") != 0) {
                    /* У дерева и подмодуля размера нет — дефис (lt2). */
                    snprintf(size_text, sizeof(size_text), "-");
                } else {
                    struct kernel_idx_entry blob;

                    store_lookup(&store, oid, &blob);
                    if (blob.found == 1)
                        snprintf(size_text, sizeof(size_text),
                                 "%" PRIu64, blob.size);
                    else
                        snprintf(size_text, sizeof(size_text), "-");
                }
                printf("%06o %s %s %7s\t", (unsigned int)item.mode,
                       tree_mode_type(item.mode), oid, size_text);
            } else {
                printf("%06o %s %s\t", (unsigned int)item.mode,
                       tree_mode_type(item.mode), oid);
            }
            if (fwrite((const void *)(uintptr_t)item.name, 1,
                       (size_t)item.name_len, stdout)
                != (size_t)item.name_len)
                fatal("write error: %s", strerror(errno));
            fputc('\n', stdout);
        }
    }
    free(buf);
    if (fflush(stdout) != 0)
        fatal("write error: %s", strerror(errno));
    lazy_release(&lazy);
    close(store.idx_fd);
    close(store.bin_fd);
    return 0;
}

/* ------------------------------------------------- update-ref (срез 18) ----
 *
 * gitsignals зовёт запись ссылок 13 раз: "update-ref <ref> <new>",
 * "update-ref <ref> <new> <old>" (сверка старого значения), "update-ref -d
 * <ref>" и "update-ref --stdin" со строками update/create/delete.
 *
 * Чтение ссылок не меняется: свободный файл refs/<имя> > packed-refs >
 * refs.list (refs_load и lazy_find). Запись оставляет хранилище
 * самосогласованным:
 *   update/create — свободный файл "<40 hex>\n" (временный в корне
 *     хранилища и rename), строка refs.list заменяется, а если её нет —
 *     дописывается;
 *     packed-refs НЕ переписывается: у него приоритет ниже свободного файла,
 *     прежнее значение остаётся в нём мёртвым грузом до pack-refs — так же
 *     поступает git (проба M1: обновление упакованной ветки даёт свободный
 *     файл, packed-refs не меняется);
 *   delete (и новое значение из 40 нулей) — снимается свободный файл, строка
 *     refs.list и запись packed-refs вместе со следующей строкой "^<sha>"
 *     (peeled) — как у git (проба M3).
 *
 * --stdin — одна транзакция: сначала разбор ВСЕХ строк (синтаксис, имена,
 * значения, повторы), затем проверка всех изменений без записи, затем запись;
 * при любой ошибке не пишется ничего (пробы N13, N14, N16, AH).
 *
 * Символические ссылки разворачиваются: "update-ref HEAD <sha>" меняет ветку,
 * а файл HEAD не трогает (проба H1), "-d HEAD" удаляет цель (проба P1).
 * "--no-deref" — честный отказ (129): записывать sha прямо в HEAD у мини-гита
 * незачем, gitsignals символических ссылок в update-ref не зовёт.
 *
 * Ритуал записи проще, чем у git, и это отличие названо: нет lock-файла
 * refs/<имя>.lock (git берёт его на время записи), нет reflog (git создаёт и
 * дописывает .git/logs/refs/...), нет fsync. Атомарность для читателя даёт
 * rename временного файла: видно либо прежнее тело, либо новое.
 */

static void usage_update_ref(void)
{
    fputs("usage: " PROGRAM " update-ref <refname> <new-oid> [<old-oid>]\n"
          "   or: " PROGRAM " update-ref -d <refname> [<old-oid>]\n"
          "   or: " PROGRAM " update-ref --stdin\n", stderr);
}

/* Полный текст git 2.53.0 (проба build/s31probe_s.log: `git update-ref -h` —
 * 638 байт в STDOUT, код 129). Этим блоком git отвечает и на `-z` без
 * --stdin, и на незнакомый флаг (пробы E8, F22). */
static void usage_update_ref_full(FILE *out)
{
    fputs("usage: " PROGRAM " update-ref [<options>] -d <refname>"
          " [<old-oid>]\n"
          "   or: " PROGRAM " update-ref [<options>]    <refname> <new-oid>"
          " [<old-oid>]\n"
          "   or: " PROGRAM " update-ref [<options>] --stdin [-z]"
          " [--batch-updates]\n"
          "\n"
          "    -m <reason>           reason of the update\n"
          "    -d                    delete the reference\n"
          "    --no-deref            update <refname> not the one it points"
          " to\n"
          "    --deref               opposite of --no-deref\n"
          "    -z                    stdin has NUL-terminated arguments\n"
          "    --[no-]stdin          read updates from stdin\n"
          "    --[no-]create-reflog  create a reflog\n"
          "    -0, --[no-]batch-updates\n"
          "                          batch reference updates\n"
          "\n", out);
}

/* Форма вызова: у трёх форм разная обёртка текста отказа (пробы C2, E5, N7):
 * одной командой update — "fatal: update_ref failed for ref '…': <деталь>"
 * и код 128, одной командой -d — "error: <деталь>" и код 1, --stdin —
 * "fatal: <деталь>" и код 128. */
enum {
    REF_CTX_UPDATE,             /* update-ref <ref> <new> [<old>] */
    REF_CTX_DELETE,             /* update-ref -d <ref> [<old>]    */
    REF_CTX_STDIN,              /* update-ref --stdin             */
    /* Своего текста-обёртки нет: «fatal: » и всё (так печатает pack-refs,
     * когда не удался лок packed-refs, проба Q4). */
    REF_CTX_PLAIN
};

/* Вид изменения в транзакции. */
enum {
    REF_VERB_UPDATE,
    REF_VERB_CREATE,
    REF_VERB_DELETE
};

/* Одно изменение ссылки: строка --stdin или единственная форма одной
 * командой. target — имя после разворота символических ссылок, по нему идёт
 * и проверка, и запись. */
struct ref_change {
    int verb;
    char *name;                 /* имя, как передано */
    char *target;               /* имя-цель (после разворота "ref: …") */
    int has_new;
    char new_hex[41];
    int has_old;
    char old_hex[41];
};

/* name == NULL — у отказа нет ссылки в приставке: так печатает git, когда не
 * удался лок packed-refs (проба N4, N5: «fatal: Unable to create …»). */
static void ref_fail(int ctx, const char *name, const char *fmt, ...)
{
    va_list ap;

    if (ctx == REF_CTX_UPDATE && name != NULL)
        fprintf(stderr, "fatal: update_ref failed for ref '%s': ", name);
    else if (ctx == REF_CTX_DELETE)
        fputs("error: ", stderr);
    else
        fputs("fatal: ", stderr);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}
/* Накопитель байтов для переписывания refs.list и packed-refs целиком. */
struct bytebuf {
    unsigned char *data;
    size_t len;
    size_t cap;
};

static void bytebuf_add(struct bytebuf *buf, const void *data, size_t len)
{
    if (buf->len + len > buf->cap) {
        size_t want = buf->cap > 0 ? buf->cap : 256;

        while (want < buf->len + len)
            want *= 2;
        buf->data = xrealloc(buf->data, want);
        buf->cap = want;
    }
    if (len > 0)
        memcpy(buf->data + buf->len, data, len);
    buf->len += len;
}

/* Каталоги под путь файла (refs/heads/topic/x и подобные). */
static void mkdir_parents(const char *path)
{
    char *copy = xstrdup(path);
    char *slash = strrchr(copy, '/');

    if (slash != NULL && slash != copy) {
        *slash = '\0';
        mkdir_p(copy);
    }
    free(copy);
}

/* Записать файл через временный и rename: читатель видит либо прежнее тело,
 * либо новое, недописанного — никогда. Временный лежит в КОРНЕ хранилища:
 * каталог refs/ временными файлами не засоряется (иначе читатель на миг
 * увидел бы «refs/heads/x.<временный>» как ссылку, а брошенный после сбоя
 * файл так и остался бы лишней ссылкой), а rename в пределах дерева
 * хранилища — та же файловая система. */
static unsigned long write_seq;

static void write_atomic(const char *dir, const char *path, const void *data,
                         size_t len)
{
    char *tmp = xmalloc(strlen(dir) + 48);
    size_t done = 0;
    int fd;

    sprintf(tmp, "%s/.mgtmp.%ld.%lu", dir, (long)getpid(), ++write_seq);
    mkdir_parents(path);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        fatal("cannot create '%s': %s", tmp, strerror(errno));
    while (done < len) {
        ssize_t n = write(fd, (const char *)data + done, len - done);

        if (n < 0) {
            int saved = errno;

            if (saved == EINTR)
                continue;
            close(fd);
            fatal("cannot write '%s': %s", tmp, strerror(saved));
        }
        done += (size_t)n;
    }
    if (close(fd) != 0)
        fatal("cannot write '%s': %s", tmp, strerror(errno));
    if (rename(tmp, path) != 0) {
        int saved = errno;

        free(tmp);
        fatal("cannot rename '%s': %s", path, strerror(saved));
    }
    free(tmp);
}

/* ==================== срез 30: ссылки в настоящем .git ====================
 *
 * Правила git 2.53.0 сняты пробами build/minigit-19_probe_{a..f}.{sh,log}.
 * Запись ссылки в .git — свободный файл refs/<имя> с телом «<40 hex>\n»
 * (41 байт, проба A), каталоги 0777&~umask, файл 0666&~umask (проба M6).
 * Атомарность — как у git: лок-файл «<имя>.lock» через O_CREAT|O_EXCL и
 * rename поверх; чужой лок отменяет команду (пробы J, L6, M1).
 *
 * Тексты отказов git дословно:
 *   * чужой лок — «cannot lock ref '<имя>': Unable to create '<путь>.lock':
 *     File exists.» и ПЯТЬ строк совета (проба F, od -c: точка после
 *     текста errno, пустая строка перед советом); путь в отказе
 *     АБСОЛЮТНЫЙ;
 *   * путь занят непустым каталогом — «cannot lock ref '<имя>':
 *     '<имя>/<первый>' exists; cannot create '<имя>'»; занят
 *     файлом-родителем — «'<родитель>' exists; cannot create '<имя>'»
 *     (M2, M3); ПУСТОЙ каталог git снимает и пишет файл (N1);
 *   * битый свободный файл — «cannot lock ref '<имя>': unable to resolve
 *     reference '<имя>': reference broken» (M4, N2, N3);
 *   * packed-refs пишется через «packed-refs.lock» и rename; занят —
 *     «Unable to create '<путь>': File exists.» и тот же совет: у
 *     pack-refs код 128 (Q4), у update-ref обёртка своя — «error:» у -d
 *     (N5), «fatal:» у --stdin (N4).
 * Лок-файлы при отказе транзакции снимаются (L6, P5, M1). reflog мини-гит
 * НЕ пишет (решение владельца): проба L1 — git читает ссылки, for-each-ref,
 * rev-parse, log и fsck --strict работают без .git/logs вовсе, а pack-refs
 * упаковывает написанное без reflog (L2).
 */

static void rmdir_empty_parents(const char *dir, const char *name);

/* Хвост отказа на занятый лок-файл — дословно git 2.53.0 (проба F, od -c):
 * точка после текста errno, пустая строка перед советом, пять строк совета. */
#define GIT_LOCK_ADVICE \
    "\n\nAnother git process seems to be running in this repository, e.g.\n" \
    "an editor opened by 'git commit'. Please make sure all processes\n" \
    "are terminated then try again. If it still fails, a git process\n" \
    "may have crashed in this repository earlier:\n" \
    "remove the file manually to continue."

/* Каталог ссылок .git в абсолютном виде: так git печатает пути в отказах
 * («Unable to create '/tmp/….git/refs/heads/x.lock'»). Свернуто текстом —
 * как absolute_path у git: без разворота символических ссылок, «.» и «..»
 * вычёркиваются. Считается один раз на процесс. */
static char *git_refs_base;

static char *path_absolute(const char *path)
{
    char *joined;
    char *copy;
    char **parts;
    char *cursor;
    char *out;
    size_t count = 0;
    size_t len = 0;
    size_t joined_len = 0;
    size_t i;

    if (path[0] == '/') {
        joined = xstrdup(path);
    } else {
        char cwd[PATH_MAX];

        if (getcwd(cwd, sizeof(cwd)) == NULL)
            return xstrdup(path);
        joined = xmalloc(strlen(cwd) + strlen(path) + 2);
        sprintf(joined, "%s/%s", cwd, path);
    }
    copy = xstrdup(joined);
    free(joined);
    /* Длина берётся ДО разбора: разбор заменяет '/' на NUL, и strlen(copy)
     * после него — длина только первого слагаемого (на этом ловилась порча
     * кучи). */
    joined_len = strlen(copy) + 2;
    parts = xmalloc((joined_len + 1) * sizeof(*parts));
    cursor = copy;
    while (*cursor != '\0') {
        char *start;

        while (*cursor == '/')
            cursor++;
        if (*cursor == '\0')
            break;
        start = cursor;
        while (*cursor != '\0' && *cursor != '/')
            cursor++;
        if (*cursor != '\0')
            *cursor++ = '\0';
        if (strcmp(start, ".") == 0)
            continue;
        if (strcmp(start, "..") == 0) {
            if (count > 0)
                count--;
            continue;
        }
        parts[count++] = start;
    }
    out = xmalloc(joined_len);
    for (i = 0; i < count; i++) {
        size_t part_len = strlen(parts[i]);

        out[len++] = '/';
        memcpy(out + len, parts[i], part_len);
        len += part_len;
    }
    if (len == 0)
        out[len++] = '/';
    out[len] = '\0';
    free(parts);
    free(copy);
    return out;
}

static const char *git_refs_abs(void)
{
    if (git_refs_base == NULL)
        git_refs_base = path_absolute(refs_root());
    return git_refs_base;
}

/* Отказ на неудачное создание лок-файла (errno ещё жив у вызывающего).
 * with_ref — у лока ссылки git добавляет «cannot lock ref '<имя>': »,
 * у лока packed-refs такой приставки нет. */
static void git_lock_failed(int ctx, const char *name, const char *path,
                            int with_ref)
{
    if (with_ref)
        ref_fail(ctx, name, "cannot lock ref '%s': Unable to create '%s': "
                 "%s.%s", name, path, strerror(errno), GIT_LOCK_ADVICE);
    else
        ref_fail(ctx, NULL, "Unable to create '%s': %s.%s", path,
                 strerror(errno), GIT_LOCK_ADVICE);
}

/* Первое имя внутри каталога (без «.» и «..») — его git называет в отказе
 * на путь ссылки, занятый каталогом (проба M3). NULL — каталог пуст. */
static char *dir_first_entry(const char *path)
{
    DIR *handle = opendir(path);
    struct dirent *item;
    char *found = NULL;

    if (handle == NULL)
        return NULL;
    while ((item = readdir(handle)) != NULL) {
        if (strcmp(item->d_name, ".") == 0 || strcmp(item->d_name, "..") == 0)
            continue;
        found = xstrdup(item->d_name);
        break;
    }
    closedir(handle);
    return found;
}

/* Путь относительно текущего каталога — так git печатает лок-файл, который не
 * удалось создать (проба K1: «unable to create lock file
 * .git/refs/heads/f1/b.lock; non-directory in the way»). Вне текущего каталога
 * остаётся абсолютный путь. */
static char *path_relative_to_cwd(const char *path)
{
    char cwd[PATH_MAX];
    size_t len;

    if (getcwd(cwd, sizeof(cwd)) == NULL)
        return xstrdup(path);
    len = strlen(cwd);
    if (strncmp(path, cwd, len) != 0 || path[len] != '/')
        return xstrdup(path);
    return xstrdup(path + len + 1);
}

/* Файл на месте каталога имени — ГОДНАЯ ссылка? Тогда git говорит «'<п>'
 * exists; cannot create '<имя>'»; мусорный файл ссылкой не считается, и отказ
 * приходит с уровня файловой системы (пробы K1, K2). */
static int loose_ref_valid_at(const char *path)
{
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    long kind;
    unsigned char bin[20];
    const char *target = NULL;
    size_t target_len = 0;

    if (content == NULL)
        return 0;
    kind = parse_loose_ref(content, len, bin, &target, &target_len);
    free(content);
    return kind == 1 || (kind == 2 && target != NULL);
}

/* Каталоги и проверки D/F перед локом ссылки: у git лок-файл создаётся через
 * mkdir -p каталогов ссылки, поэтому файл на месте каталога и непустой
 * каталог на месте ссылки отменяют команду, а ПУСТОЙ каталог снимается.
 * 0 — путь готов, -1 — отказ напечатан. */
static int git_path_prepare(const char *dir, const char *name, int ctx,
                            const char *shown)
{
    size_t name_len = strlen(name);
    size_t i;
    size_t need;
    struct stat st;
    char *path;

    for (i = 1; i < name_len; i++) {
        char *prefix;

        if (name[i] != '/')
            continue;
        prefix = xmalloc(i + 1);
        memcpy(prefix, name, i);
        prefix[i] = '\0';
        path = join_path(dir, prefix);
        if (lstat(path, &st) == 0 && !S_ISDIR(st.st_mode)) {
            if (loose_ref_valid_at(path)) {
                ref_fail(ctx, shown, "cannot lock ref '%s': '%s' exists; "
                         "cannot create '%s'", shown, prefix, name);
            } else {
                char *lock_abs;
                char *lock_rel;

                need = strlen(git_refs_abs()) + strlen(name) + 8;
                lock_abs = xmalloc(need);
                sprintf(lock_abs, "%s/%s.lock", git_refs_abs(), name);
                lock_rel = path_relative_to_cwd(lock_abs);
                ref_fail(ctx, shown, "cannot lock ref '%s': unable to create "
                         "lock file %s; non-directory in the way", shown,
                         lock_rel);
                free(lock_rel);
                free(lock_abs);
            }
            free(path);
            free(prefix);
            return -1;
        }
        free(path);
        free(prefix);
    }
    path = join_path(dir, name);
    if (lstat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        char *first = dir_first_entry(path);

        if (first != NULL) {
            ref_fail(ctx, shown, "cannot lock ref '%s': '%s/%s' exists; "
                     "cannot create '%s'", shown, name, first, name);
            free(first);
            free(path);
            return -1;
        }
        rmdir(path);    /* пустой каталог git снимает (проба N1) */
    }
    free(path);
    return 0;
}

/* Взятый лок ссылки. ref_path/lock_path — абсолютные: по ним идёт rename
 * поверх ссылки, и в тексте отказа стоит тот же путь, что у git. */
struct ref_lock {
    char *ref_path;
    char *lock_path;
    int fd;
};

static void ref_lock_init(struct ref_lock *lock)
{
    memset(lock, 0, sizeof(*lock));
    lock->fd = -1;
}

/* Взять лок ссылки: каталоги, проверки D/F, O_CREAT|O_EXCL. 0 — взят,
 * -1 — отказ напечатан (чужая команда держит лок, путь занят и т.п.). */
static int ref_lock_take(const char *dir, const char *name, int ctx,
                         const char *shown, struct ref_lock *lock)
{
    char *path;
    size_t need;
    int fd;

    ref_lock_init(lock);
    if (git_path_prepare(dir, name, ctx, shown) != 0)
        return -1;
    path = join_path(dir, name);
    mkdir_parents(path);
    free(path);
    need = strlen(git_refs_abs()) + strlen(name) + 16;
    lock->ref_path = xmalloc(need);
    lock->lock_path = xmalloc(need);
    sprintf(lock->ref_path, "%s/%s", git_refs_abs(), name);
    sprintf(lock->lock_path, "%s/%s.lock", git_refs_abs(), name);
    fd = open(lock->lock_path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) {
        git_lock_failed(ctx, shown, lock->lock_path, 1);
        free(lock->ref_path);
        free(lock->lock_path);
        lock->ref_path = NULL;
        lock->lock_path = NULL;
        return -1;
    }
    lock->fd = fd;
    return 0;
}

/* Отпустить лок: файл снимается (при записи его уже забрал rename).
 * Опустевшие каталоги убираются — git делает так же после удаления ссылки
 * и после отката транзакции (пробы M5, M9). */
static void ref_lock_drop(const char *dir, const char *name,
                          struct ref_lock *lock)
{
    char *path;
    struct stat st;

    if (lock->fd >= 0) {
        close(lock->fd);
        lock->fd = -1;
    }
    if (lock->lock_path != NULL) {
        unlink(lock->lock_path);
        free(lock->lock_path);
        lock->lock_path = NULL;
    }
    free(lock->ref_path);
    lock->ref_path = NULL;
    path = join_path(dir, name);
    if (lstat(path, &st) != 0)
        rmdir_empty_parents(dir, name);
    free(path);
}

/* Записать ссылку из лока: тело «<40 hex>\n» и rename поверх — для читателя
 * состояние меняется одной операцией, как у git. Лок этим исчерпан. */
static void ref_lock_write(struct ref_lock *lock, const char hex[41])
{
    char body[41];
    size_t done = 0;

    memcpy(body, hex, 40);
    body[40] = '\n';
    while (done < sizeof(body)) {
        ssize_t n = write(lock->fd, body + done, sizeof(body) - done);

        if (n < 0) {
            int saved = errno;

            if (saved == EINTR)
                continue;
            close(lock->fd);
            lock->fd = -1;
            unlink(lock->lock_path);
            fatal("cannot write '%s': %s", lock->lock_path, strerror(saved));
        }
        done += (size_t)n;
    }
    if (close(lock->fd) != 0) {
        int saved = errno;

        lock->fd = -1;
        unlink(lock->lock_path);
        fatal("cannot write '%s': %s", lock->lock_path, strerror(saved));
    }
    lock->fd = -1;
    if (rename(lock->lock_path, lock->ref_path) != 0) {
        int saved = errno;

        unlink(lock->lock_path);
        fatal("cannot rename '%s': %s", lock->ref_path, strerror(saved));
    }
    free(lock->lock_path);
    lock->lock_path = NULL;
}

/* Лок packed-refs: у git файл переписывается через packed-refs.lock и rename,
 * и занятый лок отменяет ВСЮ транзакцию update-ref --stdin (проба N4) и всю
 * упаковку (Q4). */
static struct {
    char *path;
    int fd;
} packed_lock_held = { NULL, -1 };

static int packed_lock_take(int ctx)
{
    int fd;

    packed_lock_held.path = xmalloc(strlen(git_refs_abs()) + 24);
    sprintf(packed_lock_held.path, "%s/packed-refs.lock", git_refs_abs());
    fd = open(packed_lock_held.path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) {
        git_lock_failed(ctx, NULL, packed_lock_held.path, 0);
        free(packed_lock_held.path);
        packed_lock_held.path = NULL;
        return -1;
    }
    packed_lock_held.fd = fd;
    return 0;
}

/* Снять лок packed-refs, если он ещё у нас: при записи его забрал rename. */
static void packed_lock_drop(void)
{
    if (packed_lock_held.fd >= 0) {
        close(packed_lock_held.fd);
        packed_lock_held.fd = -1;
    }
    if (packed_lock_held.path != NULL) {
        unlink(packed_lock_held.path);
        free(packed_lock_held.path);
        packed_lock_held.path = NULL;
    }
}

/* Записать packed-refs: у .git — через удержанный лок и rename (тексты
 * отказа git), у своего хранилища — прежний write_atomic. Код выхода при
 * отказе лока — как у команды: 1 у «-d», 128 у прочих. */
static void packed_write(const char *dir, const void *data, size_t len,
                         int ctx)
{
    char *path = join_path(dir, "packed-refs");
    char *target;
    size_t done = 0;

    if (backend != BACKEND_GIT) {
        write_atomic(dir, path, data, len);
        free(path);
        return;
    }
    if (packed_lock_held.fd < 0 && packed_lock_take(ctx) != 0) {
        free(path);
        exit(ctx == REF_CTX_DELETE ? 1 : 128);
    }
    target = xmalloc(strlen(git_refs_abs()) + 24);
    sprintf(target, "%s/packed-refs", git_refs_abs());
    while (done < len) {
        ssize_t n = write(packed_lock_held.fd, (const char *)data + done,
                          len - done);

        if (n < 0) {
            int saved = errno;

            if (saved == EINTR)
                continue;
            packed_lock_drop();
            fatal("cannot write '%s': %s", target, strerror(saved));
        }
        done += (size_t)n;
    }
    if (close(packed_lock_held.fd) != 0) {
        int saved = errno;

        packed_lock_held.fd = -1;
        packed_lock_drop();
        fatal("cannot write '%s': %s", target, strerror(saved));
    }
    packed_lock_held.fd = -1;
    if (rename(packed_lock_held.path, target) != 0) {
        int saved = errno;

        packed_lock_drop();
        fatal("cannot rename '%s': %s", target, strerror(saved));
    }
    free(packed_lock_held.path);
    packed_lock_held.path = NULL;
    free(target);
    free(path);
}

/* Имя есть в packed-refs? По нему транзакция заранее решает, нужен ли лок
 * packed-refs (N4: занятый лок отменяет транзакцию ДО первых записей). */
static int packed_has(const char *dir, const char *name)
{
    char *path = join_path(dir, "packed-refs");
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    uint64_t cursor = 0;
    size_t name_len = strlen(name);
    int found = 0;

    free(path);
    if (content == NULL)
        return 0;
    for (;;) {
        refs_next_packed_s_request request;
        struct kernel_packed_ref packed;

        request.packed = (uint64_t)(uintptr_t)content;
        request.len = len;
        request.cursor = (uint64_t)(uintptr_t)&cursor;
        request.out = (uint64_t)(uintptr_t)&packed;
        if (refs_next_packed_s(&request) != 1)
            break;
        if ((size_t)packed.name_len == name_len
            && memcmp((const void *)(uintptr_t)packed.name, name,
                      name_len) == 0) {
            found = 1;
            break;
        }
    }
    free(content);
    return found;
}

/* Свободный файл ссылки не разбирается (мусор вместо 40 hex) — у git это
 * «reference broken», и он отказывает ДО сверки значения (M4, N2, N3). */
static int loose_ref_broken(const char *dir, const char *name)
{
    char *path = join_path(dir, name);
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    int broken;

    free(path);
    if (content == NULL)
        return 0;
    if (len == 0) {
        broken = 1;
    } else {
        unsigned char bin[20];
        const char *target = NULL;
        size_t target_len = 0;

        broken = parse_loose_ref(content, len, bin, &target, &target_len) == 0;
    }
    free(content);
    return broken;
}

/* Хранилище объектов для записи ссылок: у .git индекса нет (пустая
 * структура, как в objects_open), у своего — файлы открываются только на
 * чтение: ссылки лежат в них отдельно (refs.list). */
static void store_open_refs(struct store *store, const char *dir)
{
    if (backend == BACKEND_GIT) {
        store_open_writable(store, dir);
        return;
    }
    store_open(store, dir, 0);
}

/* ====================== запись объектов (срез 29) ====================== */

/* Запись объектов — и в НАСТОЯЩИЙ .git, и в своё хранилище. Правила git
 * 2.53.0 сняты пробами build/minigit-18_probe_{a,b,b2,c,d,e,f,g,h}.log.
 *
 * В .git объект лежит свободным файлом objects/<xx>/<38 hex>, тело — zlib-
 * поток от «<тип> <размер>\0» + тело. Сжатие делает ЯДРО: deflate_dyn
 * (выбирает динамический или фиксированный блок по стоимости), SHA-1 —
 * object_sha (считается по НЕсжатому телу, поэтому уровень сжатия git
 * не важен), заголовок — obj_header_encode. Ритуал записи как у git:
 * временный файл в каталоге objects/<xx> и rename поверх готового имени,
 * файл 0444, каталог 0777 с umask (проба A1: mode=444, каталог 775).
 * Существующий объект не перезаписывается — ни свободный, ни упакованный
 * (проба A2: ни inode, ни mtime не меняются; A9: объект из пака свободным
 * файлом не дублируется). refs/ и index не трогаются вовсе. */

static unsigned long obj_tmp_seq;

/* Сжатие тела объекта потоком zlib. Буфер — двойной с запасом: у
 * фиксированного блока худший случай 9 бит на литерал (1,125 длины), у
 * динамического код символа длиннее, поэтому 2*len + 1024 закрывает оба. */
static unsigned char *zlib_pack(const unsigned char *data, uint64_t len,
                                uint64_t *out_len)
{
    uint64_t cap;
    unsigned char *buf;
    long got;

    if (len > (((uint64_t)SIZE_MAX) - 1024) / 2)
        fatal("%llu bytes are too large to compress",
              (unsigned long long)len);
    cap = len * 2 + 1024;
    buf = xmalloc((size_t)cap);
    got = deflate_dyn(data, len, buf);
    if (got <= 0)
        fatal("deflate_dyn failed: %ld", got);
    *out_len = (uint64_t)got;
    return buf;
}

/* «<тип> <размер>\0» + тело — то, что сжимается в файл свободного объекта.
 * Размер в заголовке — 32 бита (ESI у obj_header_encode), поэтому объект
 * длиннее 4 ГиБ отвергается, а не портит заголовок. */
static unsigned char *object_payload(int type, const unsigned char *body,
                                     uint64_t len, uint64_t *out_len)
{
    unsigned char header[32];
    unsigned char *buf;
    long hlen;

    if (len > 0xFFFFFFFFu)
        fatal("object of %llu bytes is too large for a header",
              (unsigned long long)len);
    hlen = obj_header_encode((unsigned)type, (unsigned)len, header);
    if (hlen <= 0)
        fatal("obj_header_encode failed (type %d)", type);
    buf = xmalloc((size_t)hlen + (size_t)len);
    memcpy(buf, header, (size_t)hlen);
    if (len > 0)
        memcpy(buf + hlen, body, (size_t)len);
    *out_len = (uint64_t)hlen + len;
    return buf;
}

/* Каталог objects/<xx>: mkdir 0777, как у git (umask урезает права сам). */
static void git_objects_subdir(const char *path)
{
    if (mkdir(path, 0777) != 0 && errno != EEXIST)
        fatal("cannot create directory '%s': %s", path, strerror(errno));
}

/* Свободный объект в .git: временный файл в objects/<xx> + rename, файл
 * 0444. Любая ошибка снимает временный файл — после прогона их не остаётся
 * (стенд 31 это проверяет). */
static void git_loose_write(int type, const unsigned char *body, uint64_t len,
                            const char *hex)
{
    unsigned char *payload;
    unsigned char *packed;
    uint64_t payload_len = 0;
    uint64_t packed_len = 0;
    char sub[3];
    char *dir_path;
    char *object_path;
    char *tmp_path;
    size_t done = 0;
    int fd;

    payload = object_payload(type, body, len, &payload_len);
    packed = zlib_pack(payload, payload_len, &packed_len);
    free(payload);

    sub[0] = hex[0];
    sub[1] = hex[1];
    sub[2] = '\0';
    dir_path = join_path(git_objects_root(), sub);
    git_objects_subdir(dir_path);
    object_path = join_path(dir_path, hex + 2);
    tmp_path = xmalloc(strlen(dir_path) + 48);
    sprintf(tmp_path, "%s/tmp_obj_%ld_%lu", dir_path, (long)getpid(),
            ++obj_tmp_seq);
    fd = open(tmp_path, O_WRONLY | O_CREAT | O_TRUNC, 0444);
    if (fd < 0) {
        free(tmp_path);
        fatal("cannot create '%s': %s", object_path, strerror(errno));
    }
    while (done < (size_t)packed_len) {
        ssize_t n = write(fd, (const char *)packed + done,
                          (size_t)packed_len - done);

        if (n < 0) {
            int saved = errno;

            if (saved == EINTR)
                continue;
            close(fd);
            unlink(tmp_path);
            fatal("cannot write '%s': %s", tmp_path, strerror(saved));
        }
        done += (size_t)n;
    }
    if (close(fd) != 0) {
        int saved = errno;

        unlink(tmp_path);
        fatal("cannot write '%s': %s", tmp_path, strerror(saved));
    }
    if (rename(tmp_path, object_path) != 0) {
        int saved = errno;

        unlink(tmp_path);
        fatal("cannot rename '%s': %s", object_path, strerror(saved));
    }
    free(tmp_path);
    free(object_path);
    free(dir_path);
    free(packed);
}

/* Объект в СВОЁ хранилище: тело в objects.bin, строка в objects.idx
 * (odb_put пишет тело раньше строки), затем индекс перечитывается —
 * запись редкая, а поиск идёт по таблице. */
static void store_object_put(struct store *store, int type,
                             const unsigned char *body, uint64_t len)
{
    char line[LINE_BUF];
    odb_put_request put;

    put.type = (uint64_t)type;
    put.body = (uint64_t)(uintptr_t)body;
    put.len = len;
    put.cb_bin = (uint64_t)(uintptr_t)write_callback;
    put.ctx = (uint64_t)(uintptr_t)store;
    put.cb_idx = (uint64_t)(uintptr_t)idx_callback;
    put.line = (uint64_t)(uintptr_t)line;
    put.bin_len = 0;        /* смещение решает callback bin */
    if (odb_put(&put) != 1)
        fatal("cannot write object (type %d)", type);
    store_reload_index(store);
}

/* Объект по его SHA: у .git — свободный файл, у своего хранилища — строка
 * индекса. Существующий объект не перезаписывается. */
static void object_write(struct store *store, int type,
                         const unsigned char *body, uint64_t len,
                         const char *hex)
{
    struct kernel_idx_entry entry;

    if (backend == BACKEND_GIT) {
        if (!git_object_exists(hex)) {
            git_loose_write(type, body, len, hex);
            git_object_cache_reset();
        }
        return;
    }
    store_lookup(store, hex, &entry);
    if (entry.found == 1)
        return;
    store_object_put(store, type, body, len);
}

/* SHA-1 объекта (заголовок «<тип> <размер>\0» + тело) — ядром. */
static void object_sha_hex(int type, const unsigned char *body, uint64_t len,
                           char hex[41])
{
    unsigned char digest[20];
    object_sha_request sha;

    sha.type = (uint64_t)type;
    sha.body = (uint64_t)(uintptr_t)body;
    sha.len = len;
    sha.out = (uint64_t)(uintptr_t)digest;
    if (object_sha(&sha) != 1)
        fatal("object_sha failed (type %d)", type);
    if (sha_bin_to_hex(digest, hex) != 1)
        fatal("sha_bin_to_hex failed");
    hex[40] = '\0';
}

/* Хранилище для записи: у .git каталога objects.idx нет — структура
 * инициализируется пустой, как в objects_open, а запись идёт свободными
 * объектами. У своего хранилища оба файла открываются на запись. */
static void store_open_writable(struct store *store, const char *dir)
{
    if (backend != BACKEND_GIT) {
        store_open(store, dir, 1);
        return;
    }
    memset(store, 0, sizeof(*store));
    store->idx_fd = -1;
    store->bin_fd = -1;
    store->idx = xmalloc(1);
    store->idx[0] = '\0';
    store->table = xmalloc(1);
    store->idx_lines = -1;
}

static void store_close(struct store *store)
{
    if (store->idx_fd >= 0)
        close(store->idx_fd);
    if (store->bin_fd >= 0)
        close(store->bin_fd);
    store->idx_fd = -1;
    store->bin_fd = -1;
}

/* ------------------------------------------------------------ mktree ---
 *
 * Вход — строки «<режим> <тип> <sha>\t<имя>» (при -z разделитель NUL).
 * Правила git 2.53.0 (пробы build/minigit-18_probe_b*.log, e, f, h):
 *   * пустой ввод — пустое дерево 4b825dc642cb6eb9a060e54bf8d69288fbee4904;
 *   * записи СОРТИРУЮТСЯ: git mktree даёт один SHA на любом порядке ввода, а
 *     имя каталога сравнивается как имя с добавленным «/» — поэтому «foo.c»
 *     идёт раньше каталога «foo», а файл «aa» раньше каталога «aa»;
 *   * режим печатается в теле восьмеричным БЕЗ ведущих нулей (40000,
 *     100644, 0): у git так же, иначе fsck --strict ругается
 *     zeroPaddedFilemode;
 *   * объекта нет — «entry '<имя>' object <sha> is unavailable», --missing
 *     проверку снимает;
 *   * тип объекта обязан отвечать режиму (040000 — tree, 160000 — commit,
 *     прочее — blob): «entry '<имя>' object type (X) doesn't match mode
 *     type (Y)»;
 *   * битая строка — «input format error: <строка>»; имя с «/» — «path
 *     <имя> contains slash»; неверное слово типа — «invalid object type
 *     \"<слово>\"»; лишние аргументы git молча игнорирует (проба B12).
 * Не поддержано (129): --batch. */

struct mktree_entry {
    char *name;
    size_t name_len;
    uint64_t mode;
    int type;
    char hex[41];
};

/* Порядок записей дерева — base_name_compare git: побайтовое сравнение имён,
 * а при совпадении общего префикса каталог считается именем с «/» на конце. */
static int mktree_entry_cmp(const void *left, const void *right)
{
    const struct mktree_entry *a = (const struct mktree_entry *)left;
    const struct mktree_entry *b = (const struct mktree_entry *)right;
    size_t len = a->name_len < b->name_len ? a->name_len : b->name_len;
    int cmp = memcmp(a->name, b->name, len);
    unsigned char ca;
    unsigned char cb;

    if (cmp != 0)
        return cmp;
    ca = a->name_len > len ? (unsigned char)a->name[len]
                           : (a->mode == 040000 ? (unsigned char)'/' : 0);
    cb = b->name_len > len ? (unsigned char)b->name[len]
                           : (b->mode == 040000 ? (unsigned char)'/' : 0);
    return (int)ca - (int)cb;
}

/* Строка входа в запись. 1 — разобрана, 0 — битая (вызывающий печатает
 * «input format error» с самой строкой). */
static int mktree_parse_line(struct mktree_entry *entry,
                             const unsigned char *line, size_t len)
{
    const unsigned char *p = line;
    const unsigned char *end = line + len;
    const unsigned char *word;
    size_t word_len;
    char type_buf[16];
    char sha_text[41];
    unsigned long mode = 0;
    int digits = 0;
    int type;

    memset(entry, 0, sizeof(*entry));
    while (p < end && (*p == ' ' || *p == '\t'))
        p++;
    /* Режим — 32 бита, как `unsigned int` у git: strtoul плюс приведение
     * МОЛЧА обрезает длинную запись, ошибкой это не считается (проба
     * build/minigit-18_modes2.log: «17777777777» пишется как 037777777777). */
    while (p < end && *p >= '0' && *p <= '7') {
        mode = (mode * 8 + (unsigned long)(*p - '0')) & 0xFFFFFFFFul;
        digits++;
        p++;
    }
    if (digits == 0 || p >= end || *p != ' ')
        return 0;
    p++;
    word = p;
    while (p < end && *p != ' ' && *p != '\t')
        p++;
    word_len = (size_t)(p - word);
    if (word_len == 0 || word_len >= sizeof(type_buf) || p >= end
        || *p != ' ')
        return 0;
    memcpy(type_buf, word, word_len);
    type_buf[word_len] = '\0';
    type = type_code(type_buf);
    if (type == 0) {
        fprintf(stderr, "fatal: invalid object type \"%s\"\n", type_buf);
        exit(128);
    }
    p++;
    if ((size_t)(end - p) < 40)
        return 0;
    memcpy(sha_text, p, 40);
    sha_text[40] = '\0';
    if (!normalize_hex(sha_text, entry->hex))
        return 0;
    p += 40;
    if (p >= end || *p != '\t')
        return 0;
    p++;
    entry->name_len = (size_t)(end - p);
    entry->name = xmalloc(entry->name_len + 1);
    memcpy(entry->name, p, entry->name_len);
    entry->name[entry->name_len] = '\0';
    entry->mode = (uint64_t)mode;
    entry->type = type;
    if (memchr(entry->name, '/', entry->name_len) != NULL) {
        fprintf(stderr, "fatal: path %s contains slash\n", entry->name);
        exit(128);
    }
    return 1;
}

/* Объект записи существует и его тип отвечает режиму (--missing снимает
 * обе проверки). Тексты — git 2.53.0 дословно. */
static void mktree_check_object(struct store *store,
                                const struct mktree_entry *entry,
                                int allow_missing)
{
    const char *want = tree_mode_type(entry->mode);
    struct kernel_idx_entry got;

    if (allow_missing)
        return;
    store_lookup(store, entry->hex, &got);
    if (got.found != 1) {
        fprintf(stderr, "fatal: entry '%s' object %s is unavailable\n",
                entry->name, entry->hex);
        exit(128);
    }
    if (strcmp(type_name(got.type), want) != 0) {
        fprintf(stderr, "fatal: entry '%s' object type (%s) doesn't match "
                        "mode type (%s)\n", entry->name,
                type_name(got.type), want);
        exit(128);
    }
}

/* Тело дерева: «<режим> <тип>\0» + 20 байт SHA + имя, записи по порядку. */
static unsigned char *mktree_body(const struct mktree_entry *items,
                                 size_t count, uint64_t *out_len)
{
    struct bytebuf buf;
    size_t i;

    memset(&buf, 0, sizeof(buf));
    for (i = 0; i < count; i++) {
        unsigned char bin[20];
        char head[32];
        int head_len;

        /* Тело записи — «<режим восьмеричным> <имя>\0<20 байт SHA>»:
         * слова типа в нём НЕТ (тип git выводит из режима), а режим
         * печатается без ведущих нулей (проба h: «100644 a.txt\0…»). */
        head_len = snprintf(head, sizeof(head), "%o ",
                            (unsigned)items[i].mode);
        if (head_len <= 0 || (size_t)head_len >= sizeof(head))
            fatal("tree entry header is too long");
        bytebuf_add(&buf, head, (size_t)head_len);
        bytebuf_add(&buf, items[i].name, items[i].name_len);
        bytebuf_add(&buf, "", 1);
        if (sha_hex_to_bin(items[i].hex, bin) != 1)
            fatal("cannot parse object name %s", items[i].hex);
        bytebuf_add(&buf, bin, sizeof(bin));
    }
    *out_len = (uint64_t)buf.len;
    return buf.data;
}

/* Полный текст git 2.53.0 (`git mktree -h` — 208 байт в STDOUT, код 129;
 * проба build/s31probe_s.log). Выравнивание — по нашему имени программы. */
static void usage_mktree_full(FILE *out)
{
    fputs("usage: " PROGRAM " mktree [-z] [--missing] [--batch]\n"
          "\n"
          "    -z                    input is NUL terminated\n"
          "    --[no-]missing        allow missing objects\n"
          "    --[no-]batch          allow creation of more than one tree\n"
          "\n", out);
}

/* Собрать и записать ОДНО дерево из накопленных записей. В batch-режиме
 * зовётся на каждой пустой строке и в конце, иначе — один раз в конце
 * (срез 31: --batch, долг C-7). Печать — сразу: у git дерево выходит ДО
 * разбора следующей строки (проба C17). */
static void mktree_flush(struct store *store, struct mktree_entry *items,
                         size_t count)
{
    unsigned char *body;
    uint64_t body_len = 0;
    char hex[41];
    size_t i;

    if (count > 1)
        qsort(items, count, sizeof(*items), mktree_entry_cmp);
    body = mktree_body(items, count, &body_len);
    object_sha_hex(OBJ_TREE, body, body_len, hex);
    printf("%s\n", hex);
    object_write(store, OBJ_TREE, body, body_len, hex);
    free(body);
    for (i = 0; i < count; i++)
        free(items[i].name);
}

/* minigit mktree [-z] [--missing] [--batch] */
static int cmd_mktree(int argc, char **argv)
{
    int nul_sep = 0;
    int allow_missing = 0;
    int batch = 0;
    int end_opts = 0;
    int i;
    const char *dir = refs_root();
    unsigned char *input;
    uint64_t input_len = 0;
    uint64_t pos = 0;
    struct mktree_entry *items = NULL;
    size_t count = 0;
    size_t cap = 0;
    struct store store;

    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "-z") == 0) {
            nul_sep = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--missing") == 0) {
            allow_missing = 1;
            continue;
        }
        /* Срез 31: --batch — несколько деревьев на одном вводе, разделитель —
         * пустая строка (при -z — пустой токен). Пустая строка допустима
         * ТОЛЬКО здесь (проба C11). */
        if (!end_opts && strcmp(arg, "--batch") == 0) {
            batch = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--no-batch") == 0) {
            batch = 0;
            continue;
        }
        if (!end_opts && strcmp(arg, "--no-missing") == 0) {
            allow_missing = 0;
            continue;
        }
        if (!end_opts && strcmp(arg, "-h") == 0) {
            usage_mktree_full(stdout);
            return 129;
        }
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            unknown_flag(arg);
            usage_mktree_full(stderr);
            return 129;
        }
        /* Лишние аргументы git молча игнорирует (проба B12). */
    }

    input = read_fd_all(STDIN_FILENO, &input_len);
    if (input == NULL)
        fatal("cannot read standard input: %s", strerror(errno));
    store_open_writable(&store, dir);
    /* Пустой ввод: без --batch — ОДНО пустое дерево (проба C12), с --batch —
     * ничего (C10). */
    if (input_len == 0 && !batch) {
        mktree_flush(&store, items, 0);
        free(items);
        free(input);
        store_close(&store);
        return 0;
    }
    while (pos < input_len) {
        uint64_t start = pos;
        size_t len;
        struct mktree_entry entry;

        while (pos < input_len
               && input[pos] != (nul_sep ? (unsigned char)'\0'
                                         : (unsigned char)'\n'))
            pos++;
        len = (size_t)(pos - start);
        if (pos < input_len)
            pos++;          /* разделитель */
        if (len == 0) {
            if (!batch) {
                fputs("fatal: input format error: (blank line only valid "
                      "in batch mode)\n", stderr);
                exit(128);
            }
            mktree_flush(&store, items, count);
            count = 0;
            continue;
        }
        if (!mktree_parse_line(&entry, input + start, len)) {
            fprintf(stderr, "fatal: input format error: ");
            fwrite(input + start, 1, len, stderr);
            fputc('\n', stderr);
            exit(128);
        }
        mktree_check_object(&store, &entry, allow_missing);
        if (count == cap) {
            cap = cap > 0 ? cap * 2 : 16;
            items = xrealloc(items, cap * sizeof(*items));
        }
        items[count++] = entry;
    }
    /* Хвост без разделителя — последнее дерево. В batch-режиме оно
     * печатается, только если в нём что-то есть: у git пустой хвост после
     * завершающей пустой строки второго дерева не даёт (C8, D6). */
    if (count > 0) {
        mktree_flush(&store, items, count);
        count = 0;
    }
    free(items);
    free(input);
    store_close(&store);
    return 0;
}

/* ------------------------------------------------------- commit-tree ---
 *
 * Формат объекта снят пробами build/minigit-18_probe_{c,d,e,f,g}.log:
 *   «tree <sha>\n», «parent <sha>\n» на каждого родителя в порядке -p,
 *   «author <имя> <адрес> <время> <пояс>\n», «committer …\n», пустая строка
 *   и сообщение;
 *   * автор и коммитер — из GIT_AUTHOR_… и GIT_COMMITTER_… (имя, адрес, дата),
 *     дата по умолчанию — текущее время и местный пояс;
 *   * -m/-F склеиваются абзацами через пустую строку с одним переводом
 *     строки в хвосте («-m x -m ""» даёт «x\n\n»), а сообщение из stdin
 *     берётся КАК ЕСТЬ (проба H2: git его не дополняет);
 *   * повторный родитель отбрасывается с «error: duplicate parent <sha>
 *     ignored» на stderr и кодом 0 — git 2.53 дедуплицирует (D8, E15);
 *   * родитель не коммит — «fatal: <sha> is not a valid 'commit' object»,
 *     дерево не дерево — «fatal: <sha> is not a valid 'tree' object»,
 *     объекта нет — «fatal: <sha> is not a valid object»;
 *   * не ровно одно дерево — «fatal: must give exactly one tree»;
 *   * пустое имя (GIT_AUTHOR_NAME="") — «fatal: empty ident name (for
 *     <адрес>) not allowed».
 * Осознанное расхождение: git берёт автора и коммитера ещё и из конфигурации
 * (user.name/user.email) и из EMAIL; конфигурацию мини-гит не читает, поэтому
 * без переменных окружения он отвечает так же, как git при пустой
 * конфигурации (проба E5): блок «… identity unknown» и «fatal: unable to
 * auto-detect email address». Строка «encoding» не пишется — она появляется
 * только при i18n.commitEncoding (проба E11), а конфигурация не читается. */

struct commit_ident {
    char *name;
    char *email;
    int64_t when;
    long tz;                /* секунды на восток от UTC */
};

/* Сутки от 1970-01-01 по гражданской дате (алгоритм days_from_civil). */
static int64_t days_from_civil(int64_t y, int m, int d)
{
    int64_t era;
    int64_t yoe;
    int64_t doy;
    int64_t doe;

    y -= m <= 2 ? 1 : 0;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = y - era * 400;
    doy = (int64_t)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

/* Местный пояс в секундах на восток для момента when: разница полей
 * местного времени и UTC со сдвигом через сутки (у реальных поясов |пояс|
 * не больше 14 часов, порог 20 часов не путает переход суток). */
static long local_tz_offset(int64_t when)
{
    time_t t = (time_t)when;
    struct tm local = *localtime(&t);
    struct tm utc = *gmtime(&t);
    long diff = (long)((local.tm_hour - utc.tm_hour) * 3600
                       + (local.tm_min - utc.tm_min) * 60
                       + (local.tm_sec - utc.tm_sec));

    if (diff > 20L * 3600)
        diff -= 24L * 3600;
    else if (diff < -20L * 3600)
        diff += 24L * 3600;
    return diff;
}

/* Пояс «+ЧЧММ» / «-ЧЧММ» в секунды на восток. 1 — разобран. */
static int parse_tz(const char *text, size_t len, long *out)
{
    long hours;
    long minutes;
    int sign;
    size_t i;

    if (len != 5)
        return 0;
    if (text[0] == '+')
        sign = 1;
    else if (text[0] == '-')
        sign = -1;
    else
        return 0;
    for (i = 1; i < 5; i++) {
        if (text[i] < '0' || text[i] > '9')
            return 0;
    }
    hours = (long)(text[1] - '0') * 10 + (long)(text[2] - '0');
    minutes = (long)(text[3] - '0') * 10 + (long)(text[4] - '0');
    if (hours > 14 || minutes > 59)
        return 0;
    *out = sign * (hours * 3600 + minutes * 60);
    return 1;
}

/* Ровно n цифр из *pos; *pos сдвигается. 1 — прочитано. */
static int date_digits(const char **pos, int n, int *out)
{
    const char *p = *pos;
    int value = 0;
    int i;

    for (i = 0; i < n; i++) {
        if (p[i] < '0' || p[i] > '9')
            return 0;
        value = value * 10 + (p[i] - '0');
    }
    *pos = p + n;
    *out = value;
    return 1;
}

/* Разбор GIT_*_DATE: «<эпоха>[ <пояс>]», «@<эпоха>[ <пояс>]» и
 * «ГГГГ-ММ-ДД[T ]ЧЧ:ММ:СС[ <пояс>]». Без пояса — местный пояс. 1 —
 * разобрано, 0 — формат не наш (вызывающий печатает «invalid date format»). */
static int parse_date_value(const char *text, int64_t *when, long *tz)
{
    const char *p = text;
    long offset = 0;
    int has_tz = 0;

    if (p[0] == '@')
        p++;
    {
        const char *digits = p;
        int64_t epoch = 0;
        int overflow = 0;

        while (*p >= '0' && *p <= '9') {
            if (epoch > (INT64_MAX - 9) / 10)
                overflow = 1;
            else
                epoch = epoch * 10 + (int64_t)(*p - '0');
            p++;
        }
        /* Число — эпоха только если за ним конец строки или пояс; иначе это
         * начало гражданской даты («2005-04-07T…»), и разбор идёт дальше. */
        if (p > digits && !overflow) {
            if (*p == '\0') {
                *when = epoch;
                *tz = local_tz_offset(epoch);
                return 1;
            }
            if (*p == ' ') {
                if (parse_tz(p + 1, strlen(p + 1), &offset)) {
                    *when = epoch;
                    *tz = offset;
                    return 1;
                }
                return 0;
            }
        }
    }
    {
        const char *q = text;
        int year, month, day, hour, minute, second;
        int64_t days;
        int64_t seconds;

        if (!date_digits(&q, 4, &year) || *q != '-')
            return 0;
        q++;
        if (!date_digits(&q, 2, &month) || *q != '-')
            return 0;
        q++;
        if (!date_digits(&q, 2, &day))
            return 0;
        if (*q != 'T' && *q != ' ')
            return 0;
        q++;
        if (!date_digits(&q, 2, &hour) || *q != ':')
            return 0;
        q++;
        if (!date_digits(&q, 2, &minute) || *q != ':')
            return 0;
        q++;
        if (!date_digits(&q, 2, &second))
            return 0;
        while (*q == ' ')
            q++;
        if (*q != '\0') {
            if (!parse_tz(q, strlen(q), &offset))
                return 0;
            has_tz = 1;
        }
        if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 23
            || minute > 59 || second > 60)
            return 0;
        days = days_from_civil((int64_t)year, month, day);
        seconds = days * 86400 + (int64_t)hour * 3600
                  + (int64_t)minute * 60 + (int64_t)second;
        if (!has_tz)
            offset = local_tz_offset(seconds);
        *when = seconds - offset;
        *tz = offset;
        return 1;
    }
}

/* Пояс в вид «+ЧЧММ». */
static void ident_tz_string(long tz, char out[8])
{
    long abs_tz = tz < 0 ? -tz : tz;
    long hours = abs_tz / 3600;
    long minutes = (abs_tz % 3600) / 60;

    /* Без snprintf: поля «%02ld» дают предупреждение о возможном
     * усечении, хотя пояс всегда в пределах двух цифр. */
    out[0] = tz < 0 ? '-' : '+';
    out[1] = (char)('0' + (hours / 10) % 10);
    out[2] = (char)('0' + hours % 10);
    out[3] = (char)('0' + (minutes / 10) % 10);
    out[4] = (char)('0' + minutes % 10);
    out[5] = '\0';
}

/* Имя из поля gecos пользователя — как git при пустой конфигурации. */
static char *ident_auto_name(void)
{
    struct passwd *pw = getpwuid(getuid());
    char *comma;

    if (pw == NULL || pw->pw_gecos == NULL || pw->pw_gecos[0] == '\0')
        return NULL;
    comma = strchr(pw->pw_gecos, ',');
    if (comma != NULL) {
        size_t len = (size_t)(comma - pw->pw_gecos);
        char *name = xmalloc(len + 1);

        memcpy(name, pw->pw_gecos, len);
        name[len] = '\0';
        return name;
    }
    return xstrdup(pw->pw_gecos);
}

/* «Мусорные» символы имени у git (ident.c): . , : ; < > " \ ' */
static int ident_crud(unsigned char c)
{
    switch (c) {
    case '.':
    case ',':
    case ':':
    case ';':
    case '<':
    case '>':
    case '"':
    case '\\':
    case '\'':
        return 1;
    }
    return 0;
}

static int ident_space(unsigned char c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

/* Имя без мусора и без лишних пробелов — как strbuf_addstr_without_crud.
 * Проба H5: «A <b>» у git становится «A b». */
static char *ident_clean_name(const char *raw)
{
    size_t len = strlen(raw);
    size_t i = 0;
    size_t out_len = 0;
    char *out = xmalloc(len + 1);
    int pending_space = 0;

    while (i < len && (ident_crud((unsigned char)raw[i])
                       || ident_space((unsigned char)raw[i])))
        i++;
    for (; i < len; i++) {
        unsigned char c = (unsigned char)raw[i];

        if (ident_crud(c))
            continue;
        if (ident_space(c)) {
            pending_space = 1;
            continue;
        }
        if (pending_space && out_len > 0)
            out[out_len++] = ' ';
        pending_space = 0;
        out[out_len++] = (char)c;
    }
    out[out_len] = '\0';
    return out;
}

/* Блок «… identity unknown» — текст git 2.53.0 дословно (проба E5).
 * Срез 35: тот же блок git печатает и тогда, когда имя ПУСТОЕ из
 * конфигурации (-c user.name=), а адрес известен (проба 44: блок и
 * «fatal: empty ident name»); при явно пустой переменной окружения
 * блока нет (проба с GIT_AUTHOR_NAME=""). */
static void ident_advise_block(const char *who)
{
    fprintf(stderr,
            "%s identity unknown\n\n"
            "*** Please tell me who you are.\n\n"
            "Run\n\n"
            "  git config --global user.email \"you@example.com\"\n"
            "  git config --global user.name \"Your Name\"\n\n"
            "to set your account's default identity.\n"
            "Omit --global to set the identity only in this repository.\n\n",
            who);
}

/* Отказ «кого не хватает»: блок и fatal с автоматически определённым
 * адресом. */
static void MG_NORETURN ident_fatal(const char *who)
{
    char host[256];
    char user[256];
    struct passwd *pw;

    host[0] = '\0';
    if (gethostname(host, sizeof(host) - 1) != 0)
        host[0] = '\0';
    host[sizeof(host) - 1] = '\0';
    pw = getpwuid(getuid());
    if (pw != NULL && pw->pw_name != NULL)
        snprintf(user, sizeof(user), "%s", pw->pw_name);
    else
        snprintf(user, sizeof(user), "unknown");
    ident_advise_block(who);
    fprintf(stderr,
            "fatal: unable to auto-detect email address (got '%s@%s.(none)')\n",
            user, host);
    exit(128);
}

/* Автор или коммитер: имя, адрес и дата из окружения. */
static void ident_resolve(const char *prefix, const char *who,
                          struct commit_ident *out)
{
    char name_var[32];
    char email_var[32];
    char date_var[32];
    const char *raw_name;
    const char *email;
    const char *date;
    int name_from_cfg = 0;   /* имя пришло из -c, а не из окружения */

    snprintf(name_var, sizeof(name_var), "GIT_%s_NAME", prefix);
    snprintf(email_var, sizeof(email_var), "GIT_%s_EMAIL", prefix);
    snprintf(date_var, sizeof(date_var), "GIT_%s_DATE", prefix);
    raw_name = getenv(name_var);
    email = getenv(email_var);
    date = getenv(date_var);
    if (email == NULL || email[0] == '\0') {
        const char *fallback = getenv("EMAIL");

        if (fallback != NULL && fallback[0] != '\0')
            email = fallback;
    }
    /* Срез 35: подмены из глобальной опции -c — ФОЛБЭК после окружения, как
     * у git (проба build/minigit-24_probe_c.log, C3: GIT_AUTHOR_NAME/EMAIL
     * побеждают «-c user.name/email»). Порядок ключей у git: <роль>.имя, затем
     * user.* (C6, C6b, C9). Срез 71: и файлы конфигурации читаются — слои
     * system, global, local и «-c» поверх (см. cfg_get). */
    if (raw_name == NULL) {
        char role_key[32];
        const char *cfg_name;
        size_t k;

        snprintf(role_key, sizeof(role_key), "%s.name", prefix);
        for (k = 0; role_key[k] != '\0'; k++) {
            if (role_key[k] >= 'A' && role_key[k] <= 'Z')
                role_key[k] = (char)(role_key[k] - 'A' + 'a');
        }
        cfg_name = cfg_get(role_key);
        if (cfg_name == NULL)
            cfg_name = cfg_get("user.name");
        if (cfg_name != NULL) {
            raw_name = cfg_name;
            name_from_cfg = 1;
        }
    }
    if (email == NULL || email[0] == '\0') {
        char role_key[32];
        const char *cfg_email;
        size_t k;

        snprintf(role_key, sizeof(role_key), "%s.email", prefix);
        for (k = 0; role_key[k] != '\0'; k++) {
            if (role_key[k] >= 'A' && role_key[k] <= 'Z')
                role_key[k] = (char)(role_key[k] - 'A' + 'a');
        }
        cfg_email = cfg_get(role_key);
        if (cfg_email == NULL)
            cfg_email = cfg_get("user.email");
        if (cfg_email != NULL)
            email = cfg_email;
    }
    if (email == NULL || email[0] == '\0')
        ident_fatal(who);
    if (raw_name == NULL) {
        /* Переменной нет — имя ищется в пароле пользователя, как у git
         * при пустой конфигурации. Пустая переменная — это ЯВНО пустое
         * имя: git на неё отвечает «empty ident name» (проба H4). */
        char *auto_name = ident_auto_name();

        if (auto_name == NULL)
            ident_fatal(who);
        out->name = ident_clean_name(auto_name);
        free(auto_name);
    } else {
        out->name = ident_clean_name(raw_name);
    }
    if (out->name[0] == '\0') {
        /* Пустое имя из конфигурации git сопровождает блоком «identity
         * unknown» (проба 44), из явно пустой переменной — нет (H4). */
        if (name_from_cfg)
            ident_advise_block(who);
        fprintf(stderr, "fatal: empty ident name (for <%s>) not allowed\n",
                email);
        exit(128);
    }
    out->email = xstrdup(email);
    if (date != NULL && date[0] != '\0') {
        if (!parse_date_value(date, &out->when, &out->tz))
            fatal("invalid date format: %s", date);
    } else {
        out->when = (int64_t)time(NULL);
        out->tz = local_tz_offset(out->when);
    }
}

/* Строка «<ключ> <sha>\n» тела коммита. */
static void commit_add_hex(struct bytebuf *buf, const char *label,
                           const char *hex)
{
    char line[64];
    int len = snprintf(line, sizeof(line), "%s %s\n", label, hex);

    if (len <= 0 || (size_t)len >= sizeof(line))
        fatal("commit header is too long");
    bytebuf_add(buf, line, (size_t)len);
}

/* Строка «author <имя> <адрес> <эпоха> <пояс>\n». */
static void commit_add_ident(struct bytebuf *buf, const char *label,
                             const struct commit_ident *ident)
{
    char tz[8];
    size_t need = strlen(label) + strlen(ident->name)
                  + strlen(ident->email) + 64;
    char *line = xmalloc(need);
    int len;

    ident_tz_string(ident->tz, tz);
    len = snprintf(line, need, "%s %s <%s> %lld %s\n", label, ident->name,
                   ident->email, (long long)ident->when, tz);
    if (len <= 0 || (size_t)len >= need)
        fatal("commit identity is too long");
    bytebuf_add(buf, line, (size_t)len);
    free(line);
}

/* Абзац сообщения: перед ним пустая строка (хвост приводится к «\n\n»),
 * пустой первый абзац не добавляет ничего (проба H3). */
static void message_add_paragraph(struct bytebuf *buf,
                                  const unsigned char *text, size_t len)
{
    if (buf->len > 0) {
        while (buf->len > 0 && buf->data[buf->len - 1] == '\n')
            buf->len--;
        bytebuf_add(buf, "\n\n", 2);
    }
    if (len > 0)
        bytebuf_add(buf, text, len);
}

/* Хвост сообщения из -m/-F — ровно один перевод строки. */
static void message_finish(struct bytebuf *buf)
{
    if (buf->len > 0 && buf->data[buf->len - 1] != '\n')
        bytebuf_add(buf, "\n", 1);
}

static void usage_commit_tree(void)
{
    fputs("usage: " PROGRAM " commit-tree [-p <parent>]... [-m <message>]..."
          " [-F <file>]... <tree>\n", stderr);
}

/* Полный текст git 2.53.0 (проба build/s31probe_t.log: `git commit-tree -h` —
 * 407 байт в STDOUT и код 129; тот же блок git печатает вслед за «error:
 * unknown switch `Q'»). Выравнивание продолжения — по нашему имени. */
static void usage_commit_tree_full(FILE *out)
{
    fputs("usage: " PROGRAM " commit-tree <tree> [(-p <parent>)...]\n"
          "   or: " PROGRAM " commit-tree [(-p <parent>)...]"
          " [-S[<keyid>]] [(-m <message>)...]\n"
          "                       [(-F <file>)...] <tree>\n"
          "\n"
          "    -p <parent>           id of a parent commit object\n"
          "    -m <message>          commit message\n"
          "    -F <file>             read commit log message from file\n"
          "    -S, --[no-]gpg-sign[=<key-id>]\n"
          "                          GPG sign commit\n"
          "\n", out);
}

/* Объект по SHA обязан быть нужного типа; тексты git 2.53.0 (пробы D9, D10, I4). */
static void require_object_type(struct store *store, const char *hex,
                                int type)
{
    struct kernel_idx_entry entry;

    store_lookup(store, hex, &entry);
    if (entry.found != 1)
        fatal("%s is not a valid object", hex);
    if ((int)entry.type != type)
        fatal("%s is not a valid '%s' object", hex,
              type_name((uint64_t)type));
}

/* minigit commit-tree [-p <parent>]... [-m <message>]... [-F <file>]... <tree> */
static int cmd_commit_tree(int argc, char **argv)
{
    const char *treeish = NULL;
    int end_opts = 0;
    int nargs = 0;
    int i;
    char **parent_args = NULL;
    size_t parent_args_count = 0;
    size_t parent_args_cap = 0;
    char **parent_hexes = NULL;
    size_t parent_count = 0;
    struct bytebuf message;
    int have_message = 0;
    struct store store;
    struct lazy_refs lazy;
    const char *dir = refs_root();
    char tree_hex[41];
    struct commit_ident author;
    struct commit_ident committer;
    struct bytebuf body;
    unsigned char *raw_message = NULL;
    uint64_t raw_len = 0;
    char hex[41];

    memset(&message, 0, sizeof(message));
    memset(&body, 0, sizeof(body));
    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "-p") == 0) {
            if (i + 1 >= argc) {
                fputs("error: switch `p' requires a value\n", stderr);
                usage_commit_tree();
                return 129;
            }
            if (parent_args_count == parent_args_cap) {
                parent_args_cap = parent_args_cap > 0
                                  ? parent_args_cap * 2 : 8;
                parent_args = xrealloc(parent_args,
                                       parent_args_cap * sizeof(*parent_args));
            }
            parent_args[parent_args_count++] = argv[++i];
            continue;
        }
        if (!end_opts && strcmp(arg, "-m") == 0) {
            if (i + 1 >= argc) {
                fputs("error: switch `m' requires a value\n", stderr);
                usage_commit_tree();
                return 129;
            }
            message_add_paragraph(&message,
                                  (const unsigned char *)argv[i + 1],
                                  strlen(argv[i + 1]));
            have_message = 1;
            i++;
            continue;
        }
        if (!end_opts && strcmp(arg, "-F") == 0) {
            unsigned char *text;
            uint64_t text_len = 0;

            if (i + 1 >= argc) {
                fputs("error: switch `F' requires a value\n", stderr);
                usage_commit_tree();
                return 129;
            }
            /* Срез 31: «-F -» — сообщение со стандартного ввода, как у git
             * (проба D17: тот же коммит, что и с файлом). */
            if (strcmp(argv[i + 1], "-") == 0) {
                text = read_fd_all(STDIN_FILENO, &text_len);
                if (text == NULL)
                    fatal("cannot read standard input: %s",
                          strerror(errno));
            } else {
                text = read_path(argv[i + 1], &text_len);
            }
            if (text == NULL)
                fatal("could not open '%s' for reading: %s", argv[i + 1],
                      strerror(errno));
            message_add_paragraph(&message, text, (size_t)text_len);
            free(text);
            have_message = 1;
            i++;
            continue;
        }
        /* -S/--gpg-sign: у git подпись делает gpg и без ключа отвечает кодом 1
         * с текстом gpg (проба D19/D20); подписи в мини-гите нет — честный
         * отказ 129 с причиной, а не чужой текст чужой программы. */
        if (!end_opts && (strcmp(arg, "-S") == 0
                          || strncmp(arg, "-S", 2) == 0
                          || strcmp(arg, "--gpg-sign") == 0
                          || strncmp(arg, "--gpg-sign=", 11) == 0
                          || strcmp(arg, "--no-gpg-sign") == 0))
            unsupported("commit-tree -S/--gpg-sign",
                        "подпись делает gpg (у git без ключа — код 1 и "
                        "текст gpg); своего gpg у мини-гита нет");
        if (!end_opts && strcmp(arg, "-h") == 0) {
            usage_commit_tree_full(stdout);
            return 129;
        }
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            unknown_flag(arg);
            usage_commit_tree_full(stderr);
            return 129;
        }
        if (nargs == 0)
            treeish = arg;
        nargs++;
    }
    if (nargs != 1)
        fatal("must give exactly one tree");
    store_open_writable(&store, dir);
    lazy_reset(&lazy, dir);
    if (!resolve_rev(&store, NULL, &lazy, dir, treeish, tree_hex)) {
        fprintf(stderr, "fatal: not a valid object name %s\n", treeish);
        exit(128);
    }
    require_object_type(&store, tree_hex, OBJ_TREE);
    if (parent_args_count > 0)
        parent_hexes = xmalloc(parent_args_count * sizeof(*parent_hexes));
    for (i = 0; i < (int)parent_args_count; i++) {
        char resolved[41];
        size_t j;
        int seen = 0;

        if (!resolve_rev(&store, NULL, &lazy, dir, parent_args[i],
                         resolved)) {
            fprintf(stderr, "fatal: not a valid object name %s\n",
                    parent_args[i]);
            exit(128);
        }
        require_object_type(&store, resolved, OBJ_COMMIT);
        for (j = 0; j < parent_count; j++) {
            if (strcmp(parent_hexes[j], resolved) == 0) {
                seen = 1;
                break;
            }
        }
        if (seen) {
            fprintf(stderr, "error: duplicate parent %s ignored\n",
                    resolved);
            continue;
        }
        parent_hexes[parent_count++] = xstrdup(resolved);
    }
    if (!have_message) {
        raw_message = read_fd_all(STDIN_FILENO, &raw_len);
        if (raw_message == NULL)
            fatal("cannot read standard input: %s", strerror(errno));
        bytebuf_add(&message, raw_message, (size_t)raw_len);
    } else {
        message_finish(&message);
    }
    ident_resolve("AUTHOR", "Author", &author);
    ident_resolve("COMMITTER", "Committer", &committer);
    commit_add_hex(&body, "tree", tree_hex);
    for (i = 0; i < (int)parent_count; i++)
        commit_add_hex(&body, "parent", parent_hexes[i]);
    commit_add_ident(&body, "author", &author);
    commit_add_ident(&body, "committer", &committer);
    bytebuf_add(&body, "\n", 1);
    if (message.len > 0)
        bytebuf_add(&body, message.data, message.len);
    object_sha_hex(OBJ_COMMIT, body.data, (uint64_t)body.len, hex);
    printf("%s\n", hex);
    object_write(&store, OBJ_COMMIT, body.data, (uint64_t)body.len, hex);
    store_close(&store);
    free(raw_message);
    return 0;
}

/* Годное имя ссылки. HEAD — особая символическая ссылка хранилища (git её в
 * update-ref разрешает, проба H1). Остальные имена — правила ядра
 * ref_name_valid (docs/CONTRACT.md, п. 16: хотя бы один '/'). Имя без "refs/"
 * git пишет в корень .git (проба K1: update-ref main2 создаёт .git/main2) —
 * такого места у мини-гита нет, поэтому такие имена отвергаются; расхождение
 * названо в отчёте среза. */
static int ref_name_ok(const char *name, size_t len)
{
    if (len == 4 && memcmp(name, "HEAD", 4) == 0)
        return 1;
    return ref_name_valid(name, len) == 1;
}

/* Имя лежит в refs/ либо это HEAD. Отдельная проверка git у удаления (проба
 * AQ: "delete REFS/heads/zz" — "refusing to update ref with bad name"). */
static int ref_name_under_refs(const char *name, size_t len)
{
    if (len == 4 && memcmp(name, "HEAD", 4) == 0)
        return 1;
    return len > 5 && memcmp(name, "refs/", 5) == 0;
}

/* Имя учитывается в сводном refs.list сервера: только refs/…, без HEAD —
 * этот файл перечисляет ссылки, а HEAD символическая и в списке не живёт. */
static int ref_name_listed(const char *name, size_t len)
{
    return len > 5 && memcmp(name, "refs/", 5) == 0;
}

/* Имя-цель: цепочка "ref: <имя>" разворачивается, предел — как у чтения
 * ссылок (REF_CHAIN_MAX). Файла нет или он не символический — имя уже
 * конкретное. */
static char *ref_effective_name(const char *dir, const char *name)
{
    char *current = xstrdup(name);
    int depth;

    for (depth = 0; depth <= REF_CHAIN_MAX; depth++) {
        char *path = join_path(dir, current);
        uint64_t len = 0;
        unsigned char *content = read_file_if_exists(path, &len);
        unsigned char bin[20];
        const char *target = NULL;
        size_t target_len = 0;
        long kind;
        char *next;

        free(path);
        if (content == NULL)
            break;
        kind = parse_loose_ref(content, len, bin, &target, &target_len);
        if (kind != 2 || target == NULL) {
            free(content);
            break;
        }
        next = xmalloc(target_len + 1);
        memcpy(next, target, target_len);
        next[target_len] = '\0';
        free(content);
        free(current);
        current = next;
    }
    return current;
}

/* ------------------------------------------------ журналы ссылок (срез 28)
 *
 * Долг C-2: до среза мини-гит не писал reflog ни при каком изменении ссылок.
 * Правила сняты пробами настоящего git 2.53.0 (LC_ALL=C, герметично:
 * HOME/XDG/GIT_CONFIG_NOSYSTEM подменены, даты фиксированы) —
 * build/minigit-28_probe_{a..n}.{sh,log}:
 *   * строка журнала: «<old40> <new40> <Имя> <<адрес>> <секунды> <пояс>», а
 *     если сообщение непустое — ещё табуляция и сообщение; перевод строки в
 *     конце (пробы A1-A3, A16). Пустой old — сорок нулей. Без -m сообщения
 *     нет вовсе: табуляции в строке тоже нет (A2, A7, A16);
 *   * сообщение -m нормализуется: пробелы по краям срезаются, любая
 *     последовательность пробельных байтов (пробел, табуляция, перевод
 *     строки) сжимается в ОДИН пробел (A4, A5, K10); «-m ""» — отказ
 *     «fatal: Refusing to perform update with empty message.» (A5);
 *   * подпись — КОММИТЕР и его время (A1: «C O Mitter <committer@example.com>
 *     1112904793 +0200» при GIT_COMMITTER_DATE); у git пустое имя переменной
 *     подменяется именем из пароля (A13);
 *   * пишутся журналы HEAD, refs/heads…, refs/remotes…, refs/notes… — по
 *     умолчанию НЕ пишутся refs/tags…, refs/signals…, refs/stash,
 *     ORIG_HEAD и прочие имена вне refs/ (A10-A12, B1);
 *   * core.logAllRefUpdates: true (умолчание рабочего репозитория; ключ
 *     «logallrefupdates = true» пишет сам init), false — журналы не
 *     СОЗДАЮТСЯ (существующие при этом дописываются — пробы N3, N4),
 *     always — пишется всё, включая теги и ORIG_HEAD (B3); у голого
 *     репозитория умолчание — выключено (B1, B4); негодное значение —
 *     «fatal: bad boolean config value '<v>' for 'core.logallrefupdates'»
 *     и 128 (B5);
 *   * обновление ссылки, на которую указывает HEAD, пишет И logs/HEAD — даже
 *     когда значение не изменилось (проба K1); остальные ссылки при
 *     неизменном значении строки не дают; «update-ref HEAD <sha>» пишет
 *     ТОЛЬКО logs/HEAD (N6);
 *   * удаление ссылки (-d, delete) снимает её файл журнала (A6, K9);
 *   * pack-refs журналы не трогает (B6, N10); fetch пишет журнал ТОЛЬКО для
 *     реально обновлённых ссылок с сообщением «<командная строка>: <глагол>»
 *     (B7, K4, K5), push — «push» в журнале приёмника (L1-L3), подпись
 *     приёмника — из его config, если в окружении подписи нет (L5).
 */
#define REFLOG_MODE_NEVER 0
#define REFLOG_MODE_NORMAL 1
#define REFLOG_MODE_ALWAYS 2

static const char reflog_null_hex[] =
    "0000000000000000000000000000000000000000";

/* Голый ли репозиторий: ключ core.bare главнее раскладки (как и у приёмника
 * push, срез 71). Раскладка: у рабочего дерева git-каталог значится «.git». */
static int reflog_repo_bare(void)
{
    const char *value = cfg_get("core.bare");
    int flag = 0;

    if (value != NULL && cfg_bool_value(value, &flag))
        return flag;
    if (backend != BACKEND_GIT || git_dir == NULL)
        return 1;
    return strcmp(cfg_last_component(git_dir), ".git") != 0;
}

/* Режим core.logAllRefUpdates — один раз на процесс (ключ читается слоями
 * среза 71: файлы и «-c»). */
static int reflog_mode(void)
{
    static int done;
    static int mode = REFLOG_MODE_NORMAL;
    const char *value;
    int flag = 0;

    if (done)
        return mode;
    done = 1;
    value = cfg_get("core.logAllRefUpdates");
    if (value == NULL) {
        mode = reflog_repo_bare() ? REFLOG_MODE_NEVER : REFLOG_MODE_NORMAL;
        return mode;
    }
    if (cfg_same(value, "always"))
        mode = REFLOG_MODE_ALWAYS;
    else if (cfg_bool_value(value, &flag))
        mode = flag ? REFLOG_MODE_NORMAL : REFLOG_MODE_NEVER;
    else
        fatal("bad boolean config value '%s' for 'core.logallrefupdates'",
              value);
    return mode;
}

/* Создаёт ли журнал ссылки политика из ключа (таблица умолчания). Нужна и
 * приёмнику push: у него СВОЙ core.logAllRefUpdates. */
static int reflog_autocreate_mode(int mode, const char *refname)
{
    if (mode == REFLOG_MODE_ALWAYS)
        return 1;
    if (mode == REFLOG_MODE_NEVER)
        return 0;
    return strcmp(refname, "HEAD") == 0
           || strncmp(refname, "refs/heads/", 11) == 0
           || strncmp(refname, "refs/remotes/", 13) == 0
           || strncmp(refname, "refs/notes/", 11) == 0;
}

/* Создаёт ли git журнал этой ссылки, если его ещё нет. */
/* Срез 31: update-ref --create-reflog принуждает журнал к записи, даже если
 * core.logAllRefUpdates=false (пробы G5/G6: с флагом файл журнала появляется,
 * без него — нет). --no-create-reflog ничего не отменяет: ключ конфигурации
 * главнее отсутствия флага (G7). Прочие команды флаг не ставят. */
static int ref_force_reflog = 0;

static int reflog_autocreate(const char *refname)
{
    if (ref_force_reflog)
        return 1;
    return reflog_autocreate_mode(reflog_mode(), refname);
}

/* Каталог, под которым лежит «logs»: у ссылок — общий каталог ссылок (у
 * worktree он общий), у HEAD — каталог HEAD. */
static const char *reflog_logs_root(int head)
{
    if (backend != BACKEND_GIT)
        return store_dir();
    return head ? head_root(git_dir) : refs_root();
}

static char *reflog_path_of(const char *root, const char *refname)
{
    char *logs = join_path(root, "logs");
    char *path = join_path(logs, refname);

    free(logs);
    return path;
}

/* Имя, на которое указывает HEAD (символическая ссылка); NULL — HEAD
 * отсоединён или ссылки нет. */
static char *reflog_head_target(void)
{
    char *path = join_path(reflog_logs_root(1), "HEAD");
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    unsigned char bin[20];
    const char *target = NULL;
    size_t target_len = 0;
    char *result = NULL;

    if (content != NULL
        && parse_loose_ref(content, len, bin, &target, &target_len) == 2
        && target != NULL && target_len > 0) {
        result = xmalloc(target_len + 1);
        memcpy(result, target, target_len);
        result[target_len] = 0;
    }
    free(content);
    free(path);
    return result;
}

/* Подпись записи журнала — коммитер, но БЕЗ отказа при отсутствии подписи:
 * у git запись журнала (и приёмника push) тогда пишется как
 * «<пользователь> <<пользователь>@<хост>.(none)>» — проба S:
 * «sorda <sorda@pc-generic.(none)>». Порядок источников тот же, что у
 * коммитера (срез 71): окружение, затем <роль>.* / user.* из КОНФИГУРАЦИИ,
 * затем имя из пароля. Время — GIT_COMMITTER_DATE или «сейчас».
 * Считается один раз на процесс, как у git. */
static void reflog_who(struct commit_ident *out)
{
    static int done;
    static struct commit_ident cached;
    const char *env;
    const char *value;
    char fallback[320];

    if (!done) {
        memset(&cached, 0, sizeof(cached));
        env = getenv("GIT_COMMITTER_NAME");
        if (env != NULL && env[0] != '\0') {
            value = env;
        } else {
            value = cfg_get("committer.name");
            if (value == NULL)
                value = cfg_get("user.name");
        }
        if (value == NULL || value[0] == '\0') {
            char *auto_name = ident_auto_name();

            value = auto_name != NULL ? auto_name : "unknown";
        }
        cached.name = ident_clean_name(value);
        env = getenv("GIT_COMMITTER_EMAIL");
        if (env == NULL || env[0] == '\0')
            env = getenv("EMAIL");
        if (env != NULL && env[0] != '\0') {
            cached.email = xstrdup(env);
        } else {
            value = cfg_get("committer.email");
            if (value == NULL)
                value = cfg_get("user.email");
            if (value != NULL && value[0] != '\0') {
                cached.email = xstrdup(value);
            } else {
                /* автоматический адрес: <пользователь>@<хост>.(none) */
                char host[256];
                struct passwd *pw = getpwuid(getuid());

                host[0] = '\0';
                if (gethostname(host, sizeof(host) - 1) != 0)
                    host[0] = '\0';
                host[sizeof(host) - 1] = '\0';
                snprintf(fallback, sizeof(fallback), "%s@%s.(none)",
                         pw != NULL && pw->pw_name != NULL ? pw->pw_name
                                                           : "unknown",
                         host);
                cached.email = xstrdup(fallback);
            }
        }
        env = getenv("GIT_COMMITTER_DATE");
        if (env != NULL && env[0] != '\0'
            && parse_date_value(env, &cached.when, &cached.tz)) {
            /* дата из окружения */
        } else {
            cached.when = (int64_t)time(NULL);
            cached.tz = local_tz_offset(cached.when);
        }
        done = 1;
    }
    *out = cached;
}

/* Подпись приёмника push: его окружение, затем ЕГО config (проба L5), и лишь
 * потом наша подпись (время всё равно коммитерское). */
static void reflog_who_peer(const char *peer_root, const char *peer_git_dir,
                            struct commit_ident *out)
{
    char buf[512];
    const char *env;

    reflog_who(out);
    env = getenv("GIT_COMMITTER_NAME");
    if (env != NULL && env[0] != 0)
        out->name = xstrdup(env);
    else if (cfg_peer_value(peer_root, peer_git_dir, "user.name", buf,
                            sizeof(buf)))
        out->name = xstrdup(buf);
    env = getenv("GIT_COMMITTER_EMAIL");
    if (env == NULL || env[0] == 0)
        env = getenv("EMAIL");
    if (env != NULL && env[0] != 0)
        out->email = xstrdup(env);
    else if (cfg_peer_value(peer_root, peer_git_dir, "user.email", buf,
                            sizeof(buf)))
        out->email = xstrdup(buf);
}

/* Сообщение записи: края срезаются, пробельные байты сжимаются в один пробел
 * (пробы A4, A5, K10). NULL или пусто — сообщения нет. */
static char *reflog_message(const char *msg)
{
    struct bytebuf out;
    const char *p;
    int space = 0;

    if (msg == NULL)
        return NULL;
    memset(&out, 0, sizeof(out));
    for (p = msg; *p != 0; p++) {
        unsigned char c = (unsigned char)*p;

        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v'
            || c == '\f') {
            space = 1;
            continue;
        }
        if (space && out.len > 0)
            bytebuf_add(&out, " ", 1);
        space = 0;
        bytebuf_add(&out, p, 1);
    }
    bytebuf_add(&out, "", 1);   /* завершающий ноль */
    return (char *)out.data;
}

/* Дописать запись в <root>/logs/<refname>. Файла нет — он создаётся, только
 * если autocreate (ключ решает ЛИШЬ создание: существующий журнал git
 * дописывает всегда — пробы N3, N4). Права 0666 & ~umask, каталоги
 * создаются (проба N8). */
static void reflog_append_at(const char *root, const char *refname,
                             int autocreate, const char *old_hex,
                             const char *new_hex, const char *msg,
                             const char *peer_root, const char *peer_git_dir)
{
    char *path = reflog_path_of(root, refname);
    char *clean;
    char tz[8];
    char line[1024];
    struct stat st;
    struct commit_ident who_value;
    const struct commit_ident *who = &who_value;
    size_t len;
    size_t done = 0;
    int fd;

    if (lstat(path, &st) != 0) {
        if (!autocreate) {
            free(path);
            return;
        }
        mkdir_parents(path);
    }
    /* Подпись нужна ТОЛЬКО когда запись действительно пишется: иначе
     * «update-ref при отсутствии подписи» падал бы даже там, где git журнала
     * не ведёт (стенд 38, push в голый приёмник без user.*). */
    if (peer_root != NULL)
        reflog_who_peer(peer_root, peer_git_dir, &who_value);
    else
        reflog_who(&who_value);
    clean = reflog_message(msg);
    ident_tz_string(who->tz, tz);
    snprintf(line, sizeof(line), "%s %s %s <%s> %lld %s", old_hex, new_hex,
             who->name, who->email, (long long)who->when, tz);
    len = strlen(line);
    if (clean != NULL && clean[0] != 0) {
        size_t text = strlen(clean);

        if (len + text + 2 < sizeof(line)) {
            line[len++] = '\t';
            memcpy(line + len, clean, text);
            len += text;
        }
    }
    line[len++] = '\n';
    free(clean);
    fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0)
        fatal("cannot append to reflog '%s': %s", path, strerror(errno));
    while (done < len) {
        ssize_t n = write(fd, line + done, len - done);

        if (n <= 0)
            fatal("cannot write reflog '%s': %s", path, strerror(errno));
        done += (size_t)n;
    }
    if (close(fd) != 0)
        fatal("cannot close reflog '%s': %s", path, strerror(errno));
    free(path);
}

/* Снять файл журнала (удаление ссылки, проба K9). */
static void reflog_remove_at(const char *root, const char *refname)
{
    char *path = reflog_path_of(root, refname);

    if (unlink(path) != 0 && errno != ENOENT)
        fatal("cannot delete reflog '%s': %s", path, strerror(errno));
    free(path);
}

/* Записать журнал СВОЕЙ ссылки (только при изменении значения). */
static void reflog_append_ref(const char *refname, const char *old_hex,
                              const char *new_hex, const char *msg)
{
    if (strcmp(old_hex, new_hex) == 0)
        return;
    reflog_append_at(reflog_logs_root(0), refname, reflog_autocreate(refname),
                     old_hex, new_hex, msg, NULL, NULL);
}

/* Записать журнал HEAD (та же строка, что у ссылки). */
static void reflog_append_head(const char *old_hex, const char *new_hex,
                               const char *msg)
{
    reflog_append_at(reflog_logs_root(1), "HEAD", reflog_autocreate("HEAD"),
                     old_hex, new_hex, msg, NULL, NULL);
}

/* Журналы после УСПЕШНОГО изменения одной ссылки:
 *   * собственная запись ссылки — только при реальном изменении значения
 *     (проба K1: повторная запись того же SHA строки у ветки не даёт);
 *   * logs/HEAD — когда менялась ссылка, на которую указывает HEAD, В ТОМ
 *     ЧИСЛЕ при неизменном значении (K1), и при «update-ref HEAD <sha>»
 *     (журнал САМОЙ ССЫЛКИ при этом тоже пишется, проба A);
 *   * удаление снимает файл журнала ссылки (A6, K9). */
static void reflog_after_update(const char *name, const char *target,
                                const char *old_hex, const char *new_hex,
                                int deleted, const char *msg)
{
    char *head = reflog_head_target();
    int is_head = strcmp(name, "HEAD") == 0;
    int head_points = head != NULL && strcmp(head, target) == 0;

    if (deleted) {
        if (!is_head)
            reflog_remove_at(reflog_logs_root(0), target);
        free(head);
        return;
    }
    /* Запись ЦЕЛИ пишется всегда, когда значение изменилось, — даже если в
     * команде названо «HEAD» (проба A: «update-ref HEAD <old>» на пустом
     * каталоге журналов создаёт И logs/HEAD, И logs/refs/heads/main с одной
     * и той же строкой). Удаление снимает только файл журнала ссылки. */
    reflog_append_ref(target, old_hex, new_hex, msg);
    if (is_head || head_points)
        reflog_append_head(old_hex, new_hex, msg);
    free(head);
}

/* Значение ссылки — имя объекта, как у git: полный 40 hex, сокращённый SHA
 * или имя ревизии (пробы X1, X3: git разрешает "main" и "HEAD"). Разрешение —
 * общая функция resolve_rev: правила префиксов и поиск по индексу ядра, своих
 * правил в драйвере нет. 1 — 40 hex в out; 0 — не разрешилось. */
static int ref_value_hex(struct store *store, const char *dir, const char *arg,
                         size_t len, char out[41])
{
    char buffer[4096];
    struct lazy_refs lazy;
    int found;

    if (len == 0 || len >= sizeof(buffer))
        return 0;
    memcpy(buffer, arg, len);
    buffer[len] = '\0';
    lazy_reset(&lazy, dir);
    found = resolve_rev(store, NULL, &lazy, dir, buffer, out);
    lazy_release(&lazy);
    return found == 1;
}

/* Все нули — "ссылки быть не должно" (git: old-oid из нулей). */
static int hex_is_null(const char hex[41])
{
    int i;

    for (i = 0; i < 40; i++)
        if (hex[i] != '0')
            return 0;
    return 1;
}

/* refs.list сервера: строки "<40 hex><TAB><имя>". Обновление заменяет строку
 * этого имени (или дописывает её в конец), удаление — вычёркивает; прочие
 * строки копируются байт в байт. hex == NULL — удаление. */
static void list_update(const char *dir, const char *name, const char *hex)
{
    char *path = join_path(dir, "refs.list");
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    int existed = content != NULL;
    size_t name_len = strlen(name);
    struct bytebuf out;
    uint64_t pos = 0;
    int replaced = 0;

    memset(&out, 0, sizeof(out));
    while (pos < len) {
        uint64_t end = pos;

        while (end < len && content[end] != '\n')
            end++;
        if (end > pos + 41
            && (content[pos + 40] == '\t' || content[pos + 40] == ' ')) {
            size_t item_len = (size_t)(end - pos - 41);

            if (item_len == name_len
                && memcmp(content + pos + 41, name, name_len) == 0) {
                if (hex != NULL) {
                    bytebuf_add(&out, hex, 40);
                    bytebuf_add(&out, "\t", 1);
                    bytebuf_add(&out, name, name_len);
                    bytebuf_add(&out, "\n", 1);
                }
                replaced = 1;
                pos = end + 1;
                continue;
            }
        }
        bytebuf_add(&out, content + pos,
                    (size_t)(end - pos) + (end < len ? 1 : 0));
        pos = end + 1;
    }
    free(content);
    if (hex != NULL && !replaced) {
        bytebuf_add(&out, hex, 40);
        bytebuf_add(&out, "\t", 1);
        bytebuf_add(&out, name, name_len);
        bytebuf_add(&out, "\n", 1);
    }
    if (existed || hex != NULL)
        write_atomic(dir, path, out.data, out.len);   /* out.data может быть
                                                         NULL при пустом теле */
    free(out.data);
    free(path);
}

/* packed-refs: убрать запись имени вместе со следующей строкой "^<sha>"
 * (peeled) — так делает git (проба M3); заголовок и остальные строки
 * сохраняются байт в байт. 1 — запись была и убрана. */
static int packed_remove(const char *dir, const char *name, int ctx)
{
    char *path = join_path(dir, "packed-refs");
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    size_t name_len = strlen(name);
    struct bytebuf out;
    uint64_t pos = 0;
    int removed = 0;
    int skip_peeled = 0;

    if (content == NULL) {
        free(path);
        return 0;
    }
    memset(&out, 0, sizeof(out));
    while (pos < len) {
        uint64_t end = pos;

        while (end < len && content[end] != '\n')
            end++;
        if (skip_peeled && end > pos && content[pos] == '^') {
            skip_peeled = 0;
            pos = end + 1;
            continue;
        }
        skip_peeled = 0;
        if (end > pos + 41 && content[pos] != '#'
            && (content[pos + 40] == ' ' || content[pos + 40] == '\t')
            && (size_t)(end - pos - 41) == name_len
            && memcmp(content + pos + 41, name, name_len) == 0) {
            removed = 1;
            skip_peeled = 1;
            pos = end + 1;
            continue;
        }
        bytebuf_add(&out, content + pos,
                    (size_t)(end - pos) + (end < len ? 1 : 0));
        pos = end + 1;
    }
    free(content);
    /* Запись через лок: у .git это packed-refs.lock + rename, у своего
     * хранилища — прежний write_atomic (см. packed_write). */
    if (removed)
        packed_write(dir, out.data, out.len, ctx);
    free(out.data);
    free(path);
    return removed;
}

/* Записать ссылку: свободный файл "<40 hex>\n" и строка refs.list. */
static void ref_store_put(const char *dir, const char *name, const char hex[41])
{
    char *path = join_path(dir, name);
    char body[42];

    memcpy(body, hex, 40);
    body[40] = '\n';
    write_atomic(dir, path, body, sizeof(body) - 1);
    free(path);
    /* Сводный список сервера ведёт только refs/…: свободный файл вне refs/
     * (git его тоже пишет рядом с refs/, проба K1) в списке не значится,
     * иначе читатель показал бы ссылку, которой у git нет. */
    if (ref_name_listed(name, strlen(name)))
        list_update(dir, name, hex);
}

/* Удалить ссылку отовсюду: свободный файл, строка refs.list, запись
 * packed-refs с peeled-строкой. Пустые каталоги остаются — читателю они не
 * мешают (git их убирает). */
static void ref_store_delete(const char *dir, const char *name, int ctx)
{
    char *path = join_path(dir, name);

    if (unlink(path) != 0 && errno != ENOENT)
        fatal("cannot delete '%s': %s", path, strerror(errno));
    free(path);
    if (ref_name_listed(name, strlen(name)))
        list_update(dir, name, NULL);
    packed_remove(dir, name, ctx);
}

/* Применить изменение к СВОЕМУ хранилищу (только после успешной проверки).
 * У .git запись идёт другим ритуалом — ref_git_apply (лок-файл + rename). */
static void change_apply(const char *dir, const struct ref_change *change,
                         int ctx)
{
    if (change->verb == REF_VERB_DELETE
        || (change->has_new && hex_is_null(change->new_hex)))
        ref_store_delete(dir, change->target, ctx);
    else
        ref_store_put(dir, change->target, change->new_hex);
}
/* Проверить изменение, ничего не записывая: 0 — годно; иначе отказ уже
 * напечатан, код выхода — в *code. Порядок проверок как у git: сначала
 * состояние ссылки (create на существующую, сверка старого значения), затем
 * наличие объекта (пробы AR, AS, AJ, AL1). */
static int change_check(struct store *store, struct lazy_refs *lazy,
                        const char *dir, struct ref_change *change, int ctx,
                        int *code)
{
    char current[41];
    struct kernel_idx_entry entry;
    int found;
    int fail_code = ctx == REF_CTX_DELETE ? 1 : 128;

    /* У .git свободный файл с мусором вместо 40 hex — не «нет ссылки», а
     * «reference broken», и git отказывает ДО сверки значения (пробы M4,
     * N2, N3). У своего хранилища такого файла быть не может: ссылка там
     * либо строка refs.list, либо годный свободный файл. */
    if (backend == BACKEND_GIT && loose_ref_broken(dir, change->target)) {
        ref_fail(ctx, change->name,
                 "cannot lock ref '%s': unable to resolve reference '%s': "
                 "reference broken", change->name, change->name);
        *code = fail_code;
        return -1;
    }
    memset(current, 0, sizeof(current));
    found = lazy_find(lazy, change->target, strlen(change->target), current);
    if (change->verb == REF_VERB_CREATE && found) {
        ref_fail(ctx, change->name,
                 "cannot lock ref '%s': reference already exists",
                 change->name);
        *code = fail_code;
        return -1;
    }
    if (change->verb != REF_VERB_CREATE && change->has_old) {
        if (change->verb == REF_VERB_DELETE && hex_is_null(change->old_hex))
            return 0;           /* у -d нули означают "без сверки" (проба AV2) */
        if (change->verb == REF_VERB_UPDATE && hex_is_null(change->old_hex)) {
            if (found) {
                ref_fail(ctx, change->name,
                         "cannot lock ref '%s': reference already exists",
                         change->name);
                *code = fail_code;
                return -1;
            }
        } else if (!found) {
            ref_fail(ctx, change->name,
                     "cannot lock ref '%s': unable to resolve reference '%s'",
                     change->name, change->name);
            *code = fail_code;
            return -1;
        } else if (memcmp(current, change->old_hex, 40) != 0) {
            ref_fail(ctx, change->name,
                     "cannot lock ref '%s': is at %s but expected %s",
                     change->name, current, change->old_hex);
            *code = fail_code;
            return -1;
        }
    }
    if (change->verb != REF_VERB_DELETE && change->has_new
        && !hex_is_null(change->new_hex)) {
        store_lookup(store, change->new_hex, &entry);
        if (entry.found == 0) {
            ref_fail(ctx, change->name,
                     "cannot update ref '%s': trying to write ref '%s' with "
                     "nonexistent object %s",
                     change->name, change->name, change->new_hex);
            *code = fail_code;
            return -1;
        }
    }
    return 0;
}

/* Применить изменение в .git под взятым локом: запись — тело «<40 hex>\n»
 * в лок-файл и rename поверх; удаление — снять свободный файл и запись
 * packed-refs вместе с peeled-строкой (проба S). Лок отпускается здесь. */
static void ref_git_apply(const char *dir, const struct ref_change *change,
                          struct ref_lock *lock, int ctx)
{
    if (change->verb == REF_VERB_DELETE
        || (change->has_new && hex_is_null(change->new_hex))) {
        if (unlink(lock->ref_path) != 0 && errno != ENOENT)
            fatal("cannot delete '%s': %s", lock->ref_path, strerror(errno));
        packed_remove(dir, change->target, ctx);
        ref_lock_drop(dir, change->target, lock);
        return;
    }
    ref_lock_write(lock, change->new_hex);
    ref_lock_drop(dir, change->target, lock);
}

/* Транзакция записи ссылок в .git: локи в порядке имён (как git), проверки
 * ПОД локом, затем записи. Любой отказ снимает все взятые локи и не меняет
 * ни одной ссылки (пробы P1, P5, M1, L6). Лок packed-refs берётся заранее,
 * если транзакция трогает упакованную ссылку: у git он на всю транзакцию, и
 * занятый лок отменяет её ДО первых записей (N4). Код возврата — как у
 * формы вызова: 1 у «-d», 128 у прочих (пробы I2, J3, L9). */
static int update_ref_apply_git(struct store *store, struct lazy_refs *lazy,
                                const char *dir, struct ref_change *list,
                                size_t count, int ctx, const char *msg)
{
    struct ref_change **order;
    struct ref_lock *locks;
    char *old_values;
    size_t i;
    size_t taken = 0;
    int code = 128;
    int rc = 0;
    int needs_packed = 0;
    int fail_code = ctx == REF_CTX_DELETE ? 1 : 128;

    if (count == 0)
        return 0;
    order = xmalloc(count * sizeof(*order));
    locks = xmalloc(count * sizeof(*locks));
    memset(locks, 0, count * sizeof(*locks));
    for (i = 0; i < count; i++) {
        order[i] = &list[i];
        locks[i].fd = -1;
    }
    /* Порядок — ПОРЯДОК СТРОК ВВОДА, а не сортировка: снято пробами
     * build/minigit-19_probe_m.log — при «create main (есть) + create main/x»
     * git сообщает про main («reference already exists»), а при обратном
     * порядке строк — про main/x (D/F). Порядок локов при этом тот же: снимает
     * строку, пришедшую раньше. */
    for (i = 0; i < count; i++) {
        if ((order[i]->verb == REF_VERB_DELETE
             || (order[i]->has_new && hex_is_null(order[i]->new_hex)))
            && packed_has(dir, order[i]->target)) {
            needs_packed = 1;
            break;
        }
    }
    if (needs_packed && packed_lock_take(ctx) != 0) {
        free(order);
        free(locks);
        return fail_code;
    }
    /* Лок и проверка — по строке за раз, в порядке ввода: первый отказ по
     * строке и становится ответом (пробы P5, M1, probe_m). Взятые раньше локи
     * при отказе снимаются. */
    for (i = 0; i < count; i++) {
        if (ref_lock_take(dir, order[i]->target, ctx, order[i]->name,
                          &locks[i]) != 0) {
            rc = fail_code;
            break;
        }
        taken++;
        if (change_check(store, lazy, dir, order[i], ctx, &code) != 0) {
            rc = code;
            break;
        }
    }
    if (rc == 0) {
        /* Срез 28: старое значение каждой ссылки снимается ДО записи (журнал
         * пишется по нему), затем запись, затем журналы. */
        old_values = xmalloc(count * 41);
        for (i = 0; i < count; i++) {
            if (!lazy_find(lazy, order[i]->target, strlen(order[i]->target),
                           old_values + i * 41))
                memcpy(old_values + i * 41, reflog_null_hex, 41);
        }
        for (i = 0; i < count; i++)
            ref_git_apply(dir, order[i], &locks[i], ctx);
        for (i = 0; i < count; i++) {
            int deleted = order[i]->verb == REF_VERB_DELETE
                          || (order[i]->has_new
                              && hex_is_null(order[i]->new_hex));

            reflog_after_update(order[i]->name, order[i]->target,
                                old_values + i * 41,
                                deleted ? reflog_null_hex
                                        : order[i]->new_hex,
                                deleted, msg);
        }
        free(old_values);
    }
    /* Лок-файлов после команды не остаётся — ни при успехе (запись забрал
     * rename), ни при отказе (P5, L6, M1). */
    for (i = 0; i < taken; i++)
        ref_lock_drop(dir, order[i]->target, &locks[i]);
    if (needs_packed)
        packed_lock_drop();
    free(order);
    free(locks);
    return rc;
}
/* Значение из токена --stdin: 0 — пустой токен (нулевое значение), 1 — 40 hex
 * в out, -1 — мусор. */
static int parse_value(struct store *store, const char *dir,
                       const unsigned char *input, uint64_t start,
                       uint64_t token_len, char out[41])
{
    if (token_len == 0) {
        memset(out, '0', 40);
        out[40] = '\0';
        return 0;
    }
    return ref_value_hex(store, dir, (const char *)input + start, token_len,
                         out) ? 1 : -1;
}

/* Слово команды --stdin совпало с ожидаемым (длина и байты). */
static int word_matches(const unsigned char *input, size_t len,
                        const char *word)
{
    return strlen(word) == len && memcmp(input, word, len) == 0;
}

/* Короткое имя уже лежит НА ДИСКЕ свободным файлом: тогда git сообщает не
 * «cannot process …», а отказ файловой системы («'<короткое>' exists; cannot
 * create '<длинное>'») — проверка D/F в git_path_prepare даёт тот же текст
 * (пробы J, L: update/delete родителя + создание потомка). */
static int loose_ref_file_exists(const char *dir, const char *name)
{
    char *path = join_path(dir, name);
    struct stat st;
    int yes = lstat(path, &st) == 0 && S_ISREG(st.st_mode);

    free(path);
    return yes;
}

/* Имя a — КАТАЛОГ имени b: a короче, b начинается с a и следующим байтом у b
 * стоит '/' («refs/heads/a» и «refs/heads/a/b»). Такой парой git отвергает
 * транзакцию, где одна ссылка лежит на пути другой (пробы I, J). */
static int ref_name_dir_of(const char *a, size_t a_len, const char *b,
                           size_t b_len)
{
    return b_len > a_len && b[a_len] == '/' && memcmp(a, b, a_len) == 0;
}

/* Следующий токен строки [.., line_end): разделитель — ровно один пробел
 * (пустой токен между двумя пробелами возможен, проба BC). *cursor стоит на
 * разделителе или на конце строки. 1 — токен есть, 0 — больше нет. */
static int stdin_token(const unsigned char *input, uint64_t *cursor,
                       uint64_t line_end, uint64_t *start, uint64_t *len)
{
    uint64_t from;
    uint64_t to;

    if (*cursor >= line_end)
        return 0;
    from = input[*cursor] == ' ' ? *cursor + 1 : *cursor;
    to = from;
    while (to < line_end && input[to] != ' ')
        to++;
    *start = from;
    *len = to - from;
    *cursor = to;
    return 1;
}

/* Токен, завершённый NUL (форма --stdin -z, срез 31): граница — конец ввода.
 * 0 — токена нет (ввод кончился), как «unexpected end of input» у git. */
static int stdin_token_nul(const unsigned char *input, uint64_t total,
                           uint64_t *cursor, uint64_t *start,
                           uint64_t *len)
{
    uint64_t from = *cursor;
    uint64_t to = from;

    if (from >= total)
        return 0;
    while (to < total && input[to] != '\0')
        to++;
    *start = from;
    *len = to - from;
    *cursor = to < total ? to + 1 : total;
    return 1;
}
/* update-ref --stdin: одна транзакция.
 *   фаза 1 — разбор всех строк (синтаксис, имя, значения, повторы имён);
 *   фаза 2 — проверка всех изменений по состоянию хранилища, без записи;
 *   фаза 3 — запись.
 * Любая ошибка на первых двух фазах означает "ничего не записано" — так же
 * ведёт себя git (пробы N13, N14). */
/* Применить список изменений: в .git — локи по порядку имён, проверка под
 * локом и запись под ним; в своём хранилище — проверка всех, затем запись.
 * Код возврата — как у формы --stdin: 128 при отказе, 0 при успехе
 * (срез 31: общая часть обеих форм ввода — строк и NUL-токенов). */
static int update_ref_apply_list(struct store *store, struct lazy_refs *lazy,
                                 const char *dir, struct ref_change *list,
                                 size_t count, const char *msg)
{
    int code = 128;
    size_t i;

    if (backend == BACKEND_GIT)
        return update_ref_apply_git(store, lazy, dir, list, count,
                                    REF_CTX_STDIN, msg);
    for (i = 0; i < count; i++)
        if (change_check(store, lazy, dir, &list[i], REF_CTX_STDIN, &code) != 0)
            return code;
    {
        char *old_values = xmalloc(count * 41);

        for (i = 0; i < count; i++) {
            if (!lazy_find(lazy, list[i].target, strlen(list[i].target),
                           old_values + i * 41))
                memcpy(old_values + i * 41, reflog_null_hex, 41);
        }
        for (i = 0; i < count; i++)
            change_apply(dir, &list[i], REF_CTX_STDIN);
        for (i = 0; i < count; i++) {
            int deleted = list[i].verb == REF_VERB_DELETE
                          || (list[i].has_new && hex_is_null(list[i].new_hex));

            reflog_after_update(list[i].name, list[i].target,
                                old_values + i * 41,
                                deleted ? reflog_null_hex : list[i].new_hex,
                                deleted, msg);
        }
        free(old_values);
    }
    return 0;
}

/* ---- срез 31: update-ref --stdin -z ------------------------------------
 *
 * Долг C-7. Формы ввода (-z) сняты пробами build/s31probe_u.log, v:
 *   * токены разделены NUL; КОМАНДА с именем ссылки — один токен
 *     («update refs/heads/x»), операнды — отдельные токены;
 *   * update: <new> обязателен, <old> ОБЯЗАТЕЛЕН как токен (пустой значит
 *     «без сверки») — при обрыве ввода «unexpected end of input when reading
 *     <old-oid>» (U2, U3); create: только <new> (U9); delete и verify —
 *     <old> обязателен так же (U5, U6);
 *   * пустой токен вместо команды — «fatal: empty command in input» (U8);
 *     неизвестное слово — «fatal: unknown command: <токен>» (U1);
 *   * значения разрешаются как у --stdin без -z (имена ссылок и сокращённые
 *     SHA принимаются, V1-V4); нулевой <old> у update — «ссылка не должна
 *     существовать» (V5, V6), у delete — «delete <имя>: zero <old-oid>»
 *     (V14); <new> из нулей — удаление (V7);
 *   * «option no-deref» — единственная команда option, которую знает
 *     --stdin (V17: запись идёт в саму символическую ссылку); start,
 *     prepare, commit, abort — команды транзакции, их мини-гит не ведёт
 *     (честный отказ 129), verify — тоже (C-7 их не требует). */
static int update_ref_stdin_z(struct store *store, struct lazy_refs *lazy,
                              const char *dir, const char *msg, int no_deref)
{
    static const char *const verbs[] = { "update", "create", "delete" };
    struct ref_change *list = NULL;
    size_t count = 0;
    size_t cap = 0;
    uint64_t len = 0;
    unsigned char *input = read_fd_all(STDIN_FILENO, &len);
    uint64_t pos = 0;
    size_t i;
    int code = 128;

    if (input == NULL)
        fatal("cannot read standard input: %s", strerror(errno));
    while (pos < len) {
        char name_buf[4096];
        uint64_t token_end = pos;
        uint64_t cmd_end;
        uint64_t cursor;
        struct ref_change *change;
        int verb = -1;
        int kind;

        while (token_end < len && input[token_end] != '\0')
            token_end++;
        if (pos == token_end) {
            fputs("fatal: empty command in input\n", stderr);
            goto done;
        }
        cmd_end = pos;
        while (cmd_end < token_end && input[cmd_end] != ' ')
            cmd_end++;
        /* «option no-deref» — единственная команда option в --stdin (пробы
         * V16/V17); незнакомый аргумент — «fatal: option unknown: <арг>»
         * (G18). Токен целиком содержит и глагол, и аргумент. */
        if (word_matches(input + pos, (size_t)(cmd_end - pos), "option")) {
            uint64_t arg_at = cmd_end;
            uint64_t arg_len;

            while (arg_at < token_end && input[arg_at] == ' ')
                arg_at++;
            arg_len = token_end - arg_at;
            if (word_matches(input + arg_at, (size_t)arg_len, "no-deref")) {
                no_deref = 1;
                pos = token_end < len ? token_end + 1 : len;
                continue;
            }
            fprintf(stderr, "fatal: option unknown: %.*s\n",
                    (int)arg_len, (const char *)input + arg_at);
            goto done;
        }
        {
            size_t word = (size_t)(cmd_end - pos);

            for (i = 0; i < sizeof(verbs) / sizeof(verbs[0]); i++)
                if (strlen(verbs[i]) == word
                    && memcmp(verbs[i], input + pos, word) == 0)
                    verb = (int)i;
        }
        if (verb < 0) {
            fprintf(stderr, "fatal: unknown command: %.*s\n",
                    (int)(token_end - pos), (const char *)input + pos);
            goto done;
        }
        cursor = cmd_end;
        while (cursor < token_end && input[cursor] == ' ')
            cursor++;
        if (cursor >= token_end) {
            /* Команда без имени: у git это тоже «unknown command», потому
             * что токен целиком не совпал с глаголом (U1). */
            fprintf(stderr, "fatal: unknown command: %.*s\n",
                    (int)(token_end - pos), (const char *)input + pos);
            goto done;
        }
        {
            size_t name_len = (size_t)(token_end - cursor);

            if (name_len >= sizeof(name_buf)) {
                fprintf(stderr, "fatal: invalid ref format: %.*s\n",
                        (int)name_len, (const char *)input + cursor);
                goto done;
            }
            memcpy(name_buf, input + cursor, name_len);
            name_buf[name_len] = '\0';
            if (!ref_name_ok(name_buf, name_len)) {
                fprintf(stderr, "fatal: invalid ref format: %s\n", name_buf);
                goto done;
            }
            if (verb == REF_VERB_DELETE
                && !ref_name_under_refs(name_buf, name_len)) {
                fprintf(stderr,
                        "fatal: refusing to update ref with bad name '%s'\n",
                        name_buf);
                goto done;
            }
        }
        for (i = 0; i < count; i++) {
            if (strcmp(list[i].name, name_buf) == 0) {
                fprintf(stderr,
                        "fatal: multiple updates for ref '%s' not allowed\n",
                        name_buf);
                goto done;
            }
        }
        if (count == cap) {
            cap = cap > 0 ? cap * 2 : 16;
            list = xrealloc(list, cap * sizeof(*list));
        }
        change = &list[count];
        memset(change, 0, sizeof(*change));
        count++;
        change->verb = verb;
        change->name = xstrdup(name_buf);
        change->target = xstrdup(name_buf);   /* разворот — после разбора */
        pos = token_end < len ? token_end + 1 : len;
        /* <new> — обязательный ТОКЕН для update и create. */
        if (verb != REF_VERB_DELETE) {
            uint64_t start;
            uint64_t tok_len;

            if (!stdin_token_nul(input, len, &pos, &start, &tok_len)) {
                fprintf(stderr, "fatal: %s %s: unexpected end of input when "
                                "reading <new-oid>\n", verbs[verb], name_buf);
                goto done;
            }
            kind = parse_value(store, dir, input, start, tok_len,
                               change->new_hex);
            if (kind < 0) {
                fprintf(stderr, "fatal: %s %s: invalid <new-oid>: %.*s\n",
                        verbs[verb], name_buf, (int)tok_len,
                        (const char *)input + start);
                goto done;
            }
            change->has_new = 1;
            if (verb == REF_VERB_CREATE && hex_is_null(change->new_hex)) {
                fprintf(stderr, "fatal: create %s: zero <new-oid>\n",
                        name_buf);
                goto done;
            }
        }
        /* <old> — обязательный ТОКЕН у update и delete: пустой значит «без
         * сверки». У create операнд только <new> (пробы U9, U10: лишний
         * токен после create — уже следующая команда). */
        if (verb != REF_VERB_CREATE) {
            uint64_t start;
            uint64_t tok_len;

            if (!stdin_token_nul(input, len, &pos, &start, &tok_len)) {
                fprintf(stderr, "fatal: %s %s: unexpected end of input when "
                                "reading <old-oid>\n", verbs[verb], name_buf);
                goto done;
            }
            if (tok_len > 0) {
                kind = parse_value(store, dir, input, start, tok_len,
                                   change->old_hex);
                if (kind < 0) {
                    fprintf(stderr,
                            "fatal: %s %s: invalid <old-oid>: %.*s\n",
                            verbs[verb], name_buf, (int)tok_len,
                            (const char *)input + start);
                    goto done;
                }
                /* Нулевой <old> у delete git отвергает отдельным текстом
                 * (проба V14), у update нули значат «ссылки быть не должно». */
                if (verb == REF_VERB_DELETE
                    && hex_is_null(change->old_hex)) {
                    fprintf(stderr, "fatal: delete %s: zero <old-oid>\n",
                            name_buf);
                    goto done;
                }
                change->has_old = 1;
            }
        }
    }
    /* Разворот символических ссылок — после разбора: «option no-deref»
     * действует на весь ввод (у git — на транзакцию). */
    if (!no_deref) {
        for (i = 0; i < count; i++) {
            char *resolved = ref_effective_name(dir, list[i].name);

            free(list[i].target);
            list[i].target = resolved;
        }
    }
    code = update_ref_apply_list(store, lazy, dir, list, count, msg);
done:
    for (i = 0; i < count; i++) {
        free(list[i].name);
        free(list[i].target);
    }
    free(list);
    free(input);
    return code;
}
static int update_ref_stdin(struct store *store, struct lazy_refs *lazy,
                            const char *dir, const char *msg, int no_deref)
{
    static const char *const verbs[] = { "update", "create", "delete" };
    struct ref_change *list = NULL;
    size_t count = 0;
    size_t cap = 0;
    uint64_t len = 0;
    unsigned char *input = read_fd_all(STDIN_FILENO, &len);
    uint64_t pos = 0;
    size_t i;
    int code = 128;

    if (input == NULL)
        fatal("cannot read standard input: %s", strerror(errno));
    while (pos < len) {
        char name_buf[4096];
        uint64_t line_end = pos;
        uint64_t cmd_end = pos;
        uint64_t cursor;
        uint64_t start = 0;
        uint64_t token_len = 0;
        struct ref_change *change;
        int verb = -1;
        int kind;
        int eol;

        while (line_end < len && input[line_end] != '\n')
            line_end++;
        eol = line_end < len;
        if (pos == line_end) {
            fputs("fatal: empty command in input\n", stderr);
            goto done;
        }
        if (input[pos] == ' ' || input[pos] == '\t') {
            /* Текст строки печатается вместе с её завершающим переводом
             * строки, а fatal добавляет свой — на выходе два перевода, как у
             * git (пробы AT, BA/BB). */
            fprintf(stderr, "fatal: whitespace before command: %.*s%s\n",
                    (int)(line_end - pos), (const char *)input + pos,
                    eol ? "\n" : "");
            goto done;
        }
        while (cmd_end < line_end && input[cmd_end] != ' ')
            cmd_end++;
        if (cmd_end < line_end) {
            size_t word = (size_t)(cmd_end - pos);

            for (i = 0; i < sizeof(verbs) / sizeof(verbs[0]); i++)
                if (strlen(verbs[i]) == word
                    && memcmp(verbs[i], input + pos, word) == 0)
                    verb = (int)i;
        }
        if (verb < 0) {
            size_t word = 0;

            while (pos + word < line_end && input[pos + word] != ' ')
                word++;
            /* Срез 31: «option no-deref» — единственная команда option, которую
             * знает --stdin (проба V16/V17: запись идёт в саму символическую
             * ссылку). Незнакомый аргумент — «fatal: option unknown: <арг>»
             * (проба G18). Строка целиком проверяется ДО того, как разбор
             * пойдёт дальше. */
            if (word_matches(input + pos, word, "option")) {
                uint64_t arg_at = pos + word;
                uint64_t arg_len;

                while (arg_at < line_end && input[arg_at] == ' ')
                    arg_at++;
                arg_len = line_end - arg_at;
                if (word_matches(input + arg_at, (size_t)arg_len, "no-deref")) {
                    no_deref = 1;
                    pos = line_end + 1;
                    continue;
                }
                fprintf(stderr, "fatal: option unknown: %.*s\n",
                        (int)arg_len, (const char *)input + arg_at);
                goto done;
            }
            /* Прочие команды --stdin, которых нет в gitsignals: честный отказ,
             * а не «unknown command» — так в сообщении видно, что это не
             * опечатка вызывающего. */
            if (word_matches(input + pos, word, "verify")
                || word_matches(input + pos, word, "start")
                || word_matches(input + pos, word, "prepare")
                || word_matches(input + pos, word, "commit")
                || word_matches(input + pos, word, "abort")
                || word_matches(input + pos, word, "symref-update")
                || word_matches(input + pos, word, "symref-create")
                || word_matches(input + pos, word, "symref-delete")
                || word_matches(input + pos, word, "symref-verify")) {
                char what[64];

                snprintf(what, sizeof(what), "update-ref --stdin command '%.*s'",
                         (int)word, (const char *)input + pos);
                unsupported(what, "only update/create/delete are implemented; "
                                  "gitsignals.sh uses these three");
            }
            fprintf(stderr, "fatal: unknown command: %.*s%s\n",
                    (int)(line_end - pos), (const char *)input + pos,
                    eol ? "\n" : "");
            goto done;
        }
        cursor = cmd_end;
        if (!stdin_token(input, &cursor, line_end, &start, &token_len)
            || token_len == 0) {
            /* Пустой первый аргумент: у git это "missing <ref>" (проба BC). */
            fprintf(stderr, "fatal: %s: missing <ref>\n", verbs[verb]);
            goto done;
        }
        if (token_len >= sizeof(name_buf)) {
            fprintf(stderr, "fatal: invalid ref format: %.*s\n",
                    (int)token_len, (const char *)input + start);
            goto done;
        }
        memcpy(name_buf, input + start, token_len);
        name_buf[token_len] = '\0';
        if (!ref_name_ok(name_buf, (size_t)token_len)) {
            fprintf(stderr, "fatal: invalid ref format: %s\n", name_buf);
            goto done;
        }
        /* Удаление git делает только в refs/ (проба AQ: "delete REFS/heads/zz"
         * — "refusing to update ref with bad name"), а запись с именем вне
         * refs/ кладёт в каталог хранилища рядом с refs/ (проба K1) — мини-гит
         * пишет такой свободный файл так же, и читатель его не видит, как и
         * у git. */
        if (verb == REF_VERB_DELETE
            && !ref_name_under_refs(name_buf, (size_t)token_len)) {
            fprintf(stderr,
                    "fatal: refusing to update ref with bad name '%s'\n",
                    name_buf);
            goto done;
        }
        for (i = 0; i < count; i++) {
            /* Два изменения одной ссылки git отвергает уже при разборе
             * (проба AH: create + delete одного имени). */
            if (strlen(list[i].name) == token_len
                && memcmp(list[i].name, name_buf, token_len) == 0) {
                fprintf(stderr,
                        "fatal: multiple updates for ref '%s' not allowed\n",
                        name_buf);
                goto done;
            }
        }
        /* D/F внутри ОДНОЙ транзакции (.git): git отвергает пару «<имя>» и
         * «<имя>/…», и ТЕКСТ зависит от того, какое имя пришло позже (пробы
         * I, J): новый длиннее — отказ разбора без обёртки, новый короче —
         * отказ лока. Проверка идёт ДО взятия локов, поэтому после отказа не
         * остаётся ни лок-файлов, ни созданных каталогов. У своего хранилища
         * такой пары не бывает: там ссылка — строка списка, а не путь. */
        if (backend == BACKEND_GIT) {
            size_t j;
            int conflict = 0;

            for (j = 0; j < count && conflict == 0; j++) {
                if (loose_ref_file_exists(dir, list[j].name)
                    || loose_ref_file_exists(dir, name_buf))
                    break;      /* приоритет у отказа файловой системы */
                if (ref_name_dir_of(list[j].name, strlen(list[j].name),
                                    name_buf, (size_t)token_len)) {
                    fprintf(stderr, "fatal: cannot process '%s' and '%s' at "
                                    "the same time\n", list[j].name, name_buf);
                    conflict = 1;
                } else if (ref_name_dir_of(name_buf, (size_t)token_len,
                                           list[j].name,
                                           strlen(list[j].name))) {
                    ref_fail(REF_CTX_STDIN, name_buf,
                             "cannot lock ref '%s': cannot process '%s' and "
                             "'%s' at the same time", name_buf, name_buf,
                             list[j].name);
                    conflict = 1;
                }
            }
            if (conflict)
                goto done;
        }
        if (count == cap) {
            cap = cap > 0 ? cap * 2 : 16;
            list = xrealloc(list, cap * sizeof(*list));
        }
        change = &list[count];
        memset(change, 0, sizeof(*change));
        count++;
        change->verb = verb;
        change->name = xstrdup(name_buf);
        change->target = xstrdup(name_buf);   /* разворот — после разбора */
        if (verb == REF_VERB_DELETE) {
            /* Старое значение у delete необязательно, но если ввод кончился без
             * перевода строки, дочитать строку нельзя — git сообщает об этом
             * отдельным текстом (проба delete-eof). */
            if (cursor >= line_end && !eol) {
                fprintf(stderr, "fatal: delete %s: unexpected end of input "
                                "when reading <old-oid>\n", name_buf);
                goto done;
            }
            if (stdin_token(input, &cursor, line_end, &start, &token_len)) {
                kind = parse_value(store, dir, input, start, token_len,
                                   change->old_hex);
                if (kind < 0) {
                    fprintf(stderr,
                            "fatal: delete %s: invalid <old-oid>: %.*s\n",
                            name_buf, (int)token_len,
                            (const char *)input + start);
                    goto done;
                }
                if (kind == 0 || hex_is_null(change->old_hex)) {
                    fprintf(stderr, "fatal: delete %s: zero <old-oid>\n",
                            name_buf);
                    goto done;
                }
                change->has_old = 1;
            }
        } else {
            if (!stdin_token(input, &cursor, line_end, &start, &token_len)) {
                fprintf(stderr, "fatal: %s %s: missing <new-oid>\n",
                        verbs[verb], name_buf);
                goto done;
            }
            kind = parse_value(store, dir, input, start, token_len,
                               change->new_hex);
            if (kind < 0) {
                fprintf(stderr, "fatal: %s %s: invalid <new-oid>: %.*s\n",
                        verbs[verb], name_buf, (int)token_len,
                        (const char *)input + start);
                goto done;
            }
            change->has_new = 1;
            if (verb == REF_VERB_CREATE && hex_is_null(change->new_hex)) {
                fprintf(stderr, "fatal: create %s: zero <new-oid>\n",
                        name_buf);
                goto done;
            }
            if (verb == REF_VERB_UPDATE && cursor >= line_end && !eol) {
                fprintf(stderr, "fatal: update %s: unexpected end of input "
                                "when reading <old-oid>\n", name_buf);
                goto done;
            }
            if (verb == REF_VERB_UPDATE
                && stdin_token(input, &cursor, line_end, &start, &token_len)) {
                kind = parse_value(store, dir, input, start, token_len,
                                   change->old_hex);
                if (kind < 0) {
                    fprintf(stderr,
                            "fatal: update %s: invalid <old-oid>: %.*s\n",
                            name_buf, (int)token_len,
                            (const char *)input + start);
                    goto done;
                }
                change->has_old = 1;
            }
        }
        if (cursor < line_end) {
            /* Лишний текст после значений, вместе с завершающим переводом
             * строки (пробы CA, upd3). */
            fprintf(stderr, "fatal: %s %s: extra input: %.*s%s\n",
                    verbs[verb], name_buf, (int)(line_end - cursor),
                    (const char *)input + cursor, eol ? "\n" : "");
            goto done;
        }
        if (!eol) {
            /* Строка без завершающего перевода строки — лишний ввод: git
             * дочитать её не может (пробы AI, nonl-create). */
            fprintf(stderr, "fatal: %s %s: extra input: \n", verbs[verb],
                    name_buf);
            goto done;
        }
        pos = line_end + 1;
    }
    /* Разворот символических ссылок — после разбора: «option no-deref»
     * действует на весь ввод (у git — на транзакцию). */
    if (!no_deref) {
        for (i = 0; i < count; i++) {
            char *resolved = ref_effective_name(dir, list[i].name);

            free(list[i].target);
            list[i].target = resolved;
        }
    }
    code = update_ref_apply_list(store, lazy, dir, list, count, msg);
done:
    for (i = 0; i < count; i++) {
        free(list[i].name);
        free(list[i].target);
    }
    free(list);
    free(input);
    return code;
}
/* Одна ссылка одной командой: update-ref <ref> <new> [<old>] и
 * update-ref -d <ref> [<old>]. */
static int update_ref_one(struct store *store, struct lazy_refs *lazy,
                          const char *dir, int delete_mode, const char *name,
                          const char *new_arg, const char *old_arg,
                          const char *msg, int no_deref)
{
    struct ref_change change;
    int ctx = delete_mode ? REF_CTX_DELETE : REF_CTX_UPDATE;
    int code = 0;

    memset(&change, 0, sizeof(change));
    change.verb = delete_mode ? REF_VERB_DELETE : REF_VERB_UPDATE;
    /* Порядок как у git: сначала значения, потом имя (проба BF: на плохом
     * имени с мусорным значением git печатает про значение). */
    if (!delete_mode) {
        if (!ref_value_hex(store, dir, new_arg, strlen(new_arg),
                           change.new_hex)) {
            fprintf(stderr, "fatal: %s: not a valid SHA1\n", new_arg);
            return 128;
        }
        change.has_new = 1;
    }
    if (old_arg != NULL) {
        if (!ref_value_hex(store, dir, old_arg, strlen(old_arg),
                           change.old_hex)) {
            fprintf(stderr, "fatal: %s: not a valid old SHA1\n", old_arg);
            return 128;
        }
        change.has_old = 1;
    }
    if (!ref_name_ok(name, strlen(name))
        || (delete_mode && !ref_name_under_refs(name, strlen(name)))) {
        if (delete_mode) {
            fprintf(stderr,
                    "error: refusing to update ref with bad name '%s'\n", name);
            return 1;
        }
        fprintf(stderr, "fatal: update_ref failed for ref '%s': refusing to "
                        "update ref with bad name '%s'\n", name, name);
        return 128;
    }
    change.name = xstrdup(name);
    /* --no-deref: имя цели — само имя, символическая ссылка получает 40 hex
     * (срез 31, проба F19). */
    change.target = no_deref ? xstrdup(name) : ref_effective_name(dir, name);
    if (backend == BACKEND_GIT) {
        /* .git: лок-файл, проверка под ним и запись через rename. */
        code = update_ref_apply_git(store, lazy, dir, &change, 1, ctx, msg);
        free(change.name);
        free(change.target);
        return code;
    }
    if (change_check(store, lazy, dir, &change, ctx, &code) != 0) {
        free(change.name);
        free(change.target);
        return code;
    }
    {
        char old_hex[41];
        int deleted = change.verb == REF_VERB_DELETE
                      || (change.has_new && hex_is_null(change.new_hex));

        if (!lazy_find(lazy, change.target, strlen(change.target), old_hex))
            memcpy(old_hex, reflog_null_hex, 41);
        change_apply(dir, &change, ctx);
        reflog_after_update(change.name, change.target, old_hex,
                            deleted ? reflog_null_hex : change.new_hex,
                            deleted, msg);
    }
    free(change.name);
    free(change.target);
    return 0;
}

/* minigit update-ref <ref> <new> [<old>] | -d <ref> [<old>] | --stdin
 *
 * Флаги git, которых нет в gitsignals, отвечают честным отказом 129:
 * --no-deref (запись sha прямо в символическую ссылку), -z (ввод через NUL),
 * --batch-updates/-0 (пакетная форма), --create-reflog (журнала ссылок у
 * мини-гита нет). -m <причина> и --deref принимаются: причина живёт только в
 * reflog, а разыменование — обычное поведение. */
static int cmd_update_ref(int argc, char **argv)
{
    const char *args[3];
    const char *dir = refs_root();   /* у .git — общий каталог репозитория */
    const char *reason = NULL;
    struct store store;
    struct lazy_refs lazy;
    int delete_mode = 0;
    int stdin_mode = 0;
    int nul_sep = 0;            /* -z: токены --stdin завершаются NUL */
    int no_deref = 0;           /* --no-deref: писать в саму ссылку */
    int batch_updates = 0;      /* -0/--batch-updates: только с --stdin */
    int end_opts = 0;
    int nargs = 0;
    int i;
    int rc;

    for (i = 0; i < argc; i++) {
        char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--stdin") == 0) {
            stdin_mode = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "-d") == 0) {
            delete_mode = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "-m") == 0) {
            if (i + 1 >= argc) {
                fputs("error: switch `m' requires a value\n", stderr);
                usage_update_ref();
                return 129;
            }
            /* Срез 28: прикладной текст записи журнала. Пустой -m git
             * отвергает до всякой работы (проба A5). */
            if (argv[i + 1][0] == '\0') {
                fputs("fatal: Refusing to perform update with empty "
                      "message.\n", stderr);
                return 128;
            }
            reason = argv[i + 1];
            i++;
            continue;
        }
        if (!end_opts && strncmp(arg, "-m", 2) == 0 && arg[2] != '\0') {
            /* слипшаяся форма «-m<текст>»: у git значение — ВСЁ после «-m»,
             * включая знак «=» (проба 06-dashed-msg: «-m='a   b  c'» даёт
             * сообщение «=a b c»). */
            reason = arg + 2;
            continue;
        }
        /* Срез 31 (долг C-7): --no-deref пишет sha В САМУ символическую ссылку
         * (проба F19: файл refs/heads/sym1 получает 40 hex, цель не тронута). */
        if (!end_opts && strcmp(arg, "--deref") == 0) {
            no_deref = 0;
            continue;
        }
        if (!end_opts && strcmp(arg, "--no-deref") == 0) {
            no_deref = 1;
            continue;
        }
        /* -z: аргументы --stdin завершаются NUL (проба U). Без --stdin у git
         * это usage и 129 (E8, F22). */
        if (!end_opts && strcmp(arg, "-z") == 0) {
            nul_sep = 1;
            continue;
        }
        /* -0/--batch-updates без --stdin — «fatal: --batch-updates can only be
         * used with --stdin», код 128 (F23). С --stdin мини-гиту этот флаг
         * ничего не добавляет: пакетная форма и так одна транзакция. */
        if (!end_opts && (strcmp(arg, "-0") == 0
                          || strcmp(arg, "--batch-updates") == 0)) {
            batch_updates = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--no-batch-updates") == 0) {
            batch_updates = 0;
            continue;
        }
        /* --create-reflog принуждает журнал к записи и при
         * core.logAllRefUpdates=false (G5); --no-create-reflog снимает только
         * принуждение — ключ конфигурации главнее (G7). */
        if (!end_opts && strcmp(arg, "--create-reflog") == 0) {
            ref_force_reflog = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--no-create-reflog") == 0) {
            ref_force_reflog = 0;
            continue;
        }
        if (!end_opts && strcmp(arg, "-h") == 0) {
            usage_update_ref_full(stdout);
            return 129;
        }
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "error: unknown option `%s'\n", skip_dashes(arg));
            usage_update_ref();
            return 129;
        }
        if (nargs == 3) {
            usage_update_ref();
            return 129;
        }
        args[nargs++] = arg;
    }
    if (stdin_mode) {
        if (nargs != 0 || delete_mode) {
            usage_update_ref();
            return 129;
        }
        store_open_refs(&store, dir);
        lazy_reset(&lazy, dir);
        if (nul_sep)
            rc = update_ref_stdin_z(&store, &lazy, dir, reason, no_deref);
        else
            rc = update_ref_stdin(&store, &lazy, dir, reason, no_deref);
        lazy_release(&lazy);
        close(store.idx_fd);
        close(store.bin_fd);
        return rc;
    }
    /* -z без --stdin — usage и 129, как у git (E8, F22); -0 без --stdin —
     * отдельный текст и 128 (F23). */
    if (nul_sep) {
        usage_update_ref_full(stderr);
        return 129;
    }
    if (batch_updates) {
        fputs("fatal: --batch-updates can only be used with --stdin\n",
              stderr);
        return 128;
    }
    if (delete_mode) {
        if (nargs != 1 && nargs != 2) {
            usage_update_ref();
            return 129;
        }
        store_open_refs(&store, dir);
        lazy_reset(&lazy, dir);
        rc = update_ref_one(&store, &lazy, dir, 1, args[0], NULL,
                            nargs == 2 ? args[1] : NULL, reason, no_deref);
        lazy_release(&lazy);
        close(store.idx_fd);
        close(store.bin_fd);
        return rc;
    }
    if (nargs != 2 && nargs != 3) {
        usage_update_ref();
        return 129;
    }
    store_open_refs(&store, dir);
    lazy_reset(&lazy, dir);
    rc = update_ref_one(&store, &lazy, dir, 0, args[0], args[1],
                        nargs == 3 ? args[2] : NULL, reason, no_deref);
    lazy_release(&lazy);
    close(store.idx_fd);
    close(store.bin_fd);
    return rc;
}

/* ---- срез 19: pack-refs ------------------------------------------------
 *
 * Упаковка свободных ссылок в packed-refs — последняя форма записи ссылок,
 * которую зовёт gitsignals.sh (строка 3188: "git pack-refs --all" сразу перед
 * gc). Правила сняты пробами настоящего git 2.53.0
 * (build/minigit7_probe_{a,b,c,d,e,f,g}); файл пишется БАЙТ В БАЙТ так, как
 * его пишет git:
 *
 *   # pack-refs with: peeled fully-peeled sorted <перевод строки>
 *   <40 hex> <имя><перевод строки>
 *   ^<40 hex><перевод строки>  — только если объект ссылки annotated tag;
 *                          значение — итог разворачивания всей цепочки тегов;
 *
 * разделитель — один пробел, порядок строк — побайтовый strcmp по имени,
 * хвост — перевод строки последней строки (шапка 46 байт, пустой файл — тоже
 * она).
 *
 * Источники ссылок — свободные файлы refs/ и сводный refs.list сервера
 * ("<40 hex><TAB><имя>"): на продакшн-хранилище (objects.idx + objects.bin +
 * refs.list, каталога refs/ нет вовсе) ссылки живут ТОЛЬКО там, и pack-refs
 * без него был бы молчаливым no-op. Приоритет при слиянии имён: свободный
 * файл > refs.list > существующий packed-refs. После записи строки упакованных
 * имён из refs.list вычёркиваются (файл остаётся индексом НЕупакованного;
 * пустой refs.list — нормальное состояние), свободные файлы упакованных ссылок
 * сносятся — читатель всё упакованное берёт из packed-refs.
 *
 * Что пакуется (пробы D8, D10): --all — все ссылки из свободных файлов под
 * refs/ и из refs.list;
 * без флагов — ТОЛЬКО свободные refs/tags/ (текст git --help про "refs that
 * are already packed" с поведением 2.53.0 расходится — снято пробой).
 * Символические ссылки (HEAD, refs/remotes/origin/HEAD) не пакуются, HEAD не
 * попадает в файл никогда. Свободные файлы упакованных ссылок сносятся
 * (по умолчанию; --no-prune оставляет их), пустые каталоги остаются — как у
 * git. Записи существующего packed-refs сохраняются, свободный файл
 * перекрывает запись по тому же имени (проба B5).
 *
 * Отказы, снятые пробами: свободный файл с мусором вместо 40 hex ("zzzz",
 * "945", 41 hex, пустой) молча пропускается и остаётся на месте (C3);
 * годные 40 hex без объекта — строка "error: <имя> does not point to a valid
 * object!" на stderr, КОД 0, файл остаётся (B2, F2); тег с отсутствующей
 * целью пакуется без peeled-строки и без ошибки (C4).
 *
 * Ритуал записи — как в срезе 18: временный файл .mgtmp.<pid>.<n> в корне
 * хранилища и rename (атомарность для читателя), без lock/reflog/fsync.
 * Порядок: сначала packed-refs, потом снос свободных файлов — оборванная на
 * полпути команда оставляет свободный файл, а он приоритетнее packed-refs,
 * поэтому читатель видит прежнее значение.
 *
 * refs.list — не только источник, но и то, что правится: строки упакованных
 * имён из него вычёркиваются одной записью (write_atomic). Читатель смотрит
 * свободный файл, packed-refs и refs.list — объединение источников не меняется.
 */

static void usage_pack_refs(void)
{
    fputs("usage: " PROGRAM " pack-refs [--all] [--prune|--no-prune]\n",
          stderr);
}

/* Шапка файла packed-refs — 46 байт вместе с переводом строки (проба C1:
 * пустое хранилище даёт ровно её; пробел перед переводом строки — часть
 * шапки). */
#define PACKED_HEADER "# pack-refs with: peeled fully-peeled sorted \n"


/* Источник записи: чем больше, тем выше приоритет при слиянии имён —
 * свободный файл > refs.list сервера > существующий packed-refs. DEAD —
 * запись выбыла (объекта нет): не пакуется и не сносится. */
enum {
    PACK_SRC_PACKED,            /* запись существующего packed-refs */
    PACK_SRC_LIST,              /* строка refs.list сервера */
    PACK_SRC_LOOSE,             /* свободный файл refs/… */
    PACK_SRC_DEAD
};

/* Одна запись будущего packed-refs. */
struct pack_entry {
    char *name;         /* имя ссылки целиком (refs/…) */
    char hex[41];       /* 40 hex значения и NUL */
    char peeled[41];    /* значение ^-строки; пусто — строки нет */
    int source;         /* PACK_SRC_* */
};

struct pack_list {
    struct pack_entry *items;
    size_t count;
    size_t cap;
};

static struct pack_entry *pack_push(struct pack_list *list, const char *name,
                                    size_t name_len, const char hex[41],
                                    int source)
{
    struct pack_entry *entry;

    if (list->count == list->cap) {
        list->cap = list->cap > 0 ? list->cap * 2 : 16;
        list->items = xrealloc(list->items,
                               list->cap * sizeof(*list->items));
    }
    entry = &list->items[list->count++];
    entry->name = xmalloc(name_len + 1);
    memcpy(entry->name, name, name_len);
    entry->name[name_len] = '\0';
    memcpy(entry->hex, hex, 41);
    entry->peeled[0] = '\0';
    entry->source = source;
    return entry;
}

/* Порядок строк — побайтовый strcmp по имени (пробы B1, D7: A < a < a-b <
 * a.b < a0 < aB; t-1 < t/1). При совпадении имени первой идёт запись с
 * большим приоритетом (свободный файл > refs.list > packed-refs): она
 * выигрывает при слиянии, её свободный файл и сносим после записи. */
static int pack_entry_cmp(const void *left, const void *right)
{
    const struct pack_entry *a = (const struct pack_entry *)left;
    const struct pack_entry *b = (const struct pack_entry *)right;
    int order = strcmp(a->name, b->name);

    if (order != 0)
        return order;
    return b->source - a->source;
}


/* Записи существующего packed-refs — перебором ядра (refs_next_packed_s),
 * как в чтении ссылок: разбора строк в C нет, peeled-строки ядро
 * пропускает. Значения нормализуются в нижний hex. */
static void pack_load_old(struct pack_list *list, const char *dir)
{
    char *path = join_path(dir, "packed-refs");
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    uint64_t cursor = 0;

    free(path);
    if (content == NULL)
        return;
    for (;;) {
        refs_next_packed_s_request request;
        struct kernel_packed_ref packed;
        unsigned char bin[20];
        char normalized[41];

        request.packed = (uint64_t)(uintptr_t)content;
        request.len = len;
        request.cursor = (uint64_t)(uintptr_t)&cursor;
        request.out = (uint64_t)(uintptr_t)&packed;
        if (refs_next_packed_s(&request) != 1)
            break;
        if (sha_hex_to_bin((const char *)(uintptr_t)packed.hex, bin) == 1) {
            normalized[40] = '\0';
            if (sha_bin_to_hex(bin, normalized) == 1)
                pack_push(list, (const char *)(uintptr_t)packed.name,
                          (size_t)packed.name_len, normalized,
                          PACK_SRC_PACKED);
        }
    }
    free(content);
}

/* Свободные ссылки под refs/ — обходом каталогов, как refs_load_dir.
 * Кандидат — файл, который ядро разбирает как 40 hex (ref_parse_loose_s, вид
 * 1) и чьё имя проходит ref_name_valid; символические ссылки и мусор
 * пропускаются молча (пробы C3, C8, C9). Без --all пакуются только
 * refs/tags/ (проба D10). */
static void pack_collect_loose(struct pack_list *list, const char *path,
                               const char *prefix, int all_mode)
{
    DIR *handle = opendir(path);
    struct dirent *item;

    if (handle == NULL)
        return;
    while ((item = readdir(handle)) != NULL) {
        char *child;
        char *name;
        struct stat st;

        if (strcmp(item->d_name, ".") == 0 || strcmp(item->d_name, "..") == 0)
            continue;
        child = join_path(path, item->d_name);
        name = prefix[0] != '\0' ? join_path(prefix, item->d_name)
                                 : xstrdup(item->d_name);
        if (lstat(child, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                pack_collect_loose(list, child, name, all_mode);
            } else if (S_ISREG(st.st_mode)) {
                uint64_t len = 0;
                unsigned char *content = read_file_if_exists(child, &len);

                if (content != NULL) {
                    unsigned char bin[20];
                    const char *target = NULL;
                    size_t target_len = 0;
                    size_t name_len = strlen(name);
                    char hex[41];

                    hex[40] = '\0';
                    if (parse_loose_ref(content, len, bin, &target,
                                        &target_len) == 1
                        && ref_name_valid(name, name_len) == 1
                        && sha_bin_to_hex(bin, hex) == 1
                        && (all_mode
                            || (name_len > 10
                                && memcmp(name, "refs/tags/", 10) == 0)))
                        pack_push(list, name, name_len, hex,
                                  PACK_SRC_LOOSE);
                    free(content);
                }
            }
        }
        free(child);
        free(name);
    }
    closedir(handle);
}



/* Строки refs.list сервера ("<40 hex><TAB><имя>") — второй законный источник
 * ссылок: на продакшн-хранилище каталога refs/ нет вовсе, и ссылки живут
 * только здесь. Приоритет ниже свободного файла и выше существующего
 * packed-refs (см. PACK_SRC_*). Имена проверяет ref_name_valid — мусор и
 * HEAD (у него нет "/") не пакуются; без --all берутся только refs/tags/. */
static void pack_load_list(struct pack_list *list, const char *dir,
                           int all_mode)
{
    char *path = join_path(dir, "refs.list");
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    uint64_t pos = 0;

    free(path);
    if (content == NULL)
        return;
    while (pos < len) {
        uint64_t end = pos;

        while (end < len && content[end] != '\n')
            end++;
        if (end > pos + 41
            && (content[pos + 40] == '\t' || content[pos + 40] == ' ')) {
            const char *name = (const char *)content + pos + 41;
            size_t name_len = (size_t)(end - pos - 41);
            unsigned char bin[20];
            char hex[41];

            hex[40] = '\0';
            if (ref_name_valid(name, name_len) == 1
                && sha_hex_to_bin((const char *)content + pos, bin) == 1
                && sha_bin_to_hex(bin, hex) == 1
                && (all_mode
                    || (name_len > 10
                        && memcmp(name, "refs/tags/", 10) == 0)))
                pack_push(list, name, name_len, hex, PACK_SRC_LIST);
        }
        pos = end + 1;
    }
    free(content);
}

/* Имя есть среди упакованных? Список отсортирован qsort-ом, повторов нет —
 * двоичный поиск. */
static int pack_name_find(const struct pack_entry *items, size_t count,
                          const char *name, size_t name_len)
{
    char buffer[4096];
    size_t low = 0;
    size_t high = count;

    if (name_len == 0 || name_len >= sizeof(buffer))
        return 0;
    memcpy(buffer, name, name_len);
    buffer[name_len] = '\0';
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        int order = strcmp(items[mid].name, buffer);

        if (order == 0)
            return 1;
        if (order < 0)
            low = mid + 1;
        else
            high = mid;
    }
    return 0;
}

/* Вычеркнуть из refs.list строки упакованных имён: файл остаётся индексом
 * НЕупакованных ссылок (читатель всё упакованное берёт из packed-refs, а
 * update-ref завёл бы лишнюю строку). Пустой refs.list — нормальное
 * состояние после упаковки; файла нет — создавать нечего. Остальные строки
 * копируются байт в байт, запись — та же (tmp + rename). */
static void list_drop_packed(const char *dir, const struct pack_entry *final,
                             size_t count)
{
    char *path = join_path(dir, "refs.list");
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    struct bytebuf out;
    uint64_t pos = 0;
    int dropped = 0;

    if (content == NULL) {
        free(path);
        return;
    }
    memset(&out, 0, sizeof(out));
    while (pos < len) {
        uint64_t end = pos;

        while (end < len && content[end] != '\n')
            end++;
        if (end > pos + 41
            && (content[pos + 40] == '\t' || content[pos + 40] == ' ')
            && pack_name_find(final, count, (const char *)content + pos + 41,
                              (size_t)(end - pos - 41))) {
            dropped = 1;
            pos = end + 1;
            continue;
        }
        bytebuf_add(&out, content + pos,
                    (size_t)(end - pos) + (end < len ? 1 : 0));
        pos = end + 1;
    }
    free(content);
    if (dropped)
        write_atomic(dir, path, out.data, out.len);
    free(out.data);
    free(path);
}
/* Убрать опустевшие каталоги после сноса ссылки — как git: снимаются
 * каталоги глубже первого уровня (refs/heads/topic, refs/remotes/origin), а
 * сами refs/, refs/heads, refs/tags и прочие refs/<имя> остаются (проба A,
 * раздел 3; стенд 23 сверяет наборы каталогов побайтово). */
static void rmdir_empty_parents(const char *dir, const char *name)
{
    char *rel = xstrdup(name);
    char *slash = strrchr(rel, '/');

    while (slash != NULL) {
        char *path;
        const char *p;
        size_t slashes = 0;

        *slash = '\0';          /* каталог, в котором лежал файл */
        for (p = rel; *p != '\0'; p++)
            if (*p == '/')
                slashes++;
        if (slashes < 2)
            break;              /* refs/heads, refs/tags — остаются */
        path = join_path(dir, rel);
        if (rmdir(path) != 0) {
            free(path);
            break;              /* каталог не пуст — выше снимать нечего */
        }
        free(path);
        slash = strrchr(rel, '/');
    }
    free(rel);
}
/* minigit pack-refs [--all] [--prune|--no-prune]
 *
 * Формы и коды — пробы A, C5, C6. Флагов, которых нет в gitsignals
 * (--auto, --include/--exclude с шаблонами), мини-гит не знает — честный
 * отказ 129. -h/--help — тоже отказ со своим usage (у git usage уходит на
 * stdout с тем же кодом 129; расхождение названо в отчёте среза). */
static int cmd_pack_refs(int argc, char **argv)
{
    const char *dir = refs_root();   /* у .git — общий каталог репозитория */
    struct store store;
    struct pack_list list;
    struct pack_entry *final;
    size_t final_count = 0;
    unsigned char *peel_buf = NULL;
    size_t peel_cap = 0;
    struct bytebuf body;
    int all_mode = 0;
    int prune = 1;
    int end_opts = 0;
    size_t i;
    int k;

    for (k = 0; k < argc; k++) {
        char *arg = argv[k];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--all") == 0) {
            all_mode = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--prune") == 0) {
            prune = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--no-prune") == 0) {
            prune = 0;
            continue;
        }
        if (!end_opts && (strcmp(arg, "--auto") == 0
                          || strcmp(arg, "--include") == 0
                          || strcmp(arg, "--no-include") == 0
                          || strcmp(arg, "--exclude") == 0
                          || strcmp(arg, "--no-exclude") == 0)) {
            char what[64];

            snprintf(what, sizeof(what), "option '%s'", arg);
            unsupported(what, "not needed by gitsignals");
        }
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "error: unknown option `%s'\n", skip_dashes(arg));
            usage_pack_refs();
            return 129;
        }
        usage_pack_refs();      /* лишний аргумент: у git usage и 129 */
        return 129;
    }
    memset(&list, 0, sizeof(list));
    store_open_refs(&store, dir);
    pack_load_old(&list, dir);
    pack_load_list(&list, dir, all_mode);
    {
        char *refs_path = join_path(dir, "refs");

        pack_collect_loose(&list, refs_path, "refs", all_mode);
        free(refs_path);
    }
    /* Объект каждой НЕупакованной ссылки обязан быть в хранилище: у git иначе
     * строка "error: <имя> does not point to a valid object!" на stderr, КОД
     * 0, а ссылка остаётся свободной (пробы B2, F2). Для строк refs.list —
     * то же правило: такая строка не пакуется и из списка не уходит. */
    for (i = 0; i < list.count; i++) {
        struct kernel_idx_entry found;

        if (list.items[i].source == PACK_SRC_PACKED)
            continue;
        store_lookup(&store, list.items[i].hex, &found);
        if (found.found != 1) {
            fprintf(stderr, "error: %s does not point to a valid object!\n",
                    list.items[i].name);
            list.items[i].source = PACK_SRC_DEAD;
        }
    }

    /* Выбывшие убираются из списка до сортировки: они не пакуются, не
     * сносятся и не мешают записи того же имени из packed-refs. */
    {
        size_t keep = 0;

        for (i = 0; i < list.count; i++) {
            if (list.items[i].source == PACK_SRC_DEAD) {
                free(list.items[i].name);
                continue;
            }
            if (keep != i)
                list.items[keep] = list.items[i];
            keep++;
        }
        list.count = keep;
    }
    if (list.count > 1)                  /* qsort(NULL, 0) — UB по стандарту */
        qsort(list.items, list.count, sizeof(*list.items), pack_entry_cmp);
    /* Слияние: при совпадении имени первым идёт источник с большим
     * приоритетом (свободный файл > refs.list > packed-refs) — он и
     * выигрывает, остальные записи того же имени отбрасываются. */
    final = xmalloc((list.count > 0 ? list.count : 1) * sizeof(*final));
    for (i = 0; i < list.count; i++) {
        if (final_count > 0
            && strcmp(final[final_count - 1].name, list.items[i].name) == 0) {
            free(list.items[i].name);
            continue;
        }
        final[final_count++] = list.items[i];
    }
    free(list.items);
    /* peeled-строка: только у ссылок на annotated tag, значение — итог
     * разворачивания всей цепочки тегов (ядро, odb_resolve_deref_s). Нет
     * объекта, оборвана цепочка или это не тег — строки нет (проба C4). */
    for (i = 0; i < final_count; i++) {
        struct kernel_idx_entry info;

        store_lookup(&store, final[i].hex, &info);
        if (info.found == 1 && info.type == OBJ_TAG) {
            char peeled[41];
            unsigned type = 0;

            if (resolve_deref(&store, final[i].hex, peeled, &type,
                              &peel_buf, &peel_cap) == 1)
                memcpy(final[i].peeled, peeled, 41);
        }
    }
    memset(&body, 0, sizeof(body));
    bytebuf_add(&body, PACKED_HEADER, strlen(PACKED_HEADER));
    for (i = 0; i < final_count; i++) {
        bytebuf_add(&body, final[i].hex, 40);
        bytebuf_add(&body, " ", 1);
        bytebuf_add(&body, final[i].name, strlen(final[i].name));
        bytebuf_add(&body, "\n", 1);
        if (final[i].peeled[0] != '\0') {
            bytebuf_add(&body, "^", 1);
            bytebuf_add(&body, final[i].peeled, 40);
            bytebuf_add(&body, "\n", 1);
        }
    }
    /* У .git файл переписывается через packed-refs.lock и rename (тексты
     * отказа и код — как у git, проба Q4), у своего хранилища — write_atomic. */
    packed_write(dir, body.data, body.len, REF_CTX_PLAIN);
    free(body.data);
    /* Снос свободных файлов — только тех, что упакованы. Пустые каталоги
     * глубже первого уровня убираются (как у git, проба A, раздел 3). */
    if (prune) {
        for (i = 0; i < final_count; i++) {
            char *path;

            if (final[i].source != PACK_SRC_LOOSE)
                continue;
            path = join_path(dir, final[i].name);
            if (unlink(path) != 0 && errno != ENOENT)
                fatal("cannot delete '%s': %s", path, strerror(errno));
            free(path);
            rmdir_empty_parents(dir, final[i].name);
        }
    }
    /* Строки упакованных имён из refs.list вычёркиваются: файл остаётся
     * индексом неупакованных ссылок (пустой — нормальное состояние). */
    list_drop_packed(dir, final, final_count);
    for (i = 0; i < final_count; i++)
        free(final[i].name);
    free(final);
    free(peel_buf);
    close(store.idx_fd);
    close(store.bin_fd);
    free(store.idx);
    free(store.table);
    free(store.idx_path);
    free(store.bin_path);
    return 0;
}


/* ============ срез 31: fast-import, count-objects, fsck ==================
 *
 * Три последние команды замера gitsignals. Подъязык потока взят из
 * gitsignals.sh (fi_flush, store_save, ct_add, ver_record): только
 *   commit <ref>
 *   committer <имя> <адрес> <эпоха> <пояс>
 *   data <len> + ровно len байт (+ необязательный перевод строки)
 *   from <sha> | from <ref>^0        (строка может отсутствовать)
 *   M 100644 inline <имя> + data <len>
 * и флаг --quiet. Всё остальное — честный отказ (129) с причиной, кроме
 * случаев, где git и сам отказывает: там повторён его текст и код 128.
 *
 * Поведение снято пробами настоящего git 2.53.0 (LC_ALL=C):
 *   build/minigit-20_probe_a.log — базовый поток: автор по умолчанию равен
 *     коммиттеру (имя, адрес и дата целиком), тело коммита — «tree»,
 *     «parent», «author», «committer», пустая строка и сообщение КАК ЕСТЬ
 *     (перевод строки после data потоком не считается — это разделитель);
 *     объекты на потоке формы gitsignals у git СВОБОДНЫЕ (count-objects
 *     6 objects, in-pack 0);
 *   build/minigit-20_probe_b.log — нет committer: «expected committer but
 *     didn't get one» (128); несуществующий from: «not a valid commit: <sha>»
 *     (128) и НИ ОДНОГО объекта; битый data в середине потока (128) —
 *     объекты УСПЕВШИХ коммитов остаются свободными, ссылки не меняются
 *     (применяются только в конце потока); повторный импорт того же потока
 *     идемпотентен (тот же SHA, код 0); без --quiet — блок статистики;
 *     M <режим> <sha> <имя> (не inline) поддержан; «commit main» (имя без
 *     refs/) git принимает и пишет .git/main;
 *   build/minigit-20_probe_d.log — M inline a/b создаёт вложенные деревья,
 *     from <ref>^0 разыменовывает, data 0 — пустое сообщение, два коммита в
 *     один ref в одном потоке дают цепочку; git пишет reflog
 *     (.git/logs/refs/…), мини-гит журнала не пишет (срез 30);
 *   build/minigit-20_probe_e.log — порог «свободные/пак» у fast-import: до
 *     100 объектов свободные, от 101 — пак (n=98 → 100 свободных, n=99 →
 *     in-pack 101); --force снимает проверку «новая вершина содержит старую»;
 *   build/minigit-20_probe_f.log — точные тексты отказов (имя ветки, ident,
 *     M, from), count-objects -H и -v;
 *   build/minigit-20_probe_g.log — точные байты «broken link from  tree …» /
 *     «              to  blob …» (тип выровнен вправо в 6 знаков, между
 *     «from» и типом два пробела), висячие commit/tag;
 *   build/minigit-20_probe_h.log — нормализация ident (пустое имя даёт два
 *     пробела подряд, лишние пробелы в дате — отказ), «blob not found» и
 *     «corrupt mode» с ТЕКСТОМ ВСЕЙ строки потока.
 *
 * Расхождения, названные осознанно (в отчёте среза):
 *   * git пишет .git/fast_import_crash_<pid> и reflog — мини-гит не пишет ни
 *     того, ни другого (reflog — решение среза 30, crash-отчёт — нет такого
 *     механизма);
 *   * имя без refs/ и HEAD как цель commit — отказ 129 (у git пишется
 *     .git/<имя>); 
 *   * порядок строк «dangling» у git — обход его хеш-таблицы, у мини-гита —
 *     по возрастанию SHA (на потоках gitsignals fsck зовётся с --no-dangling);
 *   * крупный поток (больше 100 объектов) git пакует, мини-гит всегда пишет
 *     свободные объекты: на потоках формы gitsignals расхождения нет.
 */

/* Перепись свободных объектов .git и кэш тела кэшируются на процесс
 * (git_loose_possible, git_objects_scan, git_object_load). Запись объекта
 * делает их неверными: на пустом репозитории кэш отвечает «свободных нет»,
 * и только что записанный объект выглядел бы несуществующим (поймано
 * стендом: цепочка коммитов теряла базу, update-ref — «nonexistent
 * object»). Сброс — после записи объекта и после импорта. */
static void git_object_cache_reset(void)
{
    git_loose_seen = -1;
    git_cache_ready = 0;
    free(git_keys);
    git_keys = NULL;
    git_keys_count = 0;
    git_keys_ready = 0;
}

/* ---- деревья в памяти: база + правки M (с подкаталогами, как у git) ---- */

struct fi_tree;

struct fi_node {
    char *name;
    size_t name_len;
    unsigned mode;
    char hex[41];               /* SHA листа или дерева */
    struct fi_tree *sub;        /* != NULL — каталог */
};

struct fi_tree {
    struct fi_node *items;
    size_t count;
    size_t cap;
};

/* Порядок записей дерева — base_name_compare git: побайтовое сравнение
 * имён, а при общем префиксе каталог считается именем с «/» на конце. */
static int fi_node_cmp(const void *left, const void *right)
{
    const struct fi_node *a = (const struct fi_node *)left;
    const struct fi_node *b = (const struct fi_node *)right;
    size_t len = a->name_len < b->name_len ? a->name_len : b->name_len;
    int cmp = memcmp(a->name, b->name, len);
    unsigned char ca;
    unsigned char cb;

    if (cmp != 0)
        return cmp;
    ca = a->name_len > len ? (unsigned char)a->name[len]
                           : (a->mode == 040000 ? (unsigned char)'/' : 0);
    cb = b->name_len > len ? (unsigned char)b->name[len]
                           : (b->mode == 040000 ? (unsigned char)'/' : 0);
    return (int)ca - (int)cb;
}

static struct fi_node *fi_node_find(struct fi_tree *tree, const char *name,
                                    size_t name_len)
{
    size_t i;

    for (i = 0; i < tree->count; i++) {
        if (tree->items[i].name_len == name_len
            && memcmp(tree->items[i].name, name, name_len) == 0)
            return &tree->items[i];
    }
    return NULL;
}

static struct fi_node *fi_node_add(struct fi_tree *tree, const char *name,
                                   size_t name_len)
{
    struct fi_node *node;

    if (tree->count == tree->cap) {
        tree->cap = tree->cap > 0 ? tree->cap * 2 : 8;
        tree->items = xrealloc(tree->items, tree->cap * sizeof(*tree->items));
    }
    node = &tree->items[tree->count++];
    memset(node, 0, sizeof(*node));
    node->name = xmalloc(name_len + 1);
    memcpy(node->name, name, name_len);
    node->name[name_len] = '\0';
    node->name_len = name_len;
    return node;
}

static void fi_tree_free(struct fi_tree *tree)
{
    size_t i;

    for (i = 0; i < tree->count; i++) {
        free(tree->items[i].name);
        if (tree->items[i].sub != NULL) {
            fi_tree_free(tree->items[i].sub);
            free(tree->items[i].sub);
        }
    }
    free(tree->items);
    memset(tree, 0, sizeof(*tree));
}

/* Тело дерева из хранилища в узлы. Дерева нет — набор пуст. */
static void fi_tree_load(struct store *store, const char *hex,
                         struct fi_tree *tree)
{
    struct kernel_idx_entry entry;
    unsigned char *buf = NULL;
    size_t cap = 0;
    uint64_t len;
    uint64_t pos = 0;

    memset(tree, 0, sizeof(*tree));
    if (hex == NULL || hex[0] == '\0')
        return;
    store_lookup(store, hex, &entry);
    if (entry.found != 1 || entry.type != OBJ_TREE)
        return;
    len = store_body(store, hex, entry.size, &buf, &cap);
    while (pos < len) {
        unsigned mode = 0;
        int digits = 0;
        uint64_t name_start;
        uint64_t name_end;
        char node_hex[41];
        struct fi_node *node;

        while (pos < len && buf[pos] >= '0' && buf[pos] <= '7') {
            mode = mode * 8 + (unsigned)(buf[pos] - '0');
            digits++;
            pos++;
        }
        if (digits == 0 || pos >= len || buf[pos] != ' ')
            break;
        pos++;
        name_start = pos;
        while (pos < len && buf[pos] != '\0')
            pos++;
        if (pos + 21 > len)
            break;
        name_end = pos;
        pos++;                  /* NUL после имени */
        if (sha_bin_to_hex(buf + pos, node_hex) != 1)
            break;
        node_hex[40] = '\0';
        pos += 20;
        node = fi_node_add(tree, (const char *)(buf + name_start),
                           (size_t)(name_end - name_start));
        node->mode = mode;
        memcpy(node->hex, node_hex, 41);
    }
    free(buf);
}

/* Вставить запись по пути: каталоги на пути создаются и грузятся из
 * базового дерева лениво (у gitsignals пути плоские, но git принимает и
 * «a/b» — проба D6). */
static void fi_tree_put(struct store *store, struct fi_tree *tree,
                        const char *path, size_t path_len, unsigned mode,
                        const char *hex, const char *line_text)
{
    const char *slash = (const char *)memchr(path, '/', path_len);
    struct fi_node *node;

    if (slash == NULL) {
        node = fi_node_find(tree, path, path_len);
        if (node == NULL) {
            node = fi_node_add(tree, path, path_len);
        } else if (node->sub != NULL) {
            fi_tree_free(node->sub);
            free(node->sub);
            node->sub = NULL;
        }
        node->mode = mode;
        memcpy(node->hex, hex, 41);
        return;
    }
    if ((size_t)(slash - path) == 0 || (size_t)(slash - path) + 1 >= path_len)
        fatal("invalid path in filechange command: %s", line_text);
    {
        size_t head_len = (size_t)(slash - path);
        struct fi_node *dir = fi_node_find(tree, path, head_len);

        if (dir == NULL) {
            dir = fi_node_add(tree, path, head_len);
            dir->hex[0] = '\0';
        } else if (dir->sub == NULL && dir->hex[0] != '\0'
                   && (dir->mode & 040000) == 0) {
            fatal("invalid path in filechange command: %s", line_text);
        }
        if (dir->sub == NULL) {
            struct fi_tree *sub = xmalloc(sizeof(*sub));

            fi_tree_load(store, dir->hex[0] != '\0' ? dir->hex : NULL, sub);
            dir->sub = sub;
        }
        dir->mode = 040000;
        fi_tree_put(store, dir->sub, slash + 1,
                    path_len - head_len - 1, mode, hex, line_text);
    }
}

/* Записать дерево в хранилище: поддеревья раньше (их SHA нужны записям),
 * затем записи в порядке git. Возвращает SHA в out. */
static void fi_tree_write(struct store *store, struct fi_tree *tree,
                          char out[41], uint64_t *count)
{
    struct bytebuf buf;
    size_t i;

    memset(&buf, 0, sizeof(buf));
    for (i = 0; i < tree->count; i++) {
        if (tree->items[i].sub != NULL) {
            char sub_hex[41];

            fi_tree_write(store, tree->items[i].sub, sub_hex, count);
            memcpy(tree->items[i].hex, sub_hex, 41);
            tree->items[i].mode = 040000;
        }
    }
    if (tree->count > 1)
        qsort(tree->items, tree->count, sizeof(*tree->items), fi_node_cmp);
    for (i = 0; i < tree->count; i++) {
        unsigned char bin[20];
        char head[32];
        int head_len;

        head_len = snprintf(head, sizeof(head), "%o ", tree->items[i].mode);
        if (head_len <= 0 || (size_t)head_len >= sizeof(head))
            fatal("tree entry header is too long");
        bytebuf_add(&buf, head, (size_t)head_len);
        bytebuf_add(&buf, tree->items[i].name, tree->items[i].name_len);
        bytebuf_add(&buf, "", 1);
        if (sha_hex_to_bin(tree->items[i].hex, bin) != 1)
            fatal("cannot parse object name %s", tree->items[i].hex);
        bytebuf_add(&buf, bin, sizeof(bin));
    }
    object_sha_hex(OBJ_TREE, buf.data, (uint64_t)buf.len, out);
    object_write(store, OBJ_TREE, buf.data, (uint64_t)buf.len, out);
    if (count != NULL)
        (*count)++;
    free(buf.data);
}


/* ---- разбор потока fast-import ---- */

struct fi_stream {
    const unsigned char *data;
    uint64_t len;
    uint64_t pos;
};

/* Строка до перевода строки; 1 — есть, 0 — поток кончился. */
static int fi_next_line(struct fi_stream *s, const char **line,
                        size_t *line_len)
{
    uint64_t start = s->pos;
    uint64_t end;

    if (start >= s->len)
        return 0;
    end = start;
    while (end < s->len && s->data[end] != '\n')
        end++;
    *line = (const char *)(s->data + start);
    *line_len = (size_t)(end - start);
    s->pos = end < s->len ? end + 1 : end;
    return 1;
}

/* Первое слово строки совпало с word и дальше пробел или конец. */
static int fi_word_is(const char *line, size_t line_len, const char *word)
{
    size_t len = strlen(word);

    if (line_len < len || memcmp(line, word, len) != 0)
        return 0;
    return line_len == len || line[len] == ' ';
}

/* Хвост строки после слова и одного пробела. */
static void fi_rest(const char *line, size_t line_len, const char *word,
                    const char **rest, size_t *rest_len)
{
    size_t len = strlen(word);

    *rest = line + len;
    *rest_len = line_len - len;
    if (*rest_len > 0 && **rest == ' ') {
        (*rest)++;
        (*rest_len)--;
    }
}

/* Копия строки потока с NUL — для текстов отказов. */
static char *fi_text(const char *line, size_t line_len)
{
    char *text = xmalloc(line_len + 1);

    memcpy(text, line, line_len);
    text[line_len] = '\0';
    return text;
}

/* «data <len>» + ровно len байт + необязательный перевод строки. */
static void fi_data(struct fi_stream *s, const char *line, size_t line_len,
                    const unsigned char **out, uint64_t *out_len)
{
    uint64_t n = 0;
    size_t i;
    int bad = 0;

    if (line_len < 6 || memcmp(line, "data ", 5) != 0)
        bad = 1;
    for (i = 5; !bad && i < line_len; i++) {
        if (line[i] < '0' || line[i] > '9') {
            bad = 1;
            break;
        }
        if (n > ((uint64_t)INT64_MAX - 9) / 10) {
            bad = 1;
            break;
        }
        n = n * 10 + (uint64_t)(line[i] - '0');
    }
    if (bad) {
        char *text = fi_text(line, line_len);

        fatal("expected 'data n' command, found: %s", text);
    }
    if (s->len - s->pos < n)
        fatal("EOF in data (%" PRIuMAX " bytes remaining)",
              (uintmax_t)(n - (s->len - s->pos)));
    *out = s->data + s->pos;
    *out_len = n;
    s->pos += n;
    if (s->pos < s->len && s->data[s->pos] == '\n')
        s->pos++;               /* необязательный перевод строки после data */
}

/* Пояс «+ЧЧММ» / «-ЧЧММ» ровно из пяти знаков (1 — годен). */
static int fi_tz_ok(const char *text)
{
    if (text[0] != '+' && text[0] != '-')
        return 0;
    if (text[1] < '0' || text[1] > '9' || text[2] < '0' || text[2] > '9'
        || text[3] < '0' || text[3] > '9' || text[4] < '0' || text[4] > '9')
        return 0;
    return ((text[1] - '0') * 10 + (text[2] - '0')) <= 24;
}

/* Сырой ident fast-import: «<имя> <<адрес>> <эпоха> <пояс>» (дата — сырая,
 * как в объекте). На выход — нормализованная строка «имя <адрес> эпоха пояс»;
 * имя может быть пустым (git печатает тогда два пробела подряд, проба H1).
 * Тексты отказов — git 2.53.0 дословно (пробы F2, H1). */
static char *fi_parse_ident(const char *raw, size_t raw_len)
{
    char *text = fi_text(raw, raw_len);
    size_t lt = raw_len;
    size_t gt = raw_len;
    size_t name_len;
    size_t i;
    size_t at;
    int64_t when = 0;
    char tz[6];
    char *result;
    size_t need;

    for (i = 0; i < raw_len; i++) {
        if (raw[i] == '<') {
            lt = i;
            break;
        }
    }
    if (lt == raw_len) {
        fprintf(stderr, "fatal: missing < in ident string: %s\n", text);
        exit(128);
    }
    for (i = raw_len; i > lt; i--) {
        if (raw[i - 1] == '>') {
            gt = i - 1;
            break;
        }
    }
    if (gt == raw_len) {
        fprintf(stderr, "fatal: missing > in ident string: %s\n", text);
        exit(128);
    }
    name_len = lt;
    if (name_len > 0 && raw[name_len - 1] == ' ')
        name_len--;
    at = gt + 1;
    if (at < raw_len && raw[at] == ' ')
        at++;
    {
        const char *tail = text + at;
        size_t tail_len = raw_len - at;
        size_t k = 0;
        int overflow = 0;
        int ok;

        while (k < tail_len && tail[k] >= '0' && tail[k] <= '9') {
            if (when > (INT64_MAX - 9) / 10) {
                overflow = 1;
                break;
            }
            when = when * 10 + (int64_t)(tail[k] - '0');
            k++;
        }
        ok = !overflow && k > 0 && k < tail_len && tail[k] == ' '
             && tail_len - k == 6 && fi_tz_ok(tail + k + 1);
        if (!ok) {
            fprintf(stderr, "fatal: invalid raw date \"%s\" in ident: %s\n",
                    tail, text);
            exit(128);
        }
        memcpy(tz, tail + k + 1, 5);
        tz[5] = '\0';
    }
    need = name_len + (gt - lt + 1) + 48;
    result = xmalloc(need);
    snprintf(result, need, "%.*s %.*s %lld %s", (int)name_len, text,
             (int)(gt - lt + 1), text + lt, (long long)when, tz);
    free(text);
    return result;
}

/* Режим записи, который принимает git fast-import (0100644, 0100755,
 * 0120000, 0160000, 040000). Прочее — «corrupt mode». */
static int fi_mode_ok(unsigned mode)
{
    return mode == 040000 || mode == 0100644 || mode == 0100755
           || mode == 0120000 || mode == 0160000;
}

/* Слово типа для записи дерева по режиму — как печатает git в «<тип> not
 * found» (проба H2: «blob not found: M 100644 <sha> f»). */
static const char *fi_mode_type(unsigned mode)
{
    if (mode == 040000)
        return "tree";
    if (mode == 0160000)
        return "commit";
    return "blob";
}

/* ---- ветки потока ---- */

struct fi_branch {
    char *name;
    char tip[41];
    int has_tip;
};

static struct fi_branch *fi_branch_get(struct fi_branch **list,
                                       size_t *count, size_t *cap,
                                       const char *name, size_t name_len)
{
    size_t i;
    struct fi_branch *entry;

    for (i = 0; i < *count; i++) {
        if (strlen((*list)[i].name) == name_len
            && memcmp((*list)[i].name, name, name_len) == 0)
            return &(*list)[i];
    }
    if (*count == *cap) {
        *cap = *cap > 0 ? *cap * 2 : 8;
        *list = xrealloc(*list, *cap * sizeof(**list));
    }
    entry = &(*list)[(*count)++];
    memset(entry, 0, sizeof(*entry));
    entry->name = xmalloc(name_len + 1);
    memcpy(entry->name, name, name_len);
    entry->name[name_len] = '\0';
    return entry;
}


/* Дерево коммита по его SHA (для базы правок M); пустая строка — нет. */
static void fi_base_tree(struct store *store, const char *commit_hex,
                         char out[41])
{
    struct kernel_idx_entry entry;
    unsigned char *buf = NULL;
    size_t cap = 0;
    uint64_t len;
    unsigned char tree20[20];

    out[0] = '\0';
    store_lookup(store, commit_hex, &entry);
    if (entry.found != 1)
        return;
    len = store_body(store, commit_hex, entry.size, &buf, &cap);
    if (commit_tree_sha(buf, len, tree20) == 1 && sha_bin_to_hex(tree20, out) == 1)
        out[40] = '\0';
    else
        out[0] = '\0';
    free(buf);
}


/* Один блок commit: строки от «commit <ref>» до пустой строки или начала
 * следующей команды. Порядок строк git: committer, data, [from], M… —
 * разбор его принимает (from после data, проба A). */
static void fi_commit(struct store *store, const char *dir,
                      struct fi_stream *s, struct fi_branch *branch,
                      uint64_t *n_blobs, uint64_t *n_trees,
                      uint64_t *n_commits)
{
    const char *line;
    size_t line_len;
    const unsigned char *msg = NULL;
    uint64_t msg_len = 0;
    int has_msg = 0;
    int has_committer = 0;
    char *author = NULL;
    char *committer = NULL;
    char parent[41];
    int has_parent = 0;
    char base_tree[41];
    struct fi_tree tree;
    int tree_ready = 0;
    int tree_dirty = 0;

    memset(parent, 0, sizeof(parent));
    memset(base_tree, 0, sizeof(base_tree));
    memset(&tree, 0, sizeof(tree));
    /* База второго коммита в тот же ref БЕЗ from — вершина, созданная ЭТИМ
     * потоком (проба D9: цепочка, дерево накапливается). Вершину ссылки,
     * лежавшую на диске до потока, git базой НЕ берёт (проба B6: корневой
     * коммит и «not updating»). */
    if (branch->has_tip) {
        memcpy(parent, branch->tip, 41);
        has_parent = 1;
        fi_base_tree(store, parent, base_tree);
        fi_tree_load(store, base_tree[0] != '\0' ? base_tree : NULL, &tree);
        tree_ready = 1;
    }

    for (;;) {
        uint64_t line_start = s->pos;
        const char *rest;
        size_t rest_len;

        if (!fi_next_line(s, &line, &line_len))
            break;
        if (line_len == 0)
            break;              /* пустая строка закрывает блок */
        if (fi_word_is(line, line_len, "author")) {
            fi_rest(line, line_len, "author", &rest, &rest_len);
            free(author);
            author = fi_parse_ident(rest, rest_len);
            continue;
        }
        if (fi_word_is(line, line_len, "committer")) {
            fi_rest(line, line_len, "committer", &rest, &rest_len);
            free(committer);
            committer = fi_parse_ident(rest, rest_len);
            has_committer = 1;
            continue;
        }
        if (fi_word_is(line, line_len, "data")) {
            fi_data(s, line, line_len, &msg, &msg_len);
            has_msg = 1;
            continue;
        }
        if (fi_word_is(line, line_len, "from")) {
            char text[4096];
            char resolved[41];
            struct kernel_idx_entry entry;

            if (tree_dirty) {
                free(fi_text(line, line_len));
                unsupported("fast-import: 'from' after file changes",
                            "gitsignals emits 'from' before M commands");
            }
            fi_rest(line, line_len, "from", &rest, &rest_len);
            if (rest_len > 2 && memcmp(rest + rest_len - 2, "^0", 2) == 0)
                rest_len -= 2;  /* from <ref>^0 — разыменование */
            if (rest_len == 0 || rest_len >= sizeof(text))
                fatal("invalid ref name or SHA1 expression: %.*s",
                      (int)(rest_len < 200 ? rest_len : 200), rest);
            memcpy(text, rest, rest_len);
            text[rest_len] = '\0';
            if (strlen(text) == 40 && normalize_hex(text, resolved)) {
                store_lookup(store, resolved, &entry);
                if (entry.found != 1 || entry.type != OBJ_COMMIT)
                    fatal("not a valid commit: %s", text);
            } else if (!ref_value_hex(store, dir, text, strlen(text),
                                      resolved)) {
                fprintf(stderr,
                        "fatal: invalid ref name or SHA1 expression: %s\n",
                        text);
                exit(128);
            } else {
                store_lookup(store, resolved, &entry);
                if (entry.found != 1 || entry.type != OBJ_COMMIT)
                    fatal("not a valid commit: %s", resolved);
            }
            memcpy(parent, resolved, 41);
            has_parent = 1;
            if (!tree_ready) {
                fi_base_tree(store, parent, base_tree);
                fi_tree_load(store, base_tree[0] != '\0' ? base_tree : NULL,
                             &tree);
                tree_ready = 1;
            }
            continue;
        }

        if (fi_word_is(line, line_len, "M")) {
            const char *p = line + 1;
            size_t left = line_len - 1;
            unsigned mode = 0;
            int digits = 0;
            size_t k = 0;
            const char *dataref;
            size_t dataref_len;
            const char *path;
            size_t path_len;
            char sha_hex[41];
            char *line_text;

            /* Порядок проверок как у git: committer и сообщение обязаны быть
             * ДО правок — иначе отказ случается раньше, чем пишется блоб
             * (пробы N1, N2). */
            if (!has_committer)
                fatal("expected committer but didn't get one");
            if (!has_msg)
                fatal("expected 'data n' command, found: %s",
                      fi_text(line, line_len));
            if (left > 0 && *p == ' ') {
                p++;
                left--;
            }
            while (k < left && p[k] >= '0' && p[k] <= '7') {
                mode = mode * 8 + (unsigned)(p[k] - '0');
                digits++;
                k++;
            }
            line_text = fi_text(line, line_len);
            if (digits == 0 || k >= left || p[k] != ' ' || !fi_mode_ok(mode))
                fatal("corrupt mode: %s", line_text);
            k++;
            dataref = p + k;
            dataref_len = left - k;
            {
                size_t d = 0;

                while (d < dataref_len && dataref[d] != ' ')
                    d++;
                if (d == dataref_len)
                    fatal("corrupt mode: %s", line_text);
                path = dataref + d + 1;
                path_len = dataref_len - d - 1;
                dataref_len = d;
            }
            if (path_len == 0)
                fatal("invalid path in filechange command: %s", line_text);
            if (dataref_len == 6 && memcmp(dataref, "inline", 6) == 0) {
                const char *dline;
                size_t dline_len;
                const unsigned char *body;
                uint64_t body_len;

                if (!fi_next_line(s, &dline, &dline_len))
                    fatal("expected 'data n' command, found: %s", "");
                fi_data(s, dline, dline_len, &body, &body_len);
                object_sha_hex(OBJ_BLOB, body, body_len, sha_hex);
                object_write(store, OBJ_BLOB, body, body_len, sha_hex);
                (*n_blobs)++;
            } else if (dataref_len == 40) {
                char ref_hex[41];
                struct kernel_idx_entry entry;

                memcpy(ref_hex, dataref, 40);
                ref_hex[40] = '\0';
                if (!normalize_hex(ref_hex, sha_hex))
                    fatal("invalid dataref: %s", line_text);
                store_lookup(store, sha_hex, &entry);
                if (entry.found != 1)
                    fatal("%s not found: %s", fi_mode_type(mode), line_text);
            } else if (dataref_len > 0 && dataref[0] == ':') {
                free(line_text);
                unsupported("fast-import: mark reference in M",
                            "gitsignals passes a 40-hex SHA or inline");
            } else {
                fatal("invalid dataref: %s", line_text);
            }
            if (!tree_ready) {
                fi_tree_load(store, has_parent ? base_tree : NULL, &tree);
                tree_ready = 1;
            }
            tree_dirty = 1;
            fi_tree_put(store, &tree, path, path_len, mode, sha_hex,
                        line_text);
            free(line_text);
            continue;
        }
        if (fi_word_is(line, line_len, "merge"))
            unsupported("fast-import: 'merge'",
                        "gitsignals emits a single parent through 'from'");
        if (fi_word_is(line, line_len, "encoding"))
            unsupported("fast-import: 'encoding'",
                        "gitsignals does not set a commit encoding");
        if (has_committer && !has_msg)
            fatal("expected 'data n' command, found: %s",
                  fi_text(line, line_len));
        /* Строка не из блока — это следующая команда потока. */
        s->pos = line_start;
        break;
    }
    if (!has_committer)
        fatal("expected committer but didn't get one");
    if (!has_msg)
        fatal("expected 'data n' command, found: %s", "");
    if (!tree_ready)
        fi_tree_load(store, NULL, &tree);
    {
        struct bytebuf body;
        char tree_hex[41];
        char hex[41];
        const char *who = author != NULL ? author : committer;

        memset(&body, 0, sizeof(body));
        fi_tree_write(store, &tree, tree_hex, n_trees);
        commit_add_hex(&body, "tree", tree_hex);
        if (has_parent)
            commit_add_hex(&body, "parent", parent);
        bytebuf_add(&body, "author ", 7);
        bytebuf_add(&body, who, strlen(who));
        bytebuf_add(&body, "\n", 1);
        bytebuf_add(&body, "committer ", 10);
        bytebuf_add(&body, committer, strlen(committer));
        bytebuf_add(&body, "\n", 1);
        bytebuf_add(&body, "\n", 1);
        if (msg_len > 0)
            bytebuf_add(&body, msg, (size_t)msg_len);
        object_sha_hex(OBJ_COMMIT, body.data, (uint64_t)body.len, hex);
        object_write(store, OBJ_COMMIT, body.data, (uint64_t)body.len, hex);
        free(body.data);
        (*n_commits)++;
        memcpy(branch->tip, hex, 41);
        branch->has_tip = 1;
    }
    fi_tree_free(&tree);
    free(author);
    free(committer);
}


/* Достижим ли target из from_hex по родителям — проверка git «новая вершина
 * содержит старую» (проба B6: иначе warning и код 1). Набор посещённых —
 * ядром (hist_seen), своих правил обхода в C нет. */
#define FI_SEEN_BITS 12u

static int fi_reaches(struct store *store, const char *from_hex,
                      const char *target)
{
    size_t slots = (size_t)1 << FI_SEEN_BITS;
    unsigned char *table = xmalloc(slots * 24);
    char **stack = NULL;
    size_t sp = 0;
    size_t scap = 0;
    unsigned char *body = NULL;
    size_t body_cap = 0;
    int found = 0;

    memset(table, 0, slots * 24);
    scap = 8;
    stack = xmalloc(scap * sizeof(*stack));
    stack[sp++] = xstrdup(from_hex);
    while (sp > 0) {
        char *hex = stack[--sp];
        struct kernel_idx_entry entry;
        uint64_t len;
        uint64_t cursor = 0;

        if (strcmp(hex, target) == 0) {
            found = 1;
            free(hex);
            break;
        }
        store_lookup(store, hex, &entry);
        if (entry.found != 1 || entry.type != OBJ_COMMIT) {
            free(hex);
            continue;
        }
        len = store_body(store, hex, entry.size, &body, &body_cap);
        for (;;) {
            commit_next_parent_s_request request;
            struct kernel_parent parent;
            hist_seen_request seen;
            unsigned char bin[20];
            char child[41];

            request.body = (uint64_t)(uintptr_t)body;
            request.len = len;
            request.cursor = (uint64_t)(uintptr_t)&cursor;
            request.out = (uint64_t)(uintptr_t)&parent;
            if (commit_next_parent_s(&request) != 1)
                break;
            memcpy(child, (const char *)(uintptr_t)parent.hex, 40);
            child[40] = '\0';
            if (sha_hex_to_bin(child, bin) != 1)
                continue;
            seen.table = (uint64_t)(uintptr_t)table;
            seen.bits = FI_SEEN_BITS;
            memcpy(seen.sha, bin, 20);
            if (hist_seen(&seen) == 1)
                continue;
            if (sp == scap) {
                scap = scap * 2;
                stack = xrealloc(stack, scap * sizeof(*stack));
            }
            stack[sp++] = xstrdup(child);
        }
        free(hex);
    }
    while (sp > 0)
        free(stack[--sp]);
    free(stack);
    free(body);
    free(table);
    return found;
}

/* Блок статистики (без --quiet). Метки и раскладка — git 2.53.0 дословно
 * (проба B8); числа у мини-гита СВОИ: у git это его внутренние буферы и
 * таблицы, повторить их нечем, поэтому «Alloc'd objects», «marks» и память
 * печатаются нулём, а дубликаты считаются по факту. */
static void fi_print_stats(uint64_t blobs, uint64_t trees, uint64_t commits,
                           size_t branches, size_t loads, uint64_t input_len)
{
    uint64_t total = blobs + trees + commits;
    uint64_t memory = (input_len + 1023) / 1024;

    fprintf(stderr, "fast-import statistics:\n");
    fprintf(stderr, "---------------------------------------------------------------------\n");
    fprintf(stderr, "%-17s%10" PRIuMAX "\n", "Alloc'd objects:", (uintmax_t)0);
    fprintf(stderr, "%-17s%10" PRIuMAX " (%10" PRIuMAX " duplicates%18s)\n",
           "Total objects:", (uintmax_t)total, (uintmax_t)0, "");
    fprintf(stderr, "%-17s%10" PRIuMAX " (%10" PRIuMAX " duplicates%11" PRIuMAX
           " deltas of%11" PRIuMAX " attempts)\n", "      blobs  :",
           (uintmax_t)blobs, (uintmax_t)0, (uintmax_t)0, (uintmax_t)0);
    fprintf(stderr, "%-17s%10" PRIuMAX " (%10" PRIuMAX " duplicates%11" PRIuMAX
           " deltas of%11" PRIuMAX " attempts)\n", "      trees  :",
           (uintmax_t)trees, (uintmax_t)0, (uintmax_t)0, (uintmax_t)0);
    fprintf(stderr, "%-17s%10" PRIuMAX " (%10" PRIuMAX " duplicates%11" PRIuMAX
           " deltas of%11" PRIuMAX " attempts)\n", "      commits:",
           (uintmax_t)commits, (uintmax_t)0, (uintmax_t)0, (uintmax_t)0);
    fprintf(stderr, "%-17s%10" PRIuMAX " (%10" PRIuMAX " duplicates%11" PRIuMAX
           " deltas of%11" PRIuMAX " attempts)\n", "      tags   :",
           (uintmax_t)0, (uintmax_t)0, (uintmax_t)0, (uintmax_t)0);
    fprintf(stderr, "%-17s%10" PRIuMAX " (%10" PRIuMAX " loads     )\n",
           "Total branches:", (uintmax_t)branches, (uintmax_t)loads);
    fprintf(stderr, "%-17s%10" PRIuMAX " (%10" PRIuMAX " unique    )\n",
           "      marks:", (uintmax_t)0, (uintmax_t)0);
    fprintf(stderr, "%-17s%10" PRIuMAX "\n", "      atoms:", (uintmax_t)branches);
    fprintf(stderr, "%-17s%10" PRIuMAX " KiB\n", "Memory total:",
           (uintmax_t)(memory + 1));
    fprintf(stderr, "%-17s%10" PRIuMAX " KiB\n", "       pools:", (uintmax_t)memory);
    fprintf(stderr, "%-17s%10" PRIuMAX " KiB\n", "     objects:", (uintmax_t)0);
    fprintf(stderr, "---------------------------------------------------------------------\n");
    fprintf(stderr, "pack_report: getpagesize()            = %10ld\n",
           (long)sysconf(_SC_PAGESIZE));
    fprintf(stderr, "pack_report: core.packedGitWindowSize = %10ld\n", (long)0);
    fprintf(stderr, "pack_report: core.packedGitLimit      = %10" PRIuMAX "\n",
           (uintmax_t)0);
    fprintf(stderr, "pack_report: pack_used_ctr            = %10" PRIuMAX "\n",
           (uintmax_t)0);
    fprintf(stderr, "pack_report: pack_mmap_calls          = %10" PRIuMAX "\n",
           (uintmax_t)0);
    fprintf(stderr, "pack_report: pack_open_windows        = %10" PRIuMAX
           " / %10" PRIuMAX "\n", (uintmax_t)0, (uintmax_t)0);
    fprintf(stderr, "pack_report: pack_mapped              = %10" PRIuMAX
           " / %10" PRIuMAX "\n", (uintmax_t)0, (uintmax_t)0);
    fprintf(stderr, "---------------------------------------------------------------------\n");
    fprintf(stderr, "\n");
}

/* Применить вершины веток к ссылкам: как git — в КОНЦЕ потока, с проверкой
 * «новая вершина содержит старую» (warning и код 1, если не содержит и нет
 * --force; проба B6) и записью через тот же слой ссылок, что update-ref
 * (срез 30). Код 0/1/128 — как у git. */
static int fi_apply_branches(struct store *store, struct lazy_refs *lazy,
                             const char *dir, struct fi_branch *branches,
                             size_t branch_count, int force)
{
    int rc = 0;
    size_t i;

    for (i = 0; i < branch_count; i++) {
        struct fi_branch *branch = &branches[i];
        char current[41];
        int exists;
        int code = 0;
        struct ref_change change;

        if (!branch->has_tip)
            continue;
        lazy_reset(lazy, dir);
        exists = lazy_find(lazy, branch->name, strlen(branch->name), current);
        if (exists && memcmp(current, branch->tip, 40) == 0)
            continue;           /* та же вершина — писать нечего */
        if (exists && !force && !fi_reaches(store, branch->tip, current)) {
            fprintf(stderr, "warning: not updating %s (new tip %s does not "
                            "contain %s)\n", branch->name, branch->tip,
                    current);
            if (rc == 0)
                rc = 1;
            continue;
        }
        memset(&change, 0, sizeof(change));
        change.verb = REF_VERB_UPDATE;
        change.name = xstrdup(branch->name);
        change.target = ref_effective_name(dir, branch->name);
        memcpy(change.new_hex, branch->tip, 41);
        change.has_new = 1;
        if (exists) {
            memcpy(change.old_hex, current, 41);
            change.has_old = 1;
        }
        if (backend == BACKEND_GIT) {
            /* Журнал fast-import не пишет — названное расхождение среза 28:
             * сообщение git («fast-import») не снято пробами, а строка
             * журнала должна совпадать байт в байт. */
            code = update_ref_apply_git(store, lazy, dir, &change, 1,
                                        REF_CTX_UPDATE, NULL);
        } else if (change_check(store, lazy, dir, &change, REF_CTX_UPDATE,
                                &code) == 0) {
            change_apply(dir, &change, REF_CTX_UPDATE);
            code = 0;
        }
        free(change.name);
        free(change.target);
        if (code != 0 && rc == 0)
            rc = code;
    }
    return rc;
}

static void usage_fast_import(void)
{
    fputs("usage: " PROGRAM " fast-import [--quiet] [--force]\n", stderr);
}


/* minigit fast-import [--quiet] [--force]
 *
 * Подъязык — ровно тот, что шлёт gitsignals.sh: commit/committer/data/from/M
 * (inline и по SHA). --quiet подавляет блок статистики (у gitsignals он
 * всегда: fi_flush зовёт «git fast-import --quiet»). Прочие опции — отказ
 * 129 с причиной, прочие команды потока — тоже, кроме тех, что git и сам
 * отвергает (deleteall, cat-blob): там его текст и код 128. */
static int cmd_fast_import(int argc, char **argv)
{
    int quiet = 0;
    int force = 0;
    int stats = 0;
    int end_opts = 0;
    int i;
    const char *dir = refs_root();
    struct store store;
    struct lazy_refs lazy;
    unsigned char *input;
    uint64_t input_len = 0;
    struct fi_stream s;
    struct fi_branch *branches = NULL;
    size_t branch_count = 0;
    size_t branch_cap = 0;
    uint64_t n_blobs = 0;
    uint64_t n_trees = 0;
    uint64_t n_commits = 0;
    int rc;

    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && (strcmp(arg, "--quiet") == 0
                          || strcmp(arg, "-q") == 0)) {
            quiet = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--force") == 0) {
            force = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--stats") == 0) {
            stats = 1;
            continue;
        }
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "error: unknown option `%s'\n",
                    skip_dashes(arg));
            usage_fast_import();
            return 129;
        }
        usage_fast_import();
        return 129;
    }
    input = read_fd_all(STDIN_FILENO, &input_len);
    if (input == NULL)
        fatal("cannot read standard input: %s", strerror(errno));
    store_open_writable(&store, dir);
    lazy_reset(&lazy, dir);
    memset(&s, 0, sizeof(s));
    s.data = input;
    s.len = input_len;
    for (;;) {
        const char *line;
        size_t line_len;

        if (!fi_next_line(&s, &line, &line_len))
            break;
        if (line_len == 0)
            continue;           /* пустые строки между командами */
        if (fi_word_is(line, line_len, "commit")) {
            const char *name;
            size_t name_len;
            char *refname;
            struct fi_branch *branch;

            fi_rest(line, line_len, "commit", &name, &name_len);
            if (name_len == 0)
                fatal("unsupported command: %s", fi_text(line, line_len));
            refname = fi_text(name, name_len);
            if (!ref_name_ok(refname, name_len)) {
                fprintf(stderr, "fatal: branch name doesn't conform to Git "
                                "standards: %s\n", refname);
                exit(128);
            }
            if (!ref_name_under_refs(refname, name_len))
                unsupported("fast-import: ref name outside refs/",
                            "gitsignals writes full refs/... names; git would "
                            "create a file in .git instead");
            branch = fi_branch_get(&branches, &branch_count, &branch_cap,
                                   refname, name_len);
            fi_commit(&store, dir, &s, branch, &n_blobs, &n_trees,
                      &n_commits);
            free(refname);
            continue;
        }
        if (fi_word_is(line, line_len, "deleteall")
            || fi_word_is(line, line_len, "cat-blob")) {
            char *text = fi_text(line, line_len);
            char *word = xstrdup(text);
            char *space = strchr(word, ' ');

            if (space != NULL)
                *space = '\0';
            fatal("unsupported command: %s", word);
        }
        if (fi_word_is(line, line_len, "blob")
            || fi_word_is(line, line_len, "tag")
            || fi_word_is(line, line_len, "reset")
            || fi_word_is(line, line_len, "checkpoint")
            || fi_word_is(line, line_len, "feature")
            || fi_word_is(line, line_len, "option")
            || fi_word_is(line, line_len, "done")
            || fi_word_is(line, line_len, "get-mark")
            || fi_word_is(line, line_len, "ls")
            || fi_word_is(line, line_len, "progress")
            || fi_word_is(line, line_len, "alias")
            || fi_word_is(line, line_len, "mark")) {
            char *text = fi_text(line, line_len);
            char *word = xstrdup(text);
            char *space = strchr(word, ' ');
            char what[64];

            if (space != NULL)
                *space = '\0';
            snprintf(what, sizeof(what), "fast-import: command '%s'", word);
            unsupported(what, "gitsignals emits only commit, committer, data, "
                              "from and M");
        }
        fatal("unsupported command: %s", fi_text(line, line_len));
    }
    git_object_cache_reset();
    rc = fi_apply_branches(&store, &lazy, dir, branches, branch_count, force);
    if (!quiet || stats)
        fi_print_stats(n_blobs, n_trees, n_commits, branch_count,
                       branch_count, input_len);
    lazy_release(&lazy);
    store_close(&store);
    for (i = 0; i < (int)branch_count; i++)
        free(branches[i].name);
    free(branches);
    free(input);
    return rc;
}


/* ---- срез 31: count-objects -------------------------------------------
 *
 * Форма gitsignals — "git count-objects | awk '{print $1}'" (первое число =
 * число СВОБОДНЫХ объектов). Полный вывод снят пробой
 * build/minigit-20_probe_c.log и -e.log:
 *   "<count> objects, <size> kilobytes"
 * где size — сумма st_blocks*512 (диск), а не сумма st_size: три крошечных
 * объекта дают "3 objects, 12 kilobytes" при сумме файлов 195 байт;
 *   -v — девять строк (count, size, in-pack, packs, size-pack,
 *   prune-packable, garbage, size-garbage);
 *   мусор — файлы в objects/<xx> с негодным именем: они печатают
 *   "warning: garbage found: <путь>" на stderr, идут в garbage, а
 *   size-garbage считается по st_size (проба E3: 3000+5000 → 7 KiB);
 *   -H/--human-readable — размеры в виде "4.00 KiB" / "0 bytes" (проба F5).
 * У СВОЕГО хранилища «свободные объекты» — строки objects.idx (у него нет ни
 * каталогов objects/<xx>, ни паков), а size — objects.bin в килобайтах.
 */

/* Размер в вид «4.00 KiB» / «0 bytes» — правило strbuf_humanise_bytes git. */
static void count_humanise(uint64_t bytes, char *out, size_t out_size)
{
    if (bytes > ((uint64_t)1 << 30)) {
        snprintf(out, out_size, "%u.%2.2u GiB", (unsigned)(bytes >> 30),
                 (unsigned)((bytes & (((uint64_t)1 << 30) - 1)) / 10737419));
    } else if (bytes > ((uint64_t)1 << 20)) {
        uint64_t x = bytes + 5243;

        snprintf(out, out_size, "%u.%2.2u MiB", (unsigned)(x >> 20),
                 (unsigned)(((x & (((uint64_t)1 << 20) - 1)) * 100) >> 20));
    } else if (bytes > ((uint64_t)1 << 10)) {
        uint64_t x = bytes + 5;

        snprintf(out, out_size, "%u.%2.2u KiB", (unsigned)(x >> 10),
                 (unsigned)(((x & (((uint64_t)1 << 10) - 1)) * 100) >> 10));
    } else {
        snprintf(out, out_size, "%u bytes", (unsigned)bytes);
    }
}

/* Размер в поле вывода: либо «<килобайты>», либо «N.NN KiB» при -H. */
static void count_size_field(int human, uint64_t bytes, char *out,
                             size_t out_size)
{
    if (human)
        count_humanise(bytes, out, out_size);
    else
        snprintf(out, out_size, "%" PRIuMAX, (uintmax_t)(bytes / 1024));
}

static void count_print(int verbose, int human, uint64_t count,
                        uint64_t size_bytes, uint64_t in_pack,
                        uint64_t packs, uint64_t size_pack,
                        uint64_t prune_packable, uint64_t garbage,
                        uint64_t size_garbage)
{
    char size_text[64];
    char pack_text[64];
    char garbage_text[64];

    count_size_field(human, size_bytes, size_text, sizeof(size_text));
    count_size_field(human, size_pack, pack_text, sizeof(pack_text));
    count_size_field(human, size_garbage, garbage_text,
                     sizeof(garbage_text));
    if (!verbose) {
        if (human) {
            count_humanise(size_bytes, size_text, sizeof(size_text));
            printf("%" PRIuMAX " objects, %s\n", (uintmax_t)count,
                   size_text);
        } else {
            printf("%" PRIuMAX " objects, %" PRIuMAX " kilobytes\n",
                   (uintmax_t)count, (uintmax_t)(size_bytes / 1024));
        }
        return;
    }
    printf("count: %" PRIuMAX "\n", (uintmax_t)count);
    printf("size: %s\n", size_text);
    printf("in-pack: %" PRIuMAX "\n", (uintmax_t)in_pack);
    printf("packs: %" PRIuMAX "\n", (uintmax_t)packs);
    printf("size-pack: %s\n", pack_text);
    printf("prune-packable: %" PRIuMAX "\n", (uintmax_t)prune_packable);
    printf("garbage: %" PRIuMAX "\n", (uintmax_t)garbage);
    printf("size-garbage: %s\n", garbage_text);
}

/* Число объектов в .idx версии 2 (fanout[255]); 0 — .idx не той версии. */
static uint64_t count_idx_objects(const unsigned char *idx, uint64_t len)
{
    const unsigned char *fan;

    if (len < 8 + 1024)
        return 0;
    if (idx[0] != 0xFF || idx[1] != 't' || idx[2] != 'O' || idx[3] != 'c')
        return 0;
    if (idx[4] != 0 || idx[5] != 0 || idx[6] != 0 || idx[7] != 2)
        return 0;
    fan = idx + 8 + 255 * 4;
    return ((uint64_t)fan[0] << 24) | ((uint64_t)fan[1] << 16)
           | ((uint64_t)fan[2] << 8) | (uint64_t)fan[3];
}

/* Паки: packs, in-pack (fanout[255] каждого .idx) и size-pack (st_size .pack
 * и .idx — так считает git). */
static void count_packs(const char *root, uint64_t *in_pack, uint64_t *packs,
                        uint64_t *size_pack)
{
    char *pack_dir = join_path(root, "pack");
    DIR *dir = opendir(pack_dir);

    if (dir != NULL) {
        struct dirent *file;

        while ((file = readdir(dir)) != NULL) {
            size_t name_len = strlen(file->d_name);
            char *idx_path;
            char *pack_path;
            struct stat idx_st;
            struct stat pack_st;
            unsigned char *idx_content;
            uint64_t idx_len = 0;

            if (name_len < 5
                || strcmp(file->d_name + name_len - 4, ".idx") != 0)
                continue;
            idx_path = join_path(pack_dir, file->d_name);
            if (lstat(idx_path, &idx_st) != 0 || !S_ISREG(idx_st.st_mode)) {
                free(idx_path);
                continue;
            }
            pack_path = xmalloc(strlen(pack_dir) + name_len + 8);
            sprintf(pack_path, "%s/%.*s.pack", pack_dir, (int)(name_len - 4),
                    file->d_name);
            idx_content = read_path(idx_path, &idx_len);
            if (idx_content != NULL) {
                *in_pack += count_idx_objects(idx_content, idx_len);
                free(idx_content);
            }
            *size_pack += (uint64_t)idx_st.st_size;
            if (lstat(pack_path, &pack_st) == 0 && S_ISREG(pack_st.st_mode))
                *size_pack += (uint64_t)pack_st.st_size;
            (*packs)++;
            free(pack_path);
            free(idx_path);
        }
        closedir(dir);
    }
    free(pack_dir);
}

/* count-objects у .git: обход objects/<xx> (свободные + мусор) и objects/pack.
 * prune-packable — свободные объекты, которые есть и в паке. */
static void count_objects_git(int verbose, int human)
{
    const char *root = git_objects_root();
    DIR *top;
    struct dirent *sub;
    uint64_t count = 0;
    uint64_t size = 0;
    uint64_t garbage = 0;
    uint64_t size_garbage = 0;
    uint64_t in_pack = 0;
    uint64_t packs = 0;
    uint64_t size_pack = 0;
    uint64_t prune_packable = 0;

    git_packs_scan();
    count_packs(root, &in_pack, &packs, &size_pack);
    top = opendir(root);
    if (top != NULL) {
        while ((sub = readdir(top)) != NULL) {
            char prefix[3];
            char *subpath;
            DIR *dir;
            struct dirent *file;

            if (strlen(sub->d_name) != 2 || !git_hex2(sub->d_name, prefix))
                continue;       /* info/, pack/ и прочие каталоги */
            subpath = join_path(root, sub->d_name);
            dir = opendir(subpath);
            if (dir == NULL) {
                free(subpath);
                continue;
            }
            while ((file = readdir(dir)) != NULL) {
                char hex[41];
                char full[41];
                char *path;
                struct stat st;
                int is_object;

                if (strlen(file->d_name) == 38) {
                    hex[0] = prefix[0];
                    hex[1] = prefix[1];
                    memcpy(hex + 2, file->d_name, 39);
                    is_object = git_hex_ok(hex, full);
                } else {
                    is_object = 0;
                }
                path = join_path(subpath, file->d_name);
                if (lstat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
                    free(path);
                    continue;
                }
                if (is_object) {
                    count++;
                    size += (uint64_t)st.st_blocks * 512;
                    if (packs > 0) {
                        unsigned char key[20];
                        size_t pack_index = 0;
                        uint64_t offset = 0;

                        if (sha_hex_to_bin(full, key) == 1
                            && git_pack_find_index(key, &pack_index,
                                                   &offset))
                            prune_packable++;
                    }
                } else {
                    garbage++;
                    size_garbage += (uint64_t)st.st_size;
                    if (verbose)
                        fprintf(stderr, "warning: garbage found: %s\n",
                                git_msg_path(path));
                }
                free(path);
            }
            closedir(dir);
            free(subpath);
        }
        closedir(top);
    }
    count_print(verbose, human, count, size, in_pack, packs, size_pack,
                prune_packable, garbage, size_garbage);
}

/* count-objects у СВОЕГО хранилища: строки objects.idx и размер objects.bin.
 * Паков и мусора в этом формате не бывает. */
static void count_objects_store(int verbose, int human)
{
    struct store store;
    uint64_t count;
    uint64_t bytes;

    store_open(&store, store_dir(), 0);
    count = (uint64_t)store.idx_lines;
    bytes = store.bin_len;
    close(store.idx_fd);
    close(store.bin_fd);
    free(store.idx);
    free(store.table);
    free(store.idx_path);
    free(store.bin_path);
    free(store.sorted_keys);
    count_print(verbose, human, count, bytes, 0, 0, 0, 0, 0, 0);
}

static void usage_count_objects(void)
{
    fputs("usage: " PROGRAM " count-objects [-v] [-H | --human-readable]\n",
          stderr);
}

/* minigit count-objects [-v] [-H|--human-readable] */
static int cmd_count_objects(int argc, char **argv)
{
    int verbose = 0;
    int human = 0;
    int end_opts = 0;
    int i;

    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--verbose") == 0) {
            verbose = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--human-readable") == 0) {
            human = 1;
            continue;
        }
        if (!end_opts && arg[0] == '-' && arg[1] != '-') {
            /* Слитные короткие ключи git принимает: -vH, -Hv (проба F5). */
            const char *c;

            for (c = arg + 1; *c != '\0'; c++) {
                if (*c == 'v') {
                    verbose = 1;
                } else if (*c == 'H') {
                    human = 1;
                } else if (*c == 'h') {
                    usage_count_objects();
                    return 129;
                } else {
                    usage_count_objects();
                    return 129;
                }
            }
            continue;
        }
        usage_count_objects();
        return 129;
    }
    if (backend == BACKEND_GIT)
        count_objects_git(verbose, human);
    else
        count_objects_store(verbose, human);
    return 0;
}



/* ---- срез 31: fsck ----------------------------------------------------
 *
 * Форма gitsignals — "git fsck --no-dangling --no-progress" (вывод печатается
 * как есть, код 1 при ошибках). ПОДМНОЖЕСТВО, снятое пробами
 * (build/minigit-20_probe_{c,d,e,f,g}.log, build/minigit-20_fs.log):
 *   * «broken link from  <тип> <sha>» / «              to  <тип> <sha>» и
 *     «missing <тип> <sha>» печатаются на STDOUT (тип выровнен вправо в шесть
 *     знаков, между «from» и типом два пробела), код 2 (пробы D4, G1, fsck9);
 *   * битый zlib свободного объекта — три строки на STDERR: «error: inflate:
 *     data stream error (...)», «error: unable to unpack header of <путь>»,
 *     «error: <sha>: object corrupt or missing: <путь>», затем «missing
 *     <тип> <sha>» на stdout, код 3 (проба E1);
 *   * правильный zlib под чужим именем — «error: <sha>: hash-path mismatch,
 *     found at: <путь>» на stderr, код 1 (проба D3);
 *   * ссылка на несуществующий объект — «error: <имя>: invalid sha1 pointer
 *     <sha>» на stderr, код 2 (D5);
 *   * висячие объекты — «dangling <тип> <sha>» на stdout, --no-dangling их
 *     снимает, --unreachable печатает «unreachable» (C3, E6, G2); объекты
 *     паков тоже перечисляются (проба fsck11);
 *   * «notice: No default references» на stderr, когда ни одна ссылка не
 *     дала годного корня; печатается ПОСЛЕ проверки свободных объектов, как
 *     у git (проба D3: сначала строка об ошибке, потом notice);
 *   * код выхода — биты git: 1 — порча объекта, 2 — достижимость (D5 = 2,
 *     D4 = 2, E1 = 3, D3 = 1).
 * НЕ проверяется (названо в отчёте среза): reflog-записи (мини-гит журнала не
 * пишет), целостность паков (объекты паков читаются обычным слоем, но битый
 * .pack не диагностируется), commit-graph, подписи и encoding, порядок
 * записей дерева, полные правила имён в деревьях.
 */

/* Набор SHA по 20 байт — открытая адресация по номерам слотов (структура
 * данных драйвера, как индекс имён refset: ядро о наборе не знает). */
struct fsck_set {
    unsigned char *keys;    /* 20 байт * слотов */
    unsigned char *used;    /* 1 — слот занят */
    size_t slots;
    size_t count;
};

static size_t fsck_set_slot(const unsigned char *key, size_t slots)
{
    uint64_t h = 1469598103934665603ull;
    size_t i;

    for (i = 0; i < 20; i++)
        h = (h ^ key[i]) * 1099511628211ull;
    return (size_t)(h & (uint64_t)(slots - 1));
}

static void fsck_set_init(struct fsck_set *set)
{
    set->slots = 64;
    set->count = 0;
    set->keys = xmalloc(set->slots * 20);
    set->used = xmalloc(set->slots);
    memset(set->used, 0, set->slots);
}

static void fsck_set_free(struct fsck_set *set)
{
    free(set->keys);
    free(set->used);
    set->keys = NULL;
    set->used = NULL;
    set->slots = 0;
    set->count = 0;
}

static void fsck_set_grow(struct fsck_set *set);

/* 1 — ключ уже был, 0 — вставлен. Негодный hex не вставляется (0). */
static int fsck_set_add(struct fsck_set *set, const char *hex)
{
    unsigned char key[20];
    size_t slot;

    if (sha_hex_to_bin(hex, key) != 1)
        return 0;
    if (set->count * 2 >= set->slots)
        fsck_set_grow(set);
    slot = fsck_set_slot(key, set->slots);
    while (set->used[slot]) {
        if (memcmp(set->keys + slot * 20, key, 20) == 0)
            return 1;
        slot = (slot + 1) & (set->slots - 1);
    }
    memcpy(set->keys + slot * 20, key, 20);
    set->used[slot] = 1;
    set->count++;
    return 0;
}

/* Только запрос: вставки нет (нужен проверкам «объект уже разобран»). */
static int fsck_set_has(const struct fsck_set *set, const char *hex)
{
    unsigned char key[20];
    size_t slot;

    if (set->slots == 0 || sha_hex_to_bin(hex, key) != 1)
        return 0;
    slot = fsck_set_slot(key, set->slots);
    while (set->used[slot]) {
        if (memcmp(set->keys + slot * 20, key, 20) == 0)
            return 1;
        slot = (slot + 1) & (set->slots - 1);
    }
    return 0;
}

static void fsck_set_grow(struct fsck_set *set)
{
    struct fsck_set bigger;
    size_t i;

    bigger.slots = set->slots * 2;
    bigger.count = 0;
    bigger.keys = xmalloc(bigger.slots * 20);
    bigger.used = xmalloc(bigger.slots);
    memset(bigger.used, 0, bigger.slots);
    for (i = 0; i < set->slots; i++) {
        if (!set->used[i])
            continue;
        {
            size_t slot = fsck_set_slot(set->keys + i * 20, bigger.slots);

            while (bigger.used[slot])
                slot = (slot + 1) & (bigger.slots - 1);
            memcpy(bigger.keys + slot * 20, set->keys + i * 20, 20);
            bigger.used[slot] = 1;
            bigger.count++;
        }
    }
    free(set->keys);
    free(set->used);
    *set = bigger;
}

struct fsck_ctx {
    struct store *store;
    struct fsck_set good;       /* объект есть и разобран (или в очереди) */
    struct fsck_set bad;        /* объекта нет или он испорчен */
    struct fsck_set missing;    /* строка «missing» уже напечатана */
    char **queue;
    size_t qcount;
    size_t qcap;
    int errors;
};

static void fsck_queue_add(struct fsck_ctx *ctx, const char *hex)
{
    if (ctx->qcount == ctx->qcap) {
        ctx->qcap = ctx->qcap > 0 ? ctx->qcap * 2 : 64;
        ctx->queue = xrealloc(ctx->queue, ctx->qcap * sizeof(*ctx->queue));
    }
    ctx->queue[ctx->qcount++] = xstrdup(hex);
}
/* Три строки о битом потоке — как у git fsck (проба E1). Сообщения zlib у
 * ядра нет: «incorrect header check» повторён для негодного заголовка
 * потока, прочие порчи печатают код inf_err. */
static void fsck_inflate_error(const char *hex, const char *path,
                               const char *detail)
{
    fprintf(stderr, "error: inflate: data stream error (%s)\n", detail);
    fprintf(stderr, "error: unable to unpack header of %s\n",
            git_msg_path(path));
    fprintf(stderr, "error: %s: object corrupt or missing: %s\n", hex,
            git_msg_path(path));
}

/* Свободный объект .git для fsck: 1 — цел (тип в entry, тело в *body);
 * 0 — объекта нет (*corrupt = 0) или он испорчен (*corrupt = 1,
 * диагностика уже напечатана). */
static int fsck_loose_read(const char *hex, const char *path,
                           struct kernel_idx_entry *entry,
                           unsigned char **body, int *corrupt)
{
    unsigned char *file;
    uint64_t file_len = 0;
    unsigned char *out;
    uint64_t capacity;
    uint64_t total = 0;
    uint64_t body_len;
    obj_parse_header_s_request header_request;
    struct kernel_obj_header header;
    object_sha_request sha_request;
    unsigned char digest[20];
    char computed[41];

    *corrupt = 0;
    *body = NULL;
    file = read_path(path, &file_len);
    if (file == NULL)
        return 0;
    if (file_len == 0) {
        fprintf(stderr, "error: object file %s is empty\n",
                git_msg_path(path));
        free(file);
        *corrupt = 1;
        return 0;
    }
    if (file_len < 2 || (file[0] & 0x0Fu) != 8u || (file[0] >> 4) > 7u
        || ((((unsigned)file[0] << 8) | (unsigned)file[1]) % 31u) != 0) {
        fsck_inflate_error(hex, path, "incorrect header check");
        free(file);
        *corrupt = 1;
        return 0;
    }
    capacity = file_len * 4;
    if (capacity < GIT_OBJ_MIN_CAP)
        capacity = GIT_OBJ_MIN_CAP;
    if (capacity > GIT_OBJ_CAP_MAX)
        capacity = GIT_OBJ_CAP_MAX;
    out = xmalloc((size_t)capacity + 1);
    for (;;) {
        inflate_lim_s_request request;
        struct kernel_inflate_result result;

        memset(&result, 0, sizeof(result));
        request.stream = (uint64_t)(uintptr_t)file;
        request.len = file_len;
        request.out = (uint64_t)(uintptr_t)out;
        request.cap = capacity;
        request.result = (uint64_t)(uintptr_t)&result;
        if (inflate_lim_s(&request) != 0)
            fatal("inflate_lim_s: bad request");
        if (result.code >= 0) {
            total = (uint64_t)result.code;
            break;
        }
        if (result.code == -1) {
            char detail[64];

            snprintf(detail, sizeof(detail), "inf_err = %ld",
                     (long)result.inf_err);
            fsck_inflate_error(hex, path, detail);
            free(out);
            free(file);
            *corrupt = 1;
            return 0;
        }
        if (capacity >= GIT_OBJ_CAP_MAX) {
            fsck_inflate_error(hex, path, "inflated object is too large");
            free(out);
            free(file);
            *corrupt = 1;
            return 0;
        }
        capacity *= 2;
        if (capacity > GIT_OBJ_CAP_MAX)
            capacity = GIT_OBJ_CAP_MAX;
        out = xrealloc(out, (size_t)capacity + 1);
    }
    free(file);
    header_request.data = (uint64_t)(uintptr_t)out;
    header_request.len = total;
    header_request.out = (uint64_t)(uintptr_t)&header;
    if (obj_parse_header_s(&header_request) != 0)
        fatal("obj_parse_header_s: bad request");
    if (header.type < 1 || header.type > 4 || header.offset > total) {
        fprintf(stderr, "error: unable to unpack header of %s\n",
                git_msg_path(path));
        fprintf(stderr, "error: %s: object corrupt or missing: %s\n", hex,
                git_msg_path(path));
        free(out);
        *corrupt = 1;
        return 0;
    }
    body_len = total - header.offset;
    sha_request.type = header.type;
    sha_request.body = (uint64_t)(uintptr_t)(out + header.offset);
    sha_request.len = body_len;
    sha_request.out = (uint64_t)(uintptr_t)digest;
    if (object_sha(&sha_request) != 1)
        fatal("object_sha failed (type %" PRIu64 ")", header.type);
    computed[40] = '\0';
    if (sha_bin_to_hex(digest, computed) != 1)
        fatal("sha_bin_to_hex failed");
    if (memcmp(computed, hex, 40) != 0) {
        fprintf(stderr, "error: %s: hash-path mismatch, found at: %s\n",
                computed, git_msg_path(path));
        free(out);
        *corrupt = 1;
        return 0;
    }
    memset(entry, 0, sizeof(*entry));
    entry->found = 1;
    entry->type = header.type;
    entry->size = body_len;
    *body = xmalloc((size_t)body_len + 1);
    if (body_len > 0)
        memcpy(*body, out + header.offset, (size_t)body_len);
    (*body)[body_len] = '\0';
    free(out);
    return 1;
}


/* Объект для fsck: у .git свободный файл (полная проверка zlib и SHA-1) или
 * пак (обычный слой чтения); у своего хранилища — строка индекса и сверка
 * SHA-1 тела. 1 — цел, 0 — объекта нет или он испорчен. */
static int fsck_load(struct store *store, const char *hex,
                     struct kernel_idx_entry *entry,
                     unsigned char **body, int *corrupt)
{
    *corrupt = 0;
    *body = NULL;
    if (backend == BACKEND_GIT) {
        char name[41];
        char *path;
        struct stat st;

        if (git_hex_ok(hex, name)) {
            path = git_object_path(name);
            if (lstat(path, &st) == 0 && S_ISREG(st.st_mode)) {
                int ok = fsck_loose_read(name, path, entry, body, corrupt);

                free(path);
                return ok;
            }
            free(path);
        }
        {
            size_t cap = 0;
            unsigned char *buf = NULL;

            if (git_packed_load(hex, 1, entry, &buf, &cap)) {
                *body = buf;
                return 1;
            }
        }
        return 0;
    }
    {
        size_t cap = 0;
        unsigned char *buf = NULL;
        uint64_t len;
        object_sha_request sha_request;
        unsigned char digest[20];
        char computed[41];

        store_lookup(store, hex, entry);
        if (entry->found != 1)
            return 0;
        len = store_body(store, hex, entry->size, &buf, &cap);
        sha_request.type = entry->type;
        sha_request.body = (uint64_t)(uintptr_t)buf;
        sha_request.len = len;
        sha_request.out = (uint64_t)(uintptr_t)digest;
        if (object_sha(&sha_request) != 1)
            fatal("object_sha failed (type %" PRIu64 ")", entry->type);
        computed[40] = '\0';
        if (sha_bin_to_hex(digest, computed) != 1)
            fatal("sha_bin_to_hex failed");
        if (memcmp(computed, hex, 40) != 0) {
            fprintf(stderr, "error: %s: hash mismatch in objects.bin "
                    "(found %s)\n", hex, computed);
            free(buf);
            *corrupt = 1;
            return 0;
        }
        entry->size = len;
        *body = buf;
        return 1;
    }
}


/* Проверить объект, на который ссылаются (ref_name != NULL — тогда отказ
 * печатается текстом ссылки; иначе — «broken link» от родителя). 1 — объект
 * есть. «missing» и диагностика печатаются ОДИН раз на объект. */
static int fsck_check(struct fsck_ctx *ctx, const char *ref_name,
                      const char *parent_type, const char *parent_hex,
                      const char *type_word, const char *hex)
{
    struct kernel_idx_entry entry;
    unsigned char *body = NULL;
    int corrupt = 0;

    if (fsck_set_has(&ctx->bad, hex)) {
        /* Объект уже признан отсутствующим или испорченным: диагностика
         * была, «missing» добавляется один раз. */
        if (!fsck_set_has(&ctx->missing, hex)) {
            fsck_set_add(&ctx->missing, hex);
            printf("missing %s %s\n", type_word, hex);
            ctx->errors |= 3;
        }
        return 0;
    }
    if (fsck_set_has(&ctx->good, hex))
        return 1;               /* уже разобран или в очереди */
    if (fsck_load(ctx->store, hex, &entry, &body, &corrupt)) {
        fsck_set_add(&ctx->good, hex);
        free(body);
        fsck_queue_add(ctx, hex);
        return 1;
    }
    fsck_set_add(&ctx->bad, hex);
    if (ref_name != NULL) {
        if (corrupt) {
            fsck_set_add(&ctx->missing, hex);
            printf("missing %s %s\n", type_word, hex);
            ctx->errors |= 3;
        } else {
            fprintf(stderr, "error: %s: invalid sha1 pointer %s\n", ref_name,
                    hex);
            ctx->errors |= 2;
        }
        return 0;
    }
    if (corrupt) {
        fsck_set_add(&ctx->missing, hex);
        printf("missing %s %s\n", type_word, hex);
        ctx->errors |= 3;
        return 0;
    }
    /* Строки «broken link» у git идут на STDOUT (проба fsck9). */
    printf("broken link from  %6s %s\n", parent_type, parent_hex);
    printf("              to  %6s %s\n", type_word, hex);
    printf("missing %s %s\n", type_word, hex);
    fsck_set_add(&ctx->missing, hex);
    ctx->errors |= 2;
    return 0;
}

/* Тип объекта по режиму записи дерева. */
static const char *fsck_mode_type(unsigned mode)
{
    if (mode == 040000)
        return "tree";
    if (mode == 0160000)
        return "commit";
    return "blob";
}

/* Разбор одного объекта очереди: коммит — дерево и родители, дерево —
 * записи, тег — цель; блоб — ничего (содержимое уже сверено SHA-1). */
static void fsck_visit(struct fsck_ctx *ctx, const char *hex)
{
    struct kernel_idx_entry entry;
    unsigned char *body = NULL;
    int corrupt = 0;
    uint64_t len;

    if (!fsck_load(ctx->store, hex, &entry, &body, &corrupt)) {
        free(body);
        return;
    }
    len = entry.size;
    if (entry.type == OBJ_COMMIT) {
        unsigned char tree20[20];
        char tree_hex[41];
        uint64_t cursor = 0;

        if (commit_tree_sha(body, len, tree20) == 1) {
            if (sha_bin_to_hex(tree20, tree_hex) == 1) {
                tree_hex[40] = '\0';
                fsck_check(ctx, NULL, "commit", hex, "tree", tree_hex);
            }
        } else {
            fprintf(stderr, "error: %s: invalid 'tree' line format\n", hex);
            ctx->errors |= 1;
        }
        for (;;) {
            commit_next_parent_s_request request;
            struct kernel_parent parent;
            char parent_hex[41];

            request.body = (uint64_t)(uintptr_t)body;
            request.len = len;
            request.cursor = (uint64_t)(uintptr_t)&cursor;
            request.out = (uint64_t)(uintptr_t)&parent;
            if (commit_next_parent_s(&request) != 1)
                break;
            memcpy(parent_hex, (const char *)(uintptr_t)parent.hex, 40);
            parent_hex[40] = '\0';
            fsck_check(ctx, NULL, "commit", hex, "commit", parent_hex);
        }
    } else if (entry.type == OBJ_TREE) {
        uint64_t pos = 0;

        while (pos < len) {
            unsigned mode = 0;
            int digits = 0;
            char child_hex[41];

            while (pos < len && body[pos] >= '0' && body[pos] <= '7') {
                mode = mode * 8 + (unsigned)(body[pos] - '0');
                digits++;
                pos++;
            }
            if (digits == 0 || pos >= len || body[pos] != ' ')
                break;
            pos++;
            while (pos < len && body[pos] != '\0')
                pos++;
            if (pos + 21 > len)
                break;
            pos++;
            if (sha_bin_to_hex(body + pos, child_hex) != 1)
                break;
            child_hex[40] = '\0';
            pos += 20;
            fsck_check(ctx, NULL, "tree", hex, fsck_mode_type(mode),
                       child_hex);
        }
    } else if (entry.type == OBJ_TAG) {
        tag_field_s_request request;
        struct kernel_field field;
        char child_hex[41];
        char type_word[16];

        snprintf(type_word, sizeof(type_word), "commit");
        request.body = (uint64_t)(uintptr_t)body;
        request.len = len;
        request.keyword = (uint64_t)(uintptr_t)"object";
        request.keyword_len = 6;
        request.out = (uint64_t)(uintptr_t)&field;
        if (tag_field_s(&request) == 1 && field.len >= 40) {
            memcpy(child_hex, (const char *)(uintptr_t)field.value, 40);
            child_hex[40] = '\0';
            request.body = (uint64_t)(uintptr_t)body;
            request.len = len;
            request.keyword = (uint64_t)(uintptr_t)"type";
            request.keyword_len = 4;
            request.out = (uint64_t)(uintptr_t)&field;
            if (tag_field_s(&request) == 1 && field.len > 0
                && field.len < sizeof(type_word)) {
                memcpy(type_word, (const char *)(uintptr_t)field.value,
                       field.len);
                type_word[field.len] = '\0';
            }
            fsck_check(ctx, NULL, "tag", hex, type_word, child_hex);
        }
    }
    free(body);
}



struct fsck_dangle {
    char hex[41];
    unsigned type;
};

static int fsck_dangle_cmp(const void *left, const void *right)
{
    const struct fsck_dangle *a = (const struct fsck_dangle *)left;
    const struct fsck_dangle *b = (const struct fsck_dangle *)right;

    return memcmp(a->hex, b->hex, 40);
}

/* Для скана висячих: 1 — объект уже известен (достижим или испорчен),
 * 0 — объект висячий (тип в *entry). */
static int fsck_object_is_known(struct fsck_ctx *ctx, const char *hex,
                                struct kernel_idx_entry *entry,
                                unsigned char **body, int *corrupt)
{
    *body = NULL;
    *corrupt = 0;
    if (fsck_set_has(&ctx->good, hex) || fsck_set_has(&ctx->bad, hex))
        return 1;
    if (fsck_load(ctx->store, hex, entry, body, corrupt)) {
        free(*body);
        *body = NULL;
        return 0;
    }
    if (*corrupt) {
        fsck_set_add(&ctx->bad, hex);
        ctx->errors |= 1;       /* порча вне ссылок — только бит объекта */
        return 1;
    }
    return 1;
}

/* Отметить в наборе все объекты, на которые ссылается этот объект (дерево
 * коммита, родители, записи дерева, цель тега). Нужно отсеву висячих: git
 * печатает только объекты, на которые НИКТО не ссылается (проба
 * build/minigit-20_dang.log: из цепочки C1->C0 с деревом и блобом — только
 * C1, из тега на коммит — только тег). */
static void fsck_mark_children(struct fsck_ctx *ctx, const char *hex,
                               struct fsck_set *refs)
{
    struct kernel_idx_entry entry;
    unsigned char *body = NULL;
    int corrupt = 0;
    uint64_t len;

    if (!fsck_load(ctx->store, hex, &entry, &body, &corrupt)) {
        free(body);
        return;
    }
    len = entry.size;
    if (entry.type == OBJ_COMMIT) {
        unsigned char tree20[20];
        char child[41];
        uint64_t cursor = 0;

        if (commit_tree_sha(body, len, tree20) == 1
            && sha_bin_to_hex(tree20, child) == 1) {
            child[40] = '\0';
            fsck_set_add(refs, child);
        }
        for (;;) {
            commit_next_parent_s_request request;
            struct kernel_parent parent;

            request.body = (uint64_t)(uintptr_t)body;
            request.len = len;
            request.cursor = (uint64_t)(uintptr_t)&cursor;
            request.out = (uint64_t)(uintptr_t)&parent;
            if (commit_next_parent_s(&request) != 1)
                break;
            memcpy(child, (const char *)(uintptr_t)parent.hex, 40);
            child[40] = '\0';
            fsck_set_add(refs, child);
        }
    } else if (entry.type == OBJ_TREE) {
        uint64_t pos = 0;

        while (pos < len) {
            int digits = 0;
            char child[41];

            while (pos < len && body[pos] >= '0' && body[pos] <= '7') {
                digits++;
                pos++;
            }
            if (digits == 0 || pos >= len || body[pos] != ' ')
                break;
            pos++;
            while (pos < len && body[pos] != '\0')
                pos++;
            if (pos + 21 > len)
                break;
            pos++;
            if (sha_bin_to_hex(body + pos, child) != 1)
                break;
            child[40] = '\0';
            pos += 20;
            fsck_set_add(refs, child);
        }
    } else if (entry.type == OBJ_TAG) {
        tag_field_s_request request;
        struct kernel_field field;
        char child[41];

        request.body = (uint64_t)(uintptr_t)body;
        request.len = len;
        request.keyword = (uint64_t)(uintptr_t)"object";
        request.keyword_len = 6;
        request.out = (uint64_t)(uintptr_t)&field;
        if (tag_field_s(&request) == 1 && field.len >= 40) {
            memcpy(child, (const char *)(uintptr_t)field.value, 40);
            child[40] = '\0';
            fsck_set_add(refs, child);
        }
    }
    free(body);
}

/* Висячие объекты: всё, до чего обход не дошёл. Перечисляются свободные
 * объекты (.git: objects/<xx>; своё хранилище: строки objects.idx) и объекты
 * паков (имена из .idx: смещение 8 + 1024 + 20 * номер). */
static void fsck_dangling(struct fsck_ctx *ctx, int no_dangling)
{
    struct fsck_dangle *list = NULL;
    size_t count = 0;
    size_t cap = 0;
    size_t i;
    size_t total;
    const unsigned char *keys;

    if (backend == BACKEND_GIT)
        git_objects_scan();
    else
        store_sorted_keys(ctx->store);
    if (backend == BACKEND_GIT) {
        total = git_keys_count;
        keys = git_keys;
    } else {
        total = ctx->store->sorted_count;
        keys = ctx->store->sorted_keys;
    }
    for (i = 0; i < total; i++) {
        char hex[41];
        struct kernel_idx_entry entry;
        unsigned char *body = NULL;
        int corrupt = 0;

        if (sha_bin_to_hex(keys + i * 20, hex) != 1)
            continue;
        hex[40] = '\0';
        if (fsck_object_is_known(ctx, hex, &entry, &body, &corrupt))
            continue;
        if (count == cap) {
            cap = cap > 0 ? cap * 2 : 32;
            list = xrealloc(list, cap * sizeof(*list));
        }
        memcpy(list[count].hex, hex, 41);
        list[count].type = (unsigned)entry.type;
        count++;
    }
    if (backend == BACKEND_GIT) {
        size_t pack_index;

        git_packs_scan();
        for (pack_index = 0; pack_index < git_packs_count; pack_index++) {
            uint64_t names = git_idx_names(&git_packs[pack_index]);
            uint64_t n;

            for (n = 0; n < names; n++) {
                uint64_t at = 8 + 1024 + 20 * n;
                char hex[41];
                struct kernel_idx_entry entry;
                unsigned char *body = NULL;
                int corrupt = 0;

                if (at + 20 > git_packs[pack_index].idx_len)
                    break;
                if (sha_bin_to_hex(git_packs[pack_index].idx + at, hex) != 1)
                    continue;
                hex[40] = '\0';
                if (fsck_object_is_known(ctx, hex, &entry, &body, &corrupt))
                    continue;
                if (count == cap) {
                    cap = cap > 0 ? cap * 2 : 32;
                    list = xrealloc(list, cap * sizeof(*list));
                }
                memcpy(list[count].hex, hex, 41);
                list[count].type = (unsigned)entry.type;
                count++;
            }
        }
    }
    /* Отсев: git печатает только объекты, на которые никто не ссылается
     * (вершины недостижимых компонент) — проба build/minigit-20_dang.log. */
    if (count > 0) {
        struct fsck_set refd;
        size_t keep = 0;

        fsck_set_init(&refd);
        for (i = 0; i < count; i++)
            fsck_mark_children(ctx, list[i].hex, &refd);
        for (i = 0; i < count; i++) {
            if (fsck_set_has(&refd, list[i].hex))
                continue;
            list[keep++] = list[i];
        }
        count = keep;
        fsck_set_free(&refd);
    }
    if (no_dangling) {
        free(list);
        return;
    }
    if (count > 1)
        qsort(list, count, sizeof(*list), fsck_dangle_cmp);
    for (i = 0; i < count; i++)
        printf("dangling %s %s\n", type_name(list[i].type), list[i].hex);
    free(list);
}


static void usage_fsck(void)
{
    fputs("usage: " PROGRAM " fsck [--no-dangling] [--no-progress]"
          " [--strict] [--unreachable]\n", stderr);
}

/* minigit fsck [--no-dangling] [--no-progress] [--strict] [--unreachable]
 *
 * Корни — значения ссылок (и HEAD у .git); обход — свободные объекты плюс
 * паки через обычный слой чтения. Код выхода — биты git: 1 порча объекта,
 * 2 недостижимость (нет объекта). Проверяется ПОДМНОЖЕСТВО, названное в
 * шапке блока: без reflog, целостности паков, commit-graph, подписей и
 * порядка записей дерева. */
static int cmd_fsck(int argc, char **argv)
{
    int no_dangling = 0;
    int strict = 0;
    int end_opts = 0;
    int i;
    const char *dir = refs_root();
    struct store store;
    struct fsck_ctx ctx;
    int valid_roots = 0;

    memset(&ctx, 0, sizeof(ctx));
    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--no-dangling") == 0) {
            no_dangling = 1;
            continue;
        }
        if (!end_opts && (strcmp(arg, "--no-progress") == 0
                          || strcmp(arg, "--progress") == 0
                          || strcmp(arg, "-v") == 0
                          || strcmp(arg, "--verbose") == 0)) {
            continue;           /* прогресса у мини-гита нет */
        }
        if (!end_opts && strcmp(arg, "--strict") == 0) {
            strict = 1;
            continue;
        }
        if (!end_opts && (strcmp(arg, "--unreachable") == 0
                          || strcmp(arg, "--dangling") == 0)) {
            /* Проба build/minigit-20_dang.log: git 2.53.0 при --unreachable
             * печатает те же строки «dangling» — повторяем как есть. */
            continue;
        }
        if (!end_opts && (strcmp(arg, "--root") == 0
                          || strcmp(arg, "--tags") == 0
                          || strcmp(arg, "--cache") == 0
                          || strcmp(arg, "--no-reflogs") == 0
                          || strcmp(arg, "--lost-found") == 0
                          || strcmp(arg, "--connectivity-only") == 0)) {
            char what[64];

            snprintf(what, sizeof(what), "option '%s'", arg);
            unsupported(what, "gitsignals calls fsck with --no-dangling "
                              "--no-progress only");
        }
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "error: unknown option `%s'\n",
                    skip_dashes(arg));
            usage_fsck();
            return 129;
        }
        usage_fsck();
        return 129;
    }
    (void)strict;               /* наши проверки уже строгие */
    objects_open(&store, store_dir());
    ctx.store = &store;
    fsck_set_init(&ctx.good);
    fsck_set_init(&ctx.bad);
    fsck_set_init(&ctx.missing);
    /* Проверка свободных объектов ДО корней: у git строки о порче идут раньше
     * «notice» (проба D3). Годные объекты здесь не отмечаются — их разберёт
     * обход, а порченая диагностика печатается ровно один раз. */
    {
        size_t total;
        const unsigned char *keys;
        size_t k;

        if (backend == BACKEND_GIT) {
            git_objects_scan();
            total = git_keys_count;
            keys = git_keys;
        } else {
            store_sorted_keys(&store);
            total = store.sorted_count;
            keys = store.sorted_keys;
        }
        for (k = 0; k < total; k++) {
            char hex[41];
            struct kernel_idx_entry entry;
            unsigned char *body = NULL;
            int corrupt = 0;

            if (sha_bin_to_hex(keys + k * 20, hex) != 1)
                continue;
            hex[40] = '\0';
            if (fsck_set_has(&ctx.good, hex) || fsck_set_has(&ctx.bad, hex))
                continue;
            if (!fsck_load(&store, hex, &entry, &body, &corrupt)) {
                if (corrupt) {
                    fsck_set_add(&ctx.bad, hex);
                    ctx.errors |= 1;
                }
                continue;
            }
            free(body);
        }
    }
    {
        struct refset set;
        size_t count = refs_load(&set, dir);
        size_t k;

        for (k = 0; k < count; k++) {
            struct ref_entry *ref = &set.items[k];

            if (!ref->resolved)
                continue;
            if (fsck_check(&ctx, ref->name, NULL, NULL, "commit", ref->sha))
                valid_roots++;
        }
    }
    if (backend == BACKEND_GIT) {
        char *path = join_path(head_root(dir), "HEAD");
        uint64_t len = 0;
        unsigned char *content = read_file_if_exists(path, &len);

        if (content != NULL) {
            unsigned char bin[20];
            const char *target = NULL;
            size_t target_len = 0;
            long kind = parse_loose_ref(content, len, bin, &target,
                                        &target_len);

            if (kind == 1) {
                char hex[41];

                hex[40] = '\0';
                if (sha_bin_to_hex(bin, hex) == 1
                    && fsck_check(&ctx, "HEAD", NULL, NULL, "commit", hex))
                    valid_roots++;
            }
            free(content);
        }
        free(path);
    }
    while (ctx.qcount > 0) {
        char *hex = ctx.queue[--ctx.qcount];

        fsck_visit(&ctx, hex);
        free(hex);
    }
    if (valid_roots == 0)
        fprintf(stderr, "notice: No default references\n");
    fsck_dangling(&ctx, no_dangling);
    fsck_set_free(&ctx.good);
    fsck_set_free(&ctx.bad);
    fsck_set_free(&ctx.missing);
    free(ctx.queue);
    close(store.idx_fd);
    close(store.bin_fd);
    free(store.idx);
    free(store.table);
    free(store.idx_path);
    free(store.bin_path);
    free(store.sorted_keys);
    return ctx.errors;
}


/* ==================== срез 32: транспорт (1) — remote и bundle ==============
 *
 * gitsignals зовёт транспорт так (grep по ~/Projects/gitsignals/gitsignals.sh):
 *   git -C "$REPO" remote -v
 *   git -C "$REPO" remote get-url "$spec"
 *   git -C "$REPO" remote add origin "$url"
 *   git -C "$REPO" bundle create "$out" "${refs[@]}"
 *   git -C "$REPO" bundle create "$out" --glob='refs/signals/archive/…'
 *   git -C "$REPO" bundle verify "$spec"
 * Правила сняты пробами git 2.53.0: build/minigit-21_probe_remote_{a..j}.*,
 * build/minigit-21_probe_bundle_{a..h}.*.
 *
 * Конфигурация. У .git это <общий каталог>/config, у своего хранилища —
 * <корень>/config (файла конфигурации у него нет; формат тот же). Правила
 * записи (пробы E, G): значение экранируется всегда (\" \\ \t \n), а
 * кавычками обрамляется только если начинается или кончается ПРОБЕЛОМ,
 * содержит CR, "#" или ";". Секция дописывается В КОНЕЦ файла (git
 * сохраняет комментарии и формат чужих строк, проба E); перед ней — перевод
 * строки, если файла нет или он не кончается им. Запись — через
 * <config>.lock и rename (проба E: занятый лок — «could not lock config
 * file», код 128).
 */

struct mg_list {
    char **items;
    size_t count;
    size_t cap;
};

static void mg_list_add(struct mg_list *list, const char *text)
{
    if (list->count == list->cap) {
        list->cap = list->cap > 0 ? list->cap * 2 : 4;
        list->items = xrealloc(list->items,
                               list->cap * sizeof(*list->items));
    }
    list->items[list->count++] = xstrdup(text);
}

static void mg_list_clear(struct mg_list *list)
{
    size_t i;

    for (i = 0; i < list->count; i++)
        free(list->items[i]);
    list->count = 0;
}

static void mg_list_free(struct mg_list *list)
{
    mg_list_clear(list);
    free(list->items);
    memset(list, 0, sizeof(*list));
}

/* Секция remote конфигурации: имя подсекции и два списка значений. */
struct mg_remote {
    char *name;
    struct mg_list urls;
    struct mg_list pushurls;
    int has_key;                /* в секции была хоть одна пара ключ=значение */
};

struct mg_config {
    struct mg_remote *items;
    size_t count;
    size_t cap;
};

/* Путь файла конфигурации: у .git — общий каталог (worktree называет его в
 * commondir), у своего хранилища — корень. */
static char *mg_config_path(void)
{
    if (backend == BACKEND_GIT)
        return join_path(git_common, "config");
    return join_path(store_dir(), "config");
}

static char *mg_text_copy(const char *text, size_t len)
{
    char *out = xmalloc(len + 1);

    if (len > 0)
        memcpy(out, text, len);
    out[len] = '\0';
    return out;
}

static char *mg_lower_copy(const char *text, size_t len)
{
    char *out = mg_text_copy(text, len);
    size_t i;

    for (i = 0; i < len; i++) {
        if (out[i] >= 'A' && out[i] <= 'Z')
            out[i] = (char)(out[i] - 'A' + 'a');
    }
    return out;
}

static int mg_word_is(const char *text, size_t len, const char *word)
{
    size_t i;

    if (strlen(word) != len)
        return 0;
    for (i = 0; i < len; i++) {
        char a = text[i];
        char b = word[i];

        if (a >= 'A' && a <= 'Z')
            a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z')
            b = (char)(b - 'A' + 'a');
        if (a != b)
            return 0;
    }
    return 1;
}

/* Значение конфигурации в форме git: в кавычках — с раскрытием \" \\ \n \t
 * \b, без кавычек — как есть, с обрезкой хвостовых пробелов, табов и CR. */
static char *mg_config_value(const char *text, size_t len)
{
    char *out = xmalloc(len + 1);
    size_t pos = 0;
    size_t out_len = 0;

    while (pos < len && (text[pos] == ' ' || text[pos] == '\t'))
        pos++;
    if (pos < len && text[pos] == '"') {
        pos++;
        while (pos < len && text[pos] != '"') {
            if (text[pos] == '\\' && pos + 1 < len) {
                pos++;
                if (text[pos] == 'n')
                    out[out_len++] = '\n';
                else if (text[pos] == 't')
                    out[out_len++] = '\t';
                else if (text[pos] == 'b')
                    out[out_len++] = '\b';
                else
                    out[out_len++] = text[pos];
                pos++;
            } else {
                out[out_len++] = text[pos++];
            }
        }
    } else {
        size_t end = len;

        while (end > pos && (text[end - 1] == ' ' || text[end - 1] == '\t'
                             || text[end - 1] == '\r'))
            end--;
        if (end > pos) {
            memcpy(out, text + pos, end - pos);
            out_len = end - pos;
        }
    }
    out[out_len] = '\0';
    return out;
}

/* «[remote "имя"]» или «[remote.имя]»: 1 — секция remote, *name — имя. */
static int mg_config_section(const char *text, size_t len, char **name)
{
    size_t pos = 1;             /* за '[' */
    size_t start;
    size_t end;

    *name = NULL;
    start = pos;
    while (pos < len && text[pos] != ' ' && text[pos] != '\t'
           && text[pos] != '.' && text[pos] != ']')
        pos++;
    end = pos;
    if (!mg_word_is(text + start, end - start, "remote"))
        return 0;
    while (pos < len && (text[pos] == ' ' || text[pos] == '\t'))
        pos++;
    if (pos < len && text[pos] == '.') {
        pos++;
        start = pos;
        while (pos < len && text[pos] != ']')
            pos++;
        *name = mg_text_copy(text + start, pos - start);
        return 1;
    }
    if (pos < len && text[pos] == '"') {
        *name = mg_config_value(text + pos, len - pos);
        return 1;
    }
    return 0;               /* [remote] без подсекции — не про нас */
}

static struct mg_remote *mg_config_find(struct mg_config *conf,
                                        const char *name)
{
    size_t i;

    for (i = 0; i < conf->count; i++) {
        if (strcmp(conf->items[i].name, name) == 0)
            return &conf->items[i];
    }
    return NULL;
}

static struct mg_remote *mg_config_get(struct mg_config *conf,
                                       const char *name)
{
    struct mg_remote *found = mg_config_find(conf, name);

    if (found != NULL)
        return found;
    if (conf->count == conf->cap) {
        conf->cap = conf->cap > 0 ? conf->cap * 2 : 4;
        conf->items = xrealloc(conf->items,
                               conf->cap * sizeof(*conf->items));
    }
    memset(&conf->items[conf->count], 0, sizeof(conf->items[0]));
    conf->items[conf->count].name = xstrdup(name);
    conf->count++;
    return &conf->items[conf->count - 1];
}

/* Пустое значение ОЧИЩАЕТ список: проба J — «url = /a», «url = », «url = /b»
 * даёт только /b (и в -v, и в get-url --all). */
static void mg_config_url_add(struct mg_list *list, const char *value)
{
    if (value[0] == '\0') {
        mg_list_clear(list);
        return;
    }
    mg_list_add(list, value);
}

static void mg_config_parse(const unsigned char *content, uint64_t len,
                            struct mg_config *conf)
{
    size_t total = (size_t)len;
    size_t pos = 0;
    struct mg_remote *current = NULL;

    while (pos < total) {
        size_t start = pos;
        size_t end;
        size_t at;

        while (pos < total && content[pos] != '\n')
            pos++;
        end = pos;
        if (pos < total)
            pos++;
        if (end > start && content[end - 1] == '\r')
            end--;
        at = start;
        while (at < end && (content[at] == ' ' || content[at] == '\t'))
            at++;
        if (at == end)
            continue;               /* пустая строка */
        if (content[at] == '#' || content[at] == ';')
            continue;               /* комментарий */
        if (content[at] == '[') {
            char *name = NULL;

            current = NULL;
            if (mg_config_section((const char *)content + at, end - at,
                                  &name)
                && name != NULL)
                current = mg_config_get(conf, name);
            free(name);
            continue;
        }
        if (current == NULL)
            continue;
        {
            size_t eq = at;

            while (eq < end && content[eq] != '=')
                eq++;
            if (eq >= end)
                continue;           /* строки без «=» git пропускает */
            {
                size_t key_end = eq;
                char *key;
                char *value;

                while (key_end > at && (content[key_end - 1] == ' '
                                         || content[key_end - 1] == '\t'))
                    key_end--;
                key = mg_lower_copy((const char *)content + at, key_end - at);
                value = mg_config_value((const char *)content + eq + 1,
                                        end - eq - 1);
                current->has_key = 1;
                if (strcmp(key, "url") == 0)
                    mg_config_url_add(&current->urls, value);
                else if (strcmp(key, "pushurl") == 0)
                    mg_config_url_add(&current->pushurls, value);
                free(key);
                free(value);
            }
        }
    }
}

static void mg_config_load(struct mg_config *conf)
{
    char *path = mg_config_path();
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);

    memset(conf, 0, sizeof(*conf));
    if (content != NULL) {
        mg_config_parse(content, len, conf);
        free(content);
    }
    free(path);
}

static void mg_config_free(struct mg_config *conf)
{
    size_t i;

    for (i = 0; i < conf->count; i++) {
        free(conf->items[i].name);
        mg_list_free(&conf->items[i].urls);
        mg_list_free(&conf->items[i].pushurls);
    }
    free(conf->items);
    memset(conf, 0, sizeof(*conf));
}
/* Значение в форме git: экранирование ВСЕГДА, кавычки — по пробелам по краям,
 * CR, «#» и «;» (пробы E, G: «a b» и «a=b» пишутся как есть, «//a#b» и
 * « lead» — в кавычках, «a\tb» — как \ta без кавычек). */
static void mg_value_write(struct bytebuf *out, const char *value, int quote);

static void mg_value_write(struct bytebuf *out, const char *value, int quote)
{
    size_t len = strlen(value);
    size_t i;

    if (quote)
        bytebuf_add(out, "\"", 1);
    for (i = 0; i < len; i++) {
        char ch = value[i];

        if (ch == '"')
            bytebuf_add(out, "\\\"", 2);
        else if (ch == '\\')
            bytebuf_add(out, "\\\\", 2);
        else if (ch == '\t')
            bytebuf_add(out, "\\t", 2);
        else if (ch == '\n')
            bytebuf_add(out, "\\n", 2);
        else
            bytebuf_add(out, &ch, 1);
    }
    if (quote)
        bytebuf_add(out, "\"", 1);
}

/* Нужны ли кавычки: ведущий/хвостовой ПРОБЕЛ, CR, «#» или «;» (проба G:
 * ведущий ТАБ экранируется в \t и кавычек не требует). */
static int mg_value_quoted(const char *value)
{
    size_t len = strlen(value);
    size_t i;

    if (len > 0 && (value[0] == ' ' || value[len - 1] == ' '))
        return 1;
    for (i = 0; i < len; i++) {
        if (value[i] == '#' || value[i] == ';' || value[i] == '\r')
            return 1;
    }
    return 0;
}

/* Путь для сообщения об ошибке — как у git: относительно текущего каталога и
 * без пустых сегментов и «.» (git ищет .git от каталога и печатает
 * «.git/config», проба E). */
static char *mg_path_display(const char *path)
{
    char cwd[PATH_MAX];
    const char *tail = path;
    char *copy;
    char *out;
    char *cursor;
    size_t out_len = 0;
    int absolute = 0;

    if (path[0] == '/') {
        absolute = 1;
        if (getcwd(cwd, sizeof(cwd)) != NULL) {
            size_t cwd_len = strlen(cwd);

            if (strncmp(path, cwd, cwd_len) == 0 && path[cwd_len] == '/') {
                tail = path + cwd_len + 1;
                absolute = 0;
            }
        }
    }
    copy = xstrdup(tail);
    out = xmalloc(strlen(copy) + 2);
    if (absolute)
        out[out_len++] = '/';
    cursor = copy;
    while (*cursor != '\0') {
        char *start;

        while (*cursor == '/')
            cursor++;
        if (*cursor == '\0')
            break;
        start = cursor;
        while (*cursor != '\0' && *cursor != '/')
            cursor++;
        if (*cursor != '\0')
            *cursor++ = '\0';
        if (strcmp(start, ".") == 0)
            continue;
        if (out_len > 0 && !(absolute && out_len == 1))
            out[out_len++] = '/';
        memcpy(out + out_len, start, strlen(start));
        out_len += strlen(start);
    }
    out[out_len] = '\0';
    free(copy);
    return out;
}

/* Дописать секцию [remote "<имя>"] в конец конфигурации (git правку
 * существующего файла сводит к дописыванию — проба E). */
static void mg_config_append(const char *name, const char *url)
{
    char *path = mg_config_path();
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    struct bytebuf out;
    char *fetch;
    char *lock;
    size_t done = 0;
    int fd;

    memset(&out, 0, sizeof(out));
    if (content != NULL) {
        bytebuf_add(&out, content, (size_t)len);
        free(content);
        if (out.len > 0 && out.data[out.len - 1] != '\n')
            bytebuf_add(&out, "\n", 1);
    }
    bytebuf_add(&out, "[remote \"", 9);
    mg_value_write(&out, name, 0);   /* подсекция: только экранирование */
    bytebuf_add(&out, "\"]\n\turl = ", 10);
    mg_value_write(&out, url, mg_value_quoted(url));
    fetch = xmalloc(strlen(name) + 64);
    sprintf(fetch, "+refs/heads/*:refs/remotes/%s/*", name);
    bytebuf_add(&out, "\n\tfetch = ", 10);
    mg_value_write(&out, fetch, mg_value_quoted(fetch));
    bytebuf_add(&out, "\n", 1);
    free(fetch);
    lock = xmalloc(strlen(path) + 6);
    sprintf(lock, "%s.lock", path);
    fd = open(lock, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) {
        char *shown = mg_path_display(path);

        fprintf(stderr, "error: could not lock config file %s: %s\n", shown,
                strerror(errno));
        fprintf(stderr, "fatal: could not set 'remote.%s.url' to '%s'\n",
                name, url);
        free(shown);
        exit(128);
    }
    while (done < out.len) {
        ssize_t wrote = write(fd, out.data + done, out.len - done);

        if (wrote < 0) {
            int saved = errno;

            if (saved == EINTR)
                continue;
            close(fd);
            unlink(lock);
            fatal("cannot write '%s': %s", lock, strerror(saved));
        }
        done += (size_t)wrote;
    }
    if (close(fd) != 0) {
        int saved = errno;

        unlink(lock);
        fatal("cannot write '%s': %s", lock, strerror(saved));
    }
    if (rename(lock, path) != 0) {
        int saved = errno;

        unlink(lock);
        fatal("cannot rename '%s': %s", path, strerror(saved));
    }
    free(lock);
    free(path);
    free(out.data);
}

/* Имя remote: компоненты как у refs/heads/<имя>, но БЕЗ запрета точки в
 * конце компонента — git такой remote принимает (проба H: «a.», «a.b.»,
 * «-x», «a/b» годятся; «.a», «a.lock», «a..b», «a b», «a~b», «a:b», «a*b»,
 * «a[b», «a\\b», «a@{b», «a/.b», «a//b» — нет). */
static int mg_remote_name_ok(const char *name)
{
    const char *pos = name;

    if (name[0] == '\0')
        return 0;
    while (*pos != '\0') {
        const char *start = pos;
        size_t len;
        size_t i;

        while (*pos != '\0' && *pos != '/')
            pos++;
        len = (size_t)(pos - start);
        if (len == 0)
            return 0;           /* пустой компонент: //, /a, a/ */
        if (start[0] == '.')
            return 0;
        if (len >= 5 && memcmp(pos - 5, ".lock", 5) == 0)
            return 0;
        for (i = 0; i < len; i++) {
            unsigned char ch = (unsigned char)start[i];

            if (ch <= 0x20 || ch == 0x7F)
                return 0;
            if (strchr("*:?[\\^~", (int)ch) != NULL)
                return 0;
        }
        for (i = 0; i + 1 < len; i++) {
            if (start[i] == '.' && start[i + 1] == '.')
                return 0;
            if (start[i] == '@' && start[i + 1] == '{')
                return 0;
        }
        if (*pos == '/')
            pos++;
    }
    return 1;
}

static int mg_remote_ptr_cmp(const void *left, const void *right)
{
    const struct mg_remote *const *a = (const struct mg_remote *const *)left;
    const struct mg_remote *const *b = (const struct mg_remote *const *)right;

    return strcmp((*a)->name, (*b)->name);
}

/* Все remotes по возрастанию имени (побайтовая сортировка, как у git). */
static size_t mg_remote_all(struct mg_config *conf, struct mg_remote ***out)
{
    struct mg_remote **list;
    size_t count = 0;
    size_t i;

    list = xmalloc((conf->count > 0 ? conf->count : 1) * sizeof(*list));
    for (i = 0; i < conf->count; i++) {
        if (conf->items[i].has_key)
            list[count++] = &conf->items[i];
    }
    if (count > 1)
        qsort(list, count, sizeof(*list), mg_remote_ptr_cmp);
    *out = list;
    return count;
}

static void mg_remote_show(struct mg_remote *remote, int verbose)
{
    struct mg_list *push;
    size_t j;

    if (!verbose) {
        printf("%s\n", remote->name);
        return;
    }
    /* Строка fetch одна: ПЕРВЫЙ url, суффикс — только у непустого
     * (проба D: у remote без url строка — просто «имя<TAB>»). */
    printf("%s\t", remote->name);
    if (remote->urls.count > 0)
        printf("%s (fetch)", remote->urls.items[0]);
    printf("\n");
    push = remote->pushurls.count > 0 ? &remote->pushurls : &remote->urls;
    for (j = 0; j < push->count; j++)
        printf("%s\t%s (push)\n", remote->name, push->items[j]);
}

static void usage_remote(void)
{
    fputs("usage: git remote [-v | --verbose]\n"
          "   or: git remote add [-t <branch>] [-m <master>] [-f] [--tags | --no-tags] [--mirror=<fetch|push>] <name> <url>\n"
          "   or: git remote rename [--[no-]progress] <old> <new>\n"
          "   or: git remote remove <name>\n"
          "   or: git remote set-head <name> (-a | --auto | -d | --delete | <branch>)\n"
          "   or: git remote [-v | --verbose] show [-n] <name>\n"
          "   or: git remote prune [-n | --dry-run] <name>\n"
          "   or: git remote [-v | --verbose] update [-p | --prune] [(<group> | <remote>)...]\n"
          "   or: git remote set-branches [--add] <name> <branch>...\n"
          "   or: git remote get-url [--push] [--all] <name>\n"
          "   or: git remote set-url [--push] <name> <newurl> [<oldurl>]\n"
          "   or: git remote set-url --add <name> <newurl>\n"
          "   or: git remote set-url --delete <name> <url>\n"
          "\n"
          "    -v, --[no-]verbose    be verbose; must be placed before a subcommand\n"
          "\n", stderr);
}

static void usage_remote_add(void)
{
    fputs("usage: git remote add [<options>] <name> <url>\n"
          "\n"
          "    -f, --[no-]fetch      fetch the remote branches\n"
          "    --[no-]tags           import all tags and associated objects when fetching\n"
          "                          or do not fetch any tag at all (--no-tags)\n"
          "    -t, --[no-]track <branch>\n"
          "                          branch(es) to track\n"
          "    -m, --[no-]master <branch>\n"
          "                          master branch\n"
          "    --[no-]mirror[=(push|fetch)]\n"
          "                          set up remote as a mirror to push to or fetch from\n"
          "\n", stderr);
}

static void usage_remote_get_url(void)
{
    fputs("usage: git remote get-url [--push] [--all] <name>\n"
          "\n"
          "    --[no-]push           query push URLs rather than fetch URLs\n"
          "    --[no-]all            return all URLs\n"
          "\n", stderr);
}

static int mg_remote_add(struct mg_config *conf, int argc, char **argv)
{
    const char *name = NULL;
    const char *url = NULL;
    struct mg_remote **list;
    size_t count;
    size_t j;
    int end_opts = 0;
    int found = 0;
    int i;

    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            char what[192];

            snprintf(what, sizeof(what), "remote add option '%s'", arg);
            unsupported(what, "gitsignals calls only 'remote add <name> <url>'");
        }
        if (name == NULL) {
            name = arg;
            continue;
        }
        if (url == NULL) {
            url = arg;
            continue;
        }
        usage_remote_add();
        return 129;
    }
    if (name == NULL || url == NULL) {
        usage_remote_add();
        return 129;
    }
    count = mg_remote_all(conf, &list);
    for (j = 0; j < count; j++) {
        if (strcmp(list[j]->name, name) == 0) {
            found = 1;
            break;
        }
    }
    if (found) {
        /* git 2.53.0: «error: remote X already exists.» и код 3. */
        fprintf(stderr, "error: remote %s already exists.\n", name);
        free(list);
        return 3;
    }
    {
        size_t name_len = strlen(name);

        for (j = 0; j < count; j++) {
            size_t len = strlen(list[j]->name);

            if (len < name_len && name[len] == '/'
                && strncmp(list[j]->name, name, len) == 0) {
                fprintf(stderr,
                        "fatal: remote name '%s' is a subset of existing "
                        "remote '%s'\n", name, list[j]->name);
                free(list);
                return 128;
            }
        }
    }
    free(list);
    if (!mg_remote_name_ok(name)) {
        fprintf(stderr, "fatal: '%s' is not a valid remote name\n", name);
        return 128;
    }
    mg_config_append(name, url);
    return 0;
}

static int mg_remote_get_url(struct mg_config *conf, int argc, char **argv)
{
    const char *name = NULL;
    struct mg_remote *remote;
    struct mg_list *list;
    size_t j;
    int push = 0;
    int all = 0;
    int i;

    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (strcmp(arg, "--push") == 0) {
            push = 1;
            continue;
        }
        if (strcmp(arg, "--no-push") == 0) {
            push = 0;
            continue;
        }
        if (strcmp(arg, "--all") == 0) {
            all = 1;
            continue;
        }
        if (strcmp(arg, "--no-all") == 0) {
            all = 0;
            continue;
        }
        if (arg[0] == '-' && arg[1] != '\0') {
            usage_remote_get_url();
            return 129;
        }
        if (name != NULL) {
            usage_remote_get_url();
            return 129;
        }
        name = arg;
    }
    if (name == NULL) {
        usage_remote_get_url();
        return 129;
    }
    remote = mg_config_find(conf, name);
    if (remote == NULL || !remote->has_key) {
        /* git 2.53.0: без двоеточия после «remote» и код 2. */
        fprintf(stderr, "error: No such remote '%s'\n", name);
        return 2;
    }
    list = (push && remote->pushurls.count > 0) ? &remote->pushurls
                                                : &remote->urls;
    if (list->count == 0) {
        printf("%s\n", name);        /* url нет — git отдаёт само имя */
        return 0;
    }
    if (all) {
        for (j = 0; j < list->count; j++)
            printf("%s\n", list->items[j]);
        return 0;
    }
    printf("%s\n", list->items[0]);
    return 0;
}

static int cmd_remote(int argc, char **argv)
{
    struct mg_config conf;
    struct mg_remote **list;
    size_t count;
    size_t j;
    int verbose = 0;
    int i = 0;
    int result;

    mg_config_load(&conf);
    if (i < argc && (strcmp(argv[i], "-v") == 0
                     || strcmp(argv[i], "--verbose") == 0)) {
        verbose = 1;
        i++;
    }
    if (i >= argc) {
        count = mg_remote_all(&conf, &list);
        for (j = 0; j < count; j++)
            mg_remote_show(list[j], verbose);
        free(list);
        mg_config_free(&conf);
        return 0;
    }
    if (strcmp(argv[i], "add") == 0)
        result = mg_remote_add(&conf, argc - i - 1, argv + i + 1);
    else if (strcmp(argv[i], "get-url") == 0)
        result = mg_remote_get_url(&conf, argc - i - 1, argv + i + 1);
    else if (strcmp(argv[i], "remove") == 0
             || strcmp(argv[i], "rename") == 0
             || strcmp(argv[i], "set-url") == 0
             || strcmp(argv[i], "set-head") == 0
             || strcmp(argv[i], "set-branches") == 0
             || strcmp(argv[i], "show") == 0
             || strcmp(argv[i], "prune") == 0
             || strcmp(argv[i], "update") == 0) {
        char what[192];

        snprintf(what, sizeof(what), "remote %s", argv[i]);
        unsupported(what, "gitsignals calls remote -v, get-url and add only");
        result = 129;             /* unreachable: unsupported не возвращает */
    } else if (argv[i][0] == '-' && argv[i][1] != '\0') {
        usage_remote();
        result = 129;
    } else {
        fprintf(stderr, "error: unknown subcommand: `%s'\n", argv[i]);
        usage_remote();
        result = 129;
    }
    mg_config_free(&conf);
    return result;
}
/* Ядро: сборка ПАК-файла. В minigit/kernel.h этих объявлений нет (правка
 * ядра и его шапки вне среза), поэтому прототипы — здесь, дословно по
 * контракту docs/CONTRACT.md: аргументы в тех же регистрах System V AMD64. */
extern long pack_header(unsigned objects, void *buf);
extern long pack_obj_header(unsigned type, unsigned size, void *buf);
extern long pack_entry(unsigned type, unsigned size, const void *data,
                       void *buf);
extern long pack_trailer(const void *pack, uint64_t len, void *out);

/* Путь так, как его печатает git в отказе: абсолютный — как есть, иначе
 * текущий каталог и аргумент через «/» БЕЗ нормализации (проба C:
 * «/tmp/x/r/../nodir/x.bundle.lock»). */
static char *mg_join_cwd(const char *path)
{
    char cwd[PATH_MAX];
    char *out;

    if (path[0] == '/')
        return xstrdup(path);
    if (getcwd(cwd, sizeof(cwd)) == NULL)
        return xstrdup(path);
    out = xmalloc(strlen(cwd) + strlen(path) + 2);
    sprintf(out, "%s/%s", cwd, path);
    return out;
}

/* Есть ли репозиторий: у .git он найден repo_detect, у своего хранилища —
 * это objects.idx (как решает objects_open). */
static int mg_have_repository(void)
{
    char *path;
    struct stat st;
    int ok;

    if (backend == BACKEND_GIT)
        return 1;
    path = join_path(store_dir(), "objects.idx");
    ok = stat(path, &st) == 0;
    free(path);
    return ok;
}

static void MG_NORETURN bundle_need_repository(int create);

static void MG_NORETURN bundle_need_repository(int create)
{
    if (create)
        fputs("fatal: Need a repository to create a bundle.\n", stderr);
    else
        fputs("error: need a repository to verify a bundle\n", stderr);
    exit(create ? 128 : 1);
}

/* Объект целиком: 1 — есть, 0 — нет. */
static int bundle_load(struct store *store, const char *hex, unsigned *type,
                       unsigned char **body, uint64_t *len)
{
    struct kernel_idx_entry entry;
    unsigned char *data = NULL;
    int corrupt = 0;

    *body = NULL;
    *len = 0;
    if (!fsck_load(store, hex, &entry, &data, &corrupt)) {
        free(data);
        return 0;
    }
    *type = (unsigned)entry.type;
    *body = data;
    *len = entry.size;
    return 1;
}

/* Набор объектов бандла: SHA по 20 байт (ядро hist_seen через fsck_set) и
 * типы рядом — порядок добавления сохраняется, для ПАКа набор сортируется. */
struct bundle_obj {
    char hex[41];
    unsigned type;
};

struct bundle_objs {
    struct fsck_set set;
    struct bundle_obj *items;
    size_t count;
    size_t cap;
};

static void bundle_objs_begin(struct bundle_objs *objs)
{
    memset(objs, 0, sizeof(*objs));
    fsck_set_init(&objs->set);
}

static void bundle_objs_free(struct bundle_objs *objs)
{
    free(objs->items);
    fsck_set_free(&objs->set);
    memset(objs, 0, sizeof(*objs));
}

/* 1 — объект новый и добавлен, 0 — уже был. */
static int bundle_objs_add(struct bundle_objs *objs, const char *hex,
                           unsigned type)
{
    if (fsck_set_add(&objs->set, hex) != 0)
        return 0;
    if (objs->count == objs->cap) {
        objs->cap = objs->cap > 0 ? objs->cap * 2 : 64;
        objs->items = xrealloc(objs->items,
                               objs->cap * sizeof(*objs->items));
    }
    memcpy(objs->items[objs->count].hex, hex, 41);
    objs->items[objs->count].type = type;
    objs->count++;
    return 1;
}

struct bundle_work {
    char (*items)[41];
    size_t count;
    size_t cap;
};

static void bundle_work_push(struct bundle_work *work, const char *hex)
{
    if (work->count == work->cap) {
        work->cap = work->cap > 0 ? work->cap * 2 : 64;
        work->items = xrealloc(work->items,
                               work->cap * sizeof(*work->items));
    }
    memcpy(work->items[work->count], hex, 41);
    work->count++;
}

/* Все объекты, достижимые от корней: коммит — дерево и родители, дерево —
 * записи (gitlink 160000 не разворачивается: это чужой репозиторий), тег —
 * цель, блоб — ничего. Обход в ширину очередью: история бывает глубже стека. */
static void bundle_collect(struct store *store, struct bundle_objs *objs,
                           char **roots, size_t root_count)
{
    struct bundle_work work;
    size_t i;

    memset(&work, 0, sizeof(work));
    for (i = 0; i < root_count; i++)
        bundle_work_push(&work, roots[i]);
    while (work.count > 0) {
        char hex[41];
        unsigned type = 0;
        unsigned char *body = NULL;
        uint64_t len = 0;

        work.count--;
        memcpy(hex, work.items[work.count], 41);
        if (!bundle_load(store, hex, &type, &body, &len)) {
            free(work.items);
            fatal("bad object %s", hex);
        }
        if (!bundle_objs_add(objs, hex, type)) {
            free(body);
            continue;
        }
        if (type == OBJ_COMMIT) {
            unsigned char tree[20];
            uint64_t cursor = 0;

            if (commit_tree_sha(body, len, tree) == 1) {
                char tree_hex[41];

                if (sha_bin_to_hex(tree, tree_hex) == 1) {
                    tree_hex[40] = '\0';
                    bundle_work_push(&work, tree_hex);
                }
            }
            for (;;) {
                commit_next_parent_s_request request;
                struct kernel_parent parent;
                char parent_hex[41];

                memset(&request, 0, sizeof(request));
                request.body = (uint64_t)(uintptr_t)body;
                request.len = len;
                request.cursor = (uint64_t)(uintptr_t)&cursor;
                request.out = (uint64_t)(uintptr_t)&parent;
                if (commit_next_parent_s(&request) != 1)
                    break;
                memcpy(parent_hex, (const char *)(uintptr_t)parent.hex, 40);
                parent_hex[40] = '\0';
                bundle_work_push(&work, parent_hex);
            }
        } else if (type == OBJ_TREE) {
            uint64_t cursor = 0;

            for (;;) {
                tree_next_entry_s_request request;
                struct kernel_tree_entry item;
                char entry_hex[41];

                memset(&request, 0, sizeof(request));
                request.body = (uint64_t)(uintptr_t)body;
                request.len = len;
                request.cursor = (uint64_t)(uintptr_t)&cursor;
                request.out = (uint64_t)(uintptr_t)&item;
                if (tree_next_entry_s(&request) != 1)
                    break;
                if ((item.mode & 0170000) == 0160000)
                    continue;       /* gitlink: объекта у нас нет */
                if (sha_bin_to_hex((const void *)(uintptr_t)item.sha,
                                  entry_hex) != 1)
                    break;
                entry_hex[40] = '\0';
                bundle_work_push(&work, entry_hex);
            }
        } else if (type == OBJ_TAG) {
            tag_target_request request;
            unsigned char target[20];
            char target_hex[41];

            memset(&request, 0, sizeof(request));
            request.body = (uint64_t)(uintptr_t)body;
            request.len = len;
            request.sha = (uint64_t)(uintptr_t)target;
            if (tag_target(&request) == 1
                && sha_bin_to_hex(target, target_hex) == 1) {
                target_hex[40] = '\0';
                bundle_work_push(&work, target_hex);
            }
        }
        free(body);
    }
    free(work.items);
}

static int bundle_obj_cmp(const void *left, const void *right)
{
    const struct bundle_obj *a = (const struct bundle_obj *)left;
    const struct bundle_obj *b = (const struct bundle_obj *)right;

    return strcmp(a->hex, b->hex);
}

/* out = pos минус neg (как разность множеств у git: объект, достижимый от
 * предпосылки, в пак не попадает, даже если достижим и от ссылки). */
static void bundle_subtract(struct bundle_objs *out, struct bundle_objs *pos,
                            struct bundle_objs *neg)
{
    size_t i;

    for (i = 0; i < pos->count; i++) {
        if (fsck_set_has(&neg->set, pos->items[i].hex))
            continue;
        bundle_objs_add(out, pos->items[i].hex, pos->items[i].type);
    }
}
/* Ссылки, попавшие в шапку: имя КАК У GIT (полное имя ссылки или HEAD) и
 * SHA её объекта. Повтор имени — одна строка (проба E: main main). */
struct bundle_ref {
    char *name;
    char sha[41];
};

struct bundle_refs {
    struct bundle_ref *items;
    size_t count;
    size_t cap;
};

static void bundle_ref_push(struct bundle_refs *refs, const char *name,
                            const char *sha)
{
    size_t i;

    for (i = 0; i < refs->count; i++) {
        if (strcmp(refs->items[i].name, name) == 0)
            return;
    }
    if (refs->count == refs->cap) {
        refs->cap = refs->cap > 0 ? refs->cap * 2 : 8;
        refs->items = xrealloc(refs->items,
                               refs->cap * sizeof(*refs->items));
    }
    refs->items[refs->count].name = xstrdup(name);
    memcpy(refs->items[refs->count].sha, sha, 41);
    refs->count++;
}

static void bundle_refs_free(struct bundle_refs *refs)
{
    size_t i;

    for (i = 0; i < refs->count; i++)
        free(refs->items[i].name);
    free(refs->items);
    memset(refs, 0, sizeof(*refs));
}

/* Шаблон --glob: звезда совпадает и с «/» (проба D: шаблон refs/heads/ со
 * звёздочкой находит refs/heads/a/b), а шаблон без звёзд — это имя целиком
 * или каталог (refs/heads/a находит refs/heads/a/b). Префикс refs/
 * добавляется, если шаблон с него не начинается (heads/ со звёздочкой
 * находит refs/heads/...). */
static int bundle_glob_match(const char *pattern, const char *name)
{
    if (strpbrk(pattern, "*?") == NULL) {
        size_t len = strlen(pattern);

        if (strcmp(pattern, name) == 0)
            return 1;
        if (len > 0 && pattern[len - 1] == '/')
            return strncmp(pattern, name, len) == 0;
        return strncmp(pattern, name, len) == 0 && name[len] == '/';
    }
    while (*pattern != '\0') {
        if (*pattern == '*') {
            pattern++;
            for (;;) {
                if (bundle_glob_match(pattern, name))
                    return 1;
                if (*name == '\0')
                    return 0;
                name++;
            }
        }
        if (*name == '\0')
            return 0;
        if (*pattern == '?') {
            pattern++;
            name++;
            continue;
        }
        if (*pattern != *name)
            return 0;
        pattern++;
        name++;
    }
    return *name == '\0';
}

static void bundle_refs_load(struct refset *set, int *loaded)
{
    if (*loaded)
        return;
    refs_load(set, refs_root());
    *loaded = 1;
}

/* --glob=<шаблон>: все ссылки по шаблону, в порядке for_each_ref (по имени). */
static void bundle_add_glob(struct refset *set, const char *pattern,
                            struct bundle_refs *refs)
{
    char *full;
    size_t i;

    if (strncmp(pattern, "refs/", 5) == 0) {
        full = xstrdup(pattern);
    } else {
        full = xmalloc(strlen(pattern) + 6);
        sprintf(full, "refs/%s", pattern);
    }
    for (i = 0; i < set->count; i++) {
        struct ref_entry *entry = &set->items[i];

        if (!entry->resolved)
            continue;
        if (!bundle_glob_match(full, entry->name))
            continue;
        bundle_ref_push(refs, entry->name, entry->sha);
    }
    free(full);
}

/* --all: все ссылки по возрастанию имени, затем HEAD (проба D: --all даёт
 * refs/heads/..., refs/remotes/..., refs/signals/..., refs/tags/..., HEAD). */
static void bundle_add_all(struct refset *set, struct bundle_refs *refs)
{
    char head[41];
    size_t i;

    for (i = 0; i < set->count; i++) {
        if (!set->items[i].resolved)
            continue;
        bundle_ref_push(refs, set->items[i].name, set->items[i].sha);
    }
    if (head_target(set, NULL, refs_root(), head))
        bundle_ref_push(refs, "HEAD", head);
}

/* Ссылка, объект которой ушёл в предпосылки, из шапки ВЫПАДАЕТ: у git она
 * помечена «неинтересной» и строки не даёт (проба K: main side ^side — в
 * шапке только main; main --not main — «Refusing to create empty bundle»). */
static void bundle_refs_drop_excluded(struct bundle_refs *refs,
                                      struct bundle_objs *neg)
{
    size_t i = 0;

    while (i < refs->count) {
        if (fsck_set_has(&neg->set, refs->items[i].sha)) {
            free(refs->items[i].name);
            memmove(&refs->items[i], &refs->items[i + 1],
                    (refs->count - i - 1) * sizeof(*refs->items));
            refs->count--;
            continue;
        }
        i++;
    }
}

/* Аргумент — имя ссылки? Тогда *name — ПОЛНОЕ имя (как в шапке бандла),
 * out — SHA объекта ссылки. Правила rev-parse: "", refs/, refs/tags/,
 * refs/heads/, refs/remotes/ и refs/remotes/<имя>/HEAD. Выражения вида
 * main~1 и голые SHA сюда не попадают: у git такие аргументы строки в
 * шапке не дают (проба D — «Refusing to create empty bundle»). */
static int bundle_ref_by_name(struct refset *set, const char *arg,
                              char **name, char out[41])
{
    static const char *const prefixes[] = {
        "", "refs/", "refs/tags/", "refs/heads/", "refs/remotes/",
    };
    char buffer[4096];
    size_t arg_len = strlen(arg);
    size_t i;

    for (i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t prefix_len = strlen(prefixes[i]);
        size_t full_len = prefix_len + arg_len;

        if (full_len >= sizeof(buffer))
            return 0;
        memcpy(buffer, prefixes[i], prefix_len);
        memcpy(buffer + prefix_len, arg, arg_len + 1);
        if (lookup_ref(set, NULL, refs_root(), buffer, full_len, out)) {
            *name = mg_text_copy(buffer, full_len);
            return 1;
        }
        if (i + 1 == sizeof(prefixes) / sizeof(prefixes[0])
            && full_len + 5 < sizeof(buffer)) {
            memcpy(buffer + full_len, "/HEAD", 6);
            if (lookup_ref(set, NULL, refs_root(), buffer, full_len + 5,
                           out)) {
                *name = mg_text_copy(buffer, full_len + 5);
                return 1;
            }
        }
    }
    return 0;
}

/* Отрицательный аргумент: разыменовать цепочку тегов до коммита. */
static int bundle_peel_commit(struct store *store, struct refset *set,
                              int *loaded, const char *arg, char out[41])
{
    char hex[41];
    int steps;

    bundle_refs_load(set, loaded);
    if (!resolve_rev(store, set, NULL, refs_root(), arg, hex))
        return 0;
    for (steps = 0; steps < 64; steps++) {
        unsigned type = 0;
        unsigned char *body = NULL;
        uint64_t len = 0;

        if (!bundle_load(store, hex, &type, &body, &len)) {
            free(body);
            return 0;
        }
        if (type == OBJ_COMMIT) {
            free(body);
            memcpy(out, hex, 41);
            return 1;
        }
        if (type == OBJ_TAG) {
            tag_target_request request;
            unsigned char target[20];
            int ok;

            memset(&request, 0, sizeof(request));
            request.body = (uint64_t)(uintptr_t)body;
            request.len = len;
            request.sha = (uint64_t)(uintptr_t)target;
            ok = tag_target(&request) == 1
                 && sha_bin_to_hex(target, hex) == 1;
            free(body);
            if (!ok)
                return 0;
            hex[40] = '\0';
            continue;
        }
        free(body);
        return 0;
    }
    return 0;
}

/* Первая строка сообщения коммита — комментарий предпосылки в шапке
 * (проба E: «-6610ba63… two»; у git это subject). */
static char *bundle_subject(struct store *store, const char *hex)
{
    unsigned type = 0;
    unsigned char *body = NULL;
    uint64_t len = 0;
    size_t start = 0;
    size_t end;
    int found = 0;
    char *out;

    if (!bundle_load(store, hex, &type, &body, &len)
        || type != OBJ_COMMIT) {
        free(body);
        return xstrdup("");
    }
    {
        uint64_t i;

        for (i = 0; i + 1 < len; i++) {
            if (body[i] == '\n' && body[i + 1] == '\n') {
                start = (size_t)i + 2;
                found = 1;
                break;
            }
        }
    }
    if (!found) {
        free(body);
        return xstrdup("");
    }
    end = start;
    while (end < (size_t)len && body[end] != '\n')
        end++;
    out = mg_text_copy((const char *)body + start, end - start);
    free(body);
    return out;
}

struct bundle_pre {
    char hex[41];
    int64_t when;
};

static int bundle_pre_cmp(const void *left, const void *right)
{
    const struct bundle_pre *a = (const struct bundle_pre *)left;
    const struct bundle_pre *b = (const struct bundle_pre *)right;

    if (a->when > b->when)
        return -1;
    if (a->when < b->when)
        return 1;
    return strcmp(a->hex, b->hex);
}

/* Предпосылки — ГРАНИЦЫ обхода (rev-list --boundary): каждый коммит ВНЕ пака,
 * который является родителем коммита В паке. Пробы K, L: main ^v1 даёт ДВЕ
 * строки (оба вырезанных родителя), линейное main ^HEAD~N — одну (родитель
 * включённого коммита), main ^orphan — ни одной. Порядок — по времени
 * коммитера, как порядок выдачи rev-list. Никакого «отбрасывания предка»
 * нет: проба L показала, что git пишет ОБА вырезанных родителя, даже когда
 * один из них предок другого. */
static void bundle_prereqs(struct store *store, struct bundle_objs *objs,
                           struct mg_list *out)
{
    struct fsck_set seen;
    struct bundle_pre *list = NULL;
    size_t count = 0;
    size_t cap = 0;
    size_t i;

    fsck_set_init(&seen);
    for (i = 0; i < objs->count; i++) {
        unsigned type = 0;
        unsigned char *body = NULL;
        uint64_t len = 0;
        uint64_t cursor = 0;

        if (objs->items[i].type != OBJ_COMMIT)
            continue;
        if (!bundle_load(store, objs->items[i].hex, &type, &body, &len))
            continue;
        for (;;) {
            commit_next_parent_s_request request;
            struct kernel_parent parent;
            char parent_hex[41];

            memset(&request, 0, sizeof(request));
            request.body = (uint64_t)(uintptr_t)body;
            request.len = len;
            request.cursor = (uint64_t)(uintptr_t)&cursor;
            request.out = (uint64_t)(uintptr_t)&parent;
            if (commit_next_parent_s(&request) != 1)
                break;
            memcpy(parent_hex, (const char *)(uintptr_t)parent.hex, 40);
            parent_hex[40] = '\0';
            if (fsck_set_has(&objs->set, parent_hex))
                continue;       /* родитель тоже в паке — не граница */
            if (fsck_set_add(&seen, parent_hex) != 0)
                continue;       /* уже кандидат */
            {
                unsigned ptype = 0;
                unsigned char *pbody = NULL;
                uint64_t plen = 0;
                long when = -1;

                if (bundle_load(store, parent_hex, &ptype, &pbody, &plen)
                    && ptype == OBJ_COMMIT)
                    when = commit_committer_time(pbody, plen);
                free(pbody);
                if (count == cap) {
                    cap = cap > 0 ? cap * 2 : 8;
                    list = xrealloc(list, cap * sizeof(*list));
                }
                memcpy(list[count].hex, parent_hex, 41);
                list[count].when = when < 0 ? 0 : (int64_t)when;
                count++;
            }
        }
        free(body);
    }
    fsck_set_free(&seen);
    if (count > 1)
        qsort(list, count, sizeof(*list), bundle_pre_cmp);
    for (i = 0; i < count; i++)
        mg_list_add(out, list[i].hex);
    free(list);
}
/* ПАК-файл бандла: заголовок ядра, по записи на объект (дельт нет — такой
 * пак git принимает, приёмка среза это и проверяет), трейлер SHA-1 ядром. */
static unsigned char *bundle_pack(struct store *store, struct bundle_objs *objs,
                                  size_t *out_len)
{
    unsigned char *buf;
    size_t cap;
    size_t written;
    size_t i;

    if (objs->count > 0xFFFFFFFFu)
        fatal("too many objects for a pack");
    if (objs->count > 1)
        qsort(objs->items, objs->count, sizeof(*objs->items),
              bundle_obj_cmp);
    cap = 12 + 20 + objs->count * 64;
    buf = xmalloc(cap);
    if (pack_header((unsigned)objs->count, buf) != 12)
        fatal("pack_header failed");
    written = 12;
    for (i = 0; i < objs->count; i++) {
        unsigned type = 0;
        unsigned char *body = NULL;
        uint64_t len = 0;
        uint64_t need;
        long got;

        if (!bundle_load(store, objs->items[i].hex, &type, &body, &len))
            fatal("bad object %s", objs->items[i].hex);
        if (len > 0xFFFFFFFFu) {
            free(body);
            fatal("object %s is too large for a pack", objs->items[i].hex);
        }
        /* Тело сжимает deflate_dyn; запас 2*len + 1024 — тот же, что у
         * zlib_pack свободного объекта. */
        need = (uint64_t)len * 2 + 1024 + 32;
        if ((uint64_t)written + need + 20 > (uint64_t)cap) {
            while ((uint64_t)written + need + 20 > (uint64_t)cap)
                cap = cap > 0 ? cap * 2 : 1024;
            buf = xrealloc(buf, cap);
        }
        got = pack_entry(type, (unsigned)len, body, buf + written);
        free(body);
        if (got <= 0)
            fatal("pack_entry failed for %s", objs->items[i].hex);
        written += (size_t)got;
    }
    if (pack_trailer(buf, (uint64_t)written, buf + written) != 20)
        fatal("pack_trailer failed");
    written += 20;
    *out_len = written;
    return buf;
}

/* Запись бандла: <файл>.lock через O_CREAT|O_EXCL и rename, как git.
 * Занятый путь к каталогу — дословно «fatal: Unable to create '<путь>.lock'». */
static void bundle_write(const char *file, const unsigned char *data,
                         size_t len)
{
    char *absolute = mg_join_cwd(file);
    char *lock = xmalloc(strlen(absolute) + 6);
    size_t done = 0;
    int fd;

    sprintf(lock, "%s.lock", absolute);
    fd = open(lock, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) {
        fprintf(stderr, "fatal: Unable to create '%s': %s\n", lock,
                strerror(errno));
        exit(128);
    }
    while (done < len) {
        ssize_t wrote = write(fd, data + done, len - done);

        if (wrote < 0) {
            int saved = errno;

            if (saved == EINTR)
                continue;
            close(fd);
            unlink(lock);
            fatal("cannot write '%s': %s", lock, strerror(saved));
        }
        done += (size_t)wrote;
    }
    if (close(fd) != 0) {
        int saved = errno;

        unlink(lock);
        fatal("cannot write '%s': %s", lock, strerror(saved));
    }
    if (rename(lock, absolute) != 0) {
        int saved = errno;

        unlink(lock);
        fatal("cannot rename '%s': %s", absolute, strerror(saved));
    }
    free(lock);
    free(absolute);
}

static void usage_bundle_main(void)
{
    fputs("usage: git bundle create [-q | --quiet | --progress]\n"
          "                         [--version=<version>] <file> <git-rev-list-args>\n"
          "   or: git bundle verify [-q | --quiet] <file>\n"
          "   or: git bundle list-heads <file> [<refname>...]\n"
          "   or: git bundle unbundle [--progress] <file> [<refname>...]\n"
          "\n", stderr);
}

static void usage_bundle_create(void)
{
    fputs("usage: git bundle create [-q | --quiet | --progress]\n"
          "                         [--version=<version>] <file> <git-rev-list-args>\n"
          "\n"
          "    -q, --[no-]quiet      do not show progress meter\n"
          "    --[no-]progress       show progress meter\n"
          "    --[no-]version <n>    specify bundle format version\n"
          "\n", stderr);
}

static void usage_bundle_verify(void)
{
    fputs("usage: git bundle verify [-q | --quiet] <file>\n"
          "\n"
          "    -q, --[no-]quiet      do not show bundle details\n"
          "\n", stderr);
}

/* bundle create <файл> [--glob=<шаблон>] [<ref>...] [^<ref>|--not <ref>...]
 * Опции create стоят ДО файла: после файла аргументы уходят в rev-list
 * (проба F: «--glob» после файла — «unknown option» и код 129). */
static int cmd_bundle_create(struct store *store, int argc, char **argv)
{
    const char *file = NULL;
    struct bundle_refs refs;
    struct mg_list negs;
    struct refset set;
    int loaded = 0;
    int sense = 1;
    int i;

    memset(&refs, 0, sizeof(refs));
    memset(&negs, 0, sizeof(negs));
    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (file == NULL) {
            /* Опции create стоят ДО файла: parse_options git останавливается
             * на первом не-опционном аргументе, а незнакомая опция здесь —
             * «error: unknown option» и код 129 (проба J). */
            if (strcmp(arg, "-q") == 0 || strcmp(arg, "--quiet") == 0
                || strcmp(arg, "--no-quiet") == 0)
                continue;
            if (arg[0] == '-' && arg[1] != '\0') {
                fprintf(stderr, "error: unknown option `%s'\n",
                        skip_dashes(arg));
                usage_bundle_create();
                return 129;
            }
            file = arg;
            continue;
        }
        /* Аргументы rev-list — после файла (он уже разобран): --glob, --all,
         * --not, ^rev и ревизии. Незнакомое здесь — «error: unrecognized
         * argument» и код 1 (проба J). */
        if (strcmp(arg, "--quiet") == 0 || strcmp(arg, "--no-quiet") == 0)
            continue;
        if (strncmp(arg, "--glob=", 7) == 0) {
            bundle_refs_load(&set, &loaded);
            bundle_add_glob(&set, arg + 7, &refs);
            continue;
        }
        if (strcmp(arg, "--glob") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "fatal: --glob requires a value\n");
                return 128;
            }
            i++;
            bundle_refs_load(&set, &loaded);
            bundle_add_glob(&set, argv[i], &refs);
            continue;
        }
        if (strcmp(arg, "--all") == 0) {
            bundle_refs_load(&set, &loaded);
            bundle_add_all(&set, &refs);
            continue;
        }
        if (strcmp(arg, "--not") == 0) {
            sense = !sense;
            continue;
        }
        if (strcmp(arg, "--") == 0)
            break;              /* дальше идут пути: у git пустой бандл */
        if (arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "error: unrecognized argument: %s\n", arg);
            return 1;
        }
        bundle_refs_load(&set, &loaded);
        if (arg[0] == '^') {
            char peeled[41];

            if (!bundle_peel_commit(store, &set, &loaded, arg + 1, peeled)) {
                fprintf(stderr, "fatal: bad revision '%s'\n", arg);
                return 128;
            }
            mg_list_add(&negs, peeled);
            continue;
        }
        if (!sense) {
            char peeled[41];

            if (!bundle_peel_commit(store, &set, &loaded, arg, peeled)) {
                fprintf(stderr, "fatal: bad revision '%s'\n", arg);
                return 128;
            }
            mg_list_add(&negs, peeled);
            continue;
        }
        {
            char *name = NULL;
            char sha[41];

            if (bundle_ref_by_name(&set, arg, &name, sha)) {
                bundle_ref_push(&refs, name, sha);
                free(name);
                continue;
            }
            /* Не ссылка (sha, <rev>~1, ^{…}) — строки в шапке нет, как у git,
             * но аргумент обязан РАЗРЕШАТЬСЯ: иначе «ambiguous argument». */
            {
                char probe[41];

                if (!resolve_rev(store, &set, NULL, refs_root(), arg, probe))
                    ambiguous_argument(arg);
            }
        }
    }
    if (file == NULL) {
        fputs("fatal: need a <file> argument\n\n", stderr);
        usage_bundle_create();
        free(negs.items);
        bundle_refs_free(&refs);
        return 129;
    }
    if (refs.count == 0) {
        fputs("fatal: Refusing to create empty bundle.\n", stderr);
        mg_list_free(&negs);
        bundle_refs_free(&refs);
        return 128;
    }
    {
        struct bundle_objs pos;
        struct bundle_objs neg;
        struct bundle_objs final;
        struct mg_list prereqs;
        char **roots;
        size_t i2;

        bundle_objs_begin(&pos);
        bundle_objs_begin(&neg);
        bundle_objs_begin(&final);
        memset(&prereqs, 0, sizeof(prereqs));
        roots = xmalloc(refs.count * sizeof(*roots));
        for (i2 = 0; i2 < refs.count; i2++)
            roots[i2] = refs.items[i2].sha;
        bundle_collect(store, &pos, roots, refs.count);
        free(roots);
        if (negs.count > 0)
            bundle_collect(store, &neg, negs.items, negs.count);
        bundle_refs_drop_excluded(&refs, &neg);
        if (refs.count == 0) {
            fputs("fatal: Refusing to create empty bundle.\n", stderr);
            bundle_objs_free(&pos);
            bundle_objs_free(&neg);
            bundle_objs_free(&final);
            mg_list_free(&negs);
            bundle_refs_free(&refs);
            return 128;
        }
        bundle_subtract(&final, &pos, &neg);
        bundle_prereqs(store, &final, &prereqs);
        {
            struct bytebuf out;
            unsigned char *pack;
            size_t pack_len = 0;

            memset(&out, 0, sizeof(out));
            bytebuf_add(&out, "# v2 git bundle\n", 16);
            for (i2 = 0; i2 < prereqs.count; i2++) {
                char *subject = bundle_subject(store, prereqs.items[i2]);

                bytebuf_add(&out, "-", 1);
                bytebuf_add(&out, prereqs.items[i2], 40);
                bytebuf_add(&out, " ", 1);
                bytebuf_add(&out, subject, strlen(subject));
                bytebuf_add(&out, "\n", 1);
                free(subject);
            }
            for (i2 = 0; i2 < refs.count; i2++) {
                bytebuf_add(&out, refs.items[i2].sha, 40);
                bytebuf_add(&out, " ", 1);
                bytebuf_add(&out, refs.items[i2].name,
                            strlen(refs.items[i2].name));
                bytebuf_add(&out, "\n", 1);
            }
            bytebuf_add(&out, "\n", 1);
            if (final.count > 0) {
                pack = bundle_pack(store, &final, &pack_len);
                bytebuf_add(&out, pack, pack_len);
                free(pack);
            }
            bundle_write(file, out.data, out.len);
            free(out.data);
        }
        mg_list_free(&prereqs);
        bundle_objs_free(&pos);
        bundle_objs_free(&neg);
        bundle_objs_free(&final);
    }
    mg_list_free(&negs);
    bundle_refs_free(&refs);
    return 0;
}
/* Объект есть в хранилище (проверка предпосылок при verify). */
static int bundle_object_exists(struct store *store, const char *hex)
{
    if (backend == BACKEND_GIT)
        return git_object_exists(hex);
    {
        struct kernel_idx_entry entry;

        store_lookup(store, hex, &entry);
        return entry.found == 1;
    }
}

struct bundle_line {
    char sha[41];
    char *name;             /* у предпосылок не нужно: free сразу */
};

/* Строка шапки: «[-]<40 hex> <имя>». 1 — разобрана, 0 — нет. */
static int bundle_parse_line(const unsigned char *line, size_t len,
                             int *prereq, char sha[41], char **name)
{
    size_t pos = 0;
    size_t i;

    *prereq = 0;
    *name = NULL;
    if (len > 0 && line[0] == '-') {
        *prereq = 1;
        pos = 1;
    }
    if (len < pos + 41)
        return 0;
    for (i = 0; i < 40; i++) {
        unsigned char ch = line[pos + i];

        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f')
              || (ch >= 'A' && ch <= 'F')))
            return 0;
    }
    if (line[pos + 40] != ' ')
        return 0;
    memcpy(sha, line + pos, 40);
    sha[40] = '\0';
    for (i = 0; i < 40; i++) {
        if (sha[i] >= 'A' && sha[i] <= 'F')
            sha[i] = (char)(sha[i] - 'A' + 'a');
    }
    *name = mg_text_copy((const char *)line + pos + 41, len - pos - 41);
    return 1;
}

static void bundle_lines_free(struct bundle_line *list, size_t count)
{
    size_t i;

    for (i = 0; i < count; i++)
        free(list[i].name);
    free(list);
}

static void bundle_line_push(struct bundle_line **list, size_t *count,
                             size_t *cap, const char sha[41], char *name)
{
    if (*count == *cap) {
        *cap = *cap > 0 ? *cap * 2 : 8;
        *list = xrealloc(*list, *cap * sizeof(**list));
    }
    memcpy((*list)[*count].sha, sha, 41);
    (*list)[*count].name = name;
    (*count)++;
}

/* bundle verify <файл>: git проверяет ШАПКУ и наличие предпосылок в
 * репозитории; сам ПАК не проверяется (пробы B: обрезанный файл, шапка без
 * пака и пак с испорченным байтом дают «is okay» и код 0). */
static int cmd_bundle_verify(struct store *store, int argc, char **argv)
{
    const char *file = NULL;
    uint64_t len = 0;
    unsigned char *content;
    struct bundle_line *refs = NULL;
    struct bundle_line *pre = NULL;
    size_t ref_count = 0;
    size_t ref_cap = 0;
    size_t pre_count = 0;
    size_t pre_cap = 0;
    size_t pos;
    int quiet = 0;
    int i;

    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (strcmp(arg, "-q") == 0 || strcmp(arg, "--quiet") == 0) {
            quiet = 1;
            continue;
        }
        if (strcmp(arg, "--no-quiet") == 0) {
            quiet = 0;
            continue;
        }
        if (arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "error: unknown option `%s'\n", skip_dashes(arg));
            usage_bundle_verify();
            return 129;
        }
        if (file != NULL) {
            usage_bundle_verify();
            return 129;
        }
        file = arg;
    }
    if (file == NULL) {
        fputs("fatal: need a <file> argument\n\n", stderr);
        usage_bundle_verify();
        return 129;
    }
    {
        struct stat st;

        if (lstat(file, &st) != 0) {
            fprintf(stderr, "error: could not open '%s'\n", file);
            return 1;
        }
        if (!S_ISREG(st.st_mode)) {
            fprintf(stderr, "error: '%s' does not look like a v2 or v3 "
                    "bundle file\n", file);
            return 1;
        }
    }
    content = read_file_if_exists(file, &len);
    if (content == NULL) {
        fprintf(stderr, "error: could not open '%s'\n", file);
        return 1;
    }
    {
        size_t first = 0;

        while (first < (size_t)len && content[first] != '\n')
            first++;
        if (!(first == 15 && memcmp(content, "# v2 git bundle", 15) == 0)
            && !(first == 15
                 && memcmp(content, "# v3 git bundle", 15) == 0)) {
            fprintf(stderr, "error: '%s' does not look like a v2 or v3 "
                    "bundle file\n", file);
            free(content);
            return 1;
        }
        pos = first < (size_t)len ? first + 1 : (size_t)len;
    }
    /* v3: строки «@ключ=значение»; формат объектов у нас только sha1. */
    while (pos < (size_t)len && content[pos] == '@') {
        size_t end = pos;

        while (end < (size_t)len && content[end] != '\n')
            end++;
        if (end - pos > 15
            && memcmp(content + pos, "@object-format=", 15) == 0
            && !(end - pos == 19
                 && memcmp(content + pos + 15, "sha1", 4) == 0)) {
            char what[192];

            snprintf(what, sizeof(what), "bundle object format '%.*s'",
                     (int)(end - pos - 15), (const char *)content + pos + 15);
            free(content);
            unsupported(what, "only sha1 bundles are read");
        }
        pos = end < (size_t)len ? end + 1 : (size_t)len;
    }
    while (pos < (size_t)len) {
        size_t end = pos;

        while (end < (size_t)len && content[end] != '\n')
            end++;
        if (end >= (size_t)len) {
            /* Хвост без перевода строки git не разбирает вовсе: у него
             * strbuf_getwholeline_fd на EOF возвращает ошибку, и строка
             * пропускается (проба C: обрезанный файл — «0 refs» и код 0). */
            break;
        }
        if (end == pos) {
            pos = end + 1;      /* пустая строка: дальше ПАК */
            break;
        }
        {
            int prereq = 0;
            char sha[41];
            char *name = NULL;

            if (!bundle_parse_line(content + pos, end - pos, &prereq, sha,
                                   &name)) {
                fprintf(stderr,
                        "error: unrecognized header: %.*s (%d)\n",
                        (int)(end - pos), (const char *)content + pos,
                        (int)(end - pos));
                free(name);
                free(content);
                bundle_lines_free(refs, ref_count);
                bundle_lines_free(pre, pre_count);
                return 1;
            }
            if (prereq) {
                free(name);
                bundle_line_push(&pre, &pre_count, &pre_cap, sha, NULL);
            } else {
                bundle_line_push(&refs, &ref_count, &ref_cap, sha, name);
            }
        }
        pos = end + 1;
    }
    free(content);
    {
        int *missing = NULL;
        size_t miss = 0;
        size_t k;

        if (pre_count > 0) {
            missing = xmalloc(pre_count * sizeof(*missing));
            memset(missing, 0, pre_count * sizeof(*missing));
            for (k = 0; k < pre_count; k++) {
                if (!bundle_object_exists(store, pre[k].sha)) {
                    missing[k] = 1;
                    miss++;
                }
            }
        }
        if (miss > 0) {
            fputs("error: Repository lacks these prerequisite commits:\n",
                  stderr);
            for (k = 0; k < pre_count; k++) {
                if (missing[k])
                    fprintf(stderr, "error: %s \n", pre[k].sha);
            }
            free(missing);
            bundle_lines_free(refs, ref_count);
            bundle_lines_free(pre, pre_count);
            return 1;
        }
        free(missing);
    }
    if (!quiet) {
        size_t k;

        if (ref_count == 1)
            printf("The bundle contains this ref:\n");
        else
            printf("The bundle contains these %lu refs:\n",
                   (unsigned long)ref_count);
        for (k = 0; k < ref_count; k++)
            printf("%s %s\n", refs[k].sha, refs[k].name);
        if (pre_count == 0) {
            printf("The bundle records a complete history.\n");
        } else {
            if (pre_count == 1)
                printf("The bundle requires this ref:\n");
            else
                printf("The bundle requires these %lu refs:\n",
                       (unsigned long)pre_count);
            /* git печатает «<sha> » — пустое имя предпосылки и пробел. */
            for (k = 0; k < pre_count; k++)
                printf("%s \n", pre[k].sha);
        }
        printf("The bundle uses this hash algorithm: sha1\n");
    }
    fprintf(stderr, "%s is okay\n", file);
    bundle_lines_free(refs, ref_count);
    bundle_lines_free(pre, pre_count);
    return 0;
}

/* Шапка бандла общим путём для list-heads и unbundle: 0 — прочитана,
 * 1 — файла нет или это не бандл (тексты git печатаются здесь же). Разбор
 * тот же, что у verify (срез 32), поэтому вынесен отдельной функцией. */
static int bundle_header_lines(const char *file, struct bundle_line **refs,
                               size_t *ref_count, struct bundle_line **pre,
                               size_t *pre_count)
{
    uint64_t len = 0;
    unsigned char *content;
    size_t ref_cap = 0;
    size_t pre_cap = 0;
    size_t pos;
    struct stat st;

    if (lstat(file, &st) != 0) {
        fprintf(stderr, "error: could not open '%s'\n", file);
        return 1;
    }
    if (!S_ISREG(st.st_mode)) {
        fprintf(stderr, "error: '%s' does not look like a v2 or v3 "
                "bundle file\n", file);
        return 1;
    }
    content = read_file_if_exists(file, &len);
    if (content == NULL) {
        fprintf(stderr, "error: could not open '%s'\n", file);
        return 1;
    }
    {
        size_t first = 0;

        while (first < (size_t)len && content[first] != '\n')
            first++;
        if (!(first == 15 && memcmp(content, "# v2 git bundle", 15) == 0)
            && !(first == 15
                 && memcmp(content, "# v3 git bundle", 15) == 0)) {
            fprintf(stderr, "error: '%s' does not look like a v2 or v3 "
                    "bundle file\n", file);
            free(content);
            return 1;
        }
        pos = first < (size_t)len ? first + 1 : (size_t)len;
    }
    while (pos < (size_t)len && content[pos] == '@') {
        size_t end = pos;

        while (end < (size_t)len && content[end] != '\n')
            end++;
        if (end - pos > 15
            && memcmp(content + pos, "@object-format=", 15) == 0
            && !(end - pos == 19
                 && memcmp(content + pos + 15, "sha1", 4) == 0)) {
            char what[192];

            snprintf(what, sizeof(what), "bundle object format '%.*s'",
                     (int)(end - pos - 15), (const char *)content + pos + 15);
            free(content);
            unsupported(what, "only sha1 bundles are read");
        }
        pos = end < (size_t)len ? end + 1 : (size_t)len;
    }
    while (pos < (size_t)len) {
        size_t end = pos;
        int prereq = 0;
        char sha[41];
        char *name = NULL;

        while (end < (size_t)len && content[end] != '\n')
            end++;
        if (end >= (size_t)len)
            break;              /* хвост без перевода строки не разбирается */
        if (end == pos) {
            pos = end + 1;      /* пустая строка: дальше ПАК */
            break;
        }
        if (!bundle_parse_line(content + pos, end - pos, &prereq, sha,
                               &name)) {
            fprintf(stderr, "error: unrecognized header: %.*s (%d)\n",
                    (int)(end - pos), (const char *)content + pos,
                    (int)(end - pos));
            free(name);
            free(content);
            bundle_lines_free(*refs, *ref_count);
            bundle_lines_free(*pre, *pre_count);
            *refs = NULL;
            *pre = NULL;
            *ref_count = 0;
            *pre_count = 0;
            return 1;
        }
        if (prereq) {
            bundle_line_push(pre, pre_count, &pre_cap, sha, NULL);
            free(name);
        } else {
            bundle_line_push(refs, ref_count, &ref_cap, sha, name);
        }
        pos = end + 1;
    }
    free(content);
    return 0;
}

/* Ссылка печатается, если её имя названо в командной строке (точное
 * совпадение: проба R4 — «side» без refs/ не совпадает с refs/heads/side),
 * либо если имён не называли вовсе. */
static int bundle_name_wanted(const char *name, char **names, int count)
{
    int i;

    if (count == 0)
        return 1;
    for (i = 0; i < count; i++)
        if (names[i] != NULL && strcmp(names[i], name) == 0)
            return 1;
    return 0;
}

static void usage_bundle_list_heads(FILE *out)
{
    fputs("usage: " PROGRAM " bundle list-heads <file> [<refname>...]\n"
          "\n", out);
}

static void usage_bundle_unbundle(FILE *out)
{
    fputs("usage: " PROGRAM " bundle unbundle [--progress] <file>"
          " [<refname>...]\n"
          "\n"
          "    --[no-]progress       show progress meter\n"
          "\n", out);
}

/* bundle list-heads <файл> [<ссылка>...] — печать шапки бандла строками
 * «<sha> <имя>» в порядке шапки (пробы R2, R5). Работает и ВНЕ репозитория
 * (R14), и без него: объекты не читаются вовсе. Коды: 0 — напечатано (в том
 * числе ничего), 1 — файла нет или это не бандл, 129 — нет аргумента. */
static int cmd_bundle_list_heads(int argc, char **argv)
{
    struct bundle_line *refs = NULL;
    struct bundle_line *pre = NULL;
    size_t ref_count = 0;
    size_t pre_count = 0;
    char **names = NULL;
    int name_count = 0;
    const char *file = NULL;
    int end_opts = 0;
    int i;
    int rc;

    names = xmalloc(sizeof(char *) * (size_t)(argc > 0 ? argc : 1));
    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "-h") == 0) {
            usage_bundle_list_heads(stdout);
            free(names);
            return 129;
        }
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            unknown_flag(arg);
            usage_bundle_list_heads(stderr);
            free(names);
            return 129;
        }
        if (file == NULL) {
            file = arg;
            continue;
        }
        names[name_count++] = (char *)arg;
    }
    if (file == NULL) {
        fputs("fatal: need a <file> argument\n\n", stderr);
        usage_bundle_list_heads(stderr);
        free(names);
        return 129;
    }
    rc = bundle_header_lines(file, &refs, &ref_count, &pre, &pre_count);
    if (rc != 0) {
        free(names);
        return rc;
    }
    {
        size_t k;

        for (k = 0; k < ref_count; k++)
            if (refs[k].name != NULL
                && bundle_name_wanted(refs[k].name, names, name_count))
                printf("%s %s\n", refs[k].sha, refs[k].name);
    }
    bundle_lines_free(refs, ref_count);
    bundle_lines_free(pre, pre_count);
    free(names);
    return 0;
}

static int cmd_bundle_unbundle(int argc, char **argv);

static int cmd_bundle(int argc, char **argv)
{
    struct store store;

    if (argc == 0) {
        fputs("error: need a subcommand\n", stderr);
        usage_bundle_main();
        return 129;             /* проба H13: у git 2.53.0 код 129 */
    }
    if (strcmp(argv[0], "create") == 0) {
        if (!mg_have_repository())
            bundle_need_repository(1);
        objects_open(&store, store_dir());
        return cmd_bundle_create(&store, argc - 1, argv + 1);
    }
    if (strcmp(argv[0], "verify") == 0) {
        if (!mg_have_repository())
            bundle_need_repository(0);
        objects_open(&store, store_dir());
        return cmd_bundle_verify(&store, argc - 1, argv + 1);
    }
    if (strcmp(argv[0], "list-heads") == 0)
        return cmd_bundle_list_heads(argc - 1, argv + 1);
    if (strcmp(argv[0], "unbundle") == 0)
        return cmd_bundle_unbundle(argc - 1, argv + 1);
    fprintf(stderr, "error: unknown subcommand: \x60%s'\n", argv[0]);
    usage_bundle_main();
    return 129;
}


/* ================= срез 33: транспорт (2) — fetch и push =================
 *
 * gitsignals зовёт обмен ровно так (grep по ~/Projects/gitsignals/gitsignals.sh):
 *   git -C "$REPO" fetch --quiet --no-tags "$spec" '+<шаблон>:refs/signals-sync/<…>' …
 *   git -C "$REPO" push  --quiet "$spec" '<шаблон>:<шаблон>' …
 * spec у него — realpath каталога репозитория либо (для fetch) файл-бандл.
 * Правила git 2.53.0 сняты пробами build/minigit-22_probe_{a..m}.{sh,log}.
 *
 * Что делает git (пробы a..m):
 *   * fetch по каталогу копирует в приёмник ОБЪЕКТЫ, достижимые от вершин
 *     совпавших ссылок, и обновляет ссылки приёмника по refspec; префикс «+»
 *     разрешает откат, без него откат — « ! [rejected] … (non-fast-forward)»
 *     и код 1 (проба C4), --quiet глушит текст, но не код (C6);
 *   * FETCH_HEAD пишется ВСЕГДА, даже когда ни одна ссылка не совпала
 *     (пустой файл, проба E1). Формат строки — «<sha>\t\t<описание>», где
 *     описание: «branch '<имя>' of <spec>», «tag '<имя>' of <spec>»,
 *     «'<полное имя>' of <spec>»; у фетча без refspec — просто «<spec>»;
 *     автоследование тегов добавляет «<sha>\tnot-for-merge\ttag '<имя>' of
 *     <spec>» (B9, F5, F7);
 *   * статусы fetch идут в STDERR после строки «From <spec>»:
 *     « * [new ref]         <src> -> <dst>», «   <old7>..<new7>  <src> -> <dst>»,
 *     « + <old7>...<new7> <src> -> <dst>  (forced update)»,
 *     « ! [rejected]        <src> -> <dst>  (non-fast-forward)»,
 *     « t [tag update]      t1         -> t1»; совпадающие ссылки не
 *     печатаются вовсе (C2). Сводка выровнена в поле 17 (по 7 знаков
 *     сокращения), имя источника — в поле max(10, самое длинное из
 *     выводимых) + 1 (пробы I, J: «a          -> b», «a                    ->
 *     aa» рядом с 20-значным именем);
 *   * push копирует объекты, достижимые от отправляемых вершин, обновляет
 *     ссылки ПРИЁМНИКА (лок-файлы и packed-refs — слой среза 30) и печатает
 *     статусы в STDERR после «To <spec>»; «Everything up-to-date», когда
 *     менять нечего. Не-fast-forward для refs/heads отклоняется (« ! [rejected]
 *     old -> old (non-fast-forward)», код 1), для прочих ссылок откат
 *     РАЗРЕШЁН (D7: приёмник принял откат refs/signals-sync/ver/v5). Удаление
 *     «:<ref>» печатает « - [deleted]         <ref>»; в НЕ-голый приёмник пуш
 *     в проверенную ветку отклоняется (E16). У push удалённое имя НЕ
 *     выравнивается («a -> b», проба H);
 *   * и fetch, и push по умолчанию тянут за собой ТЕГИ: fetch — те, чьи
 *     объекты после обмена есть локально (и лёгкие тоже, F7), push — только
 *     annotated и только достижимые от отправляемых вершин (F1, G8);
 *   * fetch из БАНДЛА читает шапку и ПАК и ставит ВСЕ объекты пака (проба M:
 *     запрошена одна ссылка — в приёмнике все объекты пака), шапка служит
 *     источником имён; предпосылки, которых у приёмника нет, отвергают fetch
 *     кодом 1 и текстом «error: Repository lacks these prerequisite commits:»
 *     (E8);
 *   * приёмник и источник — настоящий .git (рабочее дерево, голый,
 *     упакованный) или своё хранилище; для fetch ещё и бандл. Сети: «://» и
 *     scp-подобное «хост:путь» — отказ 129 с причиной.
 *
 * Как сделано. Сторона-пир открывается «контекстом репозитория»: снимок
 * глобального состояния (.git-слой объектов и уровень ссылок, включая кэш
 * абсолютного пути refs/) переключается на пира, работа идёт ТЕМИ ЖЕ
 * функциями, что и со своим репозиторием, затем состояние возвращается.
 * Объекты копируются СВОБОДНЫМИ (слой среза 29) — так же поступает git на
 * объёмах gitsignals (проба A6: после fetch 6 свободных объектов); на
 * объёмах выше своего порога git пакует, у нас всегда свободные — это
 * расхождение названо в отчёте и проверяется по НАБОРУ объектов.
 */

/* Каталог хранилища «чужой» стороны обмена: пока он задан, store_dir()
 * отдаёт его (клиент работает в cwd, пир лежит в другом каталоге). */
static char *repo_override_dir;

/* Снимок состояния репозитория. Всё, что зависит от того, ГДЕ лежит
 * репозиторий, живёт в глобальных переменных (.git-слой среза 22–23c и
 * уровень ссылок среза 30); снимок переносит их на пира и обратно. */
struct repo_ctx {
    int backend;
    char *git_dir;
    char *git_common;
    char *override_dir;
    char *refs_base;                /* кэш git_refs_abs */
    /* .git-слой объектов: пути, переписи, паки и кэши разжатых тел */
    char *objects_path;
    unsigned char *keys;
    size_t keys_count;
    int keys_ready;
    char cache_hex[41];
    int cache_ready;
    unsigned cache_type;
    uint64_t cache_size;
    unsigned char *cache_body;
    struct git_pack *packs;
    size_t packs_count;
    size_t packs_cap;
    int packs_ready;
    uint64_t packed_objects;
    /* Срез 34: таблицы кэша с кучи — снимок ПЕРЕНОСИТ владение, как packs. */
    struct git_pobj **slots;
    uint64_t pobj_bytes;
    unsigned long long pobj_tick;
    size_t *bucket;
    size_t *next;
    size_t *lru_prev;
    size_t *lru_next;
    size_t pobj_slot_count;
    size_t lru_head;
    size_t lru_tail;
    size_t free_hint;
    struct git_meta metas[GIT_META_SLOTS];
    int loose_seen;
};

/* Глобальное состояние — в пустое (свежий .git-слой, своего хранилища нет). */
static void repo_ctx_clear(void)
{
    backend = BACKEND_STORE;
    git_dir = NULL;
    git_common = NULL;
    repo_override_dir = NULL;
    git_refs_base = NULL;
    git_objects_path = NULL;
    git_keys = NULL;
    git_keys_count = 0;
    git_keys_ready = 0;
    git_cache_hex[0] = '\0';
    git_cache_ready = 0;
    git_cache_type = 0;
    git_cache_size = 0;
    git_cache_body = NULL;
    git_packs = NULL;
    git_packs_count = 0;
    git_packs_cap = 0;
    git_packs_ready = 0;
    git_packed_objects = 0;
    /* Таблицы кэша не освобождаются: их забирает снимок (repo_ctx_capture). */
    git_pobj_slots = NULL;
    git_pobj_next = NULL;
    git_pobj_bucket = NULL;
    git_pobj_lru_prev = NULL;
    git_pobj_lru_next = NULL;
    git_pobj_slot_count = PACK_CACHE_SLOTS_DEFAULT;
    git_pobj_bytes = 0;
    git_pobj_tick = 0;
    git_pobj_lru_head = 0;
    git_pobj_lru_tail = 0;
    git_pobj_free_hint = 0;
    memset(git_metas, 0, sizeof(git_metas));
    git_loose_seen = -1;
}

/* Забрать текущее состояние в снимок (глобальное становится пустым). */
static void repo_ctx_capture(struct repo_ctx *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->backend = backend;
    ctx->git_dir = git_dir;
    ctx->git_common = git_common;
    ctx->override_dir = repo_override_dir;
    ctx->refs_base = git_refs_base;
    ctx->objects_path = git_objects_path;
    ctx->keys = git_keys;
    ctx->keys_count = git_keys_count;
    ctx->keys_ready = git_keys_ready;
    memcpy(ctx->cache_hex, git_cache_hex, sizeof(ctx->cache_hex));
    ctx->cache_ready = git_cache_ready;
    ctx->cache_type = git_cache_type;
    ctx->cache_size = git_cache_size;
    ctx->cache_body = git_cache_body;
    ctx->packs = git_packs;
    ctx->packs_count = git_packs_count;
    ctx->packs_cap = git_packs_cap;
    ctx->packs_ready = git_packs_ready;
    ctx->packed_objects = git_packed_objects;
    ctx->slots = git_pobj_slots;
    ctx->pobj_bytes = git_pobj_bytes;
    ctx->pobj_tick = git_pobj_tick;
    ctx->bucket = git_pobj_bucket;
    ctx->next = git_pobj_next;
    ctx->lru_prev = git_pobj_lru_prev;
    ctx->lru_next = git_pobj_lru_next;
    ctx->pobj_slot_count = git_pobj_slot_count;
    ctx->lru_head = git_pobj_lru_head;
    ctx->lru_tail = git_pobj_lru_tail;
    ctx->free_hint = git_pobj_free_hint;
    memcpy(ctx->metas, git_metas, sizeof(ctx->metas));
    ctx->loose_seen = git_loose_seen;
    repo_ctx_clear();
}

/* Поставить состояние из снимка (указатели переезжают, память не копируется). */
static void repo_ctx_install(const struct repo_ctx *ctx)
{
    backend = ctx->backend;
    git_dir = ctx->git_dir;
    git_common = ctx->git_common;
    repo_override_dir = ctx->override_dir;
    git_refs_base = ctx->refs_base;
    git_objects_path = ctx->objects_path;
    git_keys = ctx->keys;
    git_keys_count = ctx->keys_count;
    git_keys_ready = ctx->keys_ready;
    memcpy(git_cache_hex, ctx->cache_hex, sizeof(git_cache_hex));
    git_cache_ready = ctx->cache_ready;
    git_cache_type = ctx->cache_type;
    git_cache_size = ctx->cache_size;
    git_cache_body = ctx->cache_body;
    git_packs = ctx->packs;
    git_packs_count = ctx->packs_count;
    git_packs_cap = ctx->packs_cap;
    git_packs_ready = ctx->packs_ready;
    git_packed_objects = ctx->packed_objects;
    /* Таблицы ПИРА отпускаются (снимок владеет своими), затем ставятся
     * таблицы снимка — указатели переезжают, память не копируется. */
    pack_cache_drop();
    git_pobj_slots = ctx->slots;
    git_pobj_bytes = ctx->pobj_bytes;
    git_pobj_tick = ctx->pobj_tick;
    git_pobj_bucket = ctx->bucket;
    git_pobj_next = ctx->next;
    git_pobj_lru_prev = ctx->lru_prev;
    git_pobj_lru_next = ctx->lru_next;
    git_pobj_slot_count = ctx->pobj_slot_count;
    git_pobj_lru_head = ctx->lru_head;
    git_pobj_lru_tail = ctx->lru_tail;
    git_pobj_free_hint = ctx->free_hint;
    memcpy(git_metas, ctx->metas, sizeof(git_metas));
    git_loose_seen = ctx->loose_seen;
}


/* ================================ пир ==================================
 *
 * Пир — сторона обмена: каталог настоящего .git (рабочее дерево, его .git,
 * голый репозиторий), каталог своего хранилища либо бандл-файл. Ссылки пира
 * читаются из его каталога напрямую (refs_load принимает каталог), объекты
 * .git и своего хранилища — через контекст репозитория, объекты бандла — из
 * разобранного пака.
 */
enum { PEER_NONE = 0, PEER_GIT, PEER_STORE, PEER_BUNDLE };

struct peer {
    int kind;
    char *spec;                 /* как передано в командной строке */
    char *path;                 /* абсолютный путь каталога или файла */
    char *git_dir;              /* PEER_GIT: каталог метаданных */
    char *common;               /* PEER_GIT: общий каталог ссылок */
    char *refs_dir;             /* откуда читаются ссылки и HEAD */
    struct store store;         /* PEER_STORE: открытое хранилище */
    int store_opened;
    struct refset set;          /* ссылки пира */
    int refs_loaded;
    int nonbare;                /* PEER_GIT: есть рабочее дерево */
    /* бандл: шапка, предпосылки, содержимое файла и разобранные записи пака */
    struct bundle_line *lines;
    size_t line_count;
    struct bundle_line *pre;
    size_t pre_count;
    unsigned char *file;
    uint64_t file_len;
    struct transport_entry *entries;
    size_t entry_count;
};

/* Объект обмена: тело, тип и SHA. Список копится целиком в памяти: объём
 * ограничен размером передаваемой истории, у gitsignals это единицы
 * килобайт (узлы — коммиты с маленькими блобами). */
struct transfer_obj {
    char hex[41];
    unsigned type;
    unsigned char *body;
    uint64_t len;
};

struct transfer {
    struct transfer_obj *items;
    size_t count;
    size_t cap;
    uint64_t bytes;
};

/* Запись пака бандла до разрешения дельт. */
struct transport_entry {
    uint64_t offset;            /* смещение записи в паке */
    unsigned type;              /* 1..4 — недельтовая, 0 — дельта */
    uint64_t size;              /* длина тела (у дельты — длина дельты) */
    int delta;                  /* 0 нет, 1 OFS_DELTA, 2 REF_DELTA */
    uint64_t base_offset;       /* OFS_DELTA */
    char base_hex[41];          /* REF_DELTA */
    uint64_t cursor;            /* АДРЕС первого байта zlib-потока */
    unsigned char *body;        /* разжатое тело (у дельты — сама дельта) */
    uint64_t body_len;
    char hex[41];               /* SHA готового объекта */
    int resolved;
};

static void transfer_free(struct transfer *list)
{
    size_t i;

    for (i = 0; i < list->count; i++)
        free(list->items[i].body);
    free(list->items);
    memset(list, 0, sizeof(*list));
}

/* Отказ «не репозиторий» — дословно как у git 2.53.0 (пробы B10, B11,
 * D17, D20): две строки fatal, пустая строка и две строки совета. */
static void MG_NORETURN transport_no_repo(const char *spec)
{
    fprintf(stderr, "fatal: '%s' does not appear to be a git repository\n"
                    "fatal: Could not read from remote repository.\n"
                    "\n"
                    "Please make sure you have the correct access rights\n"
                    "and the repository exists.\n", spec);
    exit(128);
}

/* Имя источника в текстах fetch: git отбрасывает хвостовой «/» и хвостовой
 * «.git» («xyz.git» -> «xyz», «src/.git» -> «src/», «src/» -> «src», проба
 * build/minigit-22_probe_p.log). У push спец печатается как передан. */
static char *transport_spec_name(const char *spec)
{
    char *out = xstrdup(spec);
    size_t len = strlen(out);

    while (len > 0 && out[len - 1] == '/')
        out[--len] = '\0';
    if (len >= 4 && strcmp(out + len - 4, ".git") == 0)
        out[len - 4] = '\0';
    return out;
}

/* Сеть? У git это «схема://…» либо scp-подобное «хост:путь». */
static int transport_is_url(const char *spec)
{
    const char *p;

    if (strstr(spec, "://") != NULL)
        return 1;
    for (p = spec; *p != '\0' && *p != '/'; p++) {
        if (*p == ':')
            return 1;           /* «git@host:path», «host:path» */
    }
    return 0;
}

/* Локальный путь из специ: file://<абс.путь> и file://localhost/<путь> —
 * это локальный путь (git их принимает, проба q1); остальные «хост:…» —
 * сеть. Возвращает NULL, если специ — локальный путь как есть. */
static char *transport_file_url_path(const char *spec)
{
    const char *rest;

    if (strncmp(spec, "file://", 7) != 0)
        return NULL;
    rest = spec + 7;
    if (strncmp(rest, "localhost/", 10) == 0)
        rest += 9;              /* оставляем ведущий «/» */
    if (rest[0] != '/') {
        char what[512];

        snprintf(what, sizeof(what), "transport '%s'", spec);
        unsupported(what, "only file:// with a local absolute path is "
                          "supported; no network, ssh or http");
    }
    return xstrdup(rest);
}

/* Значение ключа из конфигурации ПРИЁМНИКА (слои system+global+его config);
 * объявлено заранее: peer_begin читает core.bare, а описана функция ниже. */
static int peer_config_get(struct peer *peer, const char *section,
                           const char *key, char *out, size_t cap);

static void peer_begin(struct peer *peer, const char *spec, int is_dst)
{
    struct stat st;
    char *idx;
    char *open_path;

    memset(peer, 0, sizeof(*peer));
    peer->store.idx_fd = -1;
    peer->store.bin_fd = -1;
    peer->spec = xstrdup(spec);
    open_path = transport_file_url_path(spec);
    if (open_path == NULL && transport_is_url(spec)) {
        char what[512];

        snprintf(what, sizeof(what), "transport '%s'", spec);
        unsupported(what, "gitsignals exchanges only local directories and "
                          "bundle files; no network, ssh or http");
    }
    if (open_path == NULL)
        open_path = xstrdup(spec);
    if (stat(open_path, &st) != 0) {
        free(open_path);
        transport_no_repo(spec);
    }
    if (S_ISDIR(st.st_mode)) {
        struct stat ist;

        peer->path = path_absolute(open_path);
        idx = join_path(open_path, "objects.idx");
        if (stat(idx, &ist) == 0) {
            free(idx);
            peer->kind = PEER_STORE;
            store_open(&peer->store, open_path, is_dst);
            peer->store_opened = 1;
            peer->refs_dir = peer->path;
            free(open_path);
            return;
        }
        free(idx);
        {
            char *found = git_dir_at(open_path);

            if (found != NULL) {
                peer->kind = PEER_GIT;
                peer->git_dir = path_absolute(found);
                peer->common = path_absolute(common_dir_for(found));
                peer->refs_dir = peer->common;
                /* Рабочее дерево — каталог, отличный от каталога
                 * метаданных: у голого репозитория каталог один. Срез 71:
                 * главнее этого — core.bare из СЛОЁВ конфигурации
                 * приёмника, как у git (проба 50: приёмник с
                 * «core.bare = true» пускает push в проверенную ветку). */
                peer->nonbare = strcmp(peer->git_dir, peer->path) != 0;
                {
                    char bare_value[64];
                    int bare_flag = 0;

                    if (peer_config_get(peer, "core", "bare", bare_value,
                                        sizeof(bare_value))
                        && cfg_bool_value(bare_value, &bare_flag))
                        peer->nonbare = !bare_flag;
                }
                free(found);
                free(open_path);
                return;
            }
        }
        free(open_path);
        transport_no_repo(spec);
    }
    if (S_ISREG(st.st_mode)) {
        if (is_dst) {
            char what[512];

            snprintf(what, sizeof(what), "push into '%s'", spec);
            unsupported(what, "gitsignals forbids sending into a bundle "
                              "file; a bundle is created for fetch only");
        }
        peer->kind = PEER_BUNDLE;
        peer->path = path_absolute(open_path);
        peer->refs_dir = peer->path;
        free(open_path);
        return;
    }
    free(open_path);
    transport_no_repo(spec);
}

static void peer_free(struct peer *peer)
{
    free(peer->spec);
    free(peer->path);
    free(peer->git_dir);
    free(peer->common);
    if (peer->store_opened) {
        store_close(&peer->store);
        free(peer->store.idx_path);
        free(peer->store.bin_path);
        free(peer->store.idx);
        free(peer->store.table);
        free(peer->store.sorted_keys);
        peer->store_opened = 0;
    }
    memset(peer, 0, sizeof(*peer));
}

/* Ссылки пира: у .git и своего хранилища — refs_load по его каталогу, у
 * бандла — строки шапки. */
static void peer_refs_load(struct peer *peer)
{
    size_t i;

    if (peer->refs_loaded)
        return;
    peer->refs_loaded = 1;
    if (peer->kind == PEER_BUNDLE) {
        for (i = 0; i < peer->line_count; i++) {
            if (peer->lines[i].name == NULL)
                continue;
            refset_put(&peer->set, peer->lines[i].name,
                       strlen(peer->lines[i].name), peer->lines[i].sha,
                       NULL, 0, 0);
        }
        for (i = 0; i < peer->set.count; i++)
            ref_resolve(&peer->set, &peer->set.items[i], 0);
        if (peer->set.count > 1)
            qsort(peer->set.items, peer->set.count,
                  sizeof(*peer->set.items), ref_name_cmp);
        refset_reindex(&peer->set);
        return;
    }
    refs_load(&peer->set, peer->refs_dir);
}

/* ============================ refspec =================================
 *
 * «[+]<src>[:<dst>]», src и dst могут содержать ОДИН «*». Удаление — пустой
 * src («:<dst>»), у fetch пустой src запрещён. Формы отказов как у git:
 * мусор в refspec (второе двоеточие) — «fatal: invalid refspec '<arg>'» и
 * 128 (проба C18), «*» без пары — тот же отказ (C17).
 */
struct refspec {
    int force;
    int wildcard;
    char *src;                  /* NULL — удаление (у push) */
    char *dst;                  /* NULL — двоеточия не было */
};

static void refspec_parse(const char *arg, struct refspec *spec)
{
    const char *colon;
    const char *src;

    memset(spec, 0, sizeof(*spec));
    src = arg;
    if (src[0] == '+') {
        spec->force = 1;
        src++;
    }
    colon = strchr(src, ':');
    if (colon == NULL) {
        spec->src = xstrdup(src);
        spec->dst = NULL;
    } else {
        if (strchr(colon + 1, ':') != NULL) {
            fprintf(stderr, "fatal: invalid refspec '%s'\n", arg);
            exit(128);
        }
        spec->src = mg_text_copy(src, (size_t)(colon - src));
        spec->dst = xstrdup(colon + 1);
    }
    if (spec->src[0] != '\0' && strchr(spec->src, '*') != NULL) {
        spec->wildcard = 1;
        if (spec->dst == NULL
            || strchr(spec->dst, '*') == NULL
            || strchr(spec->dst, '*') != strrchr(spec->dst, '*')
            || strchr(spec->src, '*') != strrchr(spec->src, '*')) {
            fprintf(stderr, "fatal: invalid refspec '%s'\n", arg);
            exit(128);
        }
    }
}

static void refspec_free(struct refspec *spec)
{
    free(spec->src);
    free(spec->dst);
    memset(spec, 0, sizeof(*spec));
}

/* Совпадение шаблона «префикс*суффикс» с именем: 1 — совпало, середина — в
 * *middle и *middle_len. Шаблон без «*» сравнивается целиком. */
static int refspec_match(const char *pattern, const char *name,
                         const char **middle, size_t *middle_len)
{
    const char *star = strchr(pattern, '*');
    size_t prefix_len;
    size_t suffix_len;
    size_t name_len;

    if (star == NULL)
        return strcmp(pattern, name) == 0;
    prefix_len = (size_t)(star - pattern);
    suffix_len = strlen(star + 1);
    name_len = strlen(name);
    if (name_len < prefix_len + suffix_len)
        return 0;
    if (memcmp(name, pattern, prefix_len) != 0)
        return 0;
    if (memcmp(name + name_len - suffix_len, star + 1, suffix_len) != 0)
        return 0;
    *middle = name + prefix_len;
    *middle_len = name_len - prefix_len - suffix_len;
    return 1;
}

/* Имя приёмника из шаблона: «*» заменяется серединой совпавшего имени. */
static char *refspec_target(const char *pattern, const char *middle,
                            size_t middle_len)
{
    const char *star = strchr(pattern, '*');
    size_t prefix_len;
    char *out;

    if (star == NULL)
        return xstrdup(pattern);
    prefix_len = (size_t)(star - pattern);
    out = xmalloc(strlen(pattern) + middle_len + 1);
    memcpy(out, pattern, prefix_len);
    memcpy(out + prefix_len, middle, middle_len);
    strcpy(out + prefix_len + middle_len, star + 1);
    return out;
}

/* Записать ссылку у указанной стороны: у .git — лок-файл и rename (слой
 * среза 30), у своего хранилища — свободный файл и строка refs.list. */
static void transport_ref_put(int is_git, const char *dir, const char *name,
                              const char hex[41])
{
    if (!is_git) {
        ref_store_put(dir, name, hex);
        return;
    }
    {
        struct ref_lock lock;

        if (ref_lock_take(dir, name, REF_CTX_PLAIN, name, &lock) != 0)
            fatal("cannot lock ref '%s'", name);
        ref_lock_write(&lock, hex);
        ref_lock_drop(dir, name, &lock);
    }
}

/* Удалить ссылку у указанной стороны (packed-refs вместе с peeled-строкой). */
static void transport_ref_delete(int is_git, const char *dir,
                                 const char *name)
{
    if (!is_git) {
        ref_store_delete(dir, name, REF_CTX_PLAIN);
        return;
    }
    {
        struct ref_lock lock;

        if (ref_lock_take(dir, name, REF_CTX_PLAIN, name, &lock) != 0)
            fatal("cannot lock ref '%s'", name);
        if (unlink(lock.ref_path) != 0 && errno != ENOENT)
            fatal("cannot delete '%s': %s", lock.ref_path, strerror(errno));
        packed_remove(dir, name, REF_CTX_PLAIN);
        ref_lock_drop(dir, name, &lock);
    }
}

/* Значение ссылки в наборе: 1 — 40 hex в out. */
static int set_lookup(struct refset *set, const char *name, char out[41])
{
    struct ref_entry *entry = refset_find(set, name, strlen(name));

    entry = ref_resolve(set, entry, 0);
    if (entry != NULL && entry->resolved) {
        memcpy(out, entry->sha, 41);
        return 1;
    }
    return 0;
}

/* Стар — предок нового: 1 — да (в том числе когда они равны). */
static int transport_is_ancestor(struct store *store, const char *old_hex,
                                 const char *new_hex)
{
    unsigned char old_sha[20];
    unsigned char new_sha[20];

    if (strcmp(old_hex, new_hex) == 0)
        return 1;
    if (sha_hex_to_bin(old_hex, old_sha) != 1
        || sha_hex_to_bin(new_hex, new_sha) != 1)
        return 0;
    return mb_reaches(store, old_sha, new_sha);
}

/* Есть ли объект в текущем репозитории (объект уже установлен). */
static int transport_have_object(struct store *store, const char *hex)
{
    struct kernel_idx_entry entry;

    store_lookup(store, hex, &entry);
    return entry.found == 1;
}

/* Строка обмена: код, сводка (поле 17), удалённое имя (поле remote_width;
 * 0 — без выравнивания), локальное имя и пояснение в скобках. Формы сняты
 * пробами C, G, H, I, J. */
static void transport_line_put(char code, const char *summary,
                               const char *remote, const char *local,
                               size_t remote_width, const char *note,
                               int note_gap)
{
    fprintf(stderr, " %c %-*s ", code, 17, summary);
    if (local == NULL) {
        /* Удаление ссылки: пары «источник -> приёмник» нет (проба D13). */
        fprintf(stderr, "%s", remote);
    } else if (remote_width > 0) {
        fprintf(stderr, "%-*s -> %s", (int)remote_width, remote, local);
    } else {
        fprintf(stderr, "%s -> %s", remote, local);
    }
    if (note != NULL)
        fprintf(stderr, note_gap == 2 ? "  (%s)" : " (%s)", note);
    fputc('\n', stderr);
}

/* Сводка обновления: сокращения old..new (у отката old...new). Длина
 * сокращения — store_abbrev_length, то есть та же, что у rev-parse --short
 * (в маленьких репозиториях 7 знаков, как у git). */
static void fetch_summary(char *out, size_t cap, struct store *store,
                          const char *old_hex, const char *new_hex,
                          int forced)
{
    size_t old_len = store_abbrev_length(store, old_hex, 0);
    size_t new_len = store_abbrev_length(store, new_hex, 0);

    if (old_len < 7)
        old_len = 7;
    if (new_len < 7)
        new_len = 7;
    if (old_len > 40)
        old_len = 40;
    if (new_len > 40)
        new_len = 40;
    snprintf(out, cap, "%.*s%s%.*s", (int)old_len, old_hex,
             forced ? "..." : "..", (int)new_len, new_hex);
}

/* Описание источника для FETCH_HEAD: «branch 'x' of <spec>», «tag 'x' of
 * <spec>» либо «'refs/…' of <spec>» (пробы A5, B1, G7). */
static char *fetch_head_desc(const char *refname, const char *spec)
{
    char *out = xmalloc(strlen(refname) + strlen(spec) + 32);

    if (strncmp(refname, "refs/heads/", 11) == 0)
        sprintf(out, "branch '%s' of %s", refname + 11, spec);
    else if (strncmp(refname, "refs/tags/", 10) == 0)
        sprintf(out, "tag '%s' of %s", refname + 10, spec);
    else
        sprintf(out, "'%s' of %s", refname, spec);
    return out;
}

/* Одна строка обмена и действие к ней. */
struct transport_op {
    char code;                  /* '*', ' ', '+', '!', 't', '-' */
    char summary[32];
    char *remote;               /* как показывать источник */
    char *local;                /* как показывать приёмник */
    char *note;                 /* пояснение в скобках, NULL — нет */
    int action;                 /* 0 — ничего, 1 — запись, 2 — удаление */
    char *target;               /* имя ссылки, которая меняется */
    char hex[41];               /* новое значение */
    char old_hex[41];           /* прежнее значение (журнал fetch, срез 28) */
    int verb;                   /* 0 storing head, 1 fast-forward, 2 forced-update */
    int status;                 /* 1 — строка в FETCH_HEAD */
    int not_for_merge;          /* 1 — строка автоследования тега */
    char fh_sha[41];
    char *fh_desc;
};

struct transport_ops {
    struct transport_op *items;
    size_t count;
    size_t cap;
};

static struct transport_op *ops_push(struct transport_ops *ops)
{
    if (ops->count == ops->cap) {
        ops->cap = ops->cap > 0 ? ops->cap * 2 : 8;
        ops->items = xrealloc(ops->items, ops->cap * sizeof(*ops->items));
    }
    memset(&ops->items[ops->count], 0, sizeof(ops->items[0]));
    return &ops->items[ops->count++];
}

static void ops_free(struct transport_ops *ops)
{
    size_t i;

    for (i = 0; i < ops->count; i++) {
        free(ops->items[i].remote);
        free(ops->items[i].local);
        free(ops->items[i].note);
        free(ops->items[i].target);
        free(ops->items[i].fh_desc);
    }
    free(ops->items);
    memset(ops, 0, sizeof(*ops));
}

/* Перебор ссылок пира в том порядке, в каком их обходит git: у каталога —
 * по именам (refs_load сортирует), у БАНДЛА — ОБРАТНО шапке (проба T1/T2:
 * шапка «main, todo__1, dct/a, z/zz» даёт строки в порядке
 * «z/zz, dct/a, todo__1, main»: git набирает список вставкой в начало). */
static size_t peer_ref_count(const struct peer *peer)
{
    return peer->kind == PEER_BUNDLE ? peer->line_count : peer->set.count;
}

static int peer_ref_at(struct peer *peer, size_t index, const char **name,
                       char sha[41])
{
    if (peer->kind == PEER_BUNDLE) {
        struct bundle_line *line =
            &peer->lines[peer_ref_count(peer) - 1 - index];

        if (line->name == NULL)
            return 0;
        *name = line->name;
        memcpy(sha, line->sha, 41);
        return 1;
    }
    if (index >= peer->set.count || !peer->set.items[index].resolved)
        return 0;
    *name = peer->set.items[index].name;
    memcpy(sha, peer->set.items[index].sha, 41);
    return 1;
}

/* Ссылка пира по ИМЕНИ, как её показывать: refs/heads/x и refs/tags/x — без
 * приставки, прочие — полным именем (пробы C1, C7, H). */
static const char *transport_pretty(const char *name)
{
    if (strncmp(name, "refs/heads/", 11) == 0)
        return name + 11;
    if (strncmp(name, "refs/tags/", 10) == 0)
        return name + 10;
    return name;
}

/* Выбросить состояние пира: кэши разжатых тел, паки, переписи. Память,
 * занятая отображениями паков, отпускается ОС при выходе процесса — команда
 * обмена живёт одним пиром и одним проходом. */
static void repo_ctx_discard(void)
{
    repo_ctx_clear();
}

/* Войти в контекст пира: снимок локального репозитория — в *saved, глобальное
 * состояние — свежее, с путями пира. Для .git это путь метаданных и общего
 * каталога, для своего хранилища — подмена store_dir(). */
static void peer_ctx_begin(struct peer *peer, struct repo_ctx *saved)
{
    repo_ctx_capture(saved);
    if (peer->kind == PEER_GIT) {
        backend = BACKEND_GIT;
        git_dir = peer->git_dir;
        git_common = peer->common;
    } else {
        backend = BACKEND_STORE;
        repo_override_dir = peer->path;
    }
}

/* Вернуться в свой репозиторий. */
static void peer_ctx_end(struct repo_ctx *saved)
{
    repo_ctx_discard();
    repo_ctx_install(saved);
}

/* ---- бандл: шапка и ПАК ---- */

/* Найти запись пака бандла по SHA готового объекта (перебор: индекса в
 * бандле нет, объектов у gitsignals десятки). */
static struct transport_entry *bundle_entry_find(struct peer *peer,
                                                 const char *hex)
{
    size_t i;

    for (i = 0; i < peer->entry_count; i++) {
        if (peer->entries[i].resolved
            && strcmp(peer->entries[i].hex, hex) == 0)
            return &peer->entries[i];
    }
    return NULL;
}

static void MG_NORETURN bundle_corrupt(const struct peer *peer,
                                       const char *what)
{
    fprintf(stderr, "fatal: '%s': %s\n", peer->spec, what);
    exit(128);
}

/* Применить дельту к телу базы; вместимость растёт до успеха (как у
 * git_pack_apply). */
static unsigned char *bundle_apply_delta(const struct peer *peer,
                                         const struct transport_entry *base,
                                         const struct transport_entry *delta,
                                         uint64_t *out_len)
{
    uint64_t cap = base->body_len + delta->body_len + 64;
    unsigned char *buf;
    long got;

    if (cap < 4096)
        cap = 4096;
    buf = xmalloc((size_t)cap + 1);
    for (;;) {
        got = delta_apply(base->body, base->body_len, delta->body,
                          delta->body_len, buf, cap);
        if (got >= 0)
            break;
        if (got != -2)
            bundle_corrupt(peer, "delta does not apply to its base");
        if (cap >= ((uint64_t)256 << 20))
            bundle_corrupt(peer, "delta result is too large");
        cap *= 2;
        buf = xrealloc(buf, (size_t)cap + 1);
    }
    *out_len = (uint64_t)got;
    buf[got] = '\0';
    return buf;
}

/* Разрешить дельты пака: сначала недельтовые записи (SHA считается
 * object_sha), затем проходы по дельтам, у которых база уже готова. OFS-база
 * ищется по смещению, REF-база — по SHA готового объекта. */
static void bundle_entries_resolve(struct peer *peer)
{
    size_t total = peer->entry_count;
    size_t done = 0;
    size_t i;
    int progressed;

    for (i = 0; i < total; i++) {
        struct transport_entry *e = &peer->entries[i];

        if (e->delta)
            continue;
        object_sha_hex((int)e->type, e->body, e->body_len, e->hex);
        e->resolved = 1;
        done++;
    }
    while (done < total) {
        progressed = 0;
        for (i = 0; i < total; i++) {
            struct transport_entry *e = &peer->entries[i];
            struct transport_entry *base = NULL;
            unsigned char *body;
            uint64_t body_len;
            size_t k;

            if (e->resolved)
                continue;
            if (e->delta == 1) {
                for (k = 0; k < total; k++) {
                    if (peer->entries[k].offset == e->base_offset) {
                        base = &peer->entries[k];
                        break;
                    }
                }
            } else {
                for (k = 0; k < total; k++) {
                    if (peer->entries[k].resolved
                        && strcmp(peer->entries[k].hex, e->base_hex) == 0) {
                        base = &peer->entries[k];
                        break;
                    }
                }
            }
            if (base == NULL || !base->resolved)
                continue;
            body = bundle_apply_delta(peer, base, e, &body_len);
            free(e->body);
            e->body = body;
            e->body_len = body_len;
            e->type = base->type;
            e->delta = 0;
            object_sha_hex((int)e->type, e->body, e->body_len, e->hex);
            e->resolved = 1;
            done++;
            progressed++;
        }
        if (!progressed)
            bundle_corrupt(peer, "the pack has an unresolvable delta chain");
    }
}

/* Разбор бандла: шапка (ссылки и предпосылки) и ПАК ядром. Записи пака
 * разбираются последовательно: pack_next_header_s даёт тип, размер и адрес
 * тела, pack_read_ofs_s / pack_read_ref_delta_s — базу дельты,
 * pack_inflate_entry_s разжимает тело, delta_apply применяет дельту. */
static void peer_bundle_decode(struct peer *peer)
{
    unsigned char *content;
    uint64_t len = 0;
    size_t first;
    size_t pos;
    size_t pack_at = 0;
    int have_pack = 0;
    size_t line_cap = 0;
    size_t pre_cap = 0;

    content = read_file_if_exists(peer->path, &len);
    if (content == NULL) {
        fprintf(stderr, "error: could not open '%s'\n", peer->spec);
        exit(128);
    }
    for (first = 0; first < (size_t)len && content[first] != '\n'; first++)
        ;
    if (!(first == 15 && memcmp(content, "# v2 git bundle", 15) == 0)
        && !(first == 15 && memcmp(content, "# v3 git bundle", 15) == 0)) {
        free(content);
        transport_no_repo(peer->spec);
    }
    pos = first < (size_t)len ? first + 1 : (size_t)len;
    while (pos < (size_t)len && content[pos] == '@') {
        size_t end = pos;

        while (end < (size_t)len && content[end] != '\n')
            end++;
        pos = end < (size_t)len ? end + 1 : (size_t)len;
    }
    while (pos < (size_t)len) {
        size_t end = pos;
        int prereq = 0;
        char sha[41];
        char *name = NULL;

        while (end < (size_t)len && content[end] != '\n')
            end++;
        if (end >= (size_t)len)
            break;              /* хвост без перевода строки не разбирается */
        if (end == pos) {
            pack_at = end + 1;
            have_pack = 1;
            break;
        }
        if (!bundle_parse_line(content + pos, end - pos, &prereq, sha,
                               &name)) {
            fprintf(stderr, "error: unrecognized header: %.*s (%d)\n",
                    (int)(end - pos), (const char *)content + pos,
                    (int)(end - pos));
            free(name);
            free(content);
            exit(128);
        }
        if (prereq) {
            free(name);
            bundle_line_push(&peer->pre, &peer->pre_count, &pre_cap, sha,
                             NULL);
        } else {
            bundle_line_push(&peer->lines, &peer->line_count, &line_cap, sha,
                             name);
        }
        pos = end + 1;
    }
    peer->file = content;
    peer->file_len = len;
    if (!have_pack || (uint64_t)pack_at + 32 > len)
        return;                 /* бандл без секции ПАК (пустой набор) */
    {
        unsigned char *pack = content + pack_at;
        uint64_t pack_len = len - (uint64_t)pack_at;
        uint64_t base = (uint64_t)(uintptr_t)pack;
        uint64_t data_end = base + pack_len - 20;
        uint64_t offset = 12;
        pack_read_header_s_request header_request;
        struct kernel_pack_header header;
        unsigned long i;

        memset(&header, 0, sizeof(header));
        header_request.pack = base;
        header_request.len = pack_len;
        header_request.out = (uint64_t)(uintptr_t)&header;
        if (pack_read_header_s(&header_request) != 0)
            fatal("pack_read_header_s: bad request");
        if (header.ok != 1)
            bundle_corrupt(peer, "the bundle pack has a bad header");
        peer->entry_count = (size_t)header.objects;
        peer->entries = xmalloc((peer->entry_count > 0
                                 ? peer->entry_count : 1)
                                * sizeof(*peer->entries));
        memset(peer->entries, 0,
               (peer->entry_count > 0 ? peer->entry_count : 1)
               * sizeof(*peer->entries));
        for (i = 0; i < header.objects; i++) {
            struct transport_entry *entry = &peer->entries[i];
            struct kernel_pack_entry record;
            pack_next_header_s_request next_request;
            struct kernel_pack_inflate inflated;
            pack_inflate_entry_s_request inflate_request;
            unsigned char *buf;
            uint64_t next_offset;

            entry->offset = offset;
            memset(&record, 0, sizeof(record));
            next_request.pack = base;
            next_request.end = data_end;
            next_request.cursor = base + offset;
            next_request.out = (uint64_t)(uintptr_t)&record;
            if (pack_next_header_s(&next_request) != 0)
                fatal("pack_next_header_s: bad request");
            if (record.ok != 1)
                bundle_corrupt(peer, "bad pack entry header in the bundle");
            entry->size = record.size;
            if (record.type == 6) {
                pack_read_ofs_s_request ofs_request;
                struct kernel_pack_ofs ofs;

                memset(&ofs, 0, sizeof(ofs));
                ofs_request.pack = base;
                ofs_request.end = data_end;
                ofs_request.cursor = record.cursor;
                ofs_request.out = (uint64_t)(uintptr_t)&ofs;
                if (pack_read_ofs_s(&ofs_request) != 0)
                    fatal("pack_read_ofs_s: bad request");
                if (ofs.ok != 1 || ofs.distance == 0
                    || ofs.distance > offset)
                    bundle_corrupt(peer, "bad OFS_DELTA base in the bundle");
                entry->delta = 1;
                entry->base_offset = offset - ofs.distance;
                record.cursor = ofs.cursor;
            } else if (record.type == 7) {
                pack_read_ref_delta_s_request ref_request;
                struct kernel_pack_ref ref;
                char hex[41];

                memset(&ref, 0, sizeof(ref));
                ref_request.pack = base;
                ref_request.end = data_end;
                ref_request.cursor = record.cursor;
                ref_request.out = (uint64_t)(uintptr_t)&ref;
                if (pack_read_ref_delta_s(&ref_request) != 0)
                    fatal("pack_read_ref_delta_s: bad request");
                if (ref.ok != 1)
                    bundle_corrupt(peer, "bad REF_DELTA base in the bundle");
                if (sha_bin_to_hex((const void *)(uintptr_t)ref.sha, hex)
                    != 1)
                    bundle_corrupt(peer, "bad REF_DELTA base in the bundle");
                hex[40] = '\0';
                memcpy(entry->base_hex, hex, 41);
                entry->delta = 2;
                record.cursor = ref.cursor;
            } else if (record.type >= 1 && record.type <= 4) {
                entry->type = (unsigned)record.type;
            } else {
                bundle_corrupt(peer, "unknown pack entry type in the bundle");
            }
            buf = xmalloc((size_t)entry->size + 1);
            memset(&inflated, 0, sizeof(inflated));
            inflate_request.pack = base;
            inflate_request.bound = data_end;
            inflate_request.cursor = record.cursor;
            inflate_request.buf = (uint64_t)(uintptr_t)buf;
            inflate_request.cap = entry->size + 1;
            inflate_request.out = (uint64_t)(uintptr_t)&inflated;
            if (pack_inflate_entry_s(&inflate_request) != 0)
                fatal("pack_inflate_entry_s: bad request");
            if (inflated.code < 0)
                bundle_corrupt(peer, "pack entry does not inflate");
            if ((uint64_t)inflated.code != entry->size) {
                free(buf);
                bundle_corrupt(peer,
                               "inflated size differs from the pack header");
            }
            buf[entry->size] = '\0';
            entry->body = buf;
            entry->body_len = entry->size;
            next_offset = inflated.end - base;
            if (next_offset <= offset || next_offset > pack_len)
                bundle_corrupt(peer, "pack entry runs past the bundle");
            offset = next_offset;
        }
    }
    bundle_entries_resolve(peer);
}

/* Объект пира целиком: у бандла — из разобранного пака, у настоящего .git и
 * своего хранилища — fsck_load (там backend и раскладка уже пира).
 * *body — выделенный буфер (его освобождает вызывающий). */
static int peer_object_load(struct peer *peer, const char *hex,
                            unsigned *type, unsigned char **body,
                            uint64_t *len)
{
    *body = NULL;
    *len = 0;
    *type = 0;
    if (peer->kind == PEER_BUNDLE) {
        struct transport_entry *entry = bundle_entry_find(peer, hex);
        unsigned char *copy;

        if (entry == NULL)
            return 0;
        copy = xmalloc((size_t)entry->body_len + 1);
        memcpy(copy, entry->body, (size_t)entry->body_len);
        copy[entry->body_len] = '\0';
        *type = entry->type;
        *body = copy;
        *len = entry->body_len;
        return 1;
    }
    {
        struct kernel_idx_entry entry;
        unsigned char *data = NULL;
        int corrupt = 0;

        if (!fsck_load(&peer->store, hex, &entry, &data, &corrupt)) {
            free(data);
            return 0;
        }
        *type = (unsigned)entry.type;
        *body = data;
        *len = entry.size;
        return 1;
    }
}

/* Цепочка annotated tag до итогового объекта: тела тегов (их надо передать)
 * и итоговый SHA. 1 — цепочка разобрана. */
struct tag_chain {
    struct transfer_obj *items;
    size_t count;
    char target_sha[41];
    unsigned target_type;
};

static void tag_chain_free(struct tag_chain *chain)
{
    size_t i;

    for (i = 0; i < chain->count; i++)
        free(chain->items[i].body);
    free(chain->items);
    memset(chain, 0, sizeof(*chain));
}

static int tag_chain_build(struct peer *peer, const char *tag_sha,
                           struct tag_chain *chain)
{
    char current[41];
    size_t steps;

    memset(chain, 0, sizeof(*chain));
    memcpy(current, tag_sha, 41);
    for (steps = 0; steps < PEEL_STEPS; steps++) {
        unsigned type = 0;
        unsigned char *body = NULL;
        uint64_t len = 0;
        struct transfer_obj *item;

        if (!peer_object_load(peer, current, &type, &body, &len)) {
            free(body);
            tag_chain_free(chain);
            return 0;
        }
        if (type != OBJ_TAG) {
            free(body);
            memcpy(chain->target_sha, current, 41);
            chain->target_type = type;
            return 1;
        }
        chain->items = xrealloc(chain->items,
                                (chain->count + 1) * sizeof(*chain->items));
        item = &chain->items[chain->count++];
        memcpy(item->hex, current, 41);
        item->type = type;
        item->body = body;
        item->len = len;
        {
            tag_target_request request;
            unsigned char target[20];
            char hex[41];

            memset(&request, 0, sizeof(request));
            request.body = (uint64_t)(uintptr_t)body;
            request.len = len;
            request.sha = (uint64_t)(uintptr_t)target;
            if (tag_target(&request) != 1
                || sha_bin_to_hex(target, hex) != 1) {
                tag_chain_free(chain);
                return 0;
            }
            hex[40] = '\0';
            memcpy(current, hex, 41);
        }
    }
    tag_chain_free(chain);
    return 0;
}
/* Цепочка annotated tag в СВОЁМ репозитории (push: теги берутся у себя;
 * объекты читаются тем же путём, что и у пира, только база другая). */
static int tag_chain_build_local(struct store *store, const char *tag_sha,
                                 struct tag_chain *chain)
{
    char current[41];
    size_t steps;

    memset(chain, 0, sizeof(*chain));
    memcpy(current, tag_sha, 41);
    for (steps = 0; steps < PEEL_STEPS; steps++) {
        unsigned type = 0;
        unsigned char *body = NULL;
        uint64_t len = 0;
        struct transfer_obj *item;
        tag_target_request request;
        unsigned char target[20];
        char hex[41];

        if (!bundle_load(store, current, &type, &body, &len)) {
            free(body);
            tag_chain_free(chain);
            return 0;
        }
        if (type != OBJ_TAG) {
            free(body);
            memcpy(chain->target_sha, current, 41);
            chain->target_type = type;
            return 1;
        }
        chain->items = xrealloc(chain->items,
                                (chain->count + 1) * sizeof(*chain->items));
        item = &chain->items[chain->count++];
        memcpy(item->hex, current, 41);
        item->type = type;
        item->body = body;
        item->len = len;
        memset(&request, 0, sizeof(request));
        request.body = (uint64_t)(uintptr_t)body;
        request.len = len;
        request.sha = (uint64_t)(uintptr_t)target;
        if (tag_target(&request) != 1 || sha_bin_to_hex(target, hex) != 1) {
            tag_chain_free(chain);
            return 0;
        }
        hex[40] = '\0';
        memcpy(current, hex, 41);
    }
    tag_chain_free(chain);
    return 0;
}

/* Значение ключа из config ПРИЁМНИКА. Срез 71: это те же СЛОИ, что у git
 * читает receive-pack, — системный, глобальный и собственный config
 * приёмника (с include и includeIf), но БЕЗ наших «-c»: по локальному
 * транспорту git их приёмнику не передаёт (проба 50). Нужно для
 * receive.denyCurrentBranch и core.bare: по умолчанию refuse, ignore/warn
 * разрешают (проба q2). 1 — ключ найден. */
static int peer_config_get(struct peer *peer, const char *section,
                           const char *key, char *out, size_t cap)
{
    const char *root = peer->common != NULL ? peer->common : peer->path;
    char name[128];

    snprintf(name, sizeof(name), "%s.%s", section, key);
    return cfg_peer_value(root, peer->git_dir, name, out, cap);
}

/* Имя ветки, на которую смотрит HEAD пира («refs/heads/main»): нужен
 * отказ пушу в проверенную ветку не-голого приёмника (проба E16). */
static int peer_head_symref(struct peer *peer, char *out, size_t cap)
{
    char *path;
    uint64_t len = 0;
    unsigned char *content;
    int ok = 0;

    if (peer->git_dir == NULL)
        return 0;
    path = join_path(peer->git_dir, "HEAD");
    content = read_file_if_exists(path, &len);
    free(path);
    if (content == NULL)
        return 0;
    trim_tail(content, &len);
    if (len > 5 && memcmp(content, "ref: ", 5) == 0
        && (size_t)(len - 5) < cap) {
        memcpy(out, content + 5, (size_t)(len - 5));
        out[len - 5] = '\0';
        ok = 1;
    }
    free(content);
    return ok;
}

/* Поиск ссылки пира с правилами git: 1 — есть, *full — ПОЛНОЕ имя (по нему
 * считается описание FETCH_HEAD), out — 40 hex. */
static int peer_lookup_full(struct peer *peer, const char *name, char **full,
                            char out[41])
{
    static const char *const prefixes[] = {
        "", "refs/", "refs/tags/", "refs/heads/", "refs/remotes/",
    };
    char buffer[1024];
    size_t name_len = strlen(name);
    size_t i;

    peer_refs_load(peer);
    for (i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t prefix_len = strlen(prefixes[i]);
        size_t full_len = prefix_len + name_len;

        if (full_len >= sizeof(buffer))
            continue;
        memcpy(buffer, prefixes[i], prefix_len);
        memcpy(buffer + prefix_len, name, name_len);
        buffer[full_len] = '\0';
        if (set_lookup(&peer->set, buffer, out)) {
            *full = xstrdup(buffer);
            return 1;
        }
    }
    if (strcmp(name, "HEAD") == 0
        && head_target(&peer->set, NULL, peer->refs_dir, out)) {
        *full = xstrdup("HEAD");
        return 1;
    }
    return 0;
}

static int transfer_has(const struct transfer *list, const char *hex)
{
    size_t i;

    for (i = 0; i < list->count; i++) {
        if (strcmp(list->items[i].hex, hex) == 0)
            return 1;
    }
    return 0;
}

static void transfer_add(struct transfer *list, const char *hex, unsigned type,
                         unsigned char *body, uint64_t len)
{
    if (list->count == list->cap) {
        list->cap = list->cap > 0 ? list->cap * 2 : 64;
        list->items = xrealloc(list->items,
                               list->cap * sizeof(*list->items));
    }
    memcpy(list->items[list->count].hex, hex, 41);
    list->items[list->count].type = type;
    list->items[list->count].body = body;
    list->items[list->count].len = len;
    list->count++;
    list->bytes += len;
}

/* ---- совпадения refspec у источника ---- */
struct fetch_match {
    char *src;                  /* ПОЛНОЕ имя ссылки источника */
    char sha[41];
    char *dst;                  /* NULL — двоеточия в refspec не было */
    int force;
};

static void match_push(struct fetch_match **list, size_t *count,
                       size_t *cap, const char *src, const char sha[41],
                       const char *dst, int force)
{
    struct fetch_match *item;

    if (*count == *cap) {
        *cap = *cap > 0 ? *cap * 2 : 8;
        *list = xrealloc(*list, *cap * sizeof(**list));
    }
    item = &(*list)[(*count)++];
    item->src = xstrdup(src);
    memcpy(item->sha, sha, 41);
    item->dst = dst != NULL ? xstrdup(dst) : NULL;
    item->force = force;
}

static void matches_free(struct fetch_match *list, size_t count)
{
    size_t i;

    for (i = 0; i < count; i++) {
        free(list[i].src);
        free(list[i].dst);
    }
    free(list);
}

/* Кандидат автоследования тега: имя, SHA самого тега и разобранная цепочка. */
struct fetch_tag {
    char *name;
    char sha[41];
    struct tag_chain chain;
    int followed;
};

static void usage_fetch(void)
{
    fputs("usage: " PROGRAM " fetch [<options>] [<repository> [<refspec>...]]\n"
          "\n"
          "    -q, --[no-]quiet      do not show progress meter\n"
          "    -f, --[no-]force      force overwrite of local branch\n"
          "    --[no-]tags           fetch all tags and associated objects\n"
          "\n", stderr);
}

/* fetch [--quiet] [--no-tags|--tags] [--force] <спец> [<refspec>...]
 *
 * Спец — каталог репозитория (настоящее .git: рабочее дерево, его .git,
 * голый, упакованный; или своё хранилище) либо файл-бандл. Сети — 129.
 * Без refspec тянется HEAD источника (как git, проба C8). */
/* Журнал СВОЕЙ стороны при fetch. Форма строки — как у update-ref, но
 * сообщение у git — «<командная строка>: <глагол>» (пробы B7, K4, K5:
 * «fetch -q /path refs/heads/main:refs/remotes/origin/main: storing head»);
 * глагол взят из вида обновления (storing head / fast-forward /
 * forced-update — проба K4). Обновление ветки, на которую смотрит HEAD,
 * пишет и logs/HEAD (проба M2). */
static void fetch_reflog(const char *refname, const char *old_hex,
                         const char *new_hex, int verb, const char *cmd)
{
    static const char *const verbs[] = {
        "storing head", "fast-forward", "forced-update"
    };
    size_t need = strlen(cmd) + 32;
    char *msg = xmalloc(need);
    char *head;

    snprintf(msg, need, "%s: %s", cmd, verbs[verb]);
    reflog_append_at(reflog_logs_root(0), refname, reflog_autocreate(refname),
                     old_hex, new_hex, msg, NULL, NULL);
    head = reflog_head_target();
    if (head != NULL && strcmp(head, refname) == 0)
        reflog_append_at(reflog_logs_root(1), "HEAD",
                         reflog_autocreate("HEAD"), old_hex, new_hex, msg,
                         NULL, NULL);
    free(head);
    free(msg);
}

static int cmd_fetch(int argc, char **argv)
{
    int quiet = 0;
    int no_tags = 0;
    int all_tags = 0;
    int force = 0;
    const char *spec = NULL;
    char **refargs;
    size_t refarg_count = 0;
    struct store store;
    struct peer peer;
    struct repo_ctx saved;
    int switched = 0;
    struct fetch_match *matches = NULL;
    size_t match_count = 0;
    size_t match_cap = 0;
    struct fetch_tag *tags = NULL;
    size_t tag_count = 0;
    size_t tag_cap = 0;
    struct bundle_objs objs;
    struct transfer xfer;
    struct refset local;
    struct transport_ops ops;
    int implicit_head = 0;
    char *display_spec = NULL;
    int is_local_git;
    const char *local_refs;
    int failed = 0;
    int i;
    size_t j;

    refargs = xmalloc(sizeof(*refargs) * (size_t)(argc > 0 ? argc : 1));
    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (arg[0] == '-' && arg[1] != '\0') {
            if (strcmp(arg, "-q") == 0 || strcmp(arg, "--quiet") == 0) {
                quiet = 1;
                continue;
            }
            if (strcmp(arg, "--no-quiet") == 0) {
                quiet = 0;
                continue;
            }
            if (strcmp(arg, "--no-tags") == 0) {
                no_tags = 1;
                all_tags = 0;
                continue;
            }
            if (strcmp(arg, "--tags") == 0) {
                all_tags = 1;
                no_tags = 0;
                continue;
            }
            if (strcmp(arg, "-f") == 0 || strcmp(arg, "--force") == 0) {
                force = 1;
                continue;
            }
            if (strcmp(arg, "--no-force") == 0) {
                force = 0;
                continue;
            }
            if (strcmp(arg, "-v") == 0 || strcmp(arg, "--verbose") == 0
                || strcmp(arg, "--progress") == 0
                || strcmp(arg, "--no-progress") == 0)
                continue;       /* на вывод не влияет: прогресса у нас нет */
            {
                char what[192];

                if (strncmp(arg, "--depth", 7) == 0
                    || strncmp(arg, "--deepen", 8) == 0
                    || strncmp(arg, "--jobs", 6) == 0
                    || strncmp(arg, "--upload-pack", 13) == 0
                    || strncmp(arg, "--server-option", 15) == 0
                    || strcmp(arg, "--depth") == 0 || strcmp(arg, "--deepen") == 0
                    || strcmp(arg, "--shallow-since") == 0
                    || strcmp(arg, "--shallow-exclude") == 0
                    || strcmp(arg, "--unshallow") == 0
                    || strcmp(arg, "--prune") == 0
                    || strcmp(arg, "--prune-tags") == 0
                    || strcmp(arg, "--all") == 0
                    || strcmp(arg, "--multiple") == 0
                    || strcmp(arg, "--dry-run") == 0
                    || strcmp(arg, "--recurse-submodules") == 0
                    || strcmp(arg, "--refetch") == 0
                    || strcmp(arg, "--jobs") == 0
                    || strcmp(arg, "--upload-pack") == 0
                    || strcmp(arg, "--server-option") == 0) {
                    snprintf(what, sizeof(what), "fetch option '%s'", arg);
                    unsupported(what, "gitsignals passes --quiet, --no-tags, "
                                      "--force and refspecs only");
                }
                unknown_flag(arg);
                usage_fetch();
                free(refargs);
                return 129;
            }
        }
        if (spec != NULL) {
            refargs[refarg_count++] = (char *)arg;
            continue;
        }
        spec = arg;
    }
    if (spec == NULL)
        unsupported("fetch without a repository",
                    "gitsignals always names a directory, a bundle or a "
                    "remote explicitly");
    memset(&xfer, 0, sizeof(xfer));
    memset(&ops, 0, sizeof(ops));
    bundle_objs_begin(&objs);
    /* Свой репозиторий открывается НА ЗАПИСЬ: fetch кладёт в него объекты. */
    store_open_writable(&store, store_dir());
    display_spec = transport_spec_name(spec);
    /* Разбор refspec — ДО создания FETCH_HEAD и ДО открытия пира: мусорный
     * refspec у git отказывает раньше, чем появляется файл (проба P). */
    for (j = 0; j < refarg_count; j++) {
        struct refspec check;

        refspec_parse(refargs[j], &check);
        refspec_free(&check);
    }
    /* FETCH_HEAD git создаёт (и обнуляет) ПОСЛЕ разбора refspec, но ДО
     * подключения к источнику: падение на «не репозиторий», «сеть» и
     * «couldn't find remote ref» оставляет нулевой файл, а мусорный refspec —
     * нет (пробы O, P, Q). Файл пишется в СВОЙ репозиторий, до переключения
     * контекста на пира. */
    {
        char *path = join_path(head_root(refs_root()), "FETCH_HEAD");

        write_atomic(head_root(refs_root()), path, "", 0);
        free(path);
    }
    peer_begin(&peer, spec, 0);
    if (peer.kind == PEER_BUNDLE)
        peer_bundle_decode(&peer);
    peer_refs_load(&peer);
    if (peer.kind != PEER_BUNDLE) {
        peer_ctx_begin(&peer, &saved);
        switched = 1;
    }
    /* ---- совпадения refspec (в контексте пира: нужен HEAD) ---- */
    if (refarg_count == 0) {
        char sha[41];
        char *full = NULL;

        if (!peer_lookup_full(&peer, "HEAD", &full, sha)) {
            fprintf(stderr, "fatal: couldn't find remote ref HEAD\n");
            goto fail_128;
        }
        match_push(&matches, &match_count, &match_cap, "HEAD", sha, NULL, 0);
        implicit_head = 1;
        free(full);
    }
    for (j = 0; j < refarg_count; j++) {
        struct refspec parsed;

        refspec_parse(refargs[j], &parsed);
        if (parsed.src[0] == '\0') {
            fprintf(stderr, "fatal: invalid refspec '%s'\n", refargs[j]);
            refspec_free(&parsed);
            goto fail_128;
        }
        if (parsed.wildcard) {
            size_t k;

            for (k = 0; k < peer_ref_count(&peer); k++) {
                const char *name = NULL;
                const char *middle = NULL;
                size_t middle_len = 0;
                char sha[41];
                char *dst;

                if (!peer_ref_at(&peer, k, &name, sha))
                    continue;
                if (!refspec_match(parsed.src, name, &middle, &middle_len))
                    continue;
                dst = parsed.dst != NULL
                    ? refspec_target(parsed.dst, middle, middle_len) : NULL;
                match_push(&matches, &match_count, &match_cap, name, sha, dst,
                           force || parsed.force);
                free(dst);
            }
        } else {
            char sha[41];
            char *full = NULL;

            if (!peer_lookup_full(&peer, parsed.src, &full, sha)) {
                fprintf(stderr, "fatal: couldn't find remote ref %s\n",
                        parsed.src);
                refspec_free(&parsed);
                goto fail_128;
            }
            match_push(&matches, &match_count, &match_cap, full, sha,
                       parsed.dst, force || parsed.force);
            free(full);
        }
        refspec_free(&parsed);
    }
    /* ---- объекты, достижимые от вершин, и тела ---- */
    if (peer.kind == PEER_BUNDLE) {
        /* Бандл ставится ЦЕЛИКОМ, как git (проба M: запрошена одна ссылка —
         * в приёмнике все объекты пака). */
        for (j = 0; j < peer.entry_count; j++) {
            struct transport_entry *entry = &peer.entries[j];
            unsigned char *body;

            if (!entry->resolved)
                continue;
            body = xmalloc((size_t)entry->body_len + 1);
            memcpy(body, entry->body, (size_t)entry->body_len);
            body[entry->body_len] = '\0';
            transfer_add(&xfer, entry->hex, entry->type, body,
                         entry->body_len);
        }
    } else if (match_count > 0) {
        char **roots = xmalloc(match_count * sizeof(*roots));

        for (j = 0; j < match_count; j++)
            roots[j] = matches[j].sha;
        bundle_collect(&peer.store, &objs, roots, match_count);
        free(roots);
        for (j = 0; j < objs.count; j++) {
            unsigned type = objs.items[j].type;
            unsigned char *body = NULL;
            uint64_t len = 0;

            if (!bundle_load(&peer.store, objs.items[j].hex, &type, &body,
                             &len)) {
                fprintf(stderr, "error: object %s is not available in '%s'\n",
                        objs.items[j].hex, spec);
                free(body);
                goto fail_128;
            }
            transfer_add(&xfer, objs.items[j].hex, type, body, len);
        }
    }
    /* ---- кандидаты автоследования тегов ----
     *
     * Теги следуют ТОЛЬКО когда у refspec есть dst (проба Q3: fetch
     * «refs/heads/main» без dst не тянет ни одного тега, а тот же fetch
     * рядом с refspec С dst — тянет). */
    {
        size_t k;
        int any_dst = 0;

        for (k = 0; k < match_count; k++) {
            if (matches[k].dst != NULL)
                any_dst = 1;
        }
        if (!any_dst)
            no_tags = 1;
    }
    if (!no_tags) {
        for (j = 0; j < peer_ref_count(&peer); j++) {
            const char *name = NULL;
            size_t k;
            int used = 0;
            struct fetch_tag *tag;
            char tag_sha[41];

            if (!peer_ref_at(&peer, j, &name, tag_sha))
                continue;
            if (strncmp(name, "refs/tags/", 10) != 0)
                continue;
            for (k = 0; k < match_count; k++) {
                if (strcmp(matches[k].src, name) == 0)
                    used = 1;
            }
            if (used)
                continue;
            if (tag_count == tag_cap) {
                tag_cap = tag_cap > 0 ? tag_cap * 2 : 8;
                tags = xrealloc(tags, tag_cap * sizeof(*tags));
            }
            tag = &tags[tag_count];
            memset(tag, 0, sizeof(*tag));
            tag->name = xstrdup(name);
            memcpy(tag->sha, tag_sha, 41);
            if (!tag_chain_build(&peer, tag->sha, &tag->chain)) {
                free(tag->name);
                continue;       /* битая цепочка тега — тег не трогаем */
            }
            tag_count++;
        }
    }
    if (switched)
        peer_ctx_end(&saved);
    /* ---- свой репозиторий: предпосылки, объекты, ссылки ---- */
    if (peer.kind == PEER_BUNDLE && peer.pre_count > 0) {
        size_t missing = 0;

        for (j = 0; j < peer.pre_count; j++) {
            if (!transport_have_object(&store, peer.pre[j].sha))
                missing++;
        }
        if (missing > 0) {
            fputs("error: Repository lacks these prerequisite commits:\n",
                  stderr);
            for (j = 0; j < peer.pre_count; j++) {
                if (!transport_have_object(&store, peer.pre[j].sha))
                    fprintf(stderr, "error: %s \n", peer.pre[j].sha);
            }
            goto fail_1;
        }
    }
    {
        size_t before = tag_count;

        for (j = 0; j < before; j++) {
            int present = all_tags
                || transport_have_object(&store, tags[j].chain.target_sha)
                || transfer_has(&xfer, tags[j].chain.target_sha);

            if (!present)
                continue;
            tags[j].followed = 1;
            {
                size_t k;

                for (k = 0; k < tags[j].chain.count; k++) {
                    struct transfer_obj *item = &tags[j].chain.items[k];
                    unsigned char *body = xmalloc((size_t)item->len + 1);

                    memcpy(body, item->body, (size_t)item->len);
                    body[item->len] = '\0';
                    transfer_add(&xfer, item->hex, item->type, body,
                                 item->len);
                }
            }
        }
    }
    for (j = 0; j < xfer.count; j++) {
        struct transfer_obj *item = &xfer.items[j];

        if (transport_have_object(&store, item->hex))
            continue;
        object_write(&store, (int)item->type, item->body, item->len,
                     item->hex);
    }
    is_local_git = backend == BACKEND_GIT;
    local_refs = refs_root();
    refs_load(&local, local_refs);
    /* ---- строки обмена ---- */
    for (j = 0; j < match_count; j++) {
        struct fetch_match *match = &matches[j];
        struct transport_op *op;
        char old[41];

        if (match->dst == NULL) {
            op = ops_push(&ops);
            op->code = '*';
            /* Метка строки без dst — по ИСТОЧНИКУ: ссылка под refs/tags/ —
             * «tag», всё прочее — «branch» (проба Q3). */
            snprintf(op->summary, sizeof(op->summary), "%s",
                     strncmp(match->src, "refs/tags/", 10) == 0 ? "tag"
                                                                : "branch");
            op->remote = xstrdup(transport_pretty(match->src));
            op->local = xstrdup("FETCH_HEAD");
            op->status = 1;
            memcpy(op->fh_sha, match->sha, 41);
            op->fh_desc = implicit_head ? xstrdup(display_spec)
                                        : fetch_head_desc(match->src,
                                                          display_spec);
            continue;
        }
        if (!set_lookup(&local, match->dst, old)) {
            op = ops_push(&ops);
            op->code = '*';
            /* Метка НОВОЙ ссылки у fetch — по ИСТОЧНИКУ, не по приёмнику
             * (проба Q5: refs/heads/main -> refs/x/main — «[new branch]»,
             * refs/signals/… -> refs/x/… — «[new ref]»). */
            if (strncmp(match->src, "refs/heads/", 11) == 0)
                snprintf(op->summary, sizeof(op->summary), "[new branch]");
            else if (strncmp(match->src, "refs/tags/", 10) == 0)
                snprintf(op->summary, sizeof(op->summary), "[new tag]");
            else
                snprintf(op->summary, sizeof(op->summary), "[new ref]");
            op->remote = xstrdup(transport_pretty(match->src));
            op->local = xstrdup(transport_pretty(match->dst));
            op->action = 1;
            op->target = xstrdup(match->dst);
            memcpy(op->hex, match->sha, 41);
            memcpy(op->old_hex, reflog_null_hex, 41);
            op->verb = 0;       /* новой ссылки: «storing head» (проба K4) */
            op->status = 1;
            memcpy(op->fh_sha, match->sha, 41);
            op->fh_desc = fetch_head_desc(match->src, display_spec);
            continue;
        }
        if (strcmp(old, match->sha) == 0) {
            /* Локальная ссылка уже на месте: строки вывода нет, но в
             * FETCH_HEAD ссылка попадает (проба A7). */
            op = ops_push(&ops);
            op->code = '\0';
            op->status = 1;
            memcpy(op->fh_sha, match->sha, 41);
            op->fh_desc = fetch_head_desc(match->src, display_spec);
            continue;
        }
        if (strncmp(match->dst, "refs/tags/", 10) == 0 && !match->force) {
            op = ops_push(&ops);
            op->code = '!';
            snprintf(op->summary, sizeof(op->summary), "[rejected]");
            op->remote = xstrdup(transport_pretty(match->src));
            op->local = xstrdup(transport_pretty(match->dst));
            op->note = xstrdup("would clobber existing tag");
            op->status = 1;
            memcpy(op->fh_sha, match->sha, 41);
            op->fh_desc = fetch_head_desc(match->src, display_spec);
            failed = 1;
            continue;
        }
        if (transport_is_ancestor(&store, old, match->sha)) {
            op = ops_push(&ops);
            op->code = ' ';
            fetch_summary(op->summary, sizeof(op->summary), &store, old,
                          match->sha, 0);
            op->remote = xstrdup(transport_pretty(match->src));
            op->local = xstrdup(transport_pretty(match->dst));
            op->action = 1;
            memcpy(op->old_hex, old, 41);
            op->verb = 1;       /* продолжение: «fast-forward» (K4) */
            op->target = xstrdup(match->dst);
            memcpy(op->hex, match->sha, 41);
            op->status = 1;
            memcpy(op->fh_sha, match->sha, 41);
            op->fh_desc = fetch_head_desc(match->src, display_spec);
            continue;
        }
        if (match->force) {
            op = ops_push(&ops);
            op->code = '+';
            fetch_summary(op->summary, sizeof(op->summary), &store, old,
                          match->sha, 1);
            op->remote = xstrdup(transport_pretty(match->src));
            op->local = xstrdup(transport_pretty(match->dst));
            op->note = xstrdup("forced update");
            op->action = 1;
            op->target = xstrdup(match->dst);
            memcpy(op->old_hex, old, 41);
            op->verb = 2;       /* принудительное: «forced-update» (K4) */
            memcpy(op->hex, match->sha, 41);
            op->status = 1;
            memcpy(op->fh_sha, match->sha, 41);
            op->fh_desc = fetch_head_desc(match->src, display_spec);
            continue;
        }
        op = ops_push(&ops);
        op->code = '!';
        snprintf(op->summary, sizeof(op->summary), "[rejected]");
        op->remote = xstrdup(transport_pretty(match->src));
        op->local = xstrdup(transport_pretty(match->dst));
        op->note = xstrdup("non-fast-forward");
        op->status = 1;
        memcpy(op->fh_sha, match->sha, 41);
        op->fh_desc = fetch_head_desc(match->src, display_spec);
        failed = 1;
    }
    /* ---- строки автоследованных тегов ---- */
    for (j = 0; j < tag_count; j++) {
        struct fetch_tag *tag = &tags[j];
        struct transport_op *op;
        char old[41];

        if (!tag->followed)
            continue;
        if (set_lookup(&local, tag->name, old)) {
            if (strcmp(old, tag->sha) == 0)
                continue;
            if (!force) {
                op = ops_push(&ops);
                op->code = '!';
                snprintf(op->summary, sizeof(op->summary), "[rejected]");
                op->remote = xstrdup(transport_pretty(tag->name));
                op->local = xstrdup(transport_pretty(tag->name));
                op->note = xstrdup("would clobber existing tag");
                op->status = 1;
                memcpy(op->fh_sha, tag->sha, 41);
                op->fh_desc = fetch_head_desc(tag->name, display_spec);
                failed = 1;
                continue;
            }
            op = ops_push(&ops);
            op->code = 't';
            snprintf(op->summary, sizeof(op->summary), "[tag update]");
        } else {
            op = ops_push(&ops);
            op->code = '*';
            snprintf(op->summary, sizeof(op->summary), "[new tag]");
        }
        op->remote = xstrdup(transport_pretty(tag->name));
        op->local = xstrdup(transport_pretty(tag->name));
        op->action = 1;
        op->target = xstrdup(tag->name);
        memcpy(op->old_hex, reflog_null_hex, 41);
        op->verb = 0;
        memcpy(op->hex, tag->sha, 41);
        op->status = 1;
        op->not_for_merge = 1;
        memcpy(op->fh_sha, tag->sha, 41);
        op->fh_desc = fetch_head_desc(tag->name, display_spec);
    }
    /* ---- вывод: «From <spec>», затем строки с выравниванием источника ---- */
    if (!quiet) {
        int any = 0;

        for (j = 0; j < ops.count; j++) {
            if (ops.items[j].code != '\0')
                any = 1;
        }
        if (any) {
            fprintf(stderr, "From %s\n", display_spec);
            for (j = 0; j < ops.count; j++) {
                struct transport_op *op = &ops.items[j];
                size_t width = 10;

                if (op->code == '\0')
                    continue;
                if (strlen(op->remote) > width)
                    width = strlen(op->remote);
                transport_line_put(op->code, op->summary, op->remote,
                                   op->local, width, op->note, 2);
            }
        }
    }
    /* ---- применение ---- */
    {
        /* Срез 28: сообщение журнала у git — командная строка целиком с
         * глаголом (пробы K4, K5: «fetch -q <спец> <refspec>: storing
         * head»). Глобальные опции (-C, -c) в неё не попадают — git их тоже
         * снимает до команды. */
        struct bytebuf cmd;
        char *fetch_cmd;

        memset(&cmd, 0, sizeof(cmd));
        bytebuf_add(&cmd, "fetch", 5);
        for (i = 0; i < argc; i++) {
            bytebuf_add(&cmd, " ", 1);
            bytebuf_add(&cmd, argv[i], strlen(argv[i]));
        }
        bytebuf_add(&cmd, "", 1);
        fetch_cmd = (char *)cmd.data;
        for (j = 0; j < ops.count; j++) {
            struct transport_op *op = &ops.items[j];

            if (op->action == 1) {
                transport_ref_put(is_local_git, local_refs, op->target,
                                  op->hex);
                fetch_reflog(op->target, op->old_hex, op->hex, op->verb,
                             fetch_cmd);
            } else if (op->action == 2) {
                transport_ref_delete(is_local_git, local_refs, op->target);
            }
        }
        free(fetch_cmd);
    }
    /* ---- FETCH_HEAD ---- */
    {
        char *path = join_path(head_root(local_refs), "FETCH_HEAD");
        struct bytebuf out;

        memset(&out, 0, sizeof(out));
        for (j = 0; j < ops.count; j++) {
            struct transport_op *op = &ops.items[j];
            char line[1200];

            if (!op->status)
                continue;
            /* Формат git: «<sha>\t\t<описание>» у обычной строки и
             * «<sha>\tnot-for-merge\t<описание>» у автоследованного тега
             * (пробы A5, B9, F5). */
            snprintf(line, sizeof(line), "%s\t%s\t%s\n", op->fh_sha,
                     op->not_for_merge ? "not-for-merge" : "",
                     op->fh_desc != NULL ? op->fh_desc : "");
            bytebuf_add(&out, line, strlen(line));
        }
        write_atomic(head_root(local_refs), path, out.data != NULL
                     ? (const void *)out.data : "", out.len);
        free(out.data);
        free(path);
    }
    ops_free(&ops);
    matches_free(matches, match_count);
    for (j = 0; j < tag_count; j++) {
        free(tags[j].name);
        tag_chain_free(&tags[j].chain);
    }
    free(tags);
    free(refargs);
    bundle_objs_free(&objs);
    transfer_free(&xfer);
    free(local.items);
    free(peer.set.items);
    for (j = 0; j < peer.line_count; j++)
        free(peer.lines[j].name);
    free(peer.lines);
    free(peer.pre);
    for (j = 0; j < peer.entry_count; j++)
        free(peer.entries[j].body);
    free(peer.entries);
    free(peer.file);
    peer_free(&peer);
    store_close(&store);
    free(store.idx_path);
    free(store.bin_path);
    free(store.idx);
    free(store.table);
    free(store.sorted_keys);
    return failed ? 1 : 0;

fail_128:
    if (switched)
        peer_ctx_end(&saved);
    exit(128);
fail_1:
    exit(1);
}

/* --------------------------------- push -------------------------------
 *
 * push [--quiet] [--force] [--no-follow-tags] <спец> <refspec>...
 *
 * Спец — каталог репозитория (приёмник): настоящее .git либо своё
 * хранилище; сеть и бандл — отказ 129 (в бандл gitsignals отправлять
 * запрещает сам).
 */
struct push_match {
    char *src;                  /* ПОЛНОЕ имя у себя, NULL — удаление */
    char sha[41];
    int delete;
    char *dst;
    int force;
};

static int push_match_cmp(const void *left, const void *right)
{
    const struct push_match *a = (const struct push_match *)left;
    const struct push_match *b = (const struct push_match *)right;

    if (a->src == NULL || b->src == NULL)
        return 0;
    return strcmp(a->src, b->src);
}

static void push_match_free(struct push_match *list, size_t count)
{
    size_t i;

    for (i = 0; i < count; i++) {
        free(list[i].src);
        free(list[i].dst);
    }
    free(list);
}

/* Совпадение в наборе СВОИХ ссылок с правилами git; *full — полное имя. */
static int local_lookup_full(struct refset *set, const char *dir,
                             const char *name, char **full, char out[41])
{
    static const char *const prefixes[] = {
        "", "refs/", "refs/tags/", "refs/heads/", "refs/remotes/",
    };
    char buffer[1024];
    size_t name_len = strlen(name);
    size_t i;

    for (i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t prefix_len = strlen(prefixes[i]);
        size_t full_len = prefix_len + name_len;

        if (full_len >= sizeof(buffer))
            continue;
        memcpy(buffer, prefixes[i], prefix_len);
        memcpy(buffer + prefix_len, name, name_len);
        buffer[full_len] = '\0';
        if (set_lookup(set, buffer, out)) {
            *full = xstrdup(buffer);
            return 1;
        }
    }
    if (strcmp(name, "HEAD") == 0 && head_target(set, NULL, dir, out)) {
        *full = xstrdup("HEAD");
        return 1;
    }
    return 0;
}

/* Символическая цель HEAD СВОЕГО репозитория («refs/heads/main»): по ней
 * выбирается текст совета при отказе non-ff (проба R3/R4). */
static int local_head_symref(char *out, size_t cap)
{
    char *path = join_path(head_root(refs_root()), "HEAD");
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    int ok = 0;

    free(path);
    if (content == NULL)
        return 0;
    trim_tail(content, &len);
    if (len > 5 && memcmp(content, "ref: ", 5) == 0
        && (size_t)(len - 5) < cap) {
        memcpy(out, content + 5, (size_t)(len - 5));
        out[len - 5] = '\0';
        ok = 1;
    }
    free(content);
    return ok;
}

/* Хвост отказа push: заголовок «failed to push some refs» и советы git
 * (пробы D12, D15). Печатается один раз, после всех строк статуса. */
static void push_failed(const char *spec, int fetch_first, int rejected,
                        int current_branch)
{
    fprintf(stderr, "error: failed to push some refs to '%s'\n", spec);
    if (!rejected)
        return;                 /* «src refspec …» советов не даёт (проба D18) */
    if (fetch_first)
        /* Текст один и тот же при любом источнике (пробы D15, U2). */
        fputs("hint: Updates were rejected because the remote contains work "
              "that you do not\n"
              "hint: have locally. This is usually caused by another "
              "repository pushing to\n"
              "hint: the same ref. If you want to integrate the remote "
              "changes, use\n"
              "hint: 'git pull' before pushing again.\n", stderr);
    else if (current_branch)
        /* Отправляемая ссылка — ТЕКУЩАЯ ветка отправителя (проба R3). */
        fputs("hint: Updates were rejected because the tip of your current "
              "branch is behind\n"
              "hint: its remote counterpart. If you want to integrate the "
              "remote changes,\n"
              "hint: use 'git pull' before pushing again.\n", stderr);
    else
        /* Иная ссылка (проба R4/стенд 35: src = refs/signals/…). */
        fputs("hint: Updates were rejected because a pushed branch tip is "
              "behind its remote\n"
              "hint: counterpart. If you want to integrate the remote "
              "changes, use 'git pull'\n"
              "hint: before pushing again.\n", stderr);
    fputs("hint: See the 'Note about fast-forwards' in 'git push --help' for "
          "details.\n", stderr);
}

/* Пуш в проверенную ветку не-голого приёмника: git отказывает блоком
 * «remote: error: …» (проба E16). Блок повторён дословно; хвостовые пробелы
 * sideband-передачи у нас не воспроизводятся — расхождение названо в отчёте. */
static void push_denied_checked_out(const char *refname, int advice)
{
    /* Блок приёма git 2.53.0 дословно, вместе с хвостовыми пробелами
     * sideband-передачи (8 у непустой строки, одна у пустой; проба R5).
     * Длинный СОВЕТ git печатает, только когда receive.denyCurrentBranch НЕ
     * задан (действует умолчание); если значение задано явно — хоть в файле,
     * хоть в «-c», — только первая строка (проба 50, случай «local refuse
     * поверх global ignore»). */
    fprintf(stderr, "remote: error: refusing to update checked out branch: "
            "%s        \n", refname);
    if (!advice)
        return;
    fputs("remote: error: By default, updating the current branch in a "
          "non-bare repository        \n"
          "remote: is denied, because it will make the index and work tree "
          "inconsistent        \n"
          "remote: with what you pushed, and will require 'git reset --hard' "
          "to match        \n"
          "remote: the work tree to HEAD.        \n"
          "remote: \n"
          "remote: You can set the 'receive.denyCurrentBranch' configuration "
          "variable        \n"
          "remote: to 'ignore' or 'warn' in the remote repository to allow "
          "pushing into        \n"
          "remote: its current branch; however, this is not recommended "
          "unless you        \n"
          "remote: arranged to update its work tree to match what you pushed "
          "in some        \n"
          "remote: other way.        \n"
          "remote: \n"
          "remote: To squelch this message and still keep the default "
          "behaviour, set        \n"
          "remote: 'receive.denyCurrentBranch' configuration variable to "
          "'refuse'.        \n", stderr);
}

static void usage_push(void)
{
    fputs("usage: " PROGRAM " push [<options>] <repository> <refspec>...\n"
          "\n"
          "    -q, --[no-]quiet      suppress all output\n"
          "    -f, --[no-]force      force updates\n"
          "    --[no-]follow-tags    push missing but relevant tags\n"
          "\n", stderr);
}

/* Журнал ПРИЁМНИКА push. Пробы L1-L3: сообщение — ровно «push»; подпись —
 * коммитер отправителя, а если в окружении подписи нет — из config ПРИЁМНИКА
 * (L5). Ведётся по ЕГО ключу core.logAllRefUpdates с его умолчанием (голый
 * приёмник журналов не ведёт — проба B8, logs появляются только при always).
 * Обновление ссылки, на которую смотрит HEAD приёмника, пишет и его
 * logs/HEAD (проба M3). */
static void push_reflog(struct peer *peer, const char *refname,
                        const char *old_hex, const char *new_hex)
{
    char cfg[64];
    char head[512];
    char *logs_root;
    char *head_dir;
    int mode = peer->nonbare ? REFLOG_MODE_NORMAL : REFLOG_MODE_NEVER;
    int flag = 0;

    if (peer->kind != PEER_GIT)
        return;                 /* своё хранилище: git его не знает */
    if (strcmp(old_hex, new_hex) == 0)
        return;
    if (peer_config_get(peer, "core", "logAllRefUpdates", cfg, sizeof(cfg))) {
        if (cfg_same(cfg, "always"))
            mode = REFLOG_MODE_ALWAYS;
        else if (cfg_bool_value(cfg, &flag))
            mode = flag ? REFLOG_MODE_NORMAL : REFLOG_MODE_NEVER;
        else
            fatal("bad boolean config value '%s' for "
                  "'core.logallrefupdates'", cfg);
    }
    logs_root = peer->common != NULL ? peer->common : peer->path;
    head_dir = peer->git_dir != NULL ? peer->git_dir : peer->path;
    reflog_append_at(logs_root, refname,
                     reflog_autocreate_mode(mode, refname), old_hex, new_hex,
                     "push", logs_root, peer->git_dir);
    if (peer_head_symref(peer, head, sizeof(head))
        && strcmp(head, refname) == 0)
        reflog_append_at(head_dir, "HEAD",
                         reflog_autocreate_mode(mode, "HEAD"), old_hex,
                         new_hex, "push", logs_root, peer->git_dir);
}

static int cmd_push(int argc, char **argv)
{
    int quiet = 0;
    int force = 0;
    /* Срез 71: автоследование тегов по умолчанию ВЫКЛЮЧЕНО, как у git;
     * ключ push.followTags из файлов (или «-c») его включает. До среза
     * поведение было «всегда включено» — это совпадало с git только там, где
     * у машины стояло push.followTags=true (проба: стенд 35 зелёный лишь
     * благодаря ~/.gitconfig машины). */
    int follow_tags = -1;
    const char *spec = NULL;
    char **refargs;
    size_t refarg_count = 0;
    struct store store;
    struct peer peer;
    struct repo_ctx saved;
    struct refset local;
    const char *local_refs;
    struct push_match *matches = NULL;
    size_t match_count = 0;
    size_t match_cap = 0;
    struct bundle_objs objs;
    struct transfer xfer;
    struct transport_ops ops;
    int failed = 0;
    int rejected = 0;
    int fetch_first = 0;
    int any_wildcard = 0;
    int warn_checked_out = 0;
    int rejected_current = 0;
    char sender_head[512];
    int have_sender_head = 0;
    int i;
    size_t j;

    refargs = xmalloc(sizeof(*refargs) * (size_t)(argc > 0 ? argc : 1));
    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (arg[0] == '-' && arg[1] != '\0') {
            if (strcmp(arg, "-q") == 0 || strcmp(arg, "--quiet") == 0) {
                quiet = 1;
                continue;
            }
            if (strcmp(arg, "--no-quiet") == 0) {
                quiet = 0;
                continue;
            }
            if (strcmp(arg, "-f") == 0 || strcmp(arg, "--force") == 0) {
                force = 1;
                continue;
            }
            if (strcmp(arg, "--no-force") == 0) {
                force = 0;
                continue;
            }
            if (strcmp(arg, "--follow-tags") == 0) {
                follow_tags = 1;
                continue;
            }
            if (strcmp(arg, "--no-follow-tags") == 0) {
                follow_tags = 0;
                continue;
            }
            if (strcmp(arg, "-v") == 0 || strcmp(arg, "--verbose") == 0
                || strcmp(arg, "--progress") == 0
                || strcmp(arg, "--no-progress") == 0)
                continue;
            {
                char what[192];

                if (strcmp(arg, "--all") == 0 || strcmp(arg, "--mirror") == 0
                    || strcmp(arg, "--tags") == 0
                    || strcmp(arg, "--delete") == 0
                    || strcmp(arg, "--prune") == 0
                    || strcmp(arg, "--atomic") == 0
                    || strcmp(arg, "--porcelain") == 0
                    || strcmp(arg, "--dry-run") == 0
                    || strcmp(arg, "--set-upstream") == 0
                    || strcmp(arg, "-u") == 0
                    || strcmp(arg, "--force-with-lease") == 0
                    || strcmp(arg, "--recurse-submodules") == 0
                    || strcmp(arg, "--repo") == 0
                    || strcmp(arg, "--thin") == 0
                    || strcmp(arg, "--receive-pack") == 0
                    || strcmp(arg, "--exec") == 0
                    || strcmp(arg, "--push-option") == 0
                    || strcmp(arg, "-o") == 0) {
                    snprintf(what, sizeof(what), "push option '%s'", arg);
                    unsupported(what, "gitsignals passes --quiet and "
                                      "refspecs only");
                }
                unknown_flag(arg);
                usage_push();
                free(refargs);
                return 129;
            }
        }
        if (spec != NULL) {
            refargs[refarg_count++] = (char *)arg;
            continue;
        }
        spec = arg;
    }
    if (spec == NULL)
        unsupported("push without a repository",
                    "gitsignals always names the receiving directory");
    /* Ключ из файлов конфигурации (или -c), когда флаг не назван. */
    if (follow_tags < 0) {
        const char *cfg_follow = cfg_get("push.followTags");
        int flag = 0;

        follow_tags = cfg_follow != NULL && cfg_bool_value(cfg_follow, &flag)
                      && flag;
    }
    if (refarg_count == 0)
        unsupported("push without a refspec",
                    "gitsignals always passes explicit <src>:<dst> refspecs; "
                    "upstream configuration is not read");
    memset(&xfer, 0, sizeof(xfer));
    memset(&ops, 0, sizeof(ops));
    bundle_objs_begin(&objs);
    objects_open(&store, store_dir());
    local_refs = refs_root();
    refs_load(&local, local_refs);
    peer_begin(&peer, spec, 1);
    peer_refs_load(&peer);
    /* ---- совпадения refspec у себя ---- */
    for (j = 0; j < refarg_count; j++) {
        struct refspec parsed;

        refspec_parse(refargs[j], &parsed);
        if (parsed.src[0] == '\0') {
            struct push_match *item;

            if (parsed.dst == NULL || parsed.dst[0] == '\0') {
                fprintf(stderr, "fatal: invalid refspec '%s'\n", refargs[j]);
                refspec_free(&parsed);
                exit(128);
            }
            if (match_count == match_cap) {
                match_cap = match_cap > 0 ? match_cap * 2 : 8;
                matches = xrealloc(matches, match_cap * sizeof(*matches));
            }
            item = &matches[match_count++];
            memset(item, 0, sizeof(*item));
            item->src = NULL;
            item->delete = 1;
            item->dst = xstrdup(parsed.dst);
            item->force = force || parsed.force;
            refspec_free(&parsed);
            continue;
        }
        if (parsed.wildcard) {
            size_t k;

            any_wildcard = 1;
            for (k = 0; k < local.count; k++) {
                const char *middle = NULL;
                size_t middle_len = 0;
                char *dst;
                struct push_match *item;

                if (!local.items[k].resolved)
                    continue;
                if (!refspec_match(parsed.src, local.items[k].name, &middle,
                                   &middle_len))
                    continue;
                dst = parsed.dst != NULL
                    ? refspec_target(parsed.dst, middle, middle_len) : NULL;
                if (match_count == match_cap) {
                    match_cap = match_cap > 0 ? match_cap * 2 : 8;
                    matches = xrealloc(matches, match_cap * sizeof(*matches));
                }
                item = &matches[match_count++];
                memset(item, 0, sizeof(*item));
                item->src = xstrdup(local.items[k].name);
                memcpy(item->sha, local.items[k].sha, 41);
                item->dst = dst != NULL ? dst : xstrdup(item->src);
                item->force = force || parsed.force;
            }
        } else {
            char sha[41];
            char *full = NULL;
            struct push_match *item;

            if (!local_lookup_full(&local, local_refs, parsed.src, &full,
                                   sha)) {
                fprintf(stderr, "error: src refspec %s does not match any\n",
                        parsed.src);
                failed = 1;
                refspec_free(&parsed);
                continue;
            }
            if (match_count == match_cap) {
                match_cap = match_cap > 0 ? match_cap * 2 : 8;
                matches = xrealloc(matches, match_cap * sizeof(*matches));
            }
            item = &matches[match_count++];
            memset(item, 0, sizeof(*item));
            item->src = full;
            memcpy(item->sha, sha, 41);
            item->dst = parsed.dst != NULL ? xstrdup(parsed.dst)
                                           : xstrdup(full);
            item->force = force || parsed.force;
        }
        refspec_free(&parsed);
    }
    if (any_wildcard && match_count > 1)
        qsort(matches, match_count, sizeof(*matches), push_match_cmp);
    /* ---- объекты, достижимые от отправляемых вершин ---- */
    {
        char **roots = xmalloc((match_count > 0 ? match_count : 1)
                               * sizeof(*roots));
        size_t root_count = 0;

        for (j = 0; j < match_count; j++) {
            if (matches[j].delete || matches[j].src == NULL)
                continue;
            roots[root_count++] = matches[j].sha;
        }
        if (root_count > 0) {
            bundle_collect(&store, &objs, roots, root_count);
            for (j = 0; j < objs.count; j++) {
                unsigned type = objs.items[j].type;
                unsigned char *body = NULL;
                uint64_t len = 0;

                if (!bundle_load(&store, objs.items[j].hex, &type, &body,
                                 &len)) {
                    fprintf(stderr,
                            "error: object %s is not available locally\n",
                            objs.items[j].hex);
                    free(body);
                    exit(128);
                }
                transfer_add(&xfer, objs.items[j].hex, type, body, len);
            }
        }
        free(roots);
    }
    /* ---- статусы и решения (нужны объекты и ссылки обеих сторон) ---- */
    have_sender_head = local_head_symref(sender_head, sizeof(sender_head));
    {
        char head_ref[512];
        int have_head = 0;
        char deny[64];
        int deny_warn = 0;
        int deny_allow = 0;

        if (peer.kind == PEER_GIT && peer.nonbare)
            have_head = peer_head_symref(&peer, head_ref, sizeof(head_ref));
        /* receive.denyCurrentBranch приёмника: по умолчанию refuse; ignore и
         * warn разрешают запись (warn — с предупреждением, проба q2 c/d). */
        deny[0] = '\0';
        if (peer.kind == PEER_GIT)
            peer_config_get(&peer, "receive", "denycurrentbranch", deny,
                            sizeof(deny));
        deny_warn = strcmp(deny, "warn") == 0;
        deny_allow = deny_warn || strcmp(deny, "ignore") == 0;
        for (j = 0; j < match_count; j++) {
            struct push_match *match = &matches[j];
            struct transport_op *op;
            char old[41];
            int have_old = set_lookup(&peer.set, match->dst, old);

            if (match->delete) {
                op = ops_push(&ops);
                op->code = '-';
                snprintf(op->summary, sizeof(op->summary), "[deleted]");
                op->remote = xstrdup(match->dst);
                op->local = NULL;
                op->action = 2;
                op->target = xstrdup(match->dst);
                continue;
            }
            /* Отказ пушу в ПРОВЕРЕННУЮ ветку (проба q2a/b): dst — цель
             * символического HEAD приёмника, приёмник не голый. Проверка
             * стоит ДО ветки «новая ссылка»: у приёмника с unborn HEAD
             * ссылки ещё нет, а git отказывает и не создаёт её. */
            if (have_head && strcmp(head_ref, match->dst) == 0
                && (!have_old || strcmp(old, match->sha) != 0)) {
                if (!deny_allow) {
                    push_denied_checked_out(match->dst, deny[0] == '\0');
                    op = ops_push(&ops);
                    op->code = '!';
                    snprintf(op->summary, sizeof(op->summary),
                             "[remote rejected]");
                    op->remote = xstrdup(transport_pretty(match->src));
                    op->local = xstrdup(transport_pretty(match->dst));
                    op->note = xstrdup("branch is currently checked out");
                    failed = 1;
                    continue;   /* советов git тут не печатает (проба R5) */
                }
                if (deny_warn)
                    warn_checked_out = 1;
            }
            if (!have_old) {
                op = ops_push(&ops);
                op->code = '*';
                if (strncmp(match->dst, "refs/heads/", 11) == 0)
                    snprintf(op->summary, sizeof(op->summary),
                             "[new branch]");
                else if (strncmp(match->dst, "refs/tags/", 10) == 0)
                    snprintf(op->summary, sizeof(op->summary), "[new tag]");
                else
                    snprintf(op->summary, sizeof(op->summary),
                             "[new reference]");
                op->remote = xstrdup(transport_pretty(match->src));
                op->local = xstrdup(transport_pretty(match->dst));
                op->action = 1;
                op->target = xstrdup(match->dst);
                memcpy(op->hex, match->sha, 41);
                continue;
            }
            if (strcmp(old, match->sha) == 0) {
                op = ops_push(&ops);
                op->code = '\0';
                continue;       /* уже на месте — строки нет */
            }
            if (!match->force) {
                if (!transport_have_object(&store, old)) {
                    op = ops_push(&ops);
                    op->code = '!';
                    snprintf(op->summary, sizeof(op->summary),
                             "[rejected]");
                    op->remote = xstrdup(transport_pretty(match->src));
                    op->local = xstrdup(transport_pretty(match->dst));
                    op->note = xstrdup("fetch first");
                    failed = 1;
                    rejected = 1;
                    fetch_first = 1;
                    if (have_sender_head && strcmp(sender_head, match->src)
                        == 0)
                        rejected_current = 1;
                    continue;
                }
                if (!transport_is_ancestor(&store, old, match->sha)) {
                    op = ops_push(&ops);
                    op->code = '!';
                    snprintf(op->summary, sizeof(op->summary),
                             "[rejected]");
                    op->remote = xstrdup(transport_pretty(match->src));
                    op->local = xstrdup(transport_pretty(match->dst));
                    op->note = xstrdup("non-fast-forward");
                    failed = 1;
                    rejected = 1;
                    if (have_sender_head && strcmp(sender_head, match->src)
                        == 0)
                        rejected_current = 1;
                    continue;
                }
            }
            op = ops_push(&ops);
            if (match->force) {
                op->code = '+';
                fetch_summary(op->summary, sizeof(op->summary), &store, old,
                              match->sha, 1);
                op->note = xstrdup("forced update");
            } else {
                op->code = ' ';
                fetch_summary(op->summary, sizeof(op->summary), &store, old,
                              match->sha, 0);
            }
            op->remote = xstrdup(transport_pretty(match->src));
            op->local = xstrdup(transport_pretty(match->dst));
            op->action = 1;
            op->target = xstrdup(match->dst);
            memcpy(op->hex, match->sha, 41);
        }
    }
    /* ---- автоследование annotated тегов, достижимых от отправляемого ---- */
    if (follow_tags) {
        size_t k;

        for (k = 0; k < local.count; k++) {
            struct ref_entry *entry = &local.items[k];
            struct tag_chain chain;
            struct transport_op *op;
            char old[41];
            unsigned char *body = NULL;
            uint64_t len = 0;
            unsigned type = 0;

            if (!entry->resolved)
                continue;
            if (strncmp(entry->name, "refs/tags/", 10) != 0)
                continue;
            if (!bundle_load(&store, entry->sha, &type, &body, &len)) {
                free(body);
                continue;
            }
            free(body);
            if (type != OBJ_TAG)
                continue;       /* у push следуют только annotated теги */
            if (!tag_chain_build_local(&store, entry->sha, &chain))
                continue;
            if (!fsck_set_has(&objs.set, chain.target_sha)) {
                tag_chain_free(&chain);
                continue;
            }
            if (set_lookup(&peer.set, entry->name, old)) {
                if (strcmp(old, entry->sha) == 0) {
                    tag_chain_free(&chain);
                    continue;
                }
                if (!force) {
                    tag_chain_free(&chain);
                    continue;   /* git в этом случае молчит (проба L) */
                }
            }
            for (j = 0; j < chain.count; j++) {
                struct transfer_obj *item = &chain.items[j];
                unsigned char *copy = xmalloc((size_t)item->len + 1);

                memcpy(copy, item->body, (size_t)item->len);
                copy[item->len] = '\0';
                transfer_add(&xfer, item->hex, item->type, copy, item->len);
            }
            op = ops_push(&ops);
            op->code = '*';
            snprintf(op->summary, sizeof(op->summary), "[new tag]");
            op->remote = xstrdup(transport_pretty(entry->name));
            op->local = xstrdup(transport_pretty(entry->name));
            op->action = 1;
            op->target = xstrdup(entry->name);
            memcpy(op->hex, entry->sha, 41);
            tag_chain_free(&chain);
        }
    }
    /* ---- запись у приёмника ---- */
    peer_ctx_begin(&peer, &saved);
    for (j = 0; j < xfer.count; j++) {
        struct transfer_obj *item = &xfer.items[j];

        if (transport_have_object(&peer.store, item->hex))
            continue;
        object_write(&peer.store, (int)item->type, item->body, item->len,
                     item->hex);
    }
    {
        int peer_is_git = peer.kind == PEER_GIT;

        /* Одна и та же ссылка может прийти двумя строками (явный refspec и
         * автоследование annotated тега): у git запись журнала одна, поэтому
         * повтор по тому же имени пропускается. */
        const char **logged = xmalloc(sizeof(*logged) * ops.count);
        size_t logged_count = 0;

        for (j = 0; j < ops.count; j++) {
            struct transport_op *op = &ops.items[j];

            if (op->action == 1) {
                char old_hex[41];
                size_t k;
                int seen = 0;

                for (k = 0; k < logged_count; k++) {
                    if (strcmp(logged[k], op->target) == 0)
                        seen = 1;
                }
                if (!set_lookup(&peer.set, op->target, old_hex))
                    memcpy(old_hex, reflog_null_hex, 41);
                transport_ref_put(peer_is_git, peer.refs_dir, op->target,
                                  op->hex);
                if (!seen) {
                    push_reflog(&peer, op->target, old_hex, op->hex);
                    logged[logged_count++] = op->target;
                }
            } else if (op->action == 2) {
                char old_hex[41];

                if (!set_lookup(&peer.set, op->target, old_hex))
                    memcpy(old_hex, reflog_null_hex, 41);
                transport_ref_delete(peer_is_git, peer.refs_dir, op->target);
                push_reflog(&peer, op->target, old_hex, reflog_null_hex);
            }
        }
        free(logged);
    }
    peer_ctx_end(&saved);
    /* ---- вывод ----
     *
     * Пробы R1/R2, U3: сначала строки УСПЕШНЫХ ссылок (в их порядке), затем
     * отклонённые. Проба V: --quiet глушит только УСПЕХ — при отказе git
     * печатает и «To», и строки, и советы. */
    {
        int any = 0;

        for (j = 0; j < ops.count; j++) {
            if (ops.items[j].code != '\0')
                any = 1;
        }
        if (quiet && !failed)
            any = 0;            /* тишина при успехе: так у git (проба V) */
        if (!any && !failed) {
            if (!quiet)
                fputs("Everything up-to-date\n", stderr);
        } else if (any) {
            int pass;

            if (warn_checked_out)
                fputs("remote: warning: updating the current branch        "
                      "\n", stderr);
            fprintf(stderr, "To %s\n", spec);
            for (pass = 0; pass < 2; pass++) {
                for (j = 0; j < ops.count; j++) {
                    struct transport_op *op = &ops.items[j];

                    if (op->code == '\0')
                        continue;
                    if ((op->code == '!') != (pass == 1))
                        continue;
                    transport_line_put(op->code, op->summary, op->remote,
                                       op->local, 0, op->note, 1);
                }
            }
        }
    }
    if (failed)
        push_failed(spec, fetch_first, rejected, rejected_current);
    ops_free(&ops);
    push_match_free(matches, match_count);
    free(refargs);
    bundle_objs_free(&objs);
    transfer_free(&xfer);
    free(local.items);
    for (j = 0; j < peer.set.count; j++)
        free(peer.set.items[j].name);
    free(peer.set.items);
    for (j = 0; j < peer.line_count; j++)
        free(peer.lines[j].name);
    free(peer.lines);
    free(peer.pre);
    for (j = 0; j < peer.entry_count; j++)
        free(peer.entries[j].body);
    free(peer.entries);
    free(peer.file);
    peer_free(&peer);
    store_close(&store);
    free(store.idx_path);
    free(store.bin_path);
    free(store.idx);
    free(store.table);
    free(store.sorted_keys);
    return failed ? 1 : 0;
}

/* ==================== срез 34: gc (сборка мусора) ========================
 *
 * Форма gitsignals (gitsignals.sh, строка 3188):
 *   git pack-refs --all; git gc --prune="$GS_GC_PRUNE" -q
 * Правила сняты пробами настоящего git 2.53.0 (LC_ALL=C):
 * build/minigit-23_probe_{a..k}.{sh,log}.
 *
 * Что делает gc у git (по пробам):
 *   * корни достижимости — ссылки, HEAD, записи ИНДЕКСА (B6, D3: блоб только
 *     из индекса с mtime 100 дней жив и упакован) и записи РЕФЛОГОВ (D1:
 *     коммит удалённой ветки со свежей записью reflog жив; D2: после
 *     reflog expire --expire-unreachable=now он удалён);
 *   * всё достижимое пишется одним паком, свободные копии снимаются;
 *     недостижимые СВОБОДНЫЕ объекты удаляются, если mtime строго меньше
 *     порога --prune (умолчание 2.weeks.ago = now - 14 суток; месяц — 30
 *     суток, год — 365: проба I), и остаются, если свежее;
 *   * недостижимые УПАКОВАННЫЕ объекты git распаковывает в свободные, если
 *     пак моложе порога (repack -A, проба H1), и выбрасывает вместе с паком,
 *     если старше (H3, H4);
 *   * свежие недостижимые при умолчаниях git 2.53 уходят в ОТДЕЛЬНЫЙ
 *     cruft-пак с файлом .mtimes (C1), с -c gc.cruftPacks=false остаются
 *     свободными (F4b) — мини-гит ведёт себя как --no-cruft;
 *   * паки с pack-*.keep не сносятся (D11b, H5);
 *   * pack-refs --all; objects/info/packs переписывается (F7);
 *   * без -q при не-tty stderr gc МОЛЧИТ (A1, E1); «Nothing new to pack.» в
 *     stdout печатается, когда паковывать нечего (E2, E3, G3); прогресс
 *     Enumerating/Counting/Writing/Total идёт только в tty (C6).
 *
 * Чего мини-гит НЕ делает (названо в отчёте среза):
 *   * cruft-паков и .mtimes, .rev-файлов, objects/info/commit-graph;
 *   * gc.pid-блокировки, фонового --detach, --expire-to, --max-cruft-size;
 *   * gc.pruneExpire из конфигурации (умолчание совпадает с git);
 *   * reflog expire: в корни идут ВСЕ записи рефлогов, поэтому недостижимое
 *     живёт дольше, чем у git.
 */

/* Ядро: SHA-1 буфера и CRC-32 потока — для .idx версии 2 и имени пака. В
 * minigit/kernel.h этих объявлений нет (шапка ядра вне среза, как было у
 * pack_header/pack_entry среза 32), поэтому прототипы здесь, дословно по
 * docs/CONTRACT.md: весь результат в RAX, аргументы по System V AMD64. */
extern long sha1(const void *data, uint64_t len, void *out);
extern long crc32_update(unsigned int crc, const void *data, uint64_t start,
                         uint64_t end);
extern long crc32_finish(unsigned int crc);

#define GC_PRUNE_NEVER (-1)         /* --prune=never, --no-prune */
#define GC_DEFAULT_PRUNE_DAYS 14    /* 2.weeks.ago — умолчание git */

/* ---- порог --prune ------------------------------------------------------ */

/* Число из строки целиком (без знака и мусора). 1 — разобрано. */
static int gc_number(const char *text, int64_t *value)
{
    int64_t result = 0;
    const char *p = text;

    if (*p == '\0')
        return 0;
    for (; *p != '\0'; p++) {
        if (*p < '0' || *p > '9')
            return 0;
        if (result > (INT64_MAX - 9) / 10)
            return 0;           /* переполнение — не наша дата */
        result = result * 10 + (*p - '0');
    }
    *value = result;
    return 1;
}

/* Единица времени: seconds|minutes|hours|days|weeks|months|years (и число во
 * множественном). Константы сняты пробой I: 13 дней живы при 2.weeks.ago,
 * 15 удалены; 29 живы при 1.month.ago, 31 удалены; 364 живы при 1.year.ago,
 * 366 удалены. */
static int gc_unit(const char *text, size_t len, int64_t *seconds)
{
    static const struct {
        const char *name;
        int64_t seconds;
    } units[] = {
        {"second", 1},
        {"minute", 60},
        {"hour", 3600},
        {"day", 86400},
        {"week", 7 * 86400},
        {"month", 30 * 86400},
        {"year", 365 * 86400}
    };
    size_t i;

    for (i = 0; i < sizeof(units) / sizeof(units[0]); i++) {
        size_t name_len = strlen(units[i].name);

        if (len == name_len && memcmp(text, units[i].name, len) == 0) {
            *seconds = units[i].seconds;
            return 1;
        }
        if (len == name_len + 1 && memcmp(text, units[i].name, name_len) == 0
            && text[name_len] == 's') {
            *seconds = units[i].seconds;
            return 1;
        }
    }
    return 0;
}

/* ---- срез 31: абсолютные даты --prune ---------------------------------
 *
 * Долг C-7: git принимает в --prune=<дата> любую дату approxidate. Здесь
 * разбираются формы, задающие момент ОДНОЗНАЧНО (пробы build/s31probe_j.log
 * и build/s31probe_l.log):
 *   * «YYYY-MM-DD», «YYYY.MM.DD», «YYYY/MM/DD» — дата; время суток —
 *     ТЕКУЩЕЕ местное, как у approxidate (проба L1: при «сейчас 17:18»
 *     порог 2020-06-15 срезал объекты с mtime до 17:18 того дня, а не до
 *     полуночи);
 *   * «YYYY-MM-DD HH:MM[:SS]» — местное время (L2, L3, L10);
 *   * «YYYY-MM-DDTHH:MM:SS[Z|±HHMM]» и «… THH:MM:SS±HH:MM» (L5, L6);
 *   * «Thu, 15 Jun 2020 12:00:00 +0300» — RFC 2822, пояс учитывается
 *     (L7: 12:00+0300 — это 09:00Z).
 * Порог сравнивается как «mtime <= дата» (L2: объект с mtime ровно в
 * момент порога срезан). Чего НЕ разбираем и что осталось в отчёте:
 * чистые approxidate-формы («yesterday», «2020» с переполнением полей вроде
 * «2020-13-45») — для них отказ 128 с текстом git «failed to parse prune
 * expiry value», тогда как сам git их принимает; это названо в docs/DEBTS.md
 * и в стенде 42. */

/* Целое из потока: 1..max цифр; 1 — прочитано. */
static int gc_read_int(const char **cursor, int max, int *out)
{
    const char *p = *cursor;
    int value = 0;
    int digits = 0;

    while (digits < max && *p >= '0' && *p <= '9') {
        value = value * 10 + (*p - '0');
        p++;
        digits++;
    }
    if (digits == 0)
        return 0;
    *cursor = p;
    *out = value;
    return 1;
}

/* Месяц по трём буквам (Jan…Dec); -1 — не месяц. */
static int gc_month3(const char *text)
{
    static const char *const names[12] = {
        "jan", "feb", "mar", "apr", "may", "jun",
        "jul", "aug", "sep", "oct", "nov", "dec"
    };
    char lower[4];
    int i;

    for (i = 0; i < 3; i++) {
        char c = text[i];

        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if (c < 'a' || c > 'z')
            return -1;
        lower[i] = c;
    }
    lower[3] = '\0';
    for (i = 0; i < 12; i++)
        if (strcmp(lower, names[i]) == 0)
            return i + 1;
    return -1;
}

/* «HH:MM[:SS]»; 1 — прочитано. */
static int gc_read_time(const char **cursor, int *hour, int *minute,
                        int *second)
{
    const char *p = *cursor;
    int h = 0;
    int m = 0;
    int s = 0;

    if (!gc_read_int(&p, 2, &h) || *p != ':')
        return 0;
    p++;
    if (!gc_read_int(&p, 2, &m))
        return 0;
    if (*p == ':') {
        p++;
        if (!gc_read_int(&p, 2, &s))
            return 0;
    }
    if (h > 23 || m > 59 || s > 60)
        return 0;
    *cursor = p;
    *hour = h;
    *minute = m;
    *second = s;
    return 1;
}

/* Пояс: «Z», «±HHMM», «±HH:MM» (секунды на восток от UTC); 1 — есть. */
static int gc_read_zone(const char **cursor, long *offset)
{
    const char *p = *cursor;
    int sign;
    int hh = 0;
    int mm = 0;

    if (*p == 'Z' || *p == 'z') {
        *cursor = p + 1;
        *offset = 0;
        return 1;
    }
    if (*p != '+' && *p != '-')
        return 0;
    sign = *p == '-' ? -1 : 1;
    p++;
    if (!gc_read_int(&p, 2, &hh))
        return 0;
    if (*p == ':')
        p++;
    if (!gc_read_int(&p, 2, &mm))
        return 0;
    *cursor = p;
    *offset = (long)sign * ((long)hh * 3600L + (long)mm * 60L);
    return 1;
}

/* Местное гражданское время → секунды Unix (пояс машины, как approxidate). */
static int64_t gc_local_unix(int year, int mon, int day, int hour, int minute,
                             int second)
{
    struct tm tm;
    time_t when;

    memset(&tm, 0, sizeof(tm));
    tm.tm_year = year - 1900;
    tm.tm_mon = mon - 1;
    tm.tm_mday = day;
    tm.tm_hour = hour;
    tm.tm_min = minute;
    tm.tm_sec = second;
    tm.tm_isdst = -1;
    when = mktime(&tm);
    return (int64_t)when;
}

/* Абсолютная дата (формы см. выше); 1 — разобрана, 0 — нет. */
static int gc_abs_date(const char *text, int64_t *out)
{
    const char *p = text;
    int year = 0;
    int mon = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    int have_time = 0;
    long zone = 0;
    int have_zone = 0;
    int64_t days;
    int64_t local;

    while (*p == ' ')
        p++;
    if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) {
        /* «Www, DD Mon YYYY HH:MM:SS [±HHMM]» — RFC 2822 и родственники. */
        const char *word = p;

        while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z'))
            p++;
        if (p - word != 3)
            return 0;
        while (*p == ' ' || *p == ',')
            p++;
        if (!gc_read_int(&p, 2, &day))
            return 0;
        while (*p == ' ' || *p == '-')
            p++;
        mon = gc_month3(p);
        if (mon < 0)
            return 0;
        p += 3;
        while (*p == ' ' || *p == '-')
            p++;
        if (!gc_read_int(&p, 4, &year))
            return 0;
        while (*p == ' ')
            p++;
        if (!gc_read_time(&p, &hour, &minute, &second))
            return 0;
        have_time = 1;
        while (*p == ' ')
            p++;
        have_zone = gc_read_zone(&p, &zone);
        while (*p == ' ')
            p++;
        if (*p != '\0')
            return 0;
    } else {
        /* «YYYY-MM-DD[THH:MM[:SS]][Z|±HHMM]» — ISO и его родня. */
        if (!gc_read_int(&p, 4, &year))
            return 0;
        if (*p != '-' && *p != '.' && *p != '/')
            return 0;
        p++;
        if (!gc_read_int(&p, 2, &mon))
            return 0;
        if (*p != '-' && *p != '.' && *p != '/')
            return 0;
        p++;
        if (!gc_read_int(&p, 2, &day))
            return 0;
        if (*p == 'T' || *p == 't' || *p == ' ') {
            p++;
            while (*p == ' ')
                p++;
            if (!gc_read_time(&p, &hour, &minute, &second))
                return 0;
            have_time = 1;
            have_zone = gc_read_zone(&p, &zone);
        }
        while (*p == ' ')
            p++;
        if (*p != '\0')
            return 0;
    }
    if (year < 1970 || year > 9999 || mon < 1 || mon > 12 || day < 1
        || day > 31)
        return 0;
    days = days_from_civil(year, mon, day);
    if (days < 0)
        return 0;
    if (!have_time) {
        time_t now = time(NULL);
        struct tm now_tm;

        if (localtime_r(&now, &now_tm) == NULL)
            return 0;
        hour = now_tm.tm_hour;
        minute = now_tm.tm_min;
        second = now_tm.tm_sec;
    }
    local = days * 86400 + (int64_t)hour * 3600 + (int64_t)minute * 60
            + (int64_t)second;
    if (have_zone) {
        *out = local - (int64_t)zone;
        return 1;
    }
    *out = gc_local_unix(year, mon, day, hour, minute, second);
    return 1;
}

/* Порог --prune в секундах Unix; GC_PRUNE_NEVER — не истекает ничего.
 * Принимаются формы (пробы C4, I, J, а с среза 31 — L): never|false (не
 * трогать), now|all (истекает всё), <unixtime> и @<unixtime> (порог ровно
 * этот), N.<единица>[.ago] (now - N*единица, «2.weeks» без .ago — то же) и
 * абсолютные даты из gc_abs_date. Остальные approxidate-формы («yesterday»,
 * «0»/«1»/«-1» как время суток) — отказ 128 с текстом git
 * «failed to parse prune expiry value <значение>». */
static int gc_prune_parse(const char *text, int64_t *out)
{
    const char *dot;
    const char *end;
    char head[32];
    size_t head_len;
    int64_t number = 0;
    int64_t unit = 1;
    int64_t now;

    if (text == NULL)
        return 0;
    if (strcmp(text, "never") == 0 || strcmp(text, "false") == 0) {
        *out = GC_PRUNE_NEVER;
        return 1;
    }
    if (strcmp(text, "now") == 0 || strcmp(text, "all") == 0) {
        *out = INT64_MAX;       /* mtime < INT64_MAX — истекает любой объект */
        return 1;
    }
    if (text[0] == '@') {
        if (!gc_number(text + 1, &number))
            return 0;
        *out = number;
        return 1;
    }
    if (gc_number(text, &number)) {
        *out = number;          /* unixtime — порог ровно этот */
        return 1;
    }
    /* Срез 31: абсолютные даты (2020-01-01, RFC 2822, ISO с поясом).
     * Разбор идёт до относительных форм: «2020.06.15» — это дата, а не
     * «2020 единиц .06» (проба L4). */
    if (gc_abs_date(text, out))
        return 1;
    dot = strchr(text, '.');
    if (dot == NULL)
        return 0;
    head_len = (size_t)(dot - text);
    if (head_len == 0 || head_len >= sizeof(head))
        return 0;
    memcpy(head, text, head_len);
    head[head_len] = '\0';
    if (!gc_number(head, &number))
        return 0;
    end = strchr(dot + 1, '.');
    if (end == NULL) {
        if (!gc_unit(dot + 1, strlen(dot + 1), &unit))
            return 0;
    } else {
        if (strcmp(end + 1, "ago") != 0)
            return 0;
        if (!gc_unit(dot + 1, (size_t)(end - (dot + 1)), &unit))
            return 0;
    }
    if (number > INT64_MAX / unit)
        return 0;
    now = (int64_t)time(NULL);
    *out = now - number * unit;
    return 1;
}

/* ---- записи пака -------------------------------------------------------- */

static uint32_t gc_get_be32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
           | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void gc_put_be32(unsigned char *p, uint32_t value)
{
    p[0] = (unsigned char)(value >> 24);
    p[1] = (unsigned char)(value >> 16);
    p[2] = (unsigned char)(value >> 8);
    p[3] = (unsigned char)value;
}

/* Запись пака: имя, тип и размер тела (порядок записей и выбор базы
 * дельты), смещение в .pack, конец записи, CRC-32 и время изменения — то, что
 * нужно .idx версии 2 (имя, CRC, смещение), .rev (позиция в паке) и
 * cruft-файлу .mtimes (срез 29). */
struct gc_item {
    char hex[41];
    uint64_t offset;
    uint64_t end;
    uint32_t crc;
    unsigned type;              /* 1 commit, 2 tree, 3 blob, 4 tag */
    uint64_t size;              /* размер тела до сжатия */
    int64_t mtime;              /* cruft-пак: время изменения объекта */
    int depth;                  /* 0 — тело, >0 — длина цепочки дельт */
};

/* Готовый пак в памяти: байты, записи и имя пака (SHA-1 содержимого, как у
 * git — «pack-<hex>»). Записи лежат в порядке ПАКА (по возрастанию смещения —
 * этого требуют дельты: база обязана идти раньше); в .idx и .rev они
 * переставляются по возрастанию SHA (срез 29). */
struct gc_pack {
    unsigned char *buf;
    size_t len;
    struct gc_item *items;
    size_t count;
    char hex[41];
    int cruft;                  /* 1 — cruft-пак: к нему пишется .mtimes */
};

/* Дельты в паке (срез 29): ядро умеет обе половины — delta_create строит поток
 * инструкций git из базы и цели (src/delta.asm), pack_entry_delta пишет запись
 * типа 6 (OFS_DELTA) с расстоянием до базового объекта в паке (src/pack.asm).
 * В minigit/kernel.h этих объявлений нет (как и sha1/crc32 выше): прототипы
 * дословно по docs/CONTRACT.md — результат в RAX, аргументы System V AMD64. */
extern long delta_create(const void *base, uint64_t base_len,
                         const void *target, uint64_t target_len, void *out);
extern long pack_entry_delta(unsigned delta_len, unsigned distance,
                             const void *data, void *buf);

#define GC_DELTA_MIN_SIZE 64        /* мельче — не материал для дельты */
#define GC_DELTA_MAX_BASE 262144    /* DELTA_MAX_BASE ядра: длиннее — не база */
#define GC_DELTA_MAX_TARGET 2097152 /* цель крупнее — дельту не ищем */
#define GC_DELTA_WINDOW 8           /* сколько последних тел держим базами */
#define GC_DELTA_MAX_DEPTH 12       /* предел цепочки (у git pack.depth 50) */
#define GC_DELTA_MIN_GAIN 48        /* меньшая экономия — пишем тело целиком */
#define GC_DELTA_SIZE_RATIO 8       /* база не длиннее цели больше чем в 8 раз */

/* База-кандидат: тело объекта и смещение его записи в паке. */
struct gc_base {
    unsigned char *body;
    uint64_t len;
    uint64_t offset;
    unsigned type;
    int depth;
};

/* Порядок записей пака: по типу (commit, tree, blob, tag — как у git), внутри
 * типа крупные первыми, при равном размере — по SHA. Крупные первыми нужны
 * дельтам: база обязана идти РАНЬШЕ цели (OFS_DELTA), а дельта от тела
 * сравнимого размера короче. При равных входах порядок детерминирован,
 * поэтому имя пака не «плавает» между прогонами. */
static int gc_item_cmp(const void *left, const void *right)
{
    const struct gc_item *a = (const struct gc_item *)left;
    const struct gc_item *b = (const struct gc_item *)right;

    if (a->type != b->type)
        return a->type < b->type ? -1 : 1;
    if (a->size != b->size)
        return a->size > b->size ? -1 : 1;
    return strcmp(a->hex, b->hex);
}

/* Лучшая дельта цели от окна баз: длина дельта-потока, а байты победителя
 * кладутся в best (delta_create пишет в delta и затирает прежнего кандидата).
 * Ноль — дельту не берём.
 *
 * Порог GC_DELTA_MIN_GAIN: у git дельта тоже принимается, только если она
 * короче тела, иначе пишется тело. Предел базы (262144) — ограничение самого
 * delta_create: индекс базы он строит на 256 КиБ, а на большей длине
 * отвечает «0 — базу не индексирую».
 *
 * Кэш последней базы в delta_create сверяется по паре (указатель, длина) и при
 * повторе индекс не перестраивает. Слот окна может достаться другому объекту
 * ТОГО ЖЕ размера, и тогда индекс окажется от прежнего тела. На корректность
 * это не влияет: кандидаты в дельте проверяются сравнением байт
 * (delta_match_len), поэтому худший исход — менее выгодная дельта, а не
 * битый пак. */
static size_t gc_delta_try(const struct gc_base *bases, unsigned type,
                           const unsigned char *body, uint64_t len,
                           unsigned char *delta, unsigned char *best,
                           size_t cap, size_t *best_base)
{
    size_t best_len = 0;
    size_t best_index = 0;
    size_t i;

    if (len < GC_DELTA_MIN_SIZE || len > GC_DELTA_MAX_TARGET)
        return 0;
    for (i = 0; i < GC_DELTA_WINDOW; i++) {
        long got;

        if (bases[i].body == NULL || bases[i].type != type)
            continue;
        if (bases[i].len > GC_DELTA_MAX_BASE
            || bases[i].len > len * GC_DELTA_SIZE_RATIO)
            continue;
        got = delta_create(bases[i].body, bases[i].len, body, len, delta);
        if (got <= 0 || (size_t)got > cap)
            continue;
        if (best_len == 0 || (size_t)got < best_len) {
            best_len = (size_t)got;
            best_index = i;
            memcpy(best, delta, best_len);
        }
    }
    if (best_len == 0 || best_len + GC_DELTA_MIN_GAIN >= (size_t)len)
        return 0;
    *best_base = best_index;
    return best_len;
}

/* Один пак из набора объектов: писатель пака среза 32 (pack_header,
 * pack_entry, pack_trailer — тела сжимает deflate_dyn ядра) для тел и
 * pack_entry_delta для OFS-дельт, плюс границы и CRC-32 каждой записи.
 * Записи идут в порядке gc_item_cmp, база дельты выбирается из окна
 * GC_DELTA_WINDOW последних тел того же типа. Байтового равенства пакету git
 * не требуем (у git свой порядок по путям и своё окно/глубина): сверяются
 * набор объектов и размер — стенд 40.
 *
 * mtimes — времена изменения в порядке objs->items (cruft-пак), NULL — нет.
 * Тела читаются двумя проходами: первый узнаёт типы и размеры (без них не
 * выстроить порядок, а база дельты обязана идти раньше цели), второй пишет
 * записи. */
static void gc_pack_build(struct store *store, struct bundle_objs *objs,
                          const int64_t *mtimes, struct gc_pack *out)
{
    struct gc_base bases[GC_DELTA_WINDOW];
    unsigned char *delta = NULL;
    unsigned char *best = NULL;
    size_t delta_cap = 0;
    size_t window_used = 0;
    size_t window_next = 0;
    size_t cap;
    size_t written;
    size_t i;

    if (objs->count > 0xFFFFFFFFu)
        fatal("too many objects for a pack");
    memset(bases, 0, sizeof(bases));
    cap = 12 + 20 + objs->count * 64;
    out->buf = xmalloc(cap);
    out->items = xmalloc((objs->count > 0 ? objs->count : 1)
                         * sizeof(*out->items));
    memset(out->items, 0, (objs->count > 0 ? objs->count : 1)
           * sizeof(*out->items));
    out->count = objs->count;
    for (i = 0; i < objs->count; i++) {
        unsigned type = 0;
        unsigned char *body = NULL;
        uint64_t len = 0;

        if (!bundle_load(store, objs->items[i].hex, &type, &body, &len))
            fatal("bad object %s", objs->items[i].hex);
        free(body);
        memcpy(out->items[i].hex, objs->items[i].hex, 41);
        out->items[i].type = type;
        out->items[i].size = len;
        out->items[i].mtime = mtimes != NULL ? mtimes[i] : 0;
    }
    if (out->count > 1)
        qsort(out->items, out->count, sizeof(*out->items), gc_item_cmp);
    if (pack_header((unsigned)out->count, out->buf) != 12)
        fatal("pack_header failed");
    written = 12;
    for (i = 0; i < out->count; i++) {
        unsigned char *body = NULL;
        unsigned type = 0;
        uint64_t len = 0;
        uint64_t need;
        uint64_t base_offset = 0;
        size_t best_base = 0;
        size_t delta_len = 0;
        long got;

        if (!bundle_load(store, out->items[i].hex, &type, &body, &len))
            fatal("bad object %s", out->items[i].hex);
        if (len > 0xFFFFFFFFu) {
            free(body);
            fatal("object %s is too large for a pack", out->items[i].hex);
        }
        out->items[i].type = type;
        out->items[i].size = len;
        out->items[i].depth = 0;
        if (delta_cap < (size_t)len + (size_t)len / 127 + 64) {
            delta_cap = (size_t)len + (size_t)len / 127 + 64;
            delta = xrealloc(delta, delta_cap);
            best = xrealloc(best, delta_cap);
        }
        if (window_used > 0) {
            delta_len = gc_delta_try(bases, type, body, len, delta, best,
                                     delta_cap, &best_base);
            if (delta_len > 0) {
                base_offset = bases[best_base].offset;
                /* Расстояние до базы 32-битное (так его пишет
                 * pack_entry_delta): пак больше 4 ГиБ не поддержан. */
                if (base_offset >= (uint64_t)written
                    || (uint64_t)written - base_offset > 0xFFFFFFFFu
                    || bases[best_base].depth >= GC_DELTA_MAX_DEPTH)
                    delta_len = 0;
            }
        }
        /* Запас 2*len + 1024 + 32 — тот же, что у zlib_pack свободного
         * объекта и у bundle_pack среза 32; для дельты он считается от её
         * длины. */
        need = (uint64_t)(delta_len > 0 ? delta_len : (size_t)len) * 2
               + 1024 + 32;
        if ((uint64_t)written + need + 20 > (uint64_t)cap) {
            while ((uint64_t)written + need + 20 > (uint64_t)cap)
                cap = cap > 0 ? cap * 2 : 1024;
            out->buf = xrealloc(out->buf, cap);
        }
        out->items[i].offset = (uint64_t)written;
        if (delta_len > 0) {
            got = pack_entry_delta((unsigned)delta_len,
                                   (unsigned)((uint64_t)written - base_offset),
                                   best, out->buf + written);
            out->items[i].depth = bases[best_base].depth + 1;
        } else {
            got = pack_entry(type, (unsigned)len, body, out->buf + written);
        }
        if (got <= 0) {
            free(body);
            fatal("pack entry failed for %s", out->items[i].hex);
        }
        written += (size_t)got;
        out->items[i].end = (uint64_t)written;
        /* CRC-32 записи: накопление начинается со ВСЕХ единиц и
         * завершается дополнением — как в tools/model_check.py
         * (crc32_finish(crc32_update(0xFFFFFFFF, ...))). */
        out->items[i].crc = (uint32_t)crc32_finish((unsigned)crc32_update(
            0xFFFFFFFFu, out->buf, out->items[i].offset,
            out->items[i].end));
        /* Окно баз: только то, что ещё может служить базой. */
        if (len >= GC_DELTA_MIN_SIZE && len <= GC_DELTA_MAX_BASE
            && out->items[i].depth < GC_DELTA_MAX_DEPTH) {
            if (window_used < GC_DELTA_WINDOW)
                window_used++;
            free(bases[window_next].body);
            bases[window_next].body = xmalloc((size_t)len);
            memcpy(bases[window_next].body, body, (size_t)len);
            bases[window_next].len = len;
            bases[window_next].offset = out->items[i].offset;
            bases[window_next].type = type;
            bases[window_next].depth = out->items[i].depth;
            window_next = (window_next + 1) % GC_DELTA_WINDOW;
        }
        free(body);
    }
    if (pack_trailer(out->buf, (uint64_t)written, out->buf + written) != 20)
        fatal("pack_trailer failed");
    written += 20;
    out->len = written;
    if (sha_bin_to_hex(out->buf + written - 20, out->hex) != 1)
        fatal("sha_bin_to_hex failed");
    out->hex[40] = '\0';
    for (i = 0; i < GC_DELTA_WINDOW; i++)
        free(bases[i].body);
    free(delta);
    free(best);
}

/* Порядок имён: по возрастанию SHA. В ПАКЕ записи лежат иначе (срез 29: по
 * типу и размеру — этого требуют дельты), а .idx и .rev обязаны идти по SHA. */
static int gc_item_name_cmp(const void *left, const void *right)
{
    const struct gc_item *a = *(const struct gc_item *const *)left;
    const struct gc_item *b = *(const struct gc_item *const *)right;

    return strcmp(a->hex, b->hex);
}

/* Указатели на записи пака в порядке возрастания SHA (освобождать free). */
static struct gc_item **gc_name_order(const struct gc_pack *pack)
{
    struct gc_item **order;
    size_t count = pack->count;
    size_t i;

    order = xmalloc((count > 0 ? count : 1) * sizeof(*order));
    for (i = 0; i < count; i++)
        order[i] = &pack->items[i];
    if (count > 1)
        qsort(order, count, sizeof(*order), gc_item_name_cmp);
    return order;
}

/* .idx версии 2: шапка \377tOc и версия 2, fanout (256 счётчиков), имена по
 * возрастанию, CRC-32 записей, смещения (крупные — через таблицу 64-битных),
 * SHA-1 пака, SHA-1 самого индекса. Формат индекса — файл ДРАЙВЕРА: ядро его
 * только читает (odb_gitidx_find_s). */
static unsigned char *gc_idx_build(const struct gc_pack *pack, size_t *out_len)
{
    size_t count = pack->count;
    size_t large_count = 0;
    size_t len;
    size_t pos;
    unsigned char *buf;
    unsigned char bin[20];
    uint32_t fanout[256];
    uint32_t total = 0;
    struct gc_item **order = gc_name_order(pack);
    size_t i;

    for (i = 0; i < count; i++) {
        if (sha_hex_to_bin(order[i]->hex, bin) != 1)
            fatal("bad object name in pack: %s", order[i]->hex);
        if (order[i]->offset >= 0x80000000u)
            large_count++;
    }
    len = 8 + 256 * 4 + count * 20 + count * 4 + count * 4 + large_count * 8
          + 20 + 20;
    buf = xmalloc(len);
    buf[0] = 0xFF;
    buf[1] = 't';
    buf[2] = 'O';
    buf[3] = 'c';
    gc_put_be32(buf + 4, 2u);
    memset(fanout, 0, sizeof(fanout));
    for (i = 0; i < count; i++) {
        if (sha_hex_to_bin(order[i]->hex, bin) != 1)
            fatal("bad object name in pack: %s", order[i]->hex);
        fanout[bin[0]]++;
    }
    for (i = 0; i < 256; i++) {
        total += fanout[i];
        gc_put_be32(buf + 8 + i * 4, total);
    }
    pos = (size_t)(8 + 256 * 4);
    for (i = 0; i < count; i++) {
        if (sha_hex_to_bin(order[i]->hex, bin) != 1)
            fatal("bad object name in pack: %s", order[i]->hex);
        memcpy(buf + pos, bin, 20);
        pos += 20;
    }
    for (i = 0; i < count; i++) {
        gc_put_be32(buf + pos, order[i]->crc);
        pos += 4;
    }
    {
        uint32_t large = 0;

        for (i = 0; i < count; i++) {
            if (order[i]->offset >= 0x80000000u) {
                gc_put_be32(buf + pos, 0x80000000u | large);
                pos += 4;
                large++;
            } else {
                gc_put_be32(buf + pos, (uint32_t)order[i]->offset);
                pos += 4;
            }
        }
    }
    for (i = 0; i < count; i++) {
        uint64_t offset = order[i]->offset;
        int k;

        if (offset < 0x80000000u)
            continue;
        for (k = 0; k < 8; k++)
            buf[pos + (size_t)k] = (unsigned char)(offset >> (56 - 8 * k));
        pos += 8;
    }
    memcpy(buf + pos, pack->buf + pack->len - 20, 20);
    pos += 20;
    sha1(buf, (uint64_t)pos, buf + pos);
    pos += 20;
    free(order);
    *out_len = pos;
    return buf;
}

/* .rev (обратный индекс, git 2.31+): шапка RIDX, версия 1, версия хеша 1
 * (SHA-1), затем по 4 байта на объект. Запись p (p — ПОРЯДКОВЫЙ НОМЕР записи в
 * паке, считая от 0 по возрастанию смещений) хранит номер того же объекта в
 * .idx (по возрастанию SHA), то есть это перестановка, обратная к «на этом
 * месте в .idx стоит объект с позицией p». В конце SHA-1 пака и SHA-1 самого
 * файла. Формат снят пробами build/minigit-29_probe_{b,f} (шапка, размер,
 * контрольная сумма), а направление перестановки — сообщением самого git:
 * сетка проверки .rev печатает «invalid rev-index position» и сверяет именно
 * пару «позиция в паке → номер в .idx». */
static unsigned char *gc_rev_build(const struct gc_pack *pack, size_t *out_len)
{
    struct gc_item **order = gc_name_order(pack);
    size_t count = pack->count;
    size_t len = 12 + count * 4 + 20 + 20;
    unsigned char *buf = xmalloc(len);
    size_t pos = 12;
    size_t i;

    memcpy(buf, "RIDX", 4);
    gc_put_be32(buf + 4, 1u);
    gc_put_be32(buf + 8, 1u);       /* версия хеша: 1 — SHA-1 */
    /* order[j] — запись, стоящая j-й по SHA; её номер в паке и есть место,
     * куда кладётся j. */
    for (i = 0; i < count; i++)
        gc_put_be32(buf + 12 + 4 * (size_t)(order[i] - pack->items),
                    (uint32_t)i);
    pos = 12 + count * 4;
    memcpy(buf + pos, pack->buf + pack->len - 20, 20);
    pos += 20;
    sha1(buf, (uint64_t)pos, buf + pos);
    pos += 20;
    free(order);
    *out_len = pos;
    return buf;
}

/* .mtimes cruft-пака: шапка MTME, версия 1, версия хеша 1, затем по 4 байта
 * (uint32 big-endian) времени изменения объекта — в порядке .idx (по SHA),
 * SHA-1 пака и SHA-1 самого файла. Формат снят пробами
 * build/minigit-29_probe_{b,f}: объектам стенд ставил РАЗНЫЕ mtime, и они
 * легли в файл именно в порядке .idx, по 4 байта на объект. */
static unsigned char *gc_mtimes_build(const struct gc_pack *pack,
                                      size_t *out_len)
{
    struct gc_item **order = gc_name_order(pack);
    size_t count = pack->count;
    size_t len = 12 + count * 4 + 20 + 20;
    unsigned char *buf = xmalloc(len);
    size_t pos = 12;
    size_t i;

    memcpy(buf, "MTME", 4);
    gc_put_be32(buf + 4, 1u);
    gc_put_be32(buf + 8, 1u);       /* версия хеша: 1 — SHA-1 */
    for (i = 0; i < count; i++) {
        int64_t when = order[i]->mtime;

        if (when < 0)
            when = 0;
        if (when > 0xFFFFFFFFll)
            when = 0xFFFFFFFFll;
        gc_put_be32(buf + pos, (uint32_t)when);
        pos += 4;
    }
    memcpy(buf + pos, pack->buf + pack->len - 20, 20);
    pos += 20;
    sha1(buf, (uint64_t)pos, buf + pos);
    pos += 20;
    free(order);
    *out_len = pos;
    return buf;
}

/* Файл драйвера: временный .mgtmp в каталоге и rename (как прочие записи). */
static void gc_file_write(const char *dir, const char *name,
                          const unsigned char *data, size_t len)
{
    char *path = join_path(dir, name);

    write_atomic(dir, path, data, len);
    free(path);
}

/* Пак и его спутники в objects/pack: сначала .pack, потом .idx — пак без
 * индекса читатели пропускают, а .idx без пака мусор (git его сносит, проба
 * D9); затем .rev и, у cruft-пака, .mtimes. Так же поступает git (проба A:
 * .rev есть у каждого пака, .mtimes — только у cruft-пака). */
static void gc_write_pack(const char *objects_root, struct gc_pack *pack)
{
    char *pack_dir = join_path(objects_root, "pack");
    char name[64];
    unsigned char *extra;
    size_t extra_len = 0;

    snprintf(name, sizeof(name), "pack-%s.pack", pack->hex);
    gc_file_write(pack_dir, name, pack->buf, pack->len);
    extra = gc_idx_build(pack, &extra_len);
    snprintf(name, sizeof(name), "pack-%s.idx", pack->hex);
    gc_file_write(pack_dir, name, extra, extra_len);
    free(extra);
    extra = gc_rev_build(pack, &extra_len);
    snprintf(name, sizeof(name), "pack-%s.rev", pack->hex);
    gc_file_write(pack_dir, name, extra, extra_len);
    free(extra);
    if (pack->cruft) {
        extra = gc_mtimes_build(pack, &extra_len);
        snprintf(name, sizeof(name), "pack-%s.mtimes", pack->hex);
        gc_file_write(pack_dir, name, extra, extra_len);
        free(extra);
    }
    free(pack_dir);
}

/* Битый файл ссылки (ни 40 hex, ни строка ref:): у git это 128 «fatal: bad
 * object <имя>» и «fatal: failed to run repack» (проба D6). Проверка идёт ДО
 * сбора: иначе объект такой ссылки мог бы уйти в prune. */
static int gc_refs_check(const char *path, const char *prefix)
{
    DIR *dir = opendir(path);
    struct dirent *item;

    if (dir == NULL)
        return 0;
    while ((item = readdir(dir)) != NULL) {
        char *child;
        char *name;
        struct stat st;

        if (strcmp(item->d_name, ".") == 0 || strcmp(item->d_name, "..") == 0)
            continue;
        child = join_path(path, item->d_name);
        name = prefix[0] != '\0' ? join_path(prefix, item->d_name)
                                 : xstrdup(item->d_name);
        if (lstat(child, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                int bad = gc_refs_check(child, name);

                free(child);
                free(name);
                if (bad) {
                    closedir(dir);
                    return 1;
                }
                continue;
            }
            if (S_ISREG(st.st_mode)) {
                uint64_t len = 0;
                unsigned char *content = read_file_if_exists(child, &len);
                unsigned char bin[20];
                const char *target = NULL;
                size_t target_len = 0;

                if (content != NULL
                    && parse_loose_ref(content, len, bin, &target,
                                       &target_len) == 0) {
                    fprintf(stderr, "fatal: bad object %s\n", name);
                    fputs("fatal: failed to run repack\n", stderr);
                    free(content);
                    free(child);
                    free(name);
                    closedir(dir);
                    return 1;
                }
                free(content);
            }
        }
        free(child);
        free(name);
    }
    closedir(dir);
    return 0;
}


/* ---- корни: индекс ----------------------------------------------------- */

/* Записи индекса .git — корни gc (пробы B6, D3). Формат: DIRC, версия,
 * число записей; запись — 62 байта полей с 20 байтами SHA по смещению 40,
 * затем имя: у версий 2 и 3 с NUL и выравниванием ЗАПИСИ до 8 байт, у версии
 * 4 — varint «сколько байт снять из предыдущего имени» и хвост с NUL (без
 * выравнивания). Разбор проверен независимой реализацией (проба K: имена и
 * SHA сошлись с git ls-files -s на обеих версиях). Расширения после записей
 * пропускаются, но link (разделённый индекс) указывает на sharedindex-файл:
 * его записи тоже корни. Битый индекс корней не даёт: prune от этого не
 * расширяется — только не помогает. */
static void gc_index_file(const char *dir, const char *path,
                          struct mg_list *roots, int depth)
{
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    uint32_t version;
    uint32_t count;
    uint64_t pos = 12;
    uint64_t scan;
    uint32_t i;

    if (content == NULL)
        return;
    if (depth > 1 || len < 12 || memcmp(content, "DIRC", 4) != 0) {
        free(content);
        return;
    }
    version = gc_get_be32(content + 4);
    count = gc_get_be32(content + 8);
    if (version < 2 || version > 4) {
        free(content);
        return;
    }
    for (i = 0; i < count; i++) {
        uint64_t base;
        char hex[41];

        if (pos + 62 > len)
            break;
        if (sha_bin_to_hex(content + pos + 40, hex) != 1)
            break;
        hex[40] = '\0';
        mg_list_add(roots, hex);
        base = pos + 62 + ((content[pos + 60] & 0x40) != 0 ? 2 : 0);
        if (version >= 4) {
            uint64_t p = base;

            while (p < len && (content[p] & 0x80) != 0)
                p++;
            if (p >= len)
                break;
            p++;                /* последний байт varint */
            while (p < len && content[p] != 0)
                p++;
            if (p >= len)
                break;
            pos = p + 1;
        } else {
            uint64_t p = base;

            while (p < len && content[p] != 0)
                p++;
            if (p >= len)
                break;
            /* Длина записи считается ОТ ЕЁ НАЧАЛА и округляется до 8:
             * (62 + расширенные + длина имени + 8) & ~7 (проба K). */
            pos += (62 + ((content[pos + 60] & 0x40) != 0 ? 2 : 0)
                    + (p - base) + 8) & ~(uint64_t)7;
        }
    }
    scan = pos;
    while (scan + 8 <= len) {
        uint64_t size = gc_get_be32(content + scan + 4);

        if (size > len - scan - 8)
            break;
        if (depth == 0 && size >= 20
            && memcmp(content + scan, "link", 4) == 0) {
            char hex[41];
            char name[64];
            char *shared;

            if (sha_bin_to_hex(content + scan + 8, hex) == 1) {
                hex[40] = '\0';
                snprintf(name, sizeof(name), "sharedindex.%s", hex);
                shared = join_path(dir, name);
                gc_index_file(dir, shared, roots, depth + 1);
                free(shared);
            }
        }
        scan += 8 + size;
    }
    free(content);
}


/* ---- паки: снос, распаковка недостижимого, keep ------------------------ */

static int gc_list_has(const struct mg_list *list, const char *text)
{
    size_t i;

    for (i = 0; i < list->count; i++)
        if (strcmp(list->items[i], text) == 0)
            return 1;
    return 0;
}

/* Паки к сносу: все файлы pack-<40 hex>.pack каталога, кроме нового пака и
 * паков с файлом pack-<40 hex>.keep (пробы D11b, H5). В списке — имя пака
 * без расширения. */
static void gc_doomed_packs(const char *pack_dir, const char *keep_hex,
                            struct mg_list *doomed)
{
    DIR *dir = opendir(pack_dir);
    struct dirent *item;

    if (dir == NULL)
        return;
    while ((item = readdir(dir)) != NULL) {
        char base[48];
        char *keep;
        char *pack;
        struct stat st;
        int orphan;

        if ((strlen(item->d_name) != 50
             || strcmp(item->d_name + 45, ".pack") != 0)
            && (strlen(item->d_name) != 49
                || strcmp(item->d_name + 45, ".idx") != 0))
            continue;
        if (strncmp(item->d_name, "pack-", 5) != 0)
            continue;
        memcpy(base, item->d_name, 45);
        base[45] = '\0';
        if (keep_hex != NULL && strcmp(base + 5, keep_hex) == 0)
            continue;
        if (gc_list_has(doomed, base))
            continue;
        keep = xmalloc(strlen(pack_dir) + 64);
        sprintf(keep, "%s/%s.keep", pack_dir, base);
        if (stat(keep, &st) == 0 && S_ISREG(st.st_mode)) {
            free(keep);
            continue;
        }
        free(keep);
        /* .idx без своего .pack — мусор, git его сносит (проба D9);
         * такой базы в списке по .pack не было. */
        pack = xmalloc(strlen(pack_dir) + 64);
        sprintf(pack, "%s/%s.pack", pack_dir, base);
        orphan = stat(pack, &st) != 0 || !S_ISREG(st.st_mode);
        free(pack);
        if (orphan && item->d_name[45] != '.')
            continue;
        mg_list_add(doomed, base);
    }
    closedir(dir);
}

/* Снос пака целиком: сначала .idx, потом .pack, затем .rev и .mtimes —
 * так у читателей не бывает .pack без .idx. skip1/skip2 — hex только что
 * записанных паков (срез 29: паков стало два, главный и cruft): список
 * сносимых собран по каталогу ДО записи, и без пропуска пак, совпавший по
 * содержимому с новым, был бы снят сразу после записи. */
static void gc_delete_packs(const char *pack_dir, const struct mg_list *doomed,
                            const char *skip1, const char *skip2)
{
    static const char *const suffixes[] = {".idx", ".pack", ".rev", ".mtimes"};
    size_t i;
    size_t k;

    for (i = 0; i < doomed->count; i++) {
        if (skip1 != NULL && strcmp(doomed->items[i] + 5, skip1) == 0)
            continue;
        if (skip2 != NULL && strcmp(doomed->items[i] + 5, skip2) == 0)
            continue;
        for (k = 0; k < sizeof(suffixes) / sizeof(suffixes[0]); k++) {
            size_t need = strlen(pack_dir) + strlen(doomed->items[i])
                          + strlen(suffixes[k]) + 2;
            char *path = xmalloc(need);

            sprintf(path, "%s/%s%s", pack_dir, doomed->items[i], suffixes[k]);
            if (unlink(path) != 0 && errno != ENOENT)
                fatal("cannot delete '%s': %s", path, strerror(errno));
            free(path);
        }
    }
}

/* mtime свободного объекта: возраст наследуется от пака, иначе
 * распакованный объект помолодел бы и пережил лишний gc. */
static void gc_set_mtime(const char *hex, time_t when)
{
    char *path = git_object_path(hex);
    struct timeval times[2];

    times[0].tv_sec = when;
    times[0].tv_usec = 0;
    times[1] = times[0];
    (void)utimes(path, times);   /* права или ФС: mtime не критичен */
    free(path);
}

/* Объект лежит свободным файлом. */
static int gc_loose_present(const char *hex)
{
    char *path = git_object_path(hex);
    struct stat st;
    int present = lstat(path, &st) == 0 && S_ISREG(st.st_mode);

    free(path);
    return present;
}

/* Недостижимые объекты сносимых паков: как repack -A у git (проба H1) —
 * объект моложе порога распаковывается в свободный и получает mtime пака, а
 * старше порога исчезает вместе с паком (H3, H4). Объекты паков с .keep не
 * трогаются: такие паки не сносятся. */
static void gc_loosen_packed(struct store *store, struct bundle_objs *objs,
                             const struct mg_list *doomed, int64_t prune_at,
                             uint64_t *loosened)
{
    size_t p;

    git_packs_scan();
    for (p = 0; p < git_packs_count; p++) {
        const char *slash = strrchr(git_packs[p].idx_path, '/');
        char base[48];
        struct stat st;
        uint64_t count;
        uint64_t k;
        time_t when;

        if (slash == NULL)
            continue;
        slash++;
        if (strlen(slash) != 49 || strcmp(slash + 45, ".idx") != 0)
            continue;
        memcpy(base, slash, 45);
        base[45] = '\0';
        if (!gc_list_has(doomed, base))
            continue;
        if (stat(git_packs[p].pack_path, &st) != 0)
            continue;
        when = st.st_mtime;
        if (prune_at != GC_PRUNE_NEVER && (int64_t)when <= prune_at)
            continue;           /* старый пак: недостижимое просто исчезнет */
        count = git_idx_names(&git_packs[p]);
        for (k = 0; k < count; k++) {
            const unsigned char *name = git_packs[p].idx + 8 + 1024 + 20 * k;
            unsigned type = 0;
            unsigned char *body = NULL;
            uint64_t body_len = 0;
            char hex[41];

            if (git_packs[p].idx_len < 8 + 1024 + 20 * (k + 1))
                break;
            if (sha_bin_to_hex(name, hex) != 1)
                break;
            hex[40] = '\0';
            if (fsck_set_has(&objs->set, hex))
                continue;       /* достижимый: он в новом паке */
            if (gc_loose_present(hex))
                continue;       /* свободная копия уже есть */
            if (!bundle_load(store, hex, &type, &body, &body_len))
                continue;
            git_loose_write((int)type, body, body_len, hex);
            free(body);
            gc_set_mtime(hex, when);
            (*loosened)++;
        }
    }
}

/* Объекты паков с .keep в новый пак не переносятся: такие паки не сносятся,
 * объекты в них уже есть, дублировать их незачем. Если паковывать стало
 * нечего, gc печатает Nothing new to pack. — ровно как git с
 * --keep-largest-pack (пробы F2, G8). */
/* Набор объектов .keep-паков нужен и prune-у свободных: их свободные
 * копии тоже лишние. */
static void gc_skip_kept(struct bundle_objs *objs, const char *pack_dir,
                         struct fsck_set *kept)
{
    struct bundle_objs out;
    size_t p;
    size_t i;

    git_packs_scan();
    for (p = 0; p < git_packs_count; p++) {
        const char *slash = strrchr(git_packs[p].idx_path, '/');
        char *keep;
        struct stat st;
        uint64_t count;
        uint64_t k;

        if (slash == NULL || strlen(slash + 1) != 49)
            continue;
        keep = xmalloc(strlen(pack_dir) + 64);
        sprintf(keep, "%s/%.45s.keep", pack_dir, slash + 1);
        if (stat(keep, &st) != 0 || !S_ISREG(st.st_mode)) {
            free(keep);
            continue;
        }
        free(keep);
        count = git_idx_names(&git_packs[p]);
        for (k = 0; k < count; k++) {
            char hex[41];

            if (git_packs[p].idx_len < 8 + 1024 + 20 * (k + 1))
                break;
            if (sha_bin_to_hex(git_packs[p].idx + 8 + 1024 + 20 * k,
                               hex) != 1)
                break;
            hex[40] = '\0';
            fsck_set_add(kept, hex);
        }
    }
    if (kept->count == 0)
        return;
    bundle_objs_begin(&out);
    for (i = 0; i < objs->count; i++)
        if (!fsck_set_has(kept, objs->items[i].hex))
            bundle_objs_add(&out, objs->items[i].hex, objs->items[i].type);
    bundle_objs_free(objs);
    *objs = out;
}


/* ---- cruft-пак: свежее недостижимое с временами (срез 29) ------------- */

/* Список выживших недостижимых объектов вместе с их временем изменения: из
 * него собирается cruft-пак и из него же берутся времена для .mtimes. Время
 * свободного объекта — mtime его файла, время упакованного — запись из
 * .mtimes прежнего cruft-пака, а если её нет — mtime самого пака (так
 * распаковывает недостижимое repack -A, проба H1). */
struct gc_cruft {
    struct fsck_set set;
    char (*hex)[41];
    int64_t *mtime;
    size_t count;
    size_t cap;
};

static void gc_cruft_begin(struct gc_cruft *cruft)
{
    memset(cruft, 0, sizeof(*cruft));
    fsck_set_init(&cruft->set);
}

static void gc_cruft_free(struct gc_cruft *cruft)
{
    free(cruft->hex);
    free(cruft->mtime);
    fsck_set_free(&cruft->set);
    memset(cruft, 0, sizeof(*cruft));
}

/* Объект в списке выживших: повтор не добавляется, первое время и остаётся. */
static void gc_cruft_add(struct gc_cruft *cruft, const char *hex, int64_t when)
{
    if (fsck_set_add(&cruft->set, hex) != 0)
        return;
    if (cruft->count == cruft->cap) {
        cruft->cap = cruft->cap > 0 ? cruft->cap * 2 : 64;
        cruft->hex = xrealloc(cruft->hex,
                              cruft->cap * sizeof(*cruft->hex));
        cruft->mtime = xrealloc(cruft->mtime,
                                cruft->cap * sizeof(*cruft->mtime));
    }
    memcpy(cruft->hex[cruft->count], hex, 41);
    cruft->mtime[cruft->count] = when;
    cruft->count++;
}

/* Времена из .mtimes пака по порядку .idx: 1 — файл прочитан и годен. Формат
 * (проба B): "MTME", версия 1, версия хеша 1, count uint32 big-endian, SHA-1
 * пака, SHA-1 файла. Несходство размера или собственного хеша — файла как
 * будто нет (git в таком случае пишет .mtimes заново). */
static int gc_mtimes_read(const char *path, size_t count, int64_t *out)
{
    uint64_t len = 0;
    unsigned char *data = read_file_if_exists(path, &len);
    unsigned char sha[20];
    size_t i;

    if (data == NULL)
        return 0;
    if (len != 12 + (uint64_t)count * 4 + 40
        || memcmp(data, "MTME", 4) != 0 || gc_get_be32(data + 4) != 1u
        || gc_get_be32(data + 8) != 1u) {
        free(data);
        return 0;
    }
    sha1(data, (uint64_t)(len - 20), sha);
    if (memcmp(sha, data + len - 20, 20) != 0) {
        free(data);
        return 0;
    }
    for (i = 0; i < count; i++)
        out[i] = (int64_t)gc_get_be32(data + 12 + 4 * i);
    free(data);
    return 1;
}

/* Свободные объекты при cruft-режиме: копия упакованного снимается, истёкшее
 * (mtime строго меньше порога) удаляется, выжившее недостижимое идёт в cruft
 * со своим mtime. У git после такого gc свободных не остаётся вовсе
 * (count 0, проба C1). Снос файлов отложен до записи новых паков: иначе
 * между сносом и записью объект не лежал бы нигде. */
static void gc_loose_cruft(struct bundle_objs *objs,
                           const struct fsck_set *kept, int64_t prune_at,
                           struct gc_cruft *cruft, struct mg_list *drop,
                           uint64_t *packed_gone, uint64_t *pruned)
{
    size_t i;

    git_objects_scan();
    for (i = 0; i < git_keys_count; i++) {
        char hex[41];
        char *path;
        struct stat st;

        if (sha_bin_to_hex(git_keys + 20 * i, hex) != 1)
            continue;
        hex[40] = '\0';
        path = git_object_path(hex);
        if (lstat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
            free(path);
            continue;
        }
        free(path);
        if (fsck_set_has(&objs->set, hex)
            || (kept != NULL && fsck_set_has(kept, hex))) {
            mg_list_add(drop, hex);
            (*packed_gone)++;
        } else if (prune_at != GC_PRUNE_NEVER
                   && (int64_t)st.st_mtime <= prune_at) {
            mg_list_add(drop, hex);
            (*pruned)++;
        } else {
            /* Свободная копия снимается и у выжившего: объект теперь лежит в
             * cruft-паке (у git после gc свободных нет вовсе, проба C1). */
            gc_cruft_add(cruft, hex, (int64_t)st.st_mtime);
            mg_list_add(drop, hex);
        }
    }
}

/* Недостижимое в паках при cruft-режиме. Время — из .mtimes этого пака (если
 * он сам был cruft-паком), иначе mtime пака. Истёкшие в новый cruft-пак не
 * попадают: их пак всё равно будет снесён — у git это repack -A с
 * выбрасыванием старых записей (пробы C1, D2). */
static void gc_cruft_packed(struct bundle_objs *objs,
                            const struct fsck_set *kept,
                            const struct mg_list *doomed, int64_t prune_at,
                            struct gc_cruft *cruft)
{
    size_t p;

    git_packs_scan();
    for (p = 0; p < git_packs_count; p++) {
        const char *idx_path = git_packs[p].idx_path;
        const char *slash = strrchr(idx_path, '/');
        char base[48];
        struct stat st;
        uint64_t count;
        uint64_t k;
        int64_t pack_when;
        int64_t *mtimes = NULL;
        char *mtimes_path;

        if (slash == NULL)
            continue;
        slash++;
        if (strlen(slash) != 49 || strcmp(slash + 45, ".idx") != 0)
            continue;
        memcpy(base, slash, 45);
        base[45] = '\0';
        if (!gc_list_has(doomed, base))
            continue;           /* пак с .keep не сносится — его не трогаем */
        if (stat(git_packs[p].pack_path, &st) != 0)
            continue;
        pack_when = (int64_t)st.st_mtime;
        count = git_idx_names(&git_packs[p]);
        mtimes_path = xmalloc(strlen(idx_path) + 8);
        sprintf(mtimes_path, "%.*s.mtimes", (int)(strlen(idx_path) - 4),
                idx_path);
        if (count > 0) {
            mtimes = xmalloc((size_t)count * sizeof(*mtimes));
            if (!gc_mtimes_read(mtimes_path, (size_t)count, mtimes)) {
                free(mtimes);
                mtimes = NULL;
            }
        }
        free(mtimes_path);
        for (k = 0; k < count; k++) {
            char hex[41];
            int64_t when;

            if (git_packs[p].idx_len < 8 + 1024 + 20 * (k + 1))
                break;
            if (sha_bin_to_hex(git_packs[p].idx + 8 + 1024 + 20 * k,
                               hex) != 1)
                break;
            hex[40] = '\0';
            if (fsck_set_has(&objs->set, hex)
                || (kept != NULL && fsck_set_has(kept, hex)))
                continue;
            when = mtimes != NULL ? mtimes[k] : pack_when;
            if (prune_at != GC_PRUNE_NEVER && when <= prune_at)
                continue;       /* истёк: уйдёт вместе с паком */
            gc_cruft_add(cruft, hex, when);
        }
        free(mtimes);
    }
}

/* Снос отложенных свободных файлов (cruft-режим). */
static void gc_loose_drop(const struct mg_list *drop)
{
    size_t i;

    for (i = 0; i < drop->count; i++) {
        char *path = git_object_path(drop->items[i]);

        if (unlink(path) != 0 && errno != ENOENT)
            fatal("cannot delete '%s': %s", path, strerror(errno));
        free(path);
    }
}

/* ---- свободные объекты и info/packs ------------------------------------ */

/* Свободные объекты: упакованные снимаются (копия теперь в новом паке),
 * недостижимые старше порога удаляются, свежие остаются (проба I). */
static void gc_loose_prune(struct bundle_objs *objs,
                           const struct fsck_set *kept, int64_t prune_at,
                           uint64_t *packed_gone, uint64_t *pruned)
{
    size_t i;

    git_objects_scan();
    for (i = 0; i < git_keys_count; i++) {
        char hex[41];
        char *path;
        struct stat st;

        if (sha_bin_to_hex(git_keys + 20 * i, hex) != 1)
            continue;
        hex[40] = '\0';
        path = git_object_path(hex);
        if (lstat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
            free(path);
            continue;
        }
        if (fsck_set_has(&objs->set, hex)
            || (kept != NULL && fsck_set_has(kept, hex))) {
            if (unlink(path) != 0 && errno != ENOENT)
                fatal("cannot delete '%s': %s", path, strerror(errno));
            (*packed_gone)++;
        } else if (prune_at != GC_PRUNE_NEVER
                   && (int64_t)st.st_mtime <= prune_at) {
            if (unlink(path) != 0 && errno != ENOENT)
                fatal("cannot delete '%s': %s", path, strerror(errno));
            (*pruned)++;
        }
        free(path);
    }
}

static int gc_names_cmp(const void *left, const void *right)
{
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}

/* objects/info/packs: строка P <имя>.pack на пак и пустая строка в конце; у
 * пустого репозитория файл — один перевод строки (пробы D10, F7, F8).
 *
 * Порядок строк у git — порядок его собственного списка паков, а не
 * алфавит: главный пак идёт первым, cruft-пак за ним (проба D: главный
 * f75b38, cruft 4f1817 — по алфавиту было бы наоборот). Поэтому first и
 * second (hex только что записанных паков) печатаются в этом порядке, а
 * остальные — по возрастанию имени. Стенд сверяет множество строк (имена
 * паков у нас свои), порядок назван в отчёте среза. */
static void gc_info_packs(const char *objects_root, const char *first,
                          const char *second)
{
    char *pack_dir = join_path(objects_root, "pack");
    char *info_dir = join_path(objects_root, "info");
    DIR *dir = opendir(pack_dir);
    struct bytebuf body;
    struct mg_list names;
    size_t i;

    memset(&body, 0, sizeof(body));
    memset(&names, 0, sizeof(names));
    if (dir != NULL) {
        struct dirent *item;

        while ((item = readdir(dir)) != NULL) {
            char base[48];

            if (strlen(item->d_name) != 50
                || strncmp(item->d_name, "pack-", 5) != 0
                || strcmp(item->d_name + 45, ".pack") != 0)
                continue;
            memcpy(base, item->d_name, 45);
            base[45] = '\0';
            mg_list_add(&names, base);
        }
        closedir(dir);
    }
    if (names.count > 1)
        qsort(names.items, names.count, sizeof(*names.items), gc_names_cmp);
    for (i = 0; i < 2; i++) {
        const char *hex = i == 0 ? first : second;
        char want[48];
        size_t j;

        if (hex == NULL)
            continue;
        snprintf(want, sizeof(want), "pack-%.40s", hex);
        for (j = 0; j < names.count; j++)
            if (strcmp(names.items[j], want) == 0)
                break;
        if (j == names.count)
            continue;
        bytebuf_add(&body, "P ", 2);
        bytebuf_add(&body, names.items[j], strlen(names.items[j]));
        bytebuf_add(&body, ".pack\n", 6);
    }
    for (i = 0; i < names.count; i++) {
        char want[48];

        if (first != NULL) {
            snprintf(want, sizeof(want), "pack-%.40s", first);
            if (strcmp(names.items[i], want) == 0)
                continue;
        }
        if (second != NULL) {
            snprintf(want, sizeof(want), "pack-%.40s", second);
            if (strcmp(names.items[i], want) == 0)
                continue;
        }
        bytebuf_add(&body, "P ", 2);
        bytebuf_add(&body, names.items[i], strlen(names.items[i]));
        bytebuf_add(&body, ".pack\n", 6);
    }
    bytebuf_add(&body, "\n", 1);
    gc_file_write(info_dir, "packs", body.data, body.len);
    free(body.data);
    mg_list_free(&names);
    free(info_dir);
    free(pack_dir);
}

/* Сброс кэшей объектов: после сноса паков и свободных файлов старые
 * отображения и таблицы неверны. pack-refs в конце gc читает объекты
 * заново — без сброса он видел бы снятые файлы и отверг бы живые ссылки. */
static void gc_cache_drop(void)
{
    size_t i;

    for (i = 0; i < git_packs_count; i++) {
        if (git_packs[i].idx != NULL) {
            if (git_packs[i].idx_mapped)
                munmap(git_packs[i].idx, (size_t)git_packs[i].idx_len);
            else
                free(git_packs[i].idx);
        }
        if (git_packs[i].pack != NULL) {
            if (git_packs[i].pack_mapped)
                munmap(git_packs[i].pack, (size_t)git_packs[i].pack_len);
            else
                free(git_packs[i].pack);
        }
        free(git_packs[i].idx_path);
        free(git_packs[i].pack_path);
    }
    free(git_packs);
    git_packs = NULL;
    git_packs_count = 0;
    git_packs_cap = 0;
    git_packs_ready = 0;
    git_packed_objects = 0;
    pack_cache_drop();          /* срез 34: таблицы с кучи — снять целиком */
    memset(git_metas, 0, sizeof(git_metas));
    git_object_cache_reset();
}

static void usage_gc(void)
{
    fputs("usage: " PROGRAM " gc [<options>]\n"
          "\n"
          "    -q, --[no-]quiet      suppress progress reporting\n"
          "    --[no-]prune[=<date>] prune unreferenced objects\n"
          "    --[no-]aggressive     be more thorough (increased runtime)\n"
          "    --[no-]auto           enable auto-gc mode\n"
          "    --[no-]force          force running gc even if there may be "
          "another gc running\n"
          "    --[no-]keep-largest-pack\n"
          "                          repack all other packs except the "
          "largest pack\n"
          "\n", stderr);
}


/* gc целиком. Порядок — как у git: новый пак со всем достижимым, затем
 * pack-refs (пока живы старые паки и свободные файлы: pack-refs проверяет,
 * что объект каждой ссылки существует), затем снос старых паков, свободных
 * копий и мусора. При обрыве посередине репозиторий остаётся целым: объект в
 * двух паках или в паке и свободном файле — не ошибка git. */
/* ------------------------------------------------ reflog expire (срез 28)
 *
 * Долг C-2, вторая половина: gc у git ПЕРЕД пакованием зовёт
 * «git reflog expire --all» (GIT_TRACE, проба C1: pack-refs, reflog expire,
 * repack, prune), а корни достижимости берутся уже из ОСТАВШИХСЯ записей.
 * Правила сняты матрицей возрастов (пробы C3-C5, D, E, H, I):
 *   * запись срезается, если её время МЕНЬШЕ порога «достижимых»
 *     (gc.reflogExpire) ИЛИ если она недостижима и меньше порога
 *     недостижимых (gc.reflogExpireUnreachable) — замерено: 30 суток живы,
 *     31 срезаны при умолчаниях (H1: 27-30 keep, 31+ prune);
 *   * умолчание ПРИ НЕЗАДАННЫХ ключах — 30 суток ОБА (створ H1, E1, E12:
 *     gc без ключей срезает и достижимые, и недостижимые записи старше 30
 *     суток — это НЕ то, что написано в man git-config про 90 суток: у
 *     git 2.53.0 при несозданных ключах действует 30/30, проверено пробами
 *     и расхождение названо в отчёте среза); ключ gc.reflogExpire=N меняет
 *     порог достижимых (H3: 45.days → 40 keep, 46 prune), а если
 *     gc.reflogExpireUnreachable НЕ задан, ОН ЖЕ становится порогом и
 *     недостижимых (E5/E6: с --expire=90.days живы и записи 60 суток);
 *     обратное неверно: один gc.reflogExpireUnreachable порог достижимых не
 *     меняет (E3, E7);
 *   * «never» выключает срез по своему порогу, «now»/«all» срезает всё
 *     (E2, E8, H6); негодное значение — «fatal: failed to parse
 *     '<ключ>' value '<v>'» и 128 (C4);
 *   * файл журнала ПЕРЕПИСЫВАЕТСЯ (остаются выжившие строки в прежнем
 *     порядке); вымели всё — файл остаётся ПУСТЫМ, каталоги logs/ не
 *     удаляются (C5); повторный проход ничего не меняет (D8);
 *   * досягаемость считается по объектам, достижимым от ссылок (у git —
 *     «от текущей вершины ветки»; мини-гит берёт объединение по всем
 *     ссылкам — расхождение названо в отчёте), запись с нулевым new
 *     считается достижимой (её не срезаем раньше времени);
 *   * после среза корни gc — ТОЛЬКО выжившие записи (C7: объект, живший лишь
 *     в журнале, после «reflog expire --expire=now --all» и «gc --prune=now»
 *     удалён; в свежем журнале он переживает gc с умолчаниями).
 */
#define RL_EXPIRE_NEVER INT64_MIN
#define RL_DEFAULT_DAYS 30
#define RL_NEVER_UNREACH_DAYS 90   /* «never» у достижимых: недостижимые — 90 */

/* Порог из ключа конфигурации; негодное значение — текст git (проба C4). */
static int64_t reflog_expiry_cfg(const char *key, int *given)
{
    const char *value = cfg_get(key);
    int64_t parsed = 0;
    char lower[64];
    size_t i;

    *given = 0;
    if (value == NULL)
        return 0;
    *given = 1;
    if (!gc_prune_parse(value, &parsed)) {
        for (i = 0; key[i] != '\0' && i + 1 < sizeof(lower); i++)
            lower[i] = (char)(key[i] >= 'A' && key[i] <= 'Z'
                                  ? key[i] - 'A' + 'a' : key[i]);
        lower[i] = '\0';
        fprintf(stderr, "fatal: failed to parse '%s' value '%s'\n", lower,
                value);
        exit(128);
    }
    if (parsed == GC_PRUNE_NEVER)
        return RL_EXPIRE_NEVER;
    return parsed;
}

/* Порог из опции командной строки: текст отказа у git другой (проба C6:
 * «fatal: invalid timestamp 'bogus' given to '--expire'»). */
static int64_t reflog_expiry_opt(const char *text, const char *option)
{
    int64_t parsed = 0;

    if (!gc_prune_parse(text, &parsed)) {
        fprintf(stderr, "fatal: invalid timestamp '%s' given to '%s'\n",
                text, option);
        exit(128);
    }
    if (parsed == GC_PRUNE_NEVER)
        return RL_EXPIRE_NEVER;
    return parsed;
}

struct reflog_expire {
    int64_t total;
    int64_t unreach;
    const struct fsck_set *reachable;
    struct mg_list *roots;
    int dry_run;
    int verbose;
    size_t pruned;
};

/* Строка журнала: «<old40> <new40> <идентификация> <секунды> <пояс>» и
 * сообщение после табуляции. 1 — разобрана (годны old, new и время). */
static int reflog_parse_line(const unsigned char *line, size_t len,
                             char old_hex[41], char new_hex[41],
                             int64_t *when, const unsigned char **msg,
                             size_t *msg_len)
{
    size_t head = len;
    size_t tok_start[64];
    size_t tok_len[64];
    size_t count = 0;
    size_t i = 0;
    size_t p = 0;
    int64_t value = 0;

    *msg = NULL;
    *msg_len = 0;
    for (i = 0; i < len; i++) {
        if (line[i] == '\t') {
            head = i;
            *msg = line + i + 1;
            *msg_len = len - i - 1;
            break;
        }
    }
    while (p < head && count < 64) {
        size_t start = p;

        while (p < head && line[p] != ' ')
            p++;
        if (p > start) {
            tok_start[count] = start;
            tok_len[count] = p - start;
            count++;
        }
        while (p < head && line[p] == ' ')
            p++;
    }
    /* Нужны old, new, имя/адрес, время и пояс: минимум четыре поля. */
    if (count < 4)
        return 0;
    if (tok_len[0] != 40 || tok_len[1] != 40)
        return 0;
    memcpy(old_hex, line + tok_start[0], 40);
    old_hex[40] = '\0';
    memcpy(new_hex, line + tok_start[1], 40);
    new_hex[40] = '\0';
    if (!git_hex_ok(old_hex, old_hex) || !git_hex_ok(new_hex, new_hex))
        return 0;
    for (i = 0; i < tok_len[count - 2]; i++) {
        if (line[tok_start[count - 2] + i] < '0'
            || line[tok_start[count - 2] + i] > '9')
            return 0;
        if (value > (INT64_MAX - 9) / 10)
            return 0;
        value = value * 10 + (line[tok_start[count - 2] + i] - '0');
    }
    if (tok_len[count - 2] == 0)
        return 0;
    *when = value;
    return 1;
}

/* Срез по порогам: TRUE, если запись уходит. */
static int reflog_entry_expired(const struct reflog_expire *cfg,
                                int64_t when, int reachable)
{
    if (cfg->total != RL_EXPIRE_NEVER && when < cfg->total)
        return 1;
    if (!reachable && cfg->unreach != RL_EXPIRE_NEVER && when < cfg->unreach)
        return 1;
    return 0;
}

/* Один файл журнала: срезать по порогам, ПЕРЕПИСАТЬ (остаются выжившие в
 * прежнем порядке), собрать корни gc из выживших. */
static void reflog_expire_file(struct reflog_expire *cfg, const char *root,
                               const char *path)
{
    uint64_t len = 0;
    unsigned char *content = read_file_if_exists(path, &len);
    struct bytebuf kept;
    uint64_t pos = 0;
    size_t pruned = 0;
    size_t total = 0;

    if (content == NULL)
        return;
    memset(&kept, 0, sizeof(kept));
    while (pos < len) {
        uint64_t line_end = pos;
        char old_hex[41];
        char new_hex[41];
        int64_t when = 0;
        const unsigned char *msg = NULL;
        size_t msg_len = 0;
        int parsed;
        int reachable;
        int expired = 0;

        while (line_end < len && content[line_end] != '\n')
            line_end++;
        parsed = reflog_parse_line(content + pos, (size_t)(line_end - pos),
                                   old_hex, new_hex, &when, &msg, &msg_len);
        if (parsed) {
            total++;
            /* Запись считается НЕДОСТИЖИМОЙ, если недостижим ЛЮБОЙ из её
             * двух объектов (проба R: строка «<U недостижим> -> <C=вершина>»
             * при --expire-unreachable=now срезается, хотя её new — вершина
             * ветки; нулевой old достижимости не мешает). */
            reachable = (hex_is_null(old_hex)
                         || (cfg->reachable != NULL
                             && fsck_set_has(cfg->reachable, old_hex)))
                        && (hex_is_null(new_hex)
                            || (cfg->reachable != NULL
                                && fsck_set_has(cfg->reachable, new_hex)));
            expired = reflog_entry_expired(cfg, when, reachable);
        }
        if (expired) {
            pruned++;
        } else if (!parsed) {
            /* Строка, которую git не разобрал, при ПЕРЕЗАПИСИ журнала
             * теряется (проба T, случай z3: «<old>  <new>  <Имя> <адрес>  ts
             * tz» с двойными пробелами — файл после expire пуст). */
            pruned++;
        } else {
            /* Перезапись нормализует строку: у записи БЕЗ сообщения git
             * ставит табуляцию перед переводом строки (проба T, z1: у
             * нетронутой записи появляется «\t»), а у записи с сообщением
             * оставляет её как есть (z2, z4, z5: двойные пробелы, края и
             * табуляции внутри сообщения сохраняются байт в байт). */
            bytebuf_add(&kept, content + pos, (size_t)(line_end - pos));
            if (msg == NULL)
                bytebuf_add(&kept, "\t", 1);
            bytebuf_add(&kept, "\n", 1);
            if (parsed && cfg->roots != NULL) {
                if (git_object_exists(old_hex))
                    mg_list_add(cfg->roots, old_hex);
                if (git_object_exists(new_hex))
                    mg_list_add(cfg->roots, new_hex);
            }
        }
        if (cfg->verbose && parsed) {
            fputs(expired ? "prune " : "keep ", stdout);
            if (msg != NULL && msg_len > 0)
                fwrite(msg, 1, msg_len, stdout);
            fputc('\n', stdout);
        }
        pos = line_end + 1;
    }
    (void)total;
    cfg->pruned += pruned;
    if (!cfg->dry_run) {
        /* git переписывает КАЖДЫЙ обработанный журнал (даже когда ничего не
         * срезано): проба T — при --expire=never у записи без сообщения
         * появилась табуляция. Пустой файл остаётся ПУСТЫМ файлом, каталоги
         * logs/ не снимаются (проба C5). */
        write_atomic(root, path,
                     kept.len > 0 ? (const void *)kept.data
                                  : (const void *)(const char *)"",
                     kept.len);
    }
    free(kept.data);
    free(content);
}

/* Сравнение имён для qsort: порядок обхода у git — по именам ссылок
 * (HEAD первым, затем refs/… по алфавиту), иначе вывод --verbose не совпал бы
 * с git построчно. */
static int reflog_name_cmp(const void *left, const void *right)
{
    const char *const *a = left;
    const char *const *b = right;

    return strcmp(*a, *b);
}

static void reflog_expire_walk(struct reflog_expire *cfg, const char *root,
                               const char *path)
{
    DIR *dir = opendir(path);
    struct dirent *item;
    char **names = NULL;
    size_t count = 0;
    size_t cap = 0;
    size_t i;

    if (dir == NULL)
        return;
    while ((item = readdir(dir)) != NULL) {
        if (strcmp(item->d_name, ".") == 0 || strcmp(item->d_name, "..") == 0)
            continue;
        if (count == cap) {
            cap = cap > 0 ? cap * 2 : 16;
            names = xrealloc(names, cap * sizeof(*names));
        }
        names[count++] = xstrdup(item->d_name);
    }
    closedir(dir);
    qsort(names, count, sizeof(*names), reflog_name_cmp);
    for (i = 0; i < count; i++) {
        char *child = join_path(path, names[i]);
        struct stat st;

        if (lstat(child, &st) == 0) {
            if (S_ISDIR(st.st_mode))
                reflog_expire_walk(cfg, root, child);
            else if (S_ISREG(st.st_mode))
                reflog_expire_file(cfg, root, child);
        }
        free(child);
        free(names[i]);
    }
    free(names);
}

/* Пороги среза. Правило снято матрицей проб O и P (возрасты 25/35/50/70/95/
 * 200 суток на все сочетания ключей):
 *   * gc.reflogExpire НЕ задан — порог достижимых 30 суток, и он же порог
 *     недостижимых (O1);
 *   * gc.reflogExpire задан — он порог достижимых, и он же (если второй ключ
 *     не задан) порог недостижимых: 45.days → 35 живы, 50 срезаны (O2);
 *     7.days → срезано всё (O15); 200.days → 95 живы, 200 срезаны (O14);
 *   * gc.reflogExpireUnreachable задан — он порог недостижимых, а порог
 *     достижимых остаётся 30 сутками (O6: 45.days → 35 недостижимая жива,
 *     35 достижимая срезана);
 *   * «never» у недостижимых означает «взять порог достижимых» (O11: 45/never
 *     → 50 недостижимая срезана, как при 45/45);
 *   * «never» у достижимых — ОСОБЫЙ случай: недостижимые тогда срезаются по
 *     90 суткам (O4, P: 89/90 живы, 91 срезана), если второй ключ не задан.
 * text != NULL — значение из опции командной строки (у git другой текст
 * отказа), NULL — из ключа конфигурации. */
static void reflog_thresholds(const char *total_text, const char *unreach_text,
                              int64_t *total, int64_t *unreach)
{
    int64_t total_value = 0;
    int64_t unreach_value = 0;
    int64_t dflt = (int64_t)time(NULL) - (int64_t)RL_DEFAULT_DAYS * 86400;
    int total_given = total_text != NULL;
    int unreach_given = unreach_text != NULL;

    if (total_text != NULL)
        total_value = reflog_expiry_opt(total_text, "--expire");
    else
        total_value = reflog_expiry_cfg("gc.reflogExpire", &total_given);
    if (unreach_text != NULL)
        unreach_value = reflog_expiry_opt(unreach_text,
                                          "--expire-unreachable");
    else
        unreach_value = reflog_expiry_cfg("gc.reflogExpireUnreachable",
                                          &unreach_given);
    *total = total_given ? total_value : dflt;
    if (unreach_given && unreach_value != RL_EXPIRE_NEVER) {
        *unreach = unreach_value;
    } else if (*total == RL_EXPIRE_NEVER) {
        /* никогда по достижимым: у недостижимых — 90 суток (проба P) */
        *unreach = (int64_t)time(NULL) - (int64_t)RL_NEVER_UNREACH_DAYS * 86400;
    } else {
        *unreach = *total;
    }
}

/* Тело «reflog expire»: журнал HEAD обрабатывается ПЕРВЫМ, затем refs/… по
 * алфавиту — так у git идёт вывод --verbose (проба: HEAD, затем refs/heads,
 * refs/notes, refs/remotes). У HEAD каталог свой (worktree), у ссылок —
 * общий. */
static void reflog_expire_run(struct reflog_expire *cfg)
{
    const char *root = reflog_logs_root(0);
    const char *head_root_dir = reflog_logs_root(1);
    char *path = join_path(head_root_dir, "logs/HEAD");
    struct stat st;

    if (lstat(path, &st) == 0 && S_ISREG(st.st_mode))
        reflog_expire_file(cfg, head_root_dir, path);
    free(path);
    if (strcmp(root, head_root_dir) != 0) {
        path = join_path(root, "logs/HEAD");
        if (lstat(path, &st) == 0 && S_ISREG(st.st_mode))
            reflog_expire_file(cfg, root, path);
        free(path);
    }
    path = join_path(root, "logs/refs");
    reflog_expire_walk(cfg, root, path);
    free(path);
}

/* minigit reflog expire [--expire=<время>] [--expire-unreachable=<время>]
 *                        [--all [--single-worktree] | <ссылка>...]
 *                        [-n|--dry-run] [--verbose]
 *
 * Подкоманды git reflog, которых нет в gitsignals (show/list/exists/write/
 * delete/drop), отвечают честным отказом 129. */
static int cmd_reflog(int argc, char **argv)
{
    const char *sub = NULL;
    const char *expire_text = NULL;
    const char *unreach_text = NULL;
    const char **refs = xmalloc(sizeof(*refs) * (size_t)(argc > 0 ? argc : 1));
    size_t ref_count = 0;
    size_t i;
    int all = 0;
    int dry_run = 0;
    int verbose = 0;
    int end_opts = 0;
    struct reflog_expire cfg;
    int64_t total = 0;
    int64_t unreach = 0;
    int rc = 0;

    for (i = 0; i < (size_t)argc; i++) {
        const char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            if (strcmp(arg, "-n") == 0 || strcmp(arg, "--dry-run") == 0) {
                dry_run = 1;
                continue;
            }
            if (strcmp(arg, "--no-dry-run") == 0) {
                dry_run = 0;
                continue;
            }
            if (strcmp(arg, "--verbose") == 0) {
                verbose = 1;
                continue;
            }
            if (strcmp(arg, "--no-verbose") == 0) {
                verbose = 0;
                continue;
            }
            if (strcmp(arg, "--all") == 0) {
                all = 1;
                continue;
            }
            if (strcmp(arg, "--single-worktree") == 0)
                continue;       /* worktree у мини-гита один */
            if (strncmp(arg, "--expire-unreachable=", 21) == 0) {
                unreach_text = arg + 21;
                continue;
            }
            if (strncmp(arg, "--expire=", 9) == 0) {
                expire_text = arg + 9;
                continue;
            }
            if (strcmp(arg, "--rewrite") == 0
                || strcmp(arg, "--updateref") == 0
                || strcmp(arg, "--stale-fix") == 0) {
                /* Эти три меняют САМИ строки журнала (правят old у соседней
                 * записи, двигают ссылку, ищут битые коммиты); gitsignals
                 * их не зовёт, а молча их игнорировать — соврать. */
                char what[64];

                snprintf(what, sizeof(what), "option '%s'", arg);
                unsupported(what, "only --expire, --expire-unreachable, "
                            "--all, --single-worktree, --dry-run and "
                            "--verbose are implemented");
            }
            if (strcmp(arg, "--no-rewrite") == 0
                || strcmp(arg, "--no-updateref") == 0
                || strcmp(arg, "--no-stale-fix") == 0
                || strcmp(arg, "--no-all") == 0
                || strcmp(arg, "--no-single-worktree") == 0)
                continue;       /* отрицания ничего не включают */
            unsupported("reflog expire option", "only --expire, "
                        "--expire-unreachable, --all, --dry-run and --verbose "
                        "are implemented");
        }
        if (sub == NULL) {
            sub = arg;
            continue;
        }
        refs[ref_count++] = arg;   /* имена ссылок — в любом месте строки */
    }
    if (sub == NULL || strcmp(sub, "expire") != 0) {
        if (sub == NULL)
            unsupported("reflog", "gitsignals does not read reflogs; only "
                        "'reflog expire' (needed by gc) is implemented");
        unsupported("reflog subcommand", "only 'expire' is implemented");
    }
    if (!all && ref_count == 0)
        return 0;               /* нечего срезать: у git тоже 0 (проба C6) */
    if (all && ref_count > 0) {
        fputs("fatal: --all can't be combined with refs\n", stderr);
        return 128;
    }
    reflog_thresholds(expire_text, unreach_text, &total, &unreach);
    memset(&cfg, 0, sizeof(cfg));
    cfg.total = total;
    cfg.unreach = unreach;
    cfg.dry_run = dry_run;
    cfg.verbose = verbose;
    cfg.roots = NULL;
    {
        /* Достижимость считается так же, как в gc: множество объектов,
         * достижимых от ссылок, HEAD и индекса. У gc это уже собранный
         * objs.set, здесь набор строится отдельно. */
        struct store store;
        struct refset set;
        struct mg_list roots;
        struct bundle_objs reach;
        size_t k;

        memset(&set, 0, sizeof(set));
        memset(&roots, 0, sizeof(roots));
        objects_open(&store, store_dir());
        refs_load(&set, refs_root());
        for (k = 0; k < set.count; k++) {
            if (set.items[k].resolved && git_object_exists(set.items[k].sha))
                mg_list_add(&roots, set.items[k].sha);
        }
        {
            char head[41];

            if (head_target(&set, NULL, refs_root(), head)
                && git_object_exists(head))
                mg_list_add(&roots, head);
        }
        {
            char *index_path = join_path(head_root(git_dir), "index");
            char *index_dir = dir_part(index_path);

            gc_index_file(index_dir, index_path, &roots, 0);
            free(index_dir);
            free(index_path);
        }
        bundle_objs_begin(&reach);
        if (roots.count > 0)
            bundle_collect(&store, &reach, roots.items, roots.count);
        cfg.reachable = &reach.set;
        if (all) {
            reflog_expire_run(&cfg);
        } else {
            goto named_refs;
        }
        bundle_objs_free(&reach);
        mg_list_free(&roots);
        for (k = 0; k < set.count; k++)
            free(set.items[k].name);
        free(set.items);
        store_close(&store);
        free(store.idx_path);
        free(store.bin_path);
        free(store.idx);
        free(store.table);
        free(store.sorted_keys);
        free(refs);
        return 0;
    }
named_refs:
    for (i = 0; i < ref_count; i++) {
        char *path = reflog_path_of(reflog_logs_root(0), refs[i]);
        struct stat st;

        if (lstat(path, &st) != 0) {
            char *alt = xmalloc(strlen(refs[i]) + 16);

            sprintf(alt, "refs/heads/%s", refs[i]);
            free(path);
            path = reflog_path_of(reflog_logs_root(0), alt);
            free(alt);
        }
        if (lstat(path, &st) != 0) {
            /* текст git (проба C6: «error: reflog could not be found» и 255) */
            fprintf(stderr, "error: reflog could not be found: '%s'\n",
                    refs[i]);
            rc = 255;
            free(path);
            continue;
        }
        reflog_expire_file(&cfg, reflog_logs_root(0), path);
        free(path);
    }
    return rc;
}

static int cmd_gc(int argc, char **argv)
{
    int quiet = 0;
    int prune_never = 0;
    int end_opts = 0;
    int cruft_flag = -1;        /* --cruft/--no-cruft; -1 — решает конфигурация */
    int cruft_mode;
    const char *prune_text = NULL;
    int64_t prune_at;
    struct mg_list roots;
    struct mg_list doomed;
    struct mg_list drop;
    struct refset set;
    struct store store;
    struct bundle_objs objs;
    struct fsck_set kept_objects;
    struct gc_pack pack;
    struct gc_pack cruft_pack;
    struct gc_cruft cruft;
    char *pack_dir;
    char *refs_path;
    struct reflog_expire cfg_logged;
    uint64_t packed_gone = 0;
    uint64_t pruned = 0;
    uint64_t loosened = 0;
    size_t idx;
    int i;

    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && (strcmp(arg, "-q") == 0
                          || strcmp(arg, "--quiet") == 0)) {
            quiet = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--no-quiet") == 0) {
            quiet = 0;
            continue;
        }
        if (!end_opts && strncmp(arg, "--prune=", 8) == 0) {
            prune_never = 0;
            prune_text = arg + 8;
            continue;
        }
        if (!end_opts && strcmp(arg, "--prune") == 0) {
            prune_never = 0;
            prune_text = NULL;
            continue;
        }
        if (!end_opts && strcmp(arg, "--no-prune") == 0) {
            prune_never = 1;
            continue;
        }
        /* Срез 29: --cruft/--no-cruft перекрывают ключ gc.cruftPacks так же,
         * как у git (умолчание git 2.53 — cruft-паки ВКЛЮЧЕНЫ). */
        if (!end_opts && strcmp(arg, "--cruft") == 0) {
            cruft_flag = 1;
            continue;
        }
        if (!end_opts && strcmp(arg, "--no-cruft") == 0) {
            cruft_flag = 0;
            continue;
        }
        /* Флаги, принятые без изменения поведения: у мини-гита один главный
         * пак, автопорогов и разделения cruft-пака по размеру нет (названо в
         * отчёте среза). */
        if (!end_opts && (strcmp(arg, "--aggressive") == 0
                          || strcmp(arg, "--no-aggressive") == 0
                          || strcmp(arg, "--auto") == 0
                          || strcmp(arg, "--no-auto") == 0
                          || strcmp(arg, "--force") == 0
                          || strcmp(arg, "--no-force") == 0
                          || strcmp(arg, "--keep-largest-pack") == 0
                          || strcmp(arg, "--no-keep-largest-pack") == 0))
            continue;
        if (!end_opts && strcmp(arg, "--detach") == 0)
            unsupported("gc --detach", "gc runs in the foreground only");
        if (!end_opts && (strcmp(arg, "--expire-to") == 0
                          || strncmp(arg, "--expire-to=", 12) == 0))
            unsupported("gc --expire-to",
                        "pruned objects are not written to a separate pack");
        if (!end_opts && (strcmp(arg, "--max-cruft-size") == 0
                          || strncmp(arg, "--max-cruft-size=", 17) == 0))
            unsupported("gc --max-cruft-size",
                        "the cruft pack is not split by size");
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "error: unknown option \x60%s'\n",
                    skip_dashes(arg));
            usage_gc();
            return 129;
        }
        usage_gc();             /* лишний аргумент: у git usage и 129 */
        return 129;
    }
    /* Вне репозитория — текст и код git (проба F3). */
    if (backend != BACKEND_GIT && !mg_have_repository()) {
        fputs("fatal: not a git repository (or any parent up to mount "
              "point /)\n"
              "Stopping at filesystem boundary "
              "(GIT_DISCOVERY_ACROSS_FILESYSTEM not set).\n", stderr);
        return 128;
    }
    /* Своё хранилище (objects.idx/objects.bin) паков не знает, а собрать
     * там мусор значит переписать файлы — gitsignals на нём gc не зовёт. */
    if (backend != BACKEND_GIT)
        unsupported("gc", "the own storage (objects.idx/objects.bin) keeps "
                          "no packs and is compacted by rewriting");
    if (prune_never)
        prune_at = GC_PRUNE_NEVER;
    else if (prune_text == NULL) {
        /* Срез 71: без --prune порог берётся из gc.pruneExpire (слой файлов
         * или -c), умолчание — 2.weeks.ago (пробы 24, 44, 45). */
        const char *configured = cfg_get("gc.pruneExpire");

        if (configured != NULL) {
            if (!gc_prune_parse(configured, &prune_at)) {
                fprintf(stderr,
                        "fatal: failed to parse prune expiry value %s\n",
                        configured);
                return 128;
            }
        } else {
            prune_at = (int64_t)time(NULL)
                       - (int64_t)GC_DEFAULT_PRUNE_DAYS * 86400;
        }
    } else if (!gc_prune_parse(prune_text, &prune_at)) {
        fprintf(stderr, "fatal: failed to parse prune expiry value %s\n",
                prune_text);
        return 128;
    }
    memset(&roots, 0, sizeof(roots));
    memset(&set, 0, sizeof(set));
    refs_path = join_path(refs_root(), "refs");
    if (gc_refs_check(refs_path, "refs")) {
        free(refs_path);
        return 128;
    }
    free(refs_path);
    refs_load(&set, refs_root());
    for (idx = 0; idx < set.count; idx++) {
        struct ref_entry *entry = &set.items[idx];

        if (!entry->resolved)
            continue;           /* висячий символический: объекта нет */
        if (!git_object_exists(entry->sha)) {
            fprintf(stderr, "error: %s does not point to a valid object!\n",
                    entry->name);
            fprintf(stderr, "fatal: bad object %s\n", entry->name);
            fputs("fatal: failed to run repack\n", stderr);
            return 128;
        }
        mg_list_add(&roots, entry->sha);
    }
    {
        char head[41];

        if (head_target(&set, NULL, refs_root(), head)
            && git_object_exists(head))
            mg_list_add(&roots, head);
    }
    {
        char *index_path = join_path(head_root(git_dir), "index");
        char *index_dir = dir_part(index_path);

        gc_index_file(index_dir, index_path, &roots, 0);
        free(index_dir);
        free(index_path);
    }
    objects_open(&store, store_dir());
    bundle_objs_begin(&objs);
    if (roots.count > 0)
        bundle_collect(&store, &objs, roots.items, roots.count);
    /* Срез 28: reflog expire ДО сбора корней из журналов (у git он стоит
     * между pack-refs и repack — проба C1). Пороги из
     * gc.reflogExpire/gc.reflogExpireUnreachable, достижимость — по
     * множеству объектов, собранных от ссылок (objs.set). Корни из журналов
     * берутся уже ПОСЛЕ среза (C7: объект, живший лишь в срезанной записи,
     * уходит из репозитория). */
    {
        struct mg_list logged;
        struct reflog_expire rcfg;

        memset(&cfg_logged, 0, sizeof(cfg_logged));
        memset(&logged, 0, sizeof(logged));
        memset(&rcfg, 0, sizeof(rcfg));
        reflog_thresholds(NULL, NULL, &rcfg.total, &rcfg.unreach);
        rcfg.reachable = &objs.set;
        rcfg.roots = &logged;
        rcfg.dry_run = 0;
        rcfg.verbose = 0;
        reflog_expire_run(&rcfg);
        if (logged.count > 0)
            bundle_collect(&store, &objs, logged.items, logged.count);
        mg_list_free(&logged);
    }
    pack_dir = join_path(git_objects_root(), "pack");
    /* Объекты паков с .keep в новый пак не переносятся: их паки не сносятся,
     * а дубликат в двух паках сбил бы count-objects. */
    fsck_set_init(&kept_objects);
    gc_skip_kept(&objs, pack_dir, &kept_objects);
    /* Срез 29: cruft-паки. У git 2.53 они включены по умолчанию
     * (gc.cruftPacks=true): свежее недостижимое уезжает во ВТОРОЙ пак с
     * файлом .mtimes. --cruft/--no-cruft перекрывают ключ, ключ —
     * поведение среза 28 (недостижимое остаётся свободным). */
    cruft_mode = 1;
    if (cruft_flag >= 0) {
        cruft_mode = cruft_flag;
    } else {
        const char *configured = cfg_get("gc.cruftPacks");

        if (configured != NULL) {
            int flag = 0;

            if (cfg_bool_value(configured, &flag))
                cruft_mode = flag;
        }
    }
    memset(&pack, 0, sizeof(pack));
    memset(&cruft_pack, 0, sizeof(cruft_pack));
    memset(&doomed, 0, sizeof(doomed));
    memset(&drop, 0, sizeof(drop));
    gc_cruft_begin(&cruft);
    /* Список сносимых паков собирается ДО записи новых: паки с .keep не
     * сносятся, а их объекты не трогаются (пробы D11b, H5). */
    gc_doomed_packs(pack_dir, NULL, &doomed);
    if (cruft_mode) {
        gc_loose_cruft(&objs, &kept_objects, prune_at, &cruft, &drop,
                       &packed_gone, &pruned);
        gc_cruft_packed(&objs, &kept_objects, &doomed, prune_at, &cruft);
    }
    if (objs.count > 0) {
        gc_pack_build(&store, &objs, NULL, &pack);
    } else if (!quiet) {
        fputs("Nothing new to pack.\n", stdout);
    }
    if (cruft.count > 0) {
        struct bundle_objs survivors;
        size_t s;

        bundle_objs_begin(&survivors);
        for (s = 0; s < cruft.count; s++)
            bundle_objs_add(&survivors, cruft.hex[s], 0);
        gc_pack_build(&store, &survivors, cruft.mtime, &cruft_pack);
        cruft_pack.cruft = 1;
        bundle_objs_free(&survivors);
    }
    /* Запись паков — ДО сноса старых: обрыв посередине не теряет объектов. */
    if (pack.count > 0)
        gc_write_pack(git_objects_root(), &pack);
    if (cruft_pack.count > 0)
        gc_write_pack(git_objects_root(), &cruft_pack);
    if (cruft_mode) {
        gc_loose_drop(&drop);
        gc_delete_packs(pack_dir, &doomed,
                        pack.count > 0 ? pack.hex : NULL,
                        cruft_pack.count > 0 ? cruft_pack.hex : NULL);
    } else {
        /* Прежний режим (gc.cruftPacks=false): недостижимое распаковывается в
         * свободные при свежем паке и исчезает вместе со старым, свободные
         * копии упакованного снимаются. gc_loose_prune зовётся и когда
         * упаковывать нечего (пустой репозиторий): истёкший мусор уходит. */
        if (objs.count > 0) {
            gc_loosen_packed(&store, &objs, &doomed, prune_at, &loosened);
            gc_delete_packs(pack_dir, &doomed, pack.hex, NULL);
        }
        gc_loose_prune(&objs, &kept_objects, prune_at, &packed_gone,
                       &pruned);
    }
    fsck_set_free(&kept_objects);
    gc_info_packs(git_objects_root(), pack.count > 0 ? pack.hex : NULL,
                  cruft_pack.count > 0 ? cruft_pack.hex : NULL);
    gc_cache_drop();
    {
        char *refs_args[1];

        refs_args[0] = (char *)"--all";
        (void)cmd_pack_refs(1, refs_args);
    }
    (void)packed_gone;
    (void)pruned;
    (void)loosened;
    mg_list_free(&roots);
    mg_list_free(&doomed);
    mg_list_free(&drop);
    gc_cruft_free(&cruft);
    bundle_objs_free(&objs);
    free(pack.buf);
    free(pack.items);
    free(cruft_pack.buf);
    free(cruft_pack.items);
    free(pack_dir);
    store_close(&store);
    free(store.idx_path);
    free(store.bin_path);
    free(store.idx);
    free(store.table);
    return 0;
}


/* bundle unbundle <файл> [<ссылка>...] — разобрать ПАК бандла и положить ВСЕ
 * его объекты в свой репозиторий, затем напечатать шапку (пробы W1, W2: фильтр
 * на импорт не влияет — объектов ставится столько же, печатается меньше).
 * Вне репозитория — «fatal: Need a repository to unbundle.» и 128 (W3);
 * файла нет или это не бандл — 1 (W4, W5); нет аргумента — 129 (W7). */
static int cmd_bundle_unbundle(int argc, char **argv)
{
    struct bundle_line *refs = NULL;
    struct bundle_line *pre = NULL;
    size_t ref_count = 0;
    size_t pre_count = 0;
    char **names = NULL;
    int name_count = 0;
    const char *file = NULL;
    int end_opts = 0;
    int i;
    int rc;
    struct peer peer;
    struct store store;

    names = xmalloc(sizeof(char *) * (size_t)(argc > 0 ? argc : 1));
    for (i = 0; i < argc; i++) {
        const char *arg = argv[i];

        if (!end_opts && strcmp(arg, "--") == 0) {
            end_opts = 1;
            continue;
        }
        if (!end_opts && (strcmp(arg, "--progress") == 0
                          || strcmp(arg, "--no-progress") == 0))
            continue;   /* прогресс-метр мини-гит не печатает (отчёт среза) */
        if (!end_opts && strcmp(arg, "-h") == 0) {
            usage_bundle_unbundle(stdout);
            free(names);
            return 129;
        }
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            unknown_flag(arg);
            usage_bundle_unbundle(stderr);
            free(names);
            return 129;
        }
        if (file == NULL) {
            file = arg;
            continue;
        }
        names[name_count++] = (char *)arg;
    }
    if (file == NULL) {
        fputs("fatal: need a <file> argument\n\n", stderr);
        usage_bundle_unbundle(stderr);
        free(names);
        return 129;
    }
    if (backend != BACKEND_GIT && !mg_have_repository()) {
        fputs("fatal: Need a repository to unbundle.\n", stderr);
        free(names);
        return 128;
    }
    rc = bundle_header_lines(file, &refs, &ref_count, &pre, &pre_count);
    if (rc != 0) {
        free(names);
        return rc;
    }
    store_open_writable(&store, store_dir());
    peer_begin(&peer, file, 0);
    peer_bundle_decode(&peer);
    {
        size_t j;

        for (j = 0; j < peer.entry_count; j++) {
            struct transport_entry *entry = &peer.entries[j];

            if (!entry->resolved)
                continue;
            object_write(&store, (int)entry->type, entry->body,
                         entry->body_len, entry->hex);
        }
        for (j = 0; j < ref_count; j++)
            if (refs[j].name != NULL
                && bundle_name_wanted(refs[j].name, names, name_count))
                printf("%s %s\n", refs[j].sha, refs[j].name);
    }
    peer_free(&peer);
    store_close(&store);
    bundle_lines_free(refs, ref_count);
    bundle_lines_free(pre, pre_count);
    free(names);
    return 0;
}

int main(int argc, char **argv)
{
    const char *command;
    int i = 1;

    /* Глобальные опции идут ДО команды: «-C <путь>» — это chdir, поэтому
     * несколько -C применяются последовательно, а относительный путь считается
     * от результата предыдущего (пробы build/minigit8_probe_a.log, A4b-A4g);
     * форма отказа — дословно git: несуществующий путь и файл вместо каталога
     * — 128 «cannot change to», -C без аргумента — 129 (A2, A3, A5g).
     *
     * Срез 35 добавил вторую глобальную опцию — «-c <имя>=<значение>»:
     * повторяема, побеждает последнее значение, порядок с -C не важен
     * (пробы build/minigit-24_probe_c.log, P19, Z9), «-c» без значения —
     * «-c expects a configuration string» и 129 (Z2), слипшаяся форма
     * «-cимя=значение» у git — «unknown option» и 129 (Z1). */
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        if (strcmp(argv[i], "-C") == 0) {
            if (i + 1 >= argc) {
                fputs("no directory given for '-C' option\n", stderr);
                usage_main();
                return 129;
            }
            option_dir_given = 1;
            /* Пустая строка у git — no-op: каталог не меняется (проба C3). */
            if (argv[i + 1][0] != '\0' && chdir(argv[i + 1]) != 0)
                fatal("cannot change to '%s': %s", argv[i + 1],
                      strerror(errno));
            i += 2;
            continue;
        }
        if (strcmp(argv[i], "-c") == 0) {
            if (i + 1 >= argc) {
                fputs("-c expects a configuration string\n", stderr);
                usage_main();
                return 129;
            }
            cfg_override_add(argv[i + 1]);
            i += 2;
            continue;
        }
        fprintf(stderr, "unknown option: %s\n", argv[i]);
        usage_main();
        return 129;
    }
    if (i >= argc) {
        usage_main();
        return 129;
    }
    command = argv[i];
    argc = argc - i - 1;
    argv = argv + i + 1;
    /* Бэкенд определяется один раз до команды: от него зависит, откуда
     * читаются ссылки и что команде доступно (срез 20). */
    repo_detect(store_dir());
    /* Срез 71: файлы конфигурации читаются ДЛЯ КАЖДОЙ команды и ДО её
     * работы, как у git: битый файл — отказ 128 с текстом git ещё до дела
     * (пробы 20, 21, 33). init — исключение: он читает config ЦЕЛЕВОГО
     * каталога, а не текущего (проба 40), поэтому грузится в cmd_init. */
    if (strcmp(command, "init") != 0)
        cfg_prepare();
    if (strcmp(command, "init") == 0)
        return cmd_init(argc, argv);
    if (strcmp(command, "hash-object") == 0)
        return cmd_hash_object(argc, argv);
    if (strcmp(command, "cat-file") == 0)
        return cmd_cat_file(argc, argv);
    if (strcmp(command, "check-ref-format") == 0)
        return cmd_check_ref_format(argc, argv);
    if (strcmp(command, "rev-parse") == 0)
        return cmd_rev_parse(argc, argv);
    if (strcmp(command, "for-each-ref") == 0)
        return cmd_for_each_ref(argc, argv);
    if (strcmp(command, "rev-list") == 0)
        return cmd_rev_list(argc, argv);
    if (strcmp(command, "log") == 0)
        return cmd_log(argc, argv);
    if (strcmp(command, "merge-base") == 0)
        return cmd_merge_base(argc, argv);
    if (strcmp(command, "show") == 0)
        return cmd_show(argc, argv);
    if (strcmp(command, "ls-tree") == 0)
        return cmd_ls_tree(argc, argv);
    if (strcmp(command, "mktree") == 0)
        return cmd_mktree(argc, argv);
    if (strcmp(command, "commit-tree") == 0)
        return cmd_commit_tree(argc, argv);
    if (strcmp(command, "update-ref") == 0)
        return cmd_update_ref(argc, argv);
    if (strcmp(command, "pack-refs") == 0)
        return cmd_pack_refs(argc, argv);
    if (strcmp(command, "fast-import") == 0)
        return cmd_fast_import(argc, argv);
    if (strcmp(command, "count-objects") == 0)
        return cmd_count_objects(argc, argv);
    if (strcmp(command, "fsck") == 0)
        return cmd_fsck(argc, argv);
    if (strcmp(command, "remote") == 0)
        return cmd_remote(argc, argv);
    if (strcmp(command, "bundle") == 0)
        return cmd_bundle(argc, argv);
    if (strcmp(command, "fetch") == 0)
        return cmd_fetch(argc, argv);
    if (strcmp(command, "push") == 0)
        return cmd_push(argc, argv);
    if (strcmp(command, "gc") == 0)
        return cmd_gc(argc, argv);
    if (strcmp(command, "reflog") == 0)
        return cmd_reflog(argc, argv);
    fprintf(stderr, PROGRAM ": unknown command '%s'\n", command);
    usage_main();
    return 129;
}
