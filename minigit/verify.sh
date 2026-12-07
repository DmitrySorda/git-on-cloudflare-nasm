#!/usr/bin/env bash
# verify.sh — стенд «мы против git» для minigit (срезы 8 и 10).
#
# git нужен только этому стенду: он строит эталонные объекты, хранилище
# сервера через ../git-on-cloudflare-native/tools/make_store.py и отвечает
# на вопросы cat-file. Сама программа minigit системный git не вызывает.
#
# Что сверяется:
#   * hash-object каждого файла (пустой, 1 байт, текст, бинарный 100 КБ,
#     длины 55/56/63/64/65/119/120 — границы блоков SHA-1) с git;
#   * типы tree/commit/tag — на телах настоящих объектов git;
#   * hash-object -w в хранилище minigit, затем cat-file -t/-s/-p против git;
#   * хранилище make_store.py: -t/-s/-p каждого объекта против git;
#   * cat-file --batch на списке SHA — побайтно против git;
#   * отказы (коды выхода) и независимость от git (strings и исходник).
#
# Срез 10 (команды чтения ссылок и истории):
#   * check-ref-format, rev-parse, for-each-ref, rev-list против git на
#     хранилищах из фикстур mkfixture.py (история как в срезе history-1,
#     ветки, annotated и lightweight теги, refs/remotes, refs/signals/*,
#     packed-refs, символический HEAD на несуществующую ветку);
#   * каждая форма вызова из gitsignals.sh (разведка — tools/gitsignals_usage.py)
#     выполняется мини-гитом и сверяется с git;
#   * «не поддержано» — документированные отказы (код 129 и сообщение).
#
# Запуск: ./minigit/verify.sh [путь к build/minigit]
# Итог: PASS/FAIL и число сверок; код выхода 0/1.
set -u

export LC_ALL=C

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/.." && pwd)
BIN=${1:-$REPO_ROOT/build/minigit}
case "$BIN" in
    /*) ;;
    *) BIN="$(pwd)/$BIN" ;;
esac
MINGIT_SRC=$SCRIPT_DIR/minigit.c
MAKE_STORE=$REPO_ROOT/../git-on-cloudflare-native/tools/make_store.py

if [ ! -x "$BIN" ]; then
    printf 'FAIL: нет программы %s (сначала make minigit)\n' "$BIN" >&2
    exit 1
fi

ROOT=$(mktemp -d) || exit 1
trap 'rm -rf "$ROOT"' EXIT
OUT=$ROOT/last.out
ERR=$ROOT/last.err
MISS=0000000000000000000000000000000000000000
IDENTITY='user.email=minigit@example.invalid'
IDENTITY_NAME='user.name=minigit'

checks=0
fails=0

# Простая проверка: ck <метка> <статус>.
check_rc() { # label actual expected
    checks=$((checks + 1))
    if [ "$2" = "$3" ]; then
        return 0
    fi
    fails=$((fails + 1))
    printf 'FAIL: %s (ждали код %s, получили %s)\n' "$1" "$3" "$2"
}

check_condition() { # label status (0 — успех)
    checks=$((checks + 1))
    if [ "$2" -eq 0 ]; then
        return 0
    fi
    fails=$((fails + 1))
    printf 'FAIL: %s\n' "$1"
}

same_str() { # label expected actual
    checks=$((checks + 1))
    if [ "$2" = "$3" ]; then
        return 0
    fi
    fails=$((fails + 1))
    printf 'FAIL: %s\n  ждали:   %s\n  получили: %s\n' "$1" "$2" "$3"
}

same_file() { # label expected_file actual_file
    checks=$((checks + 1))
    if cmp -s "$2" "$3"; then
        return 0
    fi
    fails=$((fails + 1))
    printf 'FAIL: %s\n' "$1"
    printf '  ждали (od -An -tx1):\n'
    od -An -tx1 -v "$2" | head -6 | sed 's/^/    /'
    printf '  получили (od -An -tx1):\n'
    od -An -tx1 -v "$3" | head -6 | sed 's/^/    /'
}

contains() { # label file needle
    checks=$((checks + 1))
    if grep -qF -- "$3" "$2"; then
        return 0
    fi
    fails=$((fails + 1))
    printf 'FAIL: %s (нет строки "%s")\n' "$1" "$3"
}

section() {
    printf '\n== %s\n' "$*"
    # Нарастающим итогом: по разнице видно, сколько сверок даёт каждый стенд.
    printf '   (сверок нарастающим итогом: %d)\n' "$checks"
}

printf 'minigit: %s\n' "$BIN"

# ---------------------------------------------------------------- независимость
section 'независимость от git (strings и разбор исходника)'

n=$(strings "$BIN" | grep -c '/usr/bin/git' || true)
printf "strings %s | grep -c '/usr/bin/git' = %s\n" "$BIN" "$n"
check_condition "в бинарнике нет строки /usr/bin/git" "$n"

PATTERN='\b(execv|execve|execvp|execvpe|execl|execle|execlp|system|popen|fork)[[:space:]]*\('
if [ -f "$MINGIT_SRC" ]; then
    hits=$(grep -nE "$PATTERN" "$MINGIT_SRC" || true)
    if [ -n "$hits" ]; then
        printf 'grep -nE %s %s:\n%s\n' "$PATTERN" "$MINGIT_SRC" "$hits"
    else
        printf 'grep -nE %s %s: совпадений 0\n' "$PATTERN" "$MINGIT_SRC"
    fi
    check_condition "в исходнике нет exec*/system/popen/fork" \
        "$([ -z "$hits" ] && echo 0 || echo 1)"
else
    check_condition "исходник $MINGIT_SRC на месте" 1
fi

# ---------------------------------------------------------------- стенд 1: файлы
section 'стенд 1: hash-object против git на файлах'

REPO=$ROOT/repo
mkdir -p "$REPO"
if ! git init -q "$REPO"; then
    printf 'FAIL: git init во временном репозитории\n' >&2
    exit 1
fi

: > "$REPO/empty.bin"
printf 'x' > "$REPO/one.bin"
printf 'hello, git\nsecond line\nthird\n' > "$REPO/text.txt"
mkdir -p "$REPO/sub"
printf 'inner file\n' > "$REPO/sub/inner.txt"
printf '#!/bin/sh\necho hi\n' > "$REPO/exec.sh"
chmod 0755 "$REPO/exec.sh"
ln -s one.bin "$REPO/link"

# Детерминированные байты: 100 КБ и точные длины на границах блоков SHA-1.
python3 - "$REPO" <<'PY'
import os
import sys

root = sys.argv[1]
with open(os.path.join(root, "big.bin"), "wb") as f:
    f.write(bytes(((i * 37 + 11) & 0xFF) for i in range(102400)))
for n in (55, 56, 63, 64, 65, 119, 120):
    data = bytes(((i * 7 + 3) & 0xFF) for i in range(n))
    with open(os.path.join(root, "bound%d.bin" % n), "wb") as f:
        f.write(data)
