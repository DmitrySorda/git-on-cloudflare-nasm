#!/usr/bin/env python3
"""Фикстуры для стенда minigit: история как в срезе history-1 плюс ссылки.

Строит в каталоге, переданном аргументом:

  lin/    линейка из 6 коммитов, даты у всех РАВНЫ (порядок очереди)
  merge/  слияния: octopus с тремя родителями, две ветки в разных порядках,
          перекос часов (коммит с датой раньше родителя)
  hist/   60 коммитов по детерминированному расписанию, 5 слияний,
          5 боковых ветвей; ветки, annotated и lightweight теги,
          refs/remotes/origin/*, refs/signals/{snap,node,ct,archive,dct}/…
  fresh/  клон hist, у которого HEAD — символическая ссылка на
          несуществующую ветку (fresh branch)

Ссылки пишутся через git update-ref/symbolic-ref; системный git нужен только
стенду, мини-гит его не зовёт. Печатает строки «ключ значение» для сверок.
"""
import os
import shutil
import subprocess
import sys

IDENT = {
    "GIT_AUTHOR_NAME": "hist",
    "GIT_AUTHOR_EMAIL": "hist@example.invalid",
    "GIT_COMMITTER_NAME": "hist",
    "GIT_COMMITTER_EMAIL": "hist@example.invalid",
    "GIT_CONFIG_GLOBAL": "/dev/null",
    "GIT_CONFIG_SYSTEM": "/dev/null",
}


def run(args, cwd=None, env=None, data=None):
    done = subprocess.run(
        ["git"] + args, cwd=cwd, env=env, input=data, capture_output=True)
    if done.returncode != 0:
        raise RuntimeError("git %s: %s" % (
            " ".join(args), done.stderr.decode("utf-8", "replace")[:2000]))
    return done.stdout


class Repo(object):
    def __init__(self, path):
        self.path = path
        self.env = dict(os.environ)
        self.env.update(IDENT)
        os.makedirs(path, exist_ok=True)
        self.git("init", "-q", "-b", "main")

    def git(self, *args, data=None, when=None):
        env = dict(self.env)
        if when is not None:
            stamp = "%d +0000" % when
            env["GIT_AUTHOR_DATE"] = stamp
            env["GIT_COMMITTER_DATE"] = stamp
        return run(list(args), cwd=self.path, env=env, data=data)

    def commit(self, tree, parents, when, message):
        args = ["commit-tree", tree]
        for parent in parents:
            args += ["-p", parent]
        args += ["-m", message]
        return self.git(*args, when=when).strip().decode("ascii")

    def empty_tree(self):
        return self.git("mktree", data=b"").strip().decode("ascii")


def build_lin(root):
    """Линейная история из 6 коммитов, даты у всех равны."""
    repo = Repo(os.path.join(root, "lin"))
    tree = repo.empty_tree()
    when = 1000000000
    shas = []
    parents = []
    for index in range(6):
        sha = repo.commit(tree, parents, when, "L%d" % index)
        shas.append(sha)
        parents = [sha]
    repo.git("update-ref", "refs/heads/main", shas[-1])
    repo.git("symbolic-ref", "HEAD", "refs/heads/main")
    return {"head": shas[-1], "second": shas[2]}


def build_merge(root):
    """Слияния, octopus и перекос часов."""
    repo = Repo(os.path.join(root, "merge"))
    tree = repo.empty_tree()
    base = repo.commit(tree, [], 1000000000, "M base")
    first = repo.commit(tree, [base], 1000000100, "M first")
    second = repo.commit(tree, [base], 1000000100, "M second")
    side = repo.commit(tree, [base], 1000000150, "M side")
    merge_one = repo.commit(tree, [first, second], 1000000200,
                            "M merge first,second")
    merge_two = repo.commit(tree, [second, first], 1000000250,
                            "M merge second,first")
    octopus = repo.commit(tree, [merge_one, merge_two, side], 1000000300,
                          "M octopus")
    skew = repo.commit(tree, [octopus], 999999000, "M clock skew")
    repo.git("update-ref", "refs/heads/main", skew)
    repo.git("update-ref", "refs/heads/first", merge_one)
    repo.git("update-ref", "refs/heads/second", merge_two)
    repo.git("symbolic-ref", "HEAD", "refs/heads/main")
    return {"head": skew, "merge_one": merge_one, "second": second}


