#!/usr/bin/env python3
"""Счётчик вызовов функций ядра за прогон харнесса — инструмент оркестратора.

Зачем: гейт покрытия (tools/coverage.py --gate) ставит точку останова на
КАЖДУЮ инструкцию функции, поэтому его время ≈ число исполненных инструкций.
Дешевле всего измерить нагрев — поставить точки останова только на ВХОДЫ
функций и посчитать, сколько раз каждая позвана; умножив число вызовов на
число инструкций функции (по objdump), получить «всего инструкций» — оценку
работы, которую гейт обязан исполнить.

Как: gdb -batch -nx, internal breakpoints на адреса символов (вход функции),
stop() возвращает False (не останавливаться) и увеличивает счётчик в Python.
Прогон харнесса — один, весь вывод харнесса уходит в /dev/null.

Что печатает: таблицу «функция — вызовов — инструкций в функции — всего
инструкций (вызовы × инструкции)» и итоговую строку ВСЕГО. Таблицу можно
сравнивать до/после правки харнесса.

По умолчанию считаются функции слоёв среза 7–9 (HISTORY, мини-git, IDXHASH)
и функции нижних слоёв, которые эти слои гоняют в харнессе, — именно они
греют гейт. Список функций задаётся через --funcs через запятую.

Примеры:
    python3 tools/heat_count.py                     # слои среза 7–9
    python3 tools/heat_count.py --funcs odb_idx_find,odb_idx_parse_line
    python3 tools/heat_count.py --binary build/harness --timeout 1800
"""

import argparse
import json
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Функции слоёв среза 7–9 и функции нижних слоёв, которые эти слои гоняют:
# срез 7 — HISTORY (hist_seen, hist_pq_push, hist_pq_pop, commit_next_*),
# срез 8 — мини-git на ядре (odb_get, odb_idx_find, odb_idx_parse_line,
# tree_next_entry, tree_next_entry_s, tag_field, sha_hex_to_bin),
# срез 9 — IDXHASH (odb_idx_hash_build, odb_idx_hash_find, odb_get_hashed,
# odb_idx_find_s, odb_idx_hash_find_s).
DEFAULT_FUNCS = ",".join([
    # срез 7 — история коммитов
    "hist_seen", "hist_pq_push", "hist_pq_pop",
    "commit_next_sha", "commit_next_parent", "commit_committer_time",
    # срез 8 — ядро под мини-git
    "odb_idx_parse_line", "odb_idx_find", "odb_idx_find_s",
    "odb_get", "tree_next_entry", "tree_next_entry_s",
    "tag_field", "sha_hex_to_bin",
    # срез 9 — хеш индекса и обёртки
    "odb_idx_hash_build", "odb_idx_hash_find", "odb_idx_hash_find_s",
    "odb_get_hashed",
])

DISASM_RE = re.compile(r"^\s*([0-9a-f]+):\t")


def read_symbols(binary):
    """{имя: (адрес, размер)} по таблице символов (readelf -sW)."""
    output = subprocess.run(
        ["readelf", "-sW", binary], capture_output=True, text=True, check=True,
    ).stdout
    symbols = {}
    for line in output.splitlines():
        fields = line.split()
        if len(fields) < 8 or not fields[0].endswith(":"):
            continue
        try:
            address = int(fields[1], 16)
            size = int(fields[2], 10)
        except ValueError:
            continue
        name = fields[7]
        symbols.setdefault(name, (address, size))
    return symbols


def resolve_range(name, symbols, ordered_addresses):
    """(начало, длина, откуда взят конец) функции name; None, если нет символа."""
    if name not in symbols:
        return None
    start, size = symbols[name]
    end_symbol = symbols.get(name + "_end")
    if end_symbol is not None and end_symbol[0] > start:
        return (start, end_symbol[0] - start, "метка %s_end" % name)
    if size > 0:
        return (start, size, "размер символа")
    following = [address for address in ordered_addresses if address > start]
    if following:
        return (start, min(following) - start, "следующий символ")
    return None


def read_function_ranges(binary, wanted):
    symbols = read_symbols(binary)
    ordered_addresses = sorted({value[0] for value in symbols.values()})
    found = {}
    missing = []
    for name in wanted:
        resolved = resolve_range(name, symbols, ordered_addresses)
        if resolved is None:
            missing.append(name)
            continue
        start, size, source = resolved
        found[name] = (start, size, source)
    if missing:
        raise SystemExit("символы не найдены в %s: %s" % (binary, ", ".join(missing)))
    return found


def read_instruction_counts(binary, ranges):
    """Число инструкций внутри [start, start+size) каждой функции (objdump)."""
    output = subprocess.run(
        ["objdump", "-d", "--no-show-raw-insn", binary],
        capture_output=True, text=True, check=True,
    ).stdout
    counts = {name: 0 for name in ranges}
    ordered = sorted(ranges.items(), key=lambda item: item[1][0])
    for line in output.splitlines():
        match = DISASM_RE.match(line)
        if not match:
            continue
        address = int(match.group(1), 16)
        for name, (start, size, *_rest) in ordered:
            if start <= address < start + size:
                counts[name] += 1
                break
    for name, count in counts.items():
        if count == 0:
            raise SystemExit("у функции %s не найдено ни одной инструкции" % name)
    return counts


