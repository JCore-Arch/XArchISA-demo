#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
set -u
. "$(dirname "$0")/../../common/log_preamble.sh"
cd "$(dirname "$0")/.."

OD=./xarch-objdump
CC=../xarch-gcc/xarch-gcc
AS=../xarch-as/xarch-as
fail=0
pass() { echo "PASS: $1"; }
bad()  { echo "FAIL: $1"; fail=1; }

make -C ../xarch-cc1 >/dev/null 2>&1 || { echo "build cc1 failed"; exit 1; }
make -C ../xarch-as >/dev/null 2>&1 || { echo "build as failed"; exit 1; }
make -C ../xarch-ld >/dev/null 2>&1 || { echo "build ld failed"; exit 1; }
make -C ../xarch-gcc >/dev/null 2>&1 || { echo "build gcc failed"; exit 1; }
make >/dev/null 2>&1 || { echo "build objdump failed"; exit 1; }

$CC tests/hello.c -o tests/hello.exe || { echo "compile failed"; exit 1; }
$CC -c tests/hello.c -o tests/hello.o || { echo "compile -c failed"; exit 1; }

$OD -d tests/hello.exe >tests/d.txt
grep -q 'fac(0x0012)' tests/d.txt && pass "-d prefix" || bad "-d prefix"
grep -q 'addi' tests/d.txt && grep -q 'jal' tests/d.txt &&
    pass "-d mnemonics" || bad "-d mnemonics"
grep -q '<main>' tests/d.txt && pass "-d labels" || bad "-d labels"

$OD -t tests/hello.o >tests/t.txt
grep -q 'main' tests/t.txt && pass "-t symbols" || bad "-t symbols"

$OD -r tests/hello.o >tests/r.txt
grep -q 'R_XARCH_HI20' tests/r.txt && pass "-r relocations" || bad "-r relocations"

$OD -h tests/hello.exe >tests/h.txt
grep -q '\.text' tests/h.txt && pass "-h sections" || bad "-h sections"

$OD -D -j .data tests/hello.exe >tests/D.txt
grep -q 'Disassembly of section .data' tests/D.txt && pass "-D -j" || bad "-D -j"

# RV64C 反汇编（无前缀 / xarch 前缀）
$AS --prefix=none tests/rvc.s -o tests/rvc.o || { echo "assemble rvc failed"; exit 1; }
$OD -d tests/rvc.o >tests/rvc_d.txt
if grep -q 'c.li a0, 7' tests/rvc_d.txt &&
   grep -q 'c.nop' tests/rvc_d.txt; then
    pass "-d RVC (no prefix)"
else
    bad "-d RVC (no prefix)"
    cat tests/rvc_d.txt
fi

$AS --prefix=nop tests/rvc_pref.s -o tests/rvc_pref.o ||
    { echo "assemble rvc_pref failed"; exit 1; }
$OD -d tests/rvc_pref.o >tests/rvc_pref_d.txt
if grep -q 'fac(0x0012) c.li a0, 7' tests/rvc_pref_d.txt; then
    pass "-d RVC with xarch prefix"
else
    bad "-d RVC with xarch prefix"
    cat tests/rvc_pref_d.txt
fi

# -S：源码交错反汇编（隐含 -d）
$CC -g tests/hello.c -o tests/hello_g.exe || { echo "compile -g failed"; exit 1; }
$OD -S tests/hello_g.exe >tests/S.txt 2>tests/S.err
if grep -q 'Disassembly of section .text' tests/S.txt &&
   grep -q 'tests/hello.c:2' tests/S.txt &&
   grep -q 'int main' tests/S.txt; then
    pass "-S implies -d + source interleave"
else
    bad "-S implies -d + source interleave"
    head -20 tests/S.txt
fi

$OD -d -S -j .text tests/hello_g.exe >tests/S_j.txt 2>tests/S_j.err
if grep -q 'int main' tests/S_j.txt &&
   ! grep -q 'Disassembly of section .data' tests/S_j.txt; then
    pass "-S with -j SECTION"
else
    bad "-S with -j SECTION"
fi

# 无调试信息时 -S 应退化为普通反汇编并给出提示
$OD -S tests/hello.exe >tests/S_nodbg.txt 2>tests/S_nodbg.err
rc=$?
if [ "$rc" -eq 0 ] &&
   grep -q 'no .debug_line' tests/S_nodbg.err &&
   ! grep -q 'tests/hello.c:' tests/S_nodbg.txt; then
    pass "-S without debug info"
else
    bad "-S without debug info (exit $rc)"
fi

# 源码路径兜底：ELF 与源码被移动到同一目录后，仍能按 basename 找到源码
TD=$(mktemp -d /tmp/xarch-od-S.XXXXXX)
TOOLDIR=$PWD
cp tests/hello.c "$TD/hello.c"
cp tests/hello_g.exe "$TD/hello_g.exe"
(cd "$TD" && "$TOOLDIR/xarch-objdump" -d -S hello_g.exe >S.txt 2>&1)
if grep -q 'int main' "$TD/S.txt" &&
   grep -q 'tests/hello.c:2' "$TD/S.txt"; then
    pass "-S source path fallback"
else
    bad "-S source path fallback"
    head -20 "$TD/S.txt"
fi
rm -rf "$TD"

$OD -v | grep -q 'xarch-objdump (xarch-toolchain) 0.7.0' &&
    pass "-v version" || bad "-v version"

echo
[ "$fail" -eq 0 ] && echo "ALL TESTS PASSED" || echo "SOME TESTS FAILED"
exit "$fail"
