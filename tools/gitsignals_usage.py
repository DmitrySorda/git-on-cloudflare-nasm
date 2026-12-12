#!/usr/bin/env python3
"""Разведка форм вызовов четырёх команд git в gitsignals.sh.

Скрипт разбирает gitsignals.sh (и подключённые им файлы, если они есть) и
печатает для каждой из команд check-ref-format, rev-parse, for-each-ref,
rev-list дословные формы вызова: флаги, что стоит аргументом (литерал,
переменная, подстановка команды, шаблон), как используется вывод (читается
ли stdout, важен ли код выхода) и что именно этим формам нужно от хранилища.

Ничего не выполняет и git не зовёт: только текст. Итог пишется в build/,
чтобы разведка была воспроизводимой, а не «посмотрел глазами».

Запуск:
    python3 tools/gitsignals_usage.py [--script PATH] [--out PATH]
"""

import argparse
import os
import re
import sys

# Срез 35: инструмент считает подкомандой ПЕРВОЕ НЕопционное слово после git,
# поэтому глобальные опции (-C, -c, --git-dir, --work-tree, --no-pager,
# --exec-path, -p, -P и прочие) больше не теряются: без этого строка 293
# «git -C "$REPO" -c init.defaultBranch=main init -q» и строка 4085
# «git -C "$REPO" -c user.name=gitsignals -c user.email=gs@localhost
# commit-tree …» не попадали в инвентарь вовсе, и число форм занижалось.
COMMANDS = ("check-ref-format", "rev-parse", "for-each-ref", "rev-list")

# Глобальные опции git, которые принимают значение СВЕРХ следующего слова.
GLOBAL_WITH_VALUE = ("-C", "-c", "--git-dir", "--work-tree", "--namespace",
                     "--exec-path", "--super-prefix", "--config-env",
                     "--list-cmds", "--attr-source")

# Подкоманды git, которые считаются вызовом. Список закрытый: иначе слова
# после `git` из текстов сообщений («git (gs_computed», «git fsck ──")
# попадали бы в инвентарь как команды.
KNOWN_COMMANDS = (
    "cat-file", "check-ref-format", "for-each-ref", "hash-object", "ls-tree",
    "log", "merge-base", "mktree", "commit-tree", "rev-list", "rev-parse",
    "show", "update-ref", "pack-refs", "fast-import", "count-objects", "fsck",
    "remote", "bundle", "fetch", "push", "gc", "init",
    "add", "branch", "checkout", "clone", "commit", "diff", "pull", "reset",
    "stash", "status", "symbolic-ref", "tag", "worktree", "rev-list",
)

