#!/usr/bin/env python3
"""Карта провалов харнесса: позиция символа F в выводе build/harness -> имя проверки.

Назначение: харнесс печатает только точки и F без имён; этот скрипт строит
ту же последовательность имён, что печатает харнесс, и называет провалы вслух.
Используется при разборе провалов и при постановке задач исполнителю.
"""
import importlib.util
import subprocess
import sys

ROOT = __file__.rsplit("/", 2)[0]


def load_vectors():
    spec = importlib.util.spec_from_file_location("vectors", ROOT + "/tools/vectors.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def check_names(vectors):
    names = []
    for group, _count in (("crc", 7), ("adler", 7)):
        names.extend("%s:%s" % (group, name) for name, *_ in vectors.VECTORS)
    names.extend("ofs:%d" % rel for rel in vectors.OFS_VECTORS)
    names.extend("sha1:%s" % name for name, _ in vectors.SHA1_VECTORS)
    names.extend("sha256:%s" % name for name, _ in vectors.SHA256_VECTORS)
    names.append("pack:assembly")
    names.extend("varint:%d" % value for value, _ in vectors.delta_vectors()["varint"])
    names.extend("copy:%d,%d" % (case[0], case[1]) for case in vectors.delta_vectors()["copy"])
    names.extend("emit:%d,%d" % (case[0], case[1]) for case in vectors.delta_vectors()["emit"])
    names.extend("insert:%d" % index for index in range(len(vectors.INSERT_CASES)))
    names.extend("flush:%d" % index for index in range(len(vectors.FLUSH_CASES)))
    names.extend("match:%d" % index for index in range(len(vectors.MATCH_CASES)))
    names.extend("match:block_%s" % limit for limit in (0, 15, 16, 32, 33, 64))
    names.extend("match:block_diff%d" % pos for pos in (0, 5, 15, 16, 17, 19, 31, 32))
    names.extend("chain:%s" % tag for tag in (
        "eq100", "eq258", "eq258b", "eq16", "eq15", "eq17", "eq20",
        "diff3", "diff5", "diff15", "diff16", "diff100", "diff257",
        "diff99", "diff19", "diff15b", "diff256", "nohash",
        "win32768", "win32769",
        "guard16", "guard15", "guard20", "guard_lastbyte",
        "guard258", "guard100"))
    names.extend(["match:guard_edge16"])
    names.extend(["match:guard_edge15"])
    names.extend(["match:guard_edge8"])
    names.extend(["match:guard_edge15_lastbyte"])
    names.extend("insert:guard_%s" % n for n in (1, 8, 9, 16))
    names.extend("hash:%d" % index for index in range(len(vectors.HASH_CASES)))
    names.extend("create:%s" % name for name, *_ in vectors.delta_cases())
    names.extend([
        "delta:limit",
        "delta:pack_entry",
        "delta:pack_trailer",
        "delta:gen_wrap",
        "delta:reuse_same_base",
        "dyn:not_worse",
        "dyn:limit15",
        "dyn:multi300",
        "dyn:lim300",
        "dyn:multi_empty",
    ])
    names.extend("inf:%s" % name for name, *_ in vectors.inflate_cases())
    names.extend([
        "roundtrip:empty",
        "roundtrip:tiny",
        "roundtrip:ones",
        "roundtrip:text",
        "roundtrip:skewed_dyn",
        "roundtrip:noise_dyn",
        "roundtrip:multi_dyn_text",
        "b64:empty",
        "b64:pad2",
        "b64:pad1",
        "b64:plain",
        "b64:long",
        "b64:bad_char",
        "b64:bad_len",
    ])
    # объектная модель: порядок как в секции OBJECT MODEL харнесса
    for vector in vectors.objmodel_vectors():
        names.extend("obj:%s:%s" % (vector["name"], check) for check in (
            "parse", "henc", "sha", "marks", "tree", "b2h", "h2b"))
    names.extend(["obj:ht0", "obj:ht5"])
    names.extend("obj:neg:%d" % index for index in range(len(vectors.OBJMODEL_BAD_HEADERS)))
    names.extend(["obj:badhex", "obj:upper", "obj:uctree", "obj:ucpar", "obj:ucend"])
    # ссылки: порядок как в секции REFS харнесса
    names.extend("refname:%d:%s" % (index, name.decode("ascii", "replace"))
                 for index, (name, _) in enumerate(vectors.refname_cases()))
    names.extend("loose:%s" % case["label"] for case in vectors.loose_ref_vectors())
    names.extend("short:%s" % name.decode("ascii", "replace")
                 for name, *_ in vectors.shortname_vectors())
    for case in vectors.packed_refs_vectors():
        names.extend("packed:%s:%d" % (case["label"], index)
                     for index in range(len(case["records"])))
        names.append("packed:%s:end" % case["label"])
    names.extend("idx:%s" % case["label"] for case in vectors.odb_idx_vectors())
    # деревья, теги, поиск: порядок как в секции ODB харнесса
    odb = vectors.odb_slice_vectors()
    for tree in odb["trees"]:
        label = tree["label"]
        names.extend("tree:%s:next:%s" % (label, entry["name"].decode("utf-8", "replace"))
                     for entry in tree["entries"])
        names.append("tree:%s:next_end" % label)
        names.extend("tree:%s:find:%s" % (label, entry["name"].decode("utf-8", "replace"))
                     for entry in tree["entries"])
        names.extend(["tree:%s:absent_same_len" % label, "tree:%s:absent_long" % label])
    for bad in odb["bad_trees"]:
        names.extend(["tree_bad:%s:next" % bad["label"], "tree_bad:%s:find" % bad["label"]])
    names.append("tree:truncated_tail")
    for tag in odb["tags"]:
        names.extend("tag:%s:%s" % (tag["name"], field) for field in ("object", "type", "tag"))
    names.extend("tagcase:%d:%s" % (index, case["keyword"].decode("ascii", "replace"))
                 for index, case in enumerate(odb["tag_cases"]))
    names.extend("idxfind:%d" % index for index in range(29))
    # чтение пака: порядок как в секции PACK READ харнесса
    pack = vectors.packread_vectors()
    names.extend("packhdr:%s" % case["note"] for case in pack["header_cases"])
    for item in pack["packs"]:
        for index, entry in enumerate(item["entries"]):
            names.append("pack:%s:hdr:%d:@%d" % (item["label"], index, entry["offset"]))
            if entry["base_kind"]:
                names.append("pack:%s:base:%d:@%d" % (item["label"], index, entry["offset"]))
    names.extend("packrec:%s" % case["note"] for case in pack["rec_cases"])
    names.extend("packofs:%s" % case["note"] for case in pack["ofs_cases"])
    names.extend("packref:%s" % case["note"] for case in pack["ref_cases"])
    # тела записей пака: порядок как в секциях PACK INFLATE / INFLATE_LIM / DELTA_APPLY
    pi = vectors.packinflate_vectors(pack)
    names.extend(["packbody:cursor_past_boundary", "packbody:cursor_at_boundary"])
    for item in pi["packs"]:
        for index, entry in enumerate(item["entries"]):
            names.append("packbody:%s:%d:len" % (item["label"], index))
            names.append("packbody:%s:%d:stream_end" % (item["label"], index))
            kind = "delta_to_git" if entry["base_index"] >= 0 else "body_equals_git"
            names.append("packbody:%s:%d:%s" % (item["label"], index, kind))
    for case in pi["lim_cases"]:
        names.extend(["inflim:%s" % case[0], "inflate_old:%s" % case[0]])
    names.extend("deltaapply:%s" % case[0] for case in pi["delta_cases"])
    names.append("deltaapply:insert_only_empty_base")
    # хранилище поверх драйвера ввода-вывода: порядок как в секции ODB IO харнесса
    io = vectors.odbio_vectors()
    recs = io["records"]
    names.append("odbio:store_loaded")
    names.extend(["odbio:open", "odbio:open_bad_line", "odbio:open_empty", "odbio:open_no_trailing_newline"])
    names.extend("odbio:get:%s" % rec["sha_hex"].decode() for rec in recs)
    names.extend("odbio:absent:%d" % index for index in range(len(io["absent"])))
    names.append("odbio:empty_object_len0")
    names.extend(["odbio:get_bad_index", "odbio:get_callback_refused",
                  "odbio:get_short_read", "odbio:get_capacity_small"])
    names.extend("odbio:put:%s" % rec["sha_hex"].decode() for rec in recs)
    names.extend(["odbio:put_bin", "odbio:put_idx"])
    names.extend("odbio:get_back:%s" % rec["sha_hex"].decode() for rec in recs)
    names.extend(["odbio:put_offset_mismatch", "odbio:put_bin_lie", "odbio:put_bin_refused",
                  "odbio:put_idx_refused", "odbio:put_type_0", "odbio:put_type_5", "odbio:put_null_request",
                  "odbio:put_big_offset"])
    names.extend("odbio:sha:%s" % rec["sha_hex"].decode() for rec in recs)
    names.append("odbio:sha_empty_blob")
    names.extend("odbio:sha_bad_type:%d" % index for index in range(len(io["neg_types"])))
    # хеш индекса: секция IDXHASH идёт в харнессе между ODB IO и HISTORY
    ih = vectors.idxhash_vectors(io)
    odbx = vectors.odb_slice_vectors()
    names.append("idxhash:guard_ready")
    names.extend(["idxhash:build_bad_line", "idxhash:build_table_small", "idxhash:store_build",
                  "idxhash:store_table", "idxhash:synth_build", "idxhash:synth_table"])
    names.extend("idxhash:find:%s" % case["note"] for case in ih["finds"])
    names.extend("idxhash:get:%s" % rec["sha_hex"].decode() for rec in recs)
    names.append("idxhash:get_empty_object")
    names.extend("idxhash:get_absent:%d" % index for index in range(len(io["absent"])))
    names.extend(["idxhash:get_callback_refused", "idxhash:get_short_read",
                  "idxhash:get_capacity_small", "idxhash:get_bad_index", "idxhash:get_foreign_table"])
    names.extend("idxhash:idx_find_s:%d:%s" % (index, case["note"])
                 for index, case in enumerate(odbx["idx"]["finds"]))
    names.extend("idxhash:tree_next_s:%s" % tree["label"] for tree in odbx["trees"])
    names.extend("idxhash:tree_next_s_bad:%s" % bad["label"] for bad in odbx["bad_trees"])
    # история: порядок как в секции HISTORY харнесса
    hist = vectors.history_vectors()
    names.extend(["hist:seen_new", "hist:seen_again", "hist:seen_other"])
    names.extend(["hist:seen_table_full", "hist:seen_collision", "hist:seen_null_request"])
    names.extend(["hist:pq_order", "hist:pq_equal_times_fifo", "hist:pq_full", "hist:pq_null_request"])
    names.extend(["hist:guard:parents", "hist:guard:seen", "hist:guard:pq"])
    names.extend("hist:time:%s" % case["note"] for case in hist["time_cases"])
    names.extend("hist:parents:%s" % case["note"] for case in hist["parent_cases"])
    for repo in hist["repos"]:
        for commit in repo["commits"]:
            names.extend(["hist:%s:parents_of:%s" % (repo["label"], commit["sha"]),
                          "hist:%s:time_of:%s" % (repo["label"], commit["sha"])])
    for repo in hist["repos"]:
        names.extend("hist:walk:%s:from:%s" % (repo["label"], start["label"]) for start in repo["starts"])
    # срез 11: обёртки для C, время с поясом, цель тега, префиксы SHA (секция CAPI)
    capi = vectors.capi_vectors(io, ih)
    names.append("capi:guard_ready")
    names.extend("capi:loose_s:%s" % case["label"] for case in vectors.loose_ref_vectors())
    for case in vectors.packed_refs_vectors():
        names.extend("capi:packed_s:%s:%d" % (case["label"], index) for index in range(len(case["records"])))
        names.append("capi:packed_s:%s:end" % case["label"])
    for index, case in enumerate(hist["parent_cases"]):
        # в петле: по точке на каждого родителя, затем точка конца перечисления
        names.extend("capi:parent_s:%d:%s:%d" % (index, case.get("note", "case"), parent)
                     for parent in range(len(case["expect"])))
        names.append("capi:parent_s_end:%d:%s" % (index, case.get("note", "case")))
    names.extend("capi:parent_s_real:%s" % repo["label"] for repo in hist["repos"])
    names.extend("capi:tag_field_s:%s:%s" % (tag["name"], field) for tag in odbx["tags"] for field in ("object", "type", "tag"))
    names.extend("capi:tag_field_s_case:%d" % index for index in range(len(odbx["tag_cases"])))
    names.extend("capi:short_name_s:%s" % name.decode("ascii", "replace") for name, *_ in vectors.shortname_vectors())
    names.extend("capi:ident:%d" % index for index in range(len(capi["ident"]["cases"])))
    names.extend("capi:ident_vs_old_time:%d" % index for index in range(len(hist["time_cases"])))
    names.extend("capi:tag_target:%d" % index for index in range(len(capi["tags"]["tags"])))
    names.append("capi:deref:build")
    names.extend("capi:deref:%d" % index for index in range(len(capi["tags"]["derefs"])))
    names.extend(["capi:deref:callback_refused", "capi:deref:capacity_small", "capi:deref:bad_index"])
    names.extend("capi:abbrev:%d" % index for index in range(len(capi["prefix"]["store_unique"])))
    names.extend("capi:abbrev_synth:%d" % index for index in range(len(capi["prefix"]["synth_unique"])))
    names.extend(["capi:abbrev:absent", "capi:abbrev:empty_index", "capi:abbrev:guard_hex",
                  "capi:prefix:edge_line", "capi:prefix:edge_prefix"])
    names.extend("capi:prefix:%d" % index for index in range(len(capi["prefix"]["store_prefix"])))
    names.extend("capi:prefix_synth:%d" % index for index in range(len(capi["prefix"]["synth_prefix"])))
    names.extend(["capi:prefix:too_short", "capi:prefix:not_hex", "capi:prefix:bad_index",
                  "capi:prefix:too_long", "capi:prefix:uppercase"])
    names.extend(["capi:guard:buf", "capi:guard:ident", "capi:guard:tag"])
    return names


def main():
    vectors = load_vectors()
    names = check_names(vectors)
    completed = subprocess.run([ROOT + "/build/harness"], capture_output=True)
    line = completed.stdout.decode(errors="replace").strip()
    if completed.returncode != len([ch for ch in line if ch == "F"]):
        print("ВНИМАНИЕ: код выхода %d не равен числу F" % completed.returncode)
    if len(line) != len(names):
        print("ВНИМАНИЕ: проверок в выводе %d, имён %d — карта сдвинута" % (len(line), len(names)))
    print("всего проверок: %d, провалов: %d, код выхода: %d" % (
        len(line), len([ch for ch in line if ch == "F"]), completed.returncode))
    for index, ch in enumerate(line):
        if ch == "F":
            print("  FAIL позиция %d: %s" % (index, names[index] if index < len(names) else "?"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
