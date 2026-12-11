#!/usr/bin/env python3
"""Покрытие машинных инструкций для функций модуля.

Знаменатель: адреса инструкций из objdump внутри границ символа.
Границы берутся так: метка NAME_end из таблицы символов, иначе размер символа
(st_size), иначе ближайший следующий символ по адресу. Так работают и объекты
от gcc (STT_FUNC с размером), и объекты от NASM (NOTYPE без размера).
Числитель: адреса инструкций, на которых сработал gdb во время прогона.
Порог: 100 процентов по каждой функции, иначе вердикт FAIL и код выхода 1.

Куски (--chunk, по умолчанию 800 инструкций на прогон) запускаются
одновременно: у каждого свой workdir (chunkNN), попадания объединяются.
Число одновременных прогонов — --jobs, по умолчанию min(ядер, 3): серия из
трёх gdb укладывается в лимит памяти 2400 МБ (замер в отчёте задачи).

Кэш покрытия (build/covcache.json рядом с бинарником, каталог build/ в
.gitignore):

- ключ функции — sha256 от байт её диапазона в бинарнике, её границ (адрес и
  размер входят в ключ: попадания — это адреса, после сдвига раскладки старый
  список непокрытых адресов недействителен), пути бинарника, sha256
  build/vectors.inc и sha256 build/harness.o;
- кэш действителен только для того же самого бинарника: другой путь бинарника
  даёт другие ключи, любое изменение любого слагаемого ключа — перевычисление;
- у функции хранится несколько ключей, поэтому откат правки снова попадает в
  кэш;
- при попадании ключа функция не попадает ни в один gdb-прогон, её покрытие
  берётся из кэша, в отчёте — пометка «из кэша»;
- --no-cache игнорирует существующий кэш и стирает файл, после прогона кэш
  пишется заново.
"""
import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor, as_completed

DISASM_RE = re.compile(r"^\s*([0-9a-f]+):\t")

CACHE_VERSION = 1
CACHE_NAME = "covcache.json"
DEFAULT_JOBS_MAX = 3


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


def run_chunks(binary, plan, workdir, jobs):
    """Запускает куски параллельно, у каждого свой каталог chunkNN.

    Возвращает объединение попаданий. Ошибка любого куска прерывает серию:
    остальные прогоны дожидаются завершения (gdb укладывается в свой
    таймаут), затем исключение первого сбойного куска поднимается наверх.
    """
    results = {}
    errors = []

    def worker(index, chunk_addresses):
        return index, collect_hits(
            binary, chunk_addresses, os.path.join(workdir, "chunk%02d" % index))

    with ThreadPoolExecutor(max_workers=max(1, min(jobs, len(plan)))) as pool:
        futures = [pool.submit(worker, index, chunk_addresses)
                   for index, chunk_addresses in plan]
        for future in as_completed(futures):
            try:
                index, chunk_hits = future.result()
            except BaseException as exc:  # SystemExit из collect_hits тоже
                errors.append(exc)
                continue
            results[index] = chunk_hits
    if errors:
        raise errors[0]
    hits = set()
    for index in sorted(results):
        hits |= results[index]
    return hits


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def read_load_segments(binary):
    """Возвращает [(виртуальный адрес, смещение в файле, размер)] для LOAD."""
    output = subprocess.run(
        ["readelf", "-lW", binary], capture_output=True, text=True, check=True,
    ).stdout
    segments = []
    for line in output.splitlines():
        fields = line.split()
        if len(fields) < 6 or fields[0] != "LOAD":
            continue
        try:
            offset = int(fields[1], 16)
            address = int(fields[2], 16)
            filesize = int(fields[4], 16)
        except ValueError:
            continue
        if filesize > 0:
            segments.append((address, offset, filesize))
    if not segments:
        raise SystemExit("в %s не найдено ни одного LOAD-сегмента" % binary)
    return segments


def read_range_bytes(binary, segments, start, size):
    """Читает байты диапазона [start, start+size) по адресам из файла."""
    data = bytearray()
    cursor = start
    remaining = size
    with open(binary, "rb") as handle:
        while remaining > 0:
            for address, offset, filesize in segments:
                if address <= cursor < address + filesize:
                    take = min(remaining, address + filesize - cursor)
                    handle.seek(offset + (cursor - address))
                    block = handle.read(take)
                    if len(block) != take:
                        raise SystemExit("не удалось прочитать %d байт по адресу 0x%x из %s" % (
                            take, cursor, binary))
                    data.extend(block)
                    cursor += take
                    remaining -= take
                    break
            else:
                raise SystemExit("адрес 0x%x не отображён на файл %s" % (cursor, binary))
    return bytes(data)


def function_key(binary, segments, start, size, vectors_sha, harness_sha):
    """Ключ кэша функции: диапазон, границы, бинарник, векторы, харнесс."""
    digest = hashlib.sha256()
    digest.update(b"coverage-key-1\0")
    digest.update(os.path.realpath(binary).encode("utf-8") + b"\0")
    digest.update(vectors_sha.encode("ascii") + b"\0")
    digest.update(harness_sha.encode("ascii") + b"\0")
    digest.update(("0x%x %d\0" % (start, size)).encode("ascii"))
    digest.update(read_range_bytes(binary, segments, start, size))
    return digest.hexdigest()


def load_cache(path):
    """Читает кэш; при любой порче возвращает пустой (кэш — не критерий)."""
    if not os.path.exists(path):
        return {}
    try:
        with open(path, encoding="utf-8") as handle:
            payload = json.load(handle)
    except (OSError, ValueError) as exc:
        print("кэш %s не прочитан (%s): перевычисление" % (path, exc), file=sys.stderr)
        return {}
    if payload.get("version") != CACHE_VERSION or not isinstance(payload.get("entries"), dict):
        print("кэш %s устарел или испорчен: перевычисление" % path, file=sys.stderr)
        return {}
    return payload["entries"]


def cache_lookup(entries, name, key, instruction_addresses):
    """Попадание кэша для функции или None.

    Запись принимается, только если инструкций столько же, сколько было, и
    все сохранённые покрытые адреса входят в текущий список адресов функции.
    """
    per_name = entries.get(name)
    if not isinstance(per_name, dict):
        return None
    entry = per_name.get(key)
    if not isinstance(entry, dict):
        return None
    covered = entry.get("covered")
    if entry.get("instructions_total") != len(instruction_addresses):
        return None
    if not isinstance(covered, list):
        return None
    try:
        addresses = {int(value, 16) for value in covered}
    except (TypeError, ValueError):
        return None
    if len(addresses) != len(covered):
        return None
    if not addresses <= set(instruction_addresses):
        return None
    return addresses


def store_cache_entry(entries, name, key, start, size, total, covered):
    per_name = entries.setdefault(name, {})
    per_name[key] = {
        "start": "0x%x" % start,
        "size": size,
        "instructions_total": total,
        "covered": ["0x%x" % address for address in sorted(covered)],
    }


def write_cache(path, entries):
    directory = os.path.dirname(path)
    if directory:
        os.makedirs(directory, exist_ok=True)
    payload = {"version": CACHE_VERSION, "entries": entries}
    temp_path = path + ".tmp"
    try:
        with open(temp_path, "w", encoding="utf-8") as handle:
            json.dump(payload, handle, ensure_ascii=False, indent=1)
        os.replace(temp_path, path)
    except OSError as exc:
        print("кэш %s не записан (%s)" % (path, exc), file=sys.stderr)


