/* Объявления ядра git-on-cloudflare-nasm для C-обвязки minigit.
 *
 * Ядро написано на NASM (x86-64, System V AMD64): запрос — указатель на
 * структуру в RDI, результат — RAX. Раскладка каждой структуры ниже
 * повторяет контракт из шапки src/odbio.asm, src/idxhash.asm и
 * docs/CONTRACT.md; поля по 8 байт, порядок — как в контракте. Callback'и
 * вызываются ядром с (RDI, RSI, RDX) и, у чтения, (RDI, RSI, RDX, RCX);
 * результат — RAX.
 *
 * Функции, возвращающие несколько значений в регистрах (odb_idx_find,
 * odb_idx_hash_find, tree_next_entry), из C напрямую не вызвать: C видит
 * только RAX. Поэтому у ядра есть обёртки со структурным выходом
 * (src/capi.asm): odb_idx_find_s, odb_idx_hash_find_s, tree_next_entry_s —
 * они вызывают функцию ядра и раскладывают четыре регистра в структуру.
 * Ассемблерных мостов в minigit.c нет ни одного: для aarch64 они непригодны,
 * а обёртки живут в самом ядре.
 */
#ifndef MINIGIT_KERNEL_H
#define MINIGIT_KERNEL_H

#include <stdint.h>

/* Коды типов объектов — как в objects.idx (tools/make_store.py сервера)
 * и в разборе строки индекса odb_idx_parse_line (src/refs.asm). */
#define OBJ_COMMIT 1u
#define OBJ_TREE   2u
#define OBJ_BLOB   3u
#define OBJ_TAG    4u

/* odb_open: src/odbio.asm, метка odb_open.
 * {0: objects.idx, 8: длина}. RAX = число корректных строк; -1 — неверная. */
typedef struct {
    uint64_t idx;       /* 0: содержимое objects.idx целиком */
    uint64_t idx_len;   /* 8: его длина */
} odb_open_request;

/* odb_get: src/odbio.asm, метка odb_get.
 * {0: objects.idx, 8: длина idx, 16: 40 hex, 24: callback чтения,
 *  32: контекст, 40: буфер, 48: вместимость}.
 * RAX = длина тела; -1 — неверный индекс; -4 — объекта нет; 0 — пустое
 * тело; -2 — отказ callback или короткое чтение; -3 — не влезло. */
typedef struct {
    uint64_t idx;       /* 0: содержимое objects.idx */
    uint64_t idx_len;   /* 8: его длина */
    uint64_t hex;       /* 16: 40 строчных hex */
    uint64_t cb;        /* 24: odb_read_callback */
    uint64_t ctx;       /* 32: контекст callback'а */
    uint64_t buf;       /* 40: буфер тела */
    uint64_t cap;       /* 48: вместимость буфера */
} odb_get_request;

/* odb_put: src/odbio.asm, метка odb_put.
 * {0: тип 1..4, 8: тело, 16: длина тела, 24: callback дописать тело в bin,
 *  32: контекст, 40: callback дописать строку в idx, 48: буфер строки,
 *  56: адрес текущей длины bin (u64) или 0}.
 * RAX = 1 — записано; -1 — неверный тип или нулевой запрос; -2 — отказ
 * callback. Сначала тело, потом строка индекса. */
typedef struct {
    uint64_t type;      /* 0: 1 commit, 2 tree, 3 blob, 4 tag */
    uint64_t body;      /* 8: тело объекта */
    uint64_t len;       /* 16: длина тела */
    uint64_t cb_bin;    /* 24: odb_write_callback бинарного файла */
    uint64_t ctx;       /* 32: контекст callback'ов */
    uint64_t cb_idx;    /* 40: odb_idx_callback строки индекса */
    uint64_t line;      /* 48: буфер строки индекса (её пишет odb_put) */
    uint64_t bin_len;   /* 56: адрес текущей длины bin или 0 */
} odb_put_request;

