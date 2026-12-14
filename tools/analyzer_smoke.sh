#!/bin/bash
# Прогон всех команд minigit для анализаторов времени исполнения (ASan/UBSan, valgrind).
#   tools/analyzer_smoke.sh <minigit-или-обёртка> <рабочий-каталог>
# Печатает в stdout детерминированный журнал (пути нормализованы), по которому
# сравниваются сборки между собой. Ничего не проверяет сама — проверяет вызывающий.
set -u
MG=$1
W=$2
rm -rf "$W" || exit 1
mkdir -p "$W" || exit 1
export GIT_AUTHOR_NAME=t GIT_AUTHOR_EMAIL=t@e GIT_COMMITTER_NAME=t GIT_COMMITTER_EMAIL=t@e
export GIT_AUTHOR_DATE='1700000000 +0000' GIT_COMMITTER_DATE='1700000000 +0000'
export LC_ALL=C TZ=UTC
cd "$W" || exit 1

norm() { sed "s|$W|<W>|g"; }
run() {
    printf '### %s\n' "$*" | norm
    out=$("$MG" "$@" </dev/null 2>&1)
    rc=$?
    printf '%s\n' "$out" | norm
    printf 'rc=%s\n' "$rc"
}
run_in() {
    input=$1; shift
    printf '### <in> %s\n' "$*" | norm
    out=$(printf '%b' "$input" | "$MG" "$@" 2>&1)
    rc=$?
    printf '%s\n' "$out" | norm
    printf 'rc=%s\n' "$rc"
}

# --- подготовка: репозиторий, объекты, два коммита, ссылки ---
run init -q r
printf 'hello\n' >r/a.txt
printf 'world\n' >r/b.txt
printf 'third\n' >r/c.txt
H1=$("$MG" -C r hash-object -w a.txt </dev/null)
H2=$("$MG" -C r hash-object -w b.txt </dev/null)
T=$(printf '100644 blob %s\ta.txt\n100644 blob %s\tb.txt\n' "$H1" "$H2" | "$MG" -C r mktree)
C1=$(printf 'first\n' | "$MG" -C r commit-tree "$T")
C2=$(printf 'second\n' | "$MG" -C r commit-tree "$T" -p "$C1")
"$MG" -C r update-ref refs/heads/main "$C2" </dev/null >/dev/null 2>&1
"$MG" -C r update-ref refs/heads/topic "$C1" </dev/null >/dev/null 2>&1
"$MG" -C r update-ref HEAD "$C2" </dev/null >/dev/null 2>&1

# --- чтение ---
run -C r rev-parse main
run -C r rev-parse --verify main
run -C r rev-parse HEAD
run -C r cat-file -t "$C1"
run -C r cat-file -s "$C1"
run -C r cat-file -p "$C1"
run -C r cat-file -p "$H1"
run -C r cat-file -t "$T"
run -C r check-ref-format refs/heads/ok
run -C r check-ref-format 'refs/heads/bad name'
run -C r for-each-ref
run -C r rev-list --count main
run -C r rev-list main
run -C r log --format=%H main
run -C r merge-base main topic
run -C r merge-base --is-ancestor topic main
run -C r show -s --format=%H%n%T%n%s "$C1"
run -C r ls-tree "$T"
run -C r count-objects
run -C r fsck
run_in "100644 blob $H1\ta.txt\n" -C r mktree
run -C r cat-file --batch-check

# --- упакованный вид ---
run -C r pack-refs --all
run -C r for-each-ref
run -C r update-ref refs/heads/tmp "$C1"
run -C r update-ref -d refs/heads/tmp
run -C r gc
run -C r count-objects
run -C r fsck
run -C r cat-file -p "$C1"
run -C r rev-list --count main
run -C r log --format=%H main
run -C r show -s --format=%H%n%T%n%s "$C1"

# --- запись потоком ---
STREAM='commit refs/heads/imp\ncommitter t <t@e> 1700000000 +0000\ndata 2\nfi\nM 100644 inline nth.txt\ndata 4\nnew\n\n'
run_in "$STREAM" -C r fast-import --quiet
run -C r rev-parse imp
run -C r rev-list --count imp

# --- обмен ---
git init -q --bare "$W/store" >/dev/null 2>&1
"$MG" -C r remote add origin "$W/store" </dev/null >/dev/null 2>&1
run -C r remote -v
run -C r push "$W/store" main
run -C store for-each-ref
run -C r bundle create "$W/b.bundle" main
run -C r fetch "$W/store" main
run -C r reflog expire --expire=now --all
run -C r fsck

# --- конфигурация ---
run -c core.fsync=none -C r fsck
run -c core.compression=6 -C r count-objects

echo 'SMOKE-END'
