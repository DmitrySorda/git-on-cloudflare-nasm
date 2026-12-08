/* minigit — мини-git на C поверх ассемблерного ядра git-on-cloudflare-nasm.
 *
 * Семь команд над хранилищем формата сервера (objects.idx + objects.bin,
 * а не .git):
 *   minigit init <каталог>                            — пустое хранилище;
 *   minigit hash-object [-t <тип>] [-w] <файл>...     — SHA-1 объекта git;
 *   minigit cat-file (-t|-s|-p|--batch) <объект>...   — чтение объекта;
 *   minigit check-ref-format <имя>                    — проверка имени ссылки;
 *   minigit rev-parse [--verify] [-q] <ревизия>...    — разрешение в 40 hex;
 *   minigit for-each-ref [--format/--count/--points-at/--sort] — перечисление;
 *   minigit rev-list [--count] [--parents] [-n] <коммит>... — обход истории.
 *
 * Ссылки читаются из раскладки сервера: свободные файлы refs/…, packed-refs
 * и сводный refs.list, HEAD — символическая ссылка. Обход истории идёт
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
#define _FILE_OFFSET_BITS 64

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "kernel.h"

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
    fputs("usage: " PROGRAM " hash-object [-t <type>] [-w] [--] <file>...\n",
          stderr);
}

static void usage_cat_file(void)
{
    fputs("usage: " PROGRAM " cat-file (-t | -s | -p | --batch) <object>\n",
          stderr);
}

static void usage_init(void)
{
    fputs("usage: " PROGRAM " init <directory>\n", stderr);
}

static void usage_main(void)
{
    fputs("usage: " PROGRAM " <command> [<args>]\n"
          "\n"
          "commands:\n"
          "   init              Create an empty object store\n"
          "   hash-object       Compute object ID\n"
          "   cat-file          Provide content of repository objects\n"
          "   check-ref-format  Check a reference name\n"
          "   rev-parse         Pick out and massage parameters\n"
          "   for-each-ref      Output information on each ref\n"
          "   rev-list          List commit objects in reverse chronological order\n", stderr);
}

/* Имя незнакомого флага без ведущих дефисов — как печатает git. */
static const char *skip_dashes(const char *arg)
{
    while (*arg == '-')
        arg++;
    return arg;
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

/* Каталог хранилища: MINIGIT_DIR или текущий. */
static const char *store_dir(void)
{
    const char *dir = getenv("MINIGIT_DIR");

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

/* minigit init <каталог> */
static int cmd_init(int argc, char **argv)
{
    struct stat st;
    const char *dir;
    char *idx_path;
    char *bin_path;
    char *head_path;
    char *refs_path;
    char *list_path;

    if (argc != 1) {
        usage_init();
        return 129;
    }
    dir = argv[0];
    if (dir[0] == '\0') {
        usage_init();
        return 129;
    }
    idx_path = join_path(dir, "objects.idx");
    bin_path = join_path(dir, "objects.bin");
    head_path = join_path(dir, "HEAD");
    refs_path = join_path(dir, "refs");
    list_path = join_path(dir, "refs.list");

    /* Чужое непустое хранилище не трогаем: отказ до любых mkdir/write. */
    if (stat(idx_path, &st) == 0) {
        if (st.st_size > 0) {
            fprintf(stderr, "fatal: '%s' already exists and is not empty\n",
                    idx_path);
            return 1;
        }
    } else if (errno != ENOENT) {
        /* stat не смог: путь нечитаем — это тоже отказ, но код 1. */
        fprintf(stderr, "fatal: cannot stat '%s': %s\n", idx_path,
                strerror(errno));
        return 1;
    }

    mkdir_p(dir);
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
        fprintf(stderr, "fatal: '%s' is not a directory\n", dir);
        return 1;
    }
    create_empty(idx_path);
    create_empty(bin_path);
    create_with(head_path, "ref: refs/heads/main\n",
                sizeof("ref: refs/heads/main\n") - 1);
    if (mkdir(refs_path, 0777) != 0 && errno != EEXIST)
        fatal("cannot create directory '%s': %s", refs_path, strerror(errno));
    create_empty(list_path);
    printf("Initialized empty " PROGRAM " repository in %s/\n", dir);
    return 0;
}

/* minigit hash-object [-t <тип>] [-w] [--] <файл>... */
static int cmd_hash_object(int argc, char **argv)
{
    const char *type_arg = "blob";
    int type;
    int write = 0;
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
        if (!end_opts && arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "error: unknown option `%s'\n",
                    skip_dashes(arg));
            usage_hash_object();
            return 129;
        }
        files[nfiles++] = arg;
    }

    if (nfiles == 0) {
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
        store_open(&store, store_dir(), 1);
        store_ready = 1;
    }
    for (i = 0; i < nfiles; i++) {
        unsigned char *body;
        uint64_t len = 0;
        unsigned char digest[20];
        char hex[41];
        object_sha_request sha;

        body = read_path(files[i], &len);
        if (body == NULL)
            fatal("could not open '%s' for reading: %s", files[i],
                  strerror(errno));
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
        if (write) {
            struct kernel_idx_entry entry;

            store_lookup(&store, hex, &entry);
            if (entry.found == 0) {
                char line[LINE_BUF];
                odb_put_request put;

                put.type = (uint64_t)type;
                put.body = (uint64_t)(uintptr_t)body;
                put.len = len;
                put.cb_bin = (uint64_t)(uintptr_t)write_callback;
                put.ctx = (uint64_t)(uintptr_t)&store;
                put.cb_idx = (uint64_t)(uintptr_t)idx_callback;
                put.line = (uint64_t)(uintptr_t)line;
                put.bin_len = 0;   /* смещение решает callback bin */
                if (odb_put(&put) != 1)
                    fatal("cannot write object %s", hex);
                store_reload_index(&store);
            }
        }
        free(body);
    }
    if (store_ready) {
        close(store.idx_fd);
        close(store.bin_fd);
    }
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