def schedule():
    out = []
    for index in range(60):
        value = (index * 7919 + (index * index * 131) % 1024
                 + (index * index * index) % 97) % 2000
        out.append(1500000000 + value)
    return out


def build_hist(root):
    """60 коммитов, пять слияний с боковыми ветвями."""
    repo = Repo(os.path.join(root, "hist"))
    tree = repo.empty_tree()
    when = schedule()
    position = [0]

    def take():
        value = when[position[0]]
        position[0] += 1
        return value

    chain = []
    tip = None
    merge_at = {15: 0, 25: 1, 35: 2, 45: 3, 49: 4}
    sides = {}
    for index in range(50):
        if index in merge_at:
            key = merge_at[index]
            parent = chain[10 * key + 3] if index > 10 * key else chain[0]
            for step in range(2):
                parent = repo.commit(tree, [parent], take(),
                                     "H side %d.%d" % (key, step))
            sides[key] = parent
        parents = [tip] if tip is not None else []
        if index in merge_at:
            parents = parents + [sides[merge_at[index]]]
        tip = repo.commit(tree, parents, take(), "H main %d" % index)
        chain.append(tip)
    repo.git("update-ref", "refs/heads/main", chain[-1])
    repo.git("symbolic-ref", "HEAD", "refs/heads/main")
    # боковые ветки на средние коммиты
    for index, name in ((10, "feature"), (20, "release"), (30, "topic/x")):
        repo.git("update-ref", "refs/heads/" + name, chain[index])
    # lightweight и annotated теги
    repo.git("tag", "light", chain[5])
    repo.git("tag", "-a", "-m", "annotated tag", "v1", chain[7])
    repo.git("tag", "-a", "-m", "annotated tag 2", "v2", chain[9])
    # refs/remotes и служебные пространства имён (как у gitsignals)
    repo.git("update-ref", "refs/remotes/origin/main", chain[-1])
    repo.git("update-ref", "refs/signals/snap/snap-1", chain[-1])
    repo.git("update-ref", "refs/signals/snap/snap-2", chain[40])
    repo.git("update-ref", "refs/signals/node/todo__1", chain[41])
    repo.git("update-ref", "refs/signals/ct/ctx__a", chain[42])
    repo.git("update-ref", "refs/signals/archive/todo__7", chain[43])
    repo.git("update-ref", "refs/signals/dct/ck1.a", chain[44])
    repo.git("update-ref", "refs/signals/dct/ck2.b", chain[45])
    return {"head": chain[-1], "mid": chain[20], "chain20": chain[20]}


def build_fresh(root):
    """Клон hist, у которого HEAD смотрит на несуществующую ветку."""
    source = os.path.join(root, "hist")
    path = os.path.join(root, "fresh")
    run(["clone", "-q", "--no-local", source, path])
    run(["symbolic-ref", "HEAD", "refs/heads/fresh-branch"], cwd=path)
    return {}


def main():
    if len(sys.argv) != 2:
        print("использование: mkfixture.py <каталог>", file=sys.stderr)
        return 2
    root = sys.argv[1]
    os.makedirs(root, exist_ok=True)
    # Фикстура строится с нуля: прежние каталоги (если есть) убираем, иначе
    # повторный запуск упадёт на существующих тегах и ссылках.
    for name in ("lin", "merge", "hist", "fresh"):
        target = os.path.join(root, name)
        if os.path.isdir(target):
            shutil.rmtree(target)
    lin = build_lin(root)
    merge = build_merge(root)
    hist = build_hist(root)
    build_fresh(root)
    for name, value in sorted(lin.items()):
        print("lin.%s %s" % (name, value))
    for name, value in sorted(merge.items()):
        print("merge.%s %s" % (name, value))
    for name, value in sorted(hist.items()):
        print("hist.%s %s" % (name, value))
    return 0


if __name__ == "__main__":
    sys.exit(main())
