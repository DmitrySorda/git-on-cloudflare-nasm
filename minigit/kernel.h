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
 * odb_idx_hash_find, tree_next_entry, ref_parse_loose, refs_next_packed,
 * commit_next_parent, tag_field, ref_short_name), из C напрямую не вызвать:
 * C видит только RAX. Поэтому у ядра есть обёртки со структурным выходом
 * (src/capi.asm): odb_idx_find_s, odb_idx_hash_find_s, tree_next_entry_s
 * (срез 9) и ref_parse_loose_s, refs_next_packed_s, commit_next_parent_s,
 * tag_field_s, ref_short_name_s (срез 11) — они вызывают функцию ядра и
 * раскладывают регистры в структуру. Ассемблерных мостов в minigit.c нет ни
 * одного: для aarch64 они непригодны, а обёртки живут в самом ядре.
 * Регистровые версии этих функций объявлений здесь не имеют: minigit.c
 * вызывает их только через обёртки (docs/CONTRACT.md, обязательство 18).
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

/* ---- функции ядра, которые C зовёт напрямую (результат — только RAX) ----
 *
 * У этих функций часть результата приходит в регистрах, которых C не видит
 * (RCX, R8, R9, RDX), поэтому вызывать из minigit их нельзя: для них ниже
 * объявлены обёртки со структурным выходом (срез 11). Здесь остались только
 * функции, у которых весь результат — RAX. */

/* ref_name_valid: src/refs.asm. RDI = имя, RSI = длина. RAX = 1 / 0 —
 * правила check_refname_format без флагов (нужен хотя бы один '/'). */
extern long ref_name_valid(const void *name, uint64_t len);

/* commit_committer_time: src/history.asm. RDI = тело коммита, RSI = длина.
 * RAX = секунды Unix из строки committer; -1 — строки нет. */
extern long commit_committer_time(const void *body, uint64_t len);

/* delta_apply (срез 23b): src/deltaapply.asm, метка delta_apply.
 * RDI = база, RSI = длина базы, RDX = дельта, RCX = длина дельты,
 * R8 = буфер результата, R9 = вместимость. RAX = число записанных байт;
 * -1 — дельта неверна; -2 — результат не влез в вместимость (тогда
 * вызывающий растит буфер). Весь результат — в RAX, поэтому обёртка не
 * нужна: это то же правило, что у commit_committer_time. Нужен драйверу
 * паков для цепочек OFS_DELTA и REF_DELTA. */
extern long delta_apply(const void *base, uint64_t base_len, const void *delta,
                        uint64_t delta_len, void *buf, uint64_t cap);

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

/* ---- срез 11 (docs/CONTRACT.md, обязательство 18) ---------------------
 *
 * Пять обёрток со структурным выходом для функций ссылок, родителей и
 * тегов, плюс функции, которых C раньше не видел вовсе: пояс времени,
 * цель тега, разыменование цепочки тегов, сокращение SHA и поиск по
 * префиксу. */

/* Результат ref_parse_loose_s: вид (RAX) и цель символической ссылки. */
struct kernel_loose_ref {
    uint64_t kind;      /* 0: 0 — не ссылка, 1 — 40 hex, 2 — символическая */
    uint64_t target;    /* 8: указатель на имя цели (вид 2) */
    uint64_t target_len;/* 16: длина имени цели */
};

/* ref_parse_loose_s: src/capi.asm, метка ref_parse_loose_s.
 * {0: содержимое файла ссылки, 8: длина, 16: буфер на 20 байт,
 *  24: адрес struct kernel_loose_ref}. RAX = вид (0/1/2). */
typedef struct {
    uint64_t content;   /* 0: содержимое файла ссылки */
    uint64_t len;       /* 8: его длина */
    uint64_t sha;       /* 16: буфер на 20 байт (вид 1) */
    uint64_t out;       /* 24: struct kernel_loose_ref * */
} ref_parse_loose_s_request;

extern long ref_parse_loose_s(const ref_parse_loose_s_request *request);

/* Результат refs_next_packed_s: 40 hex, имя и длина имени записи. */
struct kernel_packed_ref {
    uint64_t hex;       /* 0: указатель на 40 hex в буфере packed-refs */
    uint64_t name;      /* 8: указатель на имя записи */
    uint64_t name_len;  /* 16: длина имени до конца строки */
};

