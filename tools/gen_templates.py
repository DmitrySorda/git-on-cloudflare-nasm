#!/usr/bin/env python3
"""gen_templates.py — генерирует minigit/templates.h из шаблонов настоящего git.

Зачем: git init кладёт в новый репозиторий содержимое каталога шаблонов
(description, info/exclude, hooks/*.sample). Долг C-6: у мини-гита там были
короткие заглушки. Теперь шаблоны берутся у git НА СБОРКЕ и вшиваются в
бинарник байт в байт — жёсткой привязки к /usr/share в драйвере нет.

Каталог шаблонов ищется так (первый подошедший):
  1. --template-dir <путь>;
  2. $GIT_TEMPLATE_DIR;
  3. <dirname($(git --exec-path))>/share/git-core/templates — так шаблоны
     лежат в сборке git «из исходников» и в /usr/lib/git-core;
  4. /usr/share/git-core/templates, /usr/local/share/git-core/templates.

Если шаблонов на машине нет, генерируются ПРЕЖНИЕ заглушки мини-гита
(14 имён хуков + короткий текст), в шапку пишется отметка builtin-stubs,
а в stderr — предупреждение: сборка не падает, но расхождение названо.

Запуск: tools/gen_templates.py [--template-dir <путь>] [--out minigit/templates.h]
"""

import argparse
import os
import subprocess
import sys

# Имена и порядок хуков — те же четырнадцать, что у git 2.53.0. Нужны и в
# режиме заглушек: имена файлов остаются гитовскими.
HOOK_NAMES = [
    "applypatch-msg.sample",
    "commit-msg.sample",
    "fsmonitor-watchman.sample",
    "post-update.sample",
    "pre-applypatch.sample",
    "pre-commit.sample",
    "pre-merge-commit.sample",
    "pre-push.sample",
    "pre-rebase.sample",
    "pre-receive.sample",
    "prepare-commit-msg.sample",
    "push-to-checkout.sample",
    "sendemail-validate.sample",
    "update.sample",
]
# Заглушки прежних срезов — ровно те же байты, что писал драйвер до среза 30.
STUB_HOOK = b"""#!/bin/sh
#
# Sample hook created by minigit init.  git ships a full example script
# under this name; minigit creates the same name (and the same 0775
# permissions) with this short stub.
#
# To enable this hook, rename this file so that it does not end in
# ".sample".
exit 0
"""
STUB_DESCRIPTION = (
    b"Unnamed repository; edit this file 'description' to name the repository.\n"
)
STUB_EXCLUDE = b"""# git ls-files --others --exclude-from=.git/info/exclude
# Lines that start with '#' are comments.
# For a project mostly in C, the following would be a good set of
# exclude patterns (uncomment them if you want to use them):
# *.[oa]
# *~
"""


def find_templates(explicit):
    """Каталог шаблонов git или None. Возвращает (путь|None, список попыток)."""
    tried = []
    candidates = []
    if explicit:
        # Явно названный каталог — единственный кандидат: так проверяется и
        # режим заглушек (--template-dir /nonexistent).
        return (explicit, [explicit]) if os.path.isdir(explicit) else (None,
                                                                     [explicit])
    env = os.environ.get("GIT_TEMPLATE_DIR")
    if env:
        candidates.append(env)
    try:
        exec_path = subprocess.check_output(
            ["git", "--exec-path"], text=True, stderr=subprocess.DEVNULL).strip()
    except Exception:
        exec_path = ""
    if exec_path:
        candidates.append(
            os.path.join(os.path.dirname(exec_path), "share/git-core/templates"))
    candidates.append("/usr/share/git-core/templates")
    candidates.append("/usr/local/share/git-core/templates")
    for cand in candidates:
        tried.append(cand)
        if not os.path.isdir(cand):
            continue
        hooks = os.path.join(cand, "hooks")
        desc = os.path.join(cand, "description")
        if os.path.isdir(hooks) or os.path.isfile(desc):
            return cand, tried
    return None, tried


def read_bytes(path):
    with open(path, "rb") as f:
        return f.read()


def collect(tpl_dir):
    """Три части шаблона: description, info/exclude, список (имя, байты) хуков."""
    desc = b""
    path = os.path.join(tpl_dir, "description")
    if os.path.isfile(path):
        desc = read_bytes(path)
    exclude = b""
    path = os.path.join(tpl_dir, "info", "exclude")
    if os.path.isfile(path):
        exclude = read_bytes(path)
    hooks = []
    hooks_dir = os.path.join(tpl_dir, "hooks")
    if os.path.isdir(hooks_dir):
        for name in sorted(os.listdir(hooks_dir)):
            full = os.path.join(hooks_dir, name)
            if name.startswith(".") or not os.path.isfile(full):
                continue
            executable = 1 if (os.stat(full).st_mode & 0o111) else 0
            hooks.append((name, read_bytes(full), executable))
    return desc, exclude, hooks


def c_string_literal(data):
    """Байты как C-литерал: печатный ASCII как есть, прочее — \\ooo (3 цифры)."""
    out = []
    for byte in data:
        ch = chr(byte)
        if 0x20 <= byte <= 0x7E and ch not in ('"', "\\", "?"):
            out.append(ch)
        else:
            out.append("\\%03o" % byte)
    return "".join(out)


def emit_literal(name, data, indent="    "):
    """Литерал в несколько строк по 24 байта источника — читаемо и без сюрпризов."""
    lines = []
    chunk = []
    # Режем по исходным байтам, а не по длине литерала: так \\ooo не рвётся.
    step = 24
    for start in range(0, max(len(data), 1), step):
        piece = data[start:start + step]
        chunk.append("    " + '"' + c_string_literal(piece) + '"')
    if not chunk:
        chunk = ['    ""']
    lines.append("static const char %s[] =" % name)
    lines.extend(line for line in chunk)
    lines[-1] += ";"
    return "\n".join(lines)