def build_report(binary, ranges, instructions, hits, cached_names=()):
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
        item = {
            "name": name,
            "start": "0x%x" % ranges[name][0],
            "size": ranges[name][1],
            "instructions_total": total,
            "instructions_covered": covered,
            "percent": round(100.0 * covered / total, 4),
            "uncovered": ["0x%x" % address for address in uncovered],
        }
        if name in cached_names:
            item["cached"] = True
        functions.append(item)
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
        mark = "  (из кэша)" if item.get("cached") else ""
        print("%-18s %8d %8d %8.2f%%%s" % (
            item["name"], item["instructions_total"], item["instructions_covered"], item["percent"], mark))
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
        # Пометка кэша — в колонке процента, а НЕ в имени функции
        percent = "%.2f%s" % (item["percent"], " (из кэша)" if item.get("cached") else "")
        lines.append("| `%s` | %d | %d | %s | %s |" % (
            item["name"], item["instructions_total"], item["instructions_covered"], percent, uncovered))
    lines.append("")
    lines.append("Итого: %d из %d инструкций, %.2f процента. Вердикт: **%s**." % (
        report["instructions_covered"], report["instructions_total"], report["percent"], report["verdict"]))
    lines.append("")
    with open(path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines))


def main():
    parser = argparse.ArgumentParser(description="покрытие машинных инструкций")
    parser.add_argument("binary", help="исполняемый файл с символами")
    parser.add_argument("--funcs", default="crc32_update,crc32_finish,adler32_update,ofs_delta_distance,sha1,deflate_fixed,hash_at,chain_insert,chain_find,chain_reset,lz_tokenize,lz_token_body,count_tokens,huff_lengths,huff_pick_min,huff_codes,build_clc,cost_fixed,cost_dynamic,emit_dynamic,emit_block,deflate_multi,deflate_dyn,deflate_dyn_lim,pack_header,pack_obj_header,pack_entry,pack_entry_delta,pack_trailer,delta_varint,delta_insert_instr,delta_copy_instr,delta_emit_copies,delta_flush_literals,delta_match_len,delta_hash4,delta_create,inflate,get_bits,huff_decode,inf_fast_build,inf_fast_decode,inf_peek,inf_skip,inf_fixed_tables,inf_stored,inf_copy_match,inf_dynamic_tables,sha256,b64_decode,obj_parse_header,obj_header_encode,sha_hex_to_bin,sha_bin_to_hex,commit_next_sha,commit_tree_sha,ref_name_valid,ref_parse_loose,ref_short_name,refs_next_packed,refs_find_packed,odb_idx_parse_line,tree_next_entry,tree_find_entry,tag_field,odb_idx_find,pack_read_header,pack_next_header,pack_read_ofs,pack_read_ref_delta,inflate_lim,pack_inflate_entry,delta_apply,odb_open,odb_get,odb_put,object_sha,odbio_sha1_2,odbio_sha1_block,odbio_put_dec,commit_next_parent,commit_committer_time,hist_seen,hist_pq_push,hist_pq_pop,odb_idx_hash_build,odb_idx_hash_find,odb_get_hashed,idxhash_slot,idx_line_end,odb_idx_find_s,tree_next_entry_s,odb_idx_hash_find_s,ref_parse_loose_s,refs_next_packed_s,commit_next_parent_s,tag_field_s,ref_short_name_s,ident_time,ident_calendar,tag_target,tag_target_s,odb_resolve_deref,odb_resolve_deref_s,odb_shortest_unique,odb_shortest_prefix,odb_prefix_candidates,odb_find_prefix,odb_idx_line_chk,inflate_lim_s,obj_parse_header_s,odb_gitidx_find,odb_gitidx_find_s,pack_read_header_s,pack_next_header_s,pack_read_ofs_s,pack_read_ref_delta_s,pack_inflate_entry_s,odb_gitidx_prefix_range,odb_gitidx_prefix_range_s,delta_varint_at,inflate_head_s,delta_varint_s",
                        help="список функций через запятую")
    parser.add_argument("--workdir", default="build", help="куда класть журнал gdb")
    parser.add_argument("--chunk", type=int, default=800,
                        help="инструкций на один gdb-прогон; 0 — всё одним прогоном")
    parser.add_argument("--jobs", type=int, default=min(os.cpu_count() or 1, DEFAULT_JOBS_MAX),
                        help="сколько кусков запускать одновременно (по умолчанию min(ядер, %d))" % DEFAULT_JOBS_MAX)
    parser.add_argument("--no-cache", action="store_true",
                        help="игнорировать и стереть кэш покрытия, перевычислить всё")
    parser.add_argument("--json-out", default="reports/coverage.json")
    parser.add_argument("--md-out", default="reports/coverage.md")
    parser.add_argument("--gate", action="store_true", help="код выхода 1 при покрытии ниже 100 процентов")
    args = parser.parse_args()

    wanted = [name.strip() for name in args.funcs.split(",") if name.strip()]
    ranges = read_function_ranges(args.binary, wanted)
    instructions = read_instructions(args.binary, ranges)
    addresses = sorted({address for values in instructions.values() for address in values})
    print("адресов под наблюдением: %d" % len(addresses))

    binary_dir = os.path.dirname(os.path.normpath(args.binary)) or "."
    cache_path = os.path.join(binary_dir, CACHE_NAME)
    vectors_path = os.path.join(binary_dir, "vectors.inc")
    harness_path = os.path.join(binary_dir, "harness.o")

    cache_available = os.path.exists(vectors_path) and os.path.exists(harness_path)
    entries = {}
    if args.no_cache:
        if os.path.exists(cache_path):
            os.remove(cache_path)
        print("кэш отключён (--no-cache), файл %s стёрт" % cache_path)
    elif cache_available:
        entries = load_cache(cache_path)
    if not cache_available:
        print("кэш не используется: нет %s или %s" % (vectors_path, harness_path), file=sys.stderr)
    keys = {}
    cached = {}
    uncached = []
    if cache_available:
        segments = read_load_segments(args.binary)
        vectors_sha = sha256_file(vectors_path)
        harness_sha = sha256_file(harness_path)
        for name in wanted:
            start, size = ranges[name]
            key = function_key(args.binary, segments, start, size, vectors_sha, harness_sha)
            keys[name] = key
            covered = None if args.no_cache else cache_lookup(entries, name, key, instructions[name])
            if covered is None:
                uncached.append(name)
            else:
                cached[name] = covered
    else:
        uncached = list(wanted)

    hits = set()
    for covered in cached.values():
        hits |= covered
    cached_address_count = sum(len(covered) for covered in cached.values())
    uncached_address_count = sum(len(instructions[name]) for name in uncached)
    if cached:
        print("из кэша: %d функций (%d покрытых адресов)" % (len(cached), cached_address_count))
        print("пересчёт: %d функций (%d адресов)" % (len(uncached), uncached_address_count))

    if not uncached:
        print("все функции из кэша: gdb не запускался")
    else:
        uncached_addresses = sorted(
            {address for name in uncached for address in instructions[name]})
        subset = {name: instructions[name] for name in uncached}
        if args.chunk and len(uncached_addresses) > args.chunk:
            chunks = chunk_by_count(subset, args.chunk)
            print("прогонов gdb: %d (чанк не больше %d инструкций)" % (len(chunks), args.chunk))
            plan = []
            for index, chunk in enumerate(chunks, 1):
                chunk_addresses = sorted(
                    {address for name in chunk for address in instructions[name]})
                print("прогон %d из %d: %d функций, %d адресов" % (
                    index, len(chunks), len(chunk), len(chunk_addresses)))
                plan.append((index, chunk_addresses))
            hits |= run_chunks(args.binary, plan, args.workdir, args.jobs)
        else:
            hits |= collect_hits(args.binary, uncached_addresses, args.workdir)

    report = build_report(args.binary, ranges, instructions, hits, cached)
    print_report(report)

    for path in (args.json_out, args.md_out):
        directory = os.path.dirname(path)
        if directory:
            os.makedirs(directory, exist_ok=True)
    with open(args.json_out, "w", encoding="utf-8") as handle:
        json.dump(report, handle, ensure_ascii=False, indent=2)
    write_markdown(report, args.md_out)

    if cache_available:
        for name in wanted:
            covered = {address for address in instructions[name] if address in hits}
            store_cache_entry(entries, name, keys[name], ranges[name][0], ranges[name][1],
                              len(instructions[name]), covered)
        write_cache(cache_path, entries)

    if args.gate and report["verdict"] != "PASS":
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
