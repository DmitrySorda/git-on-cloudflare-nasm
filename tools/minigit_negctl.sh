#!/usr/bin/env bash
# minigit_negctl.sh — негативные контроли стенда мини-гита (инструмент
# оркестратора при приёмке среза).
#
# 1. «Стенд умеет падать»: в КОПИИ minigit/verify.sh портится ожидание в
#    строке о созданном хранилище — падает хотя бы одна сверка (срез 33:
#    строка участвует в двух сверках, поэтому проверяется «упало ≥ 1»).
# 2. «Стенд видит сломанную обёртку»: в КОПИИ minigit/minigit.c портится одно
#    поле результата обёртки ядра (длина имени записи packed-refs меньше на
#    1), копия собирается теми же флагами и объектниками — стенд падает,
#    позиции провалов печатаются.
#
# Рабочее дерево не меняется: копии живут в build/negctl/. Копия стенда
# лежит в build/negctl/stand/minigit/ (рядом — символические ссылки на
# minigit.c и mkfixture.py), а «../git-on-cloudflare-native» от её корня —
# ссылка на дерево сервера (оттуда стенд берёт tools/make_store.py).
#
# Запускать В ОДИНОЧКУ: рабочая копия живёт в общем каталоге build/negctl, и
# параллельный прогон стенда или второй экземпляр контроля перезапишут журналы
# (ложный FAIL «провалов 0» видели 2026-12-12 при двух прогонах подряд).
#
# Использование: tools/minigit_negctl.sh
# Выход: PASS/FAIL по каждому контролю; код 0 — оба прошли.
set -uo pipefail

TOOLS=$(cd "$(dirname "$(readlink -f "$0")")" && pwd)
ROOT=$(cd "$TOOLS/.." && pwd)
BIN=$ROOT/build/minigit
WORK=$ROOT/build/negctl
LOG=$WORK/logs
rc_all=0

[ -x "$BIN" ] || { echo "FAIL  нет $BIN (сначала make minigit)" >&2; exit 2; }
rm -rf "$WORK"
mkdir -p "$LOG"

# Правка копии с контрольным числом вхождений: якорь должен быть ровно один.
mutate() { # файл-копия, что, чем, метка
    python3 - "$1" "$2" "$3" <<'PY'
import pathlib, sys
path, old, new = (pathlib.Path(sys.argv[1]), sys.argv[2], sys.argv[3])
text = path.read_text()
count = text.count(old)
if count != 1:
    print("якорь найден %d раз (нужен 1): %r" % (count, old), file=sys.stderr)
    raise SystemExit(3)
path.write_text(text.replace(old, new))
PY
    return $?
}

# ---------------------------------------------------------- контроль 2
echo "== контроль 2: сломанная обёртка (копия minigit.c) =="
mkdir -p "$WORK/src"
cp "$ROOT/minigit/minigit.c" "$WORK/src/minigit_negctl.c"
if ! mutate "$WORK/src/minigit_negctl.c" \
        '(size_t)packed.name_len, normalized, NULL, 0, 1);' \
        '(size_t)packed.name_len - 1, normalized, NULL, 0, 1);' \
        name_len; then
    echo "FAIL  контроль 2: якорь мутации не найден — обновите tools/minigit_negctl.sh"
    exit 2
fi
# Флаги и объектники — те же, что у make minigit. Строки вида «CFLAGS=-O0 -fno-pie»
# через eval подставлять НЕЛЬЗЯ (оболочка прочтёт это как «переменная и команда»):
# читаем построчно.
vars=$(make -C "$ROOT" -s --no-print-directory \
    --eval='print-vars: ; @echo "CC=$(CC)"; echo "CFLAGS=$(CFLAGS)"; echo "OBJS=$(OBJS)"' \
    print-vars) || vars=""
CC=$(printf '%s\n' "$vars" | sed -n 's/^CC=//p')
CFLAGS=$(printf '%s\n' "$vars" | sed -n 's/^CFLAGS=//p')
OBJS=$(printf '%s\n' "$vars" | sed -n 's/^OBJS=//p')
if [ -z "$CC" ] || [ -z "$CFLAGS" ] || [ -z "$OBJS" ]; then
    echo "FAIL  контроль 2: не получил CC/CFLAGS/OBJS из Makefile" >&2
    exit 2
