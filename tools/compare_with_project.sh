#!/usr/bin/env bash
# Сверка ассемблерного модуля с функциями самого проекта git-on-cloudflare.
# Наша сборка считает значения сама (build/dump), проект считает свои (tsx).
# Совпадение вывода доказывает тождественность на одних и тех же векторах.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PROJECT="${PROJECT:-$HOME/Projects/git-on-cloudflare}"
SRC="$PROJECT/src/worker/git/pack/indexer/inflateCursor.ts"
TSX="$PROJECT/node_modules/.bin/tsx"

if [ ! -f "$SRC" ]; then echo "нет исходника проекта: $SRC" >&2; exit 1; fi
if [ ! -x "$TSX" ]; then echo "нет tsx в проекте: $TSX" >&2; exit 1; fi

PATCHED="$PROJECT/.oracle-patched-inflate.ts"
CHECK="$PROJECT/.oracle-check.mts"
ASM_OUT="$(mktemp)"
PROJ_OUT="$(mktemp)"
cleanup() { rm -f "$PATCHED" "$CHECK" "$ASM_OUT" "$PROJ_OUT"; }
trap cleanup EXIT

# В проекте adler32Update приватная. Копия отличается одной механической правкой:
# добавлено слово export. Логика функции не изменена.
sed 's/^function adler32Update/export function adler32Update/' "$SRC" > "$PATCHED"
if ! grep -q '^export function adler32Update' "$PATCHED"; then
  echo "не удалось подготовить копию модуля проекта" >&2
  exit 1
fi

cat > "$CHECK" <<'TS'
import { crc32Update, crc32Finish, CRC32_INIT } from "./src/worker/git/pack/indexer/inflateCursor.ts";
import { adler32Update } from "./.oracle-patched-inflate.ts";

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
TS

cd "$ROOT"
make -s dump >/dev/null
"$ROOT/build/dump" > "$ASM_OUT"
( cd "$PROJECT" && "$TSX" ./.oracle-check.mts ) > "$PROJ_OUT"

echo "--- значения ассемблерного модуля ---"
cat "$ASM_OUT"
echo "--- значения функций проекта ---"
cat "$PROJ_OUT"
echo "--- сверка ---"
if diff -u "$PROJ_OUT" "$ASM_OUT" > /tmp/oracle-diff.txt; then
  echo "строк сверено: $(grep -c '' "$ASM_OUT")"
  echo "ВЕРДИКТ: совпало полностью"
  exit 0
else
  cat /tmp/oracle-diff.txt
  echo "ВЕРДИКТ: расхождение"
  exit 1
fi