PY
check_condition 'файлы стенда созданы' $?

FILES='empty.bin one.bin text.txt big.bin exec.sh sub/inner.txt bound55.bin bound56.bin bound63.bin bound64.bin bound65.bin bound119.bin bound120.bin'

for f in $FILES; do
    g=$(git -C "$REPO" hash-object "$f")
    m=$("$BIN" hash-object "$REPO/$f")
    same_str "hash-object $f == git hash-object" "$g" "$m"
    g=$(git -C "$REPO" hash-object -t blob "$f")
    m=$("$BIN" hash-object -t blob "$REPO/$f")
    same_str "hash-object -t blob $f == git" "$g" "$m"
done

g=$(git -C "$REPO" hash-object --stdin < "$REPO/text.txt")
m=$("$BIN" hash-object - < "$REPO/text.txt")
same_str 'hash-object - (stdin) == git hash-object --stdin' "$g" "$m"

# Тела настоящих объектов: tree/commit/tag считаются теми же object_sha.
git -C "$REPO" add -A
if ! git -C "$REPO" -c "$IDENTITY" -c "$IDENTITY_NAME" commit -q -m 'fixture commit'; then
    printf 'FAIL: git commit во временном репозитории\n' >&2
    exit 1
fi
git -C "$REPO" -c "$IDENTITY" -c "$IDENTITY_NAME" tag -a -m 'fixture tag' v1

# Дерево с gitlink (160000 commit) — режим, которого нет у обычных файлов;
# дерево пишется в odb и попадает в хранилище make_store.py как объект.
GITLINK=0123456789abcdef0123456789abcdef01234567
git -C "$REPO" update-index --add --cacheinfo "160000,$GITLINK,submod" \
    > "$OUT" 2> "$ERR"
check_rc 'git update-index с gitlink: код 0' "$?" 0
GITLINK_TREE=$(git -C "$REPO" write-tree)
check_condition 'git write-tree с gitlink: дерево записано' $?
printf 'INFO: дополнительное дерево с gitlink: %s\n' "$GITLINK_TREE"

HEAD_SHA=$(git -C "$REPO" rev-parse HEAD)
TREE_SHA=$(git -C "$REPO" rev-parse 'HEAD^{tree}')
TAG_SHA=$(git -C "$REPO" rev-parse v1)

git -C "$REPO" cat-file commit "$HEAD_SHA" > "$ROOT/commit.body"
git -C "$REPO" cat-file tree "$TREE_SHA" > "$ROOT/tree.body"
git -C "$REPO" cat-file tag "$TAG_SHA" > "$ROOT/tag.body"

same_str 'hash-object -t commit (тело git) == HEAD' "$HEAD_SHA" \
    "$("$BIN" hash-object -t commit "$ROOT/commit.body")"
same_str 'hash-object -t tree (тело git) == HEAD^{tree}' "$TREE_SHA" \
    "$("$BIN" hash-object -t tree "$ROOT/tree.body")"
same_str 'hash-object -t tag (тело git) == v1' "$TAG_SHA" \
    "$("$BIN" hash-object -t tag "$ROOT/tag.body")"

# git 2.53.0 отвечает на неверный тип иначе, чем спека среза; фиксируем факт.
git -C "$REPO" hash-object -t bogus "$REPO/text.txt" > /dev/null 2>&1
GIT_BAD_TYPE=$?
printf 'INFO: git 2.53.0 на -t bogus отвечает %s и "fatal: invalid object type"; спека среза — 129 + usage\n' \
    "$GIT_BAD_TYPE"
git -C "$REPO" hash-object - < "$REPO/text.txt" > /dev/null 2>&1
GIT_DASH=$?
printf 'INFO: git 2.53.0 трактует "-" как имя файла (код %s); по спеке среза "-" — stdin\n' \
    "$GIT_DASH"

# ------------------------------------------------- стенд 2: хранилище minigit
section 'стенд 2: init, hash-object -w, cat-file в хранилище minigit'

STORE=$ROOT/store
"$BIN" init "$STORE" > "$OUT" 2> "$ERR"
check_rc 'init: код 0' "$?" 0
[ -f "$STORE/objects.idx" ]; check_condition 'init: objects.idx создан' $?
[ -f "$STORE/objects.bin" ]; check_condition 'init: objects.bin создан' $?
[ ! -s "$STORE/objects.idx" ]; check_condition 'init: objects.idx пуст' $?
[ ! -s "$STORE/objects.bin" ]; check_condition 'init: objects.bin пуст' $?
[ -d "$STORE/refs" ]; check_condition 'init: каталог refs/' $?
[ -z "$(ls -A "$STORE/refs")" ]; check_condition 'init: каталог refs/ пуст' $?
[ -f "$STORE/refs.list" ]; check_condition 'init: refs.list' $?
[ ! -s "$STORE/refs.list" ]; check_condition 'init: refs.list пуст' $?
printf 'ref: refs/heads/main\n' > "$ROOT/head.expected"
same_file 'init: HEAD == "ref: refs/heads/main\n"' "$ROOT/head.expected" "$STORE/HEAD"

WRITTEN=''
for f in empty.bin text.txt big.bin bound64.bin; do
    g=$(git -C "$REPO" hash-object "$f")
    m=$(MINIGIT_DIR="$STORE" "$BIN" hash-object -w "$REPO/$f")
    same_str "hash-object -w $f == git" "$g" "$m"
    WRITTEN="$WRITTEN $g"
done
nlines=$(wc -l < "$STORE/objects.idx" | tr -d " ")
same_str 'в objects.idx 4 строки' '4' "$nlines"
nbad=$(grep -cvE '^[0-9a-f]{40} [1-4] [0-9]+ [0-9]+$' "$STORE/objects.idx" || true)
same_str 'каждая строка objects.idx по формату' '0' "$nbad"

# Повторная запись существующего объекта не плодит строк.
MINIGIT_DIR="$STORE" "$BIN" hash-object -w "$REPO/text.txt" > /dev/null
nlines2=$(wc -l < "$STORE/objects.idx" | tr -d " ")
same_str 'повторный hash-object -w не добавляет строку' "$nlines2" "$nlines"

for sha in $WRITTEN; do
    g=$(git -C "$REPO" cat-file -t "$sha")
    m=$(MINIGIT_DIR="$STORE" "$BIN" cat-file -t "$sha")
    same_str "cat-file -t $sha" "$g" "$m"
    g=$(git -C "$REPO" cat-file -s "$sha")
    m=$(MINIGIT_DIR="$STORE" "$BIN" cat-file -s "$sha")
    same_str "cat-file -s $sha" "$g" "$m"
    git -C "$REPO" cat-file -p "$sha" > "$ROOT/git.p"
    MINIGIT_DIR="$STORE" "$BIN" cat-file -p "$sha" > "$ROOT/minigit.p" 2> "$ERR"
    check_rc "cat-file -p $sha: код 0" "$?" 0
    same_file "cat-file -p $sha == git" "$ROOT/git.p" "$ROOT/minigit.p"
