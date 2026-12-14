#!/usr/bin/env python3
"""Дифференциальный фаззинг inflate против стандартного zlib.

Драйвер tests/inffuzz.asm читает поток из stdin и пишет разжатое в stdout;
код выхода — код ошибки inf_err. Здесь генерируется корпус: границы stored
(0/1/65535/65536/70000), фиксированные блоки с байтами >= 144, длина 258,
перекрытия, смешанные последовательности блоков, случайные потоки всех
уровней (stored, фиксированные и динамические блоки) и крупный мультиблочный
поток. После шага 2 контракт: всякий поток, принимаемый zlib.decompress,
разжимается нашим кодом байт в байт. Расхождение или ненулевой код выхода —
провал с номером случая. Выход: ноль — все случаи сошлись.
"""
import random
import subprocess
import sys
import zlib

DRIVER = "build/inffuzz"
import importlib.util
spec = importlib.util.spec_from_file_location(
    "vectors", __file__.rsplit("/", 1)[0] + "/vectors.py")
if spec is None or spec.loader is None:      # проверка нужна и mypy (Optional), и рантайму
    raise ImportError("vectors.py не найден рядом с fuzz_inflate.py")
vectors = importlib.util.module_from_spec(spec)
spec.loader.exec_module(vectors)


def run_driver(stream):
    completed = subprocess.run(
        [DRIVER], input=stream, capture_output=True, timeout=60)
    return completed.returncode, completed.stdout


def stored_block(writer, data, final):
    writer.bit(1 if final else 0)
    writer.lsb(0, 2)
    writer.align()
    pos = 0
    while True:
        chunk = data[pos:pos + 65535]
        last = pos + len(chunk) >= len(data)
        writer.lsb(len(chunk), 16)
        writer.lsb((~len(chunk)) & 0xFFFF, 16)
        for byte in chunk:
            writer.lsb(byte, 8)
        pos += len(chunk)
        if last:
            return


def case_list():
    cases = []

    def add(name, stream, expect_err):
        cases.append((name, stream, expect_err))

    rng = random.Random(97201)      # свежий корпус, не как у исполнителя

    # границы stored на разных шаблонах
    for size in (0, 1, 2, 3, 65534, 65535, 65536, 70000):
        for pattern in ("zeros", "high", "rand"):
            if pattern == "zeros":
                data = bytes(size)
            elif pattern == "high":
                data = bytes((144 + (i * 7) % 112) & 0xFF for i in range(size))
            else:
                data = bytes(rng.randrange(256) for _ in range(size))
            add("stored_%d_%s" % (size, pattern), zlib.compress(data, 0), 0)

    # фиксированные и динамические блоки: высокий байт, длина 258, перекрытие;
    # после шага 2 всякий поток zlib обязан разжиматься байт в байт
    def zlib_case(name, data, level):
        add(name, zlib.compress(data, level), 0)

    high = bytes((144 + (i * 13) % 112) & 0xFF for i in range(400)) * 3
    zlib_case("fixed_high", high, 1)
    zlib_case("fixed_run258", b"\xfa" * 258 + b"\xfb" * 300, 1)
    zlib_case("fixed_overlap", bytes((i * 37) & 0xFF for i in range(64)) * 9, 1)
    zlib_case("dyn_high_6", high, 6)
    zlib_case("dyn_high_9", high, 9)

    # смешанная последовательность: stored, затем фиксированный, в одном потоке
    writer = vectors._BitWriter()
    stored_block(writer, b"MIXED-STORED-", False)
    writer.bit(1)
    writer.lsb(1, 2)
    for byte in b"\x90\x91\xfe\xff high":
        vectors._fixed_emit_literal(writer, byte)
    vectors._fixed_emit_match(writer, 9, 4)
    vectors._fixed_emit_literal(writer, 256)
    add("mixed_blocks",
        writer.stream(adler_of=b"MIXED-STORED-" + b"\x90\x91\xfe\xff high" + b"highhighh"), 0)

    # случайные потоки всех уровней — stored, фиксированные и динамические
    for index in range(30):
        size = rng.choice((0, 1, 7, 50, 300, 1500))
        spread = rng.choice(("any", "high", "low"))
        if spread == "any":
            data = bytes(rng.randrange(256) for _ in range(size))
        elif spread == "high":
            data = bytes(144 + rng.randrange(112) for _ in range(size))
        else:
            data = bytes(rng.randrange(97) for _ in range(size))
        add("rand%02d_l0" % index, zlib.compress(data, 0), 0)
        zlib_case("rand%02d_l1" % index, data, 1)
        zlib_case("rand%02d_l9" % index, data, 9)

    # крупный мультиблочный поток: много динамических блоков с переносом битов
    big = bytearray()
    for number in range(4000):
        big += b"record %04d: payload " % number + b"x" * (number % 37) + b"\n"
    zlib_case("big_multiblock", bytes(big), 9)
    return cases


def main():
    cases = case_list()
    failures = 0
    for name, stream, expect_err in cases:
        code, out = run_driver(stream)
        if expect_err == 0:
            reference = zlib.decompress(stream)
            if code != 0 or out != reference:
                failures += 1
                print("FAIL %s: код %d, байт %d (zlib: %d)" % (
                    name, code, len(out), len(reference)))
        elif code != expect_err:
            failures += 1
            print("FAIL %s: код %d, ожидался %d" % (name, code, expect_err))
    print("случаев: %d, провалов: %d" % (len(cases), failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
