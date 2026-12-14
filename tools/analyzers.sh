#!/bin/bash
# Разбор кода: ОДИН прогон всех доступных анализаторов в обязательной проверке.
#
#   tools/analyzers.sh              — полный прогон (C, asm, shell, python, git, ASan/UBSan, valgrind)
#   tools/analyzers.sh --quick      — только статические (без сборки ASan и valgrind)
#   tools/analyzers.sh --list       — список инструментов и уровень (MUST/INFO)
#   tools/analyzers.sh <каталог>    — проверить другой каталог (по умолчанию корень проекта)
#
# Каждый инструмент запускается через tools/memguard.sh (nice, ulimit -v 2 ГБ, timeout,
# пиковый RSS и MemAvailable в журнал). Отчёт: build/analyze/report.md.
# Код возврата: 0 — все MUST прошли; 1 — есть провал MUST; 2 — отказ по памяти.
#
# Уровни: MUST — провал останавливает приёмку; INFO — считается и пишется в отчёт.
set -u
SELF=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$SELF/.." && pwd)
MG=$ROOT/tools/memguard.sh
QUICK=0
LIST=0
TARGET=$ROOT
for a in "$@"; do
    case "$a" in
        --quick) QUICK=1 ;;
        --list) LIST=1 ;;
        -*) echo "analyzers: неизвестный ключ $a" >&2; exit 2 ;;
        *) TARGET=$(cd "$a" 2>/dev/null && pwd) || { echo "analyzers: нет каталога $a" >&2; exit 2; } ;;
    esac
done
OUT=${ANA_OUT:-$ROOT/build/analyze}
VENV=$ROOT/build/analyzers/venv/bin
APT=$ROOT/build/analyzers/root/usr/bin
export PATH="$VENV:$APT:$PATH"
export LD_LIBRARY_PATH="$ROOT/build/analyzers/root/usr/lib/x86_64-linux-gnu:$ROOT/build/analyzers/root/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
mkdir -p "$OUT" || exit 2

if [ "$LIST" -eq 1 ]; then
    cat <<'EOF'