# Что мини-гит умеет и чего нет. Печатается отдельным разделом:
# «не поддержано, потому что». Правится вместе с minigit.c.
# Срез 12 перевёл мини-гит на обёртки ядра и закрыл формы, которые в срезе 10
# стояли как «не поддержано»: %(objectname:short) (odb_shortest_unique),
# даты :raw/:unix (ident_time), %(*objectname)/%(*objecttype), <тег>^{tree},
# --points-at с тегами, --sort=taggerdate, rev-parse по сокращённому SHA
# (odb_find_prefix). Отложено по-прежнему: календарные форматы дат (пересчёт
# секунд — логика ядра), правило неоднозначности %(refname:short), список
# кандидатов в диагностике неоднозначного префикса.
SUPPORTED = {
    "check-ref-format": {
        "флаг --allow-onelevel": "нет: отказ 129 (в gitsignals нет)",
        "флаг --no-allow-onelevel": "нет: отказ 129 (в gitsignals нет)",
        "флаг --normalize": "нет: отказ 129 (в gitsignals нет)",
        "флаг --branch": "нет: отказ 129 (в gitsignals нет)",
        "имя ссылки": "да: ref_name_valid (правила check_refname_format без флагов)",
    },
    "rev-parse": {
        "--verify": "да",
        "имя из переменной": "да (разрешается тем же resolver)",
        "-q": "да (то же, что --quiet)",
        "--quiet": "да",
        "HEAD": "да (символический HEAD разрешается)",
        "полное имя ссылки refs/…": "да",
        "сокращённое имя (ветка/тег)": "да: refs/<имя>, refs/tags/<имя>, refs/heads/<имя>, "
                                       "refs/remotes/<имя>, refs/remotes/<имя>/HEAD",
        "полный 40 hex": "да",
        "<rev>^{tree}": "да: odb_resolve_deref + commit_tree_sha (коммит, дерево и "
                        "цепочка тегов; у блоба — отказ 129, текст git не повторён — срез 12)",
        "<rev>:<path>": "нет: отказ 129 (обхода дерева по пути в ядре нет)",
        "<rev>^{commit}": "нет: отказ 129 (разыменования по типу в ядре нет)",
        "сокращённый SHA": "да: odb_find_prefix (срез 12); неоднозначный префикс — 128, "
                           "но без списка кандидатов, его ядро не отдаёт",
        "--short": "нет: отказ 129 (в gitsignals нет)",
        "--abbrev-ref": "нет: отказ 129 (в gitsignals нет)",
        "--symbolic": "нет: отказ 129 (в gitsignals нет)",
    },
    "for-each-ref": {
        "--format=…": "да",
        "--count=…": "да",
        "--points-at=…": "да",
        "--sort=…": "да: refname, committerdate, creatordate, taggerdate и те же "
                    "с минусом (taggerdate — срез 12, ident_time по телу тега)",
        "шаблон с *": "да: * в конце и в середине",
        "шаблон-префикс": "да",
        "шаблон из переменной": "да: то же сопоставление",
        "поле %(refname)": "да",
        "поле %(refname:short)": "да: снятие префиксов refs/heads|tags|remotes, иначе refs/; "
                                "неоднозначные имена (heads/X и tags/X) не удлиняются — см. отчёт",
        "поле %(objectname)": "да",
        "поле %(objecttype)": "да",
        "поле %(creatordate)": "НЕТ: отказ 129 — печатает календарную дату, а пересчёт "
                               "секунд в дату это логика (функции ядра нет); работают "
                               "%(creatordate:raw) и %(creatordate:unix) — срез 12",
        "поле %(creatordate:raw)": "да: ident_time (секунды + пояс) — срез 12",
        "поле %(creatordate:unix) на теге": "да: ident_time по строке tagger — срез 12",
        "поле %(*objectname)": "да: tag_target/odb_resolve_deref (полное разыменование "
                               "цепочки тегов) — срез 12",
        "поле %(*objecttype)": "да: то же (тип итогового объекта) — срез 12",
        "поле %(objectname:short)": "да: odb_shortest_unique (правило core.abbrev=auto) — срез 12",
        "поле %(authorname) и прочие поля": "нет (в gitsignals нет)",
    },
    "rev-list": {
        "без опций": "да: hist_pq_push/hist_pq_pop",
        "стартовый коммит": "да: тот же resolver, что у rev-parse",
        "стартовый annotated тег": "да: odb_resolve_deref разыменовывает цепочку "
                                   "(тег на дерево/блоб git молча пропускает) — срез 12",
        "флаг --count": "да",
        "флаг --parents": "да: commit_next_parent",
        "флаг --max-count": "да",
        "флаг -n1": "да",
        "флаг -n": "да",
        "^<rev>": "да",
        "<a>..<b>": "да",
        "--topo-order": "нет: отказ 129 (в gitsignals нет)",
        "--date-order": "нет: отказ 129 (в gitsignals нет)",
        "--reverse": "нет: отказ 129 (в gitsignals нет)",
        "--objects": "нет: отказ 129 (в gitsignals нет)",
    },
}

