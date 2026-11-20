#!/usr/bin/env python3
"""Модель алгоритмов, повторяющая пошаговую семантику ассемблерных функций.

Назначение: проверить сам алгоритм (таблицу CRC-32, одно вычитание по модулю 65521
на шаг, границы start и end) до появления NASM. Исполнение самого ассемблера этим
скриптом не проверяется и не может быть проверено.
"""
import binascii
import sys
import zlib

import vectors


def build_table():
    table = []
    for index in range(256):
        value = index
        for _ in range(8):
            if value & 1:
                value = 0xEDB88320 ^ (value >> 1)
            else:
                value = value >> 1
        table.append(value & 0xFFFFFFFF)
    return table


TABLE = build_table()


def crc32_update(crc, data, start, end):
    for index in range(start, end):
        crc = (crc >> 8) ^ TABLE[(crc ^ data[index]) & 0xFF]
    return crc & 0xFFFFFFFF


def crc32_finish(crc):
    return (crc ^ 0xFFFFFFFF) & 0xFFFFFFFF


def adler32_update(adler, data, start, end):
    a = adler & 0xFFFF
    b = (adler >> 16) & 0xFFFF
    for index in range(start, end):
        a += data[index]
        if a >= 65521:
            a -= 65521
        b += a
        if b >= 65521:
            b -= 65521
    return ((b & 0xFFFF) << 16) | (a & 0xFFFF)


def main():
    failures = 0
    total = 0
    for name, data, start, end in vectors.VECTORS:
        chunk = data[start:end]
        expected_crc = binascii.crc32(chunk) & 0xFFFFFFFF
        expected_adler = zlib.adler32(chunk) & 0xFFFFFFFF
        got_crc = crc32_finish(crc32_update(0xFFFFFFFF, data, start, end))
        got_adler = adler32_update(1, data, start, end)
        total += 2
        crc_ok = got_crc == expected_crc
        adler_ok = got_adler == expected_adler
        failures += 0 if crc_ok else 1
        failures += 0 if adler_ok else 1
        print("%-20s crc %s  adler %s  (crc=0x%08X adler=0x%08X)" % (
            name,
            "OK" if crc_ok else "FAIL",
            "OK" if adler_ok else "FAIL",
            got_crc,
            got_adler,
        ))
    print("-" * 60)
    print("проверок: %d, провалов: %d" % (total, failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