/* refs_next_packed_s: src/capi.asm, метка refs_next_packed_s.
 * {0: packed-refs, 8: длина, 16: адрес u64-курсора (вход и выход),
 *  24: адрес struct kernel_packed_ref}. RAX = 1 — запись; 0 — конец. */
typedef struct {
    uint64_t packed;    /* 0: содержимое packed-refs */
    uint64_t len;       /* 8: его длина */
    uint64_t cursor;    /* 16: адрес u64-курсора (вход и выход) */
    uint64_t out;       /* 24: struct kernel_packed_ref * */
} refs_next_packed_s_request;

extern long refs_next_packed_s(const refs_next_packed_s_request *request);

/* Результат commit_next_parent_s: указатель на 40 hex родителя. */
struct kernel_parent {
    uint64_t hex;       /* 0: указатель на 40 hex в теле коммита */
};

/* commit_next_parent_s: src/capi.asm, метка commit_next_parent_s.
 * {0: тело коммита, 8: длина, 16: адрес u64-курсора (вход и выход),
 *  24: адрес struct kernel_parent}. RAX = 1 — родитель; 0 — больше нет. */
typedef struct {
    uint64_t body;      /* 0: тело коммита */
    uint64_t len;       /* 8: его длина */
    uint64_t cursor;    /* 16: адрес u64-курсора (вход и выход) */
    uint64_t out;       /* 24: struct kernel_parent * */
} commit_next_parent_s_request;

extern long commit_next_parent_s(const commit_next_parent_s_request *request);

/* Результат tag_field_s: значение поля и его длина. */
struct kernel_field {
    uint64_t value;     /* 0: указатель на значение в теле */
    uint64_t len;       /* 8: длина значения до конца строки */
};

/* tag_field_s: src/capi.asm, метка tag_field_s.
 * {0: тело, 8: длина, 16: ключевое слово, 24: длина слова,
 *  32: адрес struct kernel_field}. RAX = 1 — поле есть; 0 — нет. */
typedef struct {
    uint64_t body;      /* 0: тело annotated tag */
    uint64_t len;       /* 8: его длина */
    uint64_t keyword;   /* 16: ключевое слово */
    uint64_t keyword_len;/* 24: его длина */
    uint64_t out;       /* 32: struct kernel_field * */
} tag_field_s_request;

extern long tag_field_s(const tag_field_s_request *request);

/* refs_find_packed (срез 18): src/refs.asm, метка refs_find_packed.
 * {0: содержимое packed-refs, 8: длина, 16: имя, 24: длина имени,
 *  32: адрес struct kernel_packed_ref}. RAX = 1 — запись найдена; 0 — нет;
 * -1 — пустой буфер или имя. Файл должен быть отсортирован по имени (git
 * пишет это в шапке); строки '#', '^' и пустые пропускаются. Вызывающий при
 * неотсортированном файле идёт перебором (refs_next_packed_s). */
typedef struct {
    uint64_t packed;    /* 0: содержимое packed-refs */
    uint64_t len;       /* 8: его длина */
    uint64_t name;      /* 16: имя */
    uint64_t name_len;  /* 24: длина имени */
    uint64_t out;       /* 32: struct kernel_packed_ref * */
} refs_find_packed_request;

extern long refs_find_packed(const refs_find_packed_request *request);

/* ref_short_name_s: src/capi.asm, метка ref_short_name_s.
 * {0: полное имя, 8: длина, 16: адрес struct kernel_field}.
 * Результат — последний компонент после '/'; RAX = 1 — имя верно; 0 — нет. */
typedef struct {
    uint64_t name;      /* 0: полное имя ссылки */
    uint64_t len;       /* 8: его длина */
    uint64_t out;       /* 16: struct kernel_field * */
} ref_short_name_s_request;

extern long ref_short_name_s(const ref_short_name_s_request *request);

/* Результат ident_time: секунды, смещение пояса и признак пояса. */
struct kernel_ident_time {
    int64_t seconds;    /* 0: секунды Unix со знаком */
    int64_t offset;     /* 8: смещение пояса в секундах со знаком */
    uint64_t has_offset;/* 16: 1 — в строке было смещение, 0 — нет */
};

