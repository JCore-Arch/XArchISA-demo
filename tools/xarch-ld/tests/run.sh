#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# xarch-ld 回归测试
set -u
. "$(dirname "$0")/../../common/log_preamble.sh"
cd "$(dirname "$0")/.."

AS=../xarch-as/xarch-as
LD=./xarch-ld
fail=0

pass() { echo "PASS: $1"; }
bad()  { echo "FAIL: $1"; fail=1; }
hexof() { od -An -v -tx1 "$1" | tr -s ' \n' ' ' | sed 's/^ //; s/ *$//'; }

make -C ../xarch-as >/dev/null 2>&1 || { echo "build xarch-as failed"; exit 1; }
make >/dev/null 2>&1 || { echo "build xarch-ld failed"; exit 1; }

# ---- 1. HI20/LO12 + 同段 j ----
$AS tests/link_hi.s -o tests/link_hi.o
$LD -o tests/link_hi.exe --base 0x10000 --dump-text tests/link_hi.text tests/link_hi.o
want="12 00 37 15 01 00 12 00 13 05 05 00 12 00 6f f0 5f ff"
got=$(hexof tests/link_hi.text)
[ "$got" = "$want" ] && pass "HI20/LO12 relocation" || {
    bad "HI20/LO12 relocation"; echo "  got : $got"; echo "  want: $want";
}

# ---- 2. 入口与段 ----
readelf -h tests/link_hi.exe > tests/h.txt
grep -q 'Entry point address:.*0x10158' tests/h.txt && pass "entry 0x10158" || bad "entry"
readelf -l tests/link_hi.exe > tests/l.txt
grep -q 'PHDR' tests/l.txt && pass "PT_PHDR segment" || bad "PT_PHDR"
[ "$(grep -c 'LOAD' tests/l.txt)" -ge 2 ] && pass "two PT_LOAD segments" || bad "PT_LOAD"
grep -q 'NOTE' tests/l.txt && pass "PT_NOTE segment" || bad "PT_NOTE"
grep -q 'GNU_STACK' tests/l.txt && pass "PT_GNU_STACK segment" || bad "PT_GNU_STACK"
readelf -S tests/link_hi.exe | grep -q '\.note\.xarch' && pass ".note.xarch section" || bad ".note.xarch"

# ---- 3. 跨对象 JAL ----
$AS tests/link_call_main.s -o tests/cm.o
$AS tests/link_call_func.s -o tests/cf.o
$LD -o tests/call.exe --base 0x10000 --dump-text tests/call.text tests/cm.o tests/cf.o
want2="12 00 ef 00 c0 00 12 00 6f f0 bf ff 12 00 67 80 00 00"
got2=$(hexof tests/call.text)
[ "$got2" = "$want2" ] && pass "cross-object JAL relocation" || {
    bad "cross-object JAL"; echo "  got : $got2"; echo "  want: $want2";
}

# ---- 4. 符号表 ----
readelf -s tests/call.exe > tests/s.txt
grep -q '_start' tests/s.txt && grep -q 'func' tests/s.txt && pass "symbol table" || bad "symbol table"

# ---- 5. 未定义符号 ----
$AS tests/link_undef.s -o tests/u.o
if $LD -o tests/u.exe tests/u.o 2>tests/u.err; then
    bad "undefined symbol (expected failure)"
elif grep -q 'undefined symbol' tests/u.err; then
    pass "undefined symbol rejected"
else
    bad "undefined symbol (wrong message)"
    cat tests/u.err
fi

# ---- 6. --emulate-riscv ----
$LD --emulate-riscv -o tests/rv.exe tests/link_hi.o
readelf -h tests/rv.exe | grep -q 'Machine:.*RISC-V' && pass "--emulate-riscv machine" || bad "--emulate-riscv machine"

# ---- 7. P1-RV（无前缀）链接 ----
$AS --prefix=none tests/link_hi.s -o tests/hi_none.o
$LD --emulate-riscv -o tests/hi_none.exe --dump-text tests/hi_none.text tests/hi_none.o
want3="37 15 01 00 13 05 05 00 6f f0 9f ff"
got3=$(hexof tests/hi_none.text)
[ "$got3" = "$want3" ] && pass "P1-RV no-prefix link" || {
    bad "P1-RV no-prefix link"; echo "  got : $got3"; echo "  want: $want3";
}
readelf -h tests/hi_none.exe | grep -q 'Flags:.*0x0' && pass "emulate-riscv e_flags cleared" || bad "emulate-riscv e_flags"

# ---- 8. P0-ZERO 不可在标准 RISC-V 上模拟 ----
$AS --prefix=zero tests/link_hi.s -o tests/hi_zero.o
if $LD --emulate-riscv -o tests/z.exe tests/hi_zero.o 2>tests/z.err; then
    bad "P0-ZERO emulate (expected failure)"
elif grep -q 'P0-ZERO' tests/z.err; then
    pass "P0-ZERO emulate rejected"
else
    bad "P0-ZERO emulate (wrong message)"
    cat tests/z.err
fi

# ---- 9. 关闭可选段后回到最小布局 ----
$LD --no-note --no-gnu-stack --no-phdr -o tests/min.exe tests/link_hi.o
if readelf -h tests/min.exe | grep -q 'Entry point address:.*0x100b0' &&
   ! readelf -l tests/min.exe | grep -q 'GNU_STACK'; then
    pass "--no-note/--no-gnu-stack/--no-phdr minimal layout"
else
    bad "--no-note/--no-gnu-stack/--no-phdr minimal layout"
fi
$LD -z execstack -o tests/execstack.exe tests/link_hi.o
readelf -l tests/execstack.exe | grep -A1 'GNU_STACK' | grep -q 'RWE' &&
    pass "-z execstack" || bad "-z execstack"

$LD -v | grep -q 'xarch-ld (xarch-toolchain) 0.7.0' &&
    pass "-v version" || bad "-v version"

echo
if [ "$fail" -eq 0 ]; then
    echo "ALL TESTS PASSED"
else
    echo "SOME TESTS FAILED"
fi
exit "$fail"
