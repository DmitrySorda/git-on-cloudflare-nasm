#!/bin/bash
# Контроль памяти для тяжёлых операций. Счётчик обвалов и правило — в docs/DEBTS.md E-9.
#
# Почему свой: ~/bin/mem-guard пишет журнал в ~/.dsh (в песочнице иногда только чтение),
# а здесь журнал и счётчик в рабочем дереве. Оба журнала пишутся, если доступны.
#
# Пороги по MemAvailable (МБ):
#   < 1500    — тяжёлые операции ЗАПРЕЩЕНЫ (код 2)
#   1500..2999 — только ОДНА тяжёлая операция, с timeout и ulimit
#   >= 3000   — можно, но с замером до и после
#
# Команды:
#   tools/memguard.sh status                     — память, счётчики, идущие тяжёлые процессы
#   tools/memguard.sh check                      — вердикт (код 2 — нельзя)
#   tools/memguard.sh run <метка> [сек] [--vmem МБ] -- команда...
#   tools/memguard.sh incident <что случилось>   — записать обвал (считается)
#
# run запускает команду через nice, ulimit -v (по умолчанию 2 ГБ) и timeout;
# до и после пишет MemAvailable; если есть /usr/bin/time — пишет пиковый RSS.
set -u
SELF=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$SELF/.." && pwd)
LOG=${MEMGUARD_LOG:-$ROOT/build/mem-guard.log}
INC=${MEMGUARD_INC:-$ROOT/build/incidents.log}
HOMELOG=${MEMGUARD_HOMELOG:-$HOME/.dsh/mem-guard.log}
HARD_MIN=${MEMGUARD_HARD_MIN:-1500}
SOFT_MIN=${MEMGUARD_SOFT_MIN:-3000}
VMEM_MB=${MEMGUARD_VMEM_MB:-2000}

avail_mb() { awk '/^MemAvailable:/ {printf "%d", $2 / 1024}' /proc/meminfo 2>/dev/null; }
ts() { date '+%Y-%m-%dT%H:%M:%S%z'; }

logline() {
    printf '%s\t%s\n' "$(ts)" "$*" >>"$LOG" 2>/dev/null || true
    [ -d "$(dirname "$HOMELOG")" ] && printf '%s\tMG %s\n' "$(ts)" "$*" >>"$HOMELOG" 2>/dev/null || true
}

inc_count() {
    if [ -f "$INC" ]; then grep -c '.' "$INC" 2>/dev/null || true; else echo 0; fi
}

heavy_running() {
    pgrep -a -f 'verify-minigit|minigit/verify\.sh|cc1 |clang-tidy|cppcheck|bench_read|bench_aarch64|make -C|flawfinder|shellcheck' 2>/dev/null | grep -vE 'memguard|pgrep' | head -5
}

cmd_status() {
    a=$(avail_mb)
    printf 'MemAvailable: %s МБ (запрет < %s, «по одной» < %s)\n' "$a" "$HARD_MIN" "$SOFT_MIN"
    printf 'обвалов записано: %s (%s)\n' "$(inc_count)" "$INC"
    h=$(heavy_running)
    if [ -n "$h" ]; then printf 'ВНИМАНИЕ: уже идут тяжёлые процессы:\n%s\n' "$h"; fi
    if [ "$a" -lt "$HARD_MIN" ]; then
        echo 'ВЕРДИКТ: НЕЛЬЗЯ — памяти меньше порога'; return 2
    fi
    if [ "$a" -lt "$SOFT_MIN" ]; then
        echo 'ВЕРДИКТ: ТОЛЬКО ПО ОДНОЙ с timeout и ulimit'; return 0
    fi
    echo 'ВЕРДИКТ: МОЖНО, но с замером до и после'
    return 0
}

cmd_check() {
    a=$(avail_mb)
    if [ "$a" -lt "$HARD_MIN" ]; then
        echo "ОТКАЗ: MemAvailable=$a МБ ниже порога $HARD_MIN — тяжёлые операции запрещены" >&2
        logline "BEFORE DENY avail=$a min=$HARD_MIN"
        return 2
    fi
    logline "BEFORE ALLOW avail=$a min=$HARD_MIN"
    return 0
}

cmd_run() {
    label=$1; shift
    secs=120
    vmem=$VMEM_MB
    if [ "${1-}" = '--vmem' ]; then
        vmem=$2; shift 2
    fi
    case "${1-}" in '' | --) ;; *)
        secs=$1; shift
        ;;
    esac
    [ "${1-}" = '--' ] && shift
    [ "$#" -gt 0 ] || {
        echo 'memguard: нет команды' >&2; return 2
    }
    cmd_check || return $?
    h=$(heavy_running)
    if [ -n "$h" ]; then
        echo 'ВНИМАНИЕ: параллельно идут тяжёлые процессы — правило «по одному»:' >&2
        echo "$h" >&2
        logline "HEAVY-RUNNING $label"
    fi
    a0=$(avail_mb)
    t0=$(date +%s)
    peak=''
    if [ -x /usr/bin/time ]; then
        (
            ulimit -v $((vmem * 1024)) 2>/dev/null || true
            exec nice -n 10 /usr/bin/time -f 'PEAK_KB=%M' -o "$ROOT/build/.memguard-peak" timeout "$secs" "$@"
        )
        rc=$?
        peak=$(sed -n 's/^PEAK_KB=//p' "$ROOT/build/.memguard-peak" 2>/dev/null | tail -1)
        rm -f "$ROOT/build/.memguard-peak"
    else
        (
            ulimit -v $((vmem * 1024)) 2>/dev/null || true
            exec nice -n 10 timeout "$secs" "$@"
        )
        rc=$?
    fi
    t1=$(date +%s)
    a1=$(avail_mb)
    logline "AFTER avail=$a1 before=$a0 label=$label secs=$((t1 - t0)) rc=$rc peak_kb=${peak:-?}"
    printf 'memguard: %s — %s с, пик %s КБ, MemAvailable %s -> %s МБ, код %s\n' "$label" "$((t1 - t0))" "${peak:-?}" "$a0" "$a1" "$rc" >&2
    return $rc
}

cmd_incident() {
    what=$*
    printf '%s\t%s\tavail=%s\n' "$(ts)" "$what" "$(avail_mb)" >>"$INC" 2>/dev/null || true
    logline "INCIDENT $what"
    printf 'записано обвалов: %s\n' "$(inc_count)"
}

case "${1-}" in
status) cmd_status ;;
check) cmd_check ;;
run)
    shift
    cmd_run "$@"
    ;;
incident)
    shift
    cmd_incident "$@"
    ;;
*)
    sed -n '2,24p' "$0" >&2; exit 2
    ;;
esac