static void cat_one(struct store *store, const char *name, int action,
                    unsigned char **buf, size_t *cap)
{
    char hex[41];
    struct kernel_idx_entry entry;
    uint64_t len;

    if (!normalize_hex(name, hex)) {
        fprintf(stderr, "fatal: Not a valid object name %s\n", name);
        exit(128);
    }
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
    case 'p':
        len = store_body(store, hex, entry.size, buf, cap);
        if (entry.type == OBJ_TREE) {
            print_tree(*buf, len);
        } else if (fwrite(*buf, 1, (size_t)len, stdout) != (size_t)len) {
            fatal("write error: %s", strerror(errno));
        }
        break;
    }
}

/* minigit cat-file --batch: <sha> <тип> <размер>, тело, перевод строки. */
static void cat_batch(struct store *store, unsigned char **buf, size_t *cap)
{
    char *line = NULL;
    size_t line_cap = 0;
    ssize_t got;

    while ((got = getline(&line, &line_cap, stdin)) != -1) {
        size_t len = (size_t)got;
        char hex[41];
        struct kernel_idx_entry entry;
        uint64_t body_len;

        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        if (!normalize_hex(line, hex)) {
            printf("%s missing\n", line);
            continue;
        }
        store_lookup(store, hex, &entry);
        if (entry.found != 1) {
            printf("%s missing\n", line);
            continue;
        }
        body_len = store_body(store, hex, entry.size, buf, cap);
        printf("%s %s %" PRIu64 "\n", hex, type_name(entry.type), entry.size);
        if (fwrite(*buf, 1, (size_t)body_len, stdout) != (size_t)body_len)
            fatal("write error: %s", strerror(errno));
        fputc('\n', stdout);
    }
    free(line);
}

