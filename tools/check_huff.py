#!/usr/bin/env python3
"""Проверка динамического Хаффмана: потоки разбирает zlib, а не наш код.

Кадр в build/huff.bin: dd длина исходных данных, dd длина сжатых, байты потока.
Поток обязан разжаться стандартным zlib ровно в исходные данные.
"""
import argparse
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vectors


def read_frames(path):
    with open(path, "rb") as handle:
        blob = handle.read()
    frames = []
    pos = 0
    while pos < len(blob):
        if pos + 8 > len(blob):
            raise SystemExit("обрыв кадра на позиции %d" % pos)
        orig_len, comp_len = struct.unpack("<II", blob[pos:pos + 8])
        pos += 8
        comp = blob[pos:pos + comp_len]
        if len(comp) != comp_len:
            raise SystemExit("кадр короче заявленного на позиции %d" % pos)
        pos += comp_len
        frames.append((orig_len, comp))
    return frames


def main():
    parser = argparse.ArgumentParser(description="проверка динамического Хаффмана")
    parser.add_argument("--in", dest="source", default="build/huff.bin")
    args = parser.parse_args()

    cases = vectors.huff_cases()
    frames = read_frames(args.source)
    expected = len(cases) * 3
    if len(frames) != expected:
        raise SystemExit("кадров %d, ожидалось %d" % (len(frames), expected))

    failures = 0
    header = "%-8s %-8s %8s %10s %10s %8s %8s" % ("случай", "блок", "байт", "наш поток", "zlib -9", "доля", "итог")
    print(header)
    print("-" * len(header))
    for index, (name, data) in enumerate(cases):
      for half in range(3):
        frame_index = index + half * len(cases)
        orig_len, comp = frames[frame_index]
        variant = {0: "один", 1: "много", 2: "крупный"}[half]
        problems = []
        if orig_len != len(data):
            problems.append("длина исходных в кадре %d, ожидалась %d" % (orig_len, len(data)))
        try:
            decoded = zlib.decompress(comp)
        except zlib.error as error:
            decoded = None
            problems.append("zlib не разжал поток: %s" % error)
        if decoded is not None and decoded != data:
            problems.append("после разжатия данные не совпали")
        reference = len(zlib.compress(data, 9))
        share = 100.0 * len(comp) / reference if reference else 0.0
        if problems:
            failures += 1
            print("%-8s %-8s %8d %10d %10d %7.1f%% %8s" % (name, variant, len(data), len(comp), reference, share, "ПРОВАЛ"))
            for problem in problems:
                print("    %s" % problem)
        else:
            print("%-8s %-8s %8d %10d %10d %7.1f%% %8s" % (name, variant, len(data), len(comp), reference, share, "совпало"))

    print("")
    total = len(cases) * 3
    print("итого: %d из %d случаев без расхождений" % (total - failures, total))
    print("вердикт: %s" % ("PASS" if failures == 0 else "FAIL"))
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
