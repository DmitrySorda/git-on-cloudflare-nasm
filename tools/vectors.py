#!/usr/bin/env python3
"""Эталонные векторы CRC-32 и Adler-32.

Значения считаются через zlib и binascii, а не берутся из памяти.
Без --out печатается таблица, с --out дополнительно генерируется NASM-включаемый файл.
"""
import argparse
import binascii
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
    args = parser.parse_args()
    rows = build_rows()
    print_table(rows)
    if args.out:
        emit_inc(rows, args.out)
        print("")
        print("записано: %s" % args.out)


if __name__ == "__main__":
    main()
