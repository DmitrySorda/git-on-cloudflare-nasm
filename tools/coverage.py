#!/usr/bin/env python3
"""Покрытие машинных инструкций для функций модуля.

Знаменатель: адреса инструкций из objdump внутри границ символа.
Границы берутся так: метка NAME_end из таблицы символов, иначе размер символа
(st_size), иначе ближайший следующий символ по адресу. Так работают и объекты
от gcc (STT_FUNC с размером), и объекты от NASM (NOTYPE без размера).
Числитель: адреса инструкций, на которых сработал gdb во время прогона.
Порог: 100 процентов по каждой функции, иначе вердикт FAIL и код выхода 1.
"""
import argparse
import json
import os
import re
import subprocess
import sys

DISASM_RE = re.compile(r"^\s*([0-9a-f]+):\t")


def read_symbols(binary):
    """Возвращает {имя: (адрес, размер)} по таблице символов."""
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
        found[name] = (start, size)
        print("границы %-16s 0x%x + %d байт (%s)" % (name, start, size, source))
    if missing:
        raise SystemExit("символы не найдены в %s: %s" % (binary, ", ".join(missing)))
    return found


def read_instructions(binary, ranges):
    output = subprocess.run(
        ["objdump", "-d", "--no-show-raw-insn", binary],
        capture_output=True, text=True, check=True,
    ).stdout
    per_function = {name: [] for name in ranges}
    ordered = sorted(ranges.items(), key=lambda item: item[1][0])
    for line in output.splitlines():
        match = DISASM_RE.match(line)
        if not match:
            continue
        address = int(match.group(1), 16)
        for name, (start, size) in ordered:
            if start <= address < start + size:
                per_function[name].append(address)
                break
    for name, addresses in per_function.items():
        if not addresses:
            raise SystemExit("у функции %s не найдено ни одной инструкции" % name)
    return per_function


def collect_hits(binary, addresses, workdir):
    os.makedirs(workdir, exist_ok=True)
    hits_path = os.path.join(workdir, "hits.json")
    script_path = os.path.join(workdir, "coverage.gdb.py")
    if os.path.exists(hits_path):
        os.remove(hits_path)
    lines = []
    lines.append("import gdb")
    lines.append("import json")
    lines.append("")
    lines.append("ADDRS = [%s]" % ", ".join("0x%x" % address for address in addresses))
    lines.append("BINARY = %r" % binary)
    lines.append("HITS = %r" % hits_path)
    lines.append("hits = set()")
    lines.append("")
    lines.append("class Recorder(gdb.Breakpoint):")
    lines.append("    def __init__(self, address):")
    lines.append("        gdb.Breakpoint.__init__(self, '*0x%x' % address)")
    lines.append("        self.address = address")
    lines.append("")
    lines.append("    def stop(self):")
    lines.append("        hits.add(self.address)")
    lines.append("        return False")
    lines.append("")
    lines.append("gdb.execute('set pagination off')")
    lines.append("gdb.execute('set confirm off')")
    lines.append("gdb.execute('file %s' % BINARY)")
    lines.append("for address in ADDRS:")
    lines.append("    Recorder(address)")
    lines.append("gdb.execute('run')")
    lines.append("with open(HITS, 'w') as handle:")
    lines.append("    json.dump(sorted(hits), handle)")
    with open(script_path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines) + "\n")
    completed = subprocess.run(
        ["gdb", "-batch", "-nx", "-x", script_path],
        capture_output=True, text=True, check=False, timeout=3600,
    )
    if not os.path.exists(hits_path):
        raise SystemExit("gdb не записал %s: прогон не состоялся\n%s" % (hits_path, completed.stderr[-2000:]))
    with open(hits_path, encoding="utf-8") as handle:
        return set(json.load(handle))


def chunk_by_count(instructions, limit):
    """Делит функции на последовательные группы по числу инструкций.

    Один gdb-прогон со всеми адресами упирается в таймаут: цена останова
    растёт с числом установленных breakpoint-объектов. Прогоны по группам
    дают то же множество попаданий — бинарник детерминирован.
    """
    ordered = sorted(instructions.items(), key=lambda item: len(item[1]))
    chunks = []
    current = []
    current_size = 0
    for name, addresses in ordered:
        if current and current_size + len(addresses) > limit:
            chunks.append(current)
            current = []
            current_size = 0
        current.append(name)
        current_size += len(addresses)
    if current:
        chunks.append(current)
    return chunks


def build_report(binary, ranges, instructions, hits):
    functions = []
    total_all = 0
    covered_all = 0
    for name in sorted(ranges, key=lambda item: ranges[item][0]):
        addresses = instructions[name]
        uncovered = [address for address in addresses if address not in hits]
        total = len(addresses)
        covered = total - len(uncovered)
        total_all += total
        covered_all += covered
        functions.append({
            "name": name,
            "start": "0x%x" % ranges[name][0],
            "size": ranges[name][1],
            "instructions_total": total,
            "instructions_covered": covered,
            "percent": round(100.0 * covered / total, 4),
            "uncovered": ["0x%x" % address for address in uncovered],
        })
    percent_all = round(100.0 * covered_all / total_all, 4)
    failed = [item["name"] for item in functions if item["instructions_covered"] != item["instructions_total"]]
    return {
        "binary": binary,
        "functions": functions,
        "instructions_total": total_all,
        "instructions_covered": covered_all,
        "percent": percent_all,
        "verdict": "PASS" if not failed and percent_all == 100.0 else "FAIL",
        "failed_functions": failed,
    }


