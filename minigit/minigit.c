/* minigit — мини-git на C поверх ассемблерного ядра git-on-cloudflare-nasm.
 *
 * Три команды над хранилищем формата сервера (objects.idx + objects.bin,
 * а не .git):
 *   minigit init <каталог>                            — пустое хранилище;
 *   minigit hash-object [-t <тип>] [-w] <файл>...     — SHA-1 объекта git;
 *   minigit cat-file (-t|-s|-p|--batch) <объект>...   — чтение объекта.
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
 * Программа не вызывает системный git ни при каких обстоятельствах:
 * ни exec*, ни system, ни popen здесь нет.
 */
#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64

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
};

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
          "   init         Create an empty object store\n"
          "   hash-object  Compute object ID\n"
          "   cat-file     Provide content of repository objects\n", stderr);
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
    fprintf(stderr, PROGRAM ": unknown command '%s'\n", command);
    usage_main();
    return 129;
}
