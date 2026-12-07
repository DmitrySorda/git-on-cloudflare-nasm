/* Вызов ядра git-on-cloudflare-nasm из C: структура запроса и callback'и
 * описаны в контракте среза iokit-1, аргументы — System V AMD64.
 *
 * Проверяется то, что нельзя проверить из ассемблерного харнесса: что
 * объектник ядра (src/odbio.asm) подключается к программе на C, что поля
 * запроса читаются по смещениям 8 байт, что callback на C вызывается с
 * (RDI, RSI, RDX, RCX) и что результат возвращается в RAX.
 *
 * Сборка: gcc -O0 -fno-stack-protector -fno-pie -no-pie (см. Makefile,
 * правило check-c-call). Код возврата 0 — все проверки совпали.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Запросы: по одному указателю на структуру, поля по 8 байт. */
typedef struct {
    uint64_t type;      /* 1..4 */
    uint64_t body;
    uint64_t len;
    uint64_t out;       /* буфер на 20 байт */
} sha_request;

typedef struct {
    uint64_t idx;
    uint64_t idx_len;
    uint64_t hex;       /* 40 hex */
    uint64_t cb;
    uint64_t ctx;
    uint64_t buf;
    uint64_t cap;
} get_request;

typedef struct {
    uint64_t type;
    uint64_t body;
    uint64_t len;
    uint64_t cb_bin;
    uint64_t ctx;
    uint64_t cb_idx;
    uint64_t line;      /* буфер строки индекса */
    uint64_t bin_len;   /* адрес текущей длины bin или 0 */
} put_request;

extern long odb_open(const void *request);
extern long odb_get(const void *request);
extern long odb_put(const void *request);
extern long object_sha(const void *request);

static int failures;
static int checks;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

/* Тело объекта и счётчик обращений — контекст callback'а чтения. */
struct store {
    const unsigned char *bin;
    uint64_t len;
    unsigned long calls;
    int refuse;
};

static long store_read(void *ctx, uint64_t offset, void *buf, uint64_t len)
{
    struct store *store = (struct store *)ctx;
    store->calls++;
    if (store->refuse)
        return -1;
    if (offset + len > store->len)
        return -1;
    memcpy(buf, store->bin + offset, (size_t)len);
    return (long)len;
}

/* Пустое хранилище на записи: callback'и дописывают в массивы. */
struct sink {
    unsigned char bin[4096];
    uint64_t bin_len;
    unsigned char idx[4096];
    uint64_t idx_len;
    int refuse_bin;
    int refuse_idx;
};

static long sink_bin(void *ctx, const void *data, uint64_t len)
{
    struct sink *sink = (struct sink *)ctx;
    if (sink->refuse_bin)
        return -1;
    uint64_t offset = sink->bin_len;
    if (offset + len > sizeof(sink->bin))
        return -1;
    memcpy(sink->bin + offset, data, (size_t)len);
    sink->bin_len = offset + len;
    return (long)offset;
}

static long sink_idx(void *ctx, const void *line, uint64_t len)
{
    struct sink *sink = (struct sink *)ctx;
    if (sink->refuse_idx)
        return -1;
    if (sink->idx_len + len > sizeof(sink->idx))
        return -1;
    memcpy(sink->idx + sink->idx_len, line, (size_t)len);
    sink->idx_len += len;
    return 0;
}

static void hex20(const unsigned char *sha, char *out)
{
    static const char digits[] = "0123456789abcdef";
    unsigned int i;
    for (i = 0; i < 20; i++) {
        out[i * 2] = digits[sha[i] >> 4];
        out[i * 2 + 1] = digits[sha[i] & 15];
    }
    out[40] = '\0';
}

