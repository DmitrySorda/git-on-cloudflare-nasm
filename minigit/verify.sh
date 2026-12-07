#!/usr/bin/env bash
# verify.sh — стенд «мы против git» для minigit (срез 8).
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

# ---------------------------------------------------------------- итог
printf '\n'
if [ "$fails" -eq 0 ]; then
    printf 'PASS: minigit: сверок %d, провалов 0\n' "$checks"
    exit 0
fi
printf 'FAIL: minigit: сверок %d, провалов %d\n' "$checks" "$fails"
exit 1