/* object_sha: src/odbio.asm, метка object_sha.
 * {0: тип, 8: тело, 16: длина, 24: буфер 20}.
 * RAX = 1 — SHA-1 объекта git; 0 — неверный тип. */
typedef struct {
    uint64_t type;      /* 0: 1..4 */
    uint64_t body;      /* 8: тело объекта */
    uint64_t len;       /* 16: длина тела */
    uint64_t out;       /* 24: буфер на 20 байт SHA-1 */
} object_sha_request;

/* Callback чтения odb_get (src/odbio.asm, odb_get):
 * RDI = контекст, RSI = смещение в objects.bin, RDX = буфер, RCX = длина.
 * RAX = прочитано байт; отрицательное значение — отказ. */
typedef long (*odb_read_callback)(void *ctx, uint64_t offset, void *buf,
                                  uint64_t len);

/* Callback записи тела в objects.bin (src/odbio.asm, odb_put):
 * RDI = контекст, RSI = данные, RDX = длина.
 * RAX = смещение записанного; отрицательное значение — отказ. */
typedef long (*odb_write_callback)(void *ctx, const void *data, uint64_t len);

/* Callback строки objects.idx (src/odbio.asm, odb_put):
 * RDI = контекст, RSI = строка, RDX = длина. RAX = 0 — успех. */
typedef long (*odb_idx_callback)(void *ctx, const char *line, uint64_t len);

/* Прототипы ядра: аргумент — указатель на структуру запроса. */
extern long odb_open(const odb_open_request *request);
extern long odb_get(const odb_get_request *request);
extern long odb_put(const odb_put_request *request);
extern long object_sha(const object_sha_request *request);

/* odb_idx_hash_build: src/idxhash.asm, метка odb_idx_hash_build.
 * {0: objects.idx, 8: длина, 16: таблица, 24: число бит n}. Таблица —
 * 2^n записей по 8 байт: смещение начала строки в байтах от начала idx
 * (0 — первая строка) или -1 «пусто». Гнездо — первые 8 байт SHA
 * big-endian, младшие n бит; коллизии — линейное пробирование. RAX =
 * число вставленных строк; -1 — неверная строка индекса; -2 — таблица
 * мала. */
typedef struct {
    uint64_t idx;       /* 0: содержимое objects.idx */
    uint64_t idx_len;   /* 8: его длина */
    uint64_t table;     /* 16: 2^n записей по 8 байт */
    uint64_t bits;      /* 24: число бит n */
} odb_idx_hash_build_request;

extern long odb_idx_hash_build(const odb_idx_hash_build_request *request);

/* odb_get_hashed: src/idxhash.asm, метка odb_get_hashed.
 * {0: objects.idx, 8: длина idx, 16: 40 hex, 24: callback чтения,
 *  32: контекст, 40: буфер, 48: вместимость, 56: таблица, 64: число бит}.
 * Поиск строки — через таблицу, чтение тела — тот же callback.
 * RAX = длина тела; -1 — неверный индекс; -4 — объекта нет; 0 — пустое
 * тело; -2 — отказ callback или короткое чтение; -3 — не влезло. */
typedef struct {
    uint64_t idx;       /* 0: содержимое objects.idx */
    uint64_t idx_len;   /* 8: его длина */
    uint64_t hex;       /* 16: 40 строчных hex */
    uint64_t cb;        /* 24: odb_read_callback */
    uint64_t ctx;       /* 32: контекст callback'а */
    uint64_t buf;       /* 40: буфер тела */
    uint64_t cap;       /* 48: вместимость буфера */
    uint64_t table;     /* 56: хеш-таблица строк индекса */
    uint64_t bits;      /* 64: число бит n таблицы */
} odb_get_hashed_request;

extern long odb_get_hashed(const odb_get_hashed_request *request);

/* sha_bin_to_hex: src/objmodel.asm, метка sha_bin_to_hex.
 * RDI = 20 байт, RSI = буфер на 40 байт (строчные hex, без '\0'). */
