#!/bin/bash
# Ставит все недостающие анализаторы кода БЕЗ root в build/analyzers:
#   venv (pip):  ruff, shellcheck-py, shfmt-py, flawfinder, bandit, pylint, mypy
#   apt-get download + dpkg-deb -x:  splint, sparse, cflow, devscripts (checkbashisms),
#                universal-ctags, clang-tools-21 (scan-build / analyze-build), nasm (ndisasm)
# Системные gcc/clang/clang-tidy/cppcheck/valgrind/gdb/objdump/gcov используются как есть.
set -u
SELF=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$SELF/.." && pwd)
DIR=${ANALYZERS_DIR:-$ROOT/build/analyzers}
mkdir -p "$DIR/debs" "$DIR/root" || exit 1

echo 'analyzers-install: venv'
if [ ! -x "$DIR/venv/bin/python" ]; then
    python3 -m venv "$DIR/venv" || {
        echo 'analyzers-install: venv не создался' >&2; exit 1
    }
fi
PIP=$DIR/venv/bin/pip
"$PIP" install -q --disable-pip-version-check ruff shellcheck-py shfmt-py flawfinder bandit pylint mypy \
    >"$DIR/pip-install.log" 2>&1 && echo '  pip: ок' || echo "  pip: часть пакетов не встала (см. $DIR/pip-install.log)"

echo 'analyzers-install: apt-пакеты (dpkg-deb -x в build/analyzers/root)'
if ! command -v apt-get >/dev/null 2>&1 || ! command -v dpkg-deb >/dev/null 2>&1; then
    echo '  apt-get/dpkg-deb нет — пропускаю' && exit 0
fi
cd "$DIR/debs" || exit 1
for p in splint sparse cflow devscripts universal-ctags clang-tools-21 nasm; do
    if ls "${p}"_*.deb >/dev/null 2>&1; then
        echo "  $p: .deb уже есть"
        continue
    fi
    if timeout 180 apt-get download "$p" >/dev/null 2>&1; then
        echo "  $p: скачан"
    else
        echo "  $p: НЕ скачался"
    fi
done
for d in *.deb; do
    [ -f "$d" ] || continue
    dpkg-deb -x "$d" "$DIR/root" || echo "  не распакован: $d"
done
echo "analyzers-install: готово, каталог $DIR"
for n in ruff shellcheck shfmt flawfinder bandit pylint mypy; do
    [ -x "$DIR/venv/bin/$n" ] && echo "  venv: $n"
done
for n in splint sparse cflow checkbashisms ctags-universal ndisasm scan-build; do
    [ -x "$DIR/root/usr/bin/$n" ] && echo "  root: $n"
done