int main(void)
{
    /* Тело объекта и его SHA, посчитанный `git hash-object`:
     *   printf 'hello, git\n' | git hash-object --stdin
     *   94bab17c85ac96c4dd0cfcb7a16f22f6862733eb
     * SHA пустого blob'а известен: e69de29bb2d1d6434b8b29ae775ad8c2e48c5391. */
    static const char body[] = "hello, git\n";
    static const char body_sha[] = "94bab17c85ac96c4dd0cfcb7a16f22f6862733eb";
    static const char empty_sha[] = "e69de29bb2d1d6434b8b29ae775ad8c2e48c5391";
    unsigned char digest[20];
    char hex[41];
    sha_request sha;

    /* 1. object_sha: пустой blob и тело из git. */
    sha.type = 3;
    sha.body = 0;
    sha.len = 0;
    sha.out = (uint64_t)(uintptr_t)digest;
    check(object_sha(&sha) == 1, "object_sha(пустой blob) вернул 1");
    hex20(digest, hex);
    check(strcmp(hex, empty_sha) == 0, "SHA пустого blob'а");
    if (strcmp(hex, empty_sha) != 0)
        printf("  получено %s, ждали %s\n", hex, empty_sha);

    sha.body = (uint64_t)(uintptr_t)body;
    sha.len = sizeof(body) - 1;
    check(object_sha(&sha) == 1, "object_sha(тело) вернул 1");
    hex20(digest, hex);
    check(strcmp(hex, body_sha) == 0, "SHA тела");
    if (strcmp(hex, body_sha) != 0)
        printf("  получено %s, ждали %s\n", hex, body_sha);

    sha.type = 0;
    check(object_sha(&sha) == 0, "object_sha(тип 0) вернул 0");

    /* 2. odb_open на индексе из одной строки. */
    char idx[256];
    int line_len = snprintf(idx, sizeof(idx), "%s 3 %d %d\n",
                            body_sha, 0, (int)(sizeof(body) - 1));
    struct { uint64_t idx, len; } open_req;
    open_req.idx = (uint64_t)(uintptr_t)idx;
    open_req.len = (uint64_t)line_len;
    check(odb_open(&open_req) == 1, "odb_open вернул 1");

    /* 3. odb_get с callback'ом на C: тело объекта. */
    struct store store;
    store.bin = (const unsigned char *)body;
    store.len = sizeof(body) - 1;
    store.calls = 0;
    store.refuse = 0;
    unsigned char out[64];
    get_request get;
    get.idx = (uint64_t)(uintptr_t)idx;
    get.idx_len = (uint64_t)line_len;
    get.hex = (uint64_t)(uintptr_t)body_sha;
    get.cb = (uint64_t)(uintptr_t)store_read;
    get.ctx = (uint64_t)(uintptr_t)&store;
    get.buf = (uint64_t)(uintptr_t)out;
    get.cap = sizeof(out);
    long got = odb_get(&get);
    check(got == (long)(sizeof(body) - 1), "odb_get вернул длину тела");
    check(store.calls == 1, "callback чтения вызван один раз");
    check(got > 0 && memcmp(out, body, (size_t)got) == 0, "тело совпало");
    if (got != (long)(sizeof(body) - 1))
        printf("  получено %ld, ждали %d\n", got, (int)(sizeof(body) - 1));

    /* 4. odb_get: вместимость на байт меньше — -3, callback не зовётся. */
    store.calls = 0;
    get.cap = sizeof(body) - 2;
    check(odb_get(&get) == -3, "odb_get(не влезло) вернул -3");
    check(store.calls == 0, "callback при -3 не вызван");

    /* 5. odb_get: отказ callback'а — -2. */
    store.calls = 0;
    store.refuse = 1;
    get.cap = sizeof(out);
    check(odb_get(&get) == -2, "odb_get(отказ callback) вернул -2");
    store.refuse = 0;

    /* 6. odb_get: отсутствующий SHA — -4 (долг среза iokit-1 снят). */
    static const char absent[] = "0000000000000000000000000000000000000000";
    get.hex = (uint64_t)(uintptr_t)absent;
    check(odb_get(&get) == -4, "odb_get(нет объекта) вернул -4");

    /* 7. odb_get: пустой blob — 0 байт тела, и это не «объекта нет». */
    static const unsigned char nothing = 0;
    char empty_idx[128];
    int empty_line = snprintf(empty_idx, sizeof(empty_idx), "%s 3 0 0\n",
                              empty_sha);
    store.bin = &nothing;
    store.len = 0;
    store.calls = 0;
    get.idx = (uint64_t)(uintptr_t)empty_idx;
    get.idx_len = (uint64_t)empty_line;
    get.hex = (uint64_t)(uintptr_t)empty_sha;
    get.buf = (uint64_t)(uintptr_t)out;
    get.cap = 0;
    check(odb_get(&get) == 0, "odb_get(пустой объект) вернул 0");
    check(store.calls == 1, "callback пустого объекта вызван один раз");

    /* 8. odb_put: тело и строка индекса через callback'и на C. */
    static struct sink sink;
    static char line[128];
    put_request put;
    put.type = 3;
    put.body = (uint64_t)(uintptr_t)body;
    put.len = sizeof(body) - 1;
    put.cb_bin = (uint64_t)(uintptr_t)sink_bin;
    put.ctx = (uint64_t)(uintptr_t)&sink;
    put.cb_idx = (uint64_t)(uintptr_t)sink_idx;
    put.line = (uint64_t)(uintptr_t)line;
    uint64_t sink_bin_len = 0;
    put.bin_len = (uint64_t)(uintptr_t)&sink_bin_len;
    check(odb_put(&put) == 1, "odb_put вернул 1");
    check(sink_bin_len == sizeof(body) - 1, "длина bin выросла на тело");
    check(sink.bin_len == sizeof(body) - 1 && sink.idx_len == (uint64_t)line_len,
          "callback'и дописали тело и строку");
    check(memcmp(sink.bin, body, sizeof(body) - 1) == 0, "bin дословно");
    check(sink.idx_len == (uint64_t)line_len &&
          memcmp(sink.idx, idx, (size_t)line_len) == 0,
          "строка индекса дословно");
    put.type = 5;
    check(odb_put(&put) == -1, "odb_put(тип 5) вернул -1");

    printf("call_from_c: проверок %d, провалов %d\n", checks, failures);
    if (failures == 0)
        printf("PASS: ядро вызвано из C, ABI System V AMD64 совпал\n");
    return failures == 0 ? 0 : 1;
}
