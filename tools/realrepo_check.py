#!/usr/bin/env python3
"""realrepo_check.py — сверка команд чтения мини-гита с git на НАСТОЯЩЕМ
репозитории (инструмент аудита оркестратора; стенд minigit/verify.sh гоняет
фикстуры, этот скрипт — живые данные: чужие даты, пояса, сообщения, имена).

Стороны:
  git — клон репозитория во временный каталог (оригинал не трогается);
  наш — хранилище формата сервера: ../git-on-cloudflare-native/tools/
        make_store.py + ссылки по формату сервера (refs/<имя> со строкой
        «<sha>\n», refs.list «<sha>\t<имя>\n», HEAD).

--extra-blobs N: добавить N синтетических блобов и по ссылке на каждый в ОБЕ
стороны (детерминированно). При десятках тысяч объектов среди 7-символьных
сокращений появляются коллизии — проверка правила сокращённого SHA в масштабе
и времени против git. На нашей стороне ссылки кладутся в packed-refs.

Использование:
  tools/realrepo_check.py <репозиторий> [--extra-blobs N] [--only <подстрока>]
Выход: строка на сверку (PASS/FAIL, время сторон), итог; код = число провалов.
"""
import argparse
import collections
import hashlib
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import time
import zlib

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
MINIGIT = REPO_ROOT / "build" / "minigit"
MAKE_STORE = (REPO_ROOT.parent / "git-on-cloudflare-native" / "tools"
              / "make_store.py")


def run(args, cwd=None, env=None, stdin=None, timeout=600):
    full_env = dict(os.environ)
    full_env["LC_ALL"] = "C"
    if env:
        full_env.update(env)
    return subprocess.run(args, cwd=cwd, env=full_env, input=stdin,
                          capture_output=True, timeout=timeout)


def git(repo, *args, stdin=None):
    return run(["git", "-C", str(repo)] + list(args), stdin=stdin)


def build_store(repo, dest):
    result = run([sys.executable, str(MAKE_STORE), str(repo), str(dest)])
    if result.returncode != 0:
        raise SystemExit("make_store.py: код %d\n%s" % (
            result.returncode, result.stderr.decode(errors="replace")))
    listing = git(repo, "for-each-ref", "--format=%(objectname) %(refname)")
    lines = []
    for line in listing.stdout.decode().splitlines():
        sha, name = line.split(" ", 1)
        path = dest / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(sha + "\n")
        lines.append("%s\t%s\n" % (sha, name))
    (dest / "refs.list").write_text("".join(lines))
    (dest / "HEAD").write_text((repo / ".git" / "HEAD").read_text())
    return len(lines)


def add_blobs(repo, store, count):
    idx_path = store / "objects.idx"
    end = 0
    for line in idx_path.read_text().splitlines():
        parts = line.split()
        end = max(end, int(parts[2]) + int(parts[3]))
    objects = repo / ".git" / "objects"
    entries = []
    with open(store / "objects.bin", "ab") as bodies:
        with open(idx_path, "a") as index:
            for number in range(count):
                body = ("scale blob %d %08x\n" % (
                    number, number * 2654435761 % 4294967296)).encode()
                raw = b"blob %d\0" % len(body) + body
                sha = hashlib.sha1(raw, usedforsecurity=False).hexdigest()
                (objects / sha[:2]).mkdir(exist_ok=True)
                (objects / sha[:2] / sha[2:]).write_bytes(zlib.compress(raw))
                index.write("%s 3 %d %d\n" % (sha, end, len(body)))
                bodies.write(body)
                end += len(body)
                entries.append(("refs/blobs/b%06d" % number, sha))
    listing = "".join("create %s %s\n" % item for item in entries)
    result = git(repo, "update-ref", "--stdin", stdin=listing.encode())
    if result.returncode != 0:
        raise SystemExit("git update-ref --stdin: код %d\n%s" % (
            result.returncode, result.stderr.decode(errors="replace")))
    entries.sort()
    with open(store / "packed-refs", "w") as packed:
        packed.write("# pack-refs with: peeled fully-peeled sorted \n")
        for name, sha in entries:
            packed.write("%s %s\n" % (sha, name))
    with open(store / "refs.list", "a") as summary:
        for name, sha in entries:
            summary.write("%s\t%s\n" % (sha, name))
    return entries