/* minigit cat-file (-t|-s|-p|--batch) <объект>... */
static int cmd_cat_file(int argc, char **argv)
{
    int action = 0;
    const char *action_arg = NULL;
    int end_opts = 0;
    int i;
    int nobj = 0;
    char **objects = xmalloc(sizeof(char *) * (size_t)(argc > 0 ? argc : 1));
    struct store store;
    unsigned char *buf = NULL;
    size_t cap = 0;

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
            else if (strcmp(arg, "--batch") == 0)
                want = 'b';
            else {
                fprintf(stderr, "error: unknown option `%s'\n",
                        skip_dashes(arg));
                usage_cat_file();
                return 129;
            }
            if (action != 0) {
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
        usage_cat_file();
        return 129;
    }
    if (action == 'b') {
        if (nobj != 0) {
            usage_cat_file();
            return 129;
        }
    } else if (nobj == 0) {
        fprintf(stderr, "fatal: <object> required with '%s'\n", action_arg);
        return 129;
    }

    store_open(&store, store_dir(), 0);
    if (action == 'b') {
        cat_batch(&store, &buf, &cap);
    } else {
        for (i = 0; i < nobj; i++)
            cat_one(&store, objects[i], action, &buf, &cap);
    }
    if (fflush(stdout) != 0)
        fatal("write error: %s", strerror(errno));
    free(buf);
    close(store.idx_fd);
    close(store.bin_fd);
    return 0;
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
    unsigned type;              /* тип объекта в objects.idx, 0 — объекта нет */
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
        entry->sym = NULL;
        entry->sha[0] = '\0';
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
                               2);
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
    refs_load_packed(set, dir);
    refs_load_list(set, dir);
    for (i = 0; i < set->count; i++)
        ref_resolve(set, &set->items[i], 0);
    qsort(set->items, set->count, sizeof(*set->items), ref_name_cmp);
    refset_reindex(set);   /* порядок изменился: номера в индексе устарели */
    return set->count;
}

/* Цель HEAD: 1 — 40 hex в out; 0 — HEAD нет или он не разрешается (unborn). */
static int head_target(struct refset *set, const char *dir, char out[41])
{
    char *path = join_path(dir, "HEAD");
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
        struct ref_entry *entry = refset_find(set, target, target_len);

        entry = ref_resolve(set, entry, 0);
        if (entry != NULL && entry->resolved) {
            memcpy(out, entry->sha, sizeof(entry->sha));
            found = 1;
        }
    }
    free(content);
    return found;
}

/* Поиск ссылки по имени: сначала само имя, затем правила git
 * (ref_rev_parse_rules): refs/, refs/tags/, refs/heads/, refs/remotes/ и
 * refs/remotes/<имя>/HEAD. «HEAD» — файл HEAD хранилища. */
static int lookup_ref(struct refset *set, const char *dir, const char *name,
                      size_t name_len, char out[41])
{
    struct ref_entry *entry;

    if (name_len == 4 && memcmp(name, "HEAD", 4) == 0)
        return head_target(set, dir, out);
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
 * (odb_resolve_deref): 1 — in out 40 hex итогового объекта, *type — его тип;
 * 0 — объекта нет; отрицательное — код ядра (-1 данные, -2 предел шагов,
 * -3 отказ чтения). Тип в RDX C не видит, поэтому тип берётся из objects.idx
 * по итоговому SHA. Буфер тела тега растёт, пока ядро не скажет «не влезло». */
static long resolve_deref(struct store *store, const char *hex, char out[41],
                          unsigned *type, unsigned char **buf, size_t *cap)
{
    odb_resolve_deref_request request;
    struct kernel_idx_entry entry;
    unsigned char sha[20];
    uint64_t tried = (uint64_t)*cap;
    long got;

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
        got = odb_resolve_deref(&request);
        if (got != -1 || tried >= (4u << 20))
            break;
        tried = tried == 0 ? 4096 : tried * 4;
        *buf = xrealloc(*buf, (size_t)tried);
        *cap = (size_t)tried;
    }
    if (got != 1)
        return got;
    out[40] = '\0';
    if (sha_bin_to_hex(sha, out) != 1)
        return -1;
    store_lookup(store, out, &entry);
    if (entry.found != 1)
        return 0;
    *type = (unsigned)entry.type;
    return 1;
}

/* «<rev>^{tree}»: разыменовать цепочку тегов ядром и взять дерево итогового
 * объекта — у коммита строку tree (commit_tree_sha), у дерева сам объект. */