done

# Хранилище текущего каталога: без MINIGIT_DIR (store_dir() = ".").
m=$(cd "$STORE" && "$BIN" hash-object -w "$REPO/one.bin")
g=$(git -C "$REPO" hash-object one.bin)
same_str 'hash-object -w в текущем каталоге (без MINIGIT_DIR)' "$g" "$m"
git -C "$REPO" cat-file -p "$g" > "$ROOT/git.p"
(cd "$STORE" && "$BIN" cat-file -p "$g") > "$ROOT/minigit.p" 2> "$ERR"
check_rc 'cat-file -p в текущем каталоге: код 0' "$?" 0
same_file 'cat-file -p в текущем каталоге == git' "$ROOT/git.p" "$ROOT/minigit.p"

sum=$(awk '{s+=$4} END{print s+0}' "$STORE/objects.idx")
bsize=$(stat -c %s "$STORE/objects.bin")
same_str 'objects.bin = сумма размеров из индекса' "$sum" "$bsize"

# ------------------------------------- стенд 3: хранилище сервера (make_store)
section 'стенд 3: хранилище make_store.py — -t/-s/-p каждого объекта'

SERVER_STORE=$ROOT/server_store
if [ -f "$MAKE_STORE" ]; then
    python3 "$MAKE_STORE" "$REPO" "$SERVER_STORE" > "$ROOT/make_store.log" 2>&1
    check_rc 'make_store.py: код 0' "$?" 0
    [ -s "$SERVER_STORE/objects.idx" ]; check_condition 'make_store.py: индекс не пуст' $?
    [ -s "$SERVER_STORE/objects.bin" ]; check_condition 'make_store.py: bin не пуст' $?

    git -C "$REPO" cat-file --batch-all-objects \
        --batch-check='%(objectname) %(objecttype)' > "$ROOT/all.txt"
    check_condition 'git перечислил объекты' $?
    printf 'объектов в хранилище сервера: %s\n' "$(wc -l < "$ROOT/all.txt")"

    while read -r sha type; do
        m=$(MINIGIT_DIR="$SERVER_STORE" "$BIN" cat-file -t "$sha")
        same_str "make_store: cat-file -t $sha ($type)" "$type" "$m"
        g=$(git -C "$REPO" cat-file -s "$sha")
        m=$(MINIGIT_DIR="$SERVER_STORE" "$BIN" cat-file -s "$sha")
        same_str "make_store: cat-file -s $sha" "$g" "$m"
        git -C "$REPO" cat-file -p "$sha" > "$ROOT/git.p"
        MINIGIT_DIR="$SERVER_STORE" "$BIN" cat-file -p "$sha" > "$ROOT/minigit.p" 2> "$ERR"
        check_rc "make_store: cat-file -p $sha: код 0" "$?" 0
        same_file "make_store: cat-file -p $sha == git" "$ROOT/git.p" "$ROOT/minigit.p"
    done < "$ROOT/all.txt"

    # Отсутствующий объект — 128 и сообщение на stderr, текст сверяем с git.
    for action in '-t' '-s' '-p'; do
        git -C "$REPO" cat-file "$action" "$MISS" > "$OUT" 2> "$ROOT/git.err"
        grc=$?
        MINIGIT_DIR="$SERVER_STORE" "$BIN" cat-file "$action" "$MISS" \
            > "$OUT" 2> "$ROOT/minigit.err"
        mrc=$?
        check_rc "cat-file $action отсутствующего: код 128, как у git" "$mrc" "$grc"
        same_file "cat-file $action отсутствующего: stderr дословно как git" \
            "$ROOT/git.err" "$ROOT/minigit.err"
    done
    git -C "$REPO" cat-file -t deadbeef > "$OUT" 2> "$ROOT/git.err"
    grc=$?
    MINIGIT_DIR="$SERVER_STORE" "$BIN" cat-file -t deadbeef > "$OUT" 2> "$ROOT/minigit.err"
    mrc=$?
    check_rc 'cat-file -t не-40-hex: код 128, как у git' "$mrc" "$grc"
    same_file 'cat-file -t не-40-hex: stderr дословно как git' \
        "$ROOT/git.err" "$ROOT/minigit.err"

    # --batch побайтно против git; в списке есть и отсутствующий объект.
    git -C "$REPO" cat-file --batch-all-objects \
        --batch-check='%(objectname)' > "$ROOT/shas.txt"
    printf '%s\n' "$MISS" >> "$ROOT/shas.txt"
    printf 'zzz\n' >> "$ROOT/shas.txt"
    MINIGIT_DIR="$SERVER_STORE" "$BIN" cat-file --batch \
        < "$ROOT/shas.txt" > "$ROOT/minigit.batch" 2> "$ERR"
    check_rc 'cat-file --batch: код 0' "$?" 0
    git -C "$REPO" cat-file --batch \
        < "$ROOT/shas.txt" > "$ROOT/git.batch" 2> "$ROOT/git.batch.err"
    same_file 'cat-file --batch == git cat-file --batch' \
        "$ROOT/git.batch" "$ROOT/minigit.batch"
else
    printf 'FAIL: нет %s\n' "$MAKE_STORE"
    checks=$((checks + 1))
    fails=$((fails + 1))
fi

printf 'INFO: нет объекта: -t/-s — "fatal: git cat-file: could not get object info", -p —\n'
printf '      "fatal: Not a valid object name <sha>"; оба текста повторяем дословно (сверено выше)\n'

# ---------------------------------------------------------------- стенд 4: отказы
section 'стенд 4: отказы и коды выхода'

cp "$STORE/objects.idx" "$ROOT/idx.before"
cp "$STORE/HEAD" "$ROOT/head.before"
"$BIN" init "$STORE" > "$OUT" 2> "$ERR"
check_rc 'init поверх непустого хранилища: код 1' "$?" 1
[ -s "$ERR" ]; check_condition 'init поверх непустого: сообщение на stderr' $?
same_file 'init поверх непустого: objects.idx не тронут' \
    "$ROOT/idx.before" "$STORE/objects.idx"
same_file 'init поверх непустого: HEAD не тронут' \
    "$ROOT/head.before" "$STORE/HEAD"

EMPTYDIR=$ROOT/empty
mkdir -p "$EMPTYDIR"
(cd "$EMPTYDIR" && "$BIN" cat-file -t "$HEAD_SHA") > "$OUT" 2> "$ERR"
check_rc 'cat-file без хранилища: код 128' "$?" 128
(cd "$EMPTYDIR" && "$BIN" hash-object -w "$REPO/text.txt") > "$OUT" 2> "$ERR"
check_rc 'hash-object -w без хранилища: код 128' "$?" 128

"$BIN" hash-object -t bogus "$REPO/text.txt" > "$OUT" 2> "$ERR"
check_rc 'hash-object -t bogus: код 129 (спека среза)' "$?" 129
contains 'hash-object -t bogus: usage на stderr' "$ERR" 'usage: minigit hash-object'

