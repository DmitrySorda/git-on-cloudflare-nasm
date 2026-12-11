#!/usr/bin/env python3
"""bench_read.py — скорость мини-гита против git на командах чтения.

Инструмент владельца показателя «быстрее git»: одна таблица, один вердикт.
Гоняется оркестратором при приёмке каждого среза и по команде make bench-minigit.

Что меряет (медиана N прогонов, время процесса целиком — как видит потребитель):
  rev-parse HEAD, rev-list --count, for-each-ref (с сокращением и без),
  cat-file -t/-s/-p, cat-file --batch-check и --batch по ВСЕМ объектам.

Фикстуры:
  packed  — клон --repo (по умолчанию это дерево) с repack -ad + prune-packed;
  loose   — маленький репозиторий без паков (все объекты свободные);
  big     — синтетический ~1300 объектов с дельтами (глубина до 40).

Бюджеты (наш/git), нарушение — провал с кодом 1:
  точечные команды — 2.0x; --batch-check — 2.5x; --batch — 2.5x.

Использование:
  tools/bench_read.py [--binary PATH] [--repo PATH] [--runs N] [--json FILE]
  make bench-minigit
"""
import argparse
import json
import os
import random
import shutil
import statistics
import subprocess
import sys
import tempfile
import time

ENV = dict(os.environ, LC_ALL="C",
           GIT_AUTHOR_NAME="bench", GIT_AUTHOR_EMAIL="bench@invalid",
           GIT_COMMITTER_NAME="bench", GIT_COMMITTER_EMAIL="bench@invalid",
           GIT_AUTHOR_DATE="2023-11-15T01:15:00+0300",
           GIT_COMMITTER_DATE="2023-11-15T01:15:00+0300")

BUDGET = {"point": 2.0, "batch_check": 2.5, "batch": 2.5}


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, env=ENV, **kw)


def git(repo, *args, stdin=None):
    return run(["git", "-C", repo, *args], input=stdin)


def med(fn, runs):
    vals = []
    for _ in range(runs):
        t0 = time.perf_counter()
        fn()
        vals.append((time.perf_counter() - t0) * 1000.0)
    return statistics.median(vals)


def shas_of(repo):
    out = git(repo, "cat-file", "--batch-all-objects", "--batch-check").stdout
    return [l.split()[0] for l in out.decode().splitlines() if l.strip()]


def measure(binary, name, repo, runs):
    shas = shas_of(repo)
    data = "".join(s + "\n" for s in shas).encode()
    single = [
        ("rev-parse HEAD", ["rev-parse", "HEAD"], "point"),
        ("rev-list --count HEAD", ["rev-list", "--count", "HEAD"], "point"),
        ("for-each-ref refname+objectname",
         ["for-each-ref", "--format=%(refname) %(objectname)"], "point"),
        ("for-each-ref %(objectname:short)",
         ["for-each-ref", "--format=%(objectname:short)"], "point"),
        ("cat-file -t HEAD", ["cat-file", "-t", "HEAD"], "point"),
        ("cat-file -s HEAD", ["cat-file", "-s", "HEAD"], "point"),
        ("cat-file -p HEAD", ["cat-file", "-p", "HEAD"], "point"),
    ]
    bulk = [
        ("cat-file --batch-check (все)", ["cat-file", "--batch-check"], "batch_check"),
        ("cat-file --batch (все тела)", ["cat-file", "--batch"], "batch"),
    ]
    rows = []
    for label, args, kind in single:
        ours = med(lambda: subprocess.run([binary, "-C", repo] + args,
                                          capture_output=True, env=ENV), runs)
        theirs = med(lambda: git(repo, *args), runs)
        rows.append((label, ours, theirs, kind))
    for label, args, kind in bulk:
        ours = med(lambda: subprocess.run([binary, "-C", repo] + args,
                                          capture_output=True, env=ENV, input=data), runs)
        theirs = med(lambda: run(["git", "-C", repo] + args, input=data), runs)
        rows.append((label, ours, theirs, kind))
    return {"fixture": name, "objects": len(shas), "rows": rows}


def make_packed(repo, dest):
    run(["git", "clone", "-q", repo, dest])
    git(dest, "repack", "-adq")
    git(dest, "prune-packed")


def make_loose(dest):
    run(["git", "init", "-q", "-b", "main", dest])
    for i in range(40):
        with open(os.path.join(dest, "f%d.txt" % i), "w") as fh:
            fh.write(("line %d\n" % i) * (i + 1))
    git(dest, "add", "-A")
    git(dest, "commit", "-qm", "c1")


def make_big(dest, seed=3):
    run(["git", "init", "-q", "-b", "main", dest])
    random.seed(seed)
    for c in range(30):
        d = os.path.join(dest, "d%d" % (c % 6))
        os.makedirs(d, exist_ok=True)
        for f in range(40):
            with open(os.path.join(d, "f%d.txt" % f), "a") as fh:
                fh.write(" ".join(str(random.randrange(10 ** 6)) for _ in range(120)) + "\n")
        git(dest, "add", "-A")
        git(dest, "commit", "-qm", "c%d" % c)
    git(dest, "repack", "-adfq")
    git(dest, "prune-packed")


def report(results, budgets):
    fails = 0
    print("")
    print("| фикстура | команда | наш, мс | git, мс | наш/git | бюджет |")
    print("| --- | --- | ---: | ---: | ---: | ---: |")
    for res in results:
        for label, ours, theirs, kind in res["rows"]:
            ratio = ours / theirs if theirs else 0.0
            limit = budgets[kind]
            mark = "" if ratio <= limit else " ПРОВАЛ"
            if ratio > limit:
                fails += 1
            print("| %s | %s | %.2f | %.2f | %.2fx%s | %.1fx |" % (
                res["fixture"], label, ours, theirs, ratio, mark, limit))
    print("")
    total = sum(len(r["rows"]) for r in results)
    print("сверок бюджета: %d, провалов: %d" % (total, fails))
    return fails


def main():
    ap = argparse.ArgumentParser(description="скорость мини-гита против git")
    ap.add_argument("--binary", default=os.path.join("build", "minigit"))
    ap.add_argument("--repo", default=os.getcwd())
    ap.add_argument("--runs", type=int, default=5)
    ap.add_argument("--json", default="")
    args = ap.parse_args()
    binary = os.path.abspath(args.binary)
    if not os.access(binary, os.X_OK):
        print("нет бинарника %s — сначала make minigit" % binary, file=sys.stderr)
        return 2
    tmp = tempfile.mkdtemp(prefix="mgbench-")
    try:
        packed = os.path.join(tmp, "packed")
        make_packed(os.path.abspath(args.repo), packed)
        results = [measure(binary, "упакованный клон", packed, args.runs)]
        loose = os.path.join(tmp, "loose")
        make_loose(loose)
        results.append(measure(binary, "свободные объекты", loose, args.runs))
        big = os.path.join(tmp, "big")
        make_big(big)
        results.append(measure(binary, "крупный синтетический (дельты)", big, args.runs))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    fails = report(results, BUDGET)
    if args.json:
        with open(args.json, "w") as fh:
            json.dump({"runs": args.runs, "budgets": BUDGET,
                       "results": [{"fixture": r["fixture"], "objects": r["objects"],
                                    "rows": [{"command": l, "ours_ms": a, "git_ms": b,
                                              "ratio": (a / b if b else 0), "kind": k}
                                             for l, a, b, k in r["rows"]]} for r in results]},
                      fh, ensure_ascii=False, indent=1)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
