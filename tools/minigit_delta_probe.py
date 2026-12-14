#!/usr/bin/env python3
# tools/minigit_delta_probe.py — срез 41 (долг C-5): разбор .pack ради
# проверки, что дельты читаются заголовком, а не полным телом.
#
# Считает по .pack файлу: объекты, дельты и сколько дельт начинаются
# блоком deflate BTYPE=0 (stored), длина которого больше --cap (по умолчанию
# 32). Именно такие дельты ядро inflate_head_s не пишет вовсе: предел
# вывода проверяется ДО записи stored-блока (code = -2, written = 0,
# inf_err = 9), и драйвер до среза 41 уходил в полный разбор тела.
#
# Запуск: minigit_delta_probe.py --pack <файл.pack> [--cap N] [--list]
# Вывод: строка «objects=<N> deltas=<M> stored_over_cap=<K>» (и подробности
# при --list: смещение дельты в паке, длина тела, длина stored-блока).
import argparse
import struct
import sys
import zlib


def first_block_stored_len(comp):
    """Длина первого stored-блока тела или None, если первый блок не stored."""
    if len(comp) < 3:
        return None
    btype = (comp[2] >> 1) & 3
    if btype != 0:
        return None
    if len(comp) < 7:
        return None
    ln, nln = struct.unpack_from('<HH', comp, 3)
    if (ln ^ 0xFFFF) != nln:
        return None
    return ln


def parse_pack(path):
    data = open(path, 'rb').read()
    if len(data) < 32 or data[:4] != b'PACK':
        raise SystemExit('не пак: %s' % path)
    ver, nobj = struct.unpack_from('>II', data, 4)
    pos = 12
    end = len(data) - 20
    out = []
    for i in range(nobj):
        entry_off = pos
        c = data[pos]
        pos += 1
        typ = (c >> 4) & 7
        size = c & 15
        shift = 4
        while c & 0x80:
            c = data[pos]
            pos += 1
            size |= (c & 0x7F) << shift
            shift += 7
        if typ == 6:
            c = data[pos]
            pos += 1
            while c & 0x80:
                c = data[pos]
                pos += 1
        elif typ == 7:
            pos += 20
        body = pos
        d = zlib.decompressobj()
        d.decompress(data[body:end])
        if not d.eof:
            raise SystemExit('поток записи %d не завершился' % i)
        consumed = (end - body) - len(d.unused_data)
        comp = data[body:body + consumed]
        pos = body + consumed
        out.append((entry_off, typ, size, comp))
    return ver, out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--pack', required=True)
    ap.add_argument('--cap', type=int, default=32)
    ap.add_argument('--list', action='store_true')
    args = ap.parse_args()
    _ver, entries = parse_pack(args.pack)
    deltas = [e for e in entries if e[1] in (6, 7)]
    over = []
    for (off, _typ, size, comp) in deltas:
        slen = first_block_stored_len(comp)
        if slen is not None and slen > args.cap:
            over.append((off, size, slen))
    print('objects=%d deltas=%d stored_over_cap=%d'
          % (len(entries), len(deltas), len(over)))
    if args.list:
        for (off, size, slen) in over:
            print('offset=%d delta_len=%d stored_len=%d' % (off, size, slen))
    return 0


if __name__ == '__main__':
    sys.exit(main())