/* ident_time: src/history.asm, метка ident_time.
 * {0: тело коммита или тега, 8: длина, 16: ключевое слово
 *  (committer/author/tagger), 24: его длина, 32: адрес результата}.
 * RAX = 1 — строка найдена и разобрана; 0 — нет (результат обнулён).
 * Правило пояса — как у git: часы = число/100, минуты = число%100. */
typedef struct {
    uint64_t body;      /* 0: тело коммита или тега */
    uint64_t len;       /* 8: его длина */
    uint64_t keyword;   /* 16: ключевое слово */
    uint64_t keyword_len;/* 24: его длина */
    uint64_t out;       /* 32: struct kernel_ident_time * */
} ident_time_request;

extern long ident_time(const ident_time_request *request);

/* ident_calendar (срез 15): src/history.asm, метка ident_calendar.
 * {0: секунды (int64, неотрицательные — как у ident_time), 8: пояс в секундах
 *  (int64, со знаком), 16: 1 — пояс был, 24: буфер, 32: вместимость (нужна
 *  не меньше 64), 40: вид (0 — «Www Mmm D HH:MM:SS YYYY ±hhmm», 1 — «YYYY-MM-DD»,
 *  2 — только пояс «±hhmm»)}. RAX = длина текста без NUL; -1 — вместимости
 * меньше 64; -2 — дату не представить (локальное время раньше эпохи; git
 * 2.53.0 в этом случае печатает «fatal: Timestamp before Unix epoch»). */
typedef struct {
    uint64_t seconds;   /* 0: секунды Unix (int64) */
    uint64_t offset;    /* 8: пояс в секундах со знаком (int64) */
    uint64_t has_offset;/* 16: 1 — пояс был, 0 — нет */
    uint64_t buf;       /* 24: буфер текста */
    uint64_t cap;       /* 32: вместимость (не меньше 64) */
    uint64_t format;    /* 40: 0 полный, 1 дата, 2 только пояс */
} ident_calendar_request;

extern long ident_calendar(const ident_calendar_request *request);

/* tag_target: src/odb.asm, метка tag_target.
 * {0: тело annotated tag, 8: длина, 16: буфер на 20 байт}.
 * RAX = 1 — в буфере SHA непосредственной цели (тип цели ядро отдаёт в RDX,
 * которого C не видит: тип берётся из objects.idx); 0 — не тег или полей
 * object/type нет. */
typedef struct {
    uint64_t body;      /* 0: тело annotated tag */
    uint64_t len;       /* 8: его длина */
    uint64_t sha;       /* 16: буфер на 20 байт */
} tag_target_request;

extern long tag_target(const tag_target_request *request);

/* odb_resolve_deref: src/odb.asm, метка odb_resolve_deref.
 * {0: idx, 8: длина idx, 16: таблица, 24: число бит n, 32: 40 hex,
 *  40: буфер на 20 байт, 48: предел шагов, 56: callback чтения,
 *  64: контекст callback'а, 72: буфер тела тега, 80: вместимость}.
 * RAX = 1 — в буфере SHA итогового объекта (тип — в RDX, не виден: берём из
 * индекса); 0 — объекта нет; -1 — неверные данные; -2 — предел шагов;
 * -3 — отказ callback; -4 — тело тега не влезло во вместимость (срез 15:
 * раньше этот случай сливался с -1). */
typedef struct {
    uint64_t idx;       /* 0: содержимое objects.idx */
    uint64_t idx_len;   /* 8: его длина */
    uint64_t table;     /* 16: таблица гнёзд */
    uint64_t bits;      /* 24: число бит n */
    uint64_t hex;       /* 32: 40 строчных hex */
    uint64_t sha;       /* 40: буфер на 20 байт */
    uint64_t steps;     /* 48: предел разыменований тегов */
    uint64_t cb;        /* 56: odb_read_callback */
    uint64_t ctx;       /* 64: контекст callback'а */
    uint64_t buf;       /* 72: буфер тела тега */
    uint64_t cap;       /* 80: вместимость буфера */
} odb_resolve_deref_request;

extern long odb_resolve_deref(const odb_resolve_deref_request *request);

/* Обёртки среза 14 со структурным выходом: те же функции, но тип цели
 * (у регистровых версий он в RDX) кладётся в поле результата — C его видит.
 * tag_target_s: {0: тело, 8: длина, 16: буфер 20, 24: адрес типа (u64)}.
 * odb_resolve_deref_s: поля 0..80 как у odb_resolve_deref, 88 — адрес типа. */
typedef struct {
    uint64_t body;      /* 0: тело annotated tag */
    uint64_t len;       /* 8: его длина */
    uint64_t sha;       /* 16: буфер на 20 байт */
    uint64_t type_out;  /* 24: адрес типа цели (u64) */
} tag_target_s_request;

extern long tag_target_s(const tag_target_s_request *request);

typedef struct {
    uint64_t idx;       /* 0: содержимое objects.idx */
    uint64_t idx_len;   /* 8: его длина */
    uint64_t table;     /* 16: таблица гнёзд */
    uint64_t bits;      /* 24: число бит n */
    uint64_t hex;       /* 32: 40 строчных hex */
    uint64_t sha;       /* 40: буфер на 20 байт */
    uint64_t steps;     /* 48: предел разыменований тегов */
    uint64_t cb;        /* 56: odb_read_callback */
    uint64_t ctx;       /* 64: контекст callback'а */
    uint64_t buf;       /* 72: буфер тела тега */
    uint64_t cap;       /* 80: вместимость буфера */
    uint64_t type_out;  /* 88: адрес типа итогового объекта (u64) */
} odb_resolve_deref_s_request;

extern long odb_resolve_deref_s(const odb_resolve_deref_s_request *request);

/* odb_shortest_unique: src/odb.asm, метка odb_shortest_unique.
 * {0: idx, 8: длина idx, 16: 40 hex, 24: адрес u64-результата}.
 * RAX = 1 — в результате длина кратчайшего однозначного префикса (правило
 * core.abbrev=auto: не меньше 7, затем до однозначности); 0 — объекта нет;
 * -1 — неверная строка индекса. */
typedef struct {
    uint64_t idx;       /* 0: содержимое objects.idx */
    uint64_t idx_len;   /* 8: его длина */
    uint64_t hex;       /* 16: 40 строчных hex */
    uint64_t out;       /* 24: адрес u64-результата */
} odb_shortest_unique_request;

extern long odb_shortest_unique(const odb_shortest_unique_request *request);

/* odb_shortest_prefix: src/odb.asm, метка odb_shortest_prefix (срез 14).
 * {0: ключи — 20 байт * N по возрастанию, 8: N, 16: 40 hex,
 *  24: адрес u64-результата}. RAX = 1 — в результате длина L (hex);
 * 0 — объекта нет в наборе; -1 — неверные данные (пустой набор или не hex).
 * Сортированное представление строит вызывающий: ядро только находит объект
 * двоичным поиском и удлиняет префикс до общего с соседями. Это убирает N·M
 * линейного перебора в odb_shortest_unique. */
typedef struct {
    uint64_t keys;      /* 0: отсортированные ключи по 20 байт */
    uint64_t count;     /* 8: число ключей */
    uint64_t hex;       /* 16: 40 строчных hex */
    uint64_t out;       /* 24: адрес u64-результата */
} odb_shortest_prefix_request;

extern long odb_shortest_prefix(const odb_shortest_prefix_request *request);

/* ---- срез 21 (docs/CONTRACT.md, обязательство 22) ---------------------
 *
 * Две обёртки для чтения СВОБОДНЫХ объектов .git: тело объекта сжато zlib,
 * а часть результата ядро отдаёт в регистрах, которых C не видит (адрес за
 * потоком — R9, смещение тела — RDX). */

/* Результат inflate_lim_s: код разжатия, адрес за потоком и inf_err. */
struct kernel_inflate_result {
    long code;          /* 0: RAX inflate_lim — байт вывода, -1, -2 */
    uint64_t end;       /* 8: адрес первого байта за zlib-потоком (R9) */
    int64_t inf_err;    /* 16: inf_err (dword) со знаком */
};

/* inflate_lim_s: src/capi.asm, метка inflate_lim_s.
 * {0: сжатый поток, 8: длина потока, 16: буфер вывода, 24: вместимость,
 *  32: адрес struct kernel_inflate_result}.
 * RAX = 0 — передано; -1 — битый запрос (структура не пишется). code = -2 —
 * вывод не влез во вместимость (inf_err = 9): вызывающий растит буфер.
 * Хвост за концом zlib-потока (в том же буфере) ошибкой не считается:
 * адрес за потоком — поле end. */