static int peel_to_tree(struct store *store, char hex[41])
{
    unsigned char *body = NULL;
    size_t cap = 0;
    unsigned char bin[20];
    unsigned type = 0;
    long got;

    got = resolve_deref(store, hex, hex, &type, &body, &cap);
    if (got != 1) {
        free(body);
        return 0;
    }
    if (type == OBJ_TREE) {
        free(body);
        return 1;
    }
    if (type != OBJ_COMMIT) {
        char what[64];

        snprintf(what, sizeof(what), "<rev>^{tree} for %s objects",
                 type_name(type));
        unsupported(what, "git peels the tag chain to a blob and rejects it "
                          "(\"expected tree type, but the object dereferences "
                          "to blob type\"); only commits and trees have a tree");
    }
    {
        struct kernel_idx_entry entry;
        unsigned char *commit_body = NULL;
        size_t commit_cap = 0;
        uint64_t len;

        store_lookup(store, hex, &entry);
        if (entry.found != 1) {
            free(body);
            return 0;
        }
        len = store_body(store, hex, entry.size, &commit_body, &commit_cap);
        if (commit_tree_sha(commit_body, len, bin) != 1) {
            free(commit_body);
            free(body);
            return 0;
        }
        free(commit_body);
    }
    free(body);
    hex[40] = '\0';
    if (sha_bin_to_hex(bin, hex) != 1)
        return 0;
    return 1;
}

/* «Короткий SHA неоднозначен» — факт, который resolve_rev сообщает
 * вызывающему: диагностику печатает он, потому что у rev-parse с --verify и
 * без него разные строки до fatal, а с -q первая строка не печатается. */
static int prefix_ambiguous;

/* Первая строка диагностики git 2.53.0:
 *   error: short object ID <префикс> is ambiguous
 * Дальше git печатает «hint: The candidates are:» и по строке на кандидата
 * («hint:   <7 hex> <тип>»), но список кандидатов ядро не отдаёт:
 * odb_find_prefix возвращает только число совпадений. Поэтому хвост
 * диагностики не печатается — запрос к ядру в отчёте среза 12. */
static void prefix_ambiguous_message(const char *prefix)
{
    fprintf(stderr, "error: short object ID %s is ambiguous\n", prefix);
}

/* Разрешение «<rev>» в 40 hex: 1 — разрешено, 0 — нет. Кроме имён ссылок
 * принимается полный 40 hex (git 2.53 в --verify его существование не
 * проверяет), сокращённый SHA (поиск по префиксу в ядре) и «^{tree}» у
 * коммита, дерева и цепочки тегов. */
