#!/usr/bin/env bash
# Сверка ассемблерного модуля с функциями самого проекта git-on-cloudflare.
#
# Проверяется двумя путями:
#   1) значения CRC-32 и Adler-32 — нашей сборкой (build/dump) против функций проекта;
#   2) кодирование OFS_DELTA — нашей сборкой (харнесс против векторов из tools/vectors.py)
#      и отдельно векторы против функции проекта encodeOfsDeltaDistance.
# Совпадение обоих выводов и даёт тождественность на этих входах.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PROJECT="${PROJECT:-$HOME/Projects/git-on-cloudflare}"
SRC="$PROJECT/src/worker/git/pack/indexer/inflateCursor.ts"
OFS_SRC="$PROJECT/src/worker/git/pack/packMeta.ts"
TSX="$PROJECT/node_modules/.bin/tsx"

[ -f "$SRC" ] || {
    echo "нет исходника проекта: $SRC" >&2; exit 1
}
[ -f "$OFS_SRC" ] || {
    echo "нет исходника проекта: $OFS_SRC" >&2; exit 1
}
[ -x "$TSX" ] || {
    echo "нет tsx в проекте: $TSX" >&2; exit 1
}

PATCHED="$PROJECT/.oracle-patched-inflate.ts"
CHECK="$PROJECT/.oracle-check.mts"
ASM_OUT="$(mktemp)"
PROJ_OUT="$(mktemp)"
PY_OFS="$(mktemp)"
TS_OFS="$(mktemp)"
cleanup() { rm -f "$PATCHED" "$CHECK" "$ASM_OUT" "$PROJ_OUT" "$PY_OFS" "$TS_OFS"; }
trap cleanup EXIT

# В проекте adler32Update приватная: копия отличается одним словом export, логика не меняется.
sed 's/^function adler32Update/export function adler32Update/' "$SRC" >"$PATCHED"
grep -q '^export function adler32Update' "$PATCHED" || {
    echo "не удалось подготовить копию модуля проекта" >&2; exit 1
}

cat >"$CHECK" <<'TS'
import { crc32Update, crc32Finish, CRC32_INIT } from "./src/worker/git/pack/indexer/inflateCursor.ts";
import { adler32Update } from "./.oracle-patched-inflate.ts";
import { encodeOfsDeltaDistance } from "./src/worker/git/pack/packMeta.ts";

function hex32(value: number): string {
  return (value >>> 0).toString(16).padStart(8, "0");
}

const encoder = new TextEncoder();
const ff512 = new Uint8Array(512).fill(0xff);
const pattern = new Uint8Array(1024);
for (let index = 0; index < 1024; index++) pattern[index] = (index * 7 + 3) & 0xff;

const vectors: Array<[string, Uint8Array, number, number]> = [
  ["empty", new Uint8Array(0), 0, 0],
  ["one_a", encoder.encode("a"), 0, 1],
  ["digits_123456789", encoder.encode("123456789"), 0, 9],
  ["hello_world", encoder.encode("Hello, World!"), 0, 13],
  ["slice_abcdef_1_4", encoder.encode("abcdef"), 1, 4],
  ["ff_512", ff512, 0, 512],
  ["pattern_1024", pattern, 0, 1024],
];

for (const [, data, start, end] of vectors) {
  const crc = crc32Finish(crc32Update(CRC32_INIT, data, start, end));
  const adler = adler32Update(1, data, start, end);
  console.log(hex32(crc) + " " + hex32(adler));
}

const distances = [0, 1, 127, 128, 129, 255, 256, 16511, 16512, 0x7fffff, 0xffffffff];
for (const rel of distances) {
  const encoded = encodeOfsDeltaDistance(rel);
  const bytes = Array.from(encoded).map((byte) => byte.toString(16).padStart(2, "0")).join(" ");
  console.log("  rel=" + String(rel).padEnd(12) + " len=" + encoded.length + " bytes=" + bytes);
}
TS

cd "$ROOT"
make -s dump >/dev/null
"$ROOT/build/dump" >"$ASM_OUT"
(cd "$PROJECT" && "$TSX" ./.oracle-check.mts) >"$PROJ_OUT"

echo "--- CRC и Adler: значения сборки ---"
cat "$ASM_OUT"
echo "--- CRC и Adler: значения функций проекта ---"
head -7 "$PROJ_OUT"
echo "--- сверка CRC и Adler ---"
FAILED=0
if diff -u <(cat "$ASM_OUT") <(head -7 "$PROJ_OUT") >/tmp/oracle-diff.txt; then
    echo "строк сверено: $(grep -c '' "$ASM_OUT")"
    echo "ВЕРДИКТ CRC и Adler: совпало полностью"
else
    cat /tmp/oracle-diff.txt
    echo "ВЕРДИКТ CRC и Adler: расхождение"
    FAILED=1
fi

# OFS_DELTA: векторы из tools/vectors.py против функции проекта.
python3 tools/vectors.py | awk '/^OFS_DELTA:/{flag=1; next} flag' >"$PY_OFS"
tail -n +8 "$PROJ_OUT" >"$TS_OFS"
echo "--- OFS_DELTA: векторы проекта (python) ---"
cat "$PY_OFS"
echo "--- OFS_DELTA: функция проекта ---"
cat "$TS_OFS"
echo "--- сверка OFS_DELTA ---"
if diff -u "$PY_OFS" "$TS_OFS" >/tmp/oracle-ofs-diff.txt; then
    echo "строк сверено: $(grep -c '' "$PY_OFS")"
    echo "ВЕРДИКТ OFS_DELTA: совпало полностью"
else
    cat /tmp/oracle-ofs-diff.txt
    echo "ВЕРДИКТ OFS_DELTA: расхождение"
    FAILED=1
fi

echo "--- сверка ассемблера с векторами ---"
"$ROOT/build/harness" >/dev/null && echo "харнесс: все проверки совпали, код 0" || {
    echo "харнесс: провал"
    FAILED=1
}
exit "$FAILED"