"$BIN" hash-object --bogus "$REPO/text.txt" > "$OUT" 2> "$ERR"
check_rc 'hash-object --bogus: код 129' "$?" 129
contains 'hash-object --bogus: unknown option' "$ERR" 'unknown option'

"$BIN" cat-file --bogus x > "$OUT" 2> "$ERR"
check_rc 'cat-file --bogus: код 129' "$?" 129
contains 'cat-file --bogus: unknown option' "$ERR" 'unknown option'

"$BIN" cat-file > "$OUT" 2> "$ERR"
check_rc 'cat-file без действия: код 129' "$?" 129
"$BIN" cat-file -t > "$OUT" 2> "$ERR"
check_rc 'cat-file -t без объекта: код 129' "$?" 129
"$BIN" cat-file -t -s "$HEAD_SHA" > "$OUT" 2> "$ERR"
check_rc 'cat-file -t -s: код 129' "$?" 129
"$BIN" hash-object > "$OUT" 2> "$ERR"
check_rc 'hash-object без файла: код 129' "$?" 129
"$BIN" init > "$OUT" 2> "$ERR"
check_rc 'init без каталога: код 129' "$?" 129
"$BIN" hash-object "$ROOT/nosuchfile" > "$OUT" 2> "$ERR"
check_rc 'hash-object несуществующего файла: код 128' "$?" 128
contains 'hash-object несуществующего файла: could not open' "$ERR" 'could not open'

# ------------------------------- стенд 5: синтетический индекс (коллизии)
section 'стенд 5: синтетическое хранилище — коллизии и повторный SHA'

# Строки индекса с общим гнездом: у всех SHA совпадают младшие 12 бит первых
# 8 байт (три общих hex-цифры), поэтому при любом n <= 12 все строки ложатся
# в одно гнездо и пробирование идёт по всему кластеру. Тела — настоящие
# байты, SHA в индексе синтетические: cat-file хеш объекта не пересчитывает.
# Последняя строка — точный повтор первого SHA со своим смещением: таблица
# обязана оставить первое вхождение (второй раз SHA не вставляется), и
# cat-file обязан показать тело первой строки.
COLL=$ROOT/coll_store
mkdir -p "$COLL"
python3 - "$COLL" <<'PYSCRIPT'
import os
import sys

store = sys.argv[1]
rows = []
bodies = []
offset = 0
for index in range(20):
    body = ("collision body %d\n" % index).encode("ascii")
    sha_hex = "%013x0a5%024x" % (index + 1, index * 7919 + 1)
    rows.append((sha_hex, 3, offset, len(body)))
    bodies.append(body)
    offset += len(body)
rows.append((rows[0][0], 3, 0, len(bodies[0])))
data = b"".join(bodies)
with open(os.path.join(store, "objects.bin"), "wb") as handle:
    handle.write(data)
with open(os.path.join(store, "objects.idx"), "w", encoding="ascii") as handle:
    for sha_hex, kind, row_offset, size in rows:
        handle.write("%s %d %d %d\n" % (sha_hex, kind, row_offset, size))
first = {}
for sha_hex, kind, row_offset, size in rows:
    first.setdefault(sha_hex, (kind, row_offset, size))
with open(os.path.join(store, "expect.txt"), "w", encoding="ascii") as handle:
    for index, (sha_hex, kind, row_offset, size) in enumerate(rows):
        kind_first, offset_first, size_first = first[sha_hex]
        body = data[offset_first:offset_first + size_first]
        with open(os.path.join(store, "body_%d.expected" % index),
                  "wb") as out:
            out.write(body)
        handle.write("%s %d %d\n" % (sha_hex, index, size_first))
batch = []
for sha_hex, kind, row_offset, size in rows:
    kind_first, offset_first, size_first = first[sha_hex]
    batch.append(("%s blob %d\n" % (sha_hex, size_first)).encode("ascii"))
    batch.append(data[offset_first:offset_first + size_first])
    batch.append(b"\n")
with open(os.path.join(store, "batch.expected"), "wb") as handle:
    handle.write(b"".join(batch))
with open(os.path.join(store, "shas.txt"), "w", encoding="ascii") as handle:
    handle.write("\n".join(row[0] for row in rows) + "\n")
PYSCRIPT
check_condition 'синтетическое хранилище собрано' $?

while read -r sha_hex index size; do
    m=$(MINIGIT_DIR="$COLL" "$BIN" cat-file -s "$sha_hex")
    same_str "коллизии: cat-file -s $sha_hex (строка $index)" "$size" "$m"
    same_str "коллизии: cat-file -t $sha_hex (строка $index)" 'blob' \
        "$(MINIGIT_DIR="$COLL" "$BIN" cat-file -t "$sha_hex")"
    MINIGIT_DIR="$COLL" "$BIN" cat-file -p "$sha_hex" > "$ROOT/coll.got" 2> "$ERR"
    check_rc "коллизии: cat-file -p $sha_hex (строка $index): код 0" "$?" 0
    same_file "коллизии: cat-file -p $sha_hex (строка $index)" \
        "$COLL/body_$index.expected" "$ROOT/coll.got"
done < "$COLL/expect.txt"

MINIGIT_DIR="$COLL" "$BIN" cat-file --batch < "$COLL/shas.txt" \
    > "$ROOT/coll.batch" 2> "$ERR"
check_rc 'коллизии: cat-file --batch: код 0' "$?" 0
same_file 'коллизии: --batch == строки индекса с телами' \
    "$COLL/batch.expected" "$ROOT/coll.batch"

# ------------------- повторная запись объекта: odb_put не зовётся дважды
section 'стенд 6: повтор hash-object -w — одна строка индекса и одно тело'

# odb_put сам повторы не отсеивает (он дописывает тело и строку), поэтому
# minigit сначала спрашивает хеш-таблицу: объект уже есть — odb_put не
# зовётся вовсе. В objects.idx остаётся одна строка и одно тело, cat-file
# видит один и тот же объект.
REPEAT=$ROOT/repeat_store
"$BIN" init "$REPEAT" > "$OUT" 2> "$ERR"
check_rc 'повтор: init: код 0' "$?" 0
sha_one=$(MINIGIT_DIR="$REPEAT" "$BIN" hash-object -w "$REPO/text.txt")
sha_two=$(MINIGIT_DIR="$REPEAT" "$BIN" hash-object -w "$REPO/text.txt")
same_str 'повтор: hash-object -w дважды даёт ту же SHA' "$sha_one" "$sha_two"
same_str 'повтор: в индексе одна строка' '1' \
    "$(wc -l < "$REPEAT/objects.idx" | tr -d ' ')"
same_str 'повтор: строк с этой SHA одна' '1' \
    "$(grep -c "^$sha_one " "$REPEAT/objects.idx" || true)"
git -C "$REPO" cat-file -p "$sha_one" > "$ROOT/repeat.expected"
MINIGIT_DIR="$REPEAT" "$BIN" cat-file -p "$sha_one" > "$ROOT/repeat.got" 2> "$ERR"
check_rc 'повтор: cat-file -p после повторной записи: код 0' "$?" 0
same_file 'повтор: тело не задвоилось и равно git' \
    "$ROOT/repeat.expected" "$ROOT/repeat.got"