# Покрытие срезом 12 (задача minigit-3): формы, которые в срезе 10 стояли
# как «не поддержано», и то, что по-прежнему ждёт функцию ядра. Печатается
# отдельным разделом; правится вместе с minigit.c и minigit/verify.sh.
CLOSED_12 = [
    ("%(objectname:short)",
     "odb_shortest_unique; сверено с git на 7/9/63 объектах, на коллизии "
     "7 hex (8-9 символов) — стенд 13"),
    ("%(creatordate:raw), %(creatordate:unix)",
     "ident_time: у коммита committer, у annotated tag tagger — стенды 10, 15"),
    ("%(taggerdate:raw), %(taggerdate:unix)",
     "ident_time по строке tagger; у не-тега поле пустое — стенд 15"),
    ("%(committerdate:raw)",
     "ident_time по строке committer; у тега поле пустое (тег не "
     "разыменовывается) — стенд 15"),
    ("%(*objectname), %(*objecttype)",
     "tag_target/odb_resolve_deref: полное разыменование цепочки тегов; у "
     "не-тега пусто — стенды 10, 14"),
    ("<тег>^{tree}",
     "odb_resolve_deref + commit_tree_sha: тег на коммит и тег на дерево — "
     "стенды 9, 14"),
    ("for-each-ref --points-at=<sha> с тегами",
     "остаётся ссылка, если цель — любой объект цепочки тегов (tag_target) — "
     "стенды 10, 14"),
    ("--sort=taggerdate и -taggerdate",
     "ident_time по телу тега; ссылки без даты — раньше всех (при минусе — "
     "позже всех), ничьи по имени — стенд 15"),
    ("rev-parse --verify <сокращённый> и <сокращённый>",
     "odb_find_prefix: однозначный — полный SHA, отсутствующий и короткий "
     "(< 4 hex) — как у git, неоднозначный — код 128 — стенд 13"),
    ("rev-list со стартом из annotated тега",
     "odb_resolve_deref: тег на коммит считается, тег на дерево/блоб git "
     "молча пропускает — стенды 11, 14"),
]

WAIT_KERNEL_12 = [
    ("%(creatordate), %(creatordate:short) и так же committerdate/taggerdate",
     "печатают календарную дату: пересчёт секунд+пояс в текст — логика, в C её "
     "писать нельзя; нужна функция ядра (запрос — в отчёте среза 12)"),
    ("%(refname:short) при одинаковом имени ветки и тега",
     "git удлиняет до heads/x и tags/x; правила в ядре нет (в C не пишем)"),
    ("список кандидатов в «error: short object ID … is ambiguous»",
     "odb_find_prefix отдаёт только число совпадений; нужна функция перечисления "
     "кандидатов (20 байт SHA + тип на каждого)"),
    ("точный текст git для <блоб>^{tree}",
     "у git две строки «error: … expected tree type …» и свой код; мини-гит "
     "отвечает «не поддержано» — нужен только текст, не ядро"),
]

STOP = "|;&\n)<>"


def read(path):
    with open(path, "r", encoding="utf-8", errors="replace") as handle:
        return handle.read()


def find_sourced(text, base):
    """Файлы, подключённые через source/. — разведка должна их видеть."""
    found = []
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        for prefix in ("source ", ". "):
            if stripped.startswith(prefix):
                target = stripped[len(prefix):].strip().split()[0].strip("'\"")
                if "$" in target:
                    continue
                path = target if os.path.isabs(target) else os.path.join(base, target)
                if os.path.isfile(path):
                    found.append(os.path.abspath(path))
    return found


def join_continuations(text):
    """Склеивает строки с обратным слешем: вызов может быть разбит на строки."""
    out = []
    buffer = ""
    for line in text.splitlines():
        if line.rstrip().endswith("\\"):
            buffer += line.rstrip()[:-1] + " "
            continue
        out.append(buffer + line)
        buffer = ""
    if buffer:
        out.append(buffer)
    return out


def call_end(text, start):
    """Конец аргументов команды: до оператора верхнего уровня.

    Кавычки, $() и ${} считаются вложенными; ')' на нулевой вложенности —
    закрывающая скобка внешней подстановки, тоже конец аргументов.
    Переадресация (> <) — конец аргументов: её разбирает context().
    """
    i = start
    quote = ""
    depth = 0
    while i < len(text):
        char = text[i]
        if quote:
            if char == "\\" and quote == '"':
                i += 2
                continue
            if char == quote:
                quote = ""
            i += 1
            continue
        if char in "'\"":
            quote = char
            i += 1
            continue
        if char == "\\":
            i += 2
            continue
        if char == "$" and i + 1 < len(text) and text[i + 1] in "({":
            depth += 1
            i += 2
            continue
        if depth:
            if char in "({":
                depth += 1
            elif char in ")}":
                depth -= 1
            i += 1
            continue
        if char in "<>":
            # 2>file, 1>>file: номер дескриптора — не аргумент команды.
            if i > start and text[i - 1].isdigit() and (i - 1 == start or text[i - 2].isspace()):
                return i - 1
            return i
        if char in STOP:
            return i
        i += 1
    return i


