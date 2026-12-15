#!/usr/bin/env python3
"""Эталонные векторы модуля.

Значения считаются через zlib, binascii, hashlib и эталонную модель на Python,
а не берутся из памяти. Без --out печатается таблица, с --out дополнительно
генерируется NASM-включаемый файл.
"""
import argparse
import base64
import binascii
import hashlib
import os
import struct
import subprocess
import sys
import tempfile
import zlib


def data_ff_512():
    return bytes([0xFF]) * 512


def data_pattern_1024():
    return bytes([(i * 7 + 3) & 0xFF for i in range(1024)])


VECTORS = [
    ("empty", b"", 0, 0),
    ("one_a", b"a", 0, 1),
    ("digits_123456789", b"123456789", 0, 9),
    ("hello_world", b"Hello, World!", 0, 13),
    ("slice_abcdef_1_4", b"abcdef", 1, 4),
    ("ff_512", data_ff_512(), 0, 512),
    ("pattern_1024", data_pattern_1024(), 0, 1024),
]


def build_rows():
    rows = []
    for name, data, start, end in VECTORS:
        chunk = data[start:end]
        crc = binascii.crc32(chunk) & 0xFFFFFFFF
        adler = zlib.adler32(chunk) & 0xFFFFFFFF
        rows.append({
            "name": name,
            "data": data,
            "start": start,
            "end": end,
            "crc": crc,
            "adler": adler,
        })
    return rows


def print_table(rows):
    header = "%-20s %8s %12s %12s" % ("вектор", "байт", "crc32", "adler32")
    print(header)
    print("-" * len(header))
    for row in rows:
        print("%-20s %8d %12s %12s" % (
            row["name"],
            row["end"] - row["start"],
            "0x%08X" % row["crc"],
            "0x%08X" % row["adler"],
        ))


def emit_inc(rows, path):
    lines = []
    lines.append("; СГЕНЕРИРОВАНО tools/vectors.py — не редактировать вручную")
    lines.append("%%define VECTOR_COUNT %d" % len(rows))
    lines.append("")
    lines.append("section .rodata align=16")
    for index, row in enumerate(rows):
        lines.append("vec_data_%d:" % index)
        blob = row["data"] if row["data"] else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    lines.append("align 8")
    lines.append("vector_table:")
    for index, row in enumerate(rows):
        lines.append("    dq vec_data_%d" % index)
        lines.append("    dd %d" % row["start"])
        lines.append("    dd %d" % row["end"])
        lines.append("    dd 0x%08X" % row["crc"])
        lines.append("    dd 0x%08X" % row["adler"])
    lines.append("")
    with open(path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


# --- дельта git: константы и модель ---

DELTA_MAX_BASE = 262144
DELTA_MIN_MATCH = 4
DELTA_DEPTH = 6
DELTA_HASH_MUL = 0x9E3779B1


def hash4(window):
    """Тот же расчёт, что в delta_hash4: 32-битное произведение, старшие 16 бит."""
    value = int.from_bytes(window[:4], "little")
    return ((value * DELTA_HASH_MUL) & 0xFFFFFFFF) >> 16 & 0xFFFF


def varint_bytes(value):
    out = bytearray()
    current = value & 0xFFFFFFFF
    while True:
        group = current & 0x7F
        current >>= 7
        if current:
            out.append(group | 0x80)
        else:
            out.append(group)
            return bytes(out)


def copy_instr(offset, size):
    header = 0x80
    body = bytearray()
    mask = 1
    current = offset
    while current:
        header |= mask
        body.append(current & 0xFF)
        mask <<= 1
        current >>= 8
    mask = 0x10
    current = 0 if size == 0x10000 else size
    while current:
        header |= mask
        body.append(current & 0xFF)
        mask <<= 1
        current >>= 8
    return bytes([header]) + bytes(body)


def insert_instr(data):
    out = bytearray()
    pos = 0
    while pos < len(data):
        chunk = data[pos:pos + 127]
        out.append(len(chunk))
        out += chunk
        pos += len(chunk)
    return bytes(out)


def emit_copies(offset, length):
    out = bytearray()
    remaining = length
    current = offset
    while remaining:
        chunk = min(remaining, 65536)
        out += copy_instr(current, chunk)
        current += chunk
        remaining -= chunk
    return bytes(out)


def delta_model(base, target, max_size=0):
    """Эталонная модель delta_create на Python (жадный поиск, порог 4 байта).

    max_size — предел вывода, как у git create_delta (0 — предела нет):
    перевалило за него — дельты нет (None). Сверка стоит в те же моменты, что
    в ядре (src/delta.asm): после заголовка, после литералов, после копий и
    после хвостовых литералов; равенство max_size дельте допустимо.
    """
    if len(base) > DELTA_MAX_BASE:
        return None
    out = bytearray()
    out += varint_bytes(len(base))
    out += varint_bytes(len(target))
    if max_size and len(out) > max_size:
        return None
    if len(base) < DELTA_MIN_MATCH:
        out += insert_instr(target)
        if max_size and len(out) > max_size:
            return None
        return bytes(out)
    head = [-1] * 65536
    nxt = [-1] * len(base)
    for pos in range(0, len(base) - DELTA_MIN_MATCH + 1):
        bucket = hash4(base[pos:pos + DELTA_MIN_MATCH])
        nxt[pos] = head[bucket]
        head[bucket] = pos
    pos = 0
    literal_start = 0
    while pos + DELTA_MIN_MATCH <= len(target):
        bucket = hash4(target[pos:pos + DELTA_MIN_MATCH])
        cand = head[bucket]
        best_len = 0
        best_pos = 0
        depth = DELTA_DEPTH
        while cand >= 0 and depth > 0:
            limit = min(len(base) - cand, len(target) - pos)
            ext = 0
            while ext < limit and base[cand + ext] == target[pos + ext]:
                ext += 1
            if ext >= DELTA_MIN_MATCH and ext > best_len:
                best_len = ext
                best_pos = cand
            cand = nxt[cand]
            depth -= 1
        if best_len >= DELTA_MIN_MATCH:
            if pos > literal_start:
                out += insert_instr(target[literal_start:pos])
                if max_size and len(out) > max_size:
                    return None
            out += emit_copies(best_pos, best_len)
            if max_size and len(out) > max_size:
                return None
            pos += best_len
            literal_start = pos
        else:
            pos += 1
    if literal_start < len(target):
        out += insert_instr(target[literal_start:])
        if max_size and len(out) > max_size:
            return None
    return bytes(out)


def apply_delta(base, delta):
    """Применение дельты по спецификации git — независимая проверка кодировщика."""
    pos = 0
    base_size, pos = read_varint(delta, pos)
    target_size, pos = read_varint(delta, pos)
    if base_size != len(base):
        raise ValueError("размер базы в дельте %d, фактический %d" % (base_size, len(base)))
    out = bytearray()
    while pos < len(delta):
        opcode = delta[pos]
        pos += 1
        if opcode & 0x80:
            offset = 0
            size = 0
            for index in range(4):
                if opcode & (1 << index):
                    offset |= delta[pos] << (8 * index)
                    pos += 1
            for index in range(3):
                if opcode & (0x10 << index):
                    size |= delta[pos] << (8 * index)
                    pos += 1
            if size == 0:
                size = 0x10000
            if offset + size > len(base):
                raise ValueError("copy за пределами базы: %d+%d > %d" % (offset, size, len(base)))
            out += base[offset:offset + size]
        else:
            if opcode == 0:
                raise ValueError("нулевой литерал")
            out += delta[pos:pos + opcode]
            pos += opcode
    if len(out) != target_size:
        raise ValueError("размер цели в дельте %d, получилось %d" % (target_size, len(out)))
    return bytes(out)


def read_varint(data, pos):
    value = 0
    shift = 0
    while True:
        byte = data[pos]
        pos += 1
        value |= (byte & 0x7F) << shift
        shift += 7
        if not byte & 0x80:
            return value, pos


def find_hash_collision():
    """Два разных четырёхбайтных окна с одинаковым хешем — для ветки столкновения."""
    seen = {}
    for counter in range(1 << 22):
        value = (counter * 2654435761 + 0x30313233) & 0xFFFFFFFF
        window = value.to_bytes(4, "little")
        bucket = hash4(window)
        if bucket in seen and seen[bucket] != window:
            return seen[bucket], window
        seen[bucket] = window
    raise SystemExit("столкновение хешей не найдено")


def delta_cases():
    left_window, right_window = find_hash_collision()
    tail = b"0123456789abcdef"
    return [
        ("same", b"hello world, git!\n", b"hello world, git!\n"),
        ("empty_target", b"0123456789", b""),
        ("empty_base", b"", b"abcdefgh"),
        ("short_base", b"abc", b"abcdefg"),
        ("short_target", b"0123456789abcdef", b"ab"),
        ("insert_tail", tail, tail + b"TAIL"),
        ("insert_head", tail, b"HEAD" + tail),
        ("insert_middle", tail, b"01234XX" + tail[5:]),
        ("collision", left_window + tail, right_window + tail),
        ("chain_depth", b"A" * 40, b"A" * 40),
        ("shift", bytes(range(64)), bytes(range(15, 79))),
    ]


def delta_max_cases():
    """Предел вывода max_size (срез 50): (имя, база, цель, предел).

    Предел берётся от самой дельты пары без предела: ровно длина (дельта
    та же), длина - 1 (отказ), 1 (отказ уже на заголовке), 0 (предела нет).
    """
    picked = ("same", "insert_middle", "shift", "chain_depth")
    out = []
    for name, base, target in delta_cases():
        if name not in picked:
            continue
        full = delta_model(base, target)
        if full is None:
            raise SystemExit("delta_max-модель: у пары %s нет дельты" % name)
        limit = len(full)
        for suffix, value in (("exact", limit), ("short", limit - 1),
                              ("one", 1 if limit > 1 else 0), ("zero", 0)):
            out.append(("%s_%s" % (name, suffix), base, target, value))
    return out


VARINT_CASES = [0, 1, 127, 128, 129, 16383, 16384, 0xFFFFFF, 0xFFFFFFFF]
COPY_CASES = [(0, 1), (1, 1), (0x100, 0x100), (0x10000, 0x10000), (0x1000000, 0xFFFFFF), (0, 65536), (5, 12)]
EMIT_CASES = [(0, 1), (5, 65536), (3, 70000), (0, 12)]
INSERT_CASES = [b"x", bytes(range(5)), bytes([(i * 3) & 0xFF for i in range(127)])]
FLUSH_CASES = [b"", b"z", bytes(range(9)), bytes([(i * 5 + 1) & 0xFF for i in range(200)])]
MATCH_CASES = [
    (b"abcdefgh", b"abcdefgh", 8),
    (b"abcdefgh", b"abcdeZZZ", 8),
    (b"abcdefgh", b"abcdefgh", 4),
    (b"abcdefgh", b"Xbcdefgh", 8),
]
HASH_CASES = [b"abcd", b"0123", b"AAAA", bytes([0, 0, 0, 0])]


def huff_cases():
    """Данные для проверки динамического Хаффмана: мелкие, текстовые, скошенные."""
    import random
    text = b"".join(
        b"commit %d: delta corpus line %d payload\n" % (i, i) for i in range(1, 17)
    )
    fib = [1, 1, 2, 3, 5, 8, 13, 21, 34, 55, 89, 144, 233, 377, 610, 987]
    skewed = []
    for index, count in enumerate(fib):
        skewed.extend([(index * 13 + 7) & 0xFF] * count)
    random.Random(20260101).shuffle(skewed)
    generator = random.Random(7)
    noise = bytes(generator.randrange(256) for _ in range(3000))
    return [
        ("empty", b""),
        ("tiny", b"hello\n"),
        ("ones", b"y" * 1000),
        ("text", text),
        ("skewed", bytes(skewed)),
        ("noise", noise),
    ]


def delta_pack_objects():
    """Пара объектов для проверки записи OFS_DELTA в паке."""
    lines = [b"line %03d: delta check payload\n" % number for number in range(1, 41)]
    base = b"".join(lines)
    target = b"".join(lines[:20]) + b"inserted line\n" + b"".join(lines[25:])
    return base, target


def delta_vectors():
    """Все векторы дельты: примитивы и сквозные случаи."""
    cases = delta_cases()
    return {
        "varint": [(value, varint_bytes(value)) for value in VARINT_CASES],
        "copy": [(offset, size, copy_instr(offset, size)) for offset, size in COPY_CASES],
        "emit": [(offset, length, emit_copies(offset, length)) for offset, length in EMIT_CASES],
        "insert": [(data, insert_instr(data)) for data in INSERT_CASES],
        "flush": [(data, insert_instr(data)) for data in FLUSH_CASES],
        "match": MATCH_CASES,
        "hash": [(window, hash4(window)) for window in HASH_CASES],
        "create": cases,
        "max": delta_max_cases(),
    }


def print_delta(vectors):
    print("")
    print("ДЕЛЬТА:")
    print("  varint: %s" % ", ".join(
        "%d -> %s" % (value, " ".join("%02x" % b for b in encoded))
        for value, encoded in vectors["varint"]))
    print("  copy: %s" % ", ".join(
        "(%d,%d) -> %d байт %s" % (offset, size, len(encoded), " ".join("%02x" % b for b in encoded))
        for offset, size, encoded in vectors["copy"]))
    print("  сквозные случаи:")
    for name, base, target in vectors["create"]:
        delta = delta_model(base, target)
        applied = "да" if delta is not None and apply_delta(base, delta) == target else "нет"
        print("    %-14s база=%-4d цель=%-4d дельта=%-4s применяется: %s" % (
            name, len(base), len(target), "не строим" if delta is None else len(delta), applied))


def emit_huff(path):
    lines = []
    lines.append("")
    lines.append("; --- ДИНАМИЧЕСКИЙ ХАФФМАН ---")
    lines.append("%%define HUFF_CASE_COUNT %d" % len(huff_cases()))
    for index, (_name, data) in enumerate(huff_cases()):
        lines.append("%%define HUFF_LEN_%d %d" % (index, len(data)))
    lines.append("section .rodata align=16")
    for index, (_name, data) in enumerate(huff_cases()):
        lines.append("huff_data_%d:" % index)
        blob = data if data else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    lines.append("align 16")
    lines.append("huff_table:")
    for index, (_name, data) in enumerate(huff_cases()):
        lines.append("    dq huff_data_%d" % index)
        lines.append("    dd %d" % len(data))
        lines.append("    dd 0")
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


# --- inflate: разжатие ---

INFLATE_TEXT = b"Hello, World! " * 6
INFLATE_PATTERN = bytes([(i * 11 + 5) & 0xFF for i in range(700)])

# Порядок полей алфавита кодов длин (RFC 1951, раздел 3.2.7).
_CL_ORDER = [16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15]


def _canonical_codes(lens):
    """Канонические коды Хаффмана: {символ: (код, длина)}; нулевые пропущены."""
    big = max(lens) if lens else 0
    counts = [0] * (big + 2)
    for length in lens:
        if length:
            counts[length] += 1
    code = 0
    next_code = [0] * (big + 2)
    for bits in range(1, big + 1):
        code = (code + counts[bits - 1]) << 1
        next_code[bits] = code
    out = {}
    for sym, length in enumerate(lens):
        if length:
            out[sym] = (next_code[length], length)
            next_code[length] += 1
    return out


def _dyn_lengths(writer, lit_lens, dist_lens, cl_lens):
    """Заголовок динамического блока и длины литералов/длин и расстояний.

    cl_lens — 19 длин алфавита кодов длин (по символам 0..18), в заголовок
    пишутся ВСЕ девятнадцать (HCLEN = 15). Длины литералов/длин и расстояний
    пишутся по одной, без повторов 16/17/18: коды алфавита кодов длин дают
    только значения 0..15, поэтому в cl_lens обязаны быть ненулевыми ровно
    те длины, какие встречаются в наборах.
    """
    writer.bit(1)
    writer.lsb(2, 2)
    writer.lsb(len(lit_lens) - 257, 5)
    writer.lsb(len(dist_lens) - 1, 5)
    writer.lsb(19 - 4, 4)
    for index in range(19):
        writer.lsb(cl_lens[_CL_ORDER[index]], 3)
    codes = _canonical_codes(cl_lens)
    for value in list(lit_lens) + list(dist_lens):
        code, width = codes[value]
        writer.code(code, width)
    return codes


def _lens_list(nlen=257, **symbols):
    """Длины литералов/длин: nlen нулей, затем пары s<символ>=длина."""
    out = [0] * nlen
    for key, value in symbols.items():
        index = int(key[1:])
        if index >= nlen:
            raise SystemExit("символ %d не влезает в nlen %d" % (index, nlen))
        out[index] = value
    return out


# Полный алфавит кодов длин: символы 0..15 четырёхбитными кодами. Годится для
# любой длины 0..15 и полон по Крафту (16 * 2^-4 = 1).
_CL16 = [4] * 16 + [0, 0, 0]


class _BitWriter:
    """Поток битов DEFLATE: значения — младшим битом первым, коды — старшим."""

    def __init__(self):
        self.bits = []

    def bit(self, value):
        self.bits.append(value & 1)

    def lsb(self, value, count):
        for index in range(count):
            self.bit((value >> index) & 1)

    def code(self, value, count):
        for index in range(count - 1, -1, -1):
            self.bit((value >> index) & 1)

    def raw(self):
        """Только тело потока, без заголовка zlib."""
        out = bytearray()
        acc = 0
        cnt = 0
        for bit in self.bits:
            acc |= bit << cnt
            cnt += 1
            if cnt == 8:
                out.append(acc)
                acc = 0
                cnt = 0
        if cnt:
            out.append(acc)
        return bytes(out)

    def align(self):
        while len(self.bits) % 8:
            self.bit(0)

    def stream(self, adler_of=None):
        out = bytearray(b"\x78\x01")
        acc = 0
        cnt = 0
        for bit in self.bits:
            acc |= bit << cnt
            cnt += 1
            if cnt == 8:
                out.append(acc)
                acc = 0
                cnt = 0
        if cnt:
            out.append(acc)
        if adler_of is not None:
            out += struct.pack(">I", zlib.adler32(adler_of) & 0xFFFFFFFF)
        return bytes(out)


def _fixed_lit_code(sym):
    """Код литерала/длины фиксированного блока по RFC 1951, раздел 3.2.6."""
    if sym <= 143:
        return sym + 0x30, 8
    if sym <= 255:
        return sym - 144 + 0x190, 9
    if sym <= 279:
        return sym - 256, 7
    return sym - 280 + 0xC0, 8


_FIXED_LEN_BASE = [3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35,
                   43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258]
_FIXED_LEN_EXTRA = [0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
                    4, 4, 4, 4, 5, 5, 5, 5, 0]
_FIXED_DIST_BASE = [1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
                    257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
                    8193, 12289, 16385, 24577]
_FIXED_DIST_EXTRA = [0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8,
                     9, 9, 10, 10, 11, 11, 12, 12, 13, 13]


def _fixed_emit_literal(writer, sym):
    code, width = _fixed_lit_code(sym)
    writer.code(code, width)


def _fixed_emit_match(writer, length, dist):
    for idx in range(len(_FIXED_LEN_BASE) - 1, -1, -1):
        if _FIXED_LEN_BASE[idx] <= length:
            break
    _fixed_emit_literal(writer, 257 + idx)
    extra = _FIXED_LEN_EXTRA[idx]
    if extra:
        writer.lsb(length - _FIXED_LEN_BASE[idx], extra)
    for idx in range(len(_FIXED_DIST_BASE) - 1, -1, -1):
        if _FIXED_DIST_BASE[idx] <= dist:
            break
    writer.code(idx, 5)
    extra = _FIXED_DIST_EXTRA[idx]
    if extra:
        writer.lsb(dist - _FIXED_DIST_BASE[idx], extra)


def _check_inflate_ok(ok):
    """Самопроверка: каждый позитивный вектор обязан разжиматься стандартным zlib."""
    for name, stream, expected, _err in ok:
        try:
            got = zlib.decompress(stream)
        except zlib.error as error:
            raise SystemExit(
                "inflate-вектор %s: zlib.decompress отверг поток: %s" % (name, error))
        if got != expected:
            raise SystemExit(
                "inflate-вектор %s: zlib.decompress дал %r, а ожидается %r" % (
                    name, got, expected))


def inflate_cases():
    """Потоки для inflate: stored, фиксированные и динамические блоки, ошибки."""
    stored_empty = zlib.compress(b"", 0)
    stored_text = zlib.compress(INFLATE_TEXT, 0)
    stored_700 = zlib.compress(INFLATE_PATTERN, 0)

    # Фиксированный блок, собранный вручную: литералы, два совпадения
    # (второе — с перекрытием), конец блока. Независим от нашего кодировщика.
    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(1, 2)
    for byte in b"fixed!":
        _fixed_emit_literal(writer, byte)
    _fixed_emit_match(writer, 6, 6)
    _fixed_emit_match(writer, 10, 3)
    _fixed_emit_literal(writer, 256)
    hand_expected = b"fixed!" * 2 + b"ed!ed!ed!e"
    hand_fixed = writer.stream(adler_of=hand_expected)

    # Два stored-блока: проверка возврата к чтению заголовка блока.
    writer = _BitWriter()
    writer.bit(0)
    writer.lsb(0, 2)
    writer.align()
    writer.lsb(2, 16)
    writer.lsb((~2) & 0xFFFF, 16)
    writer.lsb(ord("a"), 8)
    writer.lsb(ord("b"), 8)
    writer.bit(1)
    writer.lsb(0, 2)
    writer.align()
    writer.lsb(2, 16)
    writer.lsb((~2) & 0xFFFF, 16)
    writer.lsb(ord("c"), 8)
    writer.lsb(ord("d"), 8)
    two_blocks = writer.stream(adler_of=b"abcd")

    zlib_fixed = zlib.compress(b"ab" * 16, 1)
    if (zlib_fixed[2] >> 1) & 3 != 1:
        raise SystemExit("zlib уровень 1 не дал фиксированный блок")

    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(3, 2)
    btype3 = writer.stream()

    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(0, 2)
    writer.align()
    writer.lsb(4, 16)
    writer.lsb(0xFFFC, 16)
    nlen_bad = writer.stream()

    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(1, 2)
    # Символ 286: по RFC 1951 у него есть восьмибитный код 0xC6, но в
    # корректных потоках он не встречается и zlib такой поток отвергает.
    writer.code(0xC6, 8)
    bad_lit = writer.stream()

    # Срез 50: тот же символ 286, но в ГОРЯЧЕМ цикле (вход длиннее восьми
    # байт за символом): до правки ядра запись быстрой таблицы для символа
    # 286 всё-таки клалась (cmp edi, 286; ja — 286 не «выше» 286), базой
    # выходил ноль, и поток разбирался как конец блока — ошибка 7 (Adler-32)
    # вместо «invalid literal/length code». Восемь литералов впереди держат
    # горячему циклу запас входа, тридцать два байта за трейлером — тоже.
    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(1, 2)
    for byte in b"hot-lit-":
        _fixed_emit_literal(writer, byte)
    writer.code(0xC6, 8)
    bad_lit_hot = writer.stream() + bytes([0x5A] * 32)

    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(1, 2)
    _fixed_emit_literal(writer, ord("A"))
    _fixed_emit_literal(writer, 257)
    writer.code(30, 5)              # недопустимый код расстояния
    writer.lsb(0, 16)               # добивка: huff_decode дочитывает длины 5..15
    bad_dist = writer.stream()

    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(1, 2)
    _fixed_emit_match(writer, 3, 1)
    dist_far = writer.stream()

    # Срез 47: ошибка 6 в ГОРЯЧЕМ цикле. Восемь литералов, затем совпадение с
    # расстоянием дальше начала вывода; за трейлером — тридцать два байта
    # мусора: они не читаются, но держат горячему циклу восемь байт входа в
    # запасе (с коротким входом разбирает точный путь, как у вектора dist_far).
    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(1, 2)
    for byte in b"hot-far-":
        _fixed_emit_literal(writer, byte)
    _fixed_emit_match(writer, 20, 100)
    _fixed_emit_literal(writer, 256)
    hot_dist_far = writer.stream() + bytes([0x5A] * 32)

    # Динамические блоки (BTYPE=10) от zlib: текст, скошенные частоты и
    # записи с числовыми полями — три разных класса распределений.
    import random
    dyn_text = b"".join(
        b"line %03d: some payload for dynamic huffman check\n" % number
        for number in range(10))
    fib = [1, 1, 2, 3, 5, 8, 13, 21, 34, 55, 89, 144, 233, 377, 610, 987]
    dyn_skewed = []
    for index, count in enumerate(fib):
        dyn_skewed.extend([(index * 13 + 7) & 0xFF] * count)
    random.Random(20260102).shuffle(dyn_skewed)
    dyn_records = b"".join(
        b"%08d|%s|%d\n" % (
            number,
            b"alpha beta gamma delta epsilon"[
                number % 30:number % 30 + 12],
            number * 7 % 1000)
        for number in range(150))
    dyn_ok = []
    for name, data, level in (
            ("zlib_dyn_text", dyn_text, 6),
            ("zlib_dyn_skewed", bytes(dyn_skewed), 6),
            ("zlib_dyn_records", dyn_records, 9)):
        stream = zlib.compress(data, level)
        if (stream[2] >> 1) & 3 != 2:
            raise SystemExit("zlib уровень %d не дал динамический блок" % level)
        dyn_ok.append((name, stream, data, 0))

    # Сломанные динамические заголовки, собранные вручную. Каждый поток обязан
    # отвергаться zlib: иначе вектор «скрафчен» и ничего не проверяет.
    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(2, 2)
    writer.lsb(30, 5)               # HLIT=30: 287 литералов при пределе 286
    writer.lsb(0, 32)               # zlib читает все поля заголовка до проверки
    dyn_hlit_bad = writer.stream()

    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(2, 2)
    writer.lsb(0, 5)                # HLIT=0: 257 литералов
    writer.lsb(31, 5)               # HDIST=31: 32 расстояния при пределе 30
    writer.lsb(0, 32)
    dyn_hdist_bad = writer.stream()

    # Алфавит кодов длин из символов 0 и 16 (по одному коду длиной 1):
    # первым идёт повтор 16, а предыдущей длины ещё нет.
    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(2, 2)
    writer.lsb(0, 5)
    writer.lsb(0, 5)
    writer.lsb(0, 4)                # HCLEN=0: четыре поля длин
    for length in (1, 0, 0, 1):     # 16, 17, 18, 0
        writer.lsb(length, 3)
    writer.code(1, 1)               # символ 16 в каноническом коде
    dyn_rep16_bad = writer.stream()

    # Алфавит кодов длин с единственным кодом «00»: биты «01» кода не образуют.
    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(2, 2)
    writer.lsb(0, 5)
    writer.lsb(0, 5)
    writer.lsb(0, 4)
    for length in (0, 0, 0, 2):     # 16, 17, 18, 0
        writer.lsb(length, 3)
    writer.code(1, 2)               # биты 01
    writer.lsb(0, 32)               # huff_decode дочитывает до длины 15
    dyn_cl_code_bad = writer.stream()

    # Срез 50: наборы длин и коды разведены по zlib 1.3.1 (inflate.c и
    # inftrees.c). Длины пишутся напрямую алфавитом кодов длин из 16
    # четырёхбитных кодов (0..15) — он полон по Крафту и кодирует любую
    # длину 0..15. Каждый поток сверен с zlib ниже: он обязан его отвергать
    # (или принимать, если вектор положительный).
    writer = _BitWriter()
    _dyn_lengths(writer, _lens_list(s256=1), [0], _CL16)
    writer.code(0, 1)               # код конца блока: единственный длины 1
    dyn_eob_only = writer.stream(adler_of=b"")

    writer = _BitWriter()
    _dyn_lengths(writer, _lens_list(s0=2, s256=2), [0], _CL16)
    dyn_lens_incomplete = writer.stream()

    writer = _BitWriter()
    _dyn_lengths(writer, _lens_list(s0=1, s1=1, s256=1), [0], _CL16)
    dyn_lens_over = writer.stream()

    writer = _BitWriter()
    _dyn_lengths(writer, _lens_list(s0=1, s256=1), [2], _CL16)
    dyn_dist_incomplete = writer.stream()

    writer = _BitWriter()
    _dyn_lengths(writer, _lens_list(s0=1, s256=1), [1, 1, 1], _CL16)
    dyn_dist_over = writer.stream()

    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(2, 2)
    writer.lsb(0, 5)                # 257 литералов
    writer.lsb(0, 5)                # одно расстояние
    writer.lsb(19 - 4, 4)           # HCLEN=15: все девятнадцать длин
    cl_over = [0] * 19
    cl_over[0] = cl_over[1] = cl_over[2] = 1    # три кода длины 1
    for index in range(19):
        writer.lsb(cl_over[_CL_ORDER[index]], 3)
    dyn_cl_over = writer.stream()

    writer = _BitWriter()
    _dyn_lengths(writer, _lens_list(s0=1), [0], _CL16)
    dyn_no_eob = writer.stream()

    writer = _BitWriter()
    _dyn_lengths(writer, _lens_list(s256=1), [0], _CL16)
    writer.lsb(1, 1)                # биты «1» кода не образуют
    writer.lsb(0, 32)               # huff_decode дочитывает до длины 15
    dyn_lit_code_bad = writer.stream()

    lit_lens = _lens_list(nlen=258, s0=1, s256=2, s257=2)
    writer = _BitWriter()
    _dyn_lengths(writer, lit_lens, [0], _CL16)
    lit_codes = _canonical_codes(lit_lens)
    for sym in (0, 257):            # литерал 0, затем длина 3 (символ 257)
        code, width = lit_codes[sym]
        writer.code(code, width)
    writer.lsb(0, 32)               # расстояние разбирается при пустом наборе
    dyn_dist_code_bad = writer.stream()

    dyn_ok_hand = [("dyn_eob_only", dyn_eob_only, b"", 0)]
    dyn_bad = [
        ("dyn_hlit_bad", dyn_hlit_bad, 8),
        ("dyn_hdist_bad", dyn_hdist_bad, 8),
        ("dyn_rep16_bad", dyn_rep16_bad, 10),
        ("dyn_cl_code_bad", dyn_cl_code_bad, 11),
        ("dyn_cl_over", dyn_cl_over, 11),
        ("dyn_lens_incomplete", dyn_lens_incomplete, 12),
        ("dyn_lens_over", dyn_lens_over, 12),
        ("dyn_dist_incomplete", dyn_dist_incomplete, 13),
        ("dyn_dist_over", dyn_dist_over, 13),
        ("dyn_no_eob", dyn_no_eob, 14),
        ("dyn_lit_code_bad", dyn_lit_code_bad, 15),
        ("dyn_dist_code_bad", dyn_dist_code_bad, 16),
    ]
    for name, stream, _err in dyn_bad:
        try:
            zlib.decompress(stream)
        except zlib.error:
            continue
        raise SystemExit("inflate-вектор %s: zlib принял скрафченный поток" % name)

    ok = [
        ("zlib_stored_empty", stored_empty, b"", 0),
        ("zlib_stored_text", stored_text, INFLATE_TEXT, 0),
        ("zlib_stored_700", stored_700, INFLATE_PATTERN, 0),
        ("hand_fixed", hand_fixed, hand_expected, 0),
        ("hand_two_blocks", two_blocks, b"abcd", 0),
        ("zlib_fixed_ab", zlib_fixed, b"ab" * 16, 0),
    ] + dyn_ok + dyn_ok_hand
    _check_inflate_ok(ok)
    bad = [
        ("hdr_short", b"\x78", 1),
        ("hdr_fcheck", b"\x78\x00", 1),
        ("hdr_method", b"\x79\x01", 1),
        ("hdr_cinfo", b"\x88\x1C", 1),
        ("hdr_fdict", b"\x78\x20", 1),
        ("hdr_only", b"\x78\x01", 4),
        ("btype3", btype3, 2),
        ("nlen_bad", nlen_bad, 3),
        ("trunc_stored", stored_text[:-5], 4),
        ("trunc_fixed", hand_fixed[:-5], 4),
        ("trunc_adler", hand_fixed[:-2], 4),
        ("adler_bad", hand_fixed[:-1] + bytes([hand_fixed[-1] ^ 0xFF]), 7),
        ("bad_lit_code", bad_lit, 15),
        ("bad_dist_code", bad_dist, 16),
        ("bad_lit_hot", bad_lit_hot, 15),
        ("dist_far", dist_far, 6),
        ("hot_dist_far", hot_dist_far, 6),
    ] + dyn_bad
    return ok + [(name, stream, b"", err) for name, stream, err in bad]


def print_inflate(cases):
    print("")
    print("INFLATE:")
    for name, stream, expected, err in cases:
        tail = "ошибка %d" % err if err else "разжимается в %d байт" % len(expected)
        print("  %-18s поток=%-6d %s" % (name, len(stream), tail))


def emit_inflate(path):
    cases = inflate_cases()
    lines = []
    lines.append("")
    lines.append("; --- INFLATE ---")
    lines.append("%%define INF_COUNT %d" % len(cases))
    lines.append("section .rodata align=16")
    for index, (_name, stream, expected, err) in enumerate(cases):
        lines.append("inf_stream_%d:" % index)
        for offset in range(0, len(stream), 16):
            chunk = stream[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
        lines.append("inf_expected_%d:" % index)
        blob = expected if expected else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    lines.append("align 16")
    lines.append("inf_table:")
    for index, (_name, stream, expected, err) in enumerate(cases):
        lines.append("    dq inf_stream_%d" % index)
        lines.append("    dd %d" % len(stream))
        lines.append("    dd %d" % err)
        lines.append("    dq inf_expected_%d" % index)
        lines.append("    dd %d" % len(expected))
        lines.append("    dd 0")
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


# --- Срез 21: обёртки inflate_lim_s и obj_parse_header_s ---
# inflate_lim отдаёт конец потока в R9, obj_parse_header — смещение тела в RDX;
# из C эти регистры не видны, поэтому у обеих функций появились обёртки со
# структурным выходом (src/capi.asm). Векторы inflate_lim_s берутся из уже
# проверенных inflate_cases: позитивные потоки самопроверены zlib, негативные
# им отвергнуты, коды inf_err — по контракту (9 — не влезло, 4 — вход
# исчерпан, 7 — Adler-32). У части векторов за zlib-потоком лежит ХВОСТ чужих
# байт, а длина входа включает хвост — так выглядит следующая запись пака.
# Адрес «за потоком» обязан указать на первый хвостовой байт, а не за хвост.
CAPI21_TAIL = bytes([0xDE, 0xAD, 0xBE, 0xEF])


def capi21_inflate_vectors():
    """(имя, поток, хвост, разжатое, вместимость, код, inf_err) для inflate_lim_s."""
    cases = {name: (stream, expected, err)
             for name, stream, expected, err in inflate_cases()}
    hand_stream, hand_expected, _ = cases["hand_fixed"]
    stored_stream, stored_expected, _ = cases["zlib_stored_text"]
    dyn_stream, dyn_expected, _ = cases["zlib_dyn_text"]
    vectors = [
        # stored-блок без хвоста: обычный вход пака
        ("stored", stored_stream, b"", stored_expected,
         len(stored_expected), len(stored_expected), 0),
        # stored, фиксированный и динамический блоки с хвостом чужих байт
        ("stored_tail", stored_stream, CAPI21_TAIL, stored_expected,
         len(stored_expected), len(stored_expected), 0),
        ("fixed_tail", hand_stream, CAPI21_TAIL, hand_expected,
         len(hand_expected), len(hand_expected), 0),
        ("dynamic_tail", dyn_stream, CAPI21_TAIL, dyn_expected,
         len(dyn_expected), len(dyn_expected), 0),
        # вывод не влезает: -2 и inf_err = 9 (контракт inflate_lim)
        ("stored_short", stored_stream, b"", stored_expected,
         len(stored_expected) - 1, -2, 9),
        ("fixed_short_tail", hand_stream, CAPI21_TAIL, hand_expected,
         len(hand_expected) - 1, -2, 9),
        # Битые потоки: -1, код из inf_err. Хвоста у обрезанного потока нет:
        # декодер обязан упереться в конец входа (inf_err = 4), а не читать
        # чужие байты — проверка «хвост не читается» есть у целых потоков.
        # Испорченный Adler-32 — хвост не влияет, ошибка 7.
        ("truncated", cases["trunc_adler"][0], b"", b"", 64, -1, 4),
        ("adler_bad", cases["adler_bad"][0], b"", b"", 64, -1, 7),
    ]
    for name, stream, _tail, expected, capacity, code, err in vectors:
        if capacity <= 0:
            raise SystemExit(
                "inflate_lim_s-вектор %s: вместимость %d" % (name, capacity))
        if code >= 0:
            if err != 0:
                raise SystemExit(
                    "inflate_lim_s-вектор %s: код %d с ошибкой %d"
                    % (name, code, err))
            if zlib.decompress(stream) != expected:
                raise SystemExit(
                    "inflate_lim_s-вектор %s: zlib.decompress дал другое тело"
                    % name)
            if len(expected) != code:
                raise SystemExit(
                    "inflate_lim_s-вектор %s: код %d не равен длине тела %d"
                    % (name, code, len(expected)))
            continue
        if code == -2:
            # Поток цел, но вывод не влезает во вместимость: zlib его разжимает.
            if err != 9:
                raise SystemExit(
                    "inflate_lim_s-вектор %s: -2 с inf_err %d, а не 9"
                    % (name, err))
            if zlib.decompress(stream) != expected:
                raise SystemExit(
                    "inflate_lim_s-вектор %s: zlib.decompress дал другое тело"
                    % name)
            if len(expected) <= capacity:
                raise SystemExit(
                    "inflate_lim_s-вектор %s: тело %d влезает во вместимость %d"
                    % (name, len(expected), capacity))
            continue
        try:
            zlib.decompress(stream)
        except zlib.error:
            continue
        raise SystemExit(
            "inflate_lim_s-вектор %s: zlib принял поток, помеченный битым" % name)
    return vectors


def capi21_vectors():
    """Векторы обёрток среза 21 и размеры буферов харнесса."""
    inflate = capi21_inflate_vectors()
    return {
        "inflate": inflate,
        "in_max": max(len(stream) + len(tail)
                      for _name, stream, tail, _exp, _cap, _code, _err
                      in inflate),
        "out_max": max(max(len(expected), capacity)
                       for _name, _stream, _tail, expected, capacity, _code, _err
                       in inflate),
    }


def print_capi21(capi21):
    inflate = capi21["inflate"]
    print("")
    print("CAPI срез 21 (inflate_lim_s, obj_parse_header_s):")
    print("  inflate_lim_s: векторов %d (с хвостом чужих байт %d, "
          "-2: %d, -1: %d), вход до %d байт, вывод до %d байт" % (
              len(inflate),
              sum(1 for case in inflate if case[2]),
              sum(1 for case in inflate if case[5] == -2),
              sum(1 for case in inflate if case[5] == -1),
              capi21["in_max"], capi21["out_max"]))
    print("  obj_parse_header_s: заголовки obj_table (OBJ_COUNT) и "
          "obj_bad_table (OBJ_BAD_COUNT), новых данных не требует")


def emit_capi21(capi21, path):
    lines = []
    lines.append("")
    lines.append("; --- CAPI (срез 21): inflate_lim_s и obj_parse_header_s ---")
    lines.append("%%define CAPI21_INF_COUNT %d" % len(capi21["inflate"]))
    lines.append("%%define CAPI21_IN_MAX %d" % capi21["in_max"])
    lines.append("%%define CAPI21_OUT_MAX %d" % capi21["out_max"])
    lines.append("section .rodata align=16")
    for index, case in enumerate(capi21["inflate"]):
        _name, stream, tail, expected, _capacity, _code, _err = case
        lines.append("capi21_stream_%d:" % index)
        blob_in = stream + tail
        for offset in range(0, len(blob_in), 16):
            chunk = blob_in[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
        lines.append("capi21_body_%d:" % index)
        blob_out = expected if expected else b"\x00"
        for offset in range(0, len(blob_out), 16):
            chunk = blob_out[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    lines.append("align 8")
    lines.append("capi21_inf_table:")
    for index, case in enumerate(capi21["inflate"]):
        _name, stream, tail, expected, capacity, code, err = case
        lines.append("    dq capi21_stream_%d" % index)
        lines.append("    dq capi21_body_%d" % index)
        lines.append("    dd %d" % (len(stream) + len(tail)))
        lines.append("    dd %d" % len(stream))
        lines.append("    dd %d" % capacity)
        lines.append("    dd %d" % len(expected))
        lines.append("    dd %d" % code)
        lines.append("    dd %d" % err)
        lines.append("    dq 0")
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


# --- Срез 25a: обёртки inflate_head_s и delta_varint_s -------------------
# inflate_head_s разжимает только начало потока: вместимость равна «сколько
# байт вывода нужно», а в структуре результата — ФАКТИЧЕСКИ дописанное.
# Ожидания посчитаны по формату DEFLATE, а не по ядру:
#   * блок «как есть» проверяется на предел целиком до записи, поэтому не
#     влезший блок не дописывает ничего;
#   * литерал пишется по одному байту, поэтому 32-байтный префикс даёт ровно
#     32 дописанных байта;
#   * два stored-блока по 2 байта при вместимости 3 дают 2 дописанных.
# delta_varint_s разбирает varint формата дельты по смещению; модель — тот же
# разбор семи бит на байт с пределом 64 бита (десятая семёрка несёт только
# бит 63).


def _literal_fixed_stream(data):
    """Поток zlib с одним фиксированным блоком из одних литералов."""
    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(1, 2)
    for byte in data:
        _fixed_emit_literal(writer, byte)
    _fixed_emit_literal(writer, 256)
    return writer.stream(adler_of=data)


def _varint_bytes(value):
    """Кодирование varint формата дельты: семь бит на байт, старший — продолжение."""
    out = bytearray()
    current = value
    while True:
        group = current & 0x7F
        current >>= 7
        if current:
            out.append(group | 0x80)
        else:
            out.append(group)
            return bytes(out)


def _varint_model(data, cursor):
    """Модель da_varint: (значение, курсор за числом) или None — обрыв/переполнение."""
    value = 0
    shift = 0
    position = cursor
    while True:
        if position >= len(data):
            return None
        byte = data[position]
        position += 1
        payload = byte & 0x7F
        if shift == 63 and payload & 0x7E:
            return None
        value = (value | (payload << shift)) & 0xFFFFFFFFFFFFFFFF
        if not byte & 0x80:
            return value, position
        shift += 7
        if shift >= 64:
            return None


def capi25_head_vectors():
    """(имя, поток, хвост, нужно, код, дописано, inf_err, дописано_известно, тело)."""
    cases = {name: (stream, expected, err)
             for name, stream, expected, err in inflate_cases()}
    hand_stream, hand_expected, _ = cases["hand_fixed"]
    stored_stream, stored_expected, _ = cases["zlib_stored_text"]
    two_stream, two_expected, _ = cases["hand_two_blocks"]
    dyn_stream, dyn_expected, _ = cases["zlib_dyn_text"]
    lit_data = b"a" * 40
    lit_stream = _literal_fixed_stream(lit_data)
    vectors = [
        # вывод помещается целиком: код равен длине тела и равно дописанному
        ("full_fixed", hand_stream, b"", len(hand_expected),
         len(hand_expected), len(hand_expected), 0, 1, hand_expected),
        ("full_dyn_tail", dyn_stream, CAPI21_TAIL, len(dyn_expected),
         len(dyn_expected), len(dyn_expected), 0, 1, dyn_expected),
        # «нужно» больше тела: разжимается всё, дописано — длина тела
        ("needed_larger", hand_stream, b"", len(hand_expected) + 100,
         len(hand_expected), len(hand_expected), 0, 1, hand_expected),
        # stored-блок проверяется целиком до записи: не влез — дописано 0
        ("stored_short", stored_stream, b"", len(stored_expected) - 1, -2, 0, 9, 1,
         stored_expected),
        # два stored-блока по 2 байта, нужно 3: первый лёг, второй — нет
        ("two_blocks_short", two_stream, b"", 3, -2, 2, 9, 1, two_expected),
        # 32-байтный префикс (заголовок дельты): легли ровно 32 литерала
        ("lit_prefix32", lit_stream, b"", 32, -2, 32, 9, 1, lit_data),
        # нужен один байт: первый символ потока — литерал
        ("lit_one", hand_stream, b"", 1, -2, 1, 9, 1, hand_expected),
        # вместимость 0 — законный запрос, вывода нет
        ("zero_cap", hand_stream, b"", 0, -2, 0, 9, 1, hand_expected),
        # битый поток: код -1 из inf_err, дописано не проверяется
        ("truncated", cases["trunc_adler"][0], b"", 64, -1, 0, 4, 0, b""),
    ]
    for name, stream, _tail, needed, code, written, err, known, body in vectors:
        if code >= 0:
            if written != code:
                raise SystemExit(
                    "inflate_head_s-вектор %s: код %d и дописано %d" % (name, code, written))
            if err != 0:
                raise SystemExit(
                    "inflate_head_s-вектор %s: код %d с ошибкой %d" % (name, code, err))
        if known and code == -2 and err != 9:
            raise SystemExit("inflate_head_s-вектор %s: -2 с inf_err %d" % (name, err))
        if known and written > needed:
            raise SystemExit(
                "inflate_head_s-вектор %s: дописано %d больше вместимости %d"
                % (name, written, needed))
        if code == -1:
            try:
                zlib.decompress(stream)
            except zlib.error:
                continue
            raise SystemExit(
                "inflate_head_s-вектор %s: zlib принял поток, помеченный битым" % name)
        got = zlib.decompress(stream)
        if got != body:
            raise SystemExit(
                "inflate_head_s-вектор %s: zlib.decompress дал другое тело" % name)
        if written and got[:written] != body[:written]:
            raise SystemExit(
                "inflate_head_s-вектор %s: дописанные байты не совпали" % name)
        if code == -2 and written == len(body) and len(body) <= needed:
            raise SystemExit(
                "inflate_head_s-вектор %s: тело %d влезает во вместимость %d"
                % (name, len(body), needed))
    return vectors


def capi25_varint_vectors():
    """(имя, данные, курсор, разобрано 0/1, значение, курсор за числом)."""
    delta_header = _varint_bytes(20) + _varint_bytes(1200) + b"\x90\x12"
    cases = [
        ("first", bytes([0x12, 0x12, 0x90, 0x12]), 0),
        ("second", bytes([0x12, 0x12, 0x90, 0x12]), 1),
        ("delta_base", delta_header, 0),
        ("delta_result", delta_header, 1),
        ("delta_instr_as_varint", delta_header, len(_varint_bytes(20)) + len(_varint_bytes(1200))),
        ("zero_byte", b"\x00", 0),
        ("max64", b"\x80" * 9 + b"\x01", 0),
        ("cut", b"\x80", 0),
        ("cut_mid", b"\xac\x80", 0),
        ("overflow10", b"\x80" * 9 + b"\x02", 0),
        ("empty", b"", 0),
        ("end", bytes([0x12, 0x12, 0x90, 0x12]), 4),
        ("past_end", bytes([0x12, 0x12, 0x90, 0x12]), 5),
    ]
    vectors = []
    for name, data, cursor in cases:
        model = _varint_model(data, cursor)
        if model is None:
            vectors.append((name, data, cursor, 0, 0, cursor))
        else:
            value, position = model
            vectors.append((name, data, cursor, 1, value, position))
    return vectors


def capi25_vectors():
    """Векторы обёрток среза 25a и размеры буферов харнесса."""
    head = capi25_head_vectors()
    varint = capi25_varint_vectors()
    return {
        "head": head,
        "varint": varint,
        "in_max": max(len(stream) + len(tail) for _n, stream, tail, *_r in head),
        "out_max": max(max(needed, len(stream)) for _n, stream, _t, needed, *_r in head),
        "data_max": max(len(data) for _n, data, *_r in varint),
    }


def print_capi25(vectors):
    head = vectors["head"]
    varint = vectors["varint"]
    print("")
    print("CAPI срез 25a (inflate_head_s, delta_varint_s):")
    print("  inflate_head_s: векторов %d (-2: %d, -1: %d), вход до %d байт, "
          "вывод до %d байт" % (
              len(head),
              sum(1 for case in head if case[4] == -2),
              sum(1 for case in head if case[4] == -1),
              vectors["in_max"], vectors["out_max"]))
    print("  delta_varint_s: векторов %d (разобрано %d, отказов %d), данные до %d байт" % (
        len(varint),
        sum(1 for case in varint if case[3] == 1),
        sum(1 for case in varint if case[3] == 0),
        vectors["data_max"]))


def emit_capi25(vectors, path):
    lines = []
    lines.append("")
    lines.append("; --- CAPI (срез 25a): inflate_head_s и delta_varint_s ---")
    lines.append("%%define CAPI25_HEAD_COUNT %d" % len(vectors["head"]))
    lines.append("%%define CAPI25_VARINT_COUNT %d" % len(vectors["varint"]))
    lines.append("%%define CAPI25_IN_MAX %d" % vectors["in_max"])
    lines.append("%%define CAPI25_OUT_MAX %d" % vectors["out_max"])
    lines.append("%%define CAPI25_DATA_MAX %d" % vectors["data_max"])
    lines.append("section .rodata align=16")
    for index, case in enumerate(vectors["head"]):
        _name, stream, tail, _needed, _code, _written, _err, _known, body = case
        lines.append("capi25_stream_%d:" % index)
        blob = stream + tail
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
        lines.append("capi25_body_%d:" % index)
        blob = body if body else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    for index, case in enumerate(vectors["varint"]):
        _name, data, _cursor, _ok, _value, _out = case
        lines.append("capi25_varint_%d:" % index)
        for offset in range(0, len(data), 16):
            chunk = data[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
        if not data:
            lines.append("    db 0x00")
    lines.append("")
    lines.append("align 8")
    lines.append("capi25_head_table:")
    for index, case in enumerate(vectors["head"]):
        _name, stream, tail, needed, code, written, err, known, body = case
        lines.append("    dq capi25_stream_%d" % index)
        lines.append("    dq capi25_body_%d" % index)
        lines.append("    dd %d" % (len(stream) + len(tail)))
        lines.append("    dd %d" % len(stream))
        lines.append("    dd %d" % needed)
        lines.append("    dd %d" % code)
        lines.append("    dd %d" % written)
        lines.append("    dd %d" % err)
        lines.append("    dd %d" % known)
        lines.append("    dd %d" % len(body))
        lines.append("    dd 0")
        lines.append("    dd 0")
    lines.append("")
    lines.append("align 8")
    lines.append("capi25_varint_table:")
    for index, case in enumerate(vectors["varint"]):
        _name, data, cursor, ok, value, out_cursor = case
        lines.append("    dq capi25_varint_%d" % index)
        lines.append("    dd %d" % len(data))
        lines.append("    dd %d" % cursor)
        lines.append("    dd %d" % ok)
        lines.append("    dd 0")
        lines.append("    dq %d" % value)
        lines.append("    dq %d" % out_cursor)
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


# --- Срез 23a: поиск в .idx v2 пака и обёртки чтения записи пака ----------
# Индекс строит настоящий git: `git hash-object -w` пишет блобы, SHA-1 которых
# начинается с нужного байта (0x00, 0x7f, 0x80, 0xff), `git rev-list --objects --all |
# git pack-objects --stdout` укладывает объекты в пак, `git index-pack` пишет
# .idx версии 2, `git verify-pack -v` даёт эталон «SHA -> смещение в .pack».
# gitidx_model — независимый разбор того же файла по pack-format («Pack Index
# File v2»): магия "\377tOc", версия 2, fanout 256*4, имена по 20, CRC по 4,
# смещения по 4 (старший бит — номер в таблице больших смещений), таблица
# больших смещений по 8, трейлер 40 байт (SHA пака и SHA индекса).
# Модель возвращает ещё и метки пройденных проверок и веток: генератор падает,
# если какая-то проверка ядра осталась без вектора.
GITIDX_MAGIC = b"\377tOc"
GITIDX_HEAD = 8 + 256 * 4          # магия, версия, fanout
GITIDX_TRAIL = 40                  # SHA пака и SHA самого индекса
GITIDX_FIRST_BYTES = (0x00, 0x7F, 0x80, 0xFF)


def gitidx_model(idx, key):
    """Модель odb_gitidx_find: (код, смещение, флаг, метки проверок)."""
    seen = set()

    def bad(label):
        seen.add(label)
        return (-1, 0, 0, seen)

    if len(idx) < GITIDX_HEAD + GITIDX_TRAIL:
        return bad("length")
    if idx[:4] != GITIDX_MAGIC:
        return bad("magic")
    if int.from_bytes(idx[4:8], "big") != 2:
        return bad("version")
    count = int.from_bytes(idx[GITIDX_HEAD - 4:GITIDX_HEAD], "big")
    if len(idx) < GITIDX_HEAD + 28 * count + GITIDX_TRAIL:
        return bad("size")
    fanout = [int.from_bytes(idx[8 + 4 * i:12 + 4 * i], "big")
              for i in range(256)]
    previous = fanout[0]
    for value in fanout[1:]:
        if value < previous:
            return bad("fanout")
        previous = value
    lo = 0 if key[0] == 0 else fanout[key[0] - 1]
    hi = fanout[key[0]]
    while lo < hi:
        middle = (lo + hi) // 2
        start = GITIDX_HEAD + 20 * middle
        name = idx[start:start + 20]
        if name < key:
            seen.add("less")
            lo = middle + 1
            continue
        if name > key:
            seen.add("greater")
            hi = middle
            continue
        seen.add("hit")
        offsets = GITIDX_HEAD + 24 * count
        value = int.from_bytes(idx[offsets + 4 * middle:offsets + 4 * middle + 4],
                               "big")
        if not value & 0x80000000:
            return (1, value, 0, seen)
        index = value & 0x7FFFFFFF
        large = offsets + 4 * count
        if large + 8 * index + 8 + GITIDX_TRAIL > len(idx):
            return bad("large")
        seen.add("large")
        return (1, int.from_bytes(idx[large + 8 * index:large + 8 * index + 8],
                                  "big"), 1, seen)
    seen.add("none")
    return (0, 0, 0, seen)


def _gitidx_body(first_byte, tag):
    """Содержимое блоба, SHA-1 которого начинается с байта first_byte."""
    for index in range(1 << 18):
        body = ("gitidx %s %d" % (tag, index)).encode("ascii")
        sha = hashlib.sha1(b"blob %d\0" % len(body) + body, usedforsecurity=False).digest()
        if sha[0] == first_byte:
            return body
    raise SystemExit("gitidx: нет содержимого с первым байтом SHA 0x%02x"
                     % first_byte)


def _gitidx_verify(workdir, env, idx_path):
    """(код возврата, строки) от `git verify-pack -v`; строки — [(SHA, смещение)]."""
    done = subprocess.run(
        ["git", "-C", workdir, "verify-pack", "-v", idx_path],
        capture_output=True, env=env)
    rows = []
    for line in done.stdout.decode("utf-8", "replace").splitlines():
        fields = line.split()
        if len(fields) < 5 or len(fields[0]) != 40:
            continue
        try:
            int(fields[0], 16)
            offset = int(fields[4])
        except ValueError:
            continue
        rows.append((fields[0], offset))
    return done.returncode, rows, done.stderr.decode("utf-8", "replace")[:400]


def _gitidx_verify_rows(workdir, env, idx_path):
    """Строки объектов `git verify-pack -v`; отказ git — ошибка генерации."""
    code, rows, error = _gitidx_verify(workdir, env, idx_path)
    if code != 0 or not rows:
        raise SystemExit("gitidx: verify-pack не разобрал индекс %s (код %d): %s"
                         % (idx_path, code, error))
    return rows


def gitidx_vectors():
    """Настоящий .idx v2 (и его битые варианты) и ключи поиска для ядра."""
    with tempfile.TemporaryDirectory(prefix="gitidx-") as workdir:
        env = os.environ.copy()
        env.update(OBJMODEL_IDENTITY)
        env["HOME"] = workdir

        def git(*args, input=None):
            return _packread_git(workdir, env, args, input)

        git("init", "-q")
        # Блобы на границах fanout: первый байт SHA 0x00, 0x7f, 0x80, 0xff.
        for first_byte in GITIDX_FIRST_BYTES:
            body = _gitidx_body(first_byte, "%02x" % first_byte)
            name = "b%02x.txt" % first_byte
            with open(os.path.join(workdir, name), "wb") as handle:
                handle.write(body)
        # Обычные блобы: их первые байты какие попало — на них двоичный поиск
        # уходит и влево, и вправо от средины диапазона.
        for index in range(8):
            with open(os.path.join(workdir, "p%d.txt" % index), "wb") as handle:
                handle.write(("plain gitidx blob %d\n" % index).encode("ascii"))
        git("add", "-A")
        git("commit", "-qm", "gitidx fixture")
        pack = git("pack-objects", "--stdout",
                   input=git("rev-list", "--objects", "--all"))
        pack_path = os.path.join(workdir, "gitidx.pack")
        with open(pack_path, "wb") as handle:
            handle.write(pack)
        git("index-pack", pack_path)
        idx_path = pack_path[:-5] + ".idx"
        with open(idx_path, "rb") as handle:
            idx = handle.read()

        rows = _gitidx_verify_rows(workdir, env, idx_path)
        if idx[:4] != GITIDX_MAGIC:
            raise SystemExit("gitidx: магия .idx не \377tOc")
        if int.from_bytes(idx[4:8], "big") != 2:
            raise SystemExit("gitidx: git написал .idx не версии 2")
        count = int.from_bytes(idx[GITIDX_HEAD - 4:GITIDX_HEAD], "big")
        if count != len(rows):
            raise SystemExit("gitidx: в fanout %d объектов, verify-pack дал %d"
                             % (count, len(rows)))
        if len(idx) != GITIDX_HEAD + 28 * count + GITIDX_TRAIL:
            raise SystemExit("gitidx: длина .idx %d не сходится с %d записями"
                             % (len(idx), count))
        order = sorted(row[0] for row in rows)
        offsets = dict(rows)
        if len(offsets) != len(order):
            raise SystemExit("gitidx: verify-pack дал повтор SHA")
        for sha_hex in order:
            code, offset, flag, _seen = gitidx_model(idx, bytes.fromhex(sha_hex))
            if (code, offset, flag) != (1, offsets[sha_hex], 0):
                raise SystemExit("gitidx: модель не нашла %s на смещении %d"
                                 % (sha_hex, offsets[sha_hex]))
        for first_byte in GITIDX_FIRST_BYTES:
            if not any(bytes.fromhex(sha)[0] == first_byte for sha in order):
                raise SystemExit("gitidx: в паке нет объекта с первым байтом "
                                 "SHA 0x%02x" % first_byte)

        queries = []
        visited = set()

        def add(key, note):
            code, offset, flag, seen = gitidx_model(idx, key)
            visited.update(seen)
            queries.append({"key": key, "code": code, "offset": offset,
                            "flag": flag, "note": note})
            return code, offset, flag

        for sha_hex in order:
            add(bytes.fromhex(sha_hex), "объект пака %s" % sha_hex[:12])
        for first_byte in GITIDX_FIRST_BYTES:
            match = [sha for sha in order if bytes.fromhex(sha)[0] == first_byte]
            add(bytes.fromhex(match[0]),
                "граница fanout 0x%02x" % first_byte)
        fanout = [int.from_bytes(idx[8 + 4 * i:12 + 4 * i], "big")
                  for i in range(256)]
        empty_byte = None
        for byte in range(256):
            before = fanout[byte - 1] if byte else 0
            if fanout[byte] == before:
                empty_byte = byte
                break
        if empty_byte is None:
            raise SystemExit("gitidx: нет пустой корзины fanout")
        middle_sha = order[len(order) // 2]
        flipped = bytearray(bytes.fromhex(middle_sha))
        flipped[19] ^= 0xFF
        absent = [
            (bytes([empty_byte]) + bytes(range(1, 20)),
             "корзина fanout 0x%02x пуста" % empty_byte),
            (bytes([0xFF]) * 20, "ключ из одних 0xff"),
            (bytes([0x00]) * 20, "ключ из одних 0x00"),
            (bytes(flipped), "последний байт SHA %s изменён" % middle_sha[:12]),
        ]
        for key, note in absent:
            code, _offset, _flag = add(key, note)
            if code != 0:
                raise SystemExit("gitidx: ключ «%s» нашёлся в паке" % note)

        if not {"less", "greater", "hit", "none"} <= visited:
            raise SystemExit("gitidx: двоичный поиск не покрыл ветки: %s"
                             % sorted(visited))

        # Битые индексы: каждый ловится своей проверкой ядра. Подтверждение
        # от git — `verify-pack` на них падает (код возврата не 0).
        variants = []

        def variant(data, note, label, key):
            code, _offset, _flag, seen = gitidx_model(data, key)
            if code != -1 or label not in seen:
                raise SystemExit("gitidx: вариант «%s» не отвергнут (%d, %s)"
                                 % (note, code, sorted(seen)))
            # рядом с индексом должен лежать пак: verify-pack открывает пару
            check_path = os.path.join(workdir, "gitidx_bad.idx")
            with open(check_path, "wb") as handle:
                handle.write(data)
            with open(os.path.join(workdir, "gitidx_bad.pack"), "wb") as handle:
                handle.write(pack)
            code_git, rows_git, _error = _gitidx_verify(workdir, env,
                                                        check_path)
            if code_git == 0 or rows_git:
                raise SystemExit("gitidx: git разобрал битый индекс «%s»" % note)
            variants.append({"data": data, "note": note, "code": code})

        key = bytes.fromhex(order[0])
        broken = bytearray(idx)
        broken[3] ^= 0xA5
        variant(bytes(broken), "магия не \377tOc", "magic", key)
        broken = bytearray(idx)
        broken[4:8] = (1).to_bytes(4, "big")
        variant(bytes(broken), "версия 1", "version", key)
        variant(idx[:GITIDX_HEAD], "длина 1032 байта", "length", key)
        variant(idx[:GITIDX_HEAD + 28 * count + GITIDX_TRAIL - 1],
                "длина на байт меньше fanout + N*28 + 40", "size", key)
        broken = bytearray(idx)
        broken[8:12] = count.to_bytes(4, "big")
        variant(bytes(broken), "fanout[0] больше fanout[1]", "fanout", key)
        offset_pos = GITIDX_HEAD + 24 * count
        broken = bytearray(idx)
        broken[offset_pos:offset_pos + 4] = (0x80000000 | 0x7FFFFFFF).to_bytes(
            4, "big")
        variant(bytes(broken),
                "номер в таблице больших смещений за концом файла",
                "large", key)

        # Запись с большим смещением: git пишет такие только в паках больше
        # 2 ГиБ — такой пак в векторах не собрать, поэтому индекс строится
        # вручную из настоящего: смещение первого имени переводится в таблицу
        # больших смещений (0x80000000 | 0), 8 байт дописываются перед
        # трейлером, SHA индекса в трейлере пересчитывается — файл остаётся
        # по формату pack-format. Читалка git его принимает: `verify-pack -v`
        # печатает тот же список SHA -> смещение (сам пак он при этом
        # помечает «bad»: таблицы больших смещений в маленьком паке git не
        # пишет, и проверка пака рассчитана на его собственные файлы).
        true_offset = int.from_bytes(idx[offset_pos:offset_pos + 4], "big")
        if true_offset & 0x80000000:
            raise SystemExit("gitidx: у первого имени уже большое смещение")
        large_idx = bytearray(idx)
        large_idx[offset_pos:offset_pos + 4] = (0x80000000).to_bytes(4, "big")
        trailer_pos = GITIDX_HEAD + 28 * count
        large_idx[trailer_pos:trailer_pos] = true_offset.to_bytes(8, "big")
        large_idx = bytes(large_idx[:-20]) + hashlib.sha1(
            bytes(large_idx[:-20]), usedforsecurity=False).digest()
        code, offset, flag, _seen = gitidx_model(large_idx, key)
        if (code, offset, flag) != (1, true_offset, 1):
            raise SystemExit("gitidx: модель не прочла большую таблицу")
        large_path = os.path.join(workdir, "gitidx_large.idx")
        with open(large_path, "wb") as handle:
            handle.write(large_idx)
        with open(os.path.join(workdir, "gitidx_large.pack"), "wb") as handle:
            handle.write(pack)
        # код возврата verify-pack у искусственного индекса не 0 (пак он
        # помечает «bad»), но список SHA -> смещение обязан совпасть
        _code, large_rows, _error = _gitidx_verify(workdir, env, large_path)
        if large_rows != rows:
            raise SystemExit("gitidx: git прочитал большую таблицу иначе")
        # Та же таблица ключей проверяется и на индексе с большой таблицей:
        # у первого имени меняется только флаг, у остальных — ничего.
        large_queries = []
        for sha_hex in order[:2]:
            code, offset, flag, _seen = gitidx_model(large_idx,
                                                    bytes.fromhex(sha_hex))
            large_queries.append({"key": bytes.fromhex(sha_hex), "code": code,
                                  "offset": offset, "flag": flag,
                                  "note": "большая таблица: %s" % sha_hex[:12]})
        if large_queries[0]["flag"] != 1 or large_queries[0]["offset"] != true_offset:
            raise SystemExit("gitidx: первое имя не ушло в большую таблицу")
        if large_queries[1]["flag"] != 0:
            raise SystemExit("gitidx: второе имя попало в большую таблицу")

        return {
            "idx": idx,
            "large": large_idx,
            "count": count,
            "queries": queries,
            "large_queries": large_queries,
            "variants": variants,
            "fallback_region": max(len(idx), len(large_idx)),
        }


def print_gitidx(gitidx):
    print("")
    print("GITIDX (срез 23a):")
    print("  .idx v2 от git: объектов %d, длина %d байт (fanout + N*28 + 40)" % (
        gitidx["count"], len(gitidx["idx"])))
    print("  ключей поиска: %d (найдено %d, нет %d), ключей по индексу с "
          "большой таблицей: %d (флаг 1 у %d)" % (
              len(gitidx["queries"]),
              sum(1 for query in gitidx["queries"] if query["code"] == 1),
              sum(1 for query in gitidx["queries"] if query["code"] == 0),
              len(gitidx["large_queries"]),
              sum(1 for query in gitidx["large_queries"] if query["flag"])))
    print("  битых индексов: %d: %s" % (
        len(gitidx["variants"]),
        "; ".join(variant["note"] for variant in gitidx["variants"])))


def emit_gitidx(gitidx, path):
    lines = []
    lines.append("")
    lines.append("; --- GITIDX (срез 23a): .idx v2 пака и ключи поиска ---")
    lines.append("%%define GITIDX_QUERY_COUNT %d" % len(gitidx["queries"]))
    lines.append("%%define GITIDX_LARGE_QUERY_COUNT %d"
                 % len(gitidx["large_queries"]))
    lines.append("%%define GITIDX_VARIANT_COUNT %d" % len(gitidx["variants"]))
    lines.append("%%define GITIDX_IDX_LEN %d" % len(gitidx["idx"]))
    lines.append("%%define GITIDX_LARGE_LEN %d" % len(gitidx["large"]))
    lines.append("section .rodata align=16")
    lines.append("")

    def add_bytes(label, data):
        lines.append(label + ":")
        blob = data if data else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join(
                "0x%02X" % byte for byte in chunk))

    lines.append("; .idx v2 от git index-pack и тот же индекс с таблицей "
                 "больших смещений")
    add_bytes("gitidx_data", gitidx["idx"])
    add_bytes("gitidx_data_large", gitidx["large"])
    for index, variant in enumerate(gitidx["variants"]):
        lines.append("; битый индекс: %s" % variant["note"])
        add_bytes("gitidx_bad_%d" % index, variant["data"])
    for index, query in enumerate(gitidx["queries"]):
        add_bytes("gitidx_key_%d" % index, query["key"])
    lines.append("")
    lines.append("align 8")
    lines.append("gitidx_query_table:")
    for index, query in enumerate(gitidx["queries"]):
        lines.append("    dq gitidx_key_%d" % index)
        lines.append("    dd %d" % query["code"])
        lines.append("    dd %d" % query["flag"])
        lines.append("    dq %d" % query["offset"])
    lines.append("")
    lines.append("gitidx_large_query_table:")
    for index, query in enumerate(gitidx["large_queries"]):
        lines.append("    dq gitidx_key_%d" % index)
        lines.append("    dd %d" % query["code"])
        lines.append("    dd %d" % query["flag"])
        lines.append("    dq %d" % query["offset"])
    lines.append("")
    lines.append("gitidx_variant_table:")
    for index, variant in enumerate(gitidx["variants"]):
        lines.append("    dq gitidx_bad_%d" % index)
        lines.append("    dq %d" % len(variant["data"]))
        lines.append("    dd %d" % variant["code"])
        lines.append("    dd 0")
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


# --- Срез 24a: диапазон имён .idx v2 по префиксу SHA -----------------------
# Индекс — тот же настоящий .idx v2 от «git index-pack», но объекты подобраны
# так, чтобы у префиксов были разные числа совпадений: SHA-1 тел считается
# здесь же (hashlib), поэтому кластеры (три и два объекта с общим началом,
# общие 5 и 7 hex-символов) ищутся перебором по пулу тел, а не угадываются.
# Ожидания считает модель — ЛИНЕЙНЫЙ проход по именам индекса, не двоичный
# поиск ядра, — и генератор сверяет её с git: «git rev-parse
# --disambiguate=<префикс>> печатает ровно те объекты, чьё имя начинается с
# префикса (сверено на длинах 4..40, включая нечётные и полное 40-hex имя).
GITIDX_PREFIX_POOL = 400000        # тел в переборе — с запасом на все кластеры
GITIDX_PREFIX_FIRST_BYTES = (0x00, 0x7F, 0x80, 0xFF)  # границы корзин fanout
GITIDX_PREFIX_MIN = 4              # минимум сокращения SHA у git
GITIDX_PREFIX_MAX = 40             # полное имя
GITIDX_PREFIX_HEX = "0123456789abcdef"


def gitidx_prefix_sha(body):
    """SHA-1 блоба с телом body — как у git (заголовок «blob N 0»)."""
    return hashlib.sha1(b"blob %d\0" % len(body) + body, usedforsecurity=False).digest()


def _gitidx_prefix_bucket(pool, hexlen):
    """{первые hexlen символов SHA: [номера тел пула]}."""
    table = {}
    for index, (_body, sha) in enumerate(pool):
        table.setdefault(sha.hex()[:hexlen], []).append(index)
    return table


def gitidx_prefix_bodies():
    """Тела фикстуры и ключи кластеров; детерминированно и без git."""
    pool = []
    for index in range(GITIDX_PREFIX_POOL):
        body = ("prefixrange %d" % index).encode("ascii")
        pool.append((body, gitidx_prefix_sha(body)))
    by4 = _gitidx_prefix_bucket(pool, 4)
    by5 = _gitidx_prefix_bucket(pool, 5)
    by7 = _gitidx_prefix_bucket(pool, 7)
    bodies = []
    keys = {}
    forbid = []                    # начала SHA, занятые другими кластерами

    def take(table, size, label, note):
        for key in sorted(table):
            if len(table[key]) != size:
                continue
            if any(key.startswith(item) for item in forbid):
                continue
            keys[label] = key
            forbid.append(key[:2])
            bodies.extend(pool[index] for index in table[key])
            return key
        raise SystemExit("gitidx prefix: нет кластера %s (%d имён)"
                         % (note, size))

    take(by4, 3, "three", "из трёх имён с общими 4 hex")
    take(by4, 2, "two", "из двух имён с общими 4 hex")
    take(by5, 2, "odd5", "из двух имён с общими 5 hex")
    take(by7, 2, "odd7", "из двух имён с общими 7 hex")
    for key in sorted(by4):
        if len(by4[key]) == 1 and not any(key.startswith(item) for item in forbid):
            keys["one"] = key
            forbid.append(key[:2])
            bodies.extend(pool[index] for index in by4[key])
            break
    else:
        raise SystemExit("gitidx prefix: нет кластера из одного имени")
    # по блобу на каждую границу корзины fanout: первый байт SHA 0x00/0x7f/…;
    # тело подбирается перебором по своему SHA
    for first_byte in GITIDX_PREFIX_FIRST_BYTES:
        for index in range(1 << 19):
            body = ("fanout %02x %d" % (first_byte, index)).encode("ascii")
            sha = gitidx_prefix_sha(body)
            if sha[0] == first_byte:
                bodies.append((body, sha))
                break
        else:
            raise SystemExit("gitidx prefix: нет тела с первым байтом SHA 0x%02x"
                             % first_byte)
    # несколько обычных блобов: имена вокруг кластеров, середина таблицы
    for index in range(8):
        body = ("plain prefixrange %d" % index).encode("ascii")
        bodies.append((body, gitidx_prefix_sha(body)))
    return bodies, keys


def gitidx_prefix_model(idx, prefix):
    """Модель odb_gitidx_prefix_range: (код, первое, за последним, сколько, метки).

    Линейный проход по именам индекса и сравнение строк префиксов —
    независимо от двоичного поиска ядра. Метки — пройденные проверки: по ним
    генератор проверяет, что у каждой проверки есть вектор.
    """
    seen = set()

    def bad(label):
        seen.add(label)
        return (-1, 0, 0, 0, seen)

    if len(prefix) < GITIDX_PREFIX_MIN or len(prefix) > GITIDX_PREFIX_MAX:
        return bad("prefix_len")
    text = prefix.lower()
    if any(char not in GITIDX_PREFIX_HEX for char in text):
        return bad("prefix_hex")
    if len(idx) < GITIDX_HEAD + GITIDX_TRAIL:
        return bad("length")
    if idx[:4] != GITIDX_MAGIC:
        return bad("magic")
    if int.from_bytes(idx[4:8], "big") != 2:
        return bad("version")
    count = int.from_bytes(idx[GITIDX_HEAD - 4:GITIDX_HEAD], "big")
    if len(idx) < GITIDX_HEAD + 28 * count + GITIDX_TRAIL:
        return bad("size")
    fanout = [int.from_bytes(idx[8 + 4 * i:12 + 4 * i], "big")
              for i in range(256)]
    previous = fanout[0]
    for value in fanout[1:]:
        if value < previous:
            return bad("fanout")
        previous = value
    names = [idx[GITIDX_HEAD + 20 * i:GITIDX_HEAD + 20 * i + 20].hex()
             for i in range(count)]
    hits = [index for index, name in enumerate(names) if name.startswith(text)]
    if not hits:
        seen.add("none")
        return (0, 0, 0, 0, seen)
    seen.add("hit")
    return (1, hits[0], hits[-1] + 1, len(hits), seen)


def _gitidx_prefix_git(workdir, env, prefix):
    """Какие объекты git находит по префиксу (40 hex в строках вывода)."""
    done = subprocess.run(
        ["git", "-C", workdir, "rev-parse", "--disambiguate=" + prefix],
        capture_output=True, env=env)
    text = done.stdout.decode("ascii", "replace").split()
    return [word for word in text if len(word) == 40]


def gitidx_prefix_vectors():
    """Настоящий .idx v2, префиксы к нему и битые индексы (срез 24a)."""
    bodies, keys = gitidx_prefix_bodies()
    with tempfile.TemporaryDirectory(prefix="gitidx-prefix-") as workdir:
        env = os.environ.copy()
        env.update(OBJMODEL_IDENTITY)
        env["HOME"] = workdir

        def git(*args, input=None):
            return _packread_git(workdir, env, args, input)

        git("init", "-q")
        for index, (body, _sha) in enumerate(bodies):
            with open(os.path.join(workdir, "b%02d.txt" % index), "wb") as handle:
                handle.write(body)
        git("add", "-A")
        git("commit", "-qm", "gitidx prefix fixture")
        pack = git("pack-objects", "--stdout",
                   input=git("rev-list", "--objects", "--all"))
        pack_path = os.path.join(workdir, "prefix.pack")
        with open(pack_path, "wb") as handle:
            handle.write(pack)
        git("index-pack", pack_path)
        idx_path = pack_path[:-5] + ".idx"
        with open(idx_path, "rb") as handle:
            idx = handle.read()

        rows = _gitidx_verify_rows(workdir, env, idx_path)
        if idx[:4] != GITIDX_MAGIC:
            raise SystemExit("gitidx prefix: магия .idx не \377tOc")
        if int.from_bytes(idx[4:8], "big") != 2:
            raise SystemExit("gitidx prefix: git написал .idx не версии 2")
        count = int.from_bytes(idx[GITIDX_HEAD - 4:GITIDX_HEAD], "big")
        if count != len(rows):
            raise SystemExit("gitidx prefix: в fanout %d объектов, "
                             "verify-pack дал %d" % (count, len(rows)))
        names = sorted(sha for sha, _offset in rows)
        if len(names) != count:
            raise SystemExit("gitidx prefix: verify-pack дал повтор SHA")

        cases = []
        seen_prefixes = set()

        def add(prefix, note):
            if prefix in seen_prefixes:
                return None
            seen_prefixes.add(prefix)
            code, first, last, hits, marks = gitidx_prefix_model(idx, prefix)
            cases.append({"text": prefix, "note": note, "code": code,
                          "first": first, "last": last, "count": hits,
                          "marks": marks})
            return cases[-1]

        # 4, 5, 7, 8, 38, 39 и 40 hex каждого имени: чётные и нечётные длины
        for name in names:
            add(name, "полное имя %s" % name[:12])
            add(name[:4], "4 hex имени %s" % name[:12])
            add(name[:5], "5 hex (нечётная) %s" % name[:12])
            add(name[:7], "7 hex (нечётная) %s" % name[:12])
            add(name[:8], "8 hex имени %s" % name[:12])
            add(name[:38], "38 hex имени %s" % name[:12])
            add(name[:39], "39 hex (нечётная) %s" % name[:12])
        # 5-й hex-символ меньше и больше имени: обе ветки непарного nibble
        for name in names:
            nibble = int(name[4], 16)
            if nibble > 0:
                add(name[:4] + "%x" % (nibble - 1),
                    "nibble меньше имени %s" % name[:8])
            if nibble < 15:
                add(name[:4] + "%x" % (nibble + 1),
                    "nibble больше имени %s" % name[:8])
        # 4 hex мимо имени: последний символ соседний
        for name in names[:6]:
            nibble = int(name[3], 16)
            add(name[:3] + "%x" % ((nibble + 1) % 16),
                "4 hex мимо имени %s" % name[:8])
        # кластеры: 3, 2, 1 совпадение, плюс верхний регистр
        add(keys["three"], "кластер из трёх имён (4 hex)")
        add(keys["two"], "кластер из двух имён (4 hex)")
        add(keys["one"], "одно имя (4 hex)")
        add(keys["odd5"], "кластер из двух имён (5 hex, нечётная)")
        add(keys["odd7"], "кластер из двух имён (7 hex, нечётная)")
        add(keys["three"].upper(), "4 hex в верхнем регистре")
        add(keys["odd5"].upper(), "5 hex в верхнем регистре (нечётная)")
        # границы fanout и пустая корзина
        for first_byte in GITIDX_PREFIX_FIRST_BYTES:
            match = [name for name in names if int(name[:2], 16) == first_byte]
            if match:
                add(match[0][:4], "граница fanout 0x%02x" % first_byte)
        fanout = [int.from_bytes(idx[8 + 4 * i:12 + 4 * i], "big")
                  for i in range(256)]
        empty_byte = None
        for byte in range(256):
            before = fanout[byte - 1] if byte else 0
            if fanout[byte] == before:
                empty_byte = byte
                break
        if empty_byte is None:
            raise SystemExit("gitidx prefix: нет пустой корзины fanout")
        add("%02x" % empty_byte + names[0][2:4],
            "корзина fanout 0x%02x пуста" % empty_byte)
        # префиксов нет в паке: все нули, все единицы, дальше конца таблицы
        add("0" * 40, "нет такого имени (40 нулей)")
        add("f" * 40, "нет такого имени (40 единиц)")
        add("0" * 4, "нет такого имени (4 нуля)")
        # отказы по префиксу: короче 4, длиннее 40, не hex
        add("abc", "короче 4 hex")
        add("012", "короче 4 hex (цифры)")
        add("0" * 41, "длиннее 40 hex")
        add("zzzz", "не hex")
        add("00g0", "не hex в середине")
        add(" abc", "пробел вместо hex")
        add("ab.d", "точка вместо hex")

        marks = set()
        for case in cases:
            marks |= case["marks"]
        if not {"prefix_len", "prefix_hex", "hit", "none"} <= marks:
            raise SystemExit("gitidx prefix: не покрыты проверки префикса: %s"
                             % sorted(marks))

        # модель против git: rev-parse --disambiguate на длинах 4..40
        checked = 0
        for case in cases:
            text = case["text"]
            if not GITIDX_PREFIX_MIN <= len(text) <= GITIDX_PREFIX_MAX:
                continue
            if any(char not in GITIDX_PREFIX_HEX for char in text.lower()):
                continue
            found = _gitidx_prefix_git(workdir, env, text)
            if len(found) != case["count"]:
                raise SystemExit(
                    "gitidx prefix: «%s» (%s) — модель %d, git %d"
                    % (text, case["note"], case["count"], len(found)))
            if case["code"] == 1:
                exact = names[case["first"]:case["last"]]
                if sorted(found) != sorted(exact):
                    raise SystemExit(
                        "gitidx prefix: «%s» (%s) — набор имён разошёлся"
                        % (text, case["note"]))
            elif found:
                raise SystemExit("gitidx prefix: «%s» (%s) — git нашёл имена"
                                 % (text, case["note"]))
            checked += 1
        # числа совпадений: 0, 1, 2 и больше — все нужны харнессу
        hits = [case["count"] for case in cases if case["code"] == 1]
        if max(hits) < 3 or 2 not in hits or 1 not in hits:
            raise SystemExit("gitidx prefix: нет векторов с 1, 2 и 3+ "
                             "совпадениями (%s)" % sorted(set(hits)))
        if not any(case["code"] == 0 for case in cases):
            raise SystemExit("gitidx prefix: нет вектора «ни одного совпадения»")

        # битые индексы: те же проверки файла, что у odb_gitidx_find, кроме
        # проверки таблицы больших смещений (префиксный поиск смещения не
        # читает). Ключ — допустимый префикс из настоящего индекса.
        bad_text = keys["two"]
        variants = []

        def variant(data, note, label):
            code, _first, _last, _hits, marks = gitidx_prefix_model(data,
                                                                    bad_text)
            if code != -1 or label not in marks:
                raise SystemExit("gitidx prefix: вариант «%s» не отвергнут "
                                 "(%d, %s)" % (note, code, sorted(marks)))
            variants.append({"data": data, "note": note, "code": code})

        broken = bytearray(idx)
        broken[3] ^= 0xA5
        variant(bytes(broken), "магия не \377tOc", "magic")
        broken = bytearray(idx)
        broken[4:8] = (1).to_bytes(4, "big")
        variant(bytes(broken), "версия 1", "version")
        variant(idx[:GITIDX_HEAD], "длина 1032 байта", "length")
        variant(idx[:GITIDX_HEAD + 28 * count + GITIDX_TRAIL - 1],
                "длина на байт меньше fanout + N*28 + 40", "size")
        broken = bytearray(idx)
        broken[8:12] = count.to_bytes(4, "big")
        variant(bytes(broken), "fanout[0] больше fanout[1]", "fanout")

        return {
            "idx": idx,
            "count": count,
            "cases": cases,
            "bad": variants,
            "bad_text": bad_text,
            "checked": checked,
            "names": names,
        }


def print_gitidx_prefix(vectors):
    hits = {}
    for case in vectors["cases"]:
        hits[case["count"]] = hits.get(case["count"], 0) + 1
    print("")
    print("GITIDX PREFIX (срез 24a):")
    print("  .idx v2 от git: объектов %d, длина %d байт" % (
        vectors["count"], len(vectors["idx"])))
    print("  префиксов: %d (сверено с git rev-parse --disambiguate: %d)"
          % (len(vectors["cases"]), vectors["checked"]))
    print("  совпадений по префиксам: %s" % ", ".join(
        "%d — %d раз" % (count, hits[count]) for count in sorted(hits)))
    print("  битых индексов: %d: %s" % (
        len(vectors["bad"]),
        "; ".join(variant["note"] for variant in vectors["bad"])))


def emit_gitidx_prefix(vectors, path):
    lines = []
    lines.append("")
    lines.append("; --- GITIDX PREFIX (срез 24a): диапазон имён по префиксу SHA ---")
    lines.append("%%define GITIDX_PREFIX_COUNT %d" % len(vectors["cases"]))
    lines.append("%%define GITIDX_PREFIX_BAD_COUNT %d" % len(vectors["bad"]))
    lines.append("%%define GITIDX_PREFIX_IDX_LEN %d" % len(vectors["idx"]))
    lines.append("%%define GITIDX_PREFIX_BAD_TEXT_LEN %d"
                 % len(vectors["bad_text"]))
    lines.append("section .rodata align=16")
    lines.append("")

    def add_bytes(label, data):
        lines.append(label + ":")
        blob = data if data else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join(
                "0x%02X" % byte for byte in chunk))

    lines.append("; .idx v2 от git index-pack: кластеры имён и границы fanout")
    add_bytes("gitidx_prefix_data", vectors["idx"])
    for index, variant in enumerate(vectors["bad"]):
        lines.append("; битый индекс для префиксного поиска: %s"
                     % variant["note"])
        add_bytes("gitidx_prefix_bad_%d" % index, variant["data"])
    for index, case in enumerate(vectors["cases"]):
        lines.append("; префикс: %s (%s)" % (case["text"], case["note"]))
        add_bytes("gitidx_prefix_text_%d" % index,
                  case["text"].encode("ascii"))
    lines.append("; допустимый префикс для битых индексов")
    add_bytes("gitidx_prefix_bad_text", vectors["bad_text"].encode("ascii"))
    lines.append("")
    lines.append("align 8")
    lines.append("gitidx_prefix_table:")
    for index, case in enumerate(vectors["cases"]):
        lines.append("    dq gitidx_prefix_text_%d" % index)
        lines.append("    dq %d" % len(case["text"]))
        lines.append("    dq %d" % case["code"])
        lines.append("    dq %d" % case["first"])
        lines.append("    dq %d" % case["last"])
    lines.append("")
    lines.append("gitidx_prefix_bad_table:")
    for index, variant in enumerate(vectors["bad"]):
        lines.append("    dq gitidx_prefix_bad_%d" % index)
        lines.append("    dq %d" % len(variant["data"]))
        lines.append("    dq %d" % variant["code"])
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


# --- быстрая таблица Хаффмана (срез 19): дифференциальный корпус ---

FH_STEPS = 32


def _fh_codes(counts):
    """Канонические кодовые слова: [(length, code)] в порядке массива символов."""
    codes = []
    code = 0
    for length in range(1, 16):
        for _ in range(counts[length]):
            codes.append((length, code))
            code += 1
        code <<= 1
    return codes


class _FhBits:
    """Состояние битового входа: копия инвариантов get_bits/inf_peek/inf_skip.

    inf_cnt — сколько бит лежит в inf_acc (биты выше счётчика нулевые),
    inf_in — первый незагруженный байт. Израсходовано бит = 8 * загружено - cnt.
    """

    def __init__(self, data):
        self.data = bytes(data)
        self.pos = 0
        self.acc = 0
        self.cnt = 0
        self.err = 0

    def get_bits(self, want):
        value = 0
        shift = 0
        for _ in range(want):
            if self.cnt == 0:
                if self.pos < len(self.data):
                    self.acc = self.data[self.pos]
                    self.pos += 1
                    self.cnt = 8
                else:
                    self.err = 4
            value |= (self.acc & 1) << shift
            shift += 1
            self.acc >>= 1
            self.cnt -= 1
        return value

    def peek(self):
        while self.cnt < 9 and self.pos < len(self.data):
            self.acc |= self.data[self.pos] << self.cnt
            self.pos += 1
            self.cnt += 8
        return self.acc & 0x1FF, min(self.cnt, 9)

    def skip(self, want):
        while self.cnt < want:
            if self.pos >= len(self.data):
                self.err = 4
                break
            self.acc |= self.data[self.pos] << self.cnt
            self.pos += 1
            self.cnt += 8
        take = want if self.cnt >= want else self.cnt
        self.acc >>= take
        self.cnt -= take

    def used(self):
        return 8 * self.pos - self.cnt


def _fh_canonical_decode(bits, counts, syms):
    """Модель huff_decode: канонический разбор бит за битом."""
    code = 0
    first = 0
    index = 0
    length = 1
    while True:
        if bits.err:
            return 0
        code = (code << 1) | bits.get_bits(1)
        count = counts[length]
        if code - first < count:
            return syms[index + (code - first)]
        index += count
        first = (first + count) << 1
        length += 1
        if length > 15:
            bits.err = 5
            return 0


def _fh_reverse(value, width):
    """Обращение младших width бит: биты в inf_acc читаются младшим первым."""
    out = 0
    for index in range(width):
        if value >> index & 1:
            out |= 1 << (width - 1 - index)
    return out


def _fh_build(counts, syms):
    """Модель inf_fast_build; None — счётчики переполняют Крафта.

    Просмотренные биты лежат в inf_acc младшим первым, поэтому код в
    девятибитном значении s идёт обратным порядком: коду code длины length
    отвечают записи s = reverse_length(code) + t * (1 << length).
    """
    table = [0] * 512
    code = 0
    index = 0
    for length in range(1, 16):
        count = counts[length]
        if code + count > (1 << length):
            return None
        for _ in range(count):
            symbol = syms[index]
            index += 1
            if length <= 9 and symbol <= 285:
                # раскладка записи среза 47: символ (биты 0..8), длина кода
                # (9..12), база (13..27) и добавочные биты (28..31) — базу и
                # добавку даёт таблица метаданных, у прямых вызовов она нулевая
                for slot in range(_fh_reverse(code, length), 512, 1 << length):
                    table[slot] = symbol | (length << 9)
            code += 1
        code <<= 1
    return table


def _fh_decode(bits, table, counts, syms):
    """Модель inf_fast_decode: просмотр таблицы либо канонический разбор."""
    value, avail = bits.peek()
    if avail >= 9:
        entry = table[value]
        length = (entry >> 9) & 0x0F
        if length:
            bits.skip(length)
            return entry & 0x1FF
    symbol = _fh_canonical_decode(bits, counts, syms)
    if bits.err:
        return -1
    return symbol


def _fh_walk(bits, decode):
    """До FH_STEPS шагов одним декодером: символы, израсходованные биты, ошибка."""
    symbols = []
    used = []
    err = 0
    for _ in range(FH_STEPS):
        symbols.append(decode(bits))
        err = bits.err
        used.append(bits.used())
        if err:
            break
    return symbols, used, err


def _fh_stream(codes, syms, picks, truncate=None):
    """Поток из кодов выбранных символов; truncate — обрезать до N байт."""
    by_symbol = {}
    for index, symbol in enumerate(syms):
        by_symbol[symbol] = codes[index]
    writer = _BitWriter()
    for symbol in picks:
        length, code = by_symbol[symbol]
        writer.code(code, length)
    blob = writer.raw()
    if truncate is not None:
        blob = blob[:truncate]
    return blob


def fast_huff_cases():
    """Корпус быстрой таблицы Хаффмана: счётчики, символы и битовый поток.

    Каждый случай прогоняется обоими декодерами; ожидания (число шагов до
    отказа и код ошибки) считает модель выше, а самопроверка ниже сверяет её
    с каноническими кодовыми словами, которые в поток и записаны.
    """
    import random
    generator = random.Random(20261209)

    def counts_of(lengths):
        counts = [0] * 16
        for length in lengths:
            counts[length] += 1
        return counts

    cases = []

    # 1. Ровно восемь бит на код: 256 кодов, таблица заполнена целиком.
    counts = counts_of([8] * 256)
    syms = list(range(256))
    picks = [generator.randrange(256) for _ in range(40)]
    cases.append(("flat8", counts, syms, picks, None))

    # 2. Граница 8/9 бит: 255 кодов по 8 бит и 2 по 9 (Крафт ровно 1).
    counts = counts_of([8] * 255 + [9] * 2)
    syms = list(range(257))
    picks = [255 if index % 5 == 0 else generator.randrange(255) for index in range(40)]
    cases.append(("bound89", counts, syms, picks, None))

    # 3. Длины 1..15: коды длиннее 9 бит уходят в канонический разбор.
    counts = counts_of([1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 15])
    syms = list(range(16))
    picks = [generator.randrange(16) for _ in range(40)]
    cases.append(("deep", counts, syms, picks, None))

    # 4. Смесь коротких и длинных кодов.
    counts = counts_of([2] + [3] * 2 + [6] * 3 + [8] * 4 + [10] * 5 + [12] * 6 + [14] * 7)
    syms = list(range(sum(counts)))
    picks = [generator.randrange(len(syms)) for _ in range(40)]
    cases.append(("mix", counts, syms, picks, None))

    # 5. Хвост потока: три байта на коды до трёх бит — последние шаги идут
    #    медленным путём (меньше девяти бит до конца входа).
    counts = counts_of([1, 2, 3, 3])
    syms = list(range(4))
    picks = [generator.randrange(4) for _ in range(40)]
    cases.append(("tail", counts, syms, picks, 3))

    # 6. Один байт входа и пустой вход.
    counts = counts_of([8] * 256)
    syms = list(range(256))
    picks = [generator.randrange(256) for _ in range(8)]
    cases.append(("one_byte", counts[:], syms[:], picks, 1))
    cases.append(("empty", counts[:], syms[:], [], 0))

    # 7. Отказ: единственный код длины 1, а поток целиком из единиц.
    counts = [0] * 16
    counts[1] = 1
    syms = [7]
    cases.append(("refuse", counts, syms, [], None, b"\xFF\xFF\xFF\xFF"))

    # 8. Переполнение Крафта: три кода длины 1 при пределе два — таблица не
    #    строится, все коды идут каноническим разбором.
    counts = [0] * 16
    counts[1] = 3
    syms = [1, 2, 3]
    cases.append(("overflow", counts, syms, [], None, b"\x00\x00\x00"))

    vectors = []
    for case in cases:
        name, counts, syms, picks, truncate = case[:5]
        fixed_stream = case[5] if len(case) > 5 else None
        if fixed_stream is None:
            stream = _fh_stream(_fh_codes(counts), syms, picks, truncate)
        else:
            stream = fixed_stream
        table = _fh_build(counts, syms)
        fast_ok = 1 if table is not None else 0
        canon_syms, canon_used, canon_err = _fh_walk(_FhBits(stream),
                                                     lambda bits: _fh_canonical_decode(bits, counts, syms))
        if table is None:
            table = [0] * 512
        _fast_syms, fast_used, fast_err = _fh_walk(_FhBits(stream),
                                                  lambda bits: _fh_decode(bits, table, counts, syms))
        if canon_err != fast_err or canon_used != fast_used:
            raise SystemExit("быстрый Хаффман %s: декодеры разошлись (%r/%r, %r/%r)" % (
                name, canon_err, fast_err, canon_used, fast_used))
        if picks:
            # шаг отказа символом не считается: на нём декодер вернул 0/-1
            limit = len(canon_syms) - 1 if canon_err else len(canon_syms)
            limit = min(limit, len(picks))
            if canon_syms[:limit] != picks[:limit]:
                raise SystemExit("быстрый Хаффман %s: канонический разбор дал %r, а в поток "
                                 "записаны %r" % (name, canon_syms[:limit], picks[:limit]))
        if table is not None and fast_ok:
            for index, symbol in enumerate(syms):
                length, code = _fh_codes(counts)[index]
                if length > 9:
                    continue
                entry = table[_fh_reverse(code, length)]
                if (entry & 0x1FF) != symbol or ((entry >> 9) & 0x0F) != length:
                    raise SystemExit("быстрый Хаффман %s: запись таблицы %d не сошлась" % (
                        name, code << (9 - length)))
        vectors.append({
            "name": name,
            "stream": stream,
            "counts": counts,
            "syms": syms,
            "expect_err": canon_err,
            "expect_steps": len(canon_syms),
            "fast_ok": fast_ok,
            "symbols": canon_syms,
            "used": canon_used,
        })
    return vectors


def print_fast_huff(vectors):
    print("")
    print("БЫСТРЫЙ ХАФФМАН (дифференциальный корпус):")
    for vector in vectors:
        _symbols = vector["symbols"]
        tail = "отказ %d на шаге %d" % (vector["expect_err"], vector["expect_steps"]) \
            if vector["expect_err"] else "шагов %d" % vector["expect_steps"]
        print("  %-8s счётчиков %-3d символов %-3d поток=%-4d таблица=%d %s" % (
            vector["name"], sum(vector["counts"]), len(vector["syms"]),
            len(vector["stream"]), vector["fast_ok"], tail))


def emit_fast_huff(path):
    vectors = fast_huff_cases()
    lines = []
    lines.append("")
    lines.append("; --- БЫСТРЫЙ ХАФФМАН (срез 19) ---")
    lines.append("%%define FH_COUNT %d" % len(vectors))
    lines.append("%%define FH_STEPS %d" % FH_STEPS)
    for index, vector in enumerate(vectors):
        lines.append("%%define FH_SYMS_%d %d" % (index, len(vector["syms"])))
    lines.append("section .rodata align=16")
    for index, vector in enumerate(vectors):
        lines.append("fh_stream_%d:" % index)
        blob = vector["stream"] if vector["stream"] else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
        lines.append("fh_counts_%d:" % index)
        for offset in range(0, 16, 8):
            chunk = vector["counts"][offset:offset + 8]
            lines.append("    dd " + ", ".join(str(value) for value in chunk))
        lines.append("fh_syms_%d:" % index)
        blob = vector["syms"] if vector["syms"] else [0]
        for offset in range(0, len(blob), 8):
            chunk = blob[offset:offset + 8]
            lines.append("    dd " + ", ".join(str(value) for value in chunk))
    lines.append("")
    lines.append("align 16")
    lines.append("fh_table:")
    for index, vector in enumerate(vectors):
        lines.append("    dq fh_stream_%d" % index)
        lines.append("    dd %d" % len(vector["stream"]))
        lines.append("    dd %d" % vector["expect_err"])
        lines.append("    dq fh_counts_%d" % index)
        lines.append("    dq fh_syms_%d" % index)
        lines.append("    dd %d" % vector["fast_ok"])
        lines.append("    dd %d" % vector["expect_steps"])
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


def emit_delta_pack(path):
    base, target = delta_pack_objects()
    delta = delta_model(base, target)
    if delta is None:
        raise SystemExit("модель не построила дельту для пары объектов")
    lines = []
    lines.append("")
    lines.append("; --- PACK с OFS_DELTA ---")
    lines.append("%%define DP_BASE_LEN %d" % len(base))
    lines.append("%%define DP_TARGET_LEN %d" % len(target))
    lines.append("%%define DP_DELTA_LEN %d" % len(delta))
    lines.append("section .rodata align=16")
    lines.append("dp_base:")
    for offset in range(0, len(base), 16):
        chunk = base[offset:offset + 16]
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("dp_target:")
    for offset in range(0, len(target), 16):
        chunk = target[offset:offset + 16]
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))
    return base, target, delta


def emit_delta(vectors, path):
    lines = []
    lines.append("")
    lines.append("; --- ДЕЛЬТА ---")
    lines.append("%%define DELTA_MAX_BASE %d" % DELTA_MAX_BASE)
    lines.append("%%define DELTA_CASE_COUNT %d" % len(vectors["create"]))
    lines.append("section .rodata align=16")

    lines.append("")
    lines.append("%%define DELTA_VARINT_COUNT %d" % len(vectors["varint"]))
    lines.append("align 16")
    lines.append("delta_varint_table:")
    for value, encoded in vectors["varint"]:
        padded = list(encoded) + [0] * (8 - len(encoded))
        lines.append("    dq %d" % value)
        lines.append("    dd %d" % len(encoded))
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in padded))
        lines.append("    db 0, 0, 0, 0")

    lines.append("")
    lines.append("%%define DELTA_COPY_COUNT %d" % len(vectors["copy"]))
    lines.append("align 16")
    lines.append("delta_copy_table:")
    for offset, size, encoded in vectors["copy"]:
        padded = list(encoded) + [0] * (16 - len(encoded))
        lines.append("    dd %d" % offset)
        lines.append("    dd %d" % size)
        lines.append("    dd %d" % len(encoded))
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in padded))

    lines.append("")
    lines.append("%%define DELTA_EMIT_COUNT %d" % len(vectors["emit"]))
    lines.append("align 16")
    lines.append("delta_emit_table:")
    for offset, length, encoded in vectors["emit"]:
        padded = list(encoded) + [0] * (16 - len(encoded))
        lines.append("    dd %d" % offset)
        lines.append("    dd %d" % length)
        lines.append("    dd %d" % len(encoded))
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in padded))

    for group, count_name, table_name in (
        ("insert", "DELTA_INSERT_COUNT", "delta_insert_table"),
        ("flush", "DELTA_FLUSH_COUNT", "delta_flush_table"),
    ):
        lines.append("")
        lines.append("%%define %s %d" % (count_name, len(vectors[group])))
        for index, (data, expected) in enumerate(vectors[group]):
            lines.append("delta_%s_src_%d:" % (group, index))
            blob = data if data else b"\x00"
            for offset in range(0, len(blob), 16):
                chunk = blob[offset:offset + 16]
                lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
            lines.append("delta_%s_exp_%d:" % (group, index))
            blob = expected if expected else b"\x00"
            for offset in range(0, len(blob), 16):
                chunk = blob[offset:offset + 16]
                lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
        lines.append("")
        lines.append("align 16")
        lines.append("%s:" % table_name)
        for index, (data, expected) in enumerate(vectors[group]):
            lines.append("    dq delta_%s_src_%d" % (group, index))
            lines.append("    dd %d" % len(data))
            lines.append("    dd %d" % len(expected))
            lines.append("    dq delta_%s_exp_%d" % (group, index))

    lines.append("")
    lines.append("%%define DELTA_MATCH_COUNT %d" % len(vectors["match"]))
    for index, (left, right, limit) in enumerate(vectors["match"]):
        lines.append("delta_match_left_%d:" % index)
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in left))
        lines.append("delta_match_right_%d:" % index)
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in right))
    lines.append("")
    lines.append("align 16")
    lines.append("delta_match_table:")
    for index, (left, right, limit) in enumerate(vectors["match"]):
        expected = 0
        while expected < min(limit, len(left), len(right)) and left[expected] == right[expected]:
            expected += 1
        lines.append("    dq delta_match_left_%d" % index)
        lines.append("    dq delta_match_right_%d" % index)
        lines.append("    dd %d" % limit)
        lines.append("    dd %d" % expected)

    lines.append("")
    lines.append("%%define DELTA_HASH_COUNT %d" % len(vectors["hash"]))
    lines.append("align 16")
    lines.append("delta_hash_table:")
    for window, expected in vectors["hash"]:
        lines.append("    dd 0x%08X" % int.from_bytes(window, "little"))
        lines.append("    dd %d" % expected)

    lines.append("")
    for index, (_name, base, target) in enumerate(vectors["create"]):
        lines.append("delta_base_%d:" % index)
        blob = base if base else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
        lines.append("delta_target_%d:" % index)
        blob = target if target else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    lines.append("align 16")
    lines.append("delta_table:")
    for index, (_name, base, target) in enumerate(vectors["create"]):
        lines.append("    dq delta_base_%d" % index)
        lines.append("    dd %d" % len(base))
        lines.append("    dd 0")
        lines.append("    dq delta_target_%d" % index)
        lines.append("    dd %d" % len(target))
        lines.append("    dd 0")

    # Срез 50: предел вывода max_size (delta_max_cases). Запись таблицы —
    # 32 байта: база, длина базы, цель, длина цели, предел, добивка.
    lines.append("")
    lines.append("%%define DELTA_MAX_CASE_COUNT %d" % len(vectors["max"]))
    for index, (_name, base, target, _limit) in enumerate(vectors["max"]):
        lines.append("delta_max_base_%d:" % index)
        blob = base if base else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
        lines.append("delta_max_target_%d:" % index)
        blob = target if target else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    lines.append("align 16")
    lines.append("delta_max_table:")
    for index, (_name, base, target, limit) in enumerate(vectors["max"]):
        lines.append("    dq delta_max_base_%d" % index)
        lines.append("    dd %d" % len(base))
        lines.append("    dd 0")
        lines.append("    dq delta_max_target_%d" % index)
        lines.append("    dd %d" % len(target))
        lines.append("    dd %d" % limit)
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


# --- Adler-32 (срез 26): блочная обработка, границы NMAX и хвосты ---
#
# Ядро считает Adler блоками не длиннее NMAX = 5552 байт: за блок 32-битные
# аккумуляторы a и b не переполняются (255*n*(n+1)/2 + (n+1)*(65521-1) < 2^32),
# поэтому модуль берётся один раз на блок, а не на каждом байте.
ADLER_PATTERN_LEN = 11104          # два полных блока NMAX (11104 = 2 * 5552)
# Длины сверх двух блоков: в харнесс они не идут (гейт покрытия ставит точку
# останова на каждую инструкцию, а развёрнутый цикл — три инструкции на байт:
# прогон на мегабайте занял бы часы). Ядро сверяется с zlib на этих длинах в
# build/26_check.c, здесь эталон печатается и сверяется с моделью на Python.
ADLER_LONG_LENS = (65535, 65536, 1 << 20)


def adler_pattern(length):
    """Байтовый узор харнесса: pattern[i] = (i * 7 + 3) & 0xFF."""
    return bytes([(i * 7 + 3) & 0xFF for i in range(length)])


def adler_ff(length):
    return bytes([0xFF]) * length


# (имя, данные: "p" — узор, "f" — одни 0xFF, start, end, начальный adler).
# Начальный adler "cont" — продолжение: адлер узора [0:5552), то есть второй
# вызов подряд даёт то же, что один вызов на всём диапазоне.
ADLER_CASES = [
    ("empty", "p", 0, 0, 1),
    ("empty_mid", "p", 5, 5, 0x00010001),
] + [
    ("len%d" % size, "p", 0, size, 1) for size in range(1, 18)
] + [
    ("len255", "p", 0, 255, 1),
    ("len256_ff", "f", 0, 256, 1),
    ("ff5", "f", 0, 5, 1),
    ("sub_start", "p", 7, 23, 1),
    ("sub_start_ff", "f", 3, 19, 0x00020003),
    ("cont_tail", "p", 5552, 5572, "cont"),
    ("nmax_m1", "p", 0, 5551, 1),
    ("nmax_ff", "f", 0, 5552, 0x00010001),
    ("nmax_p1", "p", 0, 5553, 1),
    ("blocks2", "f", 0, 11104, 1),
]


def adler_model(chunk, init=1):
    """Адлер по определению, без разбиения на блоки: вторая модель.

    a = (a0 + сумма байт) mod BASE;
    b = (b0 + n*a0 + сумма (n-i)*x[i]) mod BASE.
    """
    count = len(chunk)
    total = sum(chunk)
    weighted = 0
    for index, byte in enumerate(chunk):
        weighted += (count - index) * byte
    low = init & 0xFFFF
    high = (init >> 16) & 0xFFFF
    a = (low + total) % 65521
    b = (high + count * low + weighted) % 65521
    return (a | (b << 16)) & 0xFFFFFFFF


def adler_cases():
    """Случаи для харнесса: эталон — zlib.adler32, вторая проверка — модель."""
    pattern = adler_pattern(ADLER_PATTERN_LEN)
    ff = adler_ff(ADLER_PATTERN_LEN)
    continuation = zlib.adler32(pattern[:5552]) & 0xFFFFFFFF
    rows = []
    for name, kind, start, end, init in ADLER_CASES:
        data = ff if kind == "f" else pattern
        init_value = continuation if init == "cont" else init
        chunk = data[start:end]
        expected = zlib.adler32(chunk, init_value) & 0xFFFFFFFF
        model = adler_model(chunk, init_value)
        if model != expected:
            raise SystemExit("adler: модель 0x%08X не равна zlib 0x%08X на %s"
                             % (model, expected, name))
        rows.append({"name": name, "kind": kind, "start": start, "end": end,
                     "init": init_value, "expected": expected})
    return rows


def adler_long_cases():
    """Длины сверх двух блоков: только эталон для отчёта, в харнесс не идут."""
    rows = []
    for size in ADLER_LONG_LENS:
        for label, data in (("pattern", adler_pattern(size)), ("ff", adler_ff(size))):
            rows.append({"name": "len%d_%s" % (size, label), "bytes": size,
                         "expected": zlib.adler32(data) & 0xFFFFFFFF})
    return rows


def print_adler(rows, long_rows):
    print("")
    print("ADLER-32 (блоки NMAX = 5552, харнесс):")
    for row in rows:
        print("  %-13s байт=%-6d старт=%-6d adler=0x%08X" % (
            row["name"], row["end"] - row["start"], row["start"], row["expected"]))
    print("  длины сверх двух блоков (эталон; ядро сверяется в build/26_check):")
    for row in long_rows:
        print("    %-16s байт=%-8d adler=0x%08X" % (
            row["name"], row["bytes"], row["expected"]))


def emit_adler(rows, path):
    pattern = adler_pattern(ADLER_PATTERN_LEN)
    lines = []
    lines.append("")
    lines.append("; --- ADLER-32 (срез 26): блоки NMAX, развёртка и хвосты ---")
    lines.append("%%define ADLER_COUNT %d" % len(rows))
    lines.append("section .rodata align=16")
    lines.append("adler_pattern_data:")
    for offset in range(0, len(pattern), 16):
        chunk = pattern[offset:offset + 16]
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("adler_ff_data:")
    lines.append("    times %d db 0xFF" % ADLER_PATTERN_LEN)
    lines.append("adler_empty_data:")
    lines.append("    db 0")
    lines.append("")
    lines.append("align 8")
    lines.append("adler_case_table:")
    for row in rows:
        base = "adler_ff_data" if row["kind"] == "f" else "adler_pattern_data"
        lines.append("    dq %s" % base)
        lines.append("    dq %d" % row["start"])
        lines.append("    dq %d" % row["end"])
        lines.append("    dd 0x%08X" % row["init"])
        lines.append("    dd 0x%08X" % row["expected"])
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


def main():
    parser = argparse.ArgumentParser(description="эталонные векторы модуля")
    parser.add_argument("--out", default=None, help="путь к сгенерированному vectors.inc")
    parser.add_argument("--pack-out", default=None, help="куда положить эталонный packfile")
    args = parser.parse_args()
    check_sha256_reference()
    check_b64_reference()
    rows = build_rows()
    print_table(rows)
    ofs_rows = [(rel, encode_ofs_distance(rel)) for rel in OFS_VECTORS]
    print("")
    print("OFS_DELTA:")
    for rel, encoded in ofs_rows:
        print("  rel=%-12d len=%d bytes=%s" % (rel, len(encoded), " ".join("%02x" % b for b in encoded)))
    print("")
    print("SHA1:")
    for name, data in SHA1_VECTORS:
        print("  %-12s len=%-5d %s" % (name, len(data), hashlib.sha1(data, usedforsecurity=False).hexdigest()))
    print("")
    print("SHA256:")
    for name, data in SHA256_VECTORS:
        print("  %-12s len=%-5d %s" % (name, len(data), hashlib.sha256(data).hexdigest()))
    print("")
    print("BASE64:")
    for name, encoded, expected in B64_CASES:
        if expected is None:
            print("  %-12s len=%-5d ОТКАЗ" % (name, len(encoded)))
        else:
            print("  %-12s len=%-5d байт=%d %s" % (
                name, len(encoded), len(expected), expected[:8].hex()))
    obj_vectors = objmodel_vectors()
    print("")
    print("OBJECT MODEL:")
    for vector in obj_vectors:
        print("  %-14s тип=%d тело=%-4d полей=%d sha=%s" % (
            vector["name"], vector["type"], len(vector["body"]),
            len(vector["marks"]), vector["sha_hex"]))
    refnames = refname_cases()
    loose = loose_ref_vectors()
    shorts = shortname_vectors()
    packed_cases = packed_refs_vectors()
    idx_cases = odb_idx_vectors()
    print("")
    print("REFS:")
    print("  имён: %d (корректных %d)" % (
        len(refnames), sum(1 for _name, valid in refnames if valid)))
    print("  свободных ссылок: %d (sha %d, символических %d, отказ %d)" % (
        len(loose),
        sum(1 for vector in loose if vector["kind"] == 1),
        sum(1 for vector in loose if vector["kind"] == 2),
        sum(1 for vector in loose if vector["kind"] == 0)))
    print("  коротких имён: %d" % len(shorts))
    print("  packed-refs: %d наборов, записей %d" % (
        len(packed_cases),
        sum(len(case["records"]) for case in packed_cases)))
    print("  строк objects.idx: %d (верных %d)" % (
        len(idx_cases), sum(1 for case in idx_cases if case["valid"])))
    odb = odb_slice_vectors()
    print("")
    print("ODB:")
    print("  деревьев: %d (записей %d), битых тел: %d, обрезанный хвост: "
          "%d записей" % (
              len(odb["trees"]),
              sum(len(tree["entries"]) for tree in odb["trees"]),
              len(odb["bad_trees"]), odb["tail"]["entries"]))
    for tree in odb["trees"]:
        print("    %-5s %s: %s" % (
            tree["label"], tree["sha"][:12],
            " ".join("%s %s" % (entry["mode_text"].decode("ascii"),
                                entry["name"].decode("utf-8", "replace"))
                     for entry in tree["entries"])))
    print("  тегов: %d, случаев tag_field: %d" % (
        len(odb["tags"]), len(odb["tag_cases"])))
    print("  записей objects.idx: %d, проверок odb_idx_find: %d" % (
        len(odb["idx"]["records"]), len(odb["idx"]["finds"])))
    packread = packread_vectors()
    print("")
    print("PACK READ:")
    for pack in packread["packs"]:
        print("  пак %-10s версия %d, объектов %d, %s" % (
            pack["label"], pack["version"], pack["count"],
            "синтетика" if pack["synthetic"] else "git"))
        print("    записей: %d, из них OFS_DELTA %d, REF_DELTA %d" % (
            len(pack["entries"]),
            sum(1 for entry in pack["entries"] if entry["type"] == 6),
            sum(1 for entry in pack["entries"] if entry["type"] == 7)))
    print("  заголовков пака: %d (отрицаний %d)" % (
        len(packread["header_cases"]),
        sum(1 for case in packread["header_cases"]
            if not case["expect"])))
    print("  заголовков записей: %d (отрицаний %d)" % (
        len(packread["rec_cases"]),
        sum(1 for case in packread["rec_cases"]
            if not case["expect"])))
    print("  расстояний OFS: %d (отрицаний %d)" % (
        len(packread["ofs_cases"]),
        sum(1 for case in packread["ofs_cases"]
            if not case["expect"])))
    print("  SHA базы REF: %d (отрицаний %d)" % (
        len(packread["ref_cases"]),
        sum(1 for case in packread["ref_cases"]
            if not case["expect"])))
    packinflate = packinflate_vectors(packread)
    print_packinflate(packinflate)
    odbio = odbio_vectors()
    print_odbio(odbio)
    idxhash = idxhash_vectors(odbio)
    gitidx = gitidx_vectors()
    gitidx_prefix = gitidx_prefix_vectors()
    odbio["fallback_region"] = max(odbio["fallback_region"],
                                   idxhash["fallback_region"],
                                   gitidx["fallback_region"],
                                   len(gitidx_prefix["idx"]))
    print_idxhash(idxhash)
    print_gitidx(gitidx)
    print_gitidx_prefix(gitidx_prefix)
    hist = history_vectors()
    print_history(hist)
    capi = capi_vectors(odbio, idxhash)
    print_capi(capi)
    deltas = delta_vectors()
    print_delta(deltas)
    print_inflate(inflate_cases())
    fh_vectors = fast_huff_cases()
    print_fast_huff(fh_vectors)
    capi21 = capi21_vectors()
    print_capi21(capi21)
    capi25 = capi25_vectors()
    print_capi25(capi25)
    adler_rows = adler_cases()
    print_adler(adler_rows, adler_long_cases())
    if args.out:
        emit_inc(rows, args.out)
        emit_ofs(ofs_rows, args.out)
        emit_sha1(args.out)
        emit_sha256(args.out)
        emit_b64(args.out)
        emit_objmodel(obj_vectors, args.out)
        emit_refs(refnames, loose, shorts, packed_cases, idx_cases, args.out)
        emit_odb(odb, args.out)
        emit_packread(packread, args.out)
        emit_packinflate(packinflate, args.out)
        emit_odbio(odbio, args.out)
        emit_idxhash(idxhash, args.out)
        emit_history(hist, args.out)
        emit_capi(capi, args.out)
        expected_pack = emit_pack(args.out)
        emit_delta(deltas, args.out)
        base, target, delta = emit_delta_pack(args.out)
        emit_huff(args.out)
        emit_inflate(args.out)
        emit_fast_huff(args.out)
        emit_capi21(capi21, args.out)
        emit_capi25(capi25, args.out)
        emit_gitidx(gitidx, args.out)
        emit_gitidx_prefix(gitidx_prefix, args.out)
        emit_adler(adler_rows, args.out)
        print("")
        print("ПАК С ДЕЛЬТОЙ: база %d байт, цель %d байт, дельта %d байт" % (
            len(base), len(target), len(delta)))
        if args.pack_out:
            with open(args.pack_out, "wb") as handle:
                handle.write(expected_pack)
            print("эталонный пак: %s (%d байт)" % (args.pack_out, len(expected_pack)))
        print("")
        print("записано: %s" % args.out)


def encode_ofs_distance(rel):
    """Та же схема, что в проекте: varint с прибавлением единицы, старший байт первым."""
    if rel <= 0:
        return bytes([0])
    current = rel & 0xFFFFFFFF
    groups = []
    while True:
        group = current & 0x7F
        groups.append(group)
        current = ((current - group) >> 7) - 1
        if current < 0:
            break
    groups.reverse()
    for index in range(len(groups) - 1):
        groups[index] |= 0x80
    return bytes(groups)


OFS_VECTORS = [0, 1, 127, 128, 129, 255, 256, 16511, 16512, 0x7FFFFF, 0xFFFFFFFF]

SHA1_VECTORS = [
    ("empty", b""),
    ("abc", b"abc"),
    ("a55", b"a" * 55),
    ("a56", b"a" * 56),
    ("a64", b"a" * 64),
    ("a65", b"a" * 65),
    ("standard_56", b"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
    ("fox", b"The quick brown fox jumps over the lazy dog"),
    ("a1000", b"a" * 1000),
]

SHA256_VECTORS = [
    ("empty", b""),
    ("abc", b"abc"),
    ("a55", b"a" * 55),
    ("a56", b"a" * 56),
    ("a64", b"a" * 64),
    ("a1000", b"a" * 1000),
]

# Опубликованные эталоны FIPS 180-4 / RFC 6234: ими проверяется, что hashlib
# в этой среде считает то же самое. Расхождение останавливает генерацию.
SHA256_KNOWN = [
    (b"", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"),
    (b"abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"),
    (b"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
     "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"),
]


def check_sha256_reference():
    """Сверка hashlib.sha256 с опубликованными эталонами перед генерацией."""
    for data, expected in SHA256_KNOWN:
        got = hashlib.sha256(data).hexdigest()
        assert got == expected, "SHA-256: hashlib не совпал с эталоном RFC 6234 на %r" % (data,)


# Base64: вход, эталонный выход и None для строк, которые b64decode отвергает.
# Длинный случай — 100 байт: 136 символов, хвост "==", в алфавите встречается '/'.
B64_LONG_DATA = bytes(range(1, 101))
B64_CASES = [
    ("empty", b"", b""),
    ("pad2", b"QQ==", b"A"),
    ("pad1", b"QUI=", b"AB"),
    ("plain", b"QUJD", b"ABC"),
    ("long", base64.b64encode(B64_LONG_DATA), B64_LONG_DATA),
    ("bad_char", b"QQ@=", None),
    ("bad_len", b"QUJ", None),
]


def check_b64_reference():
    """Сверка эталонов с base64.b64decode: валидные декодируются,
    невалидные отвергаются, каноничность валидных подтверждается b64encode."""
    for name, encoded, expected in B64_CASES:
        if expected is None:
            try:
                base64.b64decode(encoded, validate=True)
            except binascii.Error:
                continue
            raise AssertionError("base64: эталон %s принят b64decode" % name)
        assert base64.b64decode(encoded, validate=True) == expected, \
            "base64: эталон %s разошёлся с base64.b64decode" % name
        assert base64.b64encode(expected) == encoded, \
            "base64: эталон %s не каноничен (b64encode не возвращает вход)" % name


# --- Объектная модель git ---
# Номера типов совпадают с контрактом obj_parse_header.
OBJMODEL_TYPES = {1: "commit", 2: "tree", 3: "blob", 4: "tag"}

# Фиксированные личность и даты: SHA объектов не зависят от машины, и
# сгенерированный vectors.inc воспроизводится байт в байт.
OBJMODEL_IDENTITY = {
    "GIT_AUTHOR_NAME": "objmodel",
    "GIT_AUTHOR_EMAIL": "objmodel@example.invalid",
    "GIT_COMMITTER_NAME": "objmodel",
    "GIT_COMMITTER_EMAIL": "objmodel@example.invalid",
    "GIT_AUTHOR_DATE": "2000-01-01T00:00:00 +0000",
    "GIT_COMMITTER_DATE": "2000-01-01T00:00:00 +0000",
}

# Битые заголовки: отрицательные векторы obj_parse_header.
OBJMODEL_BAD_HEADERS = [
    b"commit",
    b"commit x\x00",
    b"commit 007\x00",
    b"blob -1\x00",
    b"commit 5",
    b"xommit 3\x00",
]

# 40 символов, последний — не hex: отрицательный вектор sha_hex_to_bin.
OBJMODEL_BAD_HEX = b"0123456789abcdef" * 2 + b"0123456z"


def objmodel_vectors():
    """Объекты настоящего git: коммиты, дерево, блоб и тег.

    Возвращает список словарей с сырым телом, ожидаемым заголовком, двоичным
    SHA, списком tree/parent в порядке заголовка и первым tree. Ожидаемый SHA
    берётся из git rev-parse и сверяется с hashlib.sha1("тип размер\\0" + тело).
    """
    identity = os.environ.copy()
    identity.update(OBJMODEL_IDENTITY)
    with tempfile.TemporaryDirectory(prefix="objmodel-") as workdir:
        identity["HOME"] = workdir

        def git(*args, input=None):
            completed = subprocess.run(
                ["git", "-C", workdir,
                 "-c", "commit.gpgsign=false",
                 "-c", "tag.gpgSign=false"] + list(args),
                input=input, capture_output=True, env=identity)
            if completed.returncode != 0:
                raise RuntimeError("git %s: %s" % (
                    " ".join(args),
                    completed.stderr.decode("utf-8", "replace")[:2000]))
            return completed.stdout

        git("init", "-q")
        with open(os.path.join(workdir, "a.txt"), "wb") as handle:
            handle.write(b"hello objmodel\n")
        git("add", "a.txt")
        tree = git("write-tree").strip().decode("ascii")
        tree = git("rev-parse", tree).strip().decode("ascii")

        def commit(*args):
            return git("commit-tree", tree, *args).strip().decode("ascii")

        root = commit("-m", "root")
        one = commit("-p", root, "-m", "one parent")
        parent_a = commit("-p", root, "-m", "parent a")
        parent_b = commit("-p", root, "-m", "parent b")
        merge = commit("-p", parent_a, "-p", parent_b, "-p", one,
                       "-m", "merge with three parents")

        # Ложные строки в сообщении стоят в начале строки и имеют ровно
        # 40 hex: без остановки на пустой строке они попали бы в разбор.
        fake_message = (
            "subject\n"
            "\n"
            "tree %s\n"
            "parent %s\n"
            "prefix tree %s suffix\n" % (tree, one, root)
        ).encode("ascii")
        message_path = os.path.join(workdir, "message.txt")
        with open(message_path, "wb") as handle:
            handle.write(fake_message)
        fake = commit("-p", one, "-F", message_path)

        git("tag", "-a", "v1", "-m", "annotated tag", root)
        tag = git("rev-parse", "v1").strip().decode("ascii")
        blob = git("rev-parse", tree + ":a.txt").strip().decode("ascii")
        empty_blob = git("hash-object", "-w", "--stdin", input=b"").strip().decode("ascii")

        objects = [
            ("commit_one", 1, one),
            ("commit_merge3", 1, merge),
            ("commit_fake", 1, fake),
            ("tree", 2, tree),
            ("blob", 3, blob),
            ("blob_empty", 3, empty_blob),
            ("tag", 4, tag),
        ]
        vectors = []
        for name, kind, reference in objects:
            sha = git("rev-parse", reference).strip().decode("ascii")
            body = git("cat-file", OBJMODEL_TYPES[kind], sha)
            header = ("%s %d\0" % (OBJMODEL_TYPES[kind], len(body))).encode("ascii")
            digest = hashlib.sha1(header + body, usedforsecurity=False).digest()
            if digest.hex() != sha:
                raise AssertionError(
                    "objmodel: %s: sha1(заголовок + тело) %s не равен git %s" % (
                        name, digest.hex(), sha))
            marks = []
            if kind == 1:
                pretty = git("cat-file", "-p", sha)
                if pretty != body:
                    raise AssertionError("objmodel: %s: cat-file -p разошёлся с телом" % name)
                header_block = body.split(b"\n\n", 1)[0]
                for line in header_block.split(b"\n"):
                    if line.startswith(b"tree "):
                        marks.append((1, line[5:].decode("ascii")))
                    elif line.startswith(b"parent "):
                        marks.append((2, line[7:].decode("ascii")))
                if not marks or marks[0][0] != 1:
                    raise AssertionError("objmodel: %s: первое поле не tree" % name)
                for _mark_kind, hex_text in marks:
                    if len(hex_text) != 40 or hex_text != hex_text.lower():
                        raise AssertionError("objmodel: %s: не 40 строчных hex" % name)
                    if any(ch not in "0123456789abcdef" for ch in hex_text):
                        raise AssertionError("objmodel: %s: не hex" % name)
            if name == "commit_one" and sum(1 for mark in marks if mark[0] == 2) != 1:
                raise AssertionError("objmodel: commit_one: родителей не один")
            if name == "commit_merge3" and sum(1 for mark in marks if mark[0] == 2) != 3:
                raise AssertionError("objmodel: commit_merge3: родителей не три")
            if name == "commit_fake":
                message = body.split(b"\n\n", 1)[1]
                if ("\ntree %s\n" % tree).encode("ascii") not in message:
                    raise AssertionError("objmodel: commit_fake: нет ложного tree")
                if ("\nparent %s\n" % one).encode("ascii") not in message:
                    raise AssertionError("objmodel: commit_fake: нет ложного parent")
                if len(marks) != 2:
                    raise AssertionError("objmodel: commit_fake: ложные строки попали в заголовок")
            first_tree = None
            if marks:
                first_tree = bytes.fromhex(marks[0][1])
            vectors.append({
                "name": name,
                "type": kind,
                "body": body,
                "header": header,
                "sha_hex": sha,
                "sha_bin": digest,
                "first_tree": first_tree,
                "marks": marks,
            })
        return vectors


PACK_OBJECTS = [
    (3, b"hello\n"),
    (3, b""),
    (3, b"y" * 1000),
]

# Отдельный крупный объект: проверяет ветку нескольких stored-блоков (>65535 байт).
# Он не входит в общий пак, чтобы покрытие инструкций под gdb оставалось быстрым.
PACK_BIG = b"x" * 6000


def stored_deflate(data):
    """zlib с блоками deflate «как есть»: без сжатия, но формат соблюдён."""
    out = bytearray(b"\x78\x01")
    pos = 0
    while True:
        chunk = data[pos:pos + 65535]
        final = pos + len(chunk) >= len(data)
        out.append(0x01 if final else 0x00)
        length = len(chunk)
        out += struct.pack("<H", length)
        out += struct.pack("<H", (~length) & 0xFFFF)
        out += chunk
        pos += length
        if final:
            break
    out += struct.pack(">I", zlib.adler32(data) & 0xFFFFFFFF)
    return bytes(out)


def pack_varlen(type_code, size):
    out = bytearray()
    byte = (type_code << 4) | (size & 0x0F)
    size >>= 4
    while size:
        out.append(byte | 0x80)
        byte = size & 0x7F
        size >>= 7
    out.append(byte)
    return bytes(out)


def build_pack(objects):
    body = bytearray()
    body += b"PACK" + struct.pack(">I", 2) + struct.pack(">I", len(objects))
    for type_code, data in objects:
        body += pack_varlen(type_code, len(data))
        body += stored_deflate(data)
    return bytes(body) + hashlib.sha1(bytes(body), usedforsecurity=False).digest()


def emit_pack(path):
    expected = build_pack(PACK_OBJECTS)
    lines = []
    lines.append("")
    lines.append("; --- PACK ---")
    lines.append("%%define PACK_COUNT %d" % len(PACK_OBJECTS))
    lines.append("%%define PACK_EXPECTED_LEN %d" % len(expected))
    lines.append("section .rodata align=16")
    for index, (type_code, data) in enumerate(PACK_OBJECTS):
        lines.append("pack_data_%d:" % index)
        blob = data if data else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    lines.append("align 16")
    lines.append("pack_table:")
    for index, (type_code, data) in enumerate(PACK_OBJECTS):
        lines.append("    dq pack_data_%d" % index)
        lines.append("    dd %d" % type_code)
        lines.append("    dd %d" % len(data))
    lines.append("")
    lines.append("pack_expected:")
    for offset in range(0, len(expected), 16):
        chunk = expected[offset:offset + 16]
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    big_entry = pack_varlen(3, len(PACK_BIG)) + stored_deflate(PACK_BIG)
    lines.append("%%define PACK_BIG_LEN %d" % len(PACK_BIG))
    lines.append("%%define PACK_BIG_ENTRY_LEN %d" % len(big_entry))
    lines.append("align 16")
    lines.append("pack_big_data:")
    for offset in range(0, len(PACK_BIG), 16):
        chunk = PACK_BIG[offset:offset + 16]
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("align 16")
    lines.append("pack_big_expected:")
    for offset in range(0, len(big_entry), 16):
        chunk = big_entry[offset:offset + 16]
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))
    return expected


def emit_sha1(path):
    lines = []
    lines.append("")
    lines.append("; --- SHA-1 ---")
    lines.append("%%define SHA1_COUNT %d" % len(SHA1_VECTORS))
    lines.append("section .rodata align=16")
    for index, (_name, data) in enumerate(SHA1_VECTORS):
        lines.append("sha1_data_%d:" % index)
        blob = data if data else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    lines.append("align 8")
    lines.append("sha1_table:")
    for index, (_name, data) in enumerate(SHA1_VECTORS):
        digest = hashlib.sha1(data, usedforsecurity=False).digest()
        lines.append("    dq sha1_data_%d" % index)
        lines.append("    dd %d" % len(data))
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in digest))
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


def emit_sha256(path):
    lines = []
    lines.append("")
    lines.append("; --- SHA-256 ---")
    lines.append("%%define SHA256_COUNT %d" % len(SHA256_VECTORS))
    lines.append("section .rodata align=16")
    for index, (_name, data) in enumerate(SHA256_VECTORS):
        lines.append("sha256_data_%d:" % index)
        blob = data if data else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    lines.append("align 8")
    lines.append("sha256_table:")
    for index, (_name, data) in enumerate(SHA256_VECTORS):
        digest = hashlib.sha256(data).digest()
        lines.append("    dq sha256_data_%d" % index)
        lines.append("    dd %d" % len(data))
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in digest))
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


def emit_b64(path):
    lines = []
    lines.append("")
    lines.append("; --- BASE64 ---")
    lines.append("%%define B64_COUNT %d" % len(B64_CASES))
    lines.append("section .rodata align=16")
    for index, (_name, encoded, expected) in enumerate(B64_CASES):
        lines.append("b64_in_%d:" % index)
        blob = encoded if encoded else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
        if expected:
            lines.append("b64_exp_%d:" % index)
            for offset in range(0, len(expected), 16):
                chunk = expected[offset:offset + 16]
                lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    lines.append("align 8")
    lines.append("b64_table:")
    for index, (_name, encoded, expected) in enumerate(B64_CASES):
        lines.append("    dq b64_in_%d" % index)
        lines.append("    dd %d" % len(encoded))
        lines.append("    dd %d" % (-1 if expected is None else len(expected)))
        lines.append("    dq %s" % ("0" if not expected else "b64_exp_%d" % index))
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


def emit_objmodel(vectors, path):
    # Синтетическое тело для верхнего регистра hex в строках tree/parent:
    # git пишет строчные, а контракт commit_next_sha принимает любой hex.
    # Третья строка — "tree " с 'g' в хвосте: строка той же длины, но не hex,
    # она обязана быть пропущена.
    upper_tree = vectors[0]["marks"][0][1].upper()
    upper_parent = vectors[0]["marks"][1][1].upper()
    upper_bad = upper_tree[:-1] + "g"
    upper_body = (
        "tree %s\n"
        "parent %s\n"
        "tree %s\n"
        "author x <x@x> 0 +0000\n"
        "\n"
        "message\n" % (upper_tree, upper_parent, upper_bad)
    ).encode("ascii")
    lines = []
    lines.append("")
    lines.append("; --- OBJECT MODEL ---")
    lines.append("%%define OBJ_COUNT %d" % len(vectors))
    lines.append("%%define OBJ_BAD_COUNT %d" % len(OBJMODEL_BAD_HEADERS))
    lines.append("%%define OBJ_UPPER_BODY_LEN %d" % len(upper_body))
    lines.append("section .rodata align=16")

    def add_bytes(label, data):
        lines.append(label + ":")
        blob = data if data else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))

    for index, vector in enumerate(vectors):
        add_bytes("obj_body_%d" % index, vector["body"])
        add_bytes("obj_hdr_%d" % index, vector["header"])
        add_bytes("obj_sha_%d" % index, vector["sha_bin"])
        if vector["first_tree"] is not None:
            add_bytes("obj_tree_%d" % index, vector["first_tree"])
        add_bytes("obj_hex_%d" % index, vector["sha_hex"].encode("ascii"))
        for mark_index, (kind, hex_text) in enumerate(vector["marks"]):
            add_bytes("obj_mark_%d_%d" % (index, mark_index), hex_text.encode("ascii"))
    add_bytes("obj_badhex", OBJMODEL_BAD_HEX)
    add_bytes("obj_upperhex", vectors[0]["sha_hex"].upper().encode("ascii"))
    add_bytes("obj_upper_bin", vectors[0]["sha_bin"])
    add_bytes("obj_upper_body", upper_body)
    add_bytes("obj_upper_tree", upper_tree.encode("ascii"))
    add_bytes("obj_upper_parent", upper_parent.encode("ascii"))
    for index, data in enumerate(OBJMODEL_BAD_HEADERS):
        add_bytes("obj_bad_%d" % index, data)
    lines.append("")
    lines.append("align 8")
    lines.append("obj_table:")
    for index, vector in enumerate(vectors):
        lines.append("    dq obj_body_%d" % index)
        lines.append("    dd %d" % len(vector["body"]))
        lines.append("    dd %d" % vector["type"])
        lines.append("    dq obj_hdr_%d" % index)
        lines.append("    dd %d" % len(vector["header"]))
        lines.append("    dd %d" % len(vector["marks"]))
        lines.append("    dq obj_sha_%d" % index)
        if vector["first_tree"] is None:
            lines.append("    dq 0")
        else:
            lines.append("    dq obj_tree_%d" % index)
        if vector["marks"]:
            lines.append("    dq obj_marks_%d" % index)
        else:
            lines.append("    dq 0")
        lines.append("    dq obj_hex_%d" % index)
    lines.append("")
    lines.append("align 8")
    for index, vector in enumerate(vectors):
        if not vector["marks"]:
            continue
        lines.append("obj_marks_%d:" % index)
        for mark_index, (kind, hex_text) in enumerate(vector["marks"]):
            lines.append("    dd %d" % kind)
            lines.append("    dd 0")
            lines.append("    dq obj_mark_%d_%d" % (index, mark_index))
    lines.append("")
    lines.append("align 8")
    lines.append("obj_bad_table:")
    for index, data in enumerate(OBJMODEL_BAD_HEADERS):
        lines.append("    dq obj_bad_%d" % index)
        lines.append("    dd %d" % len(data))
        lines.append("    dd 0")
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


def emit_ofs(rows, path):
    lines = []
    lines.append("")
    lines.append("; --- OFS_DELTA ---")
    lines.append("%%define OFS_COUNT %d" % len(rows))
    lines.append("")
    lines.append("align 16")
    lines.append("ofs_table:")
    for rel, encoded in rows:
        lines.append("    dd %d" % rel)
        lines.append("    dd %d" % len(encoded))
        padded = list(encoded) + [0] * (5 - len(encoded))
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in padded))
        lines.append("    db 0, 0, 0")
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


# --- Ссылки git: имена, свободные файлы, packed-refs, строка objects.idx ---
# Векторы строит настоящий git: код выхода check-ref-format, update-ref и
# symbolic-ref во временном репозитории, pack-refs --all и for-each-ref,
# objects.idx собирает tools/make_store.py из соседнего дерева сервера.

# Явные имена: по одному на каждое правило check-ref-format.
REFNAME_EXPLICIT = [
    b"", b"@", b"a", b"a.b", b"a/b", b"refs", b"refs/", b"HEAD",
    b"refs/heads/main", b"refs/tags/v1", b"refs/heads/a/b", b"refs/heads/x/y/z",
    b"refs/stash", b"refs/heads/a-b", b"refs/heads/UP",
    # '.' в начале компонента, "..", хвостовая точка
    b"refs/heads/.a", b"refs/heads/a/.b", b"refs/heads/.", b"refs/heads/..",
    b"refs/heads/..a", b"refs/heads/a..b", b"refs/heads/a...b",
    b"refs/heads/x.", b"refs/heads/x./y", b"refs/heads/x.y.", b"refs/heads/a.",
    # ".lock" на конце компонента
    b"refs/heads/x.lock", b"refs/heads/x.lock/y", b"refs/heads/.lock",
    b"refs/heads/x.lock.lock", b"refs/heads/x.LOCK", b"refs/heads/x.lockx",
    # '/' в недопустимых местах
    b"/refs/heads/x", b"refs/heads/x/", b"refs//heads", b"refs/heads//x",
    b"refs/heads/a//b",
    # запрещённые символы
    b"refs/heads/a b", b"refs/heads/a\tb", b"refs/heads/a\nb",
    b"refs/heads/a~b", b"refs/heads/a^b", b"refs/heads/a:b",
    b"refs/heads/a?b", b"refs/heads/a*b", b"refs/heads/a[b",
    b"refs/heads/a\\b", b"refs/heads/a\x01b", b"refs/heads/a\x1fb",
    b"refs/heads/a\x7fb", b"refs/heads/a\rb",
    # "@{" и одиночные фигурные скобки
    b"refs/heads/a@{b", b"refs/heads/@{", b"refs/heads/x@{",
    b"refs/heads/a{b", b"refs/heads/a}b", b"refs/heads/a|b",
    b"refs/heads/a]b", b"refs/heads/a@b", b"refs/heads/@a",
    # байты 128..255 разрешены
    b"refs/heads/a\x80b", b"refs/heads/a\xffb", b"refs/heads/\xc3\xa9",
]

# Детерминированные комбинации: префикс каталога и компонент.
REFNAME_PREFIXES = [
    b"", b"refs/", b"refs/heads/", b"refs/tags/", b"refs/heads/x/",
    b"refs/heads/a.b/", b"refs//", b"/",
]

REFNAME_PARTS = [
    b"x", b"main", b"a.b", b"a..b", b".a", b"a.", b".", b"..",
    b"@", b"@{", b"a@b", b"{", b"a{b", b"a}b", b"a b", b"a\tb",
    b"a~b", b"a^b", b"a:b", b"a?b", b"a*b", b"a[b", b"a\\b",
    b"a\x01b", b"a\x7fb", b"a\x80b", b"a\xffb", b"a.lock",
    b"a.LOCK", b"x.lock.lock", b"a/b", b"a//b", b"a/", b"/a",
]


def check_refname(name):
    """Код выхода git check-ref-format: 0 — имя корректно."""
    completed = subprocess.run(
        [b"git", b"check-ref-format", name],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return 1 if completed.returncode == 0 else 0


def refname_cases():
    """Пары (имя, 1/0): ожидание — код выхода git check-ref-format.

    Имена, начинающиеся с '-', не берём: git разбирает их как опции и
    возвращает 129 ещё до проверки имени, поэтому код выхода перестаёт быть
    ответом check_refname_format.
    """
    names = []
    seen = set()

    def add(name):
        if name in seen or name.startswith(b"-"):
            return
        seen.add(name)
        names.append(name)

    for name in REFNAME_EXPLICIT:
        add(name)
    for prefix in REFNAME_PREFIXES:
        for part in REFNAME_PARTS:
            add(prefix + part)
    for prefix in (b"refs/heads/", b"refs/tags/", b"refs/"):
        for first in (b"a", b"x.y", b"x..y", b"x.lock", b"x."):
            for second in (b"b", b"y.z", b"y..z", b"y.lock"):
                for sep in (b"/", b"//", b"/x/.."):
                    add(prefix + first + sep + second)
    return [(name, check_refname(name)) for name in names]


# Свободные ссылки: те же правила разбора, что в refs/files-backend.c git:
# rtrim всего файла, затем "ref:" и пробелы или 40 hex.

def _refs_isspace(value):
    # isspace git: только \t, \n, \r и пробел (\v и \f — управляющие).
    return value in (0x09, 0x0A, 0x0D, 0x20)


def _refs_is_hex(byte):
    return (0x30 <= byte <= 0x39 or 0x41 <= byte <= 0x46 or
            0x61 <= byte <= 0x66)


def loose_model(content):
    """Модель ref_parse_loose: (вид, цель, двоичный sha)."""
    end = len(content)
    while end and _refs_isspace(content[end - 1]):
        end -= 1
    trimmed = content[:end]
    if trimmed.startswith(b"ref:"):
        pos = 4
        while pos < len(trimmed) and _refs_isspace(trimmed[pos]):
            pos += 1
        return 2, trimmed[pos:], None
    if end == 40 and all(_refs_is_hex(byte) for byte in trimmed):
        return 1, None, bytes.fromhex(trimmed.decode("ascii"))
    return 0, None, None


def loose_ref_vectors():
    """Файлы ссылок, созданные git update-ref и symbolic-ref, и их варианты.

    Для каждого варианта статус берётся у git: symbolic-ref или rev-parse
    --verify. Варианты, где наш разбор расходится с этими командами, в векторы
    не попадают: генератор останавливается.
    """
    identity = os.environ.copy()
    identity.update(OBJMODEL_IDENTITY)
    cases = []
    with tempfile.TemporaryDirectory(prefix="refs-loose-") as workdir:
        identity["HOME"] = workdir

        def git(*args, input=None):
            return subprocess.run(
                ["git", "-C", workdir,
                 "-c", "commit.gpgsign=false",
                 "-c", "tag.gpgSign=false"] + list(args),
                input=input, capture_output=True, env=identity)

        def git_ok(*args):
            completed = git(*args)
            if completed.returncode != 0:
                raise RuntimeError("git %s: %s" % (
                    " ".join(args),
                    completed.stderr.decode("utf-8", "replace")[:2000]))
            return completed.stdout

        git_ok("init", "-q")
        with open(os.path.join(workdir, "a.txt"), "wb") as handle:
            handle.write(b"refs\n")
        git_ok("add", "a.txt")
        tree = git_ok("write-tree").strip().decode("ascii")
        sha = git_ok("commit-tree", tree, "-m", "root").strip().decode("ascii")
        git_ok("update-ref", "refs/heads/canonical", sha)
        with open(os.path.join(workdir, ".git", "refs", "heads", "canonical"),
                  "rb") as handle:
            if handle.read() != (sha + "\n").encode("ascii"):
                raise RuntimeError("refs-loose: update-ref записал не sha и перевод строки")
        git_ok("symbolic-ref", "refs/heads/symbolic", "refs/heads/canonical")
        with open(os.path.join(workdir, ".git", "refs", "heads", "symbolic"),
                  "rb") as handle:
            if handle.read() != b"ref: refs/heads/canonical\n":
                raise RuntimeError("refs-loose: symbolic-ref записал неожиданное содержимое")

        variants = [
            ("sha_nl", (sha + "\n").encode("ascii")),
            ("sha_nonl", sha.encode("ascii")),
            ("sha_spaces", (sha + "   \n").encode("ascii")),
            ("sha_tabs", (sha + "\t \n\n").encode("ascii")),
            ("sha_space_kinds", (sha + "\t\r \n").encode("ascii")),
            ("sha_crlf", (sha + "\r\n").encode("ascii")),
            ("sha_upper", (sha.upper() + "\n").encode("ascii")),
            ("sym_space", b"ref: refs/heads/canonical\n"),
            ("sym_nospace", b"ref:refs/heads/canonical\n"),
            ("sym_many", b"ref:    refs/heads/canonical\n"),
            ("sym_tab", b"ref:\trefs/heads/canonical\n"),
            ("sym_nonl", b"ref: refs/heads/canonical"),
            ("sym_trail", b"ref: refs/heads/canonical   \n"),
            ("sym_missing", b"ref: refs/heads/missing\n"),
            ("sym_onelevel", b"ref: x\n"),
            ("sym_hex", b"ref:" + sha.encode("ascii") + b"\n"),
            ("neg_short", (sha[:-1] + "\n").encode("ascii")),
            ("neg_badhex", (sha[:-1] + "z\n").encode("ascii")),
            ("neg_empty", b""),
            ("neg_space_only", b"  \t\n\r"),
            ("neg_vtab_formfeed", (sha + "\v\f\n").encode("ascii")),
            ("neg_leading", (" " + sha + "\n").encode("ascii")),
            ("neg_no_colon", b"ref refs/heads/canonical\n"),
            ("neg_upper_ref", b"REF: refs/heads/canonical\n"),
            ("neg_garbage", b"garbage"),
            ("neg_control_tail", b"refs/heads/x\x01"),
            ("neg_short3", b"ab"),
            ("neg_not_sha", b"refs/heads/canonical\n"),
            ("neg_41hex", (sha + "a\n").encode("ascii")),
        ]
        refdir = os.path.join(workdir, ".git", "refs", "heads")
        for index, (label, content) in enumerate(variants):
            refname = "case%02d" % index
            with open(os.path.join(refdir, refname), "wb") as handle:
                handle.write(content)
            model_kind, model_target, model_sha = loose_model(content)
            symbolic = git("symbolic-ref", "refs/heads/" + refname)
            if symbolic.returncode == 0:
                target = symbolic.stdout
                if target.endswith(b"\n"):
                    target = target[:-1]
                git_kind, git_target, git_sha = 2, target, None
            else:
                resolved = git("rev-parse", "--verify", "refs/heads/" + refname)
                if resolved.returncode == 0:
                    git_kind = 1
                    git_target = None
                    git_sha = bytes.fromhex(resolved.stdout.strip().decode("ascii"))
                else:
                    git_kind, git_target, git_sha = 0, None, None
            if model_kind != git_kind:
                raise AssertionError(
                    "refs-loose: %s: модель %d, git %d" % (label, model_kind, git_kind))
            if model_kind == 2 and model_target != git_target:
                raise AssertionError(
                    "refs-loose: %s: цель %r, git %r" % (label, model_target, git_target))
            if model_kind == 1 and model_sha != git_sha:
                raise AssertionError("refs-loose: %s: sha разошёлся с git" % label)
            if model_kind == 1:
                sha_hex = content[:40].decode("ascii")
                sha_bin = bytes.fromhex(sha_hex)
                if sha_bin != git_sha:
                    raise AssertionError("refs-loose: %s: sha не равен rev-parse" % label)
            else:
                sha_hex = None
                sha_bin = None
            cases.append({
                "label": label,
                "content": content,
                "kind": model_kind,
                "target": model_target,
                "sha_hex": sha_hex,
                "sha_bin": sha_bin,
            })
    return cases


def shortname_vectors():
    """Полные имена refs/heads и refs/tags и %(refname:short) от git.

    Ветки и теги здесь одноуровневые: у вложенного refs/heads/feature/nest
    git печатает %(refname:short) = "feature/nest", а контракт
    ref_short_name требует последний компонент. Одноуровневые имена дают
    однозначное сравнение с git; равенство short последнему компоненту
    проверяется здесь же.
    """
    identity = os.environ.copy()
    identity.update(OBJMODEL_IDENTITY)
    cases = []
    with tempfile.TemporaryDirectory(prefix="refs-short-") as workdir:
        identity["HOME"] = workdir

        def git_ok(*args):
            completed = subprocess.run(
                ["git", "-C", workdir,
                 "-c", "commit.gpgsign=false",
                 "-c", "tag.gpgSign=false"] + list(args),
                capture_output=True, env=identity)
            if completed.returncode != 0:
                raise RuntimeError("git %s: %s" % (
                    " ".join(args),
                    completed.stderr.decode("utf-8", "replace")[:2000]))
            return completed.stdout

        git_ok("init", "-q")
        with open(os.path.join(workdir, "a.txt"), "wb") as handle:
            handle.write(b"short\n")
        git_ok("add", "a.txt")
        tree = git_ok("write-tree").strip().decode("ascii")
        sha = git_ok("commit-tree", tree, "-m", "root").strip().decode("ascii")
        for name in ("main", "master", "x.y", "a-b"):
            git_ok("update-ref", "refs/heads/" + name, sha)
        for name in ("v1", "v2.0"):
            git_ok("update-ref", "refs/tags/" + name, sha)
        listing = git_ok(
            "for-each-ref", "--format=%(refname) %(refname:short)",
            "refs/heads", "refs/tags")
        for line in listing.split(b"\n"):
            if not line:
                continue
            full, short = line.split(b" ", 1)
            if short != full.rsplit(b"/", 1)[1]:
                raise AssertionError(
                    # %% — чтобы «%(refname:short)» в тексте не считался ключом формата (mypy str-format)
                    "refs-short: %r: %%(refname:short) не последний компонент" % full)
            cases.append((full, short))
    if not cases:
        raise AssertionError("refs-short: git for-each-ref не дал имён")
    # Имена вне refs/heads и refs/tags и заведомо неверные: RAX = 0.
    for name in (b"HEAD", b"refs/heads/", b"refs//x", b"refs/heads/.x", b"@x"):
        cases.append((name, None))
    return cases


def packed_refs_vectors():
    """Содержимое packed-refs от git pack-refs --all и записи for-each-ref."""
    identity = os.environ.copy()
    identity.update(OBJMODEL_IDENTITY)
    cases = []
    with tempfile.TemporaryDirectory(prefix="refs-packed-") as workdir:
        identity["HOME"] = workdir

        def git(*args):
            return subprocess.run(
                ["git", "-C", workdir,
                 "-c", "commit.gpgsign=false",
                 "-c", "tag.gpgSign=false"] + list(args),
                capture_output=True, env=identity)

        def git_ok(*args):
            completed = git(*args)
            if completed.returncode != 0:
                raise RuntimeError("git %s: %s" % (
                    " ".join(args),
                    completed.stderr.decode("utf-8", "replace")[:2000]))
            return completed.stdout

        git_ok("init", "-q")
        with open(os.path.join(workdir, "a.txt"), "wb") as handle:
            handle.write(b"one\n")
        git_ok("add", "a.txt")
        tree_one = git_ok("write-tree").strip().decode("ascii")
        one = git_ok("commit-tree", tree_one, "-m", "one").strip().decode("ascii")
        with open(os.path.join(workdir, "a.txt"), "wb") as handle:
            handle.write(b"two\n")
        git_ok("add", "a.txt")
        tree_two = git_ok("write-tree").strip().decode("ascii")
        two = git_ok("commit-tree", tree_two, "-p", one, "-m", "two").strip().decode("ascii")
        git_ok("update-ref", "refs/heads/main", two)
        git_ok("update-ref", "refs/heads/master", one)
        git_ok("update-ref", "refs/heads/feature/nest", two)
        git_ok("update-ref", "refs/heads/x.y", one)
        git_ok("tag", "-a", "v1", "-m", "annotated tag", one)
        git_ok("tag", "light", two)
        git_ok("pack-refs", "--all")
        with open(os.path.join(workdir, ".git", "packed-refs"), "rb") as handle:
            content = handle.read()
        if not content.startswith(b"# pack-refs with:"):
            raise AssertionError("refs-packed: нет заголовка packed-refs")
        if b"\n^" not in content:
            raise AssertionError("refs-packed: нет строки '^' от annotated tag")
        listing = git_ok(
            "for-each-ref", "--format=%(objectname) %(refname)",
            "refs/heads", "refs/tags")
        expected = []
        for line in listing.split(b"\n"):
            if not line:
                continue
            object_name, name = line.split(b" ", 1)
            expected.append((object_name, name))
        file_records = []
        for line in content.split(b"\n"):
            if not line or line.startswith(b"#") or line.startswith(b"^"):
                continue
            if line[40:41] != b" ":
                raise AssertionError("refs-packed: строка без пробела после sha: %r" % line)
            file_records.append((line[:40], line[41:]))
        if file_records != expected:
            raise AssertionError("refs-packed: порядок файла разошёлся с for-each-ref")
        cases.append({"label": "real", "content": content, "records": expected})
        if content.endswith(b"\n"):
            cases.append({"label": "no_final_newline",
                          "content": content[:-1], "records": expected})
        sha_a = expected[0][0]
        sha_b = expected[1][0]
        synthetic = (
            b"# synthetic packed-refs\n"
            b"\n"
            b"^" + sha_a + b"\n"
            b"short line\n" +
            b"z" * 40 + b" refs/heads/badhex\n" +
            b"\x80" * 40 + b" refs/heads/high\n" +
            sha_a + b"\trefs/heads/tabbed\n" +
            sha_a + b" refs/heads/good\n" +
            sha_b.upper() + b" refs/heads/upper\n" +
            sha_b + b" refs/heads/final")
        cases.append({
            "label": "synthetic",
            "content": synthetic,
            "records": [
                (sha_a, b"refs/heads/good"),
                (sha_b.upper(), b"refs/heads/upper"),
                (sha_b, b"refs/heads/final"),
            ],
        })
    return cases


def odb_idx_vectors():
    """Строки objects.idx от make_store.py и битые варианты."""
    script = os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "..",
        "git-on-cloudflare-native", "tools", "make_store.py")
    if not os.path.exists(script):
        raise RuntimeError(
            "refs-векторы: не найден %s (нужно соседнее дерево "
            "git-on-cloudflare-native)" % script)
    identity = os.environ.copy()
    identity.update(OBJMODEL_IDENTITY)
    cases = []
    with tempfile.TemporaryDirectory(prefix="refs-idx-") as workdir:
        identity["HOME"] = workdir
        store = os.path.join(workdir, "store")

        def git_ok(*args):
            completed = subprocess.run(
                ["git", "-C", workdir,
                 "-c", "commit.gpgsign=false",
                 "-c", "tag.gpgSign=false"] + list(args),
                capture_output=True, env=identity)
            if completed.returncode != 0:
                raise RuntimeError("git %s: %s" % (
                    " ".join(args),
                    completed.stderr.decode("utf-8", "replace")[:2000]))
            return completed.stdout

        git_ok("init", "-q")
        with open(os.path.join(workdir, "a.txt"), "wb") as handle:
            handle.write(b"idx one\n")
        git_ok("add", "a.txt")
        tree = git_ok("write-tree").strip().decode("ascii")
        one = git_ok("commit-tree", tree, "-m", "one").strip().decode("ascii")
        with open(os.path.join(workdir, "a.txt"), "wb") as handle:
            handle.write(b"idx two\n")
        git_ok("add", "a.txt")
        tree_two = git_ok("write-tree").strip().decode("ascii")
        git_ok("commit-tree", tree_two, "-p", one, "-m", "two")
        git_ok("tag", "-a", "v1", "-m", "annotated tag", one)
        git_ok("repack", "-adq")
        completed = subprocess.run(
            [sys.executable, script, workdir, store],
            capture_output=True, env=identity)
        if completed.returncode != 0:
            raise RuntimeError("make_store.py: %s" % (
                completed.stderr.decode("utf-8", "replace")[:2000]))
        with open(os.path.join(store, "objects.idx"), "rb") as handle:
            data = handle.read()
        if not data.endswith(b"\n"):
            raise AssertionError("refs-idx: objects.idx без перевода строки в конце")
        types = set()
        for line in data[:-1].split(b"\n"):
            parts = line.split(b" ")
            if len(parts) != 4:
                raise AssertionError("refs-idx: не 4 поля: %r" % line)
            sha_hex, type_text, offset_text, size_text = parts
            if len(sha_hex) != 40 or not all(_refs_is_hex(byte) for byte in sha_hex):
                raise AssertionError("refs-idx: sha не 40 hex: %r" % line)
            if not (type_text.isdigit() and offset_text.isdigit() and
                    size_text.isdigit()):
                raise AssertionError("refs-idx: числа не десятичные: %r" % line)
            kind = int(type_text)
            if kind not in (1, 2, 3, 4):
                raise AssertionError("refs-idx: тип вне 1..4: %r" % line)
            types.add(kind)
            cases.append({
                "label": "store",
                "line": line + b"\n",
                "valid": True,
                "sha_hex": sha_hex,
                "type": kind,
                "offset": int(offset_text),
                "size": int(size_text),
            })
        if types != {1, 2, 3, 4}:
            raise AssertionError("refs-idx: make_store не дал все типы 1..4: %r" % types)

    sha40 = b"0123456789abcdef" * 2 + b"01234567"
    good = [
        ("no_newline", sha40 + b" 2 4294967296 9223372036854775808",
         sha40, 2, 4294967296, 9223372036854775808),
        ("max_u64", sha40 + b" 4 18446744073709551615 18446744073709551615\n",
         sha40, 4, 18446744073709551615, 18446744073709551615),
        ("leading_zeros", sha40 + b" 0002 007 0000000000000005\n",
         sha40, 2, 7, 5),
        ("next_line", sha40 + b" 1 10 20\nsecond line\n",
         sha40, 1, 10, 20),
    ]
    for label, line, sha_hex, kind, offset, size in good:
        cases.append({"label": label, "line": line, "valid": True,
                      "sha_hex": sha_hex, "type": kind,
                      "offset": offset, "size": size})
    bad_lines = [
        ("short_sha", b"a" * 39 + b" 1 0 5\n"),
        ("long_sha", b"a" * 41 + b" 1 0 5\n"),
        ("bad_hex", b"z" * 40 + b" 1 0 5\n"),
        ("high_byte_sha", b"\x80" * 40 + b" 1 0 5\n"),
        ("short_line", b"abc\n"),
        ("sha_only", b"a" * 40),
        ("no_space_after_sha", b"a" * 40 + b"1 0 5\n"),
        ("tab_after_sha", b"a" * 40 + b"\t1 0 5\n"),
        ("type_zero", sha40 + b" 0 0 5\n"),
        ("type_five", sha40 + b" 5 0 5\n"),
        ("type_x", sha40 + b" x 0 5\n"),
        ("type_huge", sha40 + b" 1844674407370955161 0 5\n"),
        ("type_threshold", sha40 + b" 18446744073709551610 0 5\n"),
        ("no_space_after_type", sha40 + b" 10 5\n"),
        ("empty_offset", sha40 + b" 1  0 5\n"),
        ("offset_x", sha40 + b" 1 x 5\n"),
        ("offset_negative", sha40 + b" 1 -1 5\n"),
        ("offset_plus", sha40 + b" 1 +1 5\n"),
        ("offset_overflow", sha40 + b" 1 18446744073709551616 5\n"),
        ("offset_huge", sha40 + b" 1 99999999999999999999999 5\n"),
        ("size_overflow", sha40 + b" 1 0 18446744073709551616\n"),
        ("trailing_space", sha40 + b" 1 0 5 \n"),
        ("extra_field", sha40 + b" 1 0 5 6\n"),
        ("crlf", sha40 + b" 1 0 5\r\n"),
        ("empty_line", b"\n"),
        ("empty_data", b""),
        ("extra_char", sha40 + b" 1 0 5x"),
    ]
    for label, line in bad_lines:
        cases.append({"label": label, "line": line, "valid": False,
                      "sha_hex": None, "type": None,
                      "offset": None, "size": None})
    return cases


# --- Слой odb: деревья, annotated tag и поиск по objects.idx ---

# Битые тела деревьев — кандидаты, которые git обязан отвергнуть разбором
# дерева (fsck badTree в `git hash-object -t tree --stdin`): пустое имя,
# невосьмеричный режим, обрезанное тело. Ожидание функции — -1.

def tag_field_model(body, keyword):
    """Модель tag_field: до первой пустой строки, слово в начале строки.

    За ключевым словом — один пробел-разделитель, значение — остаток строки.
    None — поля нет. Используется для синтетических тел тегов, которых
    настоящий git не делает; для тегов из git ожидания берутся из
    for-each-ref и сверяются с этой моделью.
    """
    prefix = keyword + b" "
    for line in body.split(b"\n"):
        if not line:
            return None
        if line.startswith(prefix):
            return line[len(prefix):]
    return None


def _odb_run(workdir, env, args, input=None):
    return subprocess.run(
        ["git", "-C", workdir,
         "-c", "commit.gpgsign=false",
         "-c", "tag.gpgSign=false"] + list(args),
        input=input, capture_output=True, env=env)


def _odb_ls_tree(z_output):
    """Записи `git ls-tree -z`: режим (число из восьмеричной записи), имя, sha."""
    entries = []
    for record in z_output.split(b"\x00"):
        if not record:
            continue
        meta, name = record.split(b"\t", 1)
        mode_text, kind, hex_sha = meta.split(b" ")
        entries.append({
            "mode": int(mode_text, 8),
            "mode_text": mode_text,
            "kind": kind,
            "name": name,
            "sha": bytes.fromhex(hex_sha.decode("ascii")),
        })
    return entries


def _odb_tree_body(body):
    """Разбор тела дерева "режим SP имя NUL 20 байт SHA" без предположений."""
    entries = []
    pos = 0
    while pos < len(body):
        space = body.find(b" ", pos)
        if space < 0:
            raise AssertionError("odb: в теле дерева нет пробела после режима")
        nul = body.find(b"\x00", space)
        if nul < 0 or nul + 21 > len(body):
            raise AssertionError("odb: в теле дерева обрезанная запись")
        entries.append({
            "mode": int(body[pos:space], 8),
            "mode_text": body[pos:space],
            "name": body[space + 1:nul],
            "sha": body[nul + 1:nul + 21],
        })
        pos = nul + 21
    return entries


def odb_slice_vectors():
    """Деревья, annotated tag и objects.idx настоящего git для слоя odb.

    Репозиторий один на все проверки: файлы 100644 и 100755, подкаталоги,
    символическая ссылка, gitlink 160000, имя с пробелом и имя с не-ASCII
    байтами; каталог "ad" и файлы "ad."/"adz" показывают порядок git (имя
    каталога сравнивается как имя с добавленным '/', поэтому файл "ad." стоит
    перед каталогом "ad", хотя алфавитный порядок дал бы "ad" первым).

    Ожидания:
      * записи дерева — `git ls-tree -z` (он же порядок файла), тело —
        `git cat-file tree`; сборка тела сверяется с ls-tree;
      * битые тела — те, на которых `git hash-object -t tree --stdin`
        отказывает (fsck badTree: пустое имя, невосьмеричный режим,
        обрезанное тело); mktree такой контроль не даёт (пустое имя он
        принимает), поэтому эталон — разбор дерева в hash-object/fsck;
      * поля тега — `git for-each-ref` с форматом
        '%(objectname) %(objecttype) %(tag) %(*objectname) %(*objecttype)':
        у ссылки на annotated tag objectname/objecttype — сам тег-объект,
        а поля тела object/type описывают цель, то есть снятые значения;
        тело — `git cat-file tag`;
      * objects.idx — файл серверного `make_store.py` того же репозитория.
    """
    script = os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "..",
        "git-on-cloudflare-native", "tools", "make_store.py")
    if not os.path.exists(script):
        raise RuntimeError(
            "odb-векторы: не найден %s (нужно соседнее дерево "
            "git-on-cloudflare-native)" % script)
    env = os.environ.copy()
    env.update(OBJMODEL_IDENTITY)
    with tempfile.TemporaryDirectory(prefix="odb-slice-") as workdir:
        env["HOME"] = workdir

        def git(*args, input=None):
            done = _odb_run(workdir, env, args, input)
            if done.returncode != 0:
                raise RuntimeError("git %s: %s" % (
                    " ".join(args),
                    done.stderr.decode("utf-8", "replace")[:2000]))
            return done.stdout

        def tree_verdict(body):
            """Отвергает ли git тело дерева: (код, сообщение fsck)."""
            done = _odb_run(workdir, env,
                            ["hash-object", "-t", "tree", "--stdin"], body)
            return done.returncode, done.stderr.decode(
                "utf-8", "replace").strip()

        def fsck_reason(message):
            """Строка fsck о причине — она информативнее итогового fatal."""
            for line in message.splitlines():
                if line.startswith("error:"):
                    return line
            return message.splitlines()[-1]

        git("init", "-q")
        files = {
            "a.txt": b"odb one\n",
            "z.txt": b"odb z\n",
            "run.sh": b"#!/bin/sh\necho odb\n",
            "with space.txt": b"space name\n",
            "\u0438\u043c\u044f.txt": b"utf8 name\n",
            "ad.": b"dot name\n",
            "adz": b"adz name\n",
        }
        for name, data in files.items():
            with open(os.path.join(workdir, name), "wb") as handle:
                handle.write(data)
        os.mkdir(os.path.join(workdir, "sub"))
        with open(os.path.join(workdir, "sub", "inner.txt"), "wb") as handle:
            handle.write(b"inner\n")
        os.mkdir(os.path.join(workdir, "ad"))
        with open(os.path.join(workdir, "ad", "inside.txt"), "wb") as handle:
            handle.write(b"inside\n")
        git("add", "-A")
        git("update-index", "--chmod=+x", "run.sh")
        # gitlink: цель — произвольные 40 hex, объекта в репозитории нет.
        git("update-index", "--add", "--cacheinfo",
            "160000,1234567890123456789012345678901234567890,submod")
        # Символическая ссылка: если ОС/ФС не умеет, тот же блоб кладём в
        # индекс записью 120000 через update-index --cacheinfo.
        symlink_note = ""
        try:
            os.symlink("a.txt", os.path.join(workdir, "link"))
            git("add", "link")
        except OSError as exc:
            symlink_note = "символическая ссылка не создалась (%s); " % exc
        tree = git("write-tree").strip().decode("ascii")

        def ls_tree(sha):
            return _odb_ls_tree(git("ls-tree", "-z", sha))

        def find_entry(entries, name):
            for entry in entries:
                if entry["name"] == name:
                    return entry
            return None

        link_entry = find_entry(ls_tree(tree), b"link")
        if link_entry is None or link_entry["mode"] != 0o120000:
            symlink_note += (
                "режим 120000 ставится update-index --cacheinfo: "
                "символическую ссылку ФС не сохранила")
            blob_link = git("hash-object", "-w", "--stdin",
                            input=b"a.txt").strip().decode("ascii")
            git("update-index", "--add", "--cacheinfo",
                "120000,%s,link" % blob_link)
            tree = git("write-tree").strip().decode("ascii")
        if symlink_note:
            print("  odb: %s" % symlink_note)
        sub_tree = git("rev-parse", tree + ":sub").strip().decode("ascii")

        commit = git("commit-tree", tree,
                     "-m", "odb slice").strip().decode("ascii")
        git("tag", "-a", "v1", "-m", "tag on commit", commit)
        git("tag", "-a", "vtree", "-m", "tag on tree", tree)
        # Сообщение с ложными строками в начале строки: разбор полей обязан
        # остановиться на первой пустой строке, иначе object/type/tag
        # подменятся строками сообщения.
        fake_message = (
            "subject line\n"
            "\n"
            "object %s\n"
            "type blob\n"
            "tag fake\n"
            "second line\n" % commit
        ).encode("ascii")
        message_path = os.path.join(workdir, "message.txt")
        with open(message_path, "wb") as handle:
            handle.write(fake_message)
        git("tag", "-a", "vfake", "-F", message_path, tree)

        trees = []
        for label, sha in (("root", tree), ("sub", sub_tree)):
            body = git("cat-file", "tree", sha)
            entries = ls_tree(sha)
            built = _odb_tree_body(body)
            if [(entry["mode"], entry["name"], entry["sha"])
                    for entry in built] != [
                    (entry["mode"], entry["name"], entry["sha"])
                    for entry in entries]:
                raise AssertionError(
                    "odb: %s: тело дерева разошлось с ls-tree: %r != %r" % (
                        label, built, entries))
            # В теле каталог записан как "40000", а ls-tree печатает "%06o",
            # то есть "040000": число одно и то же (016384).
            for built_entry, listed in zip(built, entries):
                if listed["mode"] == 0o40000 and \
                        built_entry["mode_text"] != b"40000":
                    raise AssertionError(
                        "odb: режим каталога в теле %r, ждали '40000'" %
                        built_entry["mode_text"])
            trees.append({"label": label, "sha": sha, "body": body,
                          "entries": built})
        empty_sha = git("hash-object", "-t", "tree", "--stdin",
                        input=b"").strip().decode("ascii")
        empty_body = git("cat-file", "tree", empty_sha)
        if empty_body:
            raise AssertionError("odb: у пустого дерева непустое тело")
        trees.append({"label": "empty", "sha": empty_sha, "body": empty_body,
                      "entries": []})

        # Порядок дерева — как в файле: это base_name_compare git, у
        # каталога имя сравнивается как имя с добавленным '/'.
        root_names = [entry["name"] for entry in trees[0]["entries"]]
        if root_names != sorted(
                root_names,
                key=lambda name: name + (b"/" if find_entry(
                    trees[0]["entries"], name)["mode"] == 0o40000 else b"")):
            raise AssertionError("odb: порядок записей не по base_name_compare")
        if root_names == sorted(root_names):
            raise AssertionError(
                "odb: порядок дерева совпал с простым strcmp — правило "
                "каталога с '/' не показано")
        if not (root_names.index(b"ad.") < root_names.index(b"ad")
                < root_names.index(b"adz")):
            raise AssertionError("odb: ожидался порядок 'ad.', 'ad', 'adz'")
        modes = set(entry["mode"] for entry in trees[0]["entries"])
        for mode in (0o100644, 0o100755, 0o120000, 0o160000, 0o40000):
            if mode not in modes:
                raise AssertionError("odb: в дереве нет режима %o" % mode)
        # Отсутствующее имя той же длины, что первая запись: другой первый
        # байт, которого в дереве нет.
        for tree_vector in trees:
            names = [entry["name"] for entry in tree_vector["entries"]]
            absent = None
            if names:
                for byte in range(1, 256):
                    trial = bytes([byte]) + names[0][1:]
                    if trial not in names:
                        absent = trial
                        break
            if absent is None:
                absent = b"absent"
            tree_vector["absent"] = absent

        # --- битые тела деревьев: эталон — отказ разбора дерева у git ---
        first = trees[0]["entries"][0]
        known_sha = first["sha"]
        candidates = [
            ("empty_name", b"100644 \x00" + known_sha),
            ("no_space", b"100644a.txt\x00" + known_sha),
            ("empty_mode", b" a.txt\x00" + known_sha),
            ("mode_not_octal", b"100648 a.txt\x00" + known_sha),
            ("mode_letter", b"10064a a.txt\x00" + known_sha),
            ("mode_control", b"10\x00644 a.txt\x00" + known_sha),
            ("mode_to_end", b"100644"),
            ("no_nul", b"100644 a.txt" + known_sha),
            ("short_sha", b"100644 a.txt\x00" + known_sha[:19]),
            ("nul_first", b"\x00" + known_sha),
        ]
        bad_trees = []
        for label, body in candidates:
            code, message = tree_verdict(body)
            if code == 0:
                raise AssertionError(
                    "odb: git принял битое тело %s" % label)
            if not message:
                raise AssertionError("odb: git молчит о битом теле %s" % label)
            bad_trees.append({"label": label, "body": body,
                              "git_message": fsck_reason(message)})
        # Обрезанный хвост настоящего дерева: первые записи целы, последняя
        # повреждена; git такое тело тоже отвергает целиком.
        tail_body = trees[0]["body"][:-1]
        code, message = tree_verdict(tail_body)
        if code == 0:
            raise AssertionError("odb: git принял обрезанный хвост дерева")
        if not message:
            raise AssertionError("odb: git молчит об обрезанном хвосте")
        tail_entries = len(trees[0]["entries"]) - 1

        # --- теги: тело cat-file tag, поля по for-each-ref ---
        refs = git("for-each-ref",
                   "--format=%(objectname) %(objecttype) %(tag) "
                   "%(*objectname) %(*objecttype)",
                   "refs/tags").decode("ascii").strip().split("\n")
        tags = []
        for line_ref in refs:
            tag_hex, tag_kind, tag_name, obj_hex, obj_kind = line_ref.split(" ")
            if tag_kind != "tag":
                raise AssertionError("odb: %s — не annotated tag" % tag_name)
            body_hex = git("rev-parse", tag_name).strip().decode("ascii")
            if body_hex != tag_hex:
                raise AssertionError("odb: %s: for-each-ref и rev-parse "
                                     "разошлись" % tag_name)
            body = git("cat-file", "tag", tag_hex)
            header = body.split(b"\n")[:3]
            if header != [b"object " + obj_hex.encode("ascii"),
                          b"type " + obj_kind.encode("ascii"),
                          b"tag " + tag_name.encode("ascii")]:
                raise AssertionError(
                    "odb: %s: шапка тела %r разошлась с for-each-ref" % (
                        tag_name, header))
            fields = {}
            for keyword, expected in (("object", obj_hex), ("type", obj_kind),
                                      ("tag", tag_name)):
                value = tag_field_model(body, keyword.encode("ascii"))
                if value != expected.encode("ascii"):
                    raise AssertionError(
                        "odb: %s: поле %s = %r, ждали %r" % (
                            tag_name, keyword, value, expected))
                fields[keyword] = expected.encode("ascii")
            tags.append({"name": tag_name, "tag_hex": tag_hex,
                         "obj_hex": obj_hex, "obj_kind": obj_kind,
                         "body": body, "fields": fields})
        if len(tags) < 3:
            raise AssertionError("odb: тегов меньше трёх")
        if len(set(tag["obj_kind"] for tag in tags)) < 2:
            raise AssertionError("odb: цели тегов одного типа")

        # --- tag_field: синтетические тела и отрицания ---
        sha_hex = tags[0]["fields"]["object"]
        tag_cases = []

        def add_tag_case(body, keyword, expected, note):
            """Ожидание задаётся явно, модель обязана с ним совпасть."""
            value = tag_field_model(body, keyword)
            if value != expected:
                raise AssertionError(
                    "odb: модель tag_field разошлась с ожиданием %r: %r != %r" % (
                        note, value, expected))
            tag_cases.append({
                "body": body,
                "keyword": keyword,
                "expect": 0 if expected is None else 1,
                "value": expected if expected is not None else b"",
                "note": note,
            })

        # Строка tagger настоящего тега: значение целиком до конца строки.
        tagger_line = [line for line in tags[0]["body"].split(b"\n")
                       if line.startswith(b"tagger ")][0]
        fake_tag = [tag for tag in tags if tag["name"] == "vfake"][0]
        add_tag_case(tags[0]["body"], b"parent", None, "поля нет")
        add_tag_case(tags[0]["body"], b"tagger", tagger_line[7:],
                     "поле tagger первого тега")
        add_tag_case(fake_tag["body"], b"object", fake_tag["fields"]["object"],
                     "объект тега с ложной шапкой в сообщении")
        add_tag_case(tags[0]["body"], b"tag", tags[0]["fields"]["tag"],
                     "поле tag первого тега")
        # Слова ниже есть только в сообщении тега vfake: разбор обязан
        # остановиться на первой пустой строке, иначе они найдутся.
        add_tag_case(fake_tag["body"], b"second", None,
                     "слово только в сообщении vfake")
        add_tag_case(fake_tag["body"], b"subject", None,
                     "слово только в сообщении vfake")
        add_tag_case(b"xobject " + sha_hex + b"\n\n", b"object", None,
                     "слово не в начале строки")
        add_tag_case(b"xobject " + sha_hex, b"object", None,
                     "последняя строка без \\n не то слово")
        add_tag_case(b"object\n\n", b"object", None, "слово без пробела")
        add_tag_case(b"object\t" + sha_hex + b"\n\n", b"object", None,
                     "после слова табуляция")
        add_tag_case(b"\nobject " + sha_hex + b"\n", b"object", None,
                     "первая строка пустая")
        add_tag_case(b"object " + sha_hex, b"object", sha_hex,
                     "значение до конца тела без \\n")
        add_tag_case(b"", b"object", None, "пустое тело")
        add_tag_case(b"tag \n\n", b"tag", b"", "пустое значение поля")

        # --- objects.idx того же репозитория ---
        git("repack", "-adq")
        store = os.path.join(workdir, "store")
        done = subprocess.run([sys.executable, script, workdir, store],
                              capture_output=True, env=env)
        if done.returncode != 0:
            raise RuntimeError("make_store.py: %s" % (
                done.stderr.decode("utf-8", "replace")[:2000]))
        with open(os.path.join(store, "objects.idx"), "rb") as handle:
            index_data = handle.read()
        if not index_data.endswith(b"\n"):
            raise AssertionError("odb-idx: objects.idx без перевода строки")
        records = []
        for line in index_data[:-1].split(b"\n"):
            parts = line.split(b" ")
            if len(parts) != 4:
                raise AssertionError("odb-idx: не 4 поля: %r" % line)
            sha_hex, type_text, offset_text, size_text = parts
            if len(sha_hex) != 40 or not all(_refs_is_hex(byte)
                                             for byte in sha_hex):
                raise AssertionError("odb-idx: sha не 40 hex: %r" % line)
            if not (type_text.isdigit() and offset_text.isdigit() and
                    size_text.isdigit()):
                raise AssertionError("odb-idx: числа не десятичные: %r" % line)
            records.append({"sha_hex": sha_hex, "type": int(type_text),
                            "offset": int(offset_text),
                            "size": int(size_text)})
        if len(records) < 10:
            raise AssertionError("odb-idx: записей меньше десяти: %d" %
                                 len(records))
        types = set(record["type"] for record in records)
        if types != {1, 2, 3, 4}:
            raise AssertionError("odb-idx: make_store не дал все типы: %r" %
                                 types)
        known = set(record["sha_hex"] for record in records)
        for expected_hex in (trees[0]["sha"].encode("ascii"),
                             tags[0]["tag_hex"].encode("ascii")):
            if expected_hex not in known:
                raise AssertionError("odb-idx: объекта %s нет в objects.idx" %
                                     expected_hex.decode("ascii"))
        missing = [b"0" * 40, b"f" * 40,
                   b"0123456789abcdef" * 2 + b"01234567"]
        for sha_hex in missing:
            if sha_hex in known:
                raise AssertionError("odb-idx: «отсутствующий» %s есть в idx" %
                                     sha_hex.decode("ascii"))

        finds = []

        def add_find(data, query, expect, record=None, note=""):
            finds.append({
                "data": data,
                "query": query,
                "expect": expect,
                "type": record["type"] if record else 0,
                "offset": record["offset"] if record else 0,
                "size": record["size"] if record else 0,
                "note": note,
            })

        for record in records:
            add_find(index_data, record["sha_hex"], 1, record, "запись idx")
        for sha_hex in missing:
            add_find(index_data, sha_hex, 0, None, "отсутствующий объект")
        # Последняя строка без '\n' в конце файла.
        trimmed = index_data[:-1]
        add_find(trimmed, records[-1]["sha_hex"], 1, records[-1],
                 "без \\n в конце")
        add_find(trimmed, records[0]["sha_hex"], 1, records[0],
                 "без \\n в конце")
        # Битая строка на месте cut: до неё поиск находит, с неё — -1.
        lines = index_data[:-1].split(b"\n")
        middle = len(lines) // 2
        for cut in (0, middle, len(lines)):
            mixed = b"\n".join(lines[:cut] + [b"zzz broken line"]
                               + lines[cut:]) + b"\n"
            expect_first = 1 if cut > 0 else -1
            add_find(mixed, records[0]["sha_hex"], expect_first,
                     records[0] if expect_first == 1 else None,
                     "первая запись, битая строка на месте %d" % cut)
            expect_last = 1 if cut == len(lines) else -1
            add_find(mixed, records[-1]["sha_hex"], expect_last,
                     records[-1] if expect_last == 1 else None,
                     "последняя запись, битая строка на месте %d" % cut)
        add_find(b"", missing[0], 0, None, "пустые данные")

        return {
            "trees": trees,
            "bad_trees": bad_trees,
            "tail": {"body": tail_body, "entries": tail_entries,
                     "git_message": fsck_reason(message)},
            "tags": tags,
            "tag_cases": tag_cases,
            "idx": {"data": index_data, "records": records, "finds": finds},
            "absent_long": b"no such name in any tree",
        }


def emit_odb(odb, path):
    lines = []
    lines.append("")
    lines.append("; --- ODB: деревья, annotated tag и поиск по objects.idx ---")
    lines.append("%%define TREE_COUNT %d" % len(odb["trees"]))
    lines.append("%%define TREE_BAD_COUNT %d" % len(odb["bad_trees"]))
    lines.append("%%define ODB_TAIL_LEN %d" % len(odb["tail"]["body"]))
    lines.append("%%define ODB_TAIL_ENTRIES %d" % odb["tail"]["entries"])
    lines.append("%%define TAG_COUNT %d" % len(odb["tags"]))
    lines.append("%%define TAG_CASE_COUNT %d" % len(odb["tag_cases"]))
    lines.append("%%define ODB_FIND_COUNT %d" % len(odb["idx"]["finds"]))
    lines.append("%%define ODB_ABSENT_LONG_LEN %d" % len(odb["absent_long"]))
    lines.append("section .rodata align=16")
    lines.append("")

    def add_bytes(label, data):
        lines.append(label + ":")
        blob = data if data else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))

    for index, tree in enumerate(odb["trees"]):
        add_bytes("odb_tree_body_%d" % index, tree["body"])
        add_bytes("odb_tree_absent_%d" % index, tree["absent"])
        for entry_index, entry in enumerate(tree["entries"]):
            add_bytes("odb_tree_name_%d_%d" % (index, entry_index),
                      entry["name"])
            add_bytes("odb_tree_sha_%d_%d" % (index, entry_index), entry["sha"])
    lines.append("")
    lines.append("align 8")
    for index, tree in enumerate(odb["trees"]):
        if not tree["entries"]:
            continue
        lines.append("odb_tree_entries_%d:" % index)
        for entry_index, entry in enumerate(tree["entries"]):
            lines.append("    dq odb_tree_name_%d_%d" % (index, entry_index))
            lines.append("    dd %d" % len(entry["name"]))
            lines.append("    dd %d" % entry["mode"])
            lines.append("    dq odb_tree_sha_%d_%d" % (index, entry_index))
    lines.append("")
    lines.append("align 8")
    lines.append("odb_tree_table:")
    for index, tree in enumerate(odb["trees"]):
        lines.append("    dq odb_tree_body_%d" % index)
        lines.append("    dd %d" % len(tree["body"]))
        lines.append("    dd %d" % len(tree["entries"]))
        if tree["entries"]:
            lines.append("    dq odb_tree_entries_%d" % index)
        else:
            lines.append("    dq 0")
        lines.append("    dq odb_tree_absent_%d" % index)
        lines.append("    dd %d" % len(tree["absent"]))
        lines.append("    dd 0")
    lines.append("")

    for index, bad in enumerate(odb["bad_trees"]):
        lines.append("; %s: git отвергает разбором дерева (%s)" % (
            bad["label"], bad["git_message"]))
        add_bytes("odb_bad_tree_%d" % index, bad["body"])
    lines.append("; хвост настоящего дерева, обрезан на байт: git отвергает "
                 "(%s)" % odb["tail"]["git_message"])
    add_bytes("odb_tail_body", odb["tail"]["body"])
    add_bytes("odb_absent_long", odb["absent_long"])
    lines.append("")
    lines.append("align 8")
    lines.append("odb_bad_tree_table:")
    for index, bad in enumerate(odb["bad_trees"]):
        lines.append("    dq odb_bad_tree_%d" % index)
        lines.append("    dd %d" % len(bad["body"]))
        lines.append("    dd 0")
    lines.append("")

    for index, tag in enumerate(odb["tags"]):
        add_bytes("odb_tag_body_%d" % index, tag["body"])
        add_bytes("odb_tag_object_%d" % index, tag["fields"]["object"])
        add_bytes("odb_tag_type_%d" % index, tag["fields"]["type"])
        add_bytes("odb_tag_name_%d" % index, tag["fields"]["tag"])
    add_bytes("odb_kw_object", b"object")
    add_bytes("odb_kw_type", b"type")
    add_bytes("odb_kw_tag", b"tag")
    lines.append("")
    lines.append("align 8")
    lines.append("odb_keywords:")
    for label, keyword in (("odb_kw_object", b"object"),
                           ("odb_kw_type", b"type"),
                           ("odb_kw_tag", b"tag")):
        lines.append("    dq " + label)
        lines.append("    dd %d" % len(keyword))
        lines.append("    dd 0")
    lines.append("")
    lines.append("align 8")
    lines.append("odb_tag_table:")
    for index, tag in enumerate(odb["tags"]):
        lines.append("    dq odb_tag_body_%d" % index)
        lines.append("    dd %d" % len(tag["body"]))
        lines.append("    dd 0")
        for keyword, label in (("object", "odb_tag_object_%d" % index),
                               ("type", "odb_tag_type_%d" % index),
                               ("tag", "odb_tag_name_%d" % index)):
            lines.append("    dq " + label)
            lines.append("    dd %d" % len(tag["fields"][keyword]))
            lines.append("    dd 0")
    lines.append("")

    for index, case in enumerate(odb["tag_cases"]):
        add_bytes("odb_tag_case_body_%d" % index, case["body"])
        add_bytes("odb_tag_case_kw_%d" % index, case["keyword"])
        if case["expect"]:
            add_bytes("odb_tag_case_val_%d" % index, case["value"])
    lines.append("")
    lines.append("align 8")
    lines.append("odb_tag_case_table:")
    for index, case in enumerate(odb["tag_cases"]):
        lines.append("    dq odb_tag_case_body_%d" % index)
        lines.append("    dd %d" % len(case["body"]))
        lines.append("    dd 0")
        lines.append("    dq odb_tag_case_kw_%d" % index)
        lines.append("    dd %d" % len(case["keyword"]))
        lines.append("    dd 0")
        lines.append("    dd %d" % case["expect"])
        lines.append("    dd 0")
        if case["expect"]:
            lines.append("    dq odb_tag_case_val_%d" % index)
        else:
            lines.append("    dq 0")
        value_len = len(case["value"]) if case["expect"] else 0
        lines.append("    dd %d" % value_len)
        lines.append("    dd 0")
    lines.append("")

    # Одинаковые данные индекса не дублируем: байты эмитятся один раз.
    datasets = []
    dataset_index = {}
    for find in odb["idx"]["finds"]:
        data = find["data"]
        if data not in dataset_index:
            dataset_index[data] = len(datasets)
            datasets.append(data)
    for index, data in enumerate(datasets):
        add_bytes("odb_idx_data_%d" % index, data)
    for index, find in enumerate(odb["idx"]["finds"]):
        add_bytes("odb_idx_query_%d" % index, find["query"])
    lines.append("")
    lines.append("align 8")
    lines.append("odb_find_table:")
    for index, find in enumerate(odb["idx"]["finds"]):
        lines.append("    dq odb_idx_data_%d" % dataset_index[find["data"]])
        lines.append("    dd %d" % len(find["data"]))
        lines.append("    dd 0")
        lines.append("    dq odb_idx_query_%d" % index)
        lines.append("    dd %d" % find["expect"])
        lines.append("    dd 0")
        lines.append("    dq %d" % find["type"])
        lines.append("    dq %d" % find["offset"])
        lines.append("    dq %d" % find["size"])
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


# --- Чтение packfile: заголовок пака, заголовки записей и база дельты ---
# Векторы строит настоящий git: rev-list --objects --all | pack-objects
# дважды, с --delta-base-offset (OFS_DELTA) и без него (REF_DELTA),
# ожидания — строки `git verify-pack -v`. Случаи с заголовком записи в 1, 2,
# 3 и 8 байт и отрицания строятся вручную по pack-format (в комментарии
# помечены «синтетика»); если git не создал дельту нужного типа, пак
# собирается вручную и всё равно проверяется настоящим index-pack.

PACKREAD_TYPES = {1: "commit", 2: "tree", 3: "blob", 4: "tag"}
PACKREAD_TYPE_CODES = {"commit": 1, "tree": 2, "blob": 3, "tag": 4}


def _packread_git(workdir, env, args, input=None):
    done = subprocess.run(
        ["git", "-C", workdir,
         "-c", "commit.gpgsign=false",
         "-c", "tag.gpgSign=false",
         "-c", "core.autocrlf=false"] + list(args),
        input=input, capture_output=True, env=env)
    if done.returncode != 0:
        raise RuntimeError("packread: git %s: %s" % (
            " ".join(args), done.stderr.decode("utf-8", "replace")[:2000]))
    return done.stdout


def _packread_header_model(data, pos):
    """Модель pack_next_header: (тип, размер, позиция за заголовком)."""
    if pos >= len(data):
        raise AssertionError("packread: заголовка записи нет")
    byte = data[pos]
    pos += 1
    kind = (byte >> 4) & 7
    size = byte & 0x0F
    shift = 4
    while byte & 0x80:
        if pos >= len(data):
            raise AssertionError("packread: заголовок записи обрезан")
        byte = data[pos]
        pos += 1
        size |= (byte & 0x7F) << shift
        shift += 7
    if kind in (0, 5):
        raise AssertionError("packread: тип записи %d недопустим" % kind)
    return kind, size, pos


def _packread_ofs_model(data, pos):
    """Модель pack_read_ofs: расстояние OFS_DELTA по get_delta_base git."""
    if pos >= len(data):
        raise AssertionError("packread: расстояния OFS нет")
    byte = data[pos]
    pos += 1
    value = byte & 0x7F
    while byte & 0x80:
        if pos >= len(data):
            raise AssertionError("packread: расстояние OFS обрезано")
        value += 1
        value <<= 7
        byte = data[pos]
        pos += 1
        value |= byte & 0x7F
    return value, pos


def _packread_verify_rows(workdir, env, pack, label):
    """Строки объектов `git verify-pack -v` в порядке смещений."""
    path = os.path.join(workdir, "packread_%s.pack" % label)
    with open(path, "wb") as handle:
        handle.write(pack)
    _packread_git(workdir, env, ["index-pack", path])
    idx_path = path[:-5] + ".idx"
    output = _packread_git(workdir, env, ["verify-pack", "-v", idx_path])
    rows = []
    for line in output.decode("utf-8", "replace").splitlines():
        fields = line.split()
        if len(fields) < 5 or len(fields[0]) != 40:
            continue
        try:
            int(fields[0], 16)
        except ValueError:
            continue
        if fields[1] not in PACKREAD_TYPE_CODES:
            continue
        if not (fields[2].isdigit() and fields[3].isdigit()
                and fields[4].isdigit()):
            continue
        rows.append({
            "sha_hex": fields[0],
            "type": fields[1],
            "size": int(fields[2]),
            "size_in_pack": int(fields[3]),
            "offset": int(fields[4]),
            "depth": int(fields[5]) if len(fields) > 5 else 0,
            "base_hex": fields[6] if len(fields) > 6 else None,
        })
    if not rows:
        raise AssertionError("packread: verify-pack не дал строк объектов")
    rows.sort(key=lambda row: row["offset"])
    return rows


def _packread_expectations(workdir, env, pack, label, synthetic=False):
    """Разбор пака по смещениям verify-pack: заголовки и база дельты.

    Для каждой строки verify-pack проверяется: тип и размер заголовка,
    длина заголовка (по распаковке тела), смещение (size-in-packfile
    доводит запись ровно до следующей), база OFS (расстояние равно
    разности смещений запись-база) и база REF (20 байт SHA из строки).
    """
    if len(pack) < 32:
        raise AssertionError("packread: пак %s короче 32 байт" % label)
    if pack[:4] != b"PACK":
        raise AssertionError("packread: пак %s без сигнатуры PACK" % label)
    version = int.from_bytes(pack[4:8], "big")
    count = int.from_bytes(pack[8:12], "big")
    if version not in (2, 3):
        raise AssertionError("packread: пак %s версии %d" % (label, version))
    if hashlib.sha1(pack[:-20], usedforsecurity=False).digest() != pack[-20:]:
        raise AssertionError("packread: трейлер пака %s не SHA-1" % label)
    rows = _packread_verify_rows(workdir, env, pack, label)
    if len(rows) != count:
        raise AssertionError(
            "packread: %s: в заголовке %d объектов, verify-pack дал %d" % (
                label, count, len(rows)))
    offsets = {row["sha_hex"]: row["offset"] for row in rows}
    ends = [row["offset"] for row in rows] + [len(pack) - 20]
    entries = []
    for index, row in enumerate(rows):
        offset = row["offset"]
        if index and offset <= rows[index - 1]["offset"]:
            raise AssertionError("packread: %s: смещения не растут" % label)
        kind, size, pos = _packread_header_model(pack, offset)
        hdr_len = pos - offset
        base_kind = 0
        base_len = 0
        distance = 0
        base_sha = b""
        if kind == 6:
            if row["depth"] <= 0:
                raise AssertionError("packread: %s: у OFS_DELTA нет глубины" %
                                     label)
            distance, after = _packread_ofs_model(pack, pos)
            base_kind = 6
            base_len = after - pos
            encoded = pack[pos:after]
            pos = after
            if encode_ofs_distance(distance) != encoded:
                raise AssertionError("packread: %s: расстояние OFS не по git" %
                                     label)
            expected = offsets.get(row["base_hex"])
            if expected is None or expected != offset - distance:
                raise AssertionError(
                    "packread: %s: база OFS %s не на смещении %d" % (
                        label, row["base_hex"], offset - distance))
            if distance <= 0:
                raise AssertionError("packread: %s: расстояние OFS <= 0" %
                                     label)
        elif kind == 7:
            if row["depth"] <= 0:
                raise AssertionError("packread: %s: у REF_DELTA нет глубины" %
                                     label)
            if row["base_hex"] is None:
                raise AssertionError("packread: %s: у REF_DELTA нет базы" %
                                     label)
            base_sha = bytes.fromhex(row["base_hex"])
            if pack[pos:pos + 20] != base_sha:
                raise AssertionError("packread: %s: SHA базы REF не совпал" %
                                     label)
            base_kind = 7
            base_len = 20
            pos += 20
        elif kind in PACKREAD_TYPES:
            if row["depth"]:
                raise AssertionError("packread: %s: у полной записи глубина" %
                                     label)
            if PACKREAD_TYPES[kind] != row["type"]:
                raise AssertionError(
                    "packread: %s: тип записи %d не %s" % (
                        label, kind, row["type"]))
        else:
            raise AssertionError("packread: %s: тип записи %d" % (label, kind))
        # Для дельты verify-pack печатает размер несжатой дельты — то же
        # значение, что стоит в заголовке записи пака.
        if row["size"] != size:
            raise AssertionError(
                "packread: %s: размер заголовка %d, verify-pack %d" % (
                    label, size, row["size"]))
        if offset + row["size_in_pack"] != ends[index + 1]:
            raise AssertionError(
                "packread: %s: size-in-packfile %d не до следующей записи" % (
                    label, row["size_in_pack"]))
        raw = zlib.decompress(pack[pos:ends[index + 1]])
        if len(raw) != size:
            raise AssertionError(
                "packread: %s: распакованное тело %d, заголовок %d" % (
                    label, len(raw), size))
        entries.append({
            "offset": offset,
            "type": kind,
            "size": size,
            "hdr_len": hdr_len,
            "base_kind": base_kind,
            "base_len": base_len,
            "distance": distance,
            "base_sha": base_sha,
            "sha_hex": row["sha_hex"],
            "obj_type": row["type"],
            "depth": row["depth"],
            "data_offset": pos,
            "end": ends[index + 1],
            "raw": raw,
        })

    # База дельты обязана идти в паке раньше самой дельты: харнесс
    # разворачивает цепочку в порядке записей.
    by_sha = {entry["sha_hex"]: position
              for position, entry in enumerate(entries)}
    for index, entry in enumerate(entries):
        if entry["base_kind"]:
            base_index = by_sha.get(rows[index]["base_hex"])
            if base_index is None:
                raise AssertionError(
                    "packread: %s: базы записи %d нет в паке" % (label, index))
            if base_index >= index:
                raise AssertionError(
                    "packread: %s: база записи %d идёт позже неё" % (
                        label, index))
            entry["base_index"] = base_index
        else:
            entry["base_index"] = -1

    # Тело объекта: у пака git — дословно `git cat-file <тип> <sha>`;
    # у синтетического пака (в git таких объектов нет) — модель
    # zlib + apply_delta по самому паку. Синтетический путь возможен только
    # для пака, собранного вручную после проверки index-pack.
    bodies = []
    for index, entry in enumerate(entries):
        base_index = entry["base_index"]
        if base_index < 0:
            model = entry["raw"]
        else:
            try:
                model = apply_delta(bodies[base_index], entry["raw"])
            except ValueError as error:
                raise AssertionError(
                    "packread: %s: дельта записи %d не применяется: %s" % (
                        label, index, error))
        if synthetic:
            body = model
        else:
            body = _packread_git(
                workdir, env,
                ["cat-file", entry["obj_type"], entry["sha_hex"]])
            if body != model:
                raise AssertionError(
                    "packread: %s: тело записи %d не совпало с моделью "
                    "apply_delta" % (label, index))
        bodies.append(body)
        entry["body"] = body
    return {
        "label": label,
        "synthetic": synthetic,
        "data": pack,
        "version": version,
        "count": count,
        "entries": entries,
    }


def _packread_synthetic_delta_pack(kind):
    """Пак из базы и одной дельты, если git не дал дельту нужного типа.

    Тело дельты — delta_model (та же модель, что у остальных векторов),
    тело записи — zlib.compress. Пак проверяется настоящим index-pack.
    """
    base = b"base object for packread\n" * 20
    target = base + b"tail\n"
    delta = delta_model(base, target)
    header = b"PACK" + struct.pack(">I", 2) + struct.pack(">I", 2)
    body = bytearray(header)
    body += pack_varlen(3, len(base)) + zlib.compress(base, 9)
    delta_offset = len(body)
    if kind == 6:
        distance = delta_offset - len(header)
        body += pack_varlen(6, len(delta))
        body += encode_ofs_distance(distance)
    else:
        base_sha = hashlib.sha1(
            b"blob %d\0" % len(base) + base, usedforsecurity=False).digest()
        body += pack_varlen(7, len(delta)) + base_sha
    body += zlib.compress(delta, 9)
    body += hashlib.sha1(bytes(body), usedforsecurity=False).digest()
    return bytes(body)


def packread_vectors():
    """Паки настоящего git и синтетические случаи для функций packread."""
    with tempfile.TemporaryDirectory(prefix="packread-") as workdir:
        env = os.environ.copy()
        env.update(OBJMODEL_IDENTITY)
        env["HOME"] = workdir

        def git(*args, input=None):
            return _packread_git(workdir, env, args, input)

        git("init", "-q")
        # Несколько версий одного файла: git делает из них дельты. Каталог
        # добавляет объект-дерево, annotated tag — объект типа tag.
        # chain.txt меняется накопительно, строка за строкой: лучшая база для
        # версии N — версия N-1, поэтому git строит цепочку дельт глубиной
        # больше одной (проверяется ниже и в харнессе).
        chain_lines = ["common chain line %d %s\n" % (index, "x" * 30)
                       for index in range(120)]
        for version in range(5):
            lines = ["common line %d\n" % index for index in range(400)]
            lines.insert(7 * version + 20, "version %d unique\n" % version)
            with open(os.path.join(workdir, "f.txt"), "w",
                      encoding="ascii", newline="") as handle:
                handle.write("".join(lines))
            chain = list(chain_lines)
            for line_index in range(version * 10):
                chain[line_index] = "changed %d: %s\n" % (
                    line_index, "y" * 50)
            with open(os.path.join(workdir, "chain.txt"), "w",
                      encoding="ascii", newline="") as handle:
                handle.write("".join(chain))
            if version == 2:
                os.mkdir(os.path.join(workdir, "sub"))
                with open(os.path.join(workdir, "sub", "g.txt"), "w",
                          encoding="ascii", newline="") as handle:
                    handle.write("sub file\n")
            git("add", "-A")
            git("commit", "-qm", "packread c%d" % version)
        git("tag", "-a", "v1", "-m", "packread tag")
        revs = git("rev-list", "--objects", "--all")

        def pack_objects(extra):
            done = subprocess.run(
                ["git", "-C", workdir, "pack-objects", "--stdout"]
                + list(extra),
                input=revs, capture_output=True, env=env)
            if done.returncode != 0:
                raise RuntimeError("packread: git pack-objects %s: %s" % (
                    " ".join(extra),
                    done.stderr.decode("utf-8", "replace")[:2000]))
            return done.stdout

        # Два прогона одного списка объектов: --delta-base-offset даёт
        # OFS_DELTA, без него git пишет REF_DELTA.
        packs = [
            _packread_expectations(
                workdir, env, pack_objects(["--delta-base-offset"]), "ofs"),
            _packread_expectations(
                workdir, env, pack_objects([]), "ref"),
        ]

        def delta_count(kind):
            return sum(1 for pack in packs for entry in pack["entries"]
                       if entry["type"] == kind)

        # Если git не сделал дельту нужного типа, пак собирается вручную по
        # pack-format; эталоном всё равно остаётся index-pack/verify-pack.
        for index, kind in ((0, 6), (1, 7)):
            if delta_count(kind):
                continue
            packs[index] = _packread_expectations(
                workdir, env, _packread_synthetic_delta_pack(kind),
                "synthetic_%d" % kind, synthetic=True)
        if not delta_count(6) or not delta_count(7):
            raise AssertionError(
                "packread: нет дельт обоих типов: OFS %d, REF %d" % (
                    delta_count(6), delta_count(7)))

        # Заголовки пака: два пака git и отрицания. Версия 3 — синтетика:
        # git её принимает, но сам пишет только версию 2.
        header_cases = []
        for pack in packs:
            header_cases.append({
                "data": pack["data"],
                "expect": 1,
                "version": pack["version"],
                "count": pack["count"],
                "note": "пак %s: %s" % (
                    pack["label"],
                    "синтетика" if pack["synthetic"] else "git"),
            })
        zero_trailer = b"\x00" * 20
        header_cases.append({
            "data": b"PACK" + struct.pack(">I", 3) + struct.pack(">I", 0)
                    + zero_trailer,
            "expect": 1,
            "version": 3,
            "count": 0,
            "note": "синтетика: версия 3",
        })
        valid = b"PACK" + struct.pack(">I", 2) + struct.pack(">I", 3) \
            + zero_trailer
        header_cases.extend([
            {"data": b"PACC" + valid[4:], "expect": 0,
             "note": "синтетика: сигнатура не PACK"},
            {"data": b"PACK" + struct.pack(">I", 1) + valid[8:],
             "expect": 0, "note": "синтетика: версия 1"},
            {"data": b"PACK" + struct.pack(">I", 4) + valid[8:],
             "expect": 0, "note": "синтетика: версия 4"},
            {"data": valid[:31], "expect": 0,
             "note": "синтетика: длина 31 байт"},
        ])

        # Заголовок записи в 1, 2, 3 и 8 байт: старшие группы размера.
        rec_cases = []
        for kind, size in ((3, 5), (4, 0x123), (1, 0x12345), (2, 1 << 47)):
            data = pack_varlen(kind, size)
            if len(data) not in (1, 2, 3, 8):
                raise AssertionError("packread: длина заголовка %d" % len(data))
            rec_cases.append({
                "data": data, "expect": 1, "type": kind, "size": size,
                "note": "синтетика: заголовок %d байт" % len(data),
            })
        rec_cases.extend([
            {"data": bytes([0x00]), "expect": 0,
             "note": "синтетика: тип 0"},
            {"data": pack_varlen(5, 0), "expect": 0,
             "note": "синтетика: тип 5"},
            {"data": bytes([0x90]), "expect": 0,
             "note": "синтетика: заголовок обрезан (нет байта без 0x80)"},
            {"data": b"", "expect": 0,
             "note": "синтетика: курсор на конце данных"},
        ])

        # Расстояние OFS: границы групп и обрезанные числа.
        ofs_cases = []
        for distance in (1, 127, 128, 129, 256, 691, 16511, 16512,
                         0x7FFFFF, 0xFFFFFFFF):
            ofs_cases.append({
                "data": encode_ofs_distance(distance), "expect": 1,
                "distance": distance,
                "note": "синтетика: расстояние %d" % distance,
            })
        ofs_cases.extend([
            {"data": bytes([0x80]), "expect": 0,
             "note": "синтетика: расстояние обрезано"},
            {"data": bytes([0x80, 0x80]), "expect": 0,
             "note": "синтетика: расстояние обрезано на второй группе"},
            {"data": b"", "expect": 0,
             "note": "синтетика: расстояния нет"},
        ])

        # SHA базы REF_DELTA: 20 байт и обрезанный хвост.
        ref_sha = bytes(range(20))
        ref_cases = [
            {"data": ref_sha, "expect": 1, "sha": ref_sha, "cursor": 0,
             "note": "синтетика: 20 байт SHA"},
            {"data": ref_sha[:19], "expect": 0, "cursor": 0,
             "note": "синтетика: 19 байт SHA"},
            {"data": b"", "expect": 0, "cursor": 0,
             "note": "синтетика: SHA нет"},
            {"data": b"", "expect": 0, "cursor": 1,
             "note": "синтетика: курсор за концом данных"},
        ]
        return {
            "packs": packs,
            "header_cases": header_cases,
            "rec_cases": rec_cases,
            "ofs_cases": ofs_cases,
            "ref_cases": ref_cases,
            "delta_counts": {6: delta_count(6), 7: delta_count(7)},
            "synthetic_packs": [pack["label"] for pack in packs
                                if pack["synthetic"]],
        }


# --- Разжатие записи пака и применение дельты ---
# Паки — те же, что у packread_vectors; байты пака не дублируются: харнесс
# ссылается на их метки packread_data_N. Ожидаемое тело каждой записи —
# `git cat-file <тип> <sha>` (сверено с apply_delta в _packread_expectations).
# Отрицательные потоки для inflate_lim берутся из inflate_cases (их уже
# проверяет zlib и прежний харнесс); отрицательные дельты строятся по
# спецификации и самопроверяются моделью apply_delta.


def packinflate_vectors(packread):
    """Векторы pack_inflate_entry, inflate_lim и delta_apply."""
    cases = {name: (stream, expected, err)
             for name, stream, expected, err in inflate_cases()}
    hand_stream, hand_expected, _ = cases["hand_fixed"]
    stored_stream, stored_expected, _ = cases["zlib_stored_text"]
    dyn_stream, dyn_expected, _ = cases["zlib_dyn_text"]

    # (имя, поток, разжатое, вместимость, код inflate_lim, inf_err lim,
    #  код inflate, inf_err inflate)
    # Срез 47: поток для хвостового совпадения — двадцать литералов и два
    # совпадения (длины 6 и 4); за трейлером шестнадцать байт мусора, они не
    # читаются (inflate отдаёт 30 байт), но держат горячему циклу восемь байт
    # входа в запасе.
    writer = _BitWriter()
    writer.bit(1)
    writer.lsb(1, 2)
    for byte in b"0123456789abcdefghij":
        _fixed_emit_literal(writer, byte)
    _fixed_emit_match(writer, 6, 16)
    _fixed_emit_match(writer, 4, 8)
    _fixed_emit_literal(writer, 256)
    tail_match_body = bytearray(b"0123456789abcdefghij")
    tail_match_body += tail_match_body[4:10]
    tail_match_body += tail_match_body[18:22]
    tail_match_expected = bytes(tail_match_body)
    tail_match_stream = writer.stream(adler_of=tail_match_expected) + (
        bytes([0xDE, 0xAD, 0xBE, 0xEF]) * 4)
    if zlib.decompress(tail_match_stream[:-16]) != tail_match_expected:
        raise SystemExit("хвостовой вектор: zlib разжал поток иначе")

    lim_cases = [
        # Обрезанный поток и испорченный Adler-32: формат не даёт тела.
        ("truncated", cases["trunc_adler"][0], hand_expected,
         len(hand_expected), -1, 4, -1, 4),
        ("adler_bad", cases["adler_bad"][0], hand_expected,
         len(hand_expected), -1, 7, -1, 7),
        ("btype3", cases["btype3"][0], b"", 0, -1, 2, -1, 2),
        # Вместимость меньше тела: -2 до записи за буфер.
        ("stored_short", stored_stream, stored_expected,
         len(stored_expected) - 1, -2, 0, len(stored_expected), 0),
        ("stored_exact", stored_stream, stored_expected,
         len(stored_expected), len(stored_expected), 0,
         len(stored_expected), 0),
        ("fixed_short", hand_stream, hand_expected,
         len(hand_expected) - 1, -2, 0, len(hand_expected), 0),
        ("fixed_literal", hand_stream, hand_expected,
         3, -2, 0, len(hand_expected), 0),
        # Срез 47: хвост вывода на совпадении. Двадцать литералов,
        # совпадение длины 6 с расстоянием 16 (влезает в вместимость 26 и
        # копируется ХВОСТОВЫМ циклом .if_tail), затем совпадение длины 4 — оно
        # уже не влезает: -2 и inf_err = 9.
        ("fixed_tail_match", tail_match_stream, tail_match_expected,
         26, -2, 0, len(tail_match_expected), 0),
        ("dynamic_short", dyn_stream, dyn_expected,
         len(dyn_expected) - 1, -2, 0, len(dyn_expected), 0),
    ]

    delta_base = b"0123456789abcdef"
    good_delta = (varint_bytes(len(delta_base)) + varint_bytes(len(delta_base))
                  + copy_instr(0, len(delta_base)))
    delta_cases = [
        # (имя, база, дельта, вместимость, ожидаемый код)
        ("varint_truncated", delta_base, b"\x80", 16, -1),
        ("base_size_mismatch", delta_base,
         varint_bytes(len(delta_base) + 1) + varint_bytes(4)
         + insert_instr(b"wxyz"), 16, -1),
        ("copy_past_base", delta_base,
         varint_bytes(len(delta_base)) + varint_bytes(8)
         + copy_instr(12, 8), 16, -1),
        ("copy_offset_far", delta_base,
         varint_bytes(len(delta_base)) + varint_bytes(2)
         + copy_instr(20, 2), 16, -1),
        ("copy_operand_trunc", delta_base,
         varint_bytes(len(delta_base)) + varint_bytes(16)
         + bytes([0x80 | 0x01]), 16, -1),
        ("insert_truncated", delta_base,
         varint_bytes(len(delta_base)) + varint_bytes(5)
         + bytes([5]) + b"abc", 16, -1),
        ("result_short", delta_base,
         varint_bytes(len(delta_base)) + varint_bytes(10)
         + insert_instr(b"hello"), 16, -1),
        ("trailing_byte", delta_base, good_delta + b"\x00", 16, -1),
        # Все семь битов присутствия: разбор трёхбайтных смещения и размера,
        # затем copy за пределами базы.
        ("copy_all_fields", delta_base,
         varint_bytes(len(delta_base)) + varint_bytes(4)
         + bytes([0xFF]) + b"\xFF" * 7, 64, -1),
        # Размер 0 означает 65536: copy(0, 65536) больше базы.
        ("zero_size_default", delta_base,
         varint_bytes(len(delta_base)) + varint_bytes(4)
         + bytes([0x80]), 64, -1),
        # Десятибайтный varint: значение в 64 бита помещается (15, а не 16).
        ("varint_ten_bytes", delta_base,
         bytes([0x8F]) + b"\x80" * 8 + b"\x00", 16, -1),
        # Десятибайтный varint со значащим битом старше 64-го: отвергается.
        ("varint_overflow", delta_base,
         b"\x80" * 9 + bytes([0x02]), 16, -1),
        ("capacity_short", delta_base, good_delta, len(delta_base) - 1, -2),
    ]
    for name, base, delta, _capacity, expect in delta_cases:
        if expect == -2:
            if apply_delta(base, delta) != base:
                raise AssertionError(
                    "delta_apply-вектор %s: apply_delta не дал базу" % name)
            continue
        try:
            apply_delta(base, delta)
        except (ValueError, IndexError):
            continue
        raise AssertionError(
            "delta_apply-вектор %s: apply_delta его принял" % name)

    # Положительный вектор прошлого среза: пустая база и только insert.
    # Дельта = varint(0) varint(длина) insert(литералы), результат — литералы.
    # Ожидание сверяет модель apply_delta ещё до прогона харнесса.
    delta_pos_target = b"insert only, empty base\n"
    delta_pos_delta = (varint_bytes(0) + varint_bytes(len(delta_pos_target))
                       + insert_instr(delta_pos_target))
    if apply_delta(b"", delta_pos_delta) != delta_pos_target:
        raise AssertionError(
            "delta_apply: вектор с пустой базой и только insert не дал литералы")
    delta_pos_cases = [("empty_base_insert", b"", delta_pos_delta,
                        len(delta_pos_target), delta_pos_target)]

    packs = []
    for pack in packread["packs"]:
        entries = []
        for entry in pack["entries"]:
            entries.append({
                "cursor": entry["data_offset"],
                "boundary": entry["end"],
                "type": entry["type"],
                "size": entry["size"],
                "base_index": entry["base_index"],
                "depth": entry["depth"],
                "body": entry["body"],
            })
        packs.append({"label": pack["label"], "data": pack["data"],
                      "entries": entries})
    depths = [entry["depth"] for pack in packs for entry in pack["entries"]]
    if max(depths) < 2:
        raise AssertionError(
            "packinflate: в паках нет цепочки дельт глубины 2 (глубины %s)"
            % sorted(set(depths)))

    region = 0
    for pack in packs:
        for entry in pack["entries"]:
            region = max(region, entry["boundary"] - entry["cursor"],
                         entry["size"], len(entry["body"]))
    for case in lim_cases:
        region = max(region, len(case[1]), len(case[2]), case[3])
    for case in delta_cases:
        region = max(region, len(case[1]), len(case[2]), case[3])
    for case in delta_pos_cases:
        region = max(region, len(case[1]), len(case[2]), case[3])
    arena = max(sum(len(entry["body"]) for entry in pack["entries"])
                for pack in packs)
    return {
        "packs": packs,
        "lim_cases": lim_cases,
        "delta_cases": delta_cases,
        "delta_pos_cases": delta_pos_cases,
        "region": region + 64,
        "arena": arena + 64,
        "entry_max": max(len(pack["entries"]) for pack in packs),
    }


def print_packinflate(packinflate):
    print("")
    print("PACK INFLATE / DELTA APPLY:")
    for pack in packinflate["packs"]:
        entries = pack["entries"]
        print("  пак %-10s записей %d, дельт %d, глубина до %d, "
              "тела %d байт" % (
                  pack["label"], len(entries),
                  sum(1 for entry in entries if entry["base_index"] >= 0),
                  max(entry["depth"] for entry in entries),
                  sum(len(entry["body"]) for entry in entries)))
    print("  отрицаний inflate_lim: %d, delta_apply: %d; положительных "
          "delta_apply: %d" % (
              len(packinflate["lim_cases"]), len(packinflate["delta_cases"]),
              len(packinflate["delta_pos_cases"])))
    print("  guard-область %d байт, арена %d байт" % (
        packinflate["region"], packinflate["arena"]))


def emit_packinflate(packinflate, path):
    lines = []
    lines.append("")
    lines.append("; --- PACK INFLATE / DELTA APPLY ---")
    lines.append("%%define PACKINFLATE_PACK_COUNT %d"
                 % len(packinflate["packs"]))
    lines.append("%%define PACKINFLATE_ENTRY_MAX %d"
                 % packinflate["entry_max"])
    lines.append("%%define PACKINFLATE_ARENA %d" % packinflate["arena"])
    lines.append("%%define PACKINFLATE_REGION %d" % packinflate["region"])
    lines.append("%%define INFLATE_LIM_COUNT %d"
                 % len(packinflate["lim_cases"]))
    lines.append("%%define DELTA_APPLY_NEG_COUNT %d"
                 % len(packinflate["delta_cases"]))
    lines.append("%%define DELTA_APPLY_POS_COUNT %d"
                 % len(packinflate["delta_pos_cases"]))
    lines.append("section .rodata align=16")
    lines.append("")

    def add_bytes(label, blob):
        lines.append(label + ":")
        blob = blob if blob else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join(
                "0x%02X" % byte for byte in chunk))

    for pack_index, pack in enumerate(packinflate["packs"]):
        for entry_index, entry in enumerate(pack["entries"]):
            add_bytes("packinflate_body_%d_%d" % (pack_index, entry_index),
                      entry["body"])
    lines.append("")
    lines.append("align 8")
    lines.append("packinflate_pack_table:")
    for pack_index, pack in enumerate(packinflate["packs"]):
        lines.append("    dq packread_data_%d" % pack_index)
        lines.append("    dd %d" % len(pack["data"]))
        lines.append("    dd %d" % len(pack["entries"]))
        lines.append("    dq packinflate_entries_%d" % pack_index)
        lines.append("    dq 0")
    lines.append("")
    for pack_index, pack in enumerate(packinflate["packs"]):
        lines.append("packinflate_entries_%d:" % pack_index)
        for entry_index, entry in enumerate(pack["entries"]):
            lines.append("    dd %d" % entry["cursor"])
            lines.append("    dd %d" % entry["boundary"])
            lines.append("    dd %d" % entry["type"])
            lines.append("    dd %d" % entry["size"])
            lines.append("    dd %d" % entry["base_index"])
            lines.append("    dd %d" % entry["depth"])
            lines.append("    dd %d" % len(entry["body"]))
            lines.append("    dd 0")
            lines.append("    dq packinflate_body_%d_%d" % (
                pack_index, entry_index))
        lines.append("")

    for index, case in enumerate(packinflate["lim_cases"]):
        name, stream, decoded, cap, lim_code, lim_err, old_code, old_err = case
        lines.append("; inflate_lim: %s" % name)
        add_bytes("inflate_lim_stream_%d" % index, stream)
        add_bytes("inflate_lim_decoded_%d" % index, decoded)
    lines.append("")
    lines.append("align 8")
    lines.append("inflate_lim_table:")
    for index, case in enumerate(packinflate["lim_cases"]):
        name, stream, decoded, cap, lim_code, lim_err, old_code, old_err = case
        lines.append("    dq inflate_lim_stream_%d" % index)
        lines.append("    dd %d" % len(stream))
        lines.append("    dd %d" % len(decoded))
        lines.append("    dd %d" % cap)
        lines.append("    dd %d" % lim_code)
        lines.append("    dd %d" % lim_err)
        lines.append("    dd %d" % old_code)
        lines.append("    dd %d" % old_err)
        lines.append("    dd 0")
        lines.append("    dq inflate_lim_decoded_%d" % index)
    lines.append("")

    for index, case in enumerate(packinflate["delta_cases"]):
        name, base, delta, _cap, _expect = case
        lines.append("; delta_apply: %s" % name)
        add_bytes("delta_apply_base_%d" % index, base)
        add_bytes("delta_apply_delta_%d" % index, delta)
    lines.append("")
    lines.append("align 8")
    lines.append("delta_apply_neg_table:")
    for index, case in enumerate(packinflate["delta_cases"]):
        name, base, delta, cap, expect = case
        lines.append("    dq delta_apply_base_%d" % index)
        lines.append("    dq delta_apply_delta_%d" % index)
        lines.append("    dd %d" % len(base))
        lines.append("    dd %d" % len(delta))
        lines.append("    dd %d" % cap)
        lines.append("    dd %d" % expect)
        lines.append("    dd 0")
        lines.append("    dd 0")
    lines.append("")

    for index, case in enumerate(packinflate["delta_pos_cases"]):
        name, base, delta, _cap, expected = case
        lines.append("; delta_apply (положительный): %s" % name)
        add_bytes("delta_apply_pos_base_%d" % index, base)
        add_bytes("delta_apply_pos_delta_%d" % index, delta)
        add_bytes("delta_apply_pos_expected_%d" % index, expected)
    lines.append("")
    lines.append("align 8")
    lines.append("delta_apply_pos_table:")
    for index, case in enumerate(packinflate["delta_pos_cases"]):
        name, base, delta, cap, expected = case
        lines.append("    dq delta_apply_pos_base_%d" % index)
        lines.append("    dq delta_apply_pos_delta_%d" % index)
        lines.append("    dd %d" % len(base))
        lines.append("    dd %d" % len(delta))
        lines.append("    dd %d" % cap)
        lines.append("    dd %d" % len(expected))
        lines.append("    dq delta_apply_pos_expected_%d" % index)
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


# --- Хранилище объектов: драйвер ввода-вывода ядра (срез iokit-1) ---
# Репозиторий строит настоящий git: деревья, коммит с родителем, слияние,
# annotated tag, пустой blob и блобы на границах блоков поточного SHA-1.
# Хранилище собирает серверный tools/make_store.py соседнего дерева в
# build/store/data/x/y (objects.idx и objects.bin): харнесс читает эти файлы
# системными вызовами open/read, а ядру это запрещено — ему передают
# callback'и. Ожидаемое тело каждого объекта — `git cat-file <тип> <sha>`,
# тип каждой строки индекса сверяется со
# `git cat-file --batch-all-objects --batch-check`.

ODBIO_TYPES = {1: "commit", 2: "tree", 3: "blob", 4: "tag"}
ODBIO_SIZES = [1, 47, 48, 54, 55, 56, 63, 64, 120, 192, 1000]
ODBIO_STORE_PATH = os.path.join("build", "store", "data", "x", "y")
# Предельное смещение в строке индекса: 2^63-1. Ответ callback'а — знаковое
# число (отрицательное значение означает отказ), поэтому большее смещение
# odb_put выразить не может; 19 цифр хватает, чтобы проверить запись числа.
ODBIO_BIG_OFFSET = 9223372036854775807
EMPTY_BLOB_SHA = "e69de29bb2d1d6434b8b29ae775ad8c2e48c5391"


def odbio_blob_content(size):
    """Тело синтетического блоба: размеры подобраны под добивку SHA-1."""
    return bytes((index * 37 + 11) & 0xFF for index in range(size))


def odbio_vectors():
    """Объекты настоящего git и хранилище make_store.py для слоя odbio."""
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    script = os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "..",
        "git-on-cloudflare-native", "tools", "make_store.py")
    if not os.path.exists(script):
        raise RuntimeError(
            "odbio-векторы: не найден %s (нужно соседнее дерево "
            "git-on-cloudflare-native)" % script)
    env = os.environ.copy()
    env.update(OBJMODEL_IDENTITY)
    with tempfile.TemporaryDirectory(prefix="odbio-slice-") as workdir:
        env["HOME"] = workdir

        def git(*args, input=None):
            done = _odb_run(workdir, env, args, input)
            if done.returncode != 0:
                raise RuntimeError("git %s: %s" % (
                    " ".join(args),
                    done.stderr.decode("utf-8", "replace")[:2000]))
            return done.stdout

        def write_file(name, data):
            with open(os.path.join(workdir, name), "wb") as handle:
                handle.write(data)

        git("init", "-q")
        write_file("a.txt", b"first object\n")
        os.mkdir(os.path.join(workdir, "dir"))
        write_file("dir/b.txt", b"second object\n")
        git("add", "-A")
        tree_one = git("write-tree").strip().decode("ascii")
        first = git("commit-tree", tree_one,
                    "-m", "first").strip().decode("ascii")
        write_file("a.txt", b"first object, second version\n")
        git("add", "-A")
        tree_two = git("write-tree").strip().decode("ascii")
        second = git("commit-tree", tree_two, "-p", first,
                     "-m", "second").strip().decode("ascii")
        write_file("side.txt", b"side branch\n")
        git("add", "-A")
        tree_side = git("write-tree").strip().decode("ascii")
        side = git("commit-tree", tree_side, "-p", first,
                   "-m", "side").strip().decode("ascii")
        # Слияние настоящим git: ветки правят разные файлы, конфликта нет.
        git("update-ref", "refs/heads/main", second)
        git("update-ref", "refs/heads/side", side)
        git("symbolic-ref", "HEAD", "refs/heads/main")
        git("reset", "-q", "--hard", "main")
        git("merge", "-q", "--no-ff", "-m", "merge", "side")
        merge = git("rev-parse", "HEAD").strip().decode("ascii")
        parents = git("rev-list", "--parents", "-n", "1", merge).split()[1:]
        if len(parents) != 2:
            raise AssertionError(
                "odbio: у слияния %s родителей %d, ждали 2" %
                (merge, len(parents)))
        git("tag", "-a", "v1", "-m", "tag on merge", merge)
        # Пустой blob и блобы на границах блоков SHA-1 (47/48/54/55/56/63
        # байт при заголовке 7..9 байт дают 56/57/63/64 на добивке).
        empty = git("hash-object", "-w", "--stdin", input=b"")
        if empty.strip().decode("ascii") != \
                "e69de29bb2d1d6434b8b29ae775ad8c2e48c5391":
            raise AssertionError("odbio: git дал другую SHA пустого blob")
        for size in ODBIO_SIZES:
            git("hash-object", "-w", "--stdin", input=odbio_blob_content(size))
        git("repack", "-adq")

        # Число объектов — по тому же перечислению, что у make_store.py.
        listing = git("cat-file", "--batch-all-objects",
                      "--batch-check=%(objectname) %(objecttype) %(objectsize)"
                      ).decode("ascii").strip().split("\n")
        types_by_sha = {}
        for line_ref in listing:
            sha_hex, type_name, size_text = line_ref.split(" ")
            types_by_sha[sha_hex] = (type_name, int(size_text))
        store = os.path.join(workdir, "store")
        done = subprocess.run([sys.executable, script, workdir, store],
                              capture_output=True, env=env)
        if done.returncode != 0:
            raise RuntimeError("make_store.py: %s" % (
                done.stderr.decode("utf-8", "replace")[:2000]))
        with open(os.path.join(store, "objects.idx"), "rb") as handle:
            index_data = handle.read()
        with open(os.path.join(store, "objects.bin"), "rb") as handle:
            bin_data = handle.read()
        if not index_data.endswith(b"\n"):
            raise AssertionError("odbio: objects.idx без перевода строки")

        records = []
        for line in index_data[:-1].split(b"\n"):
            parts = line.split(b" ")
            if len(parts) != 4:
                raise AssertionError("odbio: не 4 поля в строке: %r" % line)
            sha_hex, type_text, offset_text, size_text = parts
            kind = int(type_text)
            offset = int(offset_text)
            size = int(size_text)
            body = bin_data[offset:offset + size]
            if len(body) != size:
                raise AssertionError(
                    "odbio: строка %r выходит за objects.bin" % line)
            sha_text = sha_hex.decode("ascii")
            if sha_text not in types_by_sha:
                raise AssertionError(
                    "odbio: объекта %s нет в --batch-all-objects" % sha_text)
            type_name, list_size = types_by_sha[sha_text]
            if type_name not in ODBIO_TYPES.values():
                raise AssertionError("odbio: git дал тип %r" % type_name)
            if kind != {name: code for code, name
                        in ODBIO_TYPES.items()}[type_name]:
                raise AssertionError(
                    "odbio: тип в idx %d, у git %s" % (kind, type_name))
            if size != list_size:
                raise AssertionError(
                    "odbio: размер в idx %d, у git %d" % (size, list_size))
            expected = git("cat-file", type_name, sha_text)
            if expected != body:
                raise AssertionError(
                    "odbio: тело %s из objects.bin не совпало с cat-file" %
                    sha_text)
            header = b"%s %d\x00" % (type_name.encode("ascii"), size)
            if hashlib.sha1(header + body, usedforsecurity=False).hexdigest() != sha_text:
                raise AssertionError(
                    "odbio: SHA %s не совпал с sha1(заголовок + тело)" %
                    sha_text)
            records.append({
                "sha_hex": sha_hex,
                "sha_bin": bytes.fromhex(sha_text),
                "type": kind,
                "offset": offset,
                "size": size,
                "body": body,
                "line": line + b"\n",
            })
        if len(records) != len(listing):
            raise AssertionError(
                "odbio: строк idx %d, объектов --batch-all-objects %d" % (
                    len(records), len(listing)))
        kinds = set(record["type"] for record in records)
        if kinds != {1, 2, 3, 4}:
            raise AssertionError("odbio: make_store не дал все типы: %r" % kinds)
        empty_records = [index for index, record in enumerate(records)
                         if record["type"] == 3 and record["size"] == 0]
        if len(empty_records) != 1:
            raise AssertionError(
                "odbio: пустых blob'ов %d, ждали один" % len(empty_records))

        # Копия хранилища для харнесса: путь стабилен между прогонами.
        store_dir = os.path.join(root, ODBIO_STORE_PATH)
        os.makedirs(store_dir, exist_ok=True)
        for name, data in (("objects.idx", index_data),
                           ("objects.bin", bin_data)):
            with open(os.path.join(store_dir, name), "wb") as handle:
                handle.write(data)

        known = set(record["sha_hex"] for record in records)

        def absent_sha(record):
            """40 hex, которых нет в хранилище: другой первый символ."""
            digits = b"0123456789abcdef"
            for byte in digits:
                trial = bytes([byte]) + record["sha_hex"][1:]
                if trial not in known:
                    return trial
            raise AssertionError("odbio: не нашлось отсутствующего SHA")

        absent = [absent_sha(records[0]), absent_sha(records[-1])]
        for sha_hex in (b"0" * 40, b"f" * 40):
            if sha_hex in known:
                raise AssertionError("odbio: «отсутствующий» SHA есть в idx")

        # Битая строка в начале: и odb_open, и odb_get обязаны ответить -1.
        bad_idx = b"zzz broken line\n" + index_data
        # Тот же индекс без перевода строки в конце: последняя строка
        # корректна, odb_open обязан вернуть то же число строк.
        noeol_idx = index_data[:-1]
        if records[0]["offset"] != 0:
            raise AssertionError(
                "odbio: у первой строки индекса смещение %d, ждали 0" %
                records[0]["offset"])
        # Смещение на 19 цифр (больше нельзя: отрицательный ответ callback'а
        # odb_put считает отказом): строка индекса на предельное смещение.
        big = records[0]
        big_line = b"%s %d %d %d\n" % (
            big["sha_hex"], big["type"], ODBIO_BIG_OFFSET, big["size"])
        if len(big_line) != (45 + len(b"%d" % ODBIO_BIG_OFFSET)
                             + len(b"%d" % big["size"])):
            raise AssertionError("odbio: длина строки с большим смещением")

        line_max = max(len(record["line"]) for record in records)
        body_max = max(record["size"] for record in records)
        first_full = next(index for index, record in enumerate(records)
                          if record["size"] > 0)
        empty_blob = [record for record in records
                      if record["type"] == 3 and record["size"] == 0]
        if not empty_blob:
            raise AssertionError("odbio: в хранилище нет пустого blob'а")
        for record in empty_blob:
            if record["sha_hex"].decode("ascii") != EMPTY_BLOB_SHA:
                raise AssertionError(
                    "odbio: у пустого blob'а SHA %s" %
                    record["sha_hex"].decode("ascii"))
        # Срез 11: ожидания odb_shortest_unique и odb_find_prefix берутся у
        # git в том же репозитории — на тех же 25 объектах. Длина сокращения —
        # `git rev-parse --short` (старт 7 при 25 объектах, дальше рост до
        # однозначности); ответ на префикс — `git rev-parse <префикс>`:
        # код 0 — однозначный, «is ambiguous» — два и больше,
        # «unknown revision» — нет. Короткие префиксы 4 hex берутся у всех
        # строк, 12 hex — у каждой пятой (лишние вопросы git без пользы).
        abbrev = []
        for record in records:
            sha_hex = record["sha_hex"].decode("ascii")
            short = git("rev-parse", "--short", sha_hex
                        ).strip().decode("ascii")
            if len(short) < 7 or not sha_hex.startswith(short.lower()):
                raise AssertionError(
                    "odbio: rev-parse --short дал %r для %s" % (short, sha_hex))
            abbrev.append({"sha": sha_hex, "length": len(short)})
        prefixes = []
        for index, record in enumerate(records):
            sha_hex = record["sha_hex"].decode("ascii")
            for length in ((4, 12) if index % 5 == 0 else (4,)):
                prefix = sha_hex[:length]
                done = _odb_run(workdir, env, ["rev-parse", prefix])
                stderr = done.stderr.decode("utf-8", "replace")
                if done.returncode == 0:
                    if done.stdout.decode("ascii").strip() != sha_hex:
                        raise AssertionError(
                            "odbio: rev-parse %s дал %r, ждали %s" % (
                                prefix, done.stdout, sha_hex))
                    count = 1
                elif "is ambiguous" in stderr:
                    count = 2
                elif "unknown revision" in stderr:
                    count = 0
                else:
                    raise AssertionError(
                        "odbio: rev-parse %s: код %d, %r" % (
                            prefix, done.returncode, stderr[:400]))
                prefixes.append({"sha": sha_hex, "prefix": prefix,
                                 "length": length, "count": count})
        fallback_region = max(len(index_data), len(bin_data), len(bad_idx),
                              line_max + 64, body_max + 64) + 4096
        return {
            "records": records,
            "store": {"idx": index_data, "bin": bin_data},
            "bad_idx": bad_idx,
            "noeol_idx": noeol_idx,
            "absent": absent,
            "neg_types": [0, 5, 255],
            "empty_sha": bytes.fromhex(EMPTY_BLOB_SHA),
            "first_full": first_full,
            "empty_rec": empty_records[0],
            "big": {"record": big, "line": big_line,
                    "offset": ODBIO_BIG_OFFSET},
            "paths": {
                "idx": os.path.join(store_dir, "objects.idx"),
                "bin": os.path.join(store_dir, "objects.bin"),
            },
            "line_max": line_max,
            "body_max": body_max,
            "abbrev": abbrev,
            "prefixes": prefixes,
            "fallback_region": fallback_region,
            "listing": len(listing),
            "parents": len(parents),
        }


def print_odbio(odbio):
    records = odbio["records"]
    print("")
    print("ODB IO:")
    print("  объектов в хранилище: %d (--batch-all-objects: %d), "
          "idx %d байт, bin %d байт" % (
              len(records), odbio["listing"],
              len(odbio["store"]["idx"]), len(odbio["store"]["bin"])))
    print("  типов: %s, тел: пустых %d, самое большое %d байт, строка до %d" % (
        ", ".join("%s %d" % (ODBIO_TYPES[kind], sum(
            1 for record in records if record["type"] == kind))
            for kind in sorted(ODBIO_TYPES)),
        sum(1 for record in records if record["size"] == 0),
        odbio["body_max"], odbio["line_max"]))
    print("  отсутствующих SHA: %d, типов вне 1..4: %d, слияние родителей: %d"
          % (len(odbio["absent"]), len(odbio["neg_types"]),
             odbio["parents"]))


def emit_odbio(odbio, path):
    lines = []
    lines.append("")
    lines.append("; --- ODB IO: хранилище объектов поверх драйвера ---")
    lines.append("%%define ODBIO_COUNT %d" % len(odbio["records"]))
    lines.append("%%define ODBIO_IDX_LEN %d" % len(odbio["store"]["idx"]))
    lines.append("%%define ODBIO_BIN_LEN %d" % len(odbio["store"]["bin"]))
    lines.append("%%define ODBIO_BAD_IDX_LEN %d" % len(odbio["bad_idx"]))
    lines.append("%%define ODBIO_NOEOL_LEN %d" % len(odbio["noeol_idx"]))
    lines.append("%%define ODBIO_LINE_MAX %d" % odbio["line_max"])
    lines.append("%define ODBIO_LINE_BUF 96")
    lines.append("%%define ODBIO_BODY_MAX %d" % odbio["body_max"])
    lines.append("%%define ODBIO_ABSENT_COUNT %d" % len(odbio["absent"]))
    lines.append("%%define ODBIO_NEG_TYPE_COUNT %d" % len(odbio["neg_types"]))
    lines.append("%%define ODBIO_BIG_OFFSET %d" % ODBIO_BIG_OFFSET)
    lines.append("%%define ODBIO_BIG_LINE_LEN %d" % len(odbio["big"]["line"]))
    lines.append("%%define ODBIO_FIRST_FULL %d" % odbio["first_full"])
    lines.append("%%define ODBIO_EMPTY_REC %d" % odbio["empty_rec"])
    lines.append("%%define GUARD_FALLBACK_REGION %d" % odbio["fallback_region"])
    lines.append("%define GUARD_FALLBACK_COUNT 28")
    lines.append("%%define ODBIO_IDX_PATH \"%s\"" % odbio["paths"]["idx"])
    lines.append("%%define ODBIO_BIN_PATH \"%s\"" % odbio["paths"]["bin"])
    lines.append("section .rodata align=16")
    lines.append("")

    def add_bytes(label, blob):
        lines.append(label + ":")
        blob = blob if blob else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join(
                "0x%02X" % byte for byte in chunk))

    for index, record in enumerate(odbio["records"]):
        add_bytes("odbio_sha_%d" % index, record["sha_hex"])
        add_bytes("odbio_body_%d" % index, record["body"])
        add_bytes("odbio_line_%d" % index, record["line"])
    for index, sha_hex in enumerate(odbio["absent"]):
        add_bytes("odbio_absent_%d" % index, sha_hex)
    add_bytes("odbio_bad_idx", odbio["bad_idx"])
    add_bytes("odbio_noeol_idx", odbio["noeol_idx"])
    add_bytes("odbio_big_line", odbio["big"]["line"])
    add_bytes("odbio_empty_sha", odbio["empty_sha"])
    lines.append("")
    lines.append("odbio_neg_types:")
    lines.append("    db " + ", ".join("%d" % kind
                                      for kind in odbio["neg_types"]))
    lines.append("")
    lines.append("align 8")
    lines.append("odbio_rec_table:")
    for index, record in enumerate(odbio["records"]):
        lines.append("    dq odbio_sha_%d" % index)
        lines.append("    dq odbio_body_%d" % index)
        lines.append("    dq %d" % record["size"])
        lines.append("    dq %d" % record["type"])
        lines.append("    dq %d" % record["offset"])
        lines.append("    dq %d" % record["size"])
        lines.append("    dq odbio_line_%d" % index)
        lines.append("    dq %d" % len(record["line"]))
        lines.append("    dq 0")
        lines.append("    db " + ", ".join("0x%02X" % byte
                                          for byte in record["sha_bin"]))
        lines.append("    times 4 db 0")
    lines.append("")
    lines.append("align 8")
    lines.append("odbio_absent_table:")
    for index in range(len(odbio["absent"])):
        lines.append("    dq odbio_absent_%d" % index)
    lines.append("")
    lines.append("align 8")
    lines.append("odbio_big_line_ptr:")
    lines.append("    dq odbio_big_line")
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


HIST_IDENTITY = {
    "GIT_AUTHOR_NAME": "history",
    "GIT_AUTHOR_EMAIL": "history@example.invalid",
    "GIT_COMMITTER_NAME": "history",
    "GIT_COMMITTER_EMAIL": "history@example.invalid",
}
# Ёмкость таблицы «уже видели» в харнессе: 2^n записей по 24 байта.
HIST_SEEN_BITS = 10
# Малая таблица (4 гнезда): переполнение и пара с общим гнездом.
HIST_COLL_BITS = 2


def history_schedule():
    """Детерминированное расписание дат репозитория В: 60 значений."""
    out = []
    for index in range(60):
        value = (index * 7919 + (index * index * 131) % 1024
                 + (index * index * index) % 97) % 2000
        out.append(1500000000 + value)
    return out


def history_model(parents, times, start):
    """Очередь git: вставка по дате перед первым, кто СТРОГО старше.

    Повторяет commit_list_insert_by_date и pop_commit из git 2.53.0: при
    равных датах новый коммит встаёт после всех равных (порядок постановки),
    метка «видели» ставится при постановке в очередь. Сверка этой модели с
    `git rev-list` — самопроверка генератора (см. history_vectors).
    """
    queue = [start]
    seen = set(queue)
    out = []
    while queue:
        sha = queue.pop(0)
        out.append(sha)
        for parent in parents[sha]:
            if parent in seen:
                continue
            seen.add(parent)
            position = len(queue)
            for index, item in enumerate(queue):
                if times[item] < times[parent]:
                    position = index
                    break
            queue.insert(position, parent)
    return out


def history_seen_sha(word):
    """20 байт SHA для таблицы «уже видели»: детерминированно от слова."""
    return hashlib.sha1(word, usedforsecurity=False).digest()


def history_seen_vectors():
    """Ключи hist_seen: обычные, полная таблица и пара с общим гнездом."""
    shas = [history_seen_sha(b"hist-seen-%d" % index) for index in range(4)]
    if len(set(shas)) != 4:
        raise AssertionError("history: ключи hist_seen совпали")
    full = [history_seen_sha(b"hist-full-%d" % index) for index in range(5)]
    # Пара с одинаковыми младшими HIST_COLL_BITS битами первых 8 байт:
    # второе гнездо занимается линейным пробированием.
    mask = (1 << HIST_COLL_BITS) - 1
    by_home = {}
    coll = None
    for index in range(1000):
        sha = history_seen_sha(b"hist-coll-%d" % index)
        home = int.from_bytes(sha[:8], "big") & mask
        if home in by_home and by_home[home] != sha:
            coll = [by_home[home], sha]
            break
        by_home[home] = sha
    if coll is None:
        raise AssertionError("history: не нашлось пары с общим гнездом")
    if int.from_bytes(coll[0][:8], "big") & mask != \
            int.from_bytes(coll[1][:8], "big") & mask:
        raise AssertionError("history: у пары разные гнёзда")
    return {"shas": shas, "full": full, "coll": coll,
            "coll_bits": HIST_COLL_BITS, "bits": HIST_SEEN_BITS}


def history_time_cases():
    """Синтетические тела коммитов для commit_committer_time."""
    tree = "0" * 40
    cases = [
        ("строки committer нет",
         b"tree " + tree.encode("ascii") + b"\nauthor a <a> 5 +0000\n\nmsg\n",
         -1),
        ("committer только в сообщении",
         b"tree " + tree.encode("ascii") +
         b"\nauthor a <a> 5 +0000\n\ncommitter b <b> 777 +0000\n", -1),
        ("секунды не цифры",
         b"tree " + tree.encode("ascii") +
         b"\ncommitter b <b> abc +0000\n\nmsg\n", -1),
        ("секунд нет",
         b"tree " + tree.encode("ascii") +
         b"\ncommitter b <b>  +0000\n\nmsg\n", -1),
        ("за цифрами не смещение",
         b"tree " + tree.encode("ascii") +
         b"\ncommitter b <b> 123x +0000\n\nmsg\n", -1),
        ("нет угловых скобок",
         b"tree " + tree.encode("ascii") +
         b"\ncommitter b 123 +0000\n\nmsg\n", -1),
        ("переполнение int64",
         b"tree " + tree.encode("ascii") +
         b"\ncommitter b <b> 99999999999999999999 +0000\n\nmsg\n", -1),
        ("секунды до конца строки",
         b"tree " + tree.encode("ascii") +
         b"\ncommitter b <b> 123\n\nmsg\n", 123),
        ("двойные пробелы",
         b"tree " + tree.encode("ascii") +
         b"\ncommitter  b  <b>  456 +0000\n\nmsg\n", 456),
        ("короткая строка перед committer",
         b"tree x\ncommitter b <b> 789 +0000\n\nmsg\n", 789),
        ("нулевые секунды",
         b"tree " + tree.encode("ascii") +
         b"\ncommitter b <b> 0 +0000\n\nmsg\n", 0),
        ("пустое тело", b"", -1),
    ]
    return [{"note": note, "body": body, "expect": expect}
            for note, body, expect in cases]


def history_parent_cases(hex_pool):
    """Синтетические тела коммитов для commit_next_parent."""
    first, second, third = hex_pool[0], hex_pool[1], hex_pool[2]
    cases = [
        ("пустое тело", b"", []),
        ("только tree", ("tree %s\n\nmsg\n" % first).encode("ascii"), []),
        ("два родителя в порядке файла",
         ("tree %s\nparent %s\nparent %s\nauthor a <a> 1 +0000\n\nmsg\n"
          % (first, second, third)).encode("ascii"), [second, third]),
        ("ложный parent в сообщении",
         ("tree %s\nparent %s\n\ntree %s\nparent %s\n"
          % (first, second, first, third)).encode("ascii"), [second]),
        ("родитель из 41 hex пропускается",
         ("tree %s\nparent %s0\nparent %s\n\nmsg\n"
          % (first, second, third)).encode("ascii"), [third]),
        ("хвост после 40 hex пропускается",
         ("tree %s\nparent %s tail\nparent %s\n\nmsg\n"
          % (first, second, third)).encode("ascii"), [third]),
        ("заглавные hex принимаются",
         ("tree %s\nparent %s\n\nmsg\n"
          % (first, second.upper())).encode("ascii"), [second.upper()]),
        ("заголовки без пустой строки",
         ("tree %s\nparent %s" % (first, second)).encode("ascii"), [second]),
    ]
    return [{"note": note, "body": body, "expect": expect}
            for note, body, expect in cases]


def history_vectors():
    """Три репозитория настоящего git для среза истории.

    А — линейная история из 6 коммитов с РАВНЫМИ датами;
    Б — слияния: octopus с тремя родителями, две ветки, влитые в разных
        порядках, равные даты у веток и коммит с датой РАНЬШЕ родителя;
    В — 60 коммитов по детерминированному расписанию, 5 слияний.
    Ожидания — дословный `git rev-list`, `git rev-list --parents` и
    `git log --format=%ct`; порядок дополнительно сверяется с моделью
    очереди git (history_model) на генерации.
    """
    script = os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "..",
        "git-on-cloudflare-native", "tools", "make_store.py")
    if not os.path.exists(script):
        raise RuntimeError(
            "history-векторы: не найден %s (нужно соседнее дерево "
            "git-on-cloudflare-native)" % script)
    env = os.environ.copy()
    env.update(HIST_IDENTITY)
    with tempfile.TemporaryDirectory(prefix="history-slice-") as workdir:
        env["HOME"] = workdir

        def git_in(repo, *args, input=None, when=None):
            used = dict(env)
            if when is not None:
                stamp = "%d +0000" % when
                used["GIT_AUTHOR_DATE"] = stamp
                used["GIT_COMMITTER_DATE"] = stamp
            done = _odb_run(repo, used, args, input)
            if done.returncode != 0:
                raise RuntimeError("git %s: %s" % (
                    " ".join(args),
                    done.stderr.decode("utf-8", "replace")[:2000]))
            return done.stdout

        def new_repo(name):
            path = os.path.join(workdir, name)
            os.makedirs(path, exist_ok=True)
            git_in(path, "init", "-q")
            # Пустое дерево: содержимое деревьев на порядок обхода не влияет.
            tree = git_in(path, "mktree", input=b"").strip().decode("ascii")
            return path, tree

        def commit(repo, tree, parents, when, message):
            args = ["commit-tree", tree]
            for parent in parents:
                args += ["-p", parent]
            args += ["-m", message]
            return git_in(repo, *args, when=when).strip().decode("ascii")

        # --- А: линейная история, у всех коммитов одна и та же дата ---
        path_a, tree_a = new_repo("a")
        when_a = 1000000000
        chain_a = []
        parents_a = []
        for index in range(6):
            sha = commit(path_a, tree_a, parents_a, when_a, "A commit %d" % index)
            chain_a.append(sha)
            parents_a = [sha]
        starts_a = [("HEAD", "HEAD"), ("A2", chain_a[2])]
        git_in(path_a, "update-ref", "refs/heads/main", chain_a[-1])
        git_in(path_a, "symbolic-ref", "HEAD", "refs/heads/main")

        # --- Б: слияния, равные даты, перекос часов ---
        path_b, tree_b = new_repo("b")
        base = commit(path_b, tree_b, [], 1000000000, "B base")
        first = commit(path_b, tree_b, [base], 1000000100, "B first")
        second = commit(path_b, tree_b, [base], 1000000100, "B second")
        side = commit(path_b, tree_b, [base], 1000000150, "B side")
        merge_one = commit(path_b, tree_b, [first, second], 1000000200,
                           "B merge first,second")
        merge_two = commit(path_b, tree_b, [second, first], 1000000250,
                           "B merge second,first")
        octopus = commit(path_b, tree_b, [merge_one, merge_two, side],
                         1000000300, "B octopus")
        # Ложные строки в сообщении: разбор заголовков обязан кончиться на
        # первой пустой строке.
        skew_message = ("B clock skew\n\ntree %s\nparent %s\n"
                        "committer fake <f> 12345 +0000\n" % (tree_b, base))
        skew = commit(path_b, tree_b, [octopus], 999999000, skew_message)
        git_in(path_b, "update-ref", "refs/heads/main", skew)
        git_in(path_b, "update-ref", "refs/heads/first", merge_one)
        git_in(path_b, "update-ref", "refs/heads/second", merge_two)
        git_in(path_b, "symbolic-ref", "HEAD", "refs/heads/main")
        starts_b = [("HEAD", "HEAD"),
                    ("first", "refs/heads/first"),
                    ("second", "refs/heads/second")]

        # --- В: 60 коммитов по расписанию, 5 слияний и 5 боковых ветвей ---
        path_c, tree_c = new_repo("c")
        when_c = history_schedule()
        slot = [0]

        def take_c():
            value = when_c[slot[0]]
            slot[0] += 1
            return value

        merge_at = {15: 0, 25: 1, 35: 2, 45: 3, 49: 4}
        sides_c = {}
        chain_c = []
        tip = None
        for index in range(50):
            if index in merge_at:
                key = merge_at[index]
                parent = chain_c[10 * key + 3]
                for step in range(2):
                    parent = commit(path_c, tree_c, [parent], take_c(),
                                    "C side %d.%d" % (key, step))
                sides_c[key] = parent
            parent_list = [tip] if tip is not None else []
            if index in merge_at:
                parent_list = parent_list + [sides_c[merge_at[index]]]
            tip = commit(path_c, tree_c, parent_list, take_c(),
                         "C main %d" % index)
            chain_c.append(tip)
        git_in(path_c, "update-ref", "refs/heads/main", chain_c[-1])
        git_in(path_c, "symbolic-ref", "HEAD", "refs/heads/main")
        starts_c = [("HEAD", "HEAD"), ("C20", chain_c[20])]

        repos = [("A", path_a, starts_a), ("B", path_b, starts_b),
                 ("C", path_c, starts_c)]
        out = []
        for label, path, starts in repos:
            store = os.path.join(workdir, "store-" + label.lower())
            done = subprocess.run([sys.executable, script, path, store],
                                  capture_output=True, env=env)
            if done.returncode != 0:
                raise RuntimeError("make_store.py: %s" % (
                    done.stderr.decode("utf-8", "replace")[:2000]))
            with open(os.path.join(store, "objects.idx"), "rb") as handle:
                index_data = handle.read()
            with open(os.path.join(store, "objects.bin"), "rb") as handle:
                bin_data = handle.read()
            if not index_data.endswith(b"\n"):
                raise AssertionError("history: objects.idx без перевода строки")

            # Коммиты хранилища — по строкам индекса make_store.py.
            commit_shas = []
            commit_sizes = {}
            for line in index_data[:-1].split(b"\n"):
                fields = line.split(b" ")
                if len(fields) != 4:
                    raise AssertionError("history: не 4 поля в строке: %r" % line)
                kind = int(fields[1])
                if kind == 1:
                    sha_text = fields[0].decode("ascii")
                    commit_shas.append(sha_text)
                    commit_sizes[sha_text] = int(fields[3])
            listing = git_in(path, "rev-list", "HEAD").decode("ascii").split()
            if sorted(commit_shas) != sorted(listing):
                raise AssertionError(
                    "history/%s: коммитов в хранилище %d, в rev-list %d" %
                    (label, len(commit_shas), len(listing)))
            links = {}
            for line in git_in(path, "rev-list", "--parents", "HEAD"
                               ).decode("ascii").strip().split("\n"):
                fields = line.split()
                links[fields[0]] = fields[1:]
            stamp = git_in(path, "log", "--format=%H %ct", "--no-walk=unsorted",
                           *listing).decode("ascii").strip().split("\n")
            times = {}
            for line in stamp:
                fields = line.split()
                if len(fields) != 2:
                    raise AssertionError("history: git log дал %r" % line)
                times[fields[0]] = int(fields[1])
            if sorted(times) != sorted(links):
                raise AssertionError("history/%s: log и rev-list разошлись" % label)
            # Тело коммита и время из него — против %ct.
            for sha in listing:
                body = git_in(path, "cat-file", "commit", sha)
                header = body.split(b"\n\n", 1)[0].split(b"\n")
                found = [row for row in header if row.startswith(b"committer ")]
                if len(found) != 1:
                    raise AssertionError(
                        "history/%s: у %s строк committer %d" % (
                            label, sha, len(found)))
                seconds = int(found[0].split(b">")[1].split()[0])
                if seconds != times[sha]:
                    raise AssertionError(
                        "history/%s: у %s время %d, git log дал %d" % (
                            label, sha, seconds, times[sha]))
            # Стартовые точки: дословный rev-list и модель очереди git.
            starts_out = []
            for start_label, start in starts:
                seq = git_in(path, "rev-list", start).decode("ascii").split()
                model = history_model(links, times, seq[0])
                if model != seq:
                    raise AssertionError(
                        "history/%s/%s: модель очереди разошлась с git:\n"
                        "  git:   %s\n  модель: %s" % (
                            label, start_label, " ".join(seq),
                            " ".join(model)))
                starts_out.append({"label": start_label, "sha": seq[0],
                                   "seq": seq,
                                   "times": [times[sha] for sha in seq]})
            out.append({"label": label, "idx": index_data, "bin": bin_data,
                        "commits": [{"sha": sha, "time": times[sha],
                                     "parents": links[sha],
                                     "size": commit_sizes[sha]}
                                    for sha in sorted(links)],
                        "starts": starts_out})

        # Свойства репозиториев, ради которых они построены.
        times_a = set(commit["time"] for commit in out[0]["commits"])
        if len(out[0]["commits"]) != 6 or len(times_a) != 1:
            raise AssertionError("history/А: не 6 коммитов с равными датами")
        parents_b = [commit["parents"] for commit in out[1]["commits"]]
        if not any(len(parents) == 3 for parents in parents_b):
            raise AssertionError("history/Б: нет octopus с тремя родителями")
        if not any(len(parents) == 2 and parents[0] != parents[1]
                   and [parents[1], parents[0]] in parents_b
                   for parents in parents_b):
            raise AssertionError("history/Б: нет двух слияний в разных порядках")
        times_b = {commit["sha"]: commit["time"] for commit in out[1]["commits"]}
        if not any(times_b[parent] > times_b[commit["sha"]]
                   for commit in out[1]["commits"]
                   for parent in commit["parents"]):
            raise AssertionError("history/Б: нет коммита с датой раньше родителя")
        if not any(len(parents) == 2
                   and times_b[parents[0]] == times_b[parents[1]]
                   for commit in out[1]["commits"]
                   for parents in [commit["parents"]]):
            raise AssertionError("history/Б: у слияния нет равных дат у родителей")
        if len(out[2]["commits"]) != 60:
            raise AssertionError("history/В: коммитов %d, ждали 60" %
                                 len(out[2]["commits"]))
        merges_c = sum(1 for commit in out[2]["commits"]
                       if len(commit["parents"]) == 2)
        if merges_c != 5:
            raise AssertionError("history/В: слияний %d, ждали 5" % merges_c)

        # Тело для проверок границ: один родитель и известное время.
        # Его харнесс кладёт вплотную к guard-странице.
        hex_pool = [commit["sha"] for commit in out[0]["commits"]]
        bound_body = (
            "tree %s\n"
            "parent %s\n"
            "author a <a> 7 +0000\n"
            "committer b <b> 12345 +0000\n"
            "\n"
            "message\n" % (hex_pool[1], hex_pool[0])).encode("ascii")

        # Ключи hist_seen берутся из настоящих SHA репозиториев.
        pool = [commit["sha"] for commit in out[0]["commits"]]
        pool += [commit["sha"] for commit in out[1]["commits"]]
        body_max = max(commit["size"] for repo in out
                       for commit in repo["commits"])
        return {
            "repos": out,
            "hex_pool": pool,
            "bound": {"body": bound_body, "parent": hex_pool[0],
                      "time": 12345},
            "body_max": body_max,
            "seen": history_seen_vectors(),
            "time_cases": history_time_cases(),
            "parent_cases": history_parent_cases(pool),
            "model_starts": sum(len(repo["starts"]) for repo in out),
        }


def print_history(hist):
    print("")
    print("HISTORY:")
    for repo in hist["repos"]:
        merges = sum(1 for commit in repo["commits"]
                     if len(commit["parents"]) == 2)
        octopus = sum(1 for commit in repo["commits"]
                      if len(commit["parents"]) == 3)
        times = sorted(set(commit["time"] for commit in repo["commits"]))
        print("  репозиторий %s: коммитов %d, слияний %d (octopus %d), "
              "дат %d, idx %d байт, bin %d байт" % (
                  repo["label"], len(repo["commits"]), merges, octopus,
                  len(times), len(repo["idx"]), len(repo["bin"])))
        for start in repo["starts"]:
            print("    старт %-6s %s: коммитов %d, первый %s, последний %s" % (
                start["label"], start["sha"][:12], len(start["seq"]),
                start["seq"][0][:12], start["seq"][-1][:12]))
    print("  модель очереди git совпала с rev-list на %d стартах" %
          hist["model_starts"])
    print("  hist_seen: ключей %d, полная таблица %d, пара с общим гнездом %d" %
          (len(hist["seen"]["shas"]), len(hist["seen"]["full"]),
           len(hist["seen"]["coll"])))
    print("  commit_committer_time: отрицаний %d из %d" % (
        sum(1 for case in hist["time_cases"] if case["expect"] < 0),
        len(hist["time_cases"])))
    print("  commit_next_parent: случаев %d" % len(hist["parent_cases"]))
    print("  тело у guard-страницы: %d байт, родитель %s, время %d" % (
        len(hist["bound"]["body"]), hist["bound"]["parent"][:12],
        hist["bound"]["time"]))


def emit_history(hist, path):
    lines = []
    lines.append("")
    lines.append("; --- HISTORY: родители, время коммитера, обход ---")
    lines.append("%%define HIST_REPOS %d" % len(hist["repos"]))
    lines.append("%%define HIST_SEEN_BITS %d" % hist["seen"]["bits"])
    lines.append("%%define HIST_COLL_BITS %d" % hist["seen"]["coll_bits"])
    lines.append("%%define HIST_TIME_CASES %d" % len(hist["time_cases"]))
    lines.append("%%define HIST_PAR_CASES %d" % len(hist["parent_cases"]))
    lines.append("%%define HIST_BODY_MAX %d" % hist["body_max"])
    lines.append("%%define HIST_BOUND_LEN %d" % len(hist["bound"]["body"]))
    lines.append("%%define HIST_BOUND_TIME %d" % hist["bound"]["time"])
    lines.append("section .rodata align=16")
    lines.append("")

    def add_bytes(label, blob):
        lines.append(label + ":")
        blob = blob if blob else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join(
                "0x%02X" % byte for byte in chunk))

    for repo in hist["repos"]:
        tag = repo["label"].lower()
        add_bytes("hist_%s_idx" % tag, repo["idx"])
        add_bytes("hist_%s_bin" % tag, repo["bin"])
        for index, commit in enumerate(repo["commits"]):
            add_bytes("hist_%s_csha_%d" % (tag, index),
                      commit["sha"].encode("ascii"))
        lines.append("")
        lines.append("hist_%s_parents:" % tag)
        for commit in repo["commits"]:
            for parent in commit["parents"]:
                lines.append("    db " + ", ".join(
                    "0x%02X" % byte
                    for byte in parent.encode("ascii")))
        lines.append("")
        lines.append("align 8")
        lines.append("hist_%s_commits:" % tag)
        position = 0
        for index, commit in enumerate(repo["commits"]):
            lines.append("    dq hist_%s_csha_%d" % (tag, index))
            lines.append("    dq %d" % commit["time"])
            lines.append("    dq %d" % len(commit["parents"]))
            if commit["parents"]:
                lines.append("    dq hist_%s_parents + %d" % (tag, position))
            else:
                lines.append("    dq 0")
            position += 40 * len(commit["parents"])
        lines.append("")
        for index, start in enumerate(repo["starts"]):
            add_bytes("hist_%s_seq_%d" % (tag, index),
                      "".join(start["seq"]).encode("ascii"))
            add_bytes("hist_%s_start_%d" % (tag, index),
                      start["sha"].encode("ascii"))
            lines.append("hist_%s_seqtime_%d:" % (tag, index))
            for when in start["times"]:
                lines.append("    dq %d" % when)
            lines.append("")
        lines.append("align 8")
        lines.append("hist_%s_starts:" % tag)
        for index, start in enumerate(repo["starts"]):
            lines.append("    dq hist_%s_seq_%d" % (tag, index))
            lines.append("    dq hist_%s_seqtime_%d" % (tag, index))
            lines.append("    dq %d" % len(start["seq"]))
            lines.append("    dq hist_%s_start_%d" % (tag, index))
        lines.append("")
        lines.append("; репозиторий %s: %d коммитов, %d стартов" % (
            repo["label"], len(repo["commits"]), len(repo["starts"])))
        lines.append("%%define HIST_%s_COMMITS %d" %
                     (repo["label"], len(repo["commits"])))
        lines.append("%%define HIST_%s_STARTS %d" %
                     (repo["label"], len(repo["starts"])))
        lines.append("")

    seen = hist["seen"]
    for index, sha in enumerate(seen["shas"]):
        add_bytes("hist_seen_sha_%d" % index, sha)
    for index, sha in enumerate(seen["full"]):
        add_bytes("hist_seen_full_%d" % index, sha)
    for index, sha in enumerate(seen["coll"]):
        add_bytes("hist_seen_coll_%d" % index, sha)
    lines.append("")
    lines.append("align 8")
    lines.append("hist_seen_table_shas:")
    for index in range(len(seen["shas"])):
        lines.append("    dq hist_seen_sha_%d" % index)
    lines.append("")
    lines.append("align 8")
    lines.append("hist_seen_full_table:")
    for index in range(len(seen["full"])):
        lines.append("    dq hist_seen_full_%d" % index)
    lines.append("")
    lines.append("align 8")
    lines.append("hist_seen_coll_table:")
    for index in range(len(seen["coll"])):
        lines.append("    dq hist_seen_coll_%d" % index)
    lines.append("")

    for index, case in enumerate(hist["time_cases"]):
        lines.append("; %s" % case["note"])
        add_bytes("hist_time_body_%d" % index, case["body"])
    lines.append("")
    lines.append("align 8")
    lines.append("hist_time_table:")
    for index, case in enumerate(hist["time_cases"]):
        lines.append("    dq hist_time_body_%d" % index)
        lines.append("    dq %d" % len(case["body"]))
        lines.append("    dq %d" % case["expect"])
    lines.append("")

    for index, case in enumerate(hist["parent_cases"]):
        lines.append("; %s" % case["note"])
        add_bytes("hist_par_body_%d" % index, case["body"])
        for par_index, sha in enumerate(case["expect"]):
            add_bytes("hist_par_exp_%d_%d" % (index, par_index),
                      sha.encode("ascii"))
    lines.append("")
    lines.append("align 8")
    for index, case in enumerate(hist["parent_cases"]):
        if not case["expect"]:
            continue
        lines.append("hist_par_exps_%d:" % index)
        for par_index in range(len(case["expect"])):
            lines.append("    dq hist_par_exp_%d_%d" % (index, par_index))
    lines.append("")
    lines.append("align 8")
    lines.append("hist_par_table:")
    for index, case in enumerate(hist["parent_cases"]):
        lines.append("    dq hist_par_body_%d" % index)
        lines.append("    dq %d" % len(case["body"]))
        lines.append("    dq %d" % len(case["expect"]))
        if case["expect"]:
            lines.append("    dq hist_par_exps_%d" % index)
        else:
            lines.append("    dq 0")
    lines.append("")
    add_bytes("hist_bound_body", hist["bound"]["body"])
    add_bytes("hist_bound_parent", hist["bound"]["parent"].encode("ascii"))
    lines.append("")
    lines.append("align 8")
    lines.append("hist_repo_table:")
    for repo in hist["repos"]:
        tag = repo["label"].lower()
        lines.append("    dq hist_%s_idx" % tag)
        lines.append("    dq %d" % len(repo["idx"]))
        lines.append("    dq hist_%s_bin" % tag)
        lines.append("    dq %d" % len(repo["bin"]))
        lines.append("    dq hist_%s_commits" % tag)
        lines.append("    dq %d" % len(repo["commits"]))
        lines.append("    dq hist_%s_starts" % tag)
        lines.append("    dq %d" % len(repo["starts"]))
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))

# --- Срез 11: обёртки для C, часовой пояс, цель тега, сокращённый SHA ---
# Обёртки A.1-A.5 (ref_parse_loose_s, refs_next_packed_s,
# commit_next_parent_s, tag_field_s, ref_short_name_s) новых векторов не
# требуют: харнесс сверяет их с регистровыми функциями на уже существующих
# таблицах REFS, ODB и HISTORY. Здесь строятся данные для новых функций ядра:
#   * ident_time — тела настоящих коммитов git с разными поясами и тела
#     annotated tag с разными tagger-поясами; ожидания — дословный
#     `git log -1 --format='%ct|%cd' --date=raw` и
#     `git for-each-ref --format='%(taggerdate:raw)'`, то есть git 2.53.0
#     сам разбирает пояс. Отрицательные случаи (нет строки, не цифры, нет
#     '>', знак без цифр, переполнение) — по контракту среза: git такие даты
#     считает неразбираемыми (%ct пуст), а наша функция просто отвечает 0;
#   * tag_target — настоящие annotated tag на commit, tree, blob и на другой
#     tag; ожидания — `git for-each-ref --format='%(*objectname)
#     %(*objecttype)'` для каждого тега и `git rev-parse <тег>^{}` для
#     вложенного. Отрицания — рукописные тела (без type, без object, тип не
#     из четырёх имён, object не 40 hex, поля только в сообщении);
#     git 2.53.0 тег без type считает неразбираемым (опыт — build/exp_capi2_git_rules.log);
#   * odb_resolve_deref — то же хранилище make_store.py: цепочка из пяти
#     тегов, тег на tree, тег на blob, тег на отсутствующий объект и тег без
#     type; ожидания — `git rev-parse <тег>^{}` (цель) и `cat-file -t`
#     (тип);
#   * odb_shortest_unique и odb_find_prefix — индекс хранилища ODB IO (25
#     объектов) и синтетический индекс IDXHASH (300 строк), данные не
#     дублируются. Ожидания по хранилищу — `git rev-parse --short <sha>`
#     (длина сокращения: старт 7 при 25 объектах, потом рост до
#     однозначности) и `git rev-parse <префикс>` (код 0 — однозначный,
#     128 «is ambiguous» — два и больше, 128 «unknown revision» — нет);
#     по синтетике — модель того же правила (сверять её с git не на чем:
#     таких объектов в настоящем репозитории нет).
#
# Правило стартовой длины (опыт build/exp_capi2_git_rules.log, git 2.53.0):
# `git rev-parse --short` и `git -c core.abbrev=auto rev-parse --short` дают
# 7 символов при 1, 2, 3, 4, 5, 8, 15, 16, 17, 25, 64, 255, 256, 257, 1024,
# 4095, 4096, 4097, 16384, 65535 и 65536 объектах. Формула git
# (msb(число объектов) + 1 + 3) / 4 при этих числах даёт 1..5, значит в
# `auto` есть нижняя граница 7; выше 7 формула уходит только на 2^28
# объектах — экспериментом это не проверялось (в отчёте так и сказано).

CAPI_IDENT_KEYWORDS = {
    "committer": b"committer",
    "author": b"author",
    "tagger": b"tagger",
}


def _capi_ident_model(body, keyword):
    """Модель ident_time: (ret, секунды, смещение в секундах, флаг пояса).

    Повторяет src/history.asm:ident_time: ключевое слово в начале строки и
    один пробел за ним, разбор до первой пустой строки, секунды — цифры до
    конца строки или до пробела, пояс — знак и цифры (число пояса: часы =
    число / 100, минуты = число % 100), переполнение int64 — отказ.
    """
    limit = (1 << 63) - 1
    pos = 0
    end = len(body)
    while pos < end:
        eol = body.find(b"\n", pos)
        if eol < 0:
            eol = end
        line = body[pos:eol]
        if not line:
            return (0, 0, 0, 0)      # заголовки кончились
        if line.startswith(keyword + b" "):
            rest = line[len(keyword) + 1:]
            gt = rest.find(b">")
            if gt < 0:
                return (0, 0, 0, 0)
            rest = rest[gt + 1:].lstrip(b" ")
            if not rest:
                return (0, 0, 0, 0)
            index = 0
            seconds = 0
            digits = 0
            while index < len(rest) and 0x30 <= rest[index] <= 0x39:
                value = rest[index] - 0x30
                if seconds > (limit - value) // 10:
                    return (0, 0, 0, 0)
                seconds = seconds * 10 + value
                index += 1
                digits += 1
            if not digits:
                return (0, 0, 0, 0)
            offset = 0
            flag = 0
            tail = rest[index:].lstrip(b" ")
            if tail:
                if tail[0:1] not in (b"+", b"-"):
                    return (0, 0, 0, 0)
                sign = -1 if tail[0:1] == b"-" else 1
                index = 1
                value = 0
                digits = 0
                while index < len(tail) and 0x30 <= tail[index] <= 0x39:
                    digit = tail[index] - 0x30
                    if value > (limit - digit) // 10:
                        return (0, 0, 0, 0)
                    value = value * 10 + digit
                    index += 1
                    digits += 1
                if not digits:
                    return (0, 0, 0, 0)
                zone = (value // 100) * 3600 + (value % 100) * 60
                if zone > limit:
                    return (0, 0, 0, 0)
                offset = sign * zone
                flag = 1
            return (1, seconds, offset, flag)
        if eol >= end:
            return (0, 0, 0, 0)
        pos = eol + 1
    return (0, 0, 0, 0)


def _capi_tz_seconds(raw):
    """Смещение из строки git --date=raw («+0545», «+54500») в секундах.

    Всё поле после знака — одно число: часы = число / 100, минуты =
    число % 100 (правило git; опыт: «+054500» -> +545 ч 00 мин).
    """
    if not raw or raw[0:1] not in (b"+", b"-"):
        raise AssertionError("capi: у смещения нет знака: %r" % raw)
    sign = -1 if raw[0:1] == b"-" else 1
    value = int(raw[1:].decode("ascii"))
    return sign * ((value // 100) * 3600 + (value % 100) * 60)


def _capi_tag_model(body):
    """Модель tag_target: (ret, 20 байт цели или None, тип)."""
    names = {b"commit": 1, b"tree": 2, b"blob": 3, b"tag": 4}

    def field(word):
        pos = 0
        end = len(body)
        while pos < end:
            eol = body.find(b"\n", pos)
            if eol < 0:
                eol = end
            line = body[pos:eol]
            if not line:
                return None
            if line.startswith(word + b" "):
                return line[len(word) + 1:]
            if eol >= end:
                return None
            pos = eol + 1
        return None

    obj = field(b"object")
    if obj is None or len(obj) != 40:
        return (0, None, 0)
    if not all(_refs_is_hex(byte) for byte in obj):
        return (0, None, 0)
    kind = field(b"type")
    if kind not in names:
        return (0, None, 0)
    return (1, bytes.fromhex(obj.decode("ascii")), names[kind])


def capi_tag_store_vectors(workdir, env, git_in):
    """Теги настоящего git для tag_target и хранилище для odb_resolve_deref.

    Возвращает: tag-векторы (тела + ожидания for-each-ref/rev-parse),
    хранилище make_store.py (objects.idx/bin), случаи разыменования и тела
    для проверок у guard-страниц.
    """
    tree = git_in("mktree", input=b"").strip().decode("ascii")
    blob = git_in("hash-object", "-w", "--stdin",
                  input=b"tag target blob\n").strip().decode("ascii")
    commit = git_in("commit-tree", tree, "-m", "tag target commit"
                    ).strip().decode("ascii")
    git_in("tag", "-a", "t1", commit, "-m", "tag on commit")
    git_in("tag", "-a", "treetag", tree, "-m", "tag on tree")
    git_in("tag", "-a", "blobtag", blob, "-m", "tag on blob")
    # Вложенный тег и цепочка из пяти: `git tag -a vN v(N-1)`.
    git_in("tag", "-a", "nested", "t1", "-m", "tag on tag")
    previous = "t1"
    for step in range(2, 6):
        git_in("tag", "-a", "v%d" % step, previous, "-m", "chain %d" % step)
        previous = "v%d" % step

    # Тег на отсутствующий объект и тег без type: тела пишем сами, кладём
    # в хранилище тем же hash-object, что и git.
    missing_sha = ("dead" + "beef" * 9)[:40]
    if len(missing_sha) != 40:
        raise AssertionError("capi: отсутствующий SHA не 40 hex")
    # --literally: git отказывается писать объект, не проходящий fsck
    # (тег без type — как раз такой; опыт build/exp_capi2_git_rules.log).
    git_in("hash-object", "-t", "tag", "-w", "--stdin", "--literally", input=(
        "object %s\n"
        "type commit\n"
        "tag missing\n"
        "tagger probe <probe@example.invalid> 1700000000 +0000\n"
        "\n"
        "target is absent\n" % missing_sha).encode("ascii"))
    notype = git_in("hash-object", "-t", "tag", "-w", "--stdin", "--literally",
                    input=(
        "object %s\n"
        "tag notype\n"
        "tagger probe <probe@example.invalid> 1700000000 +0000\n"
        "\n"
        "no type line\n" % commit).encode("ascii")).strip().decode("ascii")

    # Ожидания tag_target: for-each-ref даёт цель и её тип для каждого тега.
    refs = {}
    listing = git_in("for-each-ref", "--format=%(refname) %(objectname) "
                     "%(*objectname) %(*objecttype)", "refs/tags/")
    for line in listing.decode("ascii").strip().split("\n"):
        fields = line.split()
        if len(fields) != 4:
            raise AssertionError("capi: for-each-ref дал %r" % line)
        refs[fields[0].split("/")[-1]] = {
            "tag": fields[1], "target": fields[2], "type": fields[3]}
    kinds = {"commit": 1, "tree": 2, "blob": 3, "tag": 4}
    # ВНИМАНИЕ (опыт): `for-each-ref %(*objectname) %(*objecttype)` разыменовывает
    # тег ПОЛНОСТЬЮ — у вложенного тега и у цепочки он даёт итоговый объект, а
    # не непосредственную цель. Поэтому tag_target сверяется с телом тега
    # (`git cat-file -p <тег>`: строки object и type — это и есть ответ
    # функции), а for-each-ref служит контролем полного разыменования для
    # odb_resolve_deref и совпадает с непосредственной целью там, где тег
    # указывает на не-тег.
    tags = []
    for name in ("t1", "treetag", "blobtag", "nested", "v5"):
        info = refs.get(name)
        if info is None:
            raise AssertionError("capi: for-each-ref не дал тег %s" % name)
        body = git_in("cat-file", "tag", info["tag"])
        model = _capi_tag_model(body)
        if model[0] != 1:
            raise AssertionError("capi: модель не разобрала тег %s" % name)
        header = body.split(b"\n\n", 1)[0].split(b"\n")
        want_sha = None
        want_type = 0
        for line in header:
            if line.startswith(b"object "):
                want_sha = bytes.fromhex(line[7:].decode("ascii"))
            elif line.startswith(b"type "):
                want_type = kinds[line[5:].decode("ascii")]
        if want_sha is None or want_type == 0:
            raise AssertionError("capi: у тега %s нет object/type" % name)
        if model[1] != want_sha or model[2] != want_type:
            raise AssertionError(
                "capi: tag_target %s разошёлся с cat-file -p: %r vs %s %d"
                % (name, model, want_sha.hex(), want_type))
        peeled = bytes.fromhex(info["target"])
        if peeled != want_sha and info["type"] == "tag":
            raise AssertionError(
                "capi: for-each-ref %s разыменовал не до конца" % name)
        if peeled == want_sha and info["type"] != "tag" and want_type != \
                kinds[info["type"]]:
            raise AssertionError(
                "capi: for-each-ref %s: тип цели %s против тела тега %d"
                % (name, info["type"], want_type))
        tags.append({"note": "тег %s на %s (cat-file -p)" %
                            (name, {1: "commit", 2: "tree", 3: "blob",
                                    4: "tag"}[want_type]),
                     "body": body, "sha": want_sha, "type": want_type,
                     "expect": 1})
    # Вложенный тег: `git rev-parse nested^{}` — тот же итоговый commit.
    nested_tip = git_in("rev-parse", "nested^{}").strip().decode("ascii")
    if bytes.fromhex(nested_tip) != bytes.fromhex(commit):
        raise AssertionError("capi: nested^{} не дал commit")
    # Цепочка из пяти: `git rev-parse v5^{}` — тот же commit.
    if git_in("rev-parse", "v5^{}").strip().decode("ascii") != commit:
        raise AssertionError("capi: v5^{} не дал commit цепочки")
    for name, kind in (("treetag", "tree"), ("blobtag", "blob")):
        tip = git_in("rev-parse", "%s^{}" % name).strip().decode("ascii")
        if tip != (tree if kind == "tree" else blob):
            raise AssertionError("capi: %s^{} не дал %s" % (name, kind))

    # Отрицания tag_target: рукописные тела. Ожидание — 0 по контракту;
    # git 2.53.0 такой тег не разбирает (rev-parse ^{} -> 128, rev-list ->
    # «fatal: bad object», fsck --strict -> «object could not be parsed»).
    negatives = [
        ("нет строки type",
         ("object %s\ntag nt\ntagger p <p> 1700000000 +0000\n\nmsg\n"
          % commit).encode("ascii")),
        ("имя типа не из четырёх",
         ("object %s\ntype nonsense\ntag nt\n\nmsg\n" % commit
          ).encode("ascii")),
        ("object из 39 hex",
         ("object %s\ntype commit\ntag nt\n\nmsg\n" % commit[:39]
          ).encode("ascii")),
        ("object из 41 hex",
         ("object %s0\ntype commit\ntag nt\n\nmsg\n" % commit
          ).encode("ascii")),
        ("object не hex",
         ("object %s\ntype commit\ntag nt\n\nmsg\n" % ("z" * 40)
          ).encode("ascii")),
        ("нет строки object",
         ("type commit\ntag nt\n\nmsg\n").encode("ascii")),
        ("type с лишним пробелом",
         ("object %s\ntype commit \ntag nt\n\nmsg\n" % commit
          ).encode("ascii")),
        ("поля только в сообщении",
         ("tag nt\n\nobject %s\ntype commit\n" % commit).encode("ascii")),
        ("пустое тело", b""),
        ("тело коммита, не тега",
         ("tree %s\nauthor a <a> 1 +0000\ncommitter c <c> 1 +0000\n\nmsg\n"
          % tree).encode("ascii")),
    ]
    for note, body in negatives:
        if _capi_tag_model(body)[0] != 0:
            raise AssertionError("capi: модель разобрала отрицание %r" % note)
        tags.append({"note": "отрицание: " + note, "body": body,
                     "sha": b"", "type": 0, "expect": 0})

    # Хранилище: make_store.py кладёт все объекты репозитория, включая теги,
    # тег на отсутствующий объект и тег без type.
    script = os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "..",
        "git-on-cloudflare-native", "tools", "make_store.py")
    store_dir = os.path.join(workdir, "tag-store")
    done = subprocess.run([sys.executable, script, workdir, store_dir],
                          capture_output=True, env=env)
    if done.returncode != 0:
        raise RuntimeError("capi: make_store.py: %s" % (
            done.stderr.decode("utf-8", "replace")[:2000]))
    with open(os.path.join(store_dir, "objects.idx"), "rb") as handle:
        index_data = handle.read()
    with open(os.path.join(store_dir, "objects.bin"), "rb") as handle:
        bin_data = handle.read()
    store_shas = {}
    for line in index_data[:-1].split(b"\n"):
        fields = line.split(b" ")
        if len(fields) != 4:
            raise AssertionError("capi: индекс хранилища тегов: %r" % line)
        store_shas[fields[0].decode("ascii")] = int(fields[1])
    for sha in (commit, tree, blob, refs["nested"]["tag"], notype):
        if sha not in store_shas:
            raise AssertionError("capi: объекта %s нет в хранилище тегов" % sha)
    if store_shas[notype] != 4:
        raise AssertionError("capi: тег без type в хранилище не тип 4")

    # Тег на отсутствующий объект и тег без type ищем по телам: своих имён
    # у них нет, а по типам строк индекса их не отличить от прочих тегов.
    missing_tag = None
    broken_tag = None
    for sha, kind in store_shas.items():
        if kind != 4:
            continue
        body = git_in("cat-file", "tag", sha)
        if b"target is absent" in body:
            missing_tag = sha
        elif b"no type line" in body:
            broken_tag = sha
    if missing_tag is None or broken_tag is None:
        raise AssertionError("capi: особые теги не нашлись в хранилище")

    # Случаи разыменования: SHA, предел шагов, ожидание, тип и цель.
    derefs = [
        {"note": "тег на commit", "sha": refs["t1"]["tag"], "limit": 10,
         "expect": 1, "type": 1, "target": commit},
        {"note": "вложенный тег (tag на tag)", "sha": refs["nested"]["tag"],
         "limit": 10, "expect": 1, "type": 1, "target": commit},
        {"note": "цепочка из 5 тегов", "sha": refs["v5"]["tag"], "limit": 10,
         "expect": 1, "type": 1, "target": commit},
        {"note": "цепочка из 5 тегов при пределе 5",
         "sha": refs["v5"]["tag"], "limit": 5, "expect": 1, "type": 1,
         "target": commit},
        {"note": "тег на tree", "sha": refs["treetag"]["tag"], "limit": 10,
         "expect": 1, "type": 2, "target": tree},
        {"note": "тег на blob", "sha": refs["blobtag"]["tag"], "limit": 10,
         "expect": 1, "type": 3, "target": blob},
        {"note": "предел 2 на цепочке из 5 тегов", "sha": refs["v5"]["tag"],
         "limit": 2, "expect": -2, "type": 0, "target": ""},
        {"note": "предел 0 на теге", "sha": refs["t1"]["tag"], "limit": 0,
         "expect": -2, "type": 0, "target": ""},
        {"note": "тег на отсутствующий объект", "sha": missing_tag,
         "limit": 10, "expect": 0, "type": 0, "target": ""},
        {"note": "тег без type", "sha": broken_tag, "limit": 10,
         "expect": -1, "type": 0, "target": ""},
        {"note": "объекта нет в хранилище", "sha": "0" * 40,
         "limit": 10, "expect": 0, "type": 0, "target": ""},
    ]
    for case in derefs:
        if case["sha"] not in store_shas and case["sha"] != "0" * 40:
            raise AssertionError("capi: SHA случая нет в хранилище: %s"
                                 % case["sha"])
        if case["expect"] == 1 and case["target"] == "":
            raise AssertionError("capi: у случая разыменования нет цели")

    # Тела для guard-страниц: тег на commit и коммит с поясом.
    guard_tag = next(tag for tag in tags if tag["note"].startswith("тег t1"))
    return {
        "tags": tags,
        "store": {"idx": index_data, "bin": bin_data},
        "derefs": derefs,
        "guard_tag": guard_tag,
        "commit": commit,
        "tree": tree,
        "blob": blob,
    }

CAPI_IDENT_GIT_STAMPS = [
    ("пояс +0000", "+0000"),
    ("пояс +0300", "+0300"),
    ("пояс -0530", "-0530"),
    ("пояс +0545 (Непал)", "+0545"),
    ("пояс -1200", "-1200"),
    ("шесть цифр пояса +054500", "+054500"),
    ("шесть цифр пояса +053000", "+053000"),
    ("две цифры пояса +05", "+05"),
    ("часы и минуты по 99: +9999", "+9999"),
    ("минуты 60: +0060", "+0060"),
    ("минус ноль: -0000", "-0000"),
    ("мусор за поясом: +0545x", "+0545x"),
]

CAPI_IDENT_NEGATIVE_BODIES = [
    ("нет строки с ключевым словом",
     "tree %(tree)s\nauthor probe <probe@example.invalid> 1 +0000\n"
     "\ncommitter probe <probe@example.invalid> 1700000000 +0000\n"),
    ("нет '>'",
     "tree %(tree)s\nauthor probe <probe@example.invalid> 1 +0000\n"
     "committer probe 1700000000 +0000\n\nmsg\n"),
    ("секунды не цифрами",
     "tree %(tree)s\nauthor probe <probe@example.invalid> 1 +0000\n"
     "committer probe <probe@example.invalid> 1700000x00 +0000\n\nmsg\n"),
    ("знак пояса без цифр",
     "tree %(tree)s\nauthor probe <probe@example.invalid> 1 +0000\n"
     "committer probe <probe@example.invalid> 1700000000 +\n\nmsg\n"),
    ("секунды переполняют int64",
     "tree %(tree)s\nauthor probe <probe@example.invalid> 1 +0000\n"
     "committer probe <probe@example.invalid> 99999999999999999999 +0000\n"
     "\nmsg\n"),
    ("за '>' пусто",
     "tree %(tree)s\nauthor probe <probe@example.invalid> 1 +0000\n"
     "committer probe <probe@example.invalid>\n\nmsg\n"),
    ("пояс без знака",
     "tree %(tree)s\nauthor probe <probe@example.invalid> 1 +0000\n"
     "committer probe <probe@example.invalid> 1700000000 0300\n\nmsg\n"),
    ("только пробелы за '>'",
     "tree %(tree)s\nauthor probe <probe@example.invalid> 1 +0000\n"
     "committer probe <probe@example.invalid>   \n\nmsg\n"),
    ("пустое тело", ""),
]


def capi_ident_vectors(workdir, env, git_in, tree):
    """Тела коммитов и тегов git с известными секундами и поясом.

    Ожидания git-случаев — `git log -1 --format='%ct|%cd' --date=raw` и
    `git for-each-ref --format='%(taggerdate:raw)'`; модель ident_time
    обязана дать те же секунды, смещение и флаг 1. Случай «пояса нет» git
    считает неразбираемым (%ct пуст) — ожидание берётся из контракта
    (флаг 0); отрицания тоже по контракту (RAX = 0).
    """
    cases = []

    def add_ident(note, body, keyword, expect_ret, seconds, offset, flag):
        model = _capi_ident_model(body, keyword)
        want = (expect_ret, seconds, offset, flag)
        if model != want:
            raise AssertionError(
                "capi: ident_time на %r: модель %r, ждали %r"
                % (note, model, want))
        cases.append({"note": note, "body": body, "keyword": keyword,
                      "expect": expect_ret, "seconds": seconds,
                      "offset": offset, "flag": flag})

    def make_commit(author_stamp, committer_stamp):
        body = ("tree %s\n"
                "author probe <probe@example.invalid> %s\n"
                "committer probe <probe@example.invalid> %s\n"
                "\n"
                "ident probe\n" % (tree, author_stamp, committer_stamp)
                ).encode("ascii")
        return body, git_in("hash-object", "-t", "commit", "-w", "--stdin",
                            "--literally", input=body).strip().decode("ascii")

    for note, stamp in CAPI_IDENT_GIT_STAMPS:
        body, sha = make_commit("1700000000 +0000", "1700000000 " + stamp)
        raw = git_in("log", "-1", "--format=%ct|%cd", "--date=raw", sha
                     ).decode("ascii").strip()
        fields = raw.split("|")
        if len(fields) != 2 or not fields[0] or not fields[1]:
            raise AssertionError("capi: git не разобрал дату %r (%r)"
                                 % (stamp, raw))
        seconds = int(fields[0])
        offset = _capi_tz_seconds(fields[1].split()[1].encode("ascii"))
        add_ident("committer: " + note, body, b"committer", 1, seconds,
                  offset, 1)

    # Ключевое слово author: своё время и свой пояс, от committer отличные.
    body, sha = make_commit("1700000001 +0300", "1700000000 -0530")
    raw = git_in("log", "-1", "--format=%at|%ad", "--date=raw", sha
                 ).decode("ascii").strip()
    fields = raw.split("|")
    if len(fields) != 2 or not fields[0] or not fields[1]:
        raise AssertionError("capi: git не разобрал дату автора: %r" % raw)
    add_ident("author: пояс +0300", body, b"author", 1, int(fields[0]),
              _capi_tz_seconds(fields[1].split()[1].encode("ascii")), 1)
    # Та же строка, а ключевое слово чужое: строки нет.
    add_ident("author не найден по слову tagger", body, b"tagger", 0, 0, 0, 0)

    # tagger: по тегу на каждый пояс, ожидание — for-each-ref taggerdate:raw.
    for note, stamp in CAPI_IDENT_GIT_STAMPS[:5]:
        name = "tagger" + stamp.replace("+", "p").replace("-", "m")
        git_in("tag", "-a", name, sha, "-m", "tagger " + note,
               when="1700000000 " + stamp)
        out = git_in("for-each-ref", "--format=%(taggerdate:raw)",
                     "refs/tags/" + name).decode("ascii").strip()
        fields = out.split()
        if len(fields) != 2:
            raise AssertionError("capi: for-each-ref taggerdate: %r" % out)
        tag_sha = git_in("rev-parse", "refs/tags/" + name
                         ).strip().decode("ascii")
        tag_body = git_in("cat-file", "tag", tag_sha)
        add_ident("tagger: " + note, tag_body, b"tagger", 1,
                  int(fields[0]), _capi_tz_seconds(fields[1].encode("ascii")),
                  1)

    # Контракт: строка без пояса разбирается, флаг 0 (git такую дату
    # коммита считает неразбираемой — %ct пуст, см. build/exp_capi2_git_rules.log).
    body, sha = make_commit("1700000000 +0000", "1700000000")
    if git_in("log", "-1", "--format=%ct|%cd", "--date=raw", sha
              ).decode("ascii").strip() != "|":
        raise AssertionError("capi: git разобрал дату без пояса")
    add_ident("контракт: пояса нет (git: %ct пуст)", body, b"committer", 1,
              1700000000, 0, 0)
    # Пробелы за секундами до конца строки: разбор кончается, пояса нет.
    body, sha = make_commit("1700000000 +0000", "1700000002   ")
    if git_in("log", "-1", "--format=%ct|%cd", "--date=raw", sha
              ).decode("ascii").strip() != "|":
        raise AssertionError("capi: git разобрал дату с пробелами за секундами")
    add_ident("контракт: пробелы за секундами (git: %ct пуст)", body,
              b"committer", 1, 1700000002, 0, 0)

    # Отрицания: по контракту RAX = 0, результат обнулён.
    for note, template in CAPI_IDENT_NEGATIVE_BODIES:
        text = template % {"tree": tree}
        add_ident("отрицание: " + note, text.encode("ascii"), b"committer",
                  0, 0, 0, 0)

    guard = next(case for case in cases
                 if case["note"] == "committer: пояс +0545 (Непал)")
    return {"cases": cases, "guard": guard}


def _capi_prefix_model(rows, prefix):
    """Модель odb_find_prefix: 0, 1 или 2 совпадения по РАЗНЫМ объектам."""
    low = prefix.lower()
    matched = set(row.lower() for row in rows if row.lower().startswith(low))
    return min(len(matched), 2)


def _capi_abbrev_model(rows, query):
    """Модель odb_shortest_unique: старт git, рост до LCP + 1, не больше 40."""
    low = [row.lower() for row in rows]
    target = query.lower()
    if target not in low:
        return 0
    longest = 0
    for row in low:
        if row == target:
            continue
        common = 0
        while common < 40 and row[common] == target[common]:
            common += 1
        longest = max(longest, common)
    start = (len(rows).bit_length() - 1 + 1 + 3) // 4
    return min(max(start, 7, longest + 1), 40)


def _capi_sorted_abbrev_model(keys, query):
    """Модель odb_shortest_prefix (срез 14): двоичный поиск по
    сортированному набору и LCP с соседями. В отсортированном наборе
    наибольший общий префикс достигается на соседе, поэтому правило то же,
    что у odb_shortest_unique, но перебираются только два соседа."""
    if not keys:
        return (-1, 0)
    if query not in keys:
        return (0, 0)
    position = keys.index(query)
    longest = 0
    for neighbour in (position - 1, position + 1):
        if not 0 <= neighbour < len(keys):
            continue
        other = keys[neighbour]
        common = 0
        while common < 20 and other[common] == query[common]:
            common += 1
        if common == 20:
            lcp = 40
        else:
            lcp = common * 2 + (1 if (other[common] >> 4)
                                == (query[common] >> 4) else 0)
        longest = max(longest, lcp)
    start = max((len(keys).bit_length() + 3) // 4, 7)
    return (1, min(40, max(start, longest + 1)))


def _capi_index_rows(data):
    """40 hex всех строк индекса; неверная строка — AssertionError."""
    rows = []
    pos = 0
    while pos < len(data):
        parsed = _idx_parse_line(data, pos)
        if parsed is None:
            raise AssertionError("capi: неверная строка индекса в модели")
        rows.append(parsed[0])
        pos = parsed[4]
    return rows


def capi_prefix_vectors(odbio, idxhash):
    """Случаи odb_shortest_unique и odb_find_prefix на двух индексах."""
    store_rows = _capi_index_rows(odbio["store"]["idx"])
    if sorted(store_rows) != sorted(item["sha"] for item in odbio["abbrev"]):
        raise AssertionError("capi: строки индекса хранилища и git разошлись")
    # Хранилище: длина от git, модель обязана дать то же число.
    unique = []
    for item in odbio["abbrev"]:
        model = _capi_abbrev_model(store_rows, item["sha"])
        if model != item["length"]:
            raise AssertionError(
                "capi: длина сокращения %s: модель %d, git %d"
                % (item["sha"], model, item["length"]))
        unique.append({"sha": item["sha"], "length": item["length"]})
    # Синтетика: модель того же правила (git-репозитория с такими объектами нет).
    synth_rows = _capi_index_rows(idxhash["synth"]["data"])
    if len(synth_rows) != idxhash["synth"]["rows"]:
        raise AssertionError("capi: синтетика разобрана не целиком")
    a_prefix = idxhash["synth"]["a"]["prefix"]
    b_prefixes = set(idxhash["synth"]["b"]["prefixes"])
    # Повторы A — точные копии первой строки кластера: строк с общим первые
    # 16 hex 32, а РАЗНЫХ объектов в кластере 16 (это и есть a.rows).
    a_rows = sorted(set(row for row in synth_rows if row.startswith(a_prefix)))
    b_rows = [row for row in synth_rows
              if row[:8] in b_prefixes and not row.startswith(a_prefix)]
    other_rows = [row for row in synth_rows
                  if not row.startswith(a_prefix) and row[:8] not in b_prefixes]
    if (len(a_rows), len(b_rows), len(other_rows)) != (
            idxhash["synth"]["a"]["rows"], idxhash["synth"]["b"]["rows"],
            idxhash["synth"]["unique"]):
        raise AssertionError(
            "capi: кластеры синтетики разобраны не так: A %d, B %d, свои %d"
            % (len(a_rows), len(b_rows), len(other_rows)))
    synth_cases = []
    for label, rows in (("кластер A", a_rows[:2] + a_rows[5:6]),
                        ("повтор кластера A", a_rows[:1]),
                        ("кластер B", b_rows[:2]),
                        ("своя строка", other_rows[:2])):
        for row in rows:
            length = _capi_abbrev_model(synth_rows, row)
            if length == 0:
                raise AssertionError("capi: модель не нашла строку %s" % row)
            synth_cases.append({"note": "синтетика: " + label, "sha": row,
                                "length": length, "expect": 1})
    # Повтор строки A — тот же объект: длина та же, что у оригинала.
    duplicate = {"note": "синтетика: повтор той же строки",
                 "sha": a_rows[0], "length": _capi_abbrev_model(synth_rows,
                                                               a_rows[0]),
                 "expect": 1}
    synth_cases.append(duplicate)
    absent = "%016x%s" % (0xDEAD0000, "0" * 24)
    if absent in synth_rows:
        raise AssertionError("capi: отсутствующий SHA есть в синтетике")
    synth_cases.append({"note": "синтетика: объекта нет", "sha": absent,
                        "length": 0, "expect": 0})
    # Якоря модели: у кластера A — 17 (16 общих hex и +1), у пары B — 9
    # (8 общих hex и +1). У «своих» строк длина зависит от соседей по
    # первым hex и берётся из модели; 7 как стартовая длина проверяется на
    # хранилище (там её даёт git).
    a_lengths = sorted(case["length"] for case in synth_cases
                       if case["note"] == "синтетика: кластер A")
    b_lengths = sorted(case["length"] for case in synth_cases
                       if case["note"] == "синтетика: кластер B")
    if a_lengths[0] != 17 or a_lengths[-1] > 19:
        raise AssertionError("capi: длины кластера A %r, ждали 17..19"
                             % a_lengths)
    if b_lengths[0] != 9:
        raise AssertionError("capi: длины кластера B %r, ждали от 9"
                             % b_lengths)

    # odb_find_prefix: хранилище — ответ git на каждый префикс.
    prefixes = []
    for item in odbio["prefixes"]:
        model = _capi_prefix_model(store_rows, item["prefix"])
        if model != item["count"]:
            raise AssertionError(
                "capi: префикс %s: модель %d, git %d"
                % (item["prefix"], model, item["count"]))
        prefixes.append({"note": "хранилище: git rev-parse %s"
                                 % item["prefix"],
                         "prefix": item["prefix"], "length": item["length"],
                         "count": item["count"],
                         "sha": item["sha"] if model == 1 else ""})
    for item in odbio["absent"][:2]:
        text = item.decode("ascii")
        prefix = text[:8]
        model = _capi_prefix_model(store_rows, prefix)
        if model != 0:
            raise AssertionError("capi: отсутствующий префикс %s нашёлся"
                                 % prefix)
        prefixes.append({"note": "хранилище: префикс отсутствующего SHA",
                         "prefix": prefix, "length": 8, "count": 0,
                         "sha": ""})
    # Синтетика: префиксы кластеров и своих строк — модель правила.
    synth_prefixes = []
    for label, prefix in (
            ("кластер A: 4 hex", a_rows[0][:4]),
            ("кластер A: 16 hex", a_rows[0][:16]),
            ("кластер A: 17 hex", a_rows[0][:17]),
            ("пара B: 8 hex", b_rows[0][:8]),
            ("пара B: 9 hex", b_rows[0][:9]),
            ("своя строка: 7 hex", other_rows[0][:7]),
            ("своя строка: 40 hex", other_rows[0])):
        count = _capi_prefix_model(synth_rows, prefix)
        if count == 0:
            raise AssertionError("capi: модель не нашла префикс %s" % prefix)
        matched = sorted(set(row for row in synth_rows
                             if row.lower().startswith(prefix.lower())))
        if count == 1 and len(matched) != 1:
            raise AssertionError("capi: у префикса %s не один объект" % prefix)
        synth_prefixes.append({
            "note": "синтетика: " + label, "prefix": prefix,
            "length": len(prefix), "count": count,
            "sha": matched[0] if count == 1 else ""})
    # --- odb_shortest_prefix (срез 14): отсортированное представление ---
    # Два свидетеля на каждую длину: правило модели и ожидание git (для
    # хранилища) либо прежняя capi-модель (для синтетики). Расхождение —
    # остановка генерации: значит новая функция считает не то.
    sorted_store_keys = sorted(bytes.fromhex(row) for row in store_rows)
    sorted_synth_keys = sorted(bytes.fromhex(row) for row in synth_rows)
    sorted_store_cases = []
    for case in unique:
        expect = _capi_sorted_abbrev_model(sorted_store_keys,
                                           bytes.fromhex(case["sha"]))
        if expect != (1, case["length"]):
            raise AssertionError(
                "capi: sorted-модель хранилища %s дала %r, git дал %d"
                % (case["sha"], expect, case["length"]))
        sorted_store_cases.append(case)
    sorted_synth_cases = []
    for case in synth_cases:
        expect = _capi_sorted_abbrev_model(sorted_synth_keys,
                                           bytes.fromhex(case["sha"]))
        if expect != (case["expect"], case["length"]):
            raise AssertionError(
                "capi: sorted-модель синтетики %s дала %r, capi-модель %r"
                % (case["sha"], expect,
                   (case["expect"], case["length"])))
        sorted_synth_cases.append(case)

    counts = {case["count"] for case in synth_prefixes}
    if counts != {1, 2}:
        raise AssertionError("capi: префиксы синтетики дают %r" % sorted(counts))
    return {"store_unique": unique, "synth_unique": synth_cases,
            "store_prefix": prefixes, "synth_prefix": synth_prefixes,
            "store_rows": store_rows,
            "sorted_store": {"keys": sorted_store_keys,
                             "cases": sorted_store_cases},
            "sorted_synth": {"keys": sorted_synth_keys,
                             "cases": sorted_synth_cases}}


def capi_edge_index(odbio):
    """Индекс из трёх строк для границ odb_idx_line_chk.

    Первая строка несёт предельные десятичные поля: 2^64-1 в 20 цифр — на
    ней срабатывает сверка «значение равно (2^64-1)/10» и разряд «5».
    Последняя строка идёт БЕЗ перевода строки: разбор обязан принять конец
    данных за конец строки. Строки берутся из настоящего индекса хранилища
    (ODB IO), поэтому SHA настоящие, а ожидания длины и префикса — правило
    среза (старт 7 при трёх объектах) плюс проверка генератора.
    """
    rows = []
    for line in odbio["store"]["idx"][:-1].split(b"\n"):
        sha = line.split(b" ")[0].decode("ascii")
        if sha not in rows:
            rows.append(sha)
    chosen = []
    for sha in rows:
        if all(sha[:7] != other[:7] for other in chosen):
            chosen.append(sha)
        if len(chosen) == 3:
            break
    if len(chosen) != 3:
        raise AssertionError("capi: не нашлось трёх SHA с разными 7 hex")
    max_dec = (1 << 64) - 1
    text = ("%s 3 %d %d\n"
            "%s 3 0 1\n"
            "%s 3 1 1") % (chosen[0], max_dec, max_dec, chosen[1], chosen[2])
    data = text.encode("ascii")
    model_rows = _capi_index_rows(data)
    if model_rows != chosen:
        raise AssertionError("capi: строки граничного индекса разобраны не так")
    lengths = [_capi_abbrev_model(model_rows, sha) for sha in chosen]
    if lengths != [7, 7, 7]:
        raise AssertionError("capi: длины граничного индекса %r" % lengths)
    prefix = chosen[0][:12]
    if _capi_prefix_model(model_rows, prefix) != 1:
        raise AssertionError("capi: префикс граничного индекса не однозначен")
    return {"data": data, "shas": chosen, "length": 7,
            "prefix": prefix}


CALENDAR_CASES = [
    {"seconds": 0, "offset": 0, "flag": 1, "format": 0,
     "text": b"Thu Jan 1 00:00:00 1970 +0000", "note": "эпоха"},
    {"seconds": 1, "offset": 0, "flag": 1, "format": 0,
     "text": b"Thu Jan 1 00:00:01 1970 +0000", "note": "секунда после эпохи"},
    {"seconds": 1709164800, "offset": 0, "flag": 1, "format": 0,
     "text": b"Thu Feb 29 00:00:00 2024 +0000", "note": "високосный 2024"},
    {"seconds": 951782400, "offset": 0, "flag": 1, "format": 0,
     "text": b"Tue Feb 29 00:00:00 2000 +0000", "note": "високосный 2000"},
    {"seconds": 1699999500, "offset": 10800, "flag": 1, "format": 0,
     "text": b"Wed Nov 15 01:05:00 2023 +0300", "note": "пояс +0300"},
    {"seconds": 1699999500, "offset": -19800, "flag": 1, "format": 0,
     "text": b"Tue Nov 14 16:35:00 2023 -0530", "note": "пояс -0530"},
    {"seconds": 1699999500, "offset": 20700, "flag": 1, "format": 0,
     "text": b"Wed Nov 15 03:50:00 2023 +0545", "note": "пояс +0545"},
    {"seconds": 1699999500, "offset": -43200, "flag": 1, "format": 0,
     "text": b"Tue Nov 14 10:05:00 2023 -1200", "note": "пояс -1200"},
    {"seconds": 2147483647, "offset": 0, "flag": 1, "format": 0,
     "text": b"Tue Jan 19 03:14:07 2038 +0000", "note": "предел int32"},
    {"seconds": 4102444800, "offset": 0, "flag": 1, "format": 0,
     "text": b"Fri Jan 1 00:00:00 2100 +0000", "note": "2100 не високосный"},
    {"seconds": 1672876800, "offset": 0, "flag": 1, "format": 0,
     "text": b"Thu Jan 5 00:00:00 2023 +0000", "note": "однозначный день"},
    {"seconds": 253402300799, "offset": 0, "flag": 1, "format": 0,
     "text": b"Fri Dec 31 23:59:59 9999 +0000", "note": "предел года"},
    {"seconds": 1700000000, "offset": 0, "flag": 0, "format": 0,
     "text": b"Tue Nov 14 22:13:20 2023 +0000", "note": "без пояса"},
    {"seconds": 1699999500, "offset": 10800, "flag": 1, "format": 1,
     "text": b"2023-11-15", "note": "вид 1: дата"},
    {"seconds": 0, "offset": 0, "flag": 1, "format": 1,
     "text": b"1970-01-01", "note": "вид 1: эпоха"},
    {"seconds": 253402300799, "offset": 0, "flag": 1, "format": 1,
     "text": b"9999-12-31", "note": "вид 1: предел года"},
    {"seconds": 1699999500, "offset": 10800, "flag": 1, "format": 2,
     "text": b"+0300", "note": "вид 2: +0300"},
    {"seconds": 1699999500, "offset": -19800, "flag": 1, "format": 2,
     "text": b"-0530", "note": "вид 2: -0530"},
    {"seconds": 1699999500, "offset": 0, "flag": 0, "format": 2,
     "text": b"+0000", "note": "вид 2: пояса нет"},
    {"seconds": 0, "offset": -300, "flag": 1, "format": 2,
     "text": b"-0005", "note": "вид 2: только минуты"},
]

CAND_KEYS = [
    "0000000000000000000000000000000000000000",
    "aaaa000000000000000000000000000000000001",
    "aaaa000000000000000000000000000000000002",
    "aaaa000000000000000000000000000000000003",
    "aaaa000000000000000000000000000000000005",
    "aaab000000000000000000000000000000000004",
]

CAND_CASES = [
    {"prefix": "aaaa", "cap": 8, "count": 4,
     "cands": CAND_KEYS[1:5], "note": "4 объекта с префиксом aaaa"},
    {"prefix": "aaab", "cap": 8, "count": 1,
     "cands": [CAND_KEYS[5]], "note": "один объект с префиксом aaab"},
    {"prefix": "aaaa0", "cap": 8, "count": 4,
     "cands": CAND_KEYS[1:5], "note": "нечётная длина префикса (5 hex)"},
    {"prefix": "0000", "cap": 8, "count": 1,
     "cands": [CAND_KEYS[0]], "note": "первый ключ набора"},
    {"prefix": "aaaa", "cap": 2, "count": 4,
     "cands": CAND_KEYS[1:3], "note": "вместимость 2: счёт тот же, записаны двое"},
    {"prefix": CAND_KEYS[5], "cap": 8, "count": 1,
     "cands": [CAND_KEYS[5]], "note": "полные 40 hex — один объект"},
    {"prefix": "cccc", "cap": 8, "count": 0,
     "cands": [], "note": "префикса нет в наборе"},
]


RFP_LINES = [
    ("1111111111111111111111111111111111111111", "refs/heads/aaa"),
    ("2222222222222222222222222222222222222222", "refs/heads/mmm"),
    ("3333333333333333333333333333333333333333", "refs/heads/zzz"),
    ("4444444444444444444444444444444444444444", "refs/tags/t1"),
    (None, "^5555555555555555555555555555555555555555"),
    ("6666666666666666666666666666666666666666", "refs/tags/t2"),
]

NL = chr(10)
RFP_TEXT = (b"# pack-refs with: peeled fully-peeled sorted" + NL.encode() + b"".join(((sha + " " + name).encode() + NL.encode()) if sha is not None else (name.encode() + NL.encode()) for sha, name in RFP_LINES))

RFP_SHARP_NAME = "refs/heads/a"
RFP_SHARP_SHA = "7777777777777777777777777777777777777777"
RFP_SHARP_TEXT = (b"# pack-refs with: peeled fully-peeled sorted" + NL.encode()
                  + b"^" + b"5555555555555555555555555555555555555555" + NL.encode()
                  + RFP_SHARP_SHA.encode() + b" " + RFP_SHARP_NAME.encode() + NL.encode())

RFP_CASES = [
    {"name": "refs/heads/aaa", "expect": 1, "note": "первая запись"},
    {"name": "refs/heads/mmm", "expect": 1, "note": "средняя запись"},
    {"name": "refs/heads/zzz", "expect": 1, "note": "третья запись"},
    {"name": "refs/tags/t1", "expect": 1,
     "note": "перед строкой разыменования '^'"},
    {"name": "refs/tags/t2", "expect": 1, "note": "последняя запись"},
    {"name": "refs/heads/aa", "expect": 0, "note": "раньше первой"},
    {"name": "refs/heads/l", "expect": 0, "note": "между записями"},
    {"name": "refs/tags/zz", "expect": 0, "note": "после последней"},
    {"name": "refs/tags/t2-extra-long-name", "expect": 0,
     "note": "имя длиннее записи"},
]


def capi_vectors(odbio, idxhash):
    """Срез 11: ident_time, tag_target, разыменование и сокращения SHA."""
    script = os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "..",
        "git-on-cloudflare-native", "tools", "make_store.py")
    if not os.path.exists(script):
        raise RuntimeError(
            "capi-векторы: не найден %s (нужно соседнее дерево "
            "git-on-cloudflare-native)" % script)
    env = os.environ.copy()
    env.update(OBJMODEL_IDENTITY)
    with tempfile.TemporaryDirectory(prefix="capi-slice-") as workdir:
        env["HOME"] = workdir

        def git_in(*args, input=None, when=None):
            used = dict(env)
            if when is not None:
                used["GIT_AUTHOR_DATE"] = when
                used["GIT_COMMITTER_DATE"] = when
            done = _odb_run(workdir, used, args, input)
            if done.returncode != 0:
                raise RuntimeError("git %s: %s" % (
                    " ".join(args),
                    done.stderr.decode("utf-8", "replace")[:2000]))
            return done.stdout

        git_in("init", "-q")
        tree = git_in("mktree", input=b"").strip().decode("ascii")
        ident = capi_ident_vectors(workdir, env, git_in, tree)
        tags = capi_tag_store_vectors(workdir, env, git_in)
        prefixes = capi_prefix_vectors(odbio, idxhash)
        edge = capi_edge_index(odbio)
        body_max = max(len(case["body"]) for case in ident["cases"])
        body_max = max(body_max, max(len(case["body"]) for case in tags["tags"]))
        return {
            "ident": ident,
            "calendar": {"cases": CALENDAR_CASES},
            "candidates": {"keys": CAND_KEYS, "cases": CAND_CASES},
            "packed_find": {"text": RFP_TEXT, "cases": RFP_CASES,
                            "lines": RFP_LINES},
            "tags": tags,
            "prefix": prefixes,
            "edge": edge,
            "body_max": body_max,
            "store_bits": 6,
        }


def print_capi(capi):
    ident = capi["ident"]["cases"]
    tags = capi["tags"]["tags"]
    derefs = capi["tags"]["derefs"]
    prefix = capi["prefix"]
    print("")
    print("CAPI:")
    print("  ident_time: случаев %d (положительных %d, отрицаний %d), "
          "тело до %d байт" % (
              len(ident),
              sum(1 for case in ident if case["expect"] == 1),
              sum(1 for case in ident if case["expect"] == 0),
              capi["body_max"]))
    print("  tag_target: тегов %d (настоящих %d), отрицаний %d" % (
        len(tags), sum(1 for tag in tags if tag["expect"] == 1),
        sum(1 for tag in tags if tag["expect"] == 0)))
    print("  odb_resolve_deref: хранилище %d байт idx, %d байт bin, случаев %d"
          % (len(capi["tags"]["store"]["idx"]),
             len(capi["tags"]["store"]["bin"]), len(derefs)))
    print("  odb_shortest_unique: хранилище %d объектов (git rev-parse --short),"
          " синтетика %d случаев (длины %s)" % (
              len(prefix["store_unique"]), len(prefix["synth_unique"]),
              ", ".join(str(length) for length in sorted(set(
                  case["length"] for case in prefix["synth_unique"]
                  if case["expect"] == 1)))))
    print("  odb_find_prefix: хранилище %d префиксов (git rev-parse), "
          "синтетика %d" % (len(prefix["store_prefix"]),
                            len(prefix["synth_prefix"])))


def emit_capi(capi, path):
    lines = []
    lines.append("")
    lines.append("; --- CAPI (срез 11): обёртки, пояс, цель тега, префиксы ---")
    lines.append("%%define CAPI_IDENT_COUNT %d" % len(capi["ident"]["cases"]))
    lines.append("%%define CAPI_CAL_COUNT %d" % len(capi["calendar"]["cases"]))
    lines.append("%define CAPI_CAL_CAP 128")
    lines.append("%%define CAPI_CAND_KEY_COUNT %d" % len(CAND_KEYS))
    lines.append("%%define CAPI_CAND_COUNT %d" % len(CAND_CASES))
    lines.append("%define CAPI_CAND_CAP 8")
    lines.append("%%define CAPI_RFP_COUNT %d" % len(RFP_CASES))
    lines.append("%%define CAPI_RFP_TEXT_LEN %d" % len(RFP_TEXT))
    lines.append("%%define CAPI_RFP_SHARP_LEN %d" % len(RFP_SHARP_TEXT))
    lines.append("%%define CAPI_RFP_SHARP_NAME_LEN %d" % len(RFP_SHARP_NAME))
    lines.append("%%define CAPI_TAG_COUNT %d" % len(capi["tags"]["tags"]))
    lines.append("%%define CAPI_TAG_BODY_MAX %d" % capi["body_max"])
    lines.append("%%define CAPI_DEREF_STORE_IDX_LEN %d"
                 % len(capi["tags"]["store"]["idx"]))
    lines.append("%%define CAPI_DEREF_STORE_BIN_LEN %d"
                 % len(capi["tags"]["store"]["bin"]))
    lines.append("%%define CAPI_DEREF_COUNT %d" % len(capi["tags"]["derefs"]))
    lines.append("%%define CAPI_DEREF_BITS %d" % capi["store_bits"])
    lines.append("%%define CAPI_ABBREV_COUNT %d"
                 % len(capi["prefix"]["store_unique"]))
    lines.append("%%define CAPI_SYNTH_UNIQUE_COUNT %d"
                 % len(capi["prefix"]["synth_unique"]))
    lines.append("%%define CAPI_STORE_PREFIX_COUNT %d"
                 % len(capi["prefix"]["store_prefix"]))
    lines.append("%%define CAPI_SYNTH_PREFIX_COUNT %d"
                 % len(capi["prefix"]["synth_prefix"]))
    guard = capi["ident"]["guard"]
    tag_guard = capi["tags"]["guard_tag"]
    chain = next(index for index, case in enumerate(capi["tags"]["derefs"])
                 if case["note"] == "цепочка из 5 тегов")
    full_prefix = next(index for index, case in
                       enumerate(capi["prefix"]["store_prefix"])
                       if case["length"] == 12 and case["count"] == 1)
    store_objects = capi["tags"]["store"]["idx"].count(b"\n")
    lines.append("%%define CAPI_TAG_GUARD_LEN %d" % len(tag_guard["body"]))
    lines.append("%%define CAPI_TAG_GUARD_TYPE %d" % tag_guard["type"])
    lines.append("%%define CAPI_DEREF_OBJECTS %d" % store_objects)
    lines.append("%%define CAPI_DEREF_CHAIN_CASE %d" % chain)
    lines.append("%%define CAPI_STORE_PREFIX_FULL %d" % full_prefix)
    lines.append("%%define CAPI_IDENT_GUARD_LEN %d" % len(guard["body"]))
    lines.append("%%define CAPI_IDENT_GUARD_SEC %d" % guard["seconds"])
    lines.append("%%define CAPI_IDENT_GUARD_OFF %d" % guard["offset"])
    lines.append("%%define CAPI_IDENT_GUARD_FLAG %d" % guard["flag"])
    edge = capi["edge"]
    lines.append("%%define CAPI_EDGE_IDX_LEN %d" % len(edge["data"]))
    lines.append("%%define CAPI_EDGE_LEN %d" % edge["length"])
    lines.append("section .rodata align=16")
    lines.append("")

    def add_bytes(label, blob):
        lines.append(label + ":")
        blob = blob if blob else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join(
                "0x%02X" % byte for byte in chunk))

    # --- ident_time ---
    for index, case in enumerate(capi["ident"]["cases"]):
        lines.append("; %s" % case["note"])
        add_bytes("capi_ident_body_%d" % index, case["body"])
    add_bytes("capi_ident_kw_committer", b"committer")
    add_bytes("capi_ident_kw_author", b"author")
    add_bytes("capi_ident_kw_tagger", b"tagger")
    add_bytes("capi_ident_guard_body", guard["body"])
    lines.append("")
    lines.append("align 8")
    lines.append("capi_ident_table:")
    for index, case in enumerate(capi["ident"]["cases"]):
        keyword = case["keyword"].decode("ascii")
        lines.append("    dq capi_ident_body_%d" % index)
        lines.append("    dq %d" % len(case["body"]))
        lines.append("    dq capi_ident_kw_%s" % keyword)
        lines.append("    dq %d" % len(case["keyword"]))
        lines.append("    dq %d" % case["expect"])
        lines.append("    dq %d" % case["seconds"])
        lines.append("    dq %d" % case["offset"])
        lines.append("    dq %d" % case["flag"])
    lines.append("")

    # --- refs_find_packed (срез 18) ---
    add_bytes("capi_rfp_text", RFP_TEXT)
    add_bytes("capi_rfp_sharp_text", RFP_SHARP_TEXT)
    add_bytes("capi_rfp_sharp_name", RFP_SHARP_NAME.encode("ascii"))
    add_bytes("capi_rfp_sharp_hex", RFP_SHARP_SHA.encode("ascii"))
    fills = {}
    for sha, name in RFP_LINES:
        if sha is not None:
            fills[name] = sha
    for index, case in enumerate(RFP_CASES):
        add_bytes("capi_rfp_name_%d" % index, case["name"].encode("ascii"))
        if case["expect"] == 1:
            add_bytes("capi_rfp_hex_%d" % index,
                      fills[case["name"]].encode("ascii"))
            add_bytes("capi_rfp_got_%d" % index, case["name"].encode("ascii"))
    lines.append("")
    lines.append("align 8")
    lines.append("capi_rfp_table:")
    for index, case in enumerate(RFP_CASES):
        lines.append("    dq capi_rfp_name_%d" % index)
        lines.append("    dq %d" % len(case["name"]))
        lines.append("    dq %d" % case["expect"])
        if case["expect"] == 1:
            lines.append("    dq capi_rfp_hex_%d" % index)
            lines.append("    dq capi_rfp_got_%d" % index)
            lines.append("    dq %d" % len(case["name"]))
        else:
            lines.append("    dq 0")
            lines.append("    dq 0")
            lines.append("    dq 0")
    lines.append("")

    # --- odb_prefix_candidates (срез 16) ---
    keys_blob = b"".join(bytes.fromhex(key) for key in CAND_KEYS)
    add_bytes("capi_cand_keys", keys_blob)
    dup_blob = b"".join(bytes.fromhex(key) for key in
                        (CAND_KEYS[1], CAND_KEYS[1], CAND_KEYS[2]))
    add_bytes("capi_cand_dup_keys", dup_blob)
    for index, case in enumerate(CAND_CASES):
        add_bytes("capi_cand_pref_%d" % index, case["prefix"].encode("ascii"))
        if case["cands"]:
            add_bytes("capi_cand_exp_%d" % index,
                      b"".join(bytes.fromhex(sha) for sha in case["cands"]))
    lines.append("")
    lines.append("align 8")
    lines.append("capi_cand_table:")
    for index, case in enumerate(CAND_CASES):
        lines.append("    dq capi_cand_pref_%d" % index)
        lines.append("    dq %d" % len(case["prefix"]))
        lines.append("    dq %d" % case["cap"])
        lines.append("    dq %d" % case["count"])
        if case["cands"]:
            lines.append("    dq capi_cand_exp_%d" % index)
        else:
            lines.append("    dq 0")
        lines.append("    dq %d" % len(case["cands"]))
    lines.append("")

    # --- ident_calendar (срез 15) ---
    for index, case in enumerate(capi["calendar"]["cases"]):
        add_bytes("capi_cal_text_%d" % index, case["text"])
    lines.append("")
    lines.append("align 8")
    lines.append("capi_cal_table:")
    for index, case in enumerate(capi["calendar"]["cases"]):
        lines.append("    dq %d" % case["seconds"])
        lines.append("    dq %d" % case["offset"])
        lines.append("    dq %d" % case["flag"])
        lines.append("    dq %d" % case["format"])
        lines.append("    dq capi_cal_text_%d" % index)
        lines.append("    dq %d" % len(case["text"]))
    lines.append("")

    # --- tag_target ---
    for index, case in enumerate(capi["tags"]["tags"]):
        lines.append("; %s" % case["note"])
        add_bytes("capi_tag_body_%d" % index, case["body"])
        if case["expect"] == 1:
            add_bytes("capi_tag_sha_%d" % index, case["sha"])
    add_bytes("capi_tag_guard_body", tag_guard["body"])
    add_bytes("capi_tag_guard_sha", tag_guard["sha"])
    lines.append("")
    lines.append("align 8")
    lines.append("capi_tag_table:")
    for index, case in enumerate(capi["tags"]["tags"]):
        lines.append("    dq capi_tag_body_%d" % index)
        lines.append("    dq %d" % len(case["body"]))
        if case["expect"] == 1:
            lines.append("    dq capi_tag_sha_%d" % index)
        else:
            lines.append("    dq 0")
        lines.append("    dq %d" % case["type"])
        lines.append("    dq %d" % case["expect"])
    lines.append("")

    # --- odb_resolve_deref: хранилище тегов ---
    add_bytes("capi_deref_idx", capi["tags"]["store"]["idx"])
    add_bytes("capi_deref_bin", capi["tags"]["store"]["bin"])
    for index, case in enumerate(capi["tags"]["derefs"]):
        lines.append("; %s" % case["note"])
        add_bytes("capi_deref_sha_%d" % index, case["sha"].encode("ascii"))
        if case["expect"] == 1:
            add_bytes("capi_deref_exp_%d" % index,
                      bytes.fromhex(case["target"]))
    lines.append("")
    lines.append("align 8")
    lines.append("capi_deref_table:")
    for index, case in enumerate(capi["tags"]["derefs"]):
        lines.append("    dq capi_deref_sha_%d" % index)
        lines.append("    dq %d" % case["limit"])
        lines.append("    dq %d" % case["expect"])
        lines.append("    dq %d" % case["type"])
        if case["expect"] == 1:
            lines.append("    dq capi_deref_exp_%d" % index)
        else:
            lines.append("    dq 0")
    lines.append("")

    # --- odb_shortest_unique: хранилище и синтетика ---
    for index, case in enumerate(capi["prefix"]["store_unique"]):
        add_bytes("capi_abbrev_sha_%d" % index, case["sha"].encode("ascii"))
    lines.append("")
    lines.append("align 8")
    lines.append("capi_abbrev_table:")
    for index, case in enumerate(capi["prefix"]["store_unique"]):
        lines.append("    dq capi_abbrev_sha_%d" % index)
        lines.append("    dq %d" % case["length"])
    lines.append("")
    for index, case in enumerate(capi["prefix"]["synth_unique"]):
        lines.append("; %s" % case["note"])
        add_bytes("capi_synth_sha_%d" % index, case["sha"].encode("ascii"))
    lines.append("")
    lines.append("align 8")
    lines.append("capi_synth_unique_table:")
    for index, case in enumerate(capi["prefix"]["synth_unique"]):
        lines.append("    dq capi_synth_sha_%d" % index)
        lines.append("    dq %d" % case["length"])
        lines.append("    dq %d" % case["expect"])
    lines.append("")

    # --- odb_find_prefix: хранилище и синтетика ---
    for index, case in enumerate(capi["prefix"]["store_prefix"]):
        lines.append("; %s" % case["note"])
        add_bytes("capi_store_pfx_%d" % index, case["prefix"].encode("ascii"))
        if case["count"] == 1:
            add_bytes("capi_store_pfx_sha_%d" % index,
                      bytes.fromhex(case["sha"]))
    lines.append("")
    lines.append("align 8")
    lines.append("capi_store_prefix_table:")
    for index, case in enumerate(capi["prefix"]["store_prefix"]):
        lines.append("    dq capi_store_pfx_%d" % index)
        lines.append("    dq %d" % case["length"])
        lines.append("    dq %d" % case["count"])
        if case["count"] == 1:
            lines.append("    dq capi_store_pfx_sha_%d" % index)
        else:
            lines.append("    dq 0")
    lines.append("")
    for index, case in enumerate(capi["prefix"]["synth_prefix"]):
        lines.append("; %s" % case["note"])
        add_bytes("capi_synth_pfx_%d" % index, case["prefix"].encode("ascii"))
        if case["count"] == 1:
            add_bytes("capi_synth_pfx_sha_%d" % index,
                      bytes.fromhex(case["sha"]))
    lines.append("")
    lines.append("align 8")
    lines.append("capi_synth_prefix_table:")
    for index, case in enumerate(capi["prefix"]["synth_prefix"]):
        lines.append("    dq capi_synth_pfx_%d" % index)
        lines.append("    dq %d" % case["length"])
        lines.append("    dq %d" % case["count"])
        if case["count"] == 1:
            lines.append("    dq capi_synth_pfx_sha_%d" % index)
        else:
            lines.append("    dq 0")
    lines.append("")

    # --- границы разбора строки индекса: 2^64-1 и строка без '\n' ---
    add_bytes("capi_edge_idx", capi["edge"]["data"])
    add_bytes("capi_edge_sha", capi["edge"]["shas"][2].encode("ascii"))
    add_bytes("capi_edge_pfx", capi["edge"]["prefix"].encode("ascii"))
    add_bytes("capi_edge_pfx_sha", bytes.fromhex(capi["edge"]["shas"][0]))

    # --- odb_shortest_prefix (срез 14): ключи по 20 байт и таблица длин ---
    sorted_store = capi["prefix"]["sorted_store"]
    sorted_synth = capi["prefix"]["sorted_synth"]
    lines.append("%%define CAPI_SORTED_STORE_COUNT %d"
                 % len(sorted_store["cases"]))
    lines.append("%%define CAPI_SORTED_SYNTH_COUNT %d"
                 % len(sorted_synth["cases"]))
    lines.append("%%define CAPI_SORTED_STORE_KEYS %d"
                 % len(sorted_store["keys"]))
    lines.append("%%define CAPI_SORTED_SYNTH_KEYS %d"
                 % len(sorted_synth["keys"]))
    add_bytes("capi_sorted_store_keys", b"".join(sorted_store["keys"]))
    add_bytes("capi_sorted_synth_keys", b"".join(sorted_synth["keys"]))
    for index, case in enumerate(sorted_store["cases"]):
        add_bytes("capi_sorted_store_hex_%d" % index,
                  case["sha"].encode("ascii"))
    for index, case in enumerate(sorted_synth["cases"]):
        add_bytes("capi_sorted_synth_hex_%d" % index,
                  case["sha"].encode("ascii"))
    # Повтор одного SHA в наборе: сосед совпадает целиком — префикс 40 hex
    # (в настоящем индексе такого не бывает; случай нужен, чтобы покрыть
    # ветку полного совпадения и потолок длины).
    first_key = sorted_store["keys"][0]
    add_bytes("capi_sorted_dup_keys", first_key + first_key)
    add_bytes("capi_sorted_dup_hex", first_key.hex().encode("ascii"))
    lines.append("align 8")
    lines.append("capi_sorted_store_table:")
    for index, case in enumerate(sorted_store["cases"]):
        lines.append("    dq capi_sorted_store_hex_%d" % index)
        lines.append("    dq 1")
        lines.append("    dq %d" % case["length"])
    lines.append("")
    lines.append("align 8")
    lines.append("capi_sorted_synth_table:")
    for index, case in enumerate(sorted_synth["cases"]):
        lines.append("    dq capi_sorted_synth_hex_%d" % index)
        lines.append("    dq %d" % case["expect"])
        lines.append("    dq %d" % case["length"])

    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


# --- Срез 9: хеш-таблица строк objects.idx и обёртки ядра для C ---
# Таблица — 8 байт на гнездо: смещение начала строки в байтах от начала
# индекса (0 — первая строка) или -1. Гнездо — первые 8 байт SHA как
# big-endian, младшие n бит; коллизии — линейное пробирование; сверка ключа —
# полное сравнение 40 байт. Модель ниже повторяет контракт (src/idxhash.asm)
# и даёт ожидания: число вставленных строк, содержимое таблицы и ответ
# поиска. Поиск идёт к строке прямо по смещению, а перед разбором проверяет,
# что смещение в данных и это начало строки (0 или байт перед ним '\n').
# Ожидания сверяются с настоящим objects.idx make_store.py, поэтому модель —
# второй свидетель, а не источник истины: харнесс сравнивает
# odb_idx_hash_find с odb_idx_find на тех же данных.

IDXHASH_STORE_BITS = 6      # 64 гнезда на 25 строк хранилища (загрузка 0.39)
IDXHASH_SYNTH_BITS = 9      # 512 гнёзд на 300 строк синтетики
IDXHASH_SMALL_BITS = 4      # 16 гнёзд — заведомо меньше числа строк
IDXHASH_SYNTH_ROWS = 300    # строк в синтетическом индексе
# Раскладка синтетики — два кластера коллизий, а не один на все строки:
#   * кластер A — 16 разных строк с одинаковыми первыми 16 hex (истинно одно
#     гнездо: ключи различаются только хвостом SHA). В него же попадают
#     отрицательные запросы, обязанные пройти весь кластер до пустого гнезда;
#   * кластер B — 12 строк с РАЗНЫМИ первыми 16 hex, но общими младшими
#     9 битами первого 8-байтового числа: коллизия возникает из-за маски
#     таблицы, а не из-за общего префикса. Внутри пары строк B совпадают
#     первые 8 hex (4 старших байта), поэтому укорачивание сверки ключа
#     40 -> 8 байт обязано дать F и на B, а не только на A;
#   * повторы кластера A — точные копии строк A, в таблицу не вставляются;
#   * остальные строки — по разным свободным гнёздам 256..511, вне гнёзд
#     A (21..36) и B (165..176): каждая лежит в своём гнезде без пробирования.
IDXHASH_SYNTH_A_ROWS = 16       # кластер A: один первые 16 hex
IDXHASH_SYNTH_B_ROWS = 12       # кластер B: младшие 9 бит гнезда общие
IDXHASH_SYNTH_DUPLICATES = 16   # точные повторы первой строки кластера A
IDXHASH_SYNTH_A_FIRST16 = 0x9E3779B97F4A7C15  # гнездо A = 21
IDXHASH_SYNTH_B_LOW = 0x4A5     # низкие 12 бит B; гнездо B = 165 (9 бит)
IDXHASH_SYNTH_B_PREFIXES = (    # первые 8 hex (4 байта) пар кластера B
    "b0d1e2f3", "c1d2e3f4", "d2e3f4a5", "e3f4a5b6", "f4a5b6c7", "a5b6c7d8")


def _idx_parse_line(data, start):
    """Модель odb_idx_parse_line: (sha_hex, тип, смещение, размер, далее) | None.

    Строка «<sha40> <тип> <смещение> <размер>»: ровно по одному пробелу,
    десятичные поля до 2^64-1, тип 1..4, после размера конец данных или '\\n'.
    """
    end = len(data)
    if end - start < 41:
        return None
    sha = data[start:start + 40]
    if not all(_refs_is_hex(byte) for byte in sha):
        return None
    pos = start + 40
    if data[pos] != 0x20:
        return None
    pos += 1
    fields = []
    for field in range(3):
        value = 0
        digits = 0
        while pos < end and 0x30 <= data[pos] <= 0x39:
            digit = data[pos] - 0x30
            if value > ((1 << 64) - 1 - digit) // 10:
                return None
            value = value * 10 + digit
            pos += 1
            digits += 1
        if digits == 0:
            return None
        if field < 2:
            if pos >= end or data[pos] != 0x20:
                return None
            pos += 1
        fields.append(value)
    kind, offset, size = fields
    if not 1 <= kind <= 4:
        return None
    if pos < end:
        if data[pos] != 0x0A:
            return None
        pos += 1
    return (sha.decode("ascii"), kind, offset, size, pos)


def _idx_slot(sha_hex, mask):
    """Гнездо строки: младшие n бит первых 8 байт SHA (big-endian)."""
    return int(sha_hex[:16], 16) & mask


def _idx_hash_build(data, bits):
    """Модель odb_idx_hash_build: (код, вставлено, таблица, строки).

    код: "ok" (все строки вставлены), "bad" (неверная строка, -1) или
    "small" (вставка не нашла гнезда, -2). В таблицу пишется смещение
    начала строки в байтах от начала данных (0 — первая строка) или -1.
    Строки — (sha, тип, смещение, размер) в порядке файла.
    """
    capacity = 1 << bits
    mask = capacity - 1
    table = [-1] * capacity
    rows = []
    inserted = 0
    pos = 0
    while pos < len(data):
        start = pos
        parsed = _idx_parse_line(data, pos)
        if parsed is None:
            return ("bad", inserted, table, rows)
        sha_hex, kind, offset, size, pos = parsed
        rows.append((sha_hex, kind, offset, size))
        slot = _idx_slot(sha_hex, mask)
        for _probe in range(capacity):
            holder = table[slot]
            if holder == -1:
                table[slot] = start            # смещение начала строки
                inserted += 1
                break
            stored = _idx_parse_line(data, holder)
            if stored is None:
                raise AssertionError(
                    "idxhash: гнездо %d указывает не на строку: %d"
                    % (slot, holder))
            if stored[0] == sha_hex:
                break                       # повтор: остаётся первая строка
            slot = (slot + 1) & mask
        else:
            return ("small", inserted, table, rows)
    return ("ok", inserted, table, rows)


def _idx_hash_find(data, table, bits, query):
    """Модель odb_idx_hash_find: (1, тип, смещение, размер) / (0,) / (-1,)."""
    capacity = 1 << bits
    mask = capacity - 1
    home = _idx_slot(query, mask)
    for probe in range(capacity):
        slot = (home + probe) & mask
        start = table[slot]
        if start == -1:
            return (0,)
        if start >= len(data):
            return (-1,)
        if start != 0 and data[start - 1] != 0x0A:
            return (-1,)
        parsed = _idx_parse_line(data, start)
        if parsed is None:
            return (-1,)
        if parsed[0] == query:
            return (1, parsed[1], parsed[2], parsed[3])
    return (0,)


def _idx_linear_find(data, query):
    """Модель odb_idx_find: (1, тип, смещение, размер) / (0,) / (-1,).

    Линейный проход по строкам индекса: первая неразбираемая строка
    прекращает поиск (-1), совпадение 40 hex даёт поля своей строки, конец
    данных — «объекта нет» (0). Нужна только для выборки линейной сверки:
    ожидание берётся из модели, а не из ответа ядра.
    """
    pos = 0
    while pos < len(data):
        parsed = _idx_parse_line(data, pos)
        if parsed is None:
            return (-1,)
        sha_hex, kind, offset, size, next_pos = parsed
        if sha_hex == query:
            return (1, kind, offset, size)
        pos = next_pos
    return (0,)


def idxhash_synth_index():
    """Синтетический индекс: 300 строк, два кластера коллизий, повторы A.

    Раскладка детерминирована, случайности нет:
      * строки 0..15 — кластер A: 16 разных SHA с одинаковыми первыми
        16 hex (одно гнездо, ключи различаются только хвостом SHA);
      * строки 16..27 — кластер B: 12 строк с разными первыми 16 hex, но
        одинаковыми младшими 9 битами первого 8-байтового числа; внутри
        каждой пары первые 8 hex (4 старших байта) совпадают, поэтому
        сверка ключа короче 40 байт ломается и на B;
      * строки 28..43 — точные повторы первой строки A: при сборке в
        таблицу попадает она, остальные пропускаются;
      * строки 44..299 — 256 строк по разным свободным гнёздам 256..511:
        гнёзда A (21..36) и B (165..176) не пересекаются с ними, поэтому
        каждая такая строка лежит в своём гнезде без пробирования.

    Возвращает dict: rows — строки индекса, a/b/duplicates/unique — номера
    строк и параметры раскладки для проверок.
    """
    mask = (1 << IDXHASH_SYNTH_BITS) - 1
    if (IDXHASH_SYNTH_A_FIRST16 & mask) == (IDXHASH_SYNTH_B_LOW & mask):
        raise AssertionError("idxhash: гнёзда кластеров A и B совпали")
    rows = []
    a_shas = []
    for index in range(IDXHASH_SYNTH_A_ROWS):
        tail = hashlib.sha1(
            ("idxhash-a-%d" % index).encode("ascii"), usedforsecurity=False).hexdigest()
        sha_hex = "%016x%s" % (IDXHASH_SYNTH_A_FIRST16, tail[:24])
        if len(sha_hex) != 40:
            raise AssertionError("idxhash: не 40 hex: %r" % sha_hex)
        a_shas.append(sha_hex)
        rows.append((sha_hex, index % 4 + 1, 1000 + index * 3 + 1, index + 1))
    if len(set(a_shas)) != IDXHASH_SYNTH_A_ROWS:
        raise AssertionError("idxhash: в кластере A повторяются полные SHA")
    b_first16 = []
    for index in range(IDXHASH_SYNTH_B_ROWS):
        pair = index // 2
        rank = index % 2
        prefix = int(IDXHASH_SYNTH_B_PREFIXES[pair], 16)
        mid = pair * 0x10000 + (rank + 1) * 0x08000    # 5 hex, 20 бит
        first16 = (prefix << 32) | (mid << 12) | IDXHASH_SYNTH_B_LOW
        if first16 >= (1 << 64):
            raise AssertionError("idxhash: первое число B не влезло в 8 байт")
        if (first16 & mask) != (IDXHASH_SYNTH_B_LOW & mask):
            raise AssertionError("idxhash: гнездо B не совпало с маской")
        tail = hashlib.sha1(
            ("idxhash-b-%d" % index).encode("ascii"), usedforsecurity=False).hexdigest()
        sha_hex = "%016x%s" % (first16, tail[:24])
        if len(sha_hex) != 40:
            raise AssertionError("idxhash: не 40 hex: %r" % sha_hex)
        b_first16.append(first16)
        row = IDXHASH_SYNTH_A_ROWS + index
        rows.append((sha_hex, row % 4 + 1, 1000 + row * 3 + 1, row + 1))
    if len(set(b_first16)) != IDXHASH_SYNTH_B_ROWS:
        raise AssertionError("idxhash: у кластера B повторяются первые 16 hex")
    first_duplicate = IDXHASH_SYNTH_A_ROWS + IDXHASH_SYNTH_B_ROWS
    # Повторы — копии ПЕРВОЙ строки кластера A: в таблицу попадает она,
    # остальные пропускаются. Так повтор проверяет пропуск на первом же
    # гнезде кластера, а глубину пробирования A проверяют строки A1..A15.
    duplicate_origin = []
    for index in range(IDXHASH_SYNTH_DUPLICATES):
        row = first_duplicate + index
        origin = 0
        duplicate_origin.append(origin)
        rows.append((a_shas[origin], row % 4 + 1, 1000 + row * 3 + 1, row + 1))
    first_unique = first_duplicate + IDXHASH_SYNTH_DUPLICATES
    unique_slots = list(range(256, 1 << IDXHASH_SYNTH_BITS))
    if len(unique_slots) != IDXHASH_SYNTH_ROWS - first_unique:
        raise AssertionError(
            "idxhash: свободных гнёзд %d, строк вне кластеров и повторов %d"
            % (len(unique_slots), IDXHASH_SYNTH_ROWS - first_unique))
    for index, slot in enumerate(unique_slots):
        row = first_unique + index
        high = 0x5EED00000000 + index * 0x9E3779
        first16 = (high << 9) | slot
        if (first16 & mask) != slot:
            raise AssertionError("idxhash: гнездо уникальной строки не то")
        tail = hashlib.sha1(
            ("idxhash-u-%d" % index).encode("ascii"), usedforsecurity=False).hexdigest()
        sha_hex = "%016x%s" % (first16, tail[:24])
        if len(sha_hex) != 40:
            raise AssertionError("idxhash: не 40 hex: %r" % sha_hex)
        rows.append((sha_hex, row % 4 + 1, 1000 + row * 3 + 1, row + 1))
    if len(rows) != IDXHASH_SYNTH_ROWS:
        raise AssertionError(
            "idxhash: в синтетике %d строк, ждали %d"
            % (len(rows), IDXHASH_SYNTH_ROWS))
    return {
        "rows": rows,
        "a": {
            "rows": list(range(IDXHASH_SYNTH_A_ROWS)),
            "first16": IDXHASH_SYNTH_A_FIRST16,
            "slot": IDXHASH_SYNTH_A_FIRST16 & mask,
        },
        "b": {
            "rows": list(range(IDXHASH_SYNTH_A_ROWS, first_duplicate)),
            "first16": b_first16,
            "slot": IDXHASH_SYNTH_B_LOW & mask,
        },
        "duplicates": {
            "rows": list(range(first_duplicate, first_unique)),
            "origin": duplicate_origin,
            "count": IDXHASH_SYNTH_DUPLICATES,
        },
        "unique": {
            "rows": list(range(first_unique, IDXHASH_SYNTH_ROWS)),
            "slots": unique_slots,
        },
    }


def idxhash_vectors(odbio):
    """Таблица гнёзд по индексу хранилища и по синтетическому индексу.

    Хранилище — настоящий objects.idx из odbio_vectors (25 строк
    make_store.py): на нём проверяются числа, содержимое таблицы и поиск
    каждого объекта. Синтетический индекс — 300 строк с двумя кластерами
    коллизий (A: общий первые 16 hex; B: разные первые 16 hex при общих
    младших 9 битах), повторами A, строками по разным свободным гнёздам и
    битой строкой посередине; на нём же — заведомо малая таблица (-2).
    """
    store_idx = odbio["store"]["idx"]
    store_code, store_inserted, store_table, store_rows = _idx_hash_build(
        store_idx, IDXHASH_STORE_BITS)
    if store_code != "ok":
        raise AssertionError("idxhash: индекс хранилища не собрался: %s"
                             % store_code)
    if store_inserted != len(store_rows):
        raise AssertionError(
            "idxhash: в индексе хранилища повторы SHA (%d строк, %d вставок)"
            % (len(store_rows), store_inserted))
    store_mask = (1 << IDXHASH_STORE_BITS) - 1
    if not any(store_table.count(-1) < len(store_table) for _ in (0,)):
        raise AssertionError("idxhash: таблица хранилища пуста")

    # Синтетический индекс: два кластера коллизий, повторы A, битая строка.
    synth = idxhash_synth_index()
    synth_rows = synth["rows"]
    a_rows = synth["a"]["rows"]
    b_rows = synth["b"]["rows"]
    duplicate_rows = synth["duplicates"]["rows"]
    unique_rows = synth["unique"]["rows"]
    synth_lines = [("%s %d %d %d\n" % row).encode("ascii")
                   for row in synth_rows]
    synth_idx = b"".join(synth_lines)
    row_offsets = []
    line_offset = 0
    for line in synth_lines:
        row_offsets.append(line_offset)
        line_offset += len(line)
    # Префикс синтетики из одних строк кластера A. Его используют
    # отрицательные запросы, которые обязаны пройти весь кластер A до пустого
    # гнезда: хвост индекса (284 строки) на ответ не влияет, а линейная сверка
    # по нему — лишние 852 вызова odb_idx_parse_line за прогон (гейт покрытия
    # двух горячих функций обязан уложиться в 900 с). Ответ модели на префиксе
    # тот же: кластер A целиком в префиксе, за ним гнездо пустое.
    synth_a_prefix = synth_idx[:row_offsets[len(a_rows)]]
    middle = len(synth_lines) // 2
    synth_bad = b"".join(synth_lines[:middle] + [b"zzz broken line\n"]
                         + synth_lines[middle:])
    synth_code, synth_inserted, synth_table, synth_checked = _idx_hash_build(
        synth_idx, IDXHASH_SYNTH_BITS)
    if synth_code != "ok":
        raise AssertionError("idxhash: синтетический индекс: %s" % synth_code)
    if synth_checked != synth_rows:
        raise AssertionError(
            "idxhash: синтетика разобрана не целиком: %d строк из %d"
            % (len(synth_checked), len(synth_rows)))
    synth_mask = (1 << IDXHASH_SYNTH_BITS) - 1
    a_slot = synth["a"]["slot"]
    b_slot = synth["b"]["slot"]
    duplicates = len(duplicate_rows)

    # Кластер A: 16 разных SHA с одним первыми 16 hex (ключи различаются
    # только хвостом), все — в одном гнезде.
    a_prefixes = set(synth_rows[index][0][:16] for index in a_rows)
    if a_prefixes != {"%016x" % synth["a"]["first16"]}:
        raise AssertionError("idxhash: у кластера A не один первые 16 hex")
    if len(set(synth_rows[index][0] for index in a_rows)) != len(a_rows):
        raise AssertionError("idxhash: в кластере A повторяются полные SHA")
    if set(_idx_slot(synth_rows[index][0], synth_mask)
           for index in a_rows) != {a_slot}:
        raise AssertionError("idxhash: кластер A не в одном гнезде")

    # Кластер B: первые 16 hex у всех разные, младшие 9 бит — общие.
    b_prefixes = [synth_rows[index][0][:16] for index in b_rows]
    if len(set(b_prefixes)) != len(b_rows):
        raise AssertionError("idxhash: у кластера B повторяются первые 16 hex")
    if set(_idx_slot(synth_rows[index][0], synth_mask)
           for index in b_rows) != {b_slot}:
        raise AssertionError("idxhash: кластер B не в одном гнезде")
    if a_slot == b_slot:
        raise AssertionError("idxhash: кластеры A и B в одном гнезде")
    b_pairs = {}
    for prefix in b_prefixes:
        b_pairs.setdefault(prefix[:8], 0)       # первые 8 hex = 4 байта
        b_pairs[prefix[:8]] += 1
    if sorted(b_pairs.values()) != [2] * (len(b_rows) // 2):
        raise AssertionError(
            "idxhash: строки B не разбиты на пары общих первых 8 hex")

    # Повторы A: точные копии первой строки A, идут после оригинала и в
    # таблицу не вставляются (счётчик duplicates — 16).
    if duplicates != IDXHASH_SYNTH_DUPLICATES:
        raise AssertionError("idxhash: повторов %d, ждали %d"
                             % (duplicates, IDXHASH_SYNTH_DUPLICATES))
    first_a_sha = synth_rows[a_rows[0]][0]
    if set(synth_rows[index][0] for index in duplicate_rows) != {first_a_sha}:
        raise AssertionError("idxhash: повторы A — не копии первой строки A")
    for row_index, origin in zip(duplicate_rows,
                                 synth["duplicates"]["origin"]):
        if synth_rows[row_index][0] != synth_rows[a_rows[origin]][0]:
            raise AssertionError("idxhash: повтор не равен строке A")
        if row_index <= a_rows[origin]:
            raise AssertionError("idxhash: повтор A идёт раньше оригинала")
    if synth_inserted != len(synth_rows) - duplicates:
        raise AssertionError(
            "idxhash: вставлено %d строк из %d при %d повторах"
            % (synth_inserted, len(synth_rows), duplicates))
    if synth_table.count(-1) != len(synth_table) - synth_inserted:
        raise AssertionError("idxhash: в таблице синтетики лишние записи")

    # Таблица — гнездо за гнездом: A, B и уникальные строки лежат в своих
    # гнёздах; за кластерами гнездо пустое (отрицательный запрос дойдёт до
    # него); ни одно смещение повтора в таблицу не попало.
    for position, row_index in enumerate(a_rows):
        if synth_table[a_slot + position] != row_offsets[row_index]:
            raise AssertionError("idxhash: гнездо A %d не на строке" % position)
    for position, row_index in enumerate(b_rows):
        if synth_table[b_slot + position] != row_offsets[row_index]:
            raise AssertionError("idxhash: гнездо B %d не на строке" % position)
    if synth_table[a_slot + len(a_rows)] != -1:
        raise AssertionError(
            "idxhash: за кластером A не пусто — нет полного прохода")
    if synth_table[b_slot + len(b_rows)] != -1:
        raise AssertionError("idxhash: за кластером B не пусто")
    for index, row_index in enumerate(unique_rows):
        slot = synth["unique"]["slots"][index]
        if synth_table[slot] != row_offsets[row_index]:
            raise AssertionError("idxhash: уникальная строка не в своём гнезде")
    duplicate_offsets = set(row_offsets[index] for index in duplicate_rows)
    if duplicate_offsets & set(synth_table):
        raise AssertionError("idxhash: повтор A вставлен в таблицу")

    # Битая строка посередине: сборка обязана ответить -1.
    bad_code = _idx_hash_build(synth_bad, IDXHASH_SYNTH_BITS)[0]
    if bad_code != "bad":
        raise AssertionError("idxhash: битая строка не отвергнута: %s"
                             % bad_code)
    # Заведомо малая таблица: строк больше, чем гнёзд.
    small_code = _idx_hash_build(synth_idx, IDXHASH_SMALL_BITS)[0]
    if small_code != "small":
        raise AssertionError("idxhash: малая таблица не отвергнута: %s"
                             % small_code)
    if (1 << IDXHASH_SMALL_BITS) >= len(synth_rows):
        raise AssertionError("idxhash: малая таблица не меньше числа строк")

    # Индекс с испорченной первой строкой и запрос в чужое гнездо: таблица
    # построена по чистому индексу, а данные — по испорченному, поэтому строка
    # из таблицы не разбирается и поиск обязан ответить -1.
    broken_eol = store_idx.find(b"\n")
    if broken_eol < 0:
        raise AssertionError("idxhash: в индексе хранилища одна строка")
    store_broken0 = b"zzz broken line\n" + store_idx[broken_eol + 1:]
    slot_row0 = _idx_slot(store_rows[0][0], store_mask)
    # Запрос с тем же гнездом, но другим ключом: меняем старшую hex-цифру
    # (младшие биты первых 8 байт остаются, гнездо то же).
    lead = "f" if store_rows[0][0][0] != "f" else "0"
    mismatch = lead + store_rows[0][0][1:]
    if _idx_slot(mismatch, store_mask) != slot_row0:
        raise AssertionError("idxhash: запрос не попал в гнездо строки 0")
    if _idx_parse_line(b"zzz broken line\n", 0) is not None:
        raise AssertionError("idxhash: битая строка разбирается моделью")
    if (mismatch + " ") .encode("ascii") in store_idx:
        raise AssertionError("idxhash: запрос-обманка есть в индексе")
    if store_broken0 == store_idx:
        raise AssertionError("idxhash: испорченный индекс совпал с чистым")

    # --- find: каждый объект хранилища, отсутствующие, чужая таблица ---
    finds = []

    def add_find(data, table_kind, bits, query, expect, fields=None,
                 note=""):
        finds.append({
            "data": data,
            "table": table_kind,
            "bits": bits,
            "query": query,
            "expect": expect,
            "type": fields[0] if fields else 0,
            "offset": fields[1] if fields else 0,
            "size": fields[2] if fields else 0,
            "note": note,
        })

    for row in store_rows:
        answer = _idx_hash_find(store_idx, store_table, IDXHASH_STORE_BITS,
                                row[0])
        if answer[0] != 1:
            raise AssertionError("idxhash: модель не нашла строку %r" %
                                 row[0])
        add_find(store_idx, 0, IDXHASH_STORE_BITS, row[0], 1, answer[1:],
                 "строка хранилища")
    store_known = set(row[0] for row in store_rows)
    absent_store = []
    for row in store_rows[:2]:
        for digit in "0123456789abcdef":
            trial = digit + row[0][1:]
            if trial not in store_known:
                absent_store.append(trial)
                break
        else:
            raise AssertionError("idxhash: не нашлось отсутствующего SHA")
    if len(set(absent_store)) != 2:
        raise AssertionError("idxhash: отсутствующие SHA не различаются")
    for query in absent_store:
        answer = _idx_hash_find(store_idx, store_table, IDXHASH_STORE_BITS,
                                query)
        if answer[0] != 0:
            raise AssertionError("idxhash: модель нашла отсутствующий %r"
                                 % query)
        add_find(store_idx, 0, IDXHASH_STORE_BITS, query, 0, None,
                 "отсутствующий объект")

    # --- синтетика: все 300 строк (с повторами), три отсутствующих ---
    # Имя проверки (note) различает кластеры: по нему tools/fail_map.py
    # печатает, какая запись A или B провалилась в негативном контроле.
    a_row_set = set(a_rows)
    b_row_set = set(b_rows)
    duplicate_row_set = set(duplicate_rows)
    for row_index, row in enumerate(synth_rows):
        if row_index in a_row_set:
            note = "строка синтетики: кластер A"
        elif row_index in b_row_set:
            note = "строка синтетики: кластер B"
        elif row_index in duplicate_row_set:
            note = "строка синтетики: повтор кластера A"
        else:
            note = "строка синтетики"
        answer = _idx_hash_find(synth_idx, synth_table, IDXHASH_SYNTH_BITS,
                                row[0])
        if answer[0] != 1:
            raise AssertionError("idxhash: модель не нашла синтетику %r"
                                 % row[0])
        add_find(synth_idx, 1, IDXHASH_SYNTH_BITS, row[0], 1, answer[1:],
                 note)
    for index in range(3):
        tail = hashlib.sha1(
            ("idxhash-absent-%d" % index).encode("ascii"), usedforsecurity=False).hexdigest()
        first16 = ((0xDEAD0000 + index) << 9) | a_slot
        query = "%016x%s" % (first16, tail[:24])
        if any(row[0] == query for row in synth_rows):
            raise AssertionError("idxhash: «отсутствующий» SHA есть в синтетике")
        if _idx_slot(query, synth_mask) != a_slot:
            raise AssertionError(
                "idxhash: отсутствующий запрос вне кластера A")
        # Данные — префикс с кластером A: гнездо запроса занято кластером,
        # поиск обязан пройти его целиком до пустого гнезда и ответить 0.
        answer = _idx_hash_find(synth_a_prefix, synth_table,
                                IDXHASH_SYNTH_BITS, query)
        if answer[0] != 0:
            raise AssertionError("idxhash: модель нашла отсутствующий %r"
                                 % query)
        if _idx_linear_find(synth_a_prefix, query) != (0,):
            raise AssertionError(
                "idxhash: линейная модель не дала 0 на префиксе кластера A")
        add_find(synth_a_prefix, 1, IDXHASH_SYNTH_BITS, query, 0, None,
                 "отсутствующий в синтетике (гнездо кластера A)")
    # Таблица синтетики, данные хранилища: смещения синтетики указывают на
    # чужие места хранилища — ответ модели, а не догадка харнесса.
    answer = _idx_hash_find(store_idx, synth_table, IDXHASH_SYNTH_BITS,
                            store_rows[0][0])
    add_find(store_idx, 1, IDXHASH_SYNTH_BITS, store_rows[0][0], answer[0],
             answer[1:] if answer[0] == 1 else None,
             "таблица синтетики, данные хранилища")
    # То же, но запрос попадает в гнездо, где смещение синтетики заведомо за
    # концом данных хранилища: поиск обязан ответить -1 (чужая таблица).
    # Данные — короткий префикс хранилища (3 строки): смещение синтетики у
    # последней уникальной строки больше любой такой длины, а лишние строки
    # в линейной сверке — это ещё 22 вызова odb_idx_parse_line.
    beyond_slot = synth["unique"]["slots"][-1]
    if synth_table[beyond_slot] != row_offsets[unique_rows[-1]]:
        raise AssertionError(
            "idxhash: последнее гнездо синтетики не на строке")
    beyond_offset = synth_table[beyond_slot]
    store_prefix = b"".join(store_idx.splitlines(keepends=True)[:3])
    if len(store_prefix) >= len(store_idx):
        raise AssertionError("idxhash: префикс хранилища не короче индекса")
    if _idx_parse_line(store_prefix, 0) is None:
        raise AssertionError("idxhash: первую строку префикса не разобрать")
    if beyond_offset < len(store_prefix):
        raise AssertionError(
            "idxhash: последнее смещение синтетики %d влезло в префикс (%d)"
            % (beyond_offset, len(store_prefix)))
    beyond_query = "%016x%s" % (beyond_slot, "0" * 24)
    if len(beyond_query) != 40 or _idx_slot(beyond_query, synth_mask) != beyond_slot:
        raise AssertionError("idxhash: запрос за конец данных не в гнезде")
    if beyond_query in store_known or any(row[0] == beyond_query
                                           for row in synth_rows):
        raise AssertionError("idxhash: запрос за конец данных есть в индексах")
    answer = _idx_hash_find(store_prefix, synth_table, IDXHASH_SYNTH_BITS,
                            beyond_query)
    if answer[0] != -1:
        raise AssertionError(
            "idxhash: смещение за концом данных не отвергнуто: %r" % (answer,))
    if _idx_linear_find(store_prefix, beyond_query) != (0,):
        raise AssertionError(
            "idxhash: линейная модель не дала 0 на префиксе хранилища")
    add_find(store_prefix, 1, IDXHASH_SYNTH_BITS, beyond_query, -1, None,
             "таблица синтетики: смещение за концом данных")

    # Другой индекс: тот же objects.idx со сдвигом на один байт в начале.
    # Смещения таблицы хранилища указывают уже не на начало строки (перед
    # ними не '\n') — поиск обязан ответить -1, хотя смещение внутри данных.
    shifted_idx = b"#" + store_idx
    mid_slot = next((slot for slot in range(1 << IDXHASH_STORE_BITS)
                     if store_table[slot] > 0), None)
    if mid_slot is None:
        raise AssertionError("idxhash: в таблице нет смещения больше нуля")
    mid_offset = store_table[mid_slot]
    if not 0 < mid_offset < len(shifted_idx):
        raise AssertionError("idxhash: смещение середины строки вне данных")
    if shifted_idx[mid_offset] != 0x0A or shifted_idx[mid_offset - 1] == 0x0A:
        raise AssertionError(
            "idxhash: сдвиг не сделал смещение серединой строки")
    mid_query = "%016x%s" % (mid_slot, "0" * 24)
    if len(mid_query) != 40 or _idx_slot(mid_query, store_mask) != mid_slot:
        raise AssertionError("idxhash: запрос середины строки не в гнезде")
    if mid_query in store_known:
        raise AssertionError("idxhash: запрос середины строки есть в индексе")
    answer = _idx_hash_find(shifted_idx, store_table, IDXHASH_STORE_BITS,
                            mid_query)
    if answer[0] != -1:
        raise AssertionError(
            "idxhash: смещение в середину строки не отвергнуто: %r"
            % (answer,))
    add_find(shifted_idx, 0, IDXHASH_STORE_BITS, mid_query, -1, None,
             "другой индекс: гнездо указывает в середину строки")

    # Таблица хранилища, данные с испорченной первой строкой: -1 по пути.
    answer = _idx_hash_find(store_broken0, store_table, IDXHASH_STORE_BITS,
                            mismatch)
    if answer[0] != -1:
        raise AssertionError(
            "idxhash: модель не дала -1 на испорченном индексе: %r" % (answer,))
    add_find(store_broken0, 0, IDXHASH_STORE_BITS, mismatch, -1, None,
             "таблица от другого индекса")

    # Последняя строка без '\n' в конце: тот же индекс хранилища без
    # последнего перевода строки. Смещения строк не изменились, поэтому
    # годится та же таблица хранилища; odb_idx_parse_line обязан разобрать
    # последнюю строку, а odb_idx_find — дойти до неё без '\n'.
    store_noeol = store_idx[:-1]
    if store_noeol == store_idx or store_noeol.endswith(b"\n"):
        raise AssertionError("idxhash: индекс без '\\n' не отличается")
    last_sha = store_rows[-1][0]
    answer = _idx_hash_find(store_noeol, store_table, IDXHASH_STORE_BITS,
                            last_sha)
    if answer[0] != 1:
        raise AssertionError(
            "idxhash: последняя строка без '\\n' не находится: %r" % (answer,))
    if _idx_linear_find(store_noeol, last_sha) != answer:
        raise AssertionError(
            "idxhash: линейная модель разошлась на строке без '\\n'")
    add_find(store_noeol, 0, IDXHASH_STORE_BITS, last_sha, 1, answer[1:],
             "строка без '\\n' в конце")

    # --- выборка линейной сверки (разрежение дорогого odb_idx_find) ---
    # Каждый из 335 поисков сверяется с моделью и через odb_idx_hash_find /
    # odb_idx_hash_find_s — они идут к строке по смещению из таблицы. С
    # ЛИНЕЙНЫМ odb_idx_find (проход по строкам индекса) сверяется только
    # выборка из 71 записи, заданная явным списком условий (детерминированно,
    # без случайности; порядок — порядок finds):
    #   1) все строки хранилища — 25;
    #   2) все отрицательные случаи (ожидания 0 и -1) — 9; ожидание
    #      линейного поиска берётся из модели _idx_linear_find: 0 — объекта
    #      нет, -1 — неверная строка по пути, 1 — объект в данных есть, а
    #      «таблица от другого индекса» его не находит (это и есть предмет
    #      той проверки: 0/H-ответ — свойство таблицы, а не данных);
    #   3) первые 20 строк синтетики (номера строк 0..19) — 16 строк
    #      кластера A и 4 строки кластера B;
    #   4) строки кластера A — тот же первые 16 hex, что у строки 0: все
    #      16 строк A и все 16 их повторов, 32 записи;
    #   5) повторные строки синтетики — все 16 входят в условие 4;
    #   6) строка без '\n' в конце — отдельный случай выше (1 запись).
    # Объединение: 25 + 9 + 1 + (16 A + 4 B + 16 повторов) = 71 запись
    # (проверка ниже).
    store_find_idx = [i for i, case in enumerate(finds)
                      if case["note"] == "строка хранилища"]
    negative_find_idx = [i for i, case in enumerate(finds)
                         if case["expect"] != 1]
    synth_find_idx = [i for i, case in enumerate(finds)
                      if case["note"].startswith("строка синтетики")]
    first_synth_idx = synth_find_idx[:20]
    prefix_of_row0 = "%016x" % synth["a"]["first16"]
    collision_find_idx = [i for i in synth_find_idx
                          if finds[i]["query"][:16] == prefix_of_row0]
    seen_sha = set()
    duplicate_find_idx = []
    for row_index, row in enumerate(synth_rows):
        if row[0] in seen_sha:
            duplicate_find_idx.append(synth_find_idx[row_index])
        else:
            seen_sha.add(row[0])
    noeol_find_idx = [i for i, case in enumerate(finds)
                      if case["note"] == "строка без '\\n' в конце"]
    if len(store_find_idx) != len(store_rows):
        raise AssertionError(
            "idxhash: в finds не все строки хранилища: %d из %d"
            % (len(store_find_idx), len(store_rows)))
    if len(negative_find_idx) != 9:
        raise AssertionError(
            "idxhash: отрицательных случаев %d, ждали 9"
            % len(negative_find_idx))
    if len(first_synth_idx) != 20:
        raise AssertionError("idxhash: первых строк синтетики меньше 20")
    if len(collision_find_idx) != len(a_rows) + duplicates:
        raise AssertionError(
            "idxhash: в кластере A с повторами %d строк, ждали %d"
            % (len(collision_find_idx), len(a_rows) + duplicates))
    if len(duplicate_find_idx) != duplicates:
        raise AssertionError("idxhash: повторов %d, ждали %d"
                             % (len(duplicate_find_idx), duplicates))
    if not set(duplicate_find_idx) <= set(collision_find_idx):
        raise AssertionError(
            "idxhash: повторные строки вне кластера A")
    if len(noeol_find_idx) != 1:
        raise AssertionError("idxhash: записей без '\\n' %d, ждали одну"
                             % len(noeol_find_idx))

    linear_sample = sorted(set(store_find_idx) | set(negative_find_idx)
                           | set(first_synth_idx) | set(collision_find_idx)
                           | set(noeol_find_idx))
    if len(linear_sample) != 71:
        raise AssertionError(
            "idxhash: выборка линейной сверки %d записей, ждали 71"
            % len(linear_sample))
    # Ожидание линейного поиска — из модели; флаг в .rodata: 0 — вне
    # выборки, 1 — odb_idx_find обязан найти (поля сверяются, если и модель
    # нашла), 2 — ответить 0, 3 — ответить -1.
    linear_flags = [0] * len(finds)
    for index in linear_sample:
        case = finds[index]
        linear = _idx_linear_find(case["data"], case["query"])
        if case["expect"] == 1:
            expected_fields = (case["type"], case["offset"], case["size"])
            if linear != (1,) + expected_fields:
                raise AssertionError(
                    "idxhash: линейная модель разошлась с моделью хеша на %r: "
                    "%r против %r" % (case["note"], linear,
                                      (1,) + expected_fields))
        flag = {1: 1, 0: 2, -1: 3}.get(linear[0])
        if flag is None:
            raise AssertionError(
                "idxhash: неожиданный ответ линейной модели: %r" % (linear,))
        linear_flags[index] = flag

    fallback = max(len(synth_idx), len(synth_bad), len(store_broken0),
                   len(shifted_idx), len(store_noeol),
                   (1 << IDXHASH_SYNTH_BITS) * 8,
                   len(store_idx)) + 4096
    return {
        "store": {
            "data": store_idx,
            "prefix": store_prefix,
            "bits": IDXHASH_STORE_BITS,
            "inserted": store_inserted,
            "rows": len(store_rows),
            "table": store_table,
        },
        "synth": {
            "data": synth_idx,
            "a_prefix": synth_a_prefix,
            "bad": synth_bad,
            "bad_len": len(synth_bad),
            "bits": IDXHASH_SYNTH_BITS,
            "inserted": synth_inserted,
            "rows": len(synth_rows),
            "duplicates": duplicates,
            "a": {"rows": len(a_rows), "slot": a_slot,
                  "prefix": "%016x" % synth["a"]["first16"]},
            "b": {"rows": len(b_rows), "slot": b_slot,
                  "pairs": len(b_pairs),
                  "prefixes": sorted(b_pairs)},
            "unique": len(unique_rows),
            "table": synth_table,
        },
        "small": {"bits": IDXHASH_SMALL_BITS},
        "broken": {"data": store_broken0, "len": len(store_broken0)},
        "shift": {"data": shifted_idx, "len": len(shifted_idx)},
        "noeol": {"data": store_noeol, "len": len(store_noeol)},
        "mismatch": mismatch.encode("ascii"),
        "finds": finds,
        "linear_flags": linear_flags,
        "linear_sample": linear_sample,
        "fallback_region": fallback,
    }


def print_idxhash(idxhash):
    store = idxhash["store"]
    synth = idxhash["synth"]
    kinds = {}
    for find in idxhash["finds"]:
        kinds[find["expect"]] = kinds.get(find["expect"], 0) + 1
    print("")
    print("IDXHASH:")
    print("  индекс хранилища: %d строк, %d байт, %d гнёзд (n = %d), "
          "вставлено %d" % (
              store["rows"], len(store["data"]),
              1 << store["bits"], store["bits"], store["inserted"]))
    print("  синтетика: %d строк, %d байт, %d гнёзд (n = %d), вставлено %d, "
          "повторов A %d" % (
              synth["rows"], len(synth["data"]),
              1 << synth["bits"], synth["bits"], synth["inserted"],
              synth["duplicates"]))
    print("  кластер A: %d строк, гнездо %d, один первые 16 hex %s (ключи "
          "различаются только хвостом)" % (
              synth["a"]["rows"], synth["a"]["slot"], synth["a"]["prefix"]))
    print("  кластер B: %d строк, гнездо %d, первые 16 hex разные, младшие "
          "9 бит общие; пар общих первых 8 hex %d" % (
              synth["b"]["rows"], synth["b"]["slot"], synth["b"]["pairs"]))
    print("  остальные %d строк — по разным свободным гнёздам" % (
        synth["unique"]))
    print("  малая таблица: n = %d (гнёзд %d) -> -2" % (
        idxhash["small"]["bits"], 1 << idxhash["small"]["bits"]))
    print("  испорченный индекс: %d байт; запрос-обманка: %s" % (
        idxhash["broken"]["len"], idxhash["mismatch"].decode("ascii")))
    print("  сдвинутый индекс: %d байт (другой индекс, смещения в середину "
          "строк)" % idxhash["shift"]["len"])
    print("  проверок поиска: %d (найдено %d, нет %d, -1: %d)" % (
        len(idxhash["finds"]), kinds.get(1, 0), kinds.get(0, 0),
        kinds.get(-1, 0)))
    linear = idxhash["linear_flags"]
    print("  сверка с линейным odb_idx_find: %d записей из %d (выборка: "
          "строки хранилища, отрицательные, первые 20 синтетики, кластер A "
          "с повторами, строка без '\\n')" % (
              sum(1 for flag in linear if flag), len(linear)))


def emit_idxhash(idxhash, path):
    lines = []
    lines.append("")
    lines.append("; --- IDXHASH: хеш-таблица строк objects.idx ---")
    lines.append("%%define IDXHASH_STORE_BITS %d" % idxhash["store"]["bits"])
    lines.append("%%define IDXHASH_STORE_INSERTED %d"
                 % idxhash["store"]["inserted"])
    lines.append("%%define IDXHASH_STORE_ROWS %d" % idxhash["store"]["rows"])
    lines.append("%%define IDXHASH_SYNTH_BITS %d" % idxhash["synth"]["bits"])
    lines.append("%%define IDXHASH_SYNTH_INSERTED %d"
                 % idxhash["synth"]["inserted"])
    lines.append("%%define IDXHASH_SYNTH_ROWS %d" % idxhash["synth"]["rows"])
    lines.append("%%define IDXHASH_SYNTH_LEN %d"
                 % len(idxhash["synth"]["data"]))
    lines.append("%%define IDXHASH_SYNTH_BAD_LEN %d"
                 % idxhash["synth"]["bad_len"])
    lines.append("%%define IDXHASH_SYNTH_DUPLICATES %d"
                 % idxhash["synth"]["duplicates"])
    lines.append("%%define IDXHASH_SMALL_BITS %d" % idxhash["small"]["bits"])
    lines.append("%%define IDXHASH_BROKEN_LEN %d" % idxhash["broken"]["len"])
    lines.append("%%define IDXHASH_FIND_COUNT %d" % len(idxhash["finds"]))
    lines.append("section .rodata align=16")
    lines.append("")

    def add_bytes(label, blob):
        lines.append(label + ":")
        blob = blob if blob else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join(
                "0x%02X" % byte for byte in chunk))

    add_bytes("idxhash_store_idx", idxhash["store"]["data"])
    add_bytes("idxhash_store_prefix", idxhash["store"]["prefix"])
    add_bytes("idxhash_store_noeol", idxhash["noeol"]["data"])
    add_bytes("idxhash_store_broken", idxhash["broken"]["data"])
    add_bytes("idxhash_shift_idx", idxhash["shift"]["data"])
    add_bytes("idxhash_mismatch_hex", idxhash["mismatch"])
    add_bytes("idxhash_synth_idx", idxhash["synth"]["data"])
    add_bytes("idxhash_synth_a_prefix", idxhash["synth"]["a_prefix"])
    add_bytes("idxhash_synth_bad", idxhash["synth"]["bad"])
    lines.append("")
    lines.append("; выборка линейной сверки по номеру записи таблицы поиска:")
    lines.append("; 0 — вне выборки, 1 — odb_idx_find обязан найти (поля")
    lines.append("; сверяются, если и модель нашла), 2 — ответить 0,")
    lines.append("; 3 — ответить -1")
    lines.append("idxhash_linear_flags:")
    flags = idxhash["linear_flags"]
    for start in range(0, len(flags), 16):
        lines.append("    db " + ", ".join(
            str(flag) for flag in flags[start:start + 16]))
    lines.append("")
    lines.append("align 8")
    lines.append("; ожидаемое содержимое таблиц: смещение начала строки или -1")
    lines.append("idxhash_store_table_model:")
    for value in idxhash["store"]["table"]:
        lines.append("    dq %d" % value)
    lines.append("")
    lines.append("align 8")
    lines.append("idxhash_synth_table_model:")
    for value in idxhash["synth"]["table"]:
        lines.append("    dq %d" % value)
    lines.append("")
    # Данные поиска не дублируем: у каждого набора свой адрес.
    datasets = []
    dataset_index = {}
    for find in idxhash["finds"]:
        if find["data"] not in dataset_index:
            dataset_index[find["data"]] = len(datasets)
            datasets.append(find["data"])
    for index, find in enumerate(idxhash["finds"]):
        add_bytes("idxhash_query_%d" % index, find["query"].encode("ascii"))
    lines.append("")
    lines.append("align 8")
    lines.append("; запись 56 байт: данные, длина, биты, таблица (0 — хранилища,")
    lines.append("; 1 — синтетики), ожидание, 40 hex; найдено — тип/смещение/размер")
    lines.append("idxhash_find_table:")
    data_labels = {}
    for index, data in enumerate(datasets):
        if data is idxhash["store"]["data"]:
            data_labels[data] = "idxhash_store_idx"
        elif data is idxhash["synth"]["data"]:
            data_labels[data] = "idxhash_synth_idx"
        elif data is idxhash["store"]["prefix"]:
            data_labels[data] = "idxhash_store_prefix"
        elif data is idxhash["synth"]["a_prefix"]:
            data_labels[data] = "idxhash_synth_a_prefix"
        elif data is idxhash["broken"]["data"]:
            data_labels[data] = "idxhash_store_broken"
        elif data is idxhash["shift"]["data"]:
            data_labels[data] = "idxhash_shift_idx"
        elif data is idxhash["noeol"]["data"]:
            data_labels[data] = "idxhash_store_noeol"
        else:
            raise AssertionError("idxhash: неизвестный набор данных поиска")
    for index, find in enumerate(idxhash["finds"]):
        lines.append("    dq %s" % data_labels[find["data"]])
        lines.append("    dd %d" % len(find["data"]))
        lines.append("    dd %d" % find["bits"])
        lines.append("    dd %d" % find["table"])
        lines.append("    dd %d" % find["expect"])
        lines.append("    dq idxhash_query_%d" % index)
        lines.append("    dq %d" % find["type"])
        lines.append("    dq %d" % find["offset"])
        lines.append("    dq %d" % find["size"])
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


def emit_packread(packread, path):
    lines = []
    lines.append("")
    lines.append("; --- PACK READ: заголовки пака, записей и база дельты ---")
    lines.append("%%define PACKREAD_PACK_COUNT %d" % len(packread["packs"]))
    lines.append("%%define PACKREAD_HDR_COUNT %d" %
                 len(packread["header_cases"]))
    lines.append("%%define PACKREAD_REC_COUNT %d" %
                 len(packread["rec_cases"]))
    lines.append("%%define PACKREAD_OFS_COUNT %d" %
                 len(packread["ofs_cases"]))
    lines.append("%%define PACKREAD_REF_COUNT %d" %
                 len(packread["ref_cases"]))
    lines.append("section .rodata align=16")
    lines.append("")

    def add_bytes(label, data):
        lines.append(label + ":")
        blob = data if data else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join(
                "0x%02X" % byte for byte in chunk))

    for index, pack in enumerate(packread["packs"]):
        lines.append("; пак %s: %s" % (
            pack["label"],
            "синтетика" if pack["synthetic"] else "git"))
        add_bytes("packread_data_%d" % index, pack["data"])
        for entry_index, entry in enumerate(pack["entries"]):
            if entry["base_sha"]:
                add_bytes("packread_base_sha_%d_%d" % (index, entry_index),
                          entry["base_sha"])
    lines.append("")
    lines.append("align 8")
    lines.append("packread_pack_table:")
    for index, pack in enumerate(packread["packs"]):
        lines.append("    dq packread_data_%d" % index)
        lines.append("    dd %d" % len(pack["data"]))
        lines.append("    dd %d" % pack["version"])
        lines.append("    dd %d" % pack["count"])
        lines.append("    dd %d" % len(pack["entries"]))
        lines.append("    dd 0")
        lines.append("    dd 0")
        lines.append("    dq packread_entries_%d" % index)
    lines.append("")

    for index, pack in enumerate(packread["packs"]):
        lines.append("packread_entries_%d:" % index)
        for entry_index, entry in enumerate(pack["entries"]):
            lines.append("    dd %d" % entry["offset"])
            lines.append("    dd %d" % entry["type"])
            lines.append("    dd %d" % entry["size"])
            lines.append("    dd %d" % entry["hdr_len"])
            lines.append("    dd %d" % entry["base_kind"])
            lines.append("    dd %d" % entry["base_len"])
            lines.append("    dq %d" % entry["distance"])
            if entry["base_sha"]:
                lines.append("    dq packread_base_sha_%d_%d" % (
                    index, entry_index))
            else:
                lines.append("    dq 0")
        lines.append("")

    for index, case in enumerate(packread["header_cases"]):
        lines.append("; %s" % case["note"])
        add_bytes("packread_hdr_data_%d" % index, case["data"])
    lines.append("")
    lines.append("align 8")
    lines.append("packread_hdr_table:")
    for index, case in enumerate(packread["header_cases"]):
        lines.append("    dq packread_hdr_data_%d" % index)
        lines.append("    dd %d" % len(case["data"]))
        lines.append("    dd %d" % case["expect"])
        lines.append("    dd %d" % case.get("version", 0))
        lines.append("    dd %d" % case.get("count", 0))
        lines.append("    dd 0")
        lines.append("    dd 0")
    lines.append("")

    for index, case in enumerate(packread["rec_cases"]):
        lines.append("; %s" % case["note"])
        add_bytes("packread_rec_data_%d" % index, case["data"])
    lines.append("")
    lines.append("align 8")
    lines.append("packread_rec_table:")
    for index, case in enumerate(packread["rec_cases"]):
        lines.append("    dq packread_rec_data_%d" % index)
        lines.append("    dd %d" % len(case["data"]))
        lines.append("    dd %d" % case["expect"])
        lines.append("    dd %d" % case.get("type", 0))
        lines.append("    dd 0")
        lines.append("    dq %d" % case.get("size", 0))
    lines.append("")

    for index, case in enumerate(packread["ofs_cases"]):
        lines.append("; %s" % case["note"])
        add_bytes("packread_ofs_data_%d" % index, case["data"])
    lines.append("")
    lines.append("align 8")
    lines.append("packread_ofs_table:")
    for index, case in enumerate(packread["ofs_cases"]):
        lines.append("    dq packread_ofs_data_%d" % index)
        lines.append("    dd %d" % len(case["data"]))
        lines.append("    dd %d" % case["expect"])
        lines.append("    dq %d" % case.get("distance", 0))
        lines.append("    dd 0")
        lines.append("    dd 0")
    lines.append("")

    for index, case in enumerate(packread["ref_cases"]):
        lines.append("; %s" % case["note"])
        add_bytes("packread_ref_data_%d" % index, case["data"])
        if case["expect"]:
            add_bytes("packread_ref_sha_%d" % index, case["sha"])
    lines.append("")
    lines.append("align 8")
    lines.append("packread_ref_table:")
    for index, case in enumerate(packread["ref_cases"]):
        lines.append("    dq packread_ref_data_%d" % index)
        lines.append("    dd %d" % len(case["data"]))
        lines.append("    dd %d" % case["expect"])
        if case["expect"]:
            lines.append("    dq packread_ref_sha_%d" % index)
        else:
            lines.append("    dq 0")
        lines.append("    dd %d" % case.get("cursor", 0))
        lines.append("    dd 0")
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


def emit_refs(refnames, loose, shorts, packed_cases, idx_cases, path):
    lines = []
    lines.append("")
    lines.append("; --- REFS: имена, свободные ссылки, packed-refs, objects.idx ---")
    lines.append("%%define REFNAME_COUNT %d" % len(refnames))
    lines.append("%%define REF_LOOSE_COUNT %d" % len(loose))
    lines.append("%%define REF_SHORT_COUNT %d" % len(shorts))
    lines.append("%%define PACKED_CASE_COUNT %d" % len(packed_cases))
    lines.append("%%define IDX_COUNT %d" % len(idx_cases))
    lines.append("section .rodata align=16")
    lines.append("")

    def add_bytes(label, data):
        lines.append(label + ":")
        blob = data if data else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))

    for index, (name, _expected) in enumerate(refnames):
        add_bytes("refname_data_%d" % index, name)
    lines.append("")
    lines.append("align 8")
    lines.append("refname_table:")
    for index, (name, expected) in enumerate(refnames):
        lines.append("    dq refname_data_%d" % index)
        lines.append("    dd %d" % len(name))
        lines.append("    dd %d" % expected)
    lines.append("")

    for index, vector in enumerate(loose):
        add_bytes("ref_loose_data_%d" % index, vector["content"])
        if vector["kind"] == 2:
            add_bytes("ref_loose_target_%d" % index, vector["target"])
        if vector["kind"] == 1:
            add_bytes("ref_loose_hex_%d" % index,
                      vector["sha_hex"].encode("ascii"))
            add_bytes("ref_loose_bin_%d" % index, vector["sha_bin"])
    lines.append("")
    lines.append("align 8")
    lines.append("ref_loose_table:")
    for index, vector in enumerate(loose):
        lines.append("    dq ref_loose_data_%d" % index)
        lines.append("    dd %d" % len(vector["content"]))
        lines.append("    dd %d" % vector["kind"])
        if vector["kind"] == 2:
            lines.append("    dq ref_loose_target_%d" % index)
            lines.append("    dd %d" % len(vector["target"]))
            lines.append("    dd 0")
            lines.append("    dq 0")
            lines.append("    times 20 db 0")
        elif vector["kind"] == 1:
            lines.append("    dq 0")
            lines.append("    dd 0")
            lines.append("    dd 0")
            lines.append("    dq ref_loose_hex_%d" % index)
            lines.append("    db " + ", ".join(
                "0x%02X" % byte for byte in vector["sha_bin"]))
        else:
            lines.append("    dq 0")
            lines.append("    dd 0")
            lines.append("    dd 0")
            lines.append("    dq 0")
            lines.append("    times 20 db 0")
        lines.append("    dd 0")
    lines.append("")

    for index, (full, expected) in enumerate(shorts):
        add_bytes("ref_short_data_%d" % index, full)
        if expected is not None:
            add_bytes("ref_short_exp_%d" % index, expected)
    lines.append("")
    lines.append("align 8")
    lines.append("ref_short_table:")
    for index, (full, expected) in enumerate(shorts):
        lines.append("    dq ref_short_data_%d" % index)
        lines.append("    dd %d" % len(full))
        lines.append("    dd %d" % (0 if expected is None else len(expected)))
        if expected is None:
            lines.append("    dq 0")
        else:
            lines.append("    dq ref_short_exp_%d" % index)
        lines.append("    dq 0")
    lines.append("")

    for index, case in enumerate(packed_cases):
        add_bytes("packed_data_%d" % index, case["content"])
        for record_index, (sha_hex, name) in enumerate(case["records"]):
            add_bytes("packed_sha_%d_%d" % (index, record_index), sha_hex)
            add_bytes("packed_name_%d_%d" % (index, record_index), name)
    lines.append("")
    lines.append("align 8")
    for index, case in enumerate(packed_cases):
        lines.append("packed_recs_%d:" % index)
        for record_index, (sha_hex, name) in enumerate(case["records"]):
            lines.append("    dq packed_sha_%d_%d" % (index, record_index))
            lines.append("    dq packed_name_%d_%d" % (index, record_index))
            lines.append("    dd %d" % len(name))
            lines.append("    dd 0")
    lines.append("")
    lines.append("align 8")
    lines.append("packed_case_table:")
    for index, case in enumerate(packed_cases):
        lines.append("    dq packed_data_%d" % index)
        lines.append("    dd %d" % len(case["content"]))
        lines.append("    dd %d" % len(case["records"]))
        lines.append("    dq packed_recs_%d" % index)
    lines.append("")

    for index, case in enumerate(idx_cases):
        add_bytes("idx_line_%d" % index, case["line"])
        if case["valid"]:
            add_bytes("idx_sha_%d" % index, case["sha_hex"])
    lines.append("")
    lines.append("align 8")
    lines.append("idx_table:")
    for index, case in enumerate(idx_cases):
        lines.append("    dq idx_line_%d" % index)
        lines.append("    dd %d" % len(case["line"]))
        lines.append("    dd %d" % (1 if case["valid"] else 0))
        if case["valid"]:
            lines.append("    dq idx_sha_%d" % index)
            lines.append("    dq %d" % case["type"])
            lines.append("    dq %d" % case["offset"])
            lines.append("    dq %d" % case["size"])
        else:
            lines.append("    dq 0")
            lines.append("    dq 0")
            lines.append("    dq 0")
            lines.append("    dq 0")
        lines.append("    dq 0")
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


if __name__ == "__main__":
    main()
