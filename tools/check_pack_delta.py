#!/usr/bin/env python3
"""Проверка записи OFS_DELTA в паке через настоящий git.

Пак собран нашим ассемблером (tests/deltapackdump.asm): базовый объект, затем
запись типа 6 с расстоянием до базы и сжатой дельтой. Проверяется, что git
принимает пак (index-pack) и восстанавливает из него ровно целевой объект.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vectors


def blob_id(data):
    return hashlib.sha1(b"blob %d" % len(data) + b"\x00" + data, usedforsecurity=False).hexdigest()


def main():
    parser = argparse.ArgumentParser(description="проверка пака с дельтой")
    parser.add_argument("--in", dest="source", default="build/delta.pack")
    args = parser.parse_args()

    base, target = vectors.delta_pack_objects()
    with open(args.source, "rb") as handle:
        pack = handle.read()
    print("пак: %s (%d байт)" % (args.source, len(pack)))
    print("базовый объект: %s" % blob_id(base))
    print("целевой объект: %s" % blob_id(target))

    failures = []
    workdir = tempfile.mkdtemp(prefix="deltapack-")
    try:
        subprocess.run(["git", "init", "-q", workdir], check=True)
        indexed = subprocess.run(
            ["git", "-C", workdir, "index-pack", "--stdin"],
            input=pack, capture_output=True,
        )
        print("git index-pack: код %d" % indexed.returncode)
        if indexed.returncode != 0:
            failures.append("git не принял пак: %s" % indexed.stderr.decode("utf-8", "replace").strip())
        else:
            print("sha пака по git: %s" % indexed.stdout.decode().strip())
            for name, data in (("базовый", base), ("целевой", target)):
                shown = subprocess.run(
                    ["git", "-C", workdir, "cat-file", "blob", blob_id(data)],
                    capture_output=True,
                )
                if shown.returncode != 0:
                    failures.append("%s объект не восстанавливается: %s" % (
                        name, shown.stderr.decode("utf-8", "replace").strip()))
                elif shown.stdout != data:
                    failures.append("%s объект не совпал с ожидаемым (%d против %d байт)" % (
                        name, len(shown.stdout), len(data)))
                else:
                    print("%s объект восстановлен из пака, %d байт совпали" % (name, len(data)))
    finally:
        shutil.rmtree(workdir, ignore_errors=True)

    print("")
    if failures:
        for problem in failures:
            print("ПРОВАЛ: %s" % problem)
        print("вердикт: FAIL")
        return 1
    print("вердикт: PASS — git принял пак с дельтой и восстановил оба объекта")
    return 0


if __name__ == "__main__":
    sys.exit(main())