typedef struct {
    uint64_t stream;    /* 0: сжатый поток */
    uint64_t len;       /* 8: его длина */
    uint64_t out;       /* 16: буфер вывода */
    uint64_t cap;       /* 24: вместимость буфера вывода */
    uint64_t result;    /* 32: struct kernel_inflate_result * */
} inflate_lim_s_request;

extern long inflate_lim_s(const inflate_lim_s_request *request);

/* Результат obj_parse_header_s: тип объекта и смещение его тела. */
struct kernel_obj_header {
    uint64_t type;      /* 0: 1 commit, 2 tree, 3 blob, 4 tag; 0 — битый */
    uint64_t offset;    /* 8: смещение тела после нуля заголовка */
};

/* obj_parse_header_s: src/capi.asm, метка obj_parse_header_s.
 * {0: данные объекта (заголовок с телом), 8: длина, 16: адрес структуры}.
 * RAX = 0 — передано; -1 — битый запрос. Битый заголовок — тип 0: это НЕ
 * отказ обёртки, а факт о данных. */
typedef struct {
    uint64_t data;      /* 0: данные объекта */
    uint64_t len;       /* 8: их длина */
    uint64_t out;       /* 16: struct kernel_obj_header * */
} obj_parse_header_s_request;

extern long obj_parse_header_s(const obj_parse_header_s_request *request);

/* odb_find_prefix: src/odb.asm, метка odb_find_prefix.
 * {0: idx, 8: длина idx, 16: префикс hex, 24: длина префикса,
 *  32: буфер на 20 байт}. RAX = число совпадений (0/1/2 и больше —
 * неоднозначно; при одном заполнен буфер); -1 — неверная строка индекса;
 * -2 — префикс короче 4 hex или не hex. */
typedef struct {
    uint64_t idx;       /* 0: содержимое objects.idx */
    uint64_t idx_len;   /* 8: его длина */
    uint64_t prefix;    /* 16: префикс hex */
    uint64_t prefix_len;/* 24: его длина */
    uint64_t sha;       /* 32: буфер на 20 байт */
} odb_find_prefix_request;

extern long odb_find_prefix(const odb_find_prefix_request *request);

/* odb_prefix_candidates (срез 16): src/odb.asm, метка odb_prefix_candidates.
 * {0: ключи (20 байт × N по возрастанию), 8: N, 16: префикс hex, 24: длина
 *  префикса в hex (4..40), 32: буфер результата (20 байт × M), 40: M}.
 * RAX = сколько ОБЪЕКТОВ начинаются с префикса (повтор ключа — тот же
 * объект); в буфер идут первые min(RAX, M) по возрастанию; -1 — пустой
 * набор, длина вне 4..40 или в префиксе не hex. */
typedef struct {
    uint64_t keys;      /* 0: ключи по 20 байт, по возрастанию */
    uint64_t count;     /* 8: N */
    uint64_t prefix;    /* 16: префикс hex */
    uint64_t prefix_len;/* 24: длина префикса в hex (4..40) */
    uint64_t out;       /* 32: буфер результата (20 байт × M) */
    uint64_t out_cap;   /* 40: M — вместимость буфера */
} odb_prefix_candidates_request;

extern long odb_prefix_candidates(const odb_prefix_candidates_request *request);

/* ---- срез 24b: диапазон префикса в .idx v2 (срез 24a, docs/CONTRACT.md,
 * обязательство 24) -------------------------------------------------------
 *
 * Нужен сокращениям SHA на УПАКОВАННОМ .git: кандидаты по префиксу — свободные
 * объекты (перепись objects/<xx>) плюс объекты всех паков, а в паках их находит
 * ядро двоичным поиском по именам .idx (две границы — нижняя и верхняя). */

/* Результат odb_gitidx_prefix_range_s: найдено, номера имён, совпадений. */
struct kernel_gitidx_range {
    uint64_t found;     /* 0: 1 — диапазон найден, 0 — нет, -1 — данные не годятся */
    uint64_t first;     /* 8: номер первого совпадающего имени в таблице (R8) */
    uint64_t last;      /* 16: номер за последним (R9) */
    uint64_t count;     /* 24: число совпадений (RDX) */
};