extern long sha_bin_to_hex(const void *bin, void *hex);

/* sha_hex_to_bin: src/objmodel.asm, метка sha_hex_to_bin.
 * RDI = 40 hex-символов, RSI = буфер на 20 байт. RAX = 1 — успех, 0 — не hex. */
extern long sha_hex_to_bin(const void *hex, void *out);

/* Возврат odb_idx_find и odb_idx_hash_find (src/odb.asm, src/idxhash.asm)
 * раскладывается обёртками: found = RAX, type = RDX, offset = RCX, size = R8.
 * found: 1 — найдено, 0 — нет, -1 — неверная строка индекса. */
struct kernel_idx_entry {
    long found;         /* 0: RAX */
    uint64_t type;      /* 8: RDX, 1..4 */
    uint64_t offset;    /* 16: RCX, смещение в objects.bin */
    uint64_t size;      /* 24: R8, длина тела */
};

/* odb_idx_find_s: src/capi.asm, метка odb_idx_find_s.
 * {0: objects.idx, 8: длина, 16: 40 hex, 24: адрес kernel_idx_entry}.
 * RAX = 1 / 0 / -1. Линейный поиск по строкам индекса. */
typedef struct {
    uint64_t idx;       /* 0 */
    uint64_t idx_len;   /* 8 */
    uint64_t hex;       /* 16: 40 строчных hex */
    uint64_t out;       /* 24: struct kernel_idx_entry * */
} odb_idx_find_s_request;

extern long odb_idx_find_s(const odb_idx_find_s_request *request);

/* odb_idx_hash_find_s: src/capi.asm, метка odb_idx_hash_find_s.
 * {0: idx, 8: длина idx, 16: таблица, 24: число бит, 32: 40 hex,
 *  40: адрес kernel_idx_entry}. RAX = 1 / 0 / -1. Поиск через таблицу:
 * хеш-обёртка над odb_idx_hash_find (четыре регистра → структура). */
typedef struct {
    uint64_t idx;       /* 0 */
    uint64_t idx_len;   /* 8 */
    uint64_t table;     /* 16: хеш-таблица строк */
    uint64_t bits;      /* 24: число бит n */
    uint64_t hex;       /* 32: 40 строчных hex */
    uint64_t out;       /* 40: struct kernel_idx_entry * */
} odb_idx_hash_find_s_request;

extern long odb_idx_hash_find_s(const odb_idx_hash_find_s_request *request);

/* Возврат tree_next_entry (src/odb.asm, метка tree_next_entry)
 * раскладывается обёрткой в четыре поля: RAX/RCX/R8/R9. Курсор
 * следующего вызова — отдельная переменная u64, её адрес передаётся в
 * запросе (вход и выход). */
struct kernel_tree_entry {
    uint64_t name;      /* 0: RAX, имя записи (0 — конец, -1 — не дерево) */
    uint64_t name_len;  /* 8: RCX */
    uint64_t mode;      /* 16: R8, режим числом (0100644 = 33188) */
    uint64_t sha;       /* 24: R9, адрес 20 байт SHA */
};

/* ---- функции ядра без обёрток со структурным выходом (срез 10) ----
 *
 * У этих функций часть результата приходит в регистрах, которых C не видит
 * (RCX, R8, R9, RDX). Обёрток в src/capi.asm для них нет, ассемблерных
 * мостов в minigit.c нет по условию переносимости, поэтому вызывающий берёт
 * из результата только RAX, а остальное выводит из собственных входных
 * данных или из указателя RAX (см. отчёт среза 10: обёртки ref_parse_loose_s,
 * ref_short_name_s, refs_next_packed_s, commit_next_parent_s, tag_field_s
 * нужны отдельной задачей в ядре). */

/* ref_name_valid: src/refs.asm. RDI = имя, RSI = длина. RAX = 1 / 0 —
 * правила check_refname_format без флагов (нужен хотя бы один '/'). */