def commands(repo, extra):
    head_short = git(repo, "rev-parse", "--short", "HEAD").stdout.decode().strip()
    listing = git(repo, "for-each-ref", "--format=%(refname) %(*objectname)",
                  "refs/tags/")
    annotated = [line.split(" ")[0] for line in
                 listing.stdout.decode().splitlines()
                 if line.split(" ")[1:]][:1]
    tree_tag = None
    for name in annotated:
        probe = git(repo, "for-each-ref", "--format=%(*objecttype)",
                    name).stdout.decode().strip()
        if probe == "commit":
            tree_tag = name
    bloom = None
    if extra:
        # сокращение может удлиниться: берём то, что даёт сам git
        bloom = git(repo, "for-each-ref", "--format=%(objectname:short)",
                    extra[0][0]).stdout.decode().strip()
    items = [
        ("for-each-ref",),
        ("for-each-ref", "--format=%(refname) %(objectname) %(objecttype)"),
        ("for-each-ref", "--format=%(objectname:short)", "refs/heads/"),
        ("for-each-ref", "--format=%(objectname:short)", "refs/tags/"),
        ("for-each-ref", "--format=%(refname:short) %(objectname:short)"),
        ("for-each-ref", "--format=%(refname) %(creatordate:raw)"),
        ("for-each-ref", "--format=%(refname) %(creatordate:unix)"),
        ("for-each-ref", "--format=%(refname) %(committerdate:raw)"),
        ("for-each-ref", "--format=%(refname) %(taggerdate:raw)"),
        ("for-each-ref", "--format=%(refname) %(*objectname) %(*objecttype)"),
        ("for-each-ref", "--sort=committerdate", "--format=%(refname)"),
        ("for-each-ref", "--sort=-committerdate", "--count=1",
         "--format=%(refname)"),
        ("for-each-ref", "--sort=-committerdate", "--format=%(refname)",
         "refs/heads/"),
        ("for-each-ref", "--sort=creatordate", "--format=%(refname)"),
        ("for-each-ref", "--sort=-taggerdate", "--format=%(refname)"),
        ("for-each-ref", "--sort=taggerdate", "--sort=refname",
         "--format=%(refname)"),
        ("for-each-ref", "--points-at=HEAD", "--format=%(refname)"),
        ("rev-parse", "HEAD"),
        ("rev-parse", "--verify", "HEAD"),
        ("rev-parse", "--verify", head_short),
        ("rev-parse", head_short),
        ("rev-list", "--count", "HEAD"),
        ("rev-list", "HEAD"),
        ("rev-list", "--parents", "-n", "50", "HEAD"),
        ("check-ref-format", "refs/heads/main"),
    ]
    if tree_tag:
        items += [("rev-parse", tree_tag + "^{tree}"),
                  ("rev-list", "--count", tree_tag)]
    if bloom:
        items += [("rev-parse", "--verify", bloom),
                  ("for-each-ref", "--format=%(objectname:short)",
                   "refs/blobs/*"),
                  ("for-each-ref", "--format=%(refname) %(objectname:short)",
                   "refs/blobs/*")]
    return items


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("repo")
    parser.add_argument("--extra-blobs", type=int, default=0)
    parser.add_argument("--only", default="")
    args = parser.parse_args()
    if not MINIGIT.exists():
        print("нет %s (сначала make minigit)" % MINIGIT, file=sys.stderr)
        return 2
    if not MAKE_STORE.exists():
        print("нет %s" % MAKE_STORE, file=sys.stderr)
        return 2
    root = pathlib.Path(tempfile.mkdtemp(prefix="realrepo."))
    try:
        repo = root / "repo"
        cloned = run(["git", "clone", "-q", "--no-checkout", args.repo,
                      str(repo)])
        if cloned.returncode != 0:
            raise SystemExit(cloned.stderr.decode(errors="replace"))
        store = root / "store"
        refs = build_store(repo, store)
        extra = add_blobs(repo, store, args.extra_blobs) if args.extra_blobs else []
        objects = len((store / "objects.idx").read_text().splitlines())
        print("репозиторий %s: объектов %d, ссылок %d (из них синтетика %d)"
              % (args.repo, objects, refs + len(extra), len(extra)))
        lengths = collections.Counter()
        if extra:
            listing = git(repo, "for-each-ref", "--format=%(objectname:short)",
                          "refs/blobs/*")
            for line in listing.stdout.decode().splitlines():
                lengths[len(line)] += 1
            print("сокращения синтетики у git по длине: %s"
                  % dict(sorted(lengths.items())))
        fails = 0
        total_git = total_ours = 0.0
        for item in commands(repo, extra):
            label = " ".join(item)
            if args.only and args.only not in label:
                continue
            begin = time.perf_counter()
            theirs = git(repo, *item)
            theirs_time = time.perf_counter() - begin
            begin = time.perf_counter()
            ours = run([str(MINIGIT)] + list(item), env={"MINIGIT_DIR": str(store)})
            ours_time = time.perf_counter() - begin
            total_git += theirs_time
            total_ours += ours_time
            same = (ours.returncode == theirs.returncode
                    and ours.stdout == theirs.stdout
                    and ours.stderr == theirs.stderr)
            if same:
                print("PASS  %-78s наш %.3f с, git %.3f с"
                      % (label[:78], ours_time, theirs_time))
                continue
            fails += 1
            print("FAIL  %s" % label)
            print("      код: наш %d, git %d; время: наш %.3f с, git %.3f с"
                  % (ours.returncode, theirs.returncode, ours_time,
                     theirs_time))
            mine = ours.stdout.decode(errors="replace").splitlines()
            theirs_lines = theirs.stdout.decode(errors="replace").splitlines()
            if mine != theirs_lines:
                difference = [(i, a, b) for i, (a, b) in
                              enumerate(zip(mine, theirs_lines)) if a != b]
                print("      stdout: строк наш %d, git %d, разных %d"
                      % (len(mine), len(theirs_lines),
                         len(difference) + abs(len(mine) - len(theirs_lines))))
                for i, a, b in difference[:3]:
                    print("        строка %d: наш %r, git %r" % (i + 1, a, b))
            if ours.stderr != theirs.stderr:
                print("      stderr наш: %r" % ours.stderr.decode(errors="replace")[:200])
                print("      stderr git: %r" % theirs.stderr.decode(errors="replace")[:200])
        print("итог: сверок %s, провалов %d; время всех сверок: наш %.3f с, git %.3f с"
              % ("…" if args.only else "все", fails, total_ours, total_git))
        return fails
    finally:
        shutil.rmtree(root, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
