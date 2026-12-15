#!/usr/bin/env python3
"""Независимая проверка дельт: применяем кодировщик на ассемблере к цели.

Кадр в build/deltas.bin: dd длина базы, dd длина цели, dd длина дельты, байты.
Дельта применяется по спецификации git (apply_delta) и сверяется с целевым
объектом, а также построчно с эталонной моделью delta_model на Python.
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vectors


def read_frames(path):
    with open(path, "rb") as handle:
        blob = handle.read()
    frames = []
    pos = 0
    while pos < len(blob):
        if pos + 12 > len(blob):
            raise SystemExit("обрыв кадра на позиции %d" % pos)
        base_len, target_len, delta_len = struct.unpack("<III", blob[pos:pos + 12])
        pos += 12
        delta = blob[pos:pos + delta_len]
        if len(delta) != delta_len:
            raise SystemExit("кадр короче заявленной длины на позиции %d" % pos)
        pos += delta_len
        frames.append((base_len, target_len, delta))
    return frames


def main():
    parser = argparse.ArgumentParser(description="проверка дельт")
    parser.add_argument("--in", dest="source", default="build/deltas.bin")
    args = parser.parse_args()

    cases = vectors.delta_cases()
    max_cases = vectors.delta_max_cases()
    frames = read_frames(args.source)
    expected_frames = len(cases) + 1 + len(max_cases)
    if len(frames) != expected_frames:
        raise SystemExit("кадров %d, ожидалось %d" % (len(frames), expected_frames))

    failures = 0
    header = "%-14s %10s %10s %10s %12s" % ("случай", "база", "цель", "дельта", "итог")
    print(header)
    print("-" * len(header))
    for index, (name, base, target) in enumerate(cases):
        base_len, target_len, delta = frames[index]
        problems = []
        if base_len != len(base) or target_len != len(target):
            problems.append("размеры кадра не совпали")
        try:
            applied = vectors.apply_delta(base, delta)
        except ValueError as error:
            applied = None
            problems.append("дельта не применяется: %s" % error)
        if applied is not None and applied != target:
            problems.append("после применения не совпало с целью")
        model = vectors.delta_model(base, target)
        if model != delta:
            problems.append("байты дельты расходятся с моделью (модель %d байт)" % len(model))
        if problems:
            failures += 1
            print("%-14s %10d %10d %10d %12s" % (name, base_len, target_len, len(delta), "ПРОВАЛ"))
            for problem in problems:
                print("    %s" % problem)
        else:
            print("%-14s %10d %10d %10d %12s" % (name, base_len, target_len, len(delta), "совпало"))

    base_len, target_len, delta = frames[len(cases)]
    if base_len != vectors.DELTA_MAX_BASE + 1:
        failures += 1
        print("%-14s размер базы %d, ожидался %d" % ("длинная база", base_len, vectors.DELTA_MAX_BASE + 1))
    elif delta != b"":
        failures += 1
        print("%-14s дельта %d байт вместо нуля" % ("длинная база", len(delta)))
    else:
        print("%-14s %10d %10d %10d %12s" % ("длинная база", base_len, target_len, len(delta), "совпало"))

    # Срез 50: предел вывода max_size. Эталон — delta_model с пределом: она
    # отвечает None, когда дельта не влезает; ядро отвечает нулевой длиной.
    header_max = "%-22s %10s %10s %10s %12s" % ("предел", "база", "цель", "max", "итог")
    print("")
    print(header_max)
    print("-" * len(header_max))
    for index, (name, base, target, limit) in enumerate(max_cases):
        base_len, target_len, delta = frames[len(cases) + 1 + index]
        model = vectors.delta_model(base, target, limit)
        problems = []
        if base_len != len(base) or target_len != len(target):
            problems.append("размеры кадра не совпали")
        if model is None:
            if delta != b"":
                problems.append("модель дельты не даёт, а ядро дало %d байт" % len(delta))
        else:
            if delta != model:
                problems.append("байты дельты расходятся с моделью (модель %d байт)" % len(model))
            try:
                applied = vectors.apply_delta(base, delta)
            except ValueError as error:
                applied = None
                problems.append("дельта не применяется: %s" % error)
            if applied is not None and applied != target:
                problems.append("после применения не совпало с целью")
        if problems:
            failures += 1
            print("%-22s %10d %10d %10d %12s" % (name, base_len, target_len, len(delta), "ПРОВАЛ"))
            for problem in problems:
                print("    %s" % problem)
        else:
            print("%-22s %10d %10d %10d %12s" % (name, base_len, target_len, len(delta), "совпало"))

    total = expected_frames
    print("")
    print("итого: %d из %d случаев без расхождений" % (total - failures, total))
    print("вердикт: %s" % ("PASS" if failures == 0 else "FAIL"))
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