same_str 'повтор: objects.bin равен размеру тела из индекса' \
    "$(awk '{s+=$4} END{print s+0}' "$REPEAT/objects.idx")" \
    "$(stat -c %s "$REPEAT/objects.bin")"

# ==================== срез minigit-2: ссылки и история (только чтение) ======

# Сверка «мини-гит против git»: код выхода, stdout и stderr дословно.
same_cmd() { # label store repo args...
    local label="$1" store="$2" repo="$3"
    shift 3
    MINIGIT_DIR="$store" "$BIN" "$@" > "$ROOT/mg.out" 2> "$ROOT/mg.err"
    local mrc=$?
    git -C "$repo" "$@" > "$ROOT/git.out" 2> "$ROOT/git.err"
    local grc=$?
    check_rc "$label: код выхода" "$mrc" "$grc"
    same_file "$label: stdout" "$ROOT/git.out" "$ROOT/mg.out"
    same_file "$label: stderr" "$ROOT/git.err" "$ROOT/mg.err"
}

# Отказ «не поддержано»: код 129 и сообщение на stderr.
refused() { # label store args...
    local label="$1" store="$2"
    shift 2
    MINIGIT_DIR="$store" "$BIN" "$@" > "$ROOT/mg.out" 2> "$ROOT/mg.err"
    check_rc "$label: код 129" "$?" 129
    contains "$label: сообщение" "$ROOT/mg.err" 'is not supported by minigit'
}

# Хранилище формата сервера: объекты make_store.py, ссылки — как в сервере.
make_refs_store() { # repo dest [packed]
    local repo="$1" dest="$2" mode="${3:-loose}" sha name
    python3 "$MAKE_STORE" "$repo" "$dest" > "$ROOT/make_store.log" 2>&1 \
        || return 1
    # Утверждение стенда: make_store.py ссылок не переносит вообще.
    if [ -e "$dest/refs.list" ] || [ -e "$dest/packed-refs" ] \
        || [ -e "$dest/HEAD" ]; then
        return 1
    fi
    rm -rf "$dest/refs"
    mkdir -p "$dest/refs"
    git -C "$repo" show-ref > "$dest/.show-ref.tmp" || return 1
    : > "$dest/refs.list"
    while IFS=' ' read -r sha name; do
        [ -n "$sha" ] || continue
        mkdir -p "$dest/$(dirname "$name")"
        printf '%s\n' "$sha" > "$dest/$name"
        printf '%s\t%s\n' "$sha" "$name" >> "$dest/refs.list"
    done < "$dest/.show-ref.tmp"
    rm -f "$dest/.show-ref.tmp"
    cp "$repo/.git/HEAD" "$dest/HEAD"
    if [ "$mode" = packed ]; then
        local work
        work=$ROOT/packwork
        rm -rf "$work"
        cp -a "$repo/.git" "$work"
        git -C "$work" pack-refs --all || return 1
        cp "$work/packed-refs" "$dest/packed-refs"
        rm -rf "$work"
        rm -rf "$dest/refs"
        mkdir -p "$dest/refs"
    fi
    return 0
}

section 'стенд 7: фикстуры истории (как history-1) и хранилища ссылок'

FIX=$ROOT/fixtures
python3 "$SCRIPT_DIR/mkfixture.py" "$FIX" > "$ROOT/fixtures.log" 2>&1
check_condition 'mkfixture.py: код 0' $?
for name in lin merge hist fresh; do
    [ -d "$FIX/$name/.git" ]
    check_condition "фикстура $name собрана" $?
done
LIN=$FIX/lin
MERGE=$FIX/merge
HIST=$FIX/hist
FRESH=$FIX/fresh

for name in lin merge hist; do
    make_refs_store "$FIX/$name" "$ROOT/store_$name"
    check_condition "хранилище ссылок для $name" $?
done
make_refs_store "$HIST" "$ROOT/store_hist_packed" packed
check_condition 'хранилище с packed-refs' $?
make_refs_store "$FRESH" "$ROOT/store_fresh"
check_condition 'хранилище fresh (HEAD на несуществующую ветку)' $?
[ -s "$ROOT/store_hist_packed/packed-refs" ]
check_condition 'packed-refs не пуст' $?
[ -z "$(ls -A "$ROOT/store_hist_packed/refs")" ]
check_condition 'в packed-хранилище свободных файлов ссылок нет' $?
n_refs=$(grep -c '' "$ROOT/store_hist/refs.list" || true)
printf 'ссылок в хранилище hist: %s\n' "$n_refs"
same_str 'refs.list содержит все ссылки репозитория' \
    "$(git -C "$HIST" show-ref | wc -l | tr -d ' ')" "$n_refs"
printf 'INFO: make_store.py ссылок не переносит вовсе (ни refs/, ни HEAD, ни\n'
printf '      refs.list, ни packed-refs) — это проверено выше; стенд дописывает\n'
printf '      их руками по формату сервера (make_fixture.sh/convert_from_worker.py).\n'

# ------------------------------------------------------- check-ref-format
section 'стенд 8: check-ref-format против git (код выхода и тишина)'

for name in refs/heads/main refs/signals/snap/snap-1 refs/tags/v1 main HEAD @ \
            refs/heads/a.lock 'refs/heads/a b' refs/heads/a@b refs/heads/a/./b \
            refs/heads/a/../b refs/heads//x '' refs/heads/x/ refs/heads/x~1 \
            refs/heads/x^1 refs/heads/x:y refs/heads/x?y 'refs/heads/x[y'; do
    MINIGIT_DIR="$ROOT/store_hist" "$BIN" check-ref-format "$name" \
        > "$ROOT/mg.out" 2> "$ROOT/mg.err"
    mrc=$?
    git -C "$HIST" check-ref-format "$name" > "$ROOT/git.out" 2> "$ROOT/git.err"
    grc=$?
    check_rc "check-ref-format [$name]" "$mrc" "$grc"
    same_file "check-ref-format [$name]: stdout пуст, как у git" \
        "$ROOT/git.out" "$ROOT/mg.out"
done
MINIGIT_DIR="$ROOT/store_hist" "$BIN" check-ref-format > "$ROOT/mg.out" 2>&1
check_rc 'check-ref-format без имени: код 129, как у git' "$?" 129
MINIGIT_DIR="$ROOT/store_hist" "$BIN" check-ref-format refs/heads/a refs/heads/b \
    > "$ROOT/mg.out" 2>&1
check_rc 'check-ref-format два имени: код 129, как у git' "$?" 129
refused 'check-ref-format --allow-onelevel (в gitsignals нет)' \
    "$ROOT/store_hist" check-ref-format --allow-onelevel refs/heads/main
refused 'check-ref-format --normalize (в gitsignals нет)' \
    "$ROOT/store_hist" check-ref-format --normalize refs/heads//x
