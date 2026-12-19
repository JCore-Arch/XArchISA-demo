#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# xarch-ar 回归测试：创建/列出/解包、替换、长文件名
set -u
. "$(dirname "$0")/../../common/log_preamble.sh"
cd "$(dirname "$0")/.."

AR=./xarch-ar
AS=../xarch-as/xarch-as
fail=0
pass() { echo "PASS: $1"; }
bad()  { echo "FAIL: $1"; fail=1; }

make -C ../xarch-as >/dev/null 2>&1 || { echo "build xarch-as failed"; exit 1; }

cat > tests/t_one.s <<'EOF'
    .text
    .globl one
    .type one, @function
one:
    fac(0x0012) li a0, 1
    fac(0x0012) ret
    .size one, .-one
EOF
cat > tests/t_two.s <<'EOF'
    .text
    .globl two
    .type two, @function
two:
    fac(0x0012) li a0, 2
    fac(0x0012) ret
    .size two, .-two
EOF

$AS tests/t_one.s -o tests/t_one.o || bad "assemble t_one"
$AS tests/t_two.s -o tests/t_two.o || bad "assemble t_two"

rm -f tests/libtest.a
$AR rcs tests/libtest.a tests/t_one.o tests/t_two.o
if [ -f tests/libtest.a ] && head -c 8 tests/libtest.a | grep -q '!<arch>'; then
    pass "create archive"
else
    bad "create archive"
fi

$AR t tests/libtest.a > tests/list.txt
if grep -qx 't_one.o' tests/list.txt && grep -qx 't_two.o' tests/list.txt; then
    pass "list members"
else
    bad "list members"; cat tests/list.txt
fi

# 替换同名成员后仍应只有一份
$AS tests/t_one.s -o tests/t_one.o
$AR rcs tests/libtest.a tests/t_one.o
cnt=$($AR t tests/libtest.a | grep -c '^t_one.o$')
[ "$cnt" -eq 1 ] && pass "replace member" || bad "replace member (count=$cnt)"

# 长文件名（>15 字节）走 GNU // 长名表
cp tests/t_two.o tests/this_is_a_very_long_object_name.o
$AR rcs tests/liblong.a tests/t_one.o tests/this_is_a_very_long_object_name.o
if $AR t tests/liblong.a | grep -qx 'this_is_a_very_long_object_name.o'; then
    pass "long member name"
else
    bad "long member name"; $AR t tests/liblong.a
fi

# 解包并逐字节比对
rm -rf tests/extract
mkdir -p tests/extract
( cd tests/extract && ../../xarch-ar x ../liblong.a )
if cmp -s tests/t_one.o tests/extract/t_one.o &&
   cmp -s tests/this_is_a_very_long_object_name.o tests/extract/this_is_a_very_long_object_name.o; then
    pass "extract members"
else
    bad "extract members"
fi

# 非归档输入应报错
if $AR t tests/t_one.o >/dev/null 2>tests/ar_bad.err; then
    bad "reject non-archive (expected failure)"
elif grep -q 'not an ar archive' tests/ar_bad.err; then
    pass "reject non-archive"
else
    bad "reject non-archive (wrong message)"; cat tests/ar_bad.err
fi

echo
if [ "$fail" -eq 0 ]; then
    echo "ALL TESTS PASSED"
else
    echo "SOME TESTS FAILED"
fi
exit "$fail"