/* odb_gitidx_prefix_range_s: src/capi.asm, метка odb_gitidx_prefix_range_s.
 * {0: .idx пака, 8: длина, 16: префикс SHA в hex (ASCII), 24: длина префикса
 *  4..40, 32: адрес результата}. RAX = 0 — передано; -1 — битый запрос
 * (нулевые idx, префикс или адрес результата), структура не пишется. Четыре
 * поля результата заполняются всегда, когда запрос цел, даже при found = 0
 * и -1 (это ответ поиска) — как у odb_gitidx_find_s.
 *
 * Имена в .idx v2 лежат по смещению 8 + 1024 + 20 * номер: по номерам из
 * first/last драйвер читает 20-байтные ключи прямо из буфера индекса. */
typedef struct {
    uint64_t idx;        /* 0: .idx пака */
    uint64_t idx_len;    /* 8: его длина */
    uint64_t prefix;     /* 16: префикс в hex (ASCII) */
    uint64_t prefix_len; /* 24: длина префикса 4..40 */
    uint64_t out;        /* 32: struct kernel_gitidx_range * */
} odb_gitidx_prefix_range_s_request;

extern long odb_gitidx_prefix_range_s(
    const odb_gitidx_prefix_range_s_request *request);

/* ---- срез 23b: обёртки паков, которых C ещё не видел -------------------
 *
 * Их добавил срез 23a в src/capi.asm вместе с odb_gitidx_find_s, но
 * объявлений в этом заголовке не было: драйвер паков — срез 23b, он их и
 * зовёт. Контракты — src/capi.asm (шапка, «Контракты среза 23a») и
 * src/packread.asm.
 *
 * ГРАБЛИ: «конец данных» и «курсор» у pack_* — АДРЕСА в буфере пака, а не
 * смещения; проверять, что смещение из .idx лежит внутри пака, обязана
 * обвязка (у ядра пака нет). */

/* Результат odb_gitidx_find_s: найдено, смещение в .pack, признак большой
 * таблицы. */
struct kernel_gitidx_find {
    uint64_t found;     /* 0: 1 — найдено, 0 — ключа нет, -1 — данные не годятся */
    uint64_t offset;    /* 8: смещение объекта в .pack (R8) */
    uint64_t large;     /* 16: 1 — смещение из таблицы больших смещений (R9) */
};

/* odb_gitidx_find_s: src/capi.asm, метка odb_gitidx_find_s.
 * {0: .idx пака, 8: длина, 16: 20 байт ключа, 24: адрес результата}.
 * RAX = 0 — передано; -1 — битый запрос (нулевые адреса), структура не
 * пишется. */
typedef struct {
    uint64_t idx;       /* 0: содержимое .idx пака */
    uint64_t idx_len;   /* 8: его длина */
    uint64_t key;       /* 16: 20 байт двоичного SHA */
    uint64_t out;       /* 24: struct kernel_gitidx_find * */
} odb_gitidx_find_s_request;

extern long odb_gitidx_find_s(const odb_gitidx_find_s_request *request);

/* Результат pack_read_header_s: заголовок верен, версия, число объектов. */
struct kernel_pack_header {
    uint64_t ok;        /* 0: 1 — сигнатура PACK и версия 2/3, 0 — нет */
    uint64_t version;   /* 8: 2 или 3 */
    uint64_t objects;   /* 16: число объектов из заголовка */
};

/* pack_read_header_s: src/capi.asm, метка pack_read_header_s.
 * {0: пак, 8: длина, 16: адрес результата}. RAX обёртки 0 / -1. */
typedef struct {
    uint64_t pack;      /* 0: содержимое .pack */
    uint64_t len;       /* 8: его длина */
    uint64_t out;       /* 16: struct kernel_pack_header * */
} pack_read_header_s_request;

extern long pack_read_header_s(const pack_read_header_s_request *request);

/* Результат pack_next_header_s: заголовок записи, тип, размер, курсор. */
struct kernel_pack_entry {
    uint64_t ok;        /* 0: 1 — заголовок разобран, 0 — нет */
    uint64_t type;      /* 8: 1..4, 6 (OFS_DELTA), 7 (REF_DELTA) */
    uint64_t size;      /* 16: размер из заголовка (у дельты — длина тела) */
    uint64_t cursor;    /* 24: АДРЕС за заголовком */
};

/* pack_next_header_s: src/capi.asm, метка pack_next_header_s.
 * {0: пак, 8: конец данных (АДРЕС), 16: курсор (АДРЕС), 24: адрес
 * результата}. RAX обёртки 0 / -1. */
typedef struct {
    uint64_t pack;      /* 0: пак */
    uint64_t end;       /* 8: конец данных — адрес в буфере пака */
    uint64_t cursor;    /* 16: курсор — адрес в буфере пака */
    uint64_t out;       /* 24: struct kernel_pack_entry * */
} pack_next_header_s_request;

extern long pack_next_header_s(const pack_next_header_s_request *request);

/* Результат pack_read_ofs_s: расстояние до базы и курсор за числом. */
struct kernel_pack_ofs {
    uint64_t ok;        /* 0: 1 — число разобрано, 0 — нет */
    uint64_t distance;  /* 8: расстояние до базового объекта */
    uint64_t cursor;    /* 16: АДРЕС за числом */
};

/* pack_read_ofs_s: src/capi.asm, метка pack_read_ofs_s.
 * {0: пак, 8: конец данных (АДРЕС), 16: курсор (АДРЕС), 24: адрес
 * результата}. RAX обёртки 0 / -1. */
typedef struct {
    uint64_t pack;      /* 0: пак */
    uint64_t end;       /* 8: конец данных — адрес */
    uint64_t cursor;    /* 16: курсор — адрес */
    uint64_t out;       /* 24: struct kernel_pack_ofs * */
} pack_read_ofs_s_request;

extern long pack_read_ofs_s(const pack_read_ofs_s_request *request);

/* Результат pack_read_ref_delta_s: 20 байт SHA базы и курсор за ними. */
struct kernel_pack_ref {
    uint64_t ok;        /* 0: 1 — SHA есть, 0 — обрезано */
    uint64_t sha;       /* 8: указатель на 20 байт SHA базы */
    uint64_t cursor;    /* 16: АДРЕС за ними */
};

/* pack_read_ref_delta_s: src/capi.asm, метка pack_read_ref_delta_s.
 * {0: пак, 8: конец данных (АДРЕС), 16: курсор (АДРЕС), 24: адрес
 * результата}. RAX обёртки 0 / -1. */
typedef struct {
    uint64_t pack;      /* 0: пак */
    uint64_t end;       /* 8: конец данных — адрес */
    uint64_t cursor;    /* 16: курсор — адрес */
    uint64_t out;       /* 24: struct kernel_pack_ref * */
} pack_read_ref_delta_s_request;

extern long pack_read_ref_delta_s(const pack_read_ref_delta_s_request *request);

/* Результат pack_inflate_entry_s: код, адрес за потоком, inf_err. */
struct kernel_pack_inflate {
    long code;          /* 0: байт тела, -1 ошибка формата, -2 не влезло, -3 за границей */
    uint64_t end;       /* 8: АДРЕС первого байта за zlib-потоком */
    int64_t inf_err;    /* 16: inf_err со знаком */
};

/* pack_inflate_entry_s: src/capi.asm, метка pack_inflate_entry_s.
 * {0: пак, 8: граница записи (АДРЕС), 16: курсор потока (АДРЕС),
 *  24: буфер вывода, 32: вместимость, 40: адрес результата}.
 * RAX обёртки 0 / -1 (нулевой адрес пака, буфера или результата). */
typedef struct {
    uint64_t pack;      /* 0: пак */
    uint64_t bound;     /* 8: граница записи — адрес */
    uint64_t cursor;    /* 16: первый байт сжатого потока — адрес */
    uint64_t buf;       /* 24: буфер вывода */
    uint64_t cap;       /* 32: вместимость */
    uint64_t out;       /* 40: struct kernel_pack_inflate * */
} pack_inflate_entry_s_request;

extern long pack_inflate_entry_s(const pack_inflate_entry_s_request *request);

/* ---- срез 25b: обёртки ядра среза 25a (docs/CONTRACT.md, п. 25) --------
 *
 * Две обёртки, которые снимают с драйвера то, что он делал сам: чтение
 * НАЧАЛА сжатого потока с честным числом дописанного (раньше драйвер
 * предзаполнял окно байтом 0x80 и верил, что недописанный байт не сойдётся)
 * и разбор varint формата дельты (раньше у драйвера была своя копия
 * логики — mg_delta_varint, удалена в срезе 25b). */