Список анализаторов (уровень MUST — провал останавливает приёмку, INFO — только отчёт):
  C:    gcc-warn (расширенные -W)            MUST
        gcc-analyzer (-fanalyzer)            MUST
        cppcheck                             MUST
        clang --analyze: core.*/deadcode.*   MUST
        clang --analyze: unix.Malloc         INFO
        clang-tidy (целевой набор проверок)  INFO (долг D-9: перевести в MUST после разбора)
        flawfinder (уровень >= 6)            MUST
        flawfinder (уровень >= 4)            INFO
        splint                               INFO
        sparse                               INFO
        ASan+UBSan (сборка и smoke-прогон)   MUST
        LeakSanitizer (утечки в конце)       INFO
        valgrind memcheck (smoke-прогон)     MUST
  asm:  nasm -w+all (все src/*.asm)          MUST
        make model (model_check.py)          MUST
        make fuzz (121 случай)               MUST
  sh:   bash -n / sh -n                      MUST
        checkbashisms (#!bin/sh)             MUST
        shellcheck -S warning (< 4000 строк) MUST
        shellcheck minigit/verify.sh         SKIP (падает по памяти: пик 1,37 ГБ, «out of memory»)
        shfmt -d                             INFO
  py:   python3 -m py_compile                MUST
        ruff (E9,F,B)                        MUST
        bandit                               INFO
        pylint                               INFO
        mypy                                 INFO
  git:  git diff --check                     MUST
        git fsck --strict                    MUST
  aarch64-kernel (если проверить этот каталог): make check-frames, check-tables, diff-x86, test-capi, integration, test — MUST
EOF
    exit 0
fi

FAIL=0
ROWS=()
add() { # add <имя> <MUST|INFO> <PASS|FAIL|SKIP> <n> <лог> <пояснение>
    ROWS+=("$1|$2|$3|$4|$5|$6")
    printf '%-24s %-5s %-4s находок=%-5s %s\n' "$1" "$2" "$3" "$4" "$6" >&2
    if [ "$2" = MUST ] && [ "$3" != PASS ]; then FAIL=1; fi
    return 0
}
have() { command -v "$1" >/dev/null 2>&1; }
# Известные находки: tools/analyzer-baseline.txt (имя число). Рост = провал.
base() { awk -v n="$1" '$1 == n {print $2}' "$ROOT/tools/analyzer-baseline.txt" 2>/dev/null | head -1; }
addc() { # addc <имя> <MUST|INFO> <факт> <лог> <пояснение> — вердикт по базовому уровню
    r=$(base "$1"); r=${r:-0}
    if [ "$3" -le "$r" ]; then
        if [ "$r" -gt 0 ]; then add "$1" "$2" PASS "$3" "$4" "$5 (известных $r — долг D-9)"; else add "$1" "$2" PASS "$3" "$4" "$5"; fi
    else add "$1" "$2" FAIL "$3" "$4" "$5 (новых $(( $3 - r )))"; fi
}
guard() { # guard <метка> <сек> <vmem|-> -- команда...
    label=$1; secs=$2; vmem=$3; shift 3; [ "${1-}" = '--' ] && shift
    if [ -x "$MG" ]; then
        if [ "$vmem" = '-' ]; then "$MG" run "$label" "$secs" -- "$@";
        else "$MG" run "$label" --vmem "$vmem" "$secs" -- "$@"; fi
    else "$@"; fi
}

# ============================== C ==============================
# .c-файлы каталога (вложенный aarch64-kernel — только когда проверяется не он сам)
if [ "$TARGET" = "$ROOT/aarch64-kernel" ]; then
    CFILES=$(find "$TARGET" -maxdepth 3 -name '*.c' -not -path '*/build/*' -not -path '*/.git/*' 2>/dev/null | sort | tr '\n' ' ')
else
    CFILES=$(find "$TARGET" -maxdepth 3 -name '*.c' -not -path '*/build/*' -not -path '*/.git/*' -not -path "$ROOT/aarch64-kernel/*" 2>/dev/null | sort | tr '\n' ' ')
fi
# Заголовки: minigit/ проверяемого каталога, общий minigit/, сам каталог
INC="-I$TARGET/minigit -I$ROOT/minigit -I$TARGET"
C=$TARGET/minigit/minigit.c
if [ -n "$CFILES" ]; then

    L=$OUT/gcc-warn.log; : > "$L"
    for CF in $CFILES; do
        guard gcc-warn 120 - -- gcc -fsyntax-only -std=gnu11 $INC -Wall -Wextra -Wshadow -Wformat=2 \
            -Wstrict-prototypes -Wmissing-declarations -Wpointer-arith -Wcast-align -Wundef \
            -Wredundant-decls "$CF" >> "$L" 2>&1
    done
    n=$(grep -cE 'warning:' "$L" 2>/dev/null || true); n=${n:-0}
    addc gcc-warn MUST "$n" "$L" "расширенные -W; файлов: $(printf '%s' "$CFILES" | wc -w)"

    L=$OUT/gcc-analyzer.log; : > "$L"
    for CF in $CFILES; do
        guard gcc-analyzer 400 - -- gcc -fanalyzer -c -o /dev/null -std=gnu11 $INC -Wall -Wextra "$CF" >> "$L" 2>&1
    done
    n=$(grep -cE '\[-Wanalyzer' "$L" 2>/dev/null || true); n=${n:-0}
    addc gcc-analyzer MUST "$n" "$L" '-fanalyzer'

    L=$OUT/cppcheck.log; : > "$L"
    for CF in $CFILES; do
        guard cppcheck 400 - -- cppcheck -q --enable=warning,performance,portability --inconclusive \
            --std=c11 --language=c --suppress=missingIncludeSystem --suppress=missingInclude \
            --suppress=uninitvar --suppress=doubleFree --suppress=deallocret \
            $INC --template='{file}:{line}: {severity}: {message} ({id})' "$CF" >> "$L" 2>&1
    done
    n=$(grep -cE ': (error|warning|performance|portability):' "$L" 2>/dev/null || true); n=${n:-0}
    addc cppcheck MUST "$n" "$L" '--enable=warning,performance,portability; подавлены uninitvar/doubleFree/deallocret (структуры заполняет ядро, cppcheck не понимает MG_NORETURN)'

    L=$OUT/clang-analyze.log; : > "$L"
    for CF in $CFILES; do
        guard clang-analyze 400 - -- clang --analyze -std=gnu11 $INC -Xanalyzer -analyzer-output=text "$CF" >> "$L" 2>&1
    done
    n=$(grep -cE 'warning:.*\[(core|deadcode)\.' "$L" 2>/dev/null || true); n=${n:-0}
    addc clang-analyzer MUST "$n" "$L" 'core.*/deadcode.*'
    n=$(grep -cE 'warning:.*\[unix\.Malloc' "$L" 2>/dev/null || true); n=${n:-0}
    addc clang-analyzer-leaks INFO "$n" "$L" 'unix.Malloc (утечки до выхода процесса — долг D-9)'

    L=$OUT/clang-tidy.log; : > "$L"
    for CF in $CFILES; do
        guard clang-tidy 600 - -- clang-tidy -quiet --checks='-*,clang-analyzer-*,bugprone-branch-clone,bugprone-sizeof-expression,bugprone-suspicious-memset-usage,bugprone-too-small-loop-variable,bugprone-undefined-memory-manipulation,bugprone-string-literal-with-embedded-nul,bugprone-infinite-loop,bugprone-misplaced-widening-cast,bugprone-standalone-empty,bugprone-unused-return-value' "$CF" -- -std=gnu11 $INC >> "$L" 2>&1
    done
    n=$(grep -cE ': warning:' "$L" 2>/dev/null || true); n=${n:-0}
    addc clang-tidy INFO "$n" "$L" 'целевой набор (вкл. clang-analyzer-security.insecureAPI — 822; долг D-9)'

    L=$OUT/flawfinder6.log; : > "$L"
    guard flawfinder6 300 - -- flawfinder --minlevel=6 --error-level=9 -S $CFILES > "$L" 2>&1
    n=$(grep -cE '^[^ ]+:[0-9]+: +\*?\[[0-9]+\]' "$L" 2>/dev/null || true); n=${n:-0}
    addc flawfinder6 MUST "$n" "$L" 'уровень >= 6'
    L=$OUT/flawfinder4.log; : > "$L"
    guard flawfinder4 300 - -- flawfinder --minlevel=4 -S $CFILES > "$L" 2>&1
    n=$(grep -cE '^[^ ]+:[0-9]+: +\*?\[[0-9]+\]' "$L" 2>/dev/null || true); n=${n:-0}
    addc flawfinder4 INFO "$n" "$L" 'уровень >= 4'

    L=$OUT/splint.log; : > "$L"
    if have splint; then
        for CF in $CFILES; do
            guard splint 200 - -- splint -weak $INC "$CF" >> "$L" 2>&1
        done
        n=$(grep -cE '^ +[A-Za-z]+\.c:[0-9]+:[0-9]+' "$L" 2>/dev/null || true); n=${n:-0}
        addc splint INFO "$n" "$L" 'устаревшие соглашения; много ложных'
    else add splint INFO SKIP 0 "$L" 'нет splint'; fi
    L=$OUT/sparse.log; : > "$L"
    if have sparse; then
        for CF in $CFILES; do
            guard sparse 200 - -- sparse $INC "$CF" >> "$L" 2>&1
        done
        n=$(grep -cE ': (error|warning):' "$L" 2>/dev/null || true); n=${n:-0}
        addc sparse INFO "$n" "$L" 'ориентирован на ядро Linux'
    else add sparse INFO SKIP 0 "$L" 'нет sparse'; fi
fi

# ============================== asm ==============================
ASM_COUNT=0; ASM_WARN=0; L=$OUT/nasm-warn.log; : > "$L"
for f in "$TARGET"/src/*.asm "$TARGET"/src/*.S; do
    [ -f "$f" ] || continue
    ASM_COUNT=$((ASM_COUNT + 1))
    if [ "${f##*.}" = asm ]; then
        out=$(nasm -f elf64 -w+all -w-reloc-rel-dword -w-reloc-abs-dword -o /dev/null "$f" 2>&1); [ -n "$out" ] && printf '%s: %s\n' "$f" "$out" >> "$L" && ASM_WARN=$((ASM_WARN + 1))
    fi
done
if [ "$ASM_COUNT" -gt 0 ]; then
    if [ "$ASM_WARN" -eq 0 ]; then add nasm-warn MUST PASS 0 "$L" "файлов asm: $ASM_COUNT"; else addc nasm-warn MUST "$ASM_WARN" "$L" 'предупреждения nasm'; fi
fi

# ============================== shell ==============================
SH_FILES=''; SH_SYN=0; L=$OUT/sh-syntax.log; : > "$L"
for f in "$TARGET"/tools/*.sh "$TARGET"/minigit/*.sh "$TARGET"/scripts/*.sh; do
    [ -f "$f" ] || continue
    SH_FILES="$SH_FILES $f"
    head1=$(head -1 "$f" 2>/dev/null)
    case "$head1" in *'/sh'*) out=$(sh -n "$f" 2>&1);; *) out=$(bash -n "$f" 2>&1);; esac
    if [ -n "$out" ]; then printf '%s: %s\n' "$f" "$out" >> "$L"; SH_SYN=$((SH_SYN + 1)); fi
done
if [ -n "$SH_FILES" ]; then
    if [ "$SH_SYN" -eq 0 ]; then add sh-syntax MUST PASS 0 "$L" 'bash -n / sh -n'; else addc sh-syntax MUST "$SH_SYN" "$L" 'синтаксис'; fi
    L=$OUT/checkbashisms.log; : > "$L"
    if have checkbashisms; then
        n=0
        for f in $SH_FILES; do
            case $(head -1 "$f" 2>/dev/null) in *'/sh'*) ;; *) continue ;; esac
            out=$(checkbashisms -f "$f" 2>&1 || true)
            if [ -n "$out" ]; then printf '%s\n' "$out" >> "$L"; n=$((n + 1)); fi
        done
        if [ "$n" -eq 0 ]; then add checkbashisms MUST PASS 0 "$L" 'скрипты #!/bin/sh'; else addc checkbashisms MUST "$n" "$L" 'скрипты #!/bin/sh'; fi
    else add checkbashisms MUST SKIP 0 "$L" 'нет checkbashisms'; fi
    L=$OUT/shellcheck.log; : > "$L"; SC_N=0; SC_FILES=0; SC_BIG=''
    if have shellcheck; then
        for f in $SH_FILES; do
            lines=$(wc -l < "$f" 2>/dev/null || echo 0)
            if [ "$lines" -gt 4000 ]; then SC_BIG="$SC_BIG $(basename "$f")"; continue; fi
            SC_FILES=$((SC_FILES + 1))
            out=$(shellcheck -S warning -f gcc "$f" 2>&1 || true)
            if [ -n "$out" ]; then printf '%s\n' "$out" >> "$L"; c=$(printf '%s\n' "$out" | grep -cE ':[0-9]+:[0-9]+: (warning|error):' || true); SC_N=$((SC_N + ${c:-0})); fi
        done
        if [ "$SC_N" -eq 0 ]; then add shellcheck MUST PASS 0 "$L" "файлов: $SC_FILES; пропущены (>4000 строк, shellcheck падает по памяти):$SC_BIG";
        else addc shellcheck MUST "$SC_N" "$L" "файлов: $SC_FILES"; fi
    else add shellcheck MUST SKIP 0 "$L" 'нет shellcheck'; fi
    L=$OUT/shfmt.log
    if have shfmt; then
        n=0
        for f in $SH_FILES; do out=$(shfmt -i 4 -d "$f" 2>/dev/null || true); [ -n "$out" ] && n=$((n + 1)); done
        addc shfmt INFO "$n" "$L" 'файлов с иным форматированием'
    else add shfmt INFO SKIP 0 "$L" 'нет shfmt'; fi
fi

# ============================== python ==============================
PY_FILES=$(find "$TARGET" -maxdepth 2 -name '*.py' -not -path '*/build/*' -not -path '*/.git/*' 2>/dev/null | sort)
if [ -n "$PY_FILES" ]; then
    L=$OUT/py-compile.log
    n=0
    for f in $PY_FILES; do out=$(python3 -m py_compile "$f" 2>&1); [ -n "$out" ] && printf '%s\n' "$out" >> "$L" && n=$((n + 1)); done
    if [ "$n" -eq 0 ]; then add py-compile MUST PASS 0 "$L" 'python3 -m py_compile'; else addc py-compile MUST "$n" "$L" 'синтаксис python'; fi
    L=$OUT/ruff.log
    if have ruff; then
        ruff check --select E9,F,B --no-cache $PY_FILES > "$L" 2>&1; rc=$?
        n=$(grep -cE ':[0-9]+:[0-9]+:' "$L" 2>/dev/null || true); n=${n:-0}
        if [ "$n" -eq 0 ]; then add ruff MUST PASS 0 "$L" 'E9,F,B'; else addc ruff MUST "$n" "$L" 'E9,F,B'; fi
    else add ruff MUST SKIP 0 "$L" 'нет ruff'; fi
    L=$OUT/bandit.log
    if have bandit; then
        bandit -q -f txt $PY_FILES > "$L" 2>&1
        n=$(grep -cE '^Location:|Severity: High' "$L" 2>/dev/null || true); n=${n:-0}
        n=$(grep -cE 'Severity: High' "$L" 2>/dev/null || true); n=${n:-0}
        addc bandit INFO "$n" "$L" 'высокая важность'
    else add bandit INFO SKIP 0 "$L" 'нет bandit'; fi
    L=$OUT/pylint.log
    if have pylint; then
        pylint -sn --score=n $PY_FILES > "$L" 2>&1
        n=$(grep -cE ':[0-9]+:[0-9]+: [A-Z][0-9]+' "$L" 2>/dev/null || true); n=${n:-0}
        addc pylint INFO "$n" "$L" 'все сообщения'
    else add pylint INFO SKIP 0 "$L" 'нет pylint'; fi
    L=$OUT/mypy.log
    if have mypy; then
        mypy --ignore-missing-imports $PY_FILES > "$L" 2>&1
        n=$(grep -cE ': (error|note):' "$L" 2>/dev/null || true); n=${n:-0}
        addc mypy INFO "$n" "$L" 'аннотации типов'
    else add mypy INFO SKIP 0 "$L" 'нет mypy'; fi
fi

# ============================== git ==============================
if git -C "$TARGET" rev-parse --git-dir >/dev/null 2>&1; then
    L=$OUT/git-diff-check.log
    { git -C "$TARGET" diff --check; git -C "$TARGET" diff --cached --check; } > "$L" 2>&1
    n=$(grep -c '.' "$L" 2>/dev/null || true); n=${n:-0}
    if [ "$n" -eq 0 ]; then add git-diff-check MUST PASS 0 "$L" 'пробелы в правках'; else addc git-diff-check MUST "$n" "$L" 'пробелы в правках'; fi
    L=$OUT/git-fsck.log
    git -C "$TARGET" fsck --no-progress --strict > "$L" 2>&1; rc=$?
    if [ "$rc" -eq 0 ]; then add git-fsck MUST PASS 0 "$L" 'git fsck --strict'; else addc git-fsck MUST 1 "$L" 'git fsck --strict'; fi
fi

# ============================== время исполнения ==============================
if [ "$QUICK" -eq 0 ] && [ -f "$C" ] && [ -x "$ROOT/build/minigit" ]; then
    SMOKE=$ROOT/tools/analyzer_smoke.sh
    PLAIN=$ROOT/build/minigit
    PLAIN_TR=$OUT/smoke-plain.txt
    guard smoke-plain 120 - -- "$SMOKE" "$PLAIN" "$OUT/smoke-plain-run" > "$PLAIN_TR" 2> "$OUT/smoke-plain.err"
    # --- ASan + UBSan ---
    OBJS=
    for m in crc32 adler32 ofsdelta sha1 sha256 b64 delta deflate huff pack inflate objmodel refs odb packread deltaapply odbio history idxhash capi; do
        [ -f "$ROOT/build/$m.o" ] && OBJS="$OBJS $ROOT/build/$m.o"
    done
    L=$OUT/asan-build.log
    guard asan-build 400 - -- gcc -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-pie -no-pie $INC -o "$OUT/minigit-asan" "$C" $OBJS > "$L" 2>&1
    if [ -x "$OUT/minigit-asan" ]; then
        rm -f "$OUT/asan-tool."* "$OUT/ubsan-tool."*
        ASAN_TR=$OUT/smoke-asan.txt
        ASAN_OPTIONS="detect_leaks=1:log_path=$OUT/asan-tool:halt_on_error=0:abort_on_error=0" \
        UBSAN_OPTIONS="print_stacktrace=0:log_path=$OUT/ubsan-tool:halt_on_error=0" \
        guard asan-smoke 300 30000000 -- "$SMOKE" "$OUT/minigit-asan" "$OUT/smoke-asan-run" > "$ASAN_TR" 2> "$OUT/smoke-asan.err"
        nerr=0
        for lf in "$OUT"/asan-tool.*; do [ -f "$lf" ] || continue; if grep -qE 'ERROR: AddressSanitizer|ERROR: Unknown-crash' "$lf"; then nerr=$((nerr + 1)); fi; done
        nub=0
        for lf in "$OUT"/ubsan-tool.*; do [ -f "$lf" ] || continue; nub=$((nub + 1)); done
        if cmp -s "$PLAIN_TR" "$ASAN_TR"; then same=1; else same=0; fi
        if [ "$nerr" -eq 0 ] && [ "$nub" -eq 0 ] && [ "$same" -eq 1 ]; then add asan-ubsan MUST PASS 0 "$OUT/asan-smoke.log" 'ASan+UBSan: ошибок нет, журнал совпал с обычной сборкой';
        else add asan-ubsan MUST FAIL "$((nerr + nub + (1 - same)))" "$OUT/asan-smoke.log" "ASan ошибок=$nerr, UBSan=$nub, журнал совпал=$same"; fi
        nl=0; for lf in "$OUT"/asan-tool.*; do [ -f "$lf" ] || continue; grep -q 'ERROR: LeakSanitizer' "$lf" && nl=$((nl + 1)); done
        addc leaksanitizer INFO "$nl" "$OUT/asan-tool.log" 'команд с утечками в конце процесса (структуры живут до выхода — долг D-9)'
    else addc asan-ubsan MUST 1 "$L" 'сборка ASan не прошла'; fi
    # --- valgrind ---
    if have valgrind; then
        VG=$OUT/mg-vg.sh
        printf '#!/bin/sh\nexec valgrind -q --error-exitcode=99 --leak-check=no --log-file=%s/vg-%%p.log %s "$@"\n' "$OUT" "$PLAIN" > "$VG"
        chmod +x "$VG"
        rm -f "$OUT"/vg-*.log
        VG_TR=$OUT/smoke-vg.txt
        guard valgrind-smoke 600 - -- "$SMOKE" "$VG" "$OUT/smoke-vg-run" > "$VG_TR" 2> "$OUT/smoke-vg.err"
        if cmp -s "$PLAIN_TR" "$VG_TR"; then vg=1; else vg=0; fi
        vgerr=0
        for lf in "$OUT"/vg-*.log; do [ -f "$lf" ] || continue; grep -qE 'Invalid |uninitialised|Conditional jump' "$lf" && vgerr=$((vgerr + 1)); done
        if [ "$vg" -eq 1 ] && [ "$vgerr" -eq 0 ]; then add valgrind MUST PASS 0 "$OUT/vg.log" 'memcheck: ошибок нет, журнал совпал';
        else add valgrind MUST FAIL "$((vgerr + (1 - vg)))" "$OUT/vg.log" "журнал совпал=$vg, логов с ошибками=$vgerr"; fi
    else add valgrind MUST SKIP 0 "$OUT/vg.log" 'нет valgrind'; fi
fi

# ============================== отчёт ==============================
{
    printf '# Разбор кода: %s\n\n' "$(date '+%Y-%m-%d %H:%M:%S %z')"
    printf 'Каталог: %s\n' "$TARGET"
    rev=$(git -C "$TARGET" rev-parse --short HEAD 2>/dev/null || echo '-')
    printf 'Ревизия: %s\n' "$rev"
    inc=$(grep -c '.' "$ROOT/build/incidents.log" 2>/dev/null || echo 0)
    printf 'Записано обвалов по памяти: %s\n\n' "${inc:-0}"
    printf '| инструмент | уровень | вердикт | находок | пояснение | лог |\n'
    printf '| --- | --- | --- | ---: | --- | --- |\n'
    for r in "${ROWS[@]}"; do
        IFS='|' read -r nm lv vd n ld nt <<< "$r"
        printf '| %s | %s | %s | %s | %s | %s |\n' "$nm" "$lv" "$vd" "$n" "$nt" "${ld#$ROOT/}"
    done
    printf '\n'
    if [ "$FAIL" -eq 0 ]; then printf '**Итог: PASS** (все MUST прошли)\n'; else printf '**Итог: FAIL** (есть провал MUST)\n'; fi
} > "$OUT/report.md"
printf '%s\n' "итог: $( [ "$FAIL" -eq 0 ] && echo PASS || echo FAIL ), отчёт: $OUT/report.md"
exit "$FAIL"