def sanitize(name):
    return "".join(ch if ch.isalnum() else "_" for ch in name)


def generate(tpl_dir, tried):
    """Текст заголовка. tpl_dir=None — прежние заглушки."""
    header = []
    if tpl_dir is not None:
        desc, exclude, hooks = collect(tpl_dir)
        origin = tpl_dir
        stubs = 0
        note = "источник: шаблоны git %s" % tpl_dir
    else:
        desc = STUB_DESCRIPTION
        exclude = STUB_EXCLUDE
        hooks = [(name, STUB_HOOK, 1) for name in HOOK_NAMES]
        origin = "builtin-stubs"
        stubs = 1
        note = ("источник: ЗАГЛУШКИ (шаблоны git не найдены; попытки: %s)"
                % ", ".join(tried))
    header.append("/* Сгенерировано tools/gen_templates.py — НЕ ПРАВИТЬ РУКАМИ.")
    header.append(" *")
    header.append(" * " + note)
    header.append(" * хуков: %d, description: %d байт, info/exclude: %d байт"
                  % (len(hooks), len(desc), len(exclude)))
    header.append(" *")
    header.append(" * Заголовок включён один раз и только драйвером "
                  "(minigit/minigit.c). */")
    header.append("#ifndef MINIGIT_TEMPLATES_H")
    header.append("#define MINIGIT_TEMPLATES_H")
    header.append("")
    header.append('#define MINIGIT_TPL_ORIGIN "%s"' % origin)
    header.append("#define MINIGIT_TPL_BUILTIN_STUBS %d" % stubs)
    header.append("#define MINIGIT_TPL_HOOK_COUNT %d" % len(hooks))
    header.append("#define MINIGIT_TPL_DESCRIPTION_LEN %dUL" % len(desc))
    header.append("#define MINIGIT_TPL_EXCLUDE_LEN %dUL" % len(exclude))
    header.append("")
    header.append("/* Один файл шаблона: имя в каталоге шаблона, байты, длина и")
    header.append(" * исполняемость источника (у git права файла шаблона зависят от")
    header.append(" * неё: 0777 & ~umask или 0666 & ~umask). */")
    header.append("struct mg_tpl_file {")
    header.append("    const char *name;")
    header.append("    const char *data;")
    header.append("    unsigned long len;")
    header.append("    int exec;")
    header.append("};")
    header.append("")
    header.append("/* Отметка в бинарнике: по ней стенд видит, что вшито при сборке. */")
    # Объявление перед определением: символ нарочно внешний (стенд ищет его в
    # бинарнике по имени), а без объявления sparse просит сделать его static.
    header.append("extern const char minigit_templates_origin[];")
    header.append("const char minigit_templates_origin[] = "
                  '"minigit templates: %s";' % origin)
    header.append("")
    if tpl_dir is None:
        header.append(emit_literal("mg_tpl_stub_hook", STUB_HOOK))
        header.append("")
        header.append(emit_literal("mg_tpl_description", desc))
        header.append("")
        header.append(emit_literal("mg_tpl_exclude", exclude))
        header.append("")
        header.append("static const struct mg_tpl_file mg_tpl_hooks[] = {")
        for name in HOOK_NAMES:
            header.append('    { "%s", mg_tpl_stub_hook, %dUL, 1 },'
                          % (name, len(STUB_HOOK)))
        header.append("    { NULL, NULL, 0, 0 }")
        header.append("};")
    else:
        header.append(emit_literal("mg_tpl_description", desc))
        header.append("")
        header.append(emit_literal("mg_tpl_exclude", exclude))
        header.append("")
        table = []
        for idx, (name, data, executable) in enumerate(hooks):
            ident = "mg_tpl_hook_%02d_%s" % (idx, sanitize(name).rstrip("_"))
            header.append(emit_literal(ident, data))
            header.append("")
            table.append('    { "%s", %s, %dUL, %d },'
                         % (name, ident, len(data), executable))
        header.append("static const struct mg_tpl_file mg_tpl_hooks[] = {")
        header.extend(table)
        # NULL, а не 0: нулевой указатель в арифметике неявных приведений
        # (sparse: «Using plain integer as NULL pointer»).
        header.append("    { NULL, NULL, 0, 0 }")
        header.append("};")
    header.append("")
    header.append("#endif")
    header.append("")
    return "\n".join(header)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--template-dir", default=None,
                        help="каталог шаблонов git (иначе GIT_TEMPLATE_DIR и умолчания)")
    parser.add_argument("--out", default="minigit/templates.h")
    parser.add_argument("--quiet", action="store_true")
    args = parser.parse_args()
    tpl_dir, tried = find_templates(args.template_dir)
    text = generate(tpl_dir, tried)
    out = args.out
    old = None
    if os.path.exists(out):
        with open(out, "r", encoding="utf-8") as f:
            old = f.read()
    if old != text:
        os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
        with open(out, "w", encoding="utf-8") as f:
            f.write(text)
        action = "обновлён"
    else:
        action = "без изменений"
    if not args.quiet:
        if tpl_dir is None:
            print("gen_templates: ВНИМАНИЕ: шаблоны git не найдены (%s) — "
                  "вшиты заглушки" % ", ".join(tried), file=sys.stderr)
        print("gen_templates: %s (%s)" % (action, out))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