/* Результат inflate_head_s: код, адрес за потоком, дописано, inf_err. */
struct kernel_inflate_head {
    long code;          /* 0: RAX inflate_lim — байт вывода, -1, -2 */
    uint64_t end;       /* 8: АДРЕС первого байта за zlib-потоком (R9) */
    uint64_t written;   /* 16: сколько байт вывода ДОПИСАНО (inf_out - начало) */
    int64_t inf_err;    /* 24: inf_err (dword) со знаком */
};

/* inflate_head_s: src/capi.asm, метка inflate_head_s.
 * {0: сжатый поток, 8: длина потока, 16: буфер вывода, 24: сколько байт
 *  вывода нужно, 32: адрес struct kernel_inflate_head}.
 * RAX = 0 — передано; -1 — битый запрос (нулевые поток, буфер вывода или
 * адрес результата), структура не пишется. Отдельной вместимости нет:
 * «сколько нужно» и есть предел вывода, а code = -2 значит «не влезло».
 * Поле written — факт, а не вместимость: предел проверяется до записи,
 * поэтому при -2 драйверу нужно именно это число. */
typedef struct {
    uint64_t stream;    /* 0: сжатый поток */
    uint64_t len;       /* 8: его длина */
    uint64_t out;       /* 16: буфер вывода */
    uint64_t need;      /* 24: сколько байт вывода нужно */
    uint64_t result;    /* 32: struct kernel_inflate_head * */
} inflate_head_s_request;

extern long inflate_head_s(const inflate_head_s_request *request);

/* Результат delta_varint_s: разобрано, значение, курсор за числом. */
struct kernel_delta_varint {
    uint64_t ok;        /* 0: 1 — число разобрано, 0 — обрыв или переполнение */
    uint64_t value;     /* 8: значение (при 0 — 0) */
    uint64_t cursor;    /* 16: курсор (смещение) за числом; при 0 — переданный */
};

/* delta_varint_s: src/capi.asm, метка delta_varint_s (ядро — delta_varint_at).
 * {0: данные, 8: длина, 16: курсор (смещение от начала, 0 — сначала),
 *  24: адрес struct kernel_delta_varint}.
 * RAX = 0 — передано; -1 — битый запрос (нулевые данные или адрес
 * результата), структура не пишется. Курсор за длиной — не «битый запрос»,
 * а обрыв: ok = 0. Разбор тот же, что у da_varint внутри delta_apply. */
typedef struct {
    uint64_t data;      /* 0: данные */
    uint64_t len;       /* 8: длина */
    uint64_t cursor;    /* 16: курсор (смещение от начала) */
    uint64_t out;       /* 24: struct kernel_delta_varint * */
} delta_varint_s_request;

extern long delta_varint_s(const delta_varint_s_request *request);

/* ---------------- срез 29: сжатие и заголовок для ЗАПИСИ объектов .git ---
 *
 * Запись свободного объекта .git — это zlib-поток от «<тип> <размер>\0» +
 * тело. Поток целиком делает ядро: SHA-1 считается по НЕсжатому телу
 * (object_sha), поэтому уровень сжатия git не важен — важно, чтобы поток
 * разжимался и совпадал побайтово. Обёртки со структурным выходом не нужны:
 * у всех трёх функций результат в RAX, а аргументы уже лежат по System V
 * AMD64 (RDI, RSI, RDX — и EDI, ESI, RDX у заголовка), и callee-saved
 * (RBX, RBP, R12-R15) они сохраняют сами (docs/CONTRACT.md, обязательства 1
 * и 2), поэтому C зовёт их напрямую. */

/* deflate_fixed: RDI = данные, RSI = длина, RDX = буфер (не меньше длины плюс
 * запас). RAX = число записанных байт; поток zlib целиком: заголовок 0x78
 * 0x01, один блок фиксированного Хаффмана с LZ77, трейлер Adler-32. */
extern long deflate_fixed(const void *data, uint64_t len, void *buf);

/* deflate_dyn: тот же контракт, блок выбирается по стоимости (динамический
 * или фиксированный); данные крупнее 262144 байт идут в несколько блоков. */
extern long deflate_dyn(const void *data, uint64_t len, void *buf);

/* obj_header_encode: EDI = тип 1..4, ESI = размер, RDX = буфер >= 32 байт.
 * RAX = записано байт («commit 6\0»); 0 — неверный тип. */
extern long obj_header_encode(unsigned type, unsigned size, void *buf);

#endif /* MINIGIT_KERNEL_H */
