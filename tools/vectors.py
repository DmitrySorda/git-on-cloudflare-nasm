#!/usr/bin/env python3
"""Эталонные векторы CRC-32 и Adler-32.

Значения считаются через zlib и binascii, а не берутся из памяти.
Без --out печатается таблица, с --out дополнительно генерируется NASM-включаемый файл.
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


def main():
    parser = argparse.ArgumentParser(description="эталонные векторы CRC-32 и Adler-32")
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
    if args.out:
        emit_inc(rows, args.out)
        emit_ofs(ofs_rows, args.out)
        emit_sha1(args.out)
        expected_pack = emit_pack(args.out)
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
PACK_BIG = b"x" * 70000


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