def split_words(text):
    """Слова команды с сохранением исходного написания (для дословной формы)."""
    words = []
    current = ""
    quote = ""
    i = 0
    while i < len(text):
        char = text[i]
        if quote:
            current += char
            if char == "\\" and quote == '"' and i + 1 < len(text):
                current += text[i + 1]
                i += 2
                continue
            if char == quote:
                quote = ""
            i += 1
            continue
        if char in "'\"":
            quote = char
            current += char
            i += 1
            continue
        if char == "$" and i + 1 < len(text) and text[i + 1] == "(":
            depth = 0
            while i < len(text):
                if text[i] == "$" and i + 1 < len(text) and text[i + 1] == "(":
                    depth += 1
                    current += text[i]
                    i += 1
                    current += text[i]
                    i += 1
                    continue
                if text[i] == ")":
                    depth -= 1
                    current += text[i]
                    i += 1
                    if depth <= 0:
                        break
                    continue
                current += text[i]
                i += 1
            continue
        if char.isspace():
            if current:
                words.append(current)
                current = ""
            i += 1
            continue
        current += char
        i += 1
    if current:
        words.append(current)
    return words


def classify(word):
    """Класс аргумента: литерал, переменная, подстановка команды, шаблон."""
    plain = word
    if (len(plain) > 1 and plain[0] == plain[-1] and plain[0] in "'\""):
        plain = plain[1:-1]
    if "$(" in plain or "`" in plain:
        return "подстановка команды"
    if "$" in plain:
        literal = plain.split("$")[0].strip("'\"")
        if literal:
            return "литерал + переменная"
        if re.match(r"^\$\{[A-Za-z_][A-Za-z0-9_]*\[", plain):
            return "элемент массива"
        match = re.match(r"\$\{?[A-Za-z_][A-Za-z0-9_]*\}?(.*)$", plain)
        if match and match.group(1):
            return "переменная + суффикс"
        return "переменная"
    if "*" in plain or "?" in plain:
        return "шаблон с *"
    return "литерал"


def context(text, start, end):
    """Как используется вывод и код выхода."""
    line_start = text.rfind("\n", 0, start) + 1
    prefix = text[line_start:start]
    suffix = text[end:].split("\n", 1)[0]
    notes = []
    reads = False
    start = suffix.lstrip()
    if start.startswith("|") and not start.startswith("||"):
        stage = start[1:].strip().split("|")[0].strip().rstrip(");")
        notes.append("stdout в конвейер (| %s)" % stage)
        reads = True
    if "< <(" in prefix:
        notes.append("stdout читается построчно (process substitution)")
        reads = True
    elif "<(" in prefix:
        notes.append("stdout читается (process substitution)")
        reads = True
    elif "$(" in prefix:
        notes.append("stdout читается ($( ))")
        reads = True
    if not reads:
        stdout_target = None
        stderr_target = None
        pipe = len(suffix)
        for mark in ("|", ";"):
            where = suffix.find(mark)
            if where >= 0:
                pipe = min(pipe, where)
        for token in suffix[:pipe].split():
            if token.startswith("2>"):
                stderr_target = token[2:]
            elif token.startswith("1>"):
                stdout_target = token[2:]
            elif token.startswith(">"):
                stdout_target = token[1:]
        if stdout_target == "/dev/null":
            notes.append("stdout в /dev/null")
        elif stdout_target:
            notes.append("stdout перенаправлен (%s)" % stdout_target)
        else:
            notes.append("stdout на терминал")
        if stderr_target == "/dev/null":
            notes.append("stderr в /dev/null")
    if suffix.strip().startswith("||"):
        notes.append("код выхода важен (||)")
    if prefix.strip().startswith("if ") or prefix.strip().startswith("if !"):
        notes.append("код выхода важен (if)")
    if "< <(" in prefix:
        notes.append("код выхода самой команды не проверяется")
    return "; ".join(notes) if notes else "?"