refused 'check-ref-format --branch (в gitsignals нет)' \
    "$ROOT/store_hist" check-ref-format --branch main

# -------------------------------------------------------------- rev-parse
section 'стенд 9: rev-parse против git'

HIST_HEAD=$(git -C "$HIST" rev-parse HEAD)
HIST_MID=$(git -C "$HIST" rev-parse refs/heads/release)
HIST_TREE=$(git -C "$HIST" rev-parse 'HEAD^{tree}')
STORE_H=$ROOT/store_hist

same_cmd 'rev-parse HEAD' "$STORE_H" "$HIST" rev-parse HEAD
same_cmd 'rev-parse refs/heads/main' "$STORE_H" "$HIST" rev-parse refs/heads/main
same_cmd 'rev-parse main (сокращённое имя ветки)' "$STORE_H" "$HIST" rev-parse main
same_cmd 'rev-parse release' "$STORE_H" "$HIST" rev-parse release
same_cmd 'rev-parse v1 (annotated tag)' "$STORE_H" "$HIST" rev-parse v1
same_cmd 'rev-parse light (lightweight tag)' "$STORE_H" "$HIST" rev-parse light
same_cmd 'rev-parse origin/main (refs/remotes)' "$STORE_H" "$HIST" rev-parse origin/main
same_cmd 'rev-parse refs/remotes/origin/main' "$STORE_H" "$HIST" rev-parse refs/remotes/origin/main
same_cmd 'rev-parse --verify HEAD' "$STORE_H" "$HIST" rev-parse --verify HEAD
same_cmd 'rev-parse --verify refs/heads/topic/x' "$STORE_H" "$HIST" rev-parse --verify refs/heads/topic/x
same_cmd 'rev-parse --verify -q HEAD' "$STORE_H" "$HIST" rev-parse --verify -q HEAD
same_cmd 'rev-parse --quiet HEAD' "$STORE_H" "$HIST" rev-parse --quiet HEAD
same_cmd 'rev-parse --verify -q отсутствующей ссылки' \
    "$STORE_H" "$HIST" rev-parse --verify -q refs/heads/nosuch
same_cmd 'rev-parse --verify отсутствующей ссылки' \
    "$STORE_H" "$HIST" rev-parse --verify refs/heads/nosuch
same_cmd 'rev-parse отсутствующего имени' "$STORE_H" "$HIST" rev-parse nosuch
same_cmd 'rev-parse --verify -q полного 40 hex без объекта' \
    "$STORE_H" "$HIST" rev-parse --verify -q 0123456789012345678901234567890123456789
same_cmd 'rev-parse полного 40 hex' "$STORE_H" "$HIST" rev-parse "$HIST_MID"
same_cmd 'rev-parse HEAD^{tree}' "$STORE_H" "$HIST" rev-parse 'HEAD^{tree}'
same_cmd 'rev-parse refs/heads/main^{tree}' "$STORE_H" "$HIST" rev-parse 'refs/heads/main^{tree}'
same_cmd 'rev-parse двух аргументов' "$STORE_H" "$HIST" rev-parse HEAD main
same_cmd 'rev-parse без аргументов' "$STORE_H" "$HIST" rev-parse
same_cmd 'rev-parse --verify без аргумента' "$STORE_H" "$HIST" rev-parse --verify
same_cmd 'rev-parse --verify двух аргументов' "$STORE_H" "$HIST" rev-parse --verify HEAD main
same_cmd 'rev-parse -- HEAD (пути после --)' "$STORE_H" "$HIST" rev-parse -- HEAD
same_cmd 'rev-parse --verify -- HEAD' "$STORE_H" "$HIST" rev-parse --verify -- HEAD
same_cmd 'rev-parse --verify -q -- HEAD' "$STORE_H" "$HIST" rev-parse --verify -q -- HEAD
same_cmd 'rev-parse --verify HEAD --' "$STORE_H" "$HIST" rev-parse --verify HEAD --

# Символический HEAD на несуществующую ветку (fresh branch) — как у git.
same_cmd 'fresh: rev-parse HEAD (unborn)' "$ROOT/store_fresh" "$FRESH" rev-parse HEAD
same_cmd 'fresh: rev-parse --verify HEAD' "$ROOT/store_fresh" "$FRESH" rev-parse --verify HEAD
same_cmd 'fresh: rev-parse --verify -q HEAD' "$ROOT/store_fresh" "$FRESH" rev-parse --verify -q HEAD
same_cmd 'fresh: rev-parse --quiet HEAD' "$ROOT/store_fresh" "$FRESH" rev-parse --quiet HEAD
same_cmd 'fresh: rev-parse main' "$ROOT/store_fresh" "$FRESH" rev-parse main
printf 'INFO: git 2.53.0 на несуществующую символическую HEAD отвечает 128 и\n'
printf '      "fatal: Needed a single revision" (--verify) или сначала печатает\n'
printf '      аргумент и "fatal: ambiguous argument ..." (без --verify); с -q — код 1.\n'
printf '      Всё три формы повторены дословно, сверено выше.\n'

# Символический HEAD: в хранилище он разрешается через refs.list/refs/.
printf 'ref: refs/heads/main\n' > "$ROOT/head.expected"
same_file 'HEAD хранилища — символическая ссылка' \
    "$ROOT/head.expected" "$ROOT/store_hist/HEAD"

refused 'rev-parse HEAD~1 (переход к родителю)' "$STORE_H" rev-parse 'HEAD~1'
refused 'rev-parse <rev>:<path>' "$STORE_H" rev-parse 'HEAD:snap.map'
refused 'rev-parse v1^{tree} (цель тега)' "$STORE_H" rev-parse 'v1^{tree}'
refused 'rev-parse --short (в gitsignals нет)' "$STORE_H" rev-parse --short HEAD

# ---------------------------------------------------------- for-each-ref
section 'стенд 10: for-each-ref против git'

same_cmd 'for-each-ref: формат по умолчанию' "$STORE_H" "$HIST" for-each-ref
same_cmd 'for-each-ref --format=%(refname)' "$STORE_H" "$HIST" \
    for-each-ref --format='%(refname)'
same_cmd 'for-each-ref --format=%(refname) %(objectname)' "$STORE_H" "$HIST" \
    for-each-ref --format='%(refname) %(objectname)'
same_cmd 'for-each-ref --format=%(refname:short)' "$STORE_H" "$HIST" \
    for-each-ref --format='%(refname:short)'
same_cmd 'for-each-ref --format=%(objecttype)' "$STORE_H" "$HIST" \
    for-each-ref --format='%(refname) %(objecttype)'
same_cmd 'for-each-ref --format=%(creatordate:unix) по веткам' "$STORE_H" "$HIST" \
    for-each-ref --format='%(refname) %(creatordate:unix)' refs/heads/
same_cmd 'for-each-ref --format=x (счёт строк, как в gitsignals)' \
    "$STORE_H" "$HIST" for-each-ref --format='x' refs/signals/ct/
same_cmd 'for-each-ref: префикс refs/heads/' "$STORE_H" "$HIST" \
    for-each-ref --format='%(refname)' refs/heads/
same_cmd 'for-each-ref: префикс без хвостового слэша' "$STORE_H" "$HIST" \
    for-each-ref --format='%(refname)' refs/signals/snap
same_cmd 'for-each-ref: точное имя' "$STORE_H" "$HIST" \
    for-each-ref --format='%(refname)' refs/heads/main
same_cmd 'for-each-ref: шаблон со * в конце' "$STORE_H" "$HIST" \
    for-each-ref --format='%(refname)' 'refs/signals/snap/snap-*'
same_cmd 'for-each-ref: шаблон со * в середине' "$STORE_H" "$HIST" \
    for-each-ref --format='%(refname)' 'refs/signals/*/snap-1'
same_cmd 'for-each-ref: шаблон со * не переходит через слэш' "$STORE_H" "$HIST" \
    for-each-ref --format='%(refname)' 'refs/*'
same_cmd 'for-each-ref: шаблон ?' "$STORE_H" "$HIST" \
    for-each-ref --format='%(refname)' 'refs/heads/mai?'
same_cmd 'for-each-ref: два шаблона (объединение)' "$STORE_H" "$HIST" \
    for-each-ref --format='%(refname)' refs/heads/ refs/tags/
same_cmd 'for-each-ref: несуществующий префикс' "$STORE_H" "$HIST" \
    for-each-ref --format='%(refname)' refs/heads/nosuch/
same_cmd 'for-each-ref: --count=1' "$STORE_H" "$HIST" \
    for-each-ref --count=1 --format='%(refname)'
same_cmd 'for-each-ref: --count=0 (без предела)' "$STORE_H" "$HIST" \
    for-each-ref --count=0 --format='%(refname)'
same_cmd 'for-each-ref: --sort=refname' "$STORE_H" "$HIST" \
    for-each-ref --sort=refname --format='%(refname)'
same_cmd 'for-each-ref: --sort=-refname' "$STORE_H" "$HIST" \
    for-each-ref --sort=-refname --format='%(refname)'
same_cmd 'for-each-ref: --sort=-committerdate --count=1 (как gitsignals)' \
    "$STORE_H" "$HIST" \
    for-each-ref --sort=-committerdate --count=1 --format='%(refname)' refs/signals/snap/
same_cmd 'for-each-ref: --sort=committerdate по тегам (пустые ключи)' \
    "$STORE_H" "$HIST" for-each-ref --sort=committerdate --format='%(refname)' refs/tags/
same_cmd 'for-each-ref: --points-at=<sha> по веткам' \
    "$ROOT/store_hist" "$HIST" for-each-ref --points-at="$HIST_MID" \
    --format='%(refname)' refs/heads/
same_cmd 'for-each-ref: unknown field name' "$STORE_H" "$HIST" \
    for-each-ref --format='%(nosuchatom)'
same_cmd 'for-each-ref: unknown sort key' "$STORE_H" "$HIST" \
    for-each-ref --sort=nosuchfield

for value in nosuch -1; do
    MINIGIT_DIR="$STORE_H" "$BIN" for-each-ref "--count=$value" > /dev/null 2>&1
    mrc=$?
    git -C "$HIST" for-each-ref "--count=$value" > /dev/null 2>&1
    grc=$?
    check_rc "for-each-ref --count=$value: код, как у git" "$mrc" "$grc"
done
refused 'for-each-ref %(objectname:short) (в gitsignals есть)' "$STORE_H" \
    for-each-ref --format='%(objectname:short)'
refused 'for-each-ref %(creatordate) (по умолчанию — не сырой)' "$STORE_H" \
    for-each-ref --format='%(creatordate)'
refused 'for-each-ref %(creatordate:raw)' "$STORE_H" \
    for-each-ref --format='%(creatordate:raw)'
refused 'for-each-ref %(*objectname) (цель тега)' "$STORE_H" \
    for-each-ref --format='%(*objectname)'
refused 'for-each-ref %(creatordate:unix) на тегах' "$STORE_H" \
    for-each-ref --format='%(creatordate:unix)'
refused 'for-each-ref --points-at с annotated тегами' "$STORE_H" \
    for-each-ref --points-at="$HIST_HEAD" --format='%(refname)'

# --------------------------------------------------------------- rev-list
section 'стенд 11: rev-list против git (порядок, --count, --parents, диапазоны)'

for name in lin merge hist; do
    store=$ROOT/store_$name
    repo=$FIX/$name
    same_cmd "$name: rev-list HEAD" "$store" "$repo" rev-list HEAD
    same_cmd "$name: rev-list --count HEAD" "$store" "$repo" rev-list --count HEAD
    same_cmd "$name: rev-list --parents HEAD" "$store" "$repo" rev-list --parents HEAD
    same_cmd "$name: rev-list --parents -n1 HEAD" "$store" "$repo" \
        rev-list --parents -n1 HEAD
    same_cmd "$name: rev-list -n 2 HEAD" "$store" "$repo" rev-list -n 2 HEAD
    same_cmd "$name: rev-list --max-count=2 HEAD" "$store" "$repo" \
        rev-list --max-count=2 HEAD
done

same_cmd 'hist: rev-list main release' "$STORE_H" "$HIST" rev-list main release
same_cmd 'hist: rev-list --count main release' "$STORE_H" "$HIST" \
    rev-list --count main release
same_cmd 'hist: rev-list --count release..main' "$STORE_H" "$HIST" \
    rev-list --count release..main
same_cmd 'hist: rev-list release..main' "$STORE_H" "$HIST" rev-list release..main
same_cmd 'hist: rev-list --count main..release' "$STORE_H" "$HIST" \
    rev-list --count main..release
same_cmd 'hist: rev-list ^release main' "$STORE_H" "$HIST" rev-list ^release main
same_cmd 'hist: rev-list --parents main feature' "$STORE_H" "$HIST" \
    rev-list --parents main feature
same_cmd 'hist: rev-list --count --max-count=5 HEAD' "$STORE_H" "$HIST" \
    rev-list --count --max-count=5 HEAD
same_cmd 'hist: rev-list -n 0 HEAD' "$STORE_H" "$HIST" rev-list -n 0 HEAD
same_cmd 'hist: rev-list несуществующего' "$STORE_H" "$HIST" rev-list nosuch
same_cmd 'hist: rev-list --count несуществующего' "$STORE_H" "$HIST" \
    rev-list --count nosuch
same_cmd 'hist: rev-list --max-count=nosuch' "$STORE_H" "$HIST" \
    rev-list --max-count=nosuch HEAD
same_cmd 'merge: rev-list (octopus и перекос часов)' "$ROOT/store_merge" "$MERGE" \
    rev-list HEAD
same_cmd 'merge: rev-list --parents (порядок родителей)' "$ROOT/store_merge" \
    "$MERGE" rev-list --parents HEAD
same_cmd 'merge: rev-list --count first second' "$ROOT/store_merge" "$MERGE" \
    rev-list --count first second