def print_report(report):
    print("")
    print("%-18s %8s %8s %9s" % ("функция", "всего", "покрыто", "процент"))
    print("-" * 46)
    for item in report["functions"]:
        print("%-18s %8d %8d %8.2f%%" % (
            item["name"], item["instructions_total"], item["instructions_covered"], item["percent"]))
        for address in item["uncovered"]:
            print("    непокрытый адрес: %s" % address)
    print("-" * 46)
    print("итого: %d из %d инструкций, %.2f процента" % (
        report["instructions_covered"], report["instructions_total"], report["percent"]))
    print("вердикт: %s" % report["verdict"])


def write_markdown(report, path):
    lines = []
    lines.append("# Покрытие машинных инструкций")
    lines.append("")
    lines.append("Бинарник: `%s`" % report["binary"])
    lines.append("")
    lines.append("| Функция | Всего | Покрыто | Процент | Непокрытые адреса |")
    lines.append("| --- | ---: | ---: | ---: | --- |")
    for item in report["functions"]:
        uncovered = ", ".join(item["uncovered"]) if item["uncovered"] else "нет"
        lines.append("| `%s` | %d | %d | %.2f | %s |" % (
            item["name"], item["instructions_total"], item["instructions_covered"], item["percent"], uncovered))
    lines.append("")
    lines.append("Итого: %d из %d инструкций, %.2f процента. Вердикт: **%s**." % (
        report["instructions_covered"], report["instructions_total"], report["percent"], report["verdict"]))
    lines.append("")
    with open(path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


def main():
    parser = argparse.ArgumentParser(description="покрытие машинных инструкций")
    parser.add_argument("binary", help="исполняемый файл с символами")
    parser.add_argument("--funcs", default="crc32_update,crc32_finish,adler32_update,ofs_delta_distance,sha1,deflate_fixed,hash_at,chain_insert,chain_find,chain_reset,lz_tokenize,lz_token_body,count_tokens,huff_lengths,huff_pick_min,huff_codes,build_clc,cost_fixed,cost_dynamic,emit_dynamic,emit_block,deflate_multi,deflate_dyn,deflate_dyn_lim,pack_header,pack_obj_header,pack_entry,pack_entry_delta,pack_trailer,delta_varint,delta_insert_instr,delta_copy_instr,delta_emit_copies,delta_flush_literals,delta_match_len,delta_hash4,delta_create,inflate,get_bits,huff_decode,inf_fixed_tables,inf_stored,inf_copy_match,inf_dynamic_tables",
                        help="список функций через запятую")
    parser.add_argument("--workdir", default="build", help="куда класть журнал gdb")
    parser.add_argument("--chunk", type=int, default=800,
                        help="инструкций на один gdb-прогон; 0 — всё одним прогоном")
    parser.add_argument("--json-out", default="reports/coverage.json")
    parser.add_argument("--md-out", default="reports/coverage.md")
    parser.add_argument("--gate", action="store_true", help="код выхода 1 при покрытии ниже 100 процентов")
    args = parser.parse_args()

    wanted = [name.strip() for name in args.funcs.split(",") if name.strip()]
    ranges = read_function_ranges(args.binary, wanted)
    instructions = read_instructions(args.binary, ranges)
    addresses = sorted({address for values in instructions.values() for address in values})
    print("адресов под наблюдением: %d" % len(addresses))
    if args.chunk and len(addresses) > args.chunk:
        chunks = chunk_by_count(instructions, args.chunk)
        print("прогонов gdb: %d (чанк не больше %d инструкций)" % (len(chunks), args.chunk))
        hits = set()
        for index, chunk in enumerate(chunks, 1):
            chunk_addresses = sorted(
                {address for name in chunk for address in instructions[name]})
            print("прогон %d из %d: %d функций, %d адресов" % (
                index, len(chunks), len(chunk), len(chunk_addresses)))
            hits |= collect_hits(args.binary, chunk_addresses,
                                 os.path.join(args.workdir, "chunk%02d" % index))
    else:
        hits = collect_hits(args.binary, addresses, args.workdir)
    report = build_report(args.binary, ranges, instructions, hits)
    print_report(report)

    for path in (args.json_out, args.md_out):
        directory = os.path.dirname(path)
        if directory:
            os.makedirs(directory, exist_ok=True)
    with open(args.json_out, "w", encoding="utf-8") as handle:
        json.dump(report, handle, ensure_ascii=False, indent=2)
    write_markdown(report, args.md_out)

    if args.gate and report["verdict"] != "PASS":
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())