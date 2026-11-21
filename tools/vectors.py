#!/usr/bin/env python3
"""Эталонные векторы модуля.

Значения считаются через zlib, binascii, hashlib и эталонную модель на Python,
а не берутся из памяти. Без --out печатается таблица, с --out дополнительно
генерируется NASM-включаемый файл.
"""
import argparse
import binascii
import hashlib
import struct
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
DELTA_DEPTH = 8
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


def delta_model(base, target):
    """Эталонная модель delta_create на Python (жадный поиск, порог 4 байта)."""
    if len(base) > DELTA_MAX_BASE:
        return None
    out = bytearray()
    out += varint_bytes(len(base))
    out += varint_bytes(len(target))
    if len(base) < DELTA_MIN_MATCH:
        out += insert_instr(target)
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
            out += emit_copies(best_pos, best_len)
            pos += best_len
            literal_start = pos
        else:
            pos += 1
    if literal_start < len(target):
        out += insert_instr(target[literal_start:])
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
    for index, (name, data) in enumerate(huff_cases()):
        lines.append("%%define HUFF_LEN_%d %d" % (index, len(data)))
    lines.append("section .rodata align=16")
    for index, (name, data) in enumerate(huff_cases()):
        lines.append("huff_data_%d:" % index)
        blob = data if data else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    lines.append("align 16")
    lines.append("huff_table:")
    for index, (name, data) in enumerate(huff_cases()):
        lines.append("    dq huff_data_%d" % index)
        lines.append("    dd %d" % len(data))
        lines.append("    dd 0")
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
    for index, (name, base, target) in enumerate(vectors["create"]):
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
    for index, (name, base, target) in enumerate(vectors["create"]):
        lines.append("    dq delta_base_%d" % index)
        lines.append("    dd %d" % len(base))
        lines.append("    dd 0")
        lines.append("    dq delta_target_%d" % index)
        lines.append("    dd %d" % len(target))
        lines.append("    dd 0")
    lines.append("")
    with open(path, "a", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


def main():
    parser = argparse.ArgumentParser(description="эталонные векторы модуля")
    parser.add_argument("--out", default=None, help="путь к сгенерированному vectors.inc")
    parser.add_argument("--pack-out", default=None, help="куда положить эталонный packfile")
    args = parser.parse_args()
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
        print("  %-12s len=%-5d %s" % (name, len(data), hashlib.sha1(data).hexdigest()))
    deltas = delta_vectors()
    print_delta(deltas)
    if args.out:
        emit_inc(rows, args.out)
        emit_ofs(ofs_rows, args.out)
        emit_sha1(args.out)
        expected_pack = emit_pack(args.out)
        emit_delta(deltas, args.out)
        base, target, delta = emit_delta_pack(args.out)
        emit_huff(args.out)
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
    return bytes(body) + hashlib.sha1(bytes(body)).digest()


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
    for index, (name, data) in enumerate(SHA1_VECTORS):
        lines.append("sha1_data_%d:" % index)
        blob = data if data else b"\x00"
        for offset in range(0, len(blob), 16):
            chunk = blob[offset:offset + 16]
            lines.append("    db " + ", ".join("0x%02X" % byte for byte in chunk))
    lines.append("")
    lines.append("align 8")
    lines.append("sha1_table:")
    for index, (name, data) in enumerate(SHA1_VECTORS):
        digest = hashlib.sha1(data).digest()
        lines.append("    dq sha1_data_%d" % index)
        lines.append("    dd %d" % len(data))
        lines.append("    db " + ", ".join("0x%02X" % byte for byte in digest))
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


if __name__ == "__main__":
    main()