static int resolve_rev(struct store *store, struct refset *set,
                       const char *dir, const char *arg, char out[41])
{
    static const char *const prefixes[] = {
        "", "refs/", "refs/tags/", "refs/heads/", "refs/remotes/",
    };
    char buffer[4096];
    char name[4096];
    size_t name_len = strlen(arg);
    size_t i;
    int peel_tree = 0;

    prefix_ambiguous = 0;

    if (name_len > 7 && strcmp(arg + name_len - 7, "^{tree}") == 0) {
        peel_tree = 1;
        name_len -= 7;
    } else if (name_len > 2 && strstr(arg, "^{") != NULL) {
        char what[4096];

        snprintf(what, sizeof(what), "%s", arg);
        unsupported(what, "only ^{tree} peeling is implemented; type "
                          "dereference needs a kernel wrapper");
    } else if (peel_tree == 0
               && (strchr(arg, '~') != NULL
                   || (strchr(arg, '^') != NULL && strstr(arg, "^{") == NULL))) {
        char what[4096];

        snprintf(what, sizeof(what), "revision suffix in '%s'", arg);
        unsupported(what, "parent navigation ('~N', '^N') is not implemented; "
                          "pass a full SHA or a ref name");
    } else if (strchr(arg, ':') != NULL && strncmp(arg, "refs/", 5) != 0) {
        char what[4096];

        snprintf(what, sizeof(what), "<rev>:<path> (%s)", arg);
        unsupported(what, "walking a tree by path is not in the kernel");
    }
    if (name_len >= sizeof(name))
        return 0;
    memcpy(name, arg, name_len);
    name[name_len] = '\0';

    for (i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t prefix_len = strlen(prefixes[i]);
        size_t full_len = prefix_len + name_len;

        if (full_len >= sizeof(buffer))
            return 0;
        memcpy(buffer, prefixes[i], prefix_len);
        memcpy(buffer + prefix_len, name, name_len + 1);
        if (lookup_ref(set, dir, buffer, full_len, out))
            return peel_tree ? peel_to_tree(store, out) : 1;
        if (i + 1 == sizeof(prefixes) / sizeof(prefixes[0])
            && full_len + 5 < sizeof(buffer)) {
            memcpy(buffer + full_len, "/HEAD", 6);
            if (lookup_ref(set, dir, buffer, full_len + 5, out))
                return peel_tree ? peel_to_tree(store, out) : 1;
        }
    }
    if (name_len == 40 && sha_hex_to_bin(name, (void *)buffer) == 1) {
        out[40] = '\0';
        if (sha_bin_to_hex((void *)buffer, out) != 1)
            return 0;
        return peel_tree ? peel_to_tree(store, out) : 1;
    }
    /* Сокращённый SHA: поиск по префиксу в ядре (odb_find_prefix). Правила
     * git 2.53.0: префикс короче 4 hex не разрешается, однозначный даёт
     * полный 40 hex, неоднозначный — отказ с кодом 128 (диагностику печатает
     * вызывающий: у rev-parse до fatal разным бывает текст). */
    if (name_len >= 4 && name_len < 40) {
        odb_find_prefix_request request;
        unsigned char bin[20];
        long matches;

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
            return peel_tree ? peel_to_tree(store, out) : 1;
        }
        if (matches >= 2)
            prefix_ambiguous = 1;
    }
    return 0;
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
    odb_shortest_prefix_request request;
    uint64_t length = 40;

    if (abbrev > 0) {
        length = (uint64_t)abbrev;
        if (length > 40)
            length = 40;
        printf("%.*s\n", (int)length, hex);
        return;
    }
    store_sorted_keys(store);
    request.keys = (uint64_t)(uintptr_t)store->sorted_keys;
    request.count = (uint64_t)store->sorted_count;
    request.hex = (uint64_t)(uintptr_t)hex;
    request.out = (uint64_t)(uintptr_t)&length;
    if (odb_shortest_prefix(&request) != 1)
        length = 7;
    if (length > 40)
        length = 40;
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
    struct refset set;
    struct store store;
    const char *dir = store_dir();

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
    if (!verify && nargs == 0)
        return 0;   /* git rev-parse без аргументов ничего не печатает */
    store_open(&store, dir, 0);
    refs_load(&set, dir);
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

            if (!resolve_rev(&store, &set, dir, args[i], hex)) {
                if (prefix_ambiguous && !quiet)
                    prefix_ambiguous_message(args[i]);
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
            if (!resolve_rev(&store, &set, dir, args[i], hex)) {
                /* git 2.53.0: строка «error: short object ID … is ambiguous»
                 * печатается только без -q; «fatal: ambiguous argument …» —
                 * всегда. */
                if (prefix_ambiguous && !quiet)
                    prefix_ambiguous_message(args[i]);
                printf("%s\n", args[i]);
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
    close(store.idx_fd);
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
    FMT_PEEL_OBJECTNAME,    /* %(*objectname): итог цепочки тегов */
    FMT_PEEL_OBJECTTYPE,    /* %(*objecttype) */
    FMT_DATE_UNIX,          /* <секунды> */
    FMT_DATE_RAW            /* <секунды> <±hhmm> */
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
               || strcmp(name, "creatordate:default") == 0
               || strcmp(name, "creatordate:short") == 0
               || strcmp(name, "committerdate") == 0
               || strcmp(name, "committerdate:default") == 0
               || strcmp(name, "committerdate:short") == 0
               || strcmp(name, "taggerdate") == 0
               || strcmp(name, "taggerdate:default") == 0
               || strcmp(name, "taggerdate:short") == 0) {
        char what[96];

        snprintf(what, sizeof(what), "date field '%s'", name);
        unsupported(what, "the default and short date formats print a calendar "
                          "date, and turning seconds into a calendar date is "
                          "logic that belongs to the kernel (no such function "
                          "yet); ':raw' and ':unix' work");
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

/* %(refname:short): git снимает известные префиксы. Своей проверки имён
 * здесь нет — имя уже полное и проверенное ядром; правило сокращения взято
 * из проб git 2.53.0: refs/heads/X и refs/tags/X → X; refs/remotes/<r>/X →
 * <r>/X; refs/remotes/<r>/HEAD → <r>; остальное — без "refs/".
 * Неоднозначные имена (есть и refs/heads/X, и refs/tags/X) git удлиняет до
 * heads/X и tags/X — этого правила здесь нет (см. отчёт среза 10). */
static const char *short_refname(const char *name)
{
    static const char *const prefixes[] = {
        "refs/heads/", "refs/tags/", "refs/remotes/",
    };
    static char buffer[4096];
    size_t i;

    for (i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t len = strlen(prefixes[i]);

        if (strncmp(name, prefixes[i], len) == 0) {
            const char *rest = name + len;

            if (i == 2) {
                size_t rest_len = strlen(rest);

                if (rest_len > 5
                    && strcmp(rest + rest_len - 5, "/HEAD") == 0) {
                    size_t keep = rest_len - 5;

                    if (keep < sizeof(buffer)) {
                        memcpy(buffer, rest, keep);
                        buffer[keep] = '\0';
                        return buffer;
                    }
                }
            }
            return rest;
        }
    }
    if (strncmp(name, "refs/", 5) == 0)
        return name + 5;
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
    size_t lines = (size_t)store->idx_lines;
    size_t pos = 0;
    size_t count = 0;
    size_t i;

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
    qsort(store->sorted_keys, count, 20, sorted_key_cmp);
    store->sorted_count = count;
}

/* Тип, даты, итог цепочки тегов и сокращение SHA — для вывода, отбора и
 * сортировки. */
static void ref_fill(struct store *store, struct ref_entry *entry,
                     unsigned char **buf, size_t *cap, const struct format *format)
{
    struct kernel_idx_entry idx;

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
    if (!entry->resolved)
        return;
    store_lookup(store, entry->sha, &idx);
    if (idx.found != 1)
        return;
    entry->type = (unsigned)idx.type;
    entry->size = idx.size;
    if (idx.type == OBJ_COMMIT) {
        uint64_t len = store_body(store, entry->sha, idx.size, buf, cap);

        ident_fill(*buf, len, "committer", &entry->has_committer,
                   &entry->committer_time, &entry->committer_off,
                   &entry->committer_off_set);
    } else if (idx.type == OBJ_TAG) {
        uint64_t len = store_body(store, entry->sha, idx.size, buf, cap);

        ident_fill(*buf, len, "tagger", &entry->has_tagger,
                   &entry->tagger_time, &entry->tagger_off,
                   &entry->tagger_off_set);
    }
    if (format->needs_peel && idx.type == OBJ_TAG)
        entry_peel(store, entry, buf, cap);
    if (format->needs_short) {
        odb_shortest_prefix_request request;
        uint64_t length = 0;

        store_sorted_keys(store);
        request.keys = (uint64_t)(uintptr_t)store->sorted_keys;
        request.count = (uint64_t)store->sorted_count;
        request.hex = (uint64_t)(uintptr_t)entry->sha;
        request.out = (uint64_t)(uintptr_t)&length;
        if (odb_shortest_prefix(&request) == 1 && length <= 40) {
            entry->has_short = 1;
            entry->short_len = (size_t)length;
        }
    }
}

/* Смещение пояса так, как его печатает git в формате raw: число вида ±hhmm,
 * напечатанное «%+05d» (пробы build/minigit3_probe2.log: тело «+9999» даёт
 * «+9999», «+054500» — «+54500», «-0000» — «+0000»). ident_time отдаёт
 * смещение в секундах, поэтому цифры восстанавливаются как часы*100+минуты.
 * Это точно для любого пояса, который пишет сам git (|минуты| < 60); у тел,
 * собранных в обход git, минуты могут быть больше 59, и тогда восстановленное
 * число отличается — такому полю нужна функция ядра (см. отчёт среза 12). */
static void print_raw_offset(int64_t offset, int has_offset)
{
    long long hours;
    long long minutes;
    long long number;

    if (!has_offset) {
        fputs(" +0000", stdout);    /* у git коммит без пояса даёт +0000 */
        return;
    }
    hours = (long long)(offset / 3600);
    minutes = (long long)((offset % 3600) / 60);
    number = hours * 100 + minutes;
    printf(" %+05lld", number);
}

/* Печать даты записи: kind — FMT_DATE_UNIX или FMT_DATE_RAW. */
static void print_date(const struct ref_entry *entry, const struct fmt_seg *seg)
{
    int has = 0;
    int64_t when = 0;
    int64_t offset = 0;
    int offset_set = 0;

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
    printf("%" PRId64, when);
    if (seg->kind == FMT_DATE_RAW)
        print_raw_offset(offset, offset_set);
}

static void format_render(const struct format *format,
                          const struct ref_entry *entry)
{
    size_t i;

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
    const char *dir = store_dir();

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

    store_open(&store, dir, 0);
    refs_load(&set, dir);
    points_hex[0] = '\0';
    if (points_at != NULL
        && !resolve_rev(&store, &set, dir, points_at, points_hex))
        ambiguous_argument(points_at);

    /* Шаблоны: ссылка остаётся, если совпала хотя бы с одним. */
    {
        size_t out = 0;
        size_t r;

        for (r = 0; r < set.count; r++) {
            int keep = npatterns == 0;

            for (i = 0; !keep && i < npatterns; i++)
                keep = pattern_match(patterns[i], set.items[r].name);
            if (keep)
                set.items[out++] = set.items[r];
            else
                free(set.items[r].name);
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
    close(store.idx_fd);
    close(store.bin_fd);
    return 0;
}

/* ------------------------------------------------------------- rev-list --
 *
 * Обход — только ядром: очередь hist_pq_push/hist_pq_pop даёт порядок
 * `git rev-list` (наибольшее время коммитера первым, при равных — порядок
 * постановки), метка «видели» — hist_seen, родители — commit_next_parent,
 * тела объектов — odb_get_hashed. Своего порядка обхода в C нет.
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
    uint64_t lines = store->idx_lines > 0 ? (uint64_t)store->idx_lines : 1;

    memset(list, 0, sizeof(*list));
    list->store = store;
    list->seen_bits = table_bits_for(store->idx_lines);
    list->seen = xmalloc((size_t)24 << list->seen_bits);
    memset(list->seen, 0, (size_t)24 << list->seen_bits);
    list->excl_bits = table_bits_for(store->idx_lines);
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

    store_lookup(list->store, hex, &entry);
    if (entry.found != 1 || entry.type != OBJ_COMMIT) {
        fprintf(stderr, "fatal: bad object %s\n", hex);
        exit(128);
    }
    return store_body(list->store, hex, entry.size, &list->buf,
                      &list->buf_cap);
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
    fputs("usage: " PROGRAM " rev-list [--count] [--parents] "
          "[-n <n>|--max-count=<n>] <commit>...\n", stderr);
}

/* Отказ разбора ревизии в rev-list: git 2.53.0 печатает те же строки, что
 * rev-parse без --verify, — сначала диагностику неоднозначного префикса (без
 * списка кандидатов: его ядро не отдаёт), затем «fatal: ambiguous argument». */
static void MG_NORETURN rev_list_bad(const char *arg)
{
    if (prefix_ambiguous)
        prefix_ambiguous_message(arg);
    ambiguous_argument(arg);
}

/* minigit rev-list [--count] [--parents] [-n <n>|--max-count=<n>] <commit>... */
static int cmd_rev_list(int argc, char **argv)
{
    int count_only = 0;
    int with_parents = 0;
    int end_opts = 0;
    int i;
    int nrevs = 0;
    char **revs;
    unsigned char *starts;
    unsigned char *excludes;
    size_t start_count = 0;
    size_t excl_count = 0;
    int64_t max_count = -1;
    uint64_t printed = 0;
    struct refset set;
    struct store store;
    struct revlist list;
    const char *dir = store_dir();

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

    store_open(&store, dir, 0);
    refs_load(&set, dir);
    starts = xmalloc((size_t)nrevs * 20);
    excludes = xmalloc((size_t)nrevs * 20);
    for (i = 0; i < nrevs; i++) {
        char hex[41];
        unsigned char bin[20];
        const char *arg = revs[i];

        if (arg[0] == '^') {
            if (!resolve_rev(&store, &set, dir, arg + 1, hex))
                rev_list_bad(arg);
            if (rev_accept(&store, hex)) {
                if (sha_hex_to_bin(hex, bin) != 1)
                    fatal("sha_hex_to_bin failed");
                memcpy(excludes + 20 * excl_count, bin, 20);
                excl_count++;
            }
            continue;
        }
        {
            const char *range = strstr(arg, "..");

            if (range != NULL && strncmp(range, "...", 3) == 0)
                unsupported("range '<a>...<b>'",
                            "symmetric difference is not implemented");
            if (range != NULL) {
                char left[4096];
                size_t left_len = (size_t)(range - arg);

                if (left_len == 0 || left_len >= sizeof(left)
                    || range[2] == '\0')
                    rev_list_bad(arg);
                memcpy(left, arg, left_len);
                left[left_len] = '\0';
                if (!resolve_rev(&store, &set, dir, left, hex))
                    rev_list_bad(arg);
                if (rev_accept(&store, hex)) {
                    if (sha_hex_to_bin(hex, bin) != 1)
                        fatal("sha_hex_to_bin failed");
                    memcpy(excludes + 20 * excl_count, bin, 20);
                    excl_count++;
                }
                if (!resolve_rev(&store, &set, dir, range + 2, hex))
                    rev_list_bad(arg);
                if (rev_accept(&store, hex)) {
                    if (sha_hex_to_bin(hex, bin) != 1)
                        fatal("sha_hex_to_bin failed");
                    memcpy(starts + 20 * start_count, bin, 20);
                    start_count++;
                }
                continue;
            }
        }
        if (!resolve_rev(&store, &set, dir, arg, hex))
            rev_list_bad(arg);
        if (rev_accept(&store, hex)) {
            if (sha_hex_to_bin(hex, bin) != 1)
                fatal("sha_hex_to_bin failed");
            memcpy(starts + 20 * start_count, bin, 20);
            start_count++;
        }
    }

    revlist_begin(&list, &store);
    for (i = 0; i < (int)excl_count; i++)
        excl_mark(&list, excludes + 20 * i);
    if (list.excl_count > 1)
        qsort(list.excl, list.excl_count, 20, excl_cmp);

    /* Стартовые коммиты — в очередь по времени коммитера. */
    for (i = 0; i < (int)start_count; i++) {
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
        if (max_count == 0)
            break;
        hex_of(sha, hex);
        len = revlist_body(&list, hex);
        collect_parents(&list, list.buf, len);
        if (!count_only) {
            fputs(hex, stdout);
            if (with_parents) {
                size_t p;

                for (p = 0; p < list.parent_count; p++) {
                    char parent_hex[41];

                    hex_of(list.parents + 20 * p, parent_hex);
                    fputc(' ', stdout);
                    fputs(parent_hex, stdout);
                }
            }
            fputc('\n', stdout);
        }
        printed++;
        if (max_count > 0 && printed >= (uint64_t)max_count)
            break;
        for (i = 0; i < (int)list.parent_count; i++) {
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
    if (count_only)
        printf("%" PRIu64 "\n", printed);
    if (fflush(stdout) != 0)
        fatal("write error: %s", strerror(errno));
    free(starts);
    free(excludes);
    free(revs);
    free(list.seen);
    free(list.excl_table);
    free(list.excl);
    free(list.stack);
    free(list.queue);
    free(list.buf);
    free(list.parents);
    close(store.idx_fd);
    close(store.bin_fd);
    return 0;
}

int main(int argc, char **argv)
{
    const char *command;

    if (argc < 2) {
        usage_main();
        return 129;
    }
    command = argv[1];
    if (strcmp(command, "init") == 0)
        return cmd_init(argc - 2, argv + 2);
    if (strcmp(command, "hash-object") == 0)
        return cmd_hash_object(argc - 2, argv + 2);
    if (strcmp(command, "cat-file") == 0)
        return cmd_cat_file(argc - 2, argv + 2);
    if (strcmp(command, "check-ref-format") == 0)
        return cmd_check_ref_format(argc - 2, argv + 2);
    if (strcmp(command, "rev-parse") == 0)
        return cmd_rev_parse(argc - 2, argv + 2);
    if (strcmp(command, "for-each-ref") == 0)
        return cmd_for_each_ref(argc - 2, argv + 2);
    if (strcmp(command, "rev-list") == 0)
        return cmd_rev_list(argc - 2, argv + 2);
    fprintf(stderr, PROGRAM ": unknown command '%s'\n", command);
    usage_main();
    return 129;
}