fi
# Копия лежит не рядом с kernel.h — тот же каталог поиска, что у minigit.c.
( cd "$ROOT" && $CC $CFLAGS -Iminigit -o build/negctl/minigit_negctl \
    build/negctl/src/minigit_negctl.c $OBJS ) > "$LOG/build_negctl.log" 2>&1
if [ $? -ne 0 ]; then
    echo "FAIL  контроль 2: копия не собралась (журнал $LOG/build_negctl.log)"
    sed 's/^/      /' "$LOG/build_negctl.log" | head -20
    rc_all=1
else
    "$ROOT/minigit/verify.sh" "$WORK/minigit_negctl" > "$LOG/stand_negctl.log" 2>&1
    grep -E '^(PASS|FAIL): minigit:' "$LOG/stand_negctl.log" | head -1 \
        | sed 's/^/      /'
    # Сводка стенда тоже начинается с "FAIL: " — она не сверка, а итог.
    # Считаем только строки провалов сверок, иначе сводка приклеивается к счёту.
    bad=$(grep '^FAIL: ' "$LOG/stand_negctl.log" | grep -vc '^FAIL: minigit:')
    if grep -q '^FAIL: minigit:' "$LOG/stand_negctl.log" && [ "$bad" -ge 1 ]; then
        echo "PASS  контроль 2: стенд упал на сломанной обёртке — провалов $bad:"
        grep '^FAIL: ' "$LOG/stand_negctl.log" | cut -c1-110 | head -8 | sed 's/^/      /'
    else
        echo "FAIL  контроль 2: стенд НЕ увидел сломанную обёртку"
        rc_all=1
    fi
fi

# ---------------------------------------------------------- контроль 1
echo "== контроль 1: сломанное ожидание (копия verify.sh) =="
STAND=$WORK/stand
mkdir -p "$STAND/minigit"
cp "$ROOT/minigit/verify.sh" "$STAND/minigit/verify.sh"
rm -f "$STAND/minigit/mkfixture.py" "$STAND/minigit/minigit.c" "$WORK/git-on-cloudflare-native"
ln -s "$ROOT/minigit/mkfixture.py" "$STAND/minigit/mkfixture.py"
ln -s "$ROOT/minigit/minigit.c" "$STAND/minigit/minigit.c"
# Срез 41: стенд 48 зовёт tools/minigit_delta_probe.py от корня копии стенда —
# без этой ссылки контроль 1 валил бы ещё и стенд 48 (ложные 2 провала), а
# проверяется он на ОДНОМ испорченном ожидании стенда 20.
mkdir -p "$STAND/tools"
ln -s "$ROOT/tools/minigit_delta_probe.py" "$STAND/tools/minigit_delta_probe.py"
ln -s "$(cd "$ROOT/../git-on-cloudflare-native" && pwd)" "$WORK/git-on-cloudflare-native"
if ! mutate "$STAND/minigit/verify.sh" "'Initialized empty minigit'" "'Initialized empty minigitXX'" stand20_init; then
    echo "FAIL  контроль 1: якорь мутации не найден — обновите tools/minigit_negctl.sh"
    exit 2
fi
bash "$STAND/minigit/verify.sh" "$BIN" > "$LOG/stand_expect.log" 2>&1
grep -E '^(PASS|FAIL): minigit:' "$LOG/stand_expect.log" | head -1 | sed 's/^/      /'
# Сводка стенда тоже начинается с "FAIL: ": строка "FAIL: minigit: сверок N,
# провалов M" — это итог, а не сверка. Считаем только провалы сверок.
bad=$(grep '^FAIL: ' "$LOG/stand_expect.log" | grep -vc '^FAIL: minigit:')
if grep -q '^FAIL: minigit:' "$LOG/stand_expect.log" && [ "$bad" -ge 1 ]; then
    echo "PASS  контроль 1: испорчено ожидание — сверок упало $bad:"
    grep '^FAIL: ' "$LOG/stand_expect.log" | cut -c1-110 | head -4 | sed 's/^/      /'
else
    echo "FAIL  контроль 1: сверок упало $bad (ожидалась хотя бы 1)"
    rc_all=1
fi

echo "minigit_negctl: итог $([ "$rc_all" = 0 ] && echo OK || echo FAIL); журналы в build/negctl/logs"
exit $rc_all