def git_calls(text):
    """Все вызовы git <подкоманда>: (позиция, конец, слова)."""
    calls = []
    i = 0
    while True:
        i = text.find("git", i)
        if i < 0:
            break
        before = text[i - 1] if i else "\n"
        after = text[i + 3] if i + 3 < len(text) else "\n"
        if (before.isalnum() or before in "_-/.$") or not after.isspace():
            i += 3
            continue
        line_start = text.rfind("\n", 0, i) + 1
        head = text[line_start:i].lstrip()
        if head.startswith("#"):
            i += 3
            continue
        end = call_end(text, i)
        words = split_words(text[i:end])
        calls.append((i, end, words))
        i = max(end, i + 3)
    return calls


def parse_call(words):
    """(подкоманда, глобальные опции, флаги, позиционные) или None.

    Подкоманда — первое НЕопционное слово после `git`. Глобальные опции перед
    ней сохраняются отдельным списком: по ним видно, с какой конфигурацией
    вызвана команда (-c init.defaultBranch=…, -c user.name=…). Опции из
    GLOBAL_WITH_VALUE съедают следующее слово как своё значение, остальные
    опции значения не имеют (-q, -p, -P, --no-pager, --bare …).
    """
    index = 1
    global_opts = []
    while index < len(words):
        word = words[index]
        if word.startswith("-") and word != "-":
            global_opts.append(word)
            if word in GLOBAL_WITH_VALUE and index + 1 < len(words):
                global_opts.append(words[index + 1])
                index += 2
                continue
            index += 1
            continue
        break
    if index >= len(words) or words[index] not in KNOWN_COMMANDS:
        return None
    command = words[index]
    flags = []
    positional = []
    index += 1
    while index < len(words):
        word = words[index]
        if word == "--":
            positional.extend(words[index + 1:])
            break
        if word.startswith("-") and word != "-":
            flags.append(word)
            index += 1
            continue
        positional.append(word)
        index += 1
    return command, global_opts, flags, positional


def features(command, flags, positional):
    """Что именно нужно от команды: список требований."""
    needed = []
    short_flags = [flag.split("=")[0] for flag in flags]
    if command == "check-ref-format":
        needed.append("имя ссылки")
        for flag in short_flags:
            needed.append("флаг " + flag)
    elif command == "rev-parse":
        for flag in short_flags:
            if flag in ("--verify", "-q", "--quiet"):
                needed.append(flag)
            else:
                needed.append("флаг " + flag)
        for arg in positional:
            plain = arg.strip("'\"")
            if plain == "HEAD":
                needed.append("HEAD")
            elif plain.endswith("^{tree}"):
                needed.append("<rev>^{tree}")
            elif plain.endswith("^{commit}"):
                needed.append("<rev>^{commit}")
            elif ":" in plain and not plain.startswith("refs/"):
                needed.append("<rev>:<path>")
            elif plain.startswith("refs/"):
                needed.append("полное имя ссылки refs/…")
            elif "*" in plain:
                needed.append("шаблон с *")
            elif plain.startswith("$"):
                needed.append("имя из переменной")
            else:
                needed.append("сокращённое имя (ветка/тег)")
    elif command == "for-each-ref":
        for flag in flags:
            for prefix in ("--format", "--sort", "--count", "--points-at"):
                if flag.startswith(prefix):
                    needed.append(prefix + ("=…" if prefix not in ("--format",) else "=…"))
                    break
            else:
                needed.append("флаг " + flag)
        for arg in positional:
            plain = arg.strip("'\"")
            if "*" in plain:
                needed.append("шаблон с *")
            elif plain.startswith("$"):
                needed.append("шаблон из переменной")
            elif plain.endswith("/"):
                needed.append("шаблон-префикс")
            else:
                needed.append("шаблон с *")
        for atom in format_atoms(flags):
            needed.append("поле " + atom)
    elif command == "rev-list":
        for flag in short_flags:
            needed.append("флаг " + flag)
        for arg in positional:
            plain = arg.strip("'\"")
            if ".." in plain:
                needed.append("<a>..<b>")
            elif plain.startswith("^"):
                needed.append("^<rev>")
            else:
                needed.append("стартовый коммит")
    return needed


