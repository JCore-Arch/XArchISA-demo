#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
set -u
. "$(dirname "$0")/../../common/log_preamble.sh"
cd "$(dirname "$0")/.."

RD=./xarch-readelf
CC=../xarch-gcc/xarch-gcc
fail=0
pass() { echo "PASS: $1"; }
bad()  { echo "FAIL: $1"; fail=1; }

make -C ../xarch-cc1 >/dev/null 2>&1 || { echo "build cc1 failed"; exit 1; }
make -C ../xarch-as >/dev/null 2>&1 || { echo "build as failed"; exit 1; }
make -C ../xarch-ld >/dev/null 2>&1 || { echo "build ld failed"; exit 1; }
make -C ../xarch-gcc >/dev/null 2>&1 || { echo "build gcc failed"; exit 1; }
make >/dev/null 2>&1 || { echo "build readelf failed"; exit 1; }

$CC tests/hello.c -o tests/hello.exe || { echo "compile failed"; exit 1; }
$CC -c tests/hello.c -o tests/hello.o || { echo "compile -c failed"; exit 1; }

$RD -h tests/hello.exe >tests/h.txt
grep -q 'Machine:.*xarch' tests/h.txt && pass "-h machine" || bad "-h machine"
grep -q 'Type:.*EXEC' tests/h.txt && pass "-h type" || bad "-h type"

$RD -l tests/hello.exe >tests/l.txt
grep -q 'LOAD' tests/l.txt && pass "-l LOAD" || bad "-l LOAD"

$RD -S tests/hello.exe >tests/S.txt
grep -q '\.text' tests/S.txt && grep -q '\.symtab' tests/S.txt &&
    pass "-S sections" || bad "-S sections"

$RD -s tests/hello.exe >tests/s.txt
grep -q '_start' tests/s.txt && grep -q 'main' tests/s.txt &&
    pass "-s symbols" || bad "-s symbols"

$RD -r tests/hello.o >tests/r.txt
grep -q 'R_XARCH_HI20' tests/r.txt && pass "-r relocations" || bad "-r relocations"

$RD -x .data tests/hello.exe >tests/x.txt
grep -q 'Hex dump' tests/x.txt && pass "-x .data" || bad "-x .data"

$RD -n tests/hello.exe >tests/n.txt
grep -q 'note.xarch' tests/n.txt && grep -q 'xarch ABI' tests/n.txt &&
    pass "-n notes" || bad "-n notes"

$RD -l tests/hello.exe | grep -q 'GNU_STACK' && pass "-l GNU_STACK" || bad "-l GNU_STACK"
$RD -l tests/hello.exe | grep -q 'PHDR' && pass "-l PHDR" || bad "-l PHDR"

$CC -g tests/hello.c -o tests/hello_g.exe || { bad "-g build"; }
$RD -S tests/hello_g.exe | grep -q '\.debug_info' && pass "-S debug" || bad "-S debug"
$RD --debug-dump=info tests/hello_g.exe >tests/di.txt
grep -q 'DW_TAG_compile_unit' tests/di.txt && grep -q 'main' tests/di.txt &&
    grep -q 'Version:       5' tests/di.txt &&
    grep -q 'DW_AT_producer' tests/di.txt &&
    pass "--debug-dump=info (v5)" || bad "--debug-dump=info (v5)"
$RD --debug-dump=line tests/hello_g.exe >tests/dl.txt
grep -q 'hello.c' tests/dl.txt && grep -q '0x' tests/dl.txt &&
    pass "--debug-dump=line" || bad "--debug-dump=line"
$RD --debug-dump=str tests/hello_g.exe >tests/ds.txt
grep -q 'hello.c' tests/ds.txt && pass "--debug-dump=str" || bad "--debug-dump=str"

$RD -v | grep -q 'xarch-readelf (xarch-toolchain) 0.7.0' &&
    pass "-v version" || bad "-v version"

echo
[ "$fail" -eq 0 ] && echo "ALL TESTS PASSED" || echo "SOME TESTS FAILED"
exit "$fail"