def write_gdb_script(path, binary, funcs, counts_path):
    """Скрипт gdb: internal breakpoint на вход каждой функции, счётчик, прогон."""
    lines = []
    lines.append("import gdb")
    lines.append("import json")
    lines.append("")
    lines.append("FUNCS = %r" % (funcs,))
    lines.append("BINARY = %r" % binary)
    lines.append("COUNTS = %r" % counts_path)
    lines.append("counts = {name: 0 for name in FUNCS}")
    lines.append("")
    lines.append("class Counter(gdb.Breakpoint):")
    lines.append("    def __init__(self, name):")
    lines.append("        self.name = name")
    lines.append("        gdb.Breakpoint.__init__(self, '*' + name, internal=True)")
    lines.append("")
    lines.append("    def stop(self):")
    lines.append("        counts[self.name] += 1")
    lines.append("        return False")
    lines.append("")
    lines.append("gdb.execute('set pagination off')")
    lines.append("gdb.execute('set confirm off')")
    lines.append("gdb.execute('file %s' % BINARY)")
    lines.append("for name in FUNCS:")
    lines.append("    Counter(name)")
    lines.append("gdb.execute('run > /dev/null')")
    lines.append("with open(COUNTS, 'w') as handle:")
    lines.append("    json.dump(counts, handle)")
    with open(path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines) + "\n")


def count_calls(binary, funcs, workdir, timeout):
    """Прогон харнесса под gdb; {функция: вызовов}."""
    os.makedirs(workdir, exist_ok=True)
    script_path = os.path.join(workdir, "heat_count.gdb.py")
    counts_path = os.path.join(workdir, "heat_counts.json")
    if os.path.exists(counts_path):
        os.remove(counts_path)
    write_gdb_script(script_path, binary, funcs, counts_path)
    started = time.time()
    try:
        completed = subprocess.run(
            ["gdb", "-batch", "-nx", "-x", script_path],
            capture_output=True, text=True, check=False, timeout=timeout,
        )
    except subprocess.TimeoutExpired:
        raise SystemExit(
            "gdb не уложился в %d с — прогон прерван; функции: %s"
            % (timeout, ", ".join(funcs)))
    elapsed = time.time() - started
    if not os.path.exists(counts_path):
        raise SystemExit(
            "gdb не записал %s: прогон не состоялся\n%s"
            % (counts_path, completed.stderr[-2000:]))
    with open(counts_path, encoding="utf-8") as handle:
        counts = json.load(handle)
    missing = [name for name in funcs if name not in counts]
    if missing:
        raise SystemExit("gdb не посчитал функции: %s" % ", ".join(missing))
    return counts, elapsed


def main():
    parser = argparse.ArgumentParser(
        description="вызовы функций ядра за прогон харнесса (gdb по входам)")
    parser.add_argument(
        "--binary", default=os.path.join(ROOT, "build", "harness"),
        help="исполняемый файл с символами (по умолчанию build/harness)")
    parser.add_argument(
        "--funcs", default=DEFAULT_FUNCS,
        help="список функций через запятую (по умолчанию — слои среза 7–9)")
    parser.add_argument(
        "--workdir", default=os.path.join(ROOT, "build"),
        help="куда класть скрипт gdb и счётчики (по умолчанию build)")
    parser.add_argument(
        "--timeout", type=int, default=1800,
        help="предел прогона gdb в секундах (по умолчанию 1800)")
    parser.add_argument(
        "--json-out", default=None,
        help="дополнительно записать таблицу в JSON")
    args = parser.parse_args()

    binary = args.binary
    if not os.path.exists(binary):
        raise SystemExit("нет файла %s — сначала make build" % binary)
    funcs = [name.strip() for name in args.funcs.split(",") if name.strip()]
    if not funcs:
        raise SystemExit("пустой список функций")
    if len(set(funcs)) != len(funcs):
        raise SystemExit("функции в списке повторяются")

    ranges = read_function_ranges(binary, funcs)
    instructions = read_instruction_counts(binary, ranges)
    counts, elapsed = count_calls(binary, funcs, args.workdir, args.timeout)

    rows = []
    total_calls = 0
    total_instructions = 0
    for name in funcs:
        calls = counts[name]
        size = instructions[name]
        total = calls * size
        rows.append({"function": name, "calls": calls,
                     "instructions": size, "total": total})
        total_calls += calls
        total_instructions += total

    width = max(len("функция"), max(len(row["function"]) for row in rows))
    print("прогон харнесса: %s; функций: %d; gdb: %.1f с" % (
        binary, len(funcs), elapsed))
    print("%-*s  %9s  %11s  %14s" % (
        width, "функция", "вызовов", "инструкций", "всего инструкций"))
    for row in rows:
        print("%-*s  %9d  %11d  %14d" % (
            width, row["function"], row["calls"], row["instructions"],
            row["total"]))
    print("%-*s  %9d  %11s  %14d" % (
        width, "ВСЕГО", total_calls, "", total_instructions))
    print("всего инструкций = сумма по функциям (вызовы × инструкции функции "
          "по objdump)")

    if args.json_out:
        with open(args.json_out, "w", encoding="utf-8") as handle:
            json.dump({"binary": binary, "elapsed": elapsed,
                       "calls": counts, "rows": rows,
                       "total_calls": total_calls,
                       "total_instructions": total_instructions},
                      handle, ensure_ascii=False, indent=2)
    return 0


if __name__ == "__main__":
    sys.exit(main())