same_cmd 'hist: rev-list дерева (git молча пропускает не-коммит)' \
    "$STORE_H" "$HIST" rev-list 'HEAD^{tree}'
refused 'hist: rev-list annotated тега (нужна цель тега)' "$STORE_H" \
    rev-list v1

# packed-refs: те же ответы, что у свободных файлов
same_cmd 'packed: rev-parse HEAD' "$ROOT/store_hist_packed" "$HIST" rev-parse HEAD
same_cmd 'packed: rev-parse main' "$ROOT/store_hist_packed" "$HIST" rev-parse main
same_cmd 'packed: rev-parse v1' "$ROOT/store_hist_packed" "$HIST" rev-parse v1
same_cmd 'packed: for-each-ref' "$ROOT/store_hist_packed" "$HIST" for-each-ref
same_cmd 'packed: for-each-ref --format=%(refname:short)' \
    "$ROOT/store_hist_packed" "$HIST" for-each-ref --format='%(refname:short)'
same_cmd 'packed: rev-list HEAD' "$ROOT/store_hist_packed" "$HIST" rev-list HEAD
same_cmd 'packed: rev-list --count HEAD' "$ROOT/store_hist_packed" "$HIST" \
    rev-list --count HEAD

# ------------------------------------- формы вызовов из gitsignals.sh
section 'стенд 12: формы вызовов gitsignals.sh через мини-гит против git'

printf 'INFO: разведка — tools/gitsignals_usage.py, лог build/gitsignals_usage.log.\n'
printf '      Ниже каждая найденная форма выполняется мини-гитом на том же\n'
printf '      хранилище и сверяется с git дословно.\n'

GS=$ROOT/store_hist
GS_HEAD=$(git -C "$HIST" rev-parse HEAD)
GS_NODE=$(git -C "$HIST" rev-parse refs/signals/node/todo__1)
GS_SNAP=$(git -C "$HIST" rev-parse refs/signals/snap/snap-2)

# 1. check-ref-format "refs/signals/snap/$name" 2>/dev/null
for name in ok-1 'bad name' 'a.lock'; do
    MINIGIT_DIR="$GS" "$BIN" check-ref-format "refs/signals/snap/$name" \
        > "$ROOT/mg.out" 2> "$ROOT/mg.err"
    mrc=$?
    git -C "$HIST" check-ref-format "refs/signals/snap/$name" \
        > "$ROOT/git.out" 2> "$ROOT/git.err"
    grc=$?
    check_rc "gitsignals: check-ref-format snap/$name" "$mrc" "$grc"
done

# 2. rev-parse --verify -q "refs/signals/snap/$name"
same_cmd 'gitsignals: rev-parse --verify -q снапшота' "$GS" "$HIST" \
    rev-parse --verify -q refs/signals/snap/snap-1
same_cmd 'gitsignals: rev-parse --verify -q отсутствующего снапшота' \
    "$GS" "$HIST" rev-parse --verify -q refs/signals/snap/nosuch

# 3. rev-parse "$oid^{tree}"
same_cmd 'gitsignals: rev-parse $oid^{tree}' "$GS" "$HIST" \
    rev-parse "$GS_NODE^{tree}"

# 4. for-each-ref --format='%(refname) %(objectname)' <префикс>
same_cmd 'gitsignals: for-each-ref refs/signals/' "$GS" "$HIST" \
    for-each-ref --format='%(refname) %(objectname)' refs/signals/
same_cmd 'gitsignals: for-each-ref refs/signals/node/' "$GS" "$HIST" \
    for-each-ref --format='%(refname) %(objectname)' refs/signals/node/
same_cmd 'gitsignals: for-each-ref refs/signals/ct/' "$GS" "$HIST" \
    for-each-ref --format='%(refname) %(objectname)' refs/signals/ct/
same_cmd 'gitsignals: for-each-ref refs/signals/archive/' "$GS" "$HIST" \
    for-each-ref --format='%(refname)' refs/signals/archive/
same_cmd 'gitsignals: for-each-ref refs/signals/archive/ --sort=refname' \
    "$GS" "$HIST" for-each-ref --sort=refname --format='%(refname)' refs/signals/archive/
same_cmd 'gitsignals: for-each-ref шаблон со * в середине' "$GS" "$HIST" \
    for-each-ref --format='%(refname)' 'refs/signals/*/snap-1'
same_cmd 'gitsignals: for-each-ref refs/signals/dct/ck.* ' "$GS" "$HIST" \
    for-each-ref --format='%(refname)' 'refs/signals/dct/ck.*'

# 5. for-each-ref --sort=-committerdate --count=1 ... refs/signals/snap/
same_cmd 'gitsignals: последний снапшот (--sort=-committerdate --count=1)' \
    "$GS" "$HIST" for-each-ref --sort=-committerdate --count=1 \
    --format='%(refname)' refs/signals/snap/

# 6. for-each-ref --format='x' ... | wc -l
same_cmd 'gitsignals: счёт ct-веток (--format=x)' "$GS" "$HIST" \
    for-each-ref --format='x' refs/signals/ct/

# 7. rev-list --parents -n1 "$oid" | wc -w
same_cmd 'gitsignals: rev-list --parents -n1' "$GS" "$HIST" \
    rev-list --parents -n1 "$GS_SNAP"

# 8. rev-list --max-count="${2:-16}" "${HEADS[$1]}"
same_cmd 'gitsignals: rev-list --max-count=16' "$GS" "$HIST" \
    rev-list --max-count=16 "$GS_NODE"

# 9. rev-list --count "${A}..${B}"
same_cmd 'gitsignals: rev-list --count A..B' "$GS" "$HIST" \
    rev-list --count "$GS_SNAP..$GS_HEAD"
same_cmd 'gitsignals: rev-list --count B..A (откат)' "$GS" "$HIST" \
    rev-list --count "$GS_HEAD..$GS_SNAP"

# 10. for-each-ref --format='%(refname:short) %(objectname:short)' — форма
#     есть в gitsignals (команда «snaps»), но %(objectname:short) ядро не
#     умеет: документированный отказ, а не молча другой вывод.
refused 'gitsignals: %(objectname:short) в команде snaps' "$GS" \
    for-each-ref --format='%(refname:short) %(objectname:short)' refs/signals/snap/
same_cmd 'gitsignals: %(refname:short) без %(objectname:short)' "$GS" "$HIST" \
    for-each-ref --format='%(refname:short)' refs/signals/snap/
printf '%s\n' 'INFO: форма «snaps» из gitsignals (%(refname:short) %(objectname:short))'
printf '%s\n' '      целиком не поддержана: сокращение SHA не считается в ядре.'

# ---------------------------------------------------------------- итог
printf '\n'
if [ "$fails" -eq 0 ]; then
    printf 'PASS: minigit: сверок %d, провалов 0\n' "$checks"
    exit 0
fi
printf 'FAIL: minigit: сверок %d, провалов %d\n' "$checks" "$fails"
exit 1