extern long ref_name_valid(const void *name, uint64_t len);

/* ref_parse_loose: src/refs.asm. RDI = содержимое файла ссылки, RSI = длина,
 * RDX = буфер на 20 байт. RAX = 0 — не ссылка; 1 — RDX заполнен;
 * 2 — символическая ссылка (имя цели — в RCX/R8, из C не видно). */
extern long ref_parse_loose(const void *content, uint64_t len, void *sha20);

/* refs_next_packed: src/refs.asm. RDI = содержимое packed-refs, RSI = длина,
 * RDX = курсор — АДРЕС начала строки в буфере (0 в первый раз; функция
 * сравнивает его с концом буфера). RAX = указатель на 40 hex записи, иначе 0.
 * Имя записи — за пробелом после этих 40 hex до конца строки (контракт
 * функции: [RAX + 40] == ' ', имя — остаток строки). */
extern long refs_next_packed(const void *packed, uint64_t len, uint64_t cursor);

/* commit_next_parent: src/history.asm. RDI = тело коммита, RSI = длина,
 * RDX = курсор. RAX = указатель на 40 hex родителя в теле, 0 — родителей
 * больше нет. Строка родителя — ровно "parent " + 40 hex, поэтому курсор
 * следующего вызова — RAX + 40 за переводом строки. */
extern long commit_next_parent(const void *body, uint64_t len, uint64_t cursor);

/* commit_committer_time: src/history.asm. RDI = тело коммита, RSI = длина.
 * RAX = секунды Unix из строки committer; -1 — строки нет. */
extern long commit_committer_time(const void *body, uint64_t len);

/* commit_tree_sha: src/objmodel.asm. RDI = тело, RSI = длина, RDX = буфер на
 * 20 байт. RAX = 1 — SHA дерева в буфере; 0 — строки tree нет. */
extern long commit_tree_sha(const void *body, uint64_t len, void *sha20);

/* hist_seen: src/history.asm. RDI = запрос {0: таблица, 8: число бит n,
 * 16: 20 байт SHA}. RAX = 1 — уже был; 0 — вставлен; -1 — таблица полна. */
typedef struct {
    uint64_t table;     /* 0: 2^n записей по 24 байта */
    uint64_t bits;      /* 8: число бит n */
    unsigned char sha[20];  /* 16: ключ */
} hist_seen_request;

extern long hist_seen(const hist_seen_request *request);

/* hist_pq_push: RDI = запрос {0: очередь, 8: время, 16: 20 байт SHA}.
 * Очередь: {0: вместимость, 8: занято}, далее записи по 28 байт. */
typedef struct {
    uint64_t queue;     /* 0: очередь */
    uint64_t time;      /* 8: время коммитера */
    unsigned char sha[20];  /* 16: коммит */
} hist_pq_push_request;

extern long hist_pq_push(const hist_pq_push_request *request);

/* hist_pq_pop: RDI = запрос {0: очередь, 8: буфер времени, 16: буфер SHA}. */
typedef struct {
    uint64_t queue;     /* 0: очередь */
    uint64_t time;      /* 8: адрес u64 времени */
    uint64_t sha;       /* 16: адрес 20 байт */
} hist_pq_pop_request;

extern long hist_pq_pop(const hist_pq_pop_request *request);

/* tree_next_entry_s: src/capi.asm, метка tree_next_entry_s.
 * {0: тело дерева, 8: длина, 16: адрес курсора, 24: адрес результата}.
 * RAX = 1 — запись; 0 — записей не осталось; -1 — тело не дерево. */
typedef struct {
    uint64_t body;      /* 0: тело дерева */
    uint64_t len;       /* 8: его длина */
    uint64_t cursor;    /* 16: адрес u64-курсора (вход и выход) */
    uint64_t out;       /* 24: struct kernel_tree_entry * */
} tree_next_entry_s_request;

extern long tree_next_entry_s(const tree_next_entry_s_request *request);

#endif /* MINIGIT_KERNEL_H */