def format_atoms(flags):
    """Поля %(...) из --format в порядке появления."""
    atoms = []
    for flag in flags:
        if not flag.startswith("--format"):
            continue
        text = flag.split("=", 1)[1] if "=" in flag else ""
        index = 0
        while True:
            start = text.find("%(", index)
            if start < 0:
                break
            end = text.find(")", start)
            if end < 0:
                break
            atom = text[start:end + 1]
            if atom not in atoms:
                atoms.append(atom)
            index = end + 1
    return atoms


def status_of(command, feature):
    return SUPPORTED[command].get(feature, "нет")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--script",
                        default=os.path.expanduser("~/Projects/gitsignals/gitsignals.sh"))
    parser.add_argument("--out", default="build/gitsignals_usage.log")
    args = parser.parse_args()

    lines = []

    def say(text=""):
        lines.append(text)
        print(text)

    if not os.path.isfile(args.script):
        print("нет файла %s" % args.script, file=sys.stderr)
        return 1

    base = os.path.dirname(os.path.abspath(args.script))
    script_text = read(args.script)
    sources = find_sourced(script_text, base)
    files = [(os.path.abspath(args.script), script_text)]
    for path in sources:
        files.append((path, read(path)))

    say("# Разведка: формы вызовов git в gitsignals.sh")
    say("файл: %s" % os.path.abspath(args.script))
    say("строк: %d" % len(script_text.splitlines()))
    if sources:
        say("подключённые файлы: %s" % ", ".join(sources))
    else:
        say("подключённые файлы: нет (source/. в скрипте не найдены)")

    by_command = {name: [] for name in COMMANDS}
    # Срез 35: ВСЕ вызовы (не только четыре разобранные команды) — по ним
    # считается инвентарь форм и видно, какие из них идут с -c.
    all_calls = []
    for path, text in files:
        joined = join_continuations(text)
        joined_text = "\n".join(joined)
        end_offsets = []
        offset = 0
        for line in joined:
            offset += len(line) + 1
            end_offsets.append(offset)

        def line_of(position, end_offsets=end_offsets, total=len(joined)):
            for number, end in enumerate(end_offsets, 1):
                if position < end:
                    return number
            return total

        for start, end, words in git_calls(joined_text):
            parsed = parse_call(words)
            if parsed is None:
                continue
            command, global_opts, flags, positional = parsed
            all_calls.append({
                "file": os.path.basename(path),
                "line": line_of(start),
                "command": command,
                "words": words,
                "global_opts": global_opts,
                "flags": flags,
                "positional": positional,
            })
            if command not in COMMANDS:
                continue
            by_command[command].append({
                "file": os.path.basename(path),
                "line": line_of(start),
                "words": words,
                "global_opts": global_opts,
                "flags": flags,
                "positional": positional,
                "context": context(joined_text, start, end),
            })

    say("")
    say("## Все подкоманды git (первое НЕопционное слово) — срез 35")
    say("  распознано вызовов: %d" % len(all_calls))
    counts = {}
    for call in all_calls:
        counts[call["command"]] = counts.get(call["command"], 0) + 1
    for command, count in sorted(counts.items(), key=lambda pair: -pair[1]):
        call_lines = sorted({call["line"] for call in all_calls
                             if call["command"] == command})
        say("  %-18s вызовов: %-3d строки %s"
            % (command, count,
               ", ".join(str(one) for one in call_lines[:12])))
    say("")
    say("## Вызовы с глобальными опциями (перед подкомандой)")
    with_globals = [call for call in all_calls if call["global_opts"]]
    with_c = [call for call in with_globals
              if "-c" in call["global_opts"] or "--config-env" in call["global_opts"]]
    say("  вызовов с опциями: %d, из них с -c/--config-env: %d"
        % (len(with_globals), len(with_c)))
    for call in with_c:
        say("    :%d  %s" % (call["line"],
                            " ".join(call["words"])[:150]))
    other = sorted({tuple(call["global_opts"]) for call in with_globals})
    for opts in other:
        say("  форма опций: %s" % " ".join(opts))

    say("")
    say("## Сводка по четырём разобранным командам")
    for command in COMMANDS:
        say("  %-18s вызовов: %d" % (command, len(by_command[command])))

    needed_all = {}
    for command in COMMANDS:
        calls = by_command[command]
        say("")
        say("## %s" % command)
        if not calls:
            say("  вызовов нет")
            needed_all[command] = set()
            continue
        shapes = {}
        for call in calls:
            key = " ".join(call["words"][1:])
            item = shapes.setdefault(key, {"count": 0, "lines": [], "calls": []})
            item["count"] += 1
            if len(item["lines"]) < 4:
                item["lines"].append("%s:%d" % (call["file"], call["line"]))
            item["calls"].append(call)
        say("  форм: %d, вызовов: %d" % (len(shapes), len(calls)))
        for number, (key, item) in enumerate(sorted(shapes.items(),
                                                    key=lambda pair: -pair[1]["count"]), 1):
            call = item["calls"][0]
            say("")
            say("  форма %d (×%d, строки %s):" % (number, item["count"],
                                                  ", ".join(item["lines"])))
            say("    git %s" % key)
            if call["flags"]:
                say("    флаги: %s" % " ".join(call["flags"]))
            else:
                say("    флаги: нет")
            if call["positional"]:
                for arg in call["positional"]:
                    say("    аргумент: %s — %s" % (arg, classify(arg)))
            else:
                say("    аргументы: нет")
            says = sorted({one["context"] for one in item["calls"]})
            say("    вывод/код: %s" % " | ".join(says))
            says = []
            for one in item["calls"]:
                says.extend(features(command, one["flags"], one["positional"]))
            seen = []
            for feature in says:
                if feature not in seen:
                    seen.append(feature)
            say("    требует: %s" % ", ".join(seen))
        collect = set()
        for call in calls:
            for feature in features(command, call["flags"], call["positional"]):
                collect.add(feature)
        needed_all[command] = collect

    say("")
    say("## Поля %(…) во всех вызовах for-each-ref")
    atoms = set()
    for call in by_command["for-each-ref"]:
        atoms.update(format_atoms(call["flags"]))
    for atom in sorted(atoms):
        say("  %s" % atom)
    if not atoms:
        say("  нет")

    say("")
    say("## Флаги по командам (уникальные)")
    for command in COMMANDS:
        flags = set()
        for call in by_command[command]:
            flags.update(flag.split("=")[0] + ("=<…>" if "=" in flag else "")
                         for flag in call["flags"])
        say("  %-18s %s" % (command, ", ".join(sorted(flags)) if flags else "нет"))

    say("")
    say("## Требования (объединение) и покрытие срезом 10")
    for command in COMMANDS:
        say("")
        say("  %s:" % command)
        if not needed_all.get(command):
            say("    требований нет")
            continue
        for feature in sorted(needed_all[command]):
            say("    %-34s %s" % (feature, status_of(command, feature)))

    say("")
    say("## Покрытие срезом 12 (задача minigit-3)")
    say("  закрыто — каждая форма сверена с git в minigit/verify.sh:")
    for name, how in CLOSED_12:
        say("    %s" % name)
        say("      %s" % how)
    say("")
    say("  ждёт функцию ядра (сейчас «не поддержано», код 129):")
    for name, why in WAIT_KERNEL_12:
        say("    %s" % name)
        say("      %s" % why)

    say("")
    say("## Что этим формам нужно от хранилища")
    say("  objects.idx/objects.bin — объекты (их пишет make_store.py)")
    say("  refs/heads/<имя>, refs/tags/<имя> — свободные файлы ссылок")
    say("  HEAD — символическая ссылка: файл 'ref: refs/heads/<имя>'")
    say("  refs.list — сводный файл сервера: '<sha>\\t<refname>\\n'")
    say("  packed-refs — упакованные ссылки; make_store.py его НЕ пишет,")
    say("               стенд делает 'git pack-refs --all' в копии репозитория")
    say("  refs/remotes/<имя>/… — сервер не пишет; стенд кладёт руками")

    out_path = args.out
    directory = os.path.dirname(out_path)
    if directory:
        os.makedirs(directory, exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines) + "\n")
    print("\nлог: %s" % out_path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
