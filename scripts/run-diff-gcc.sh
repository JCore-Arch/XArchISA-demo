#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# 宿主 GCC 与 xarch 工具链的语义差分测试。
#
# 对 tests/diff-gcc/*.c：
#   1) 宿主编译：cc -std=c17 -O0 -funsigned-char -D_POSIX_C_SOURCE=200809L
#      （-funsigned-char 与 xarch 的“char 默认无符号”对齐）
#   2) xarch 编译：tools/bin/xarch-gcc
#   3) 分别运行，比较 stdout 与退出码。
#
# 输出：logs/diff-gcc/（每个样例的 .out/.err/.diff 与 process.log、SUMMARY.txt）
set -u
set -o pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
D="$ROOT/logs/diff-gcc"
HOSTCC=${HOSTCC:-cc}
CC="$ROOT/tools/bin/xarch-gcc"
SIM="$ROOT/tools/bin/xarch-sim"

mkdir -p "$D"
LOG="$D/process.log"
: > "$LOG"

pass=0
fail=0

for src in "$ROOT"/tests/diff-gcc/*.c; do
    base=$(basename "$src" .c)
    {
        echo "=== $base"
        echo "host: $HOSTCC -std=c17 -O0 -funsigned-char -D_POSIX_C_SOURCE=200809L $src"
        echo "xarch: $CC $src"
    } >>"$LOG"

    if ! "$HOSTCC" -std=c17 -O0 -funsigned-char -D_POSIX_C_SOURCE=200809L \
        "$src" -o "$D/$base.host" >"$D/$base.host.build.err" 2>&1; then
        echo "FAIL: $base (host build)" | tee -a "$LOG"
        cat "$D/$base.host.build.err" | sed 's/^/  /' | tee -a "$LOG"
        fail=$((fail + 1))
        continue
    fi
    if ! "$CC" "$src" -o "$D/$base.xarch" >"$D/$base.xarch.build.err" 2>&1; then
        echo "FAIL: $base (xarch build)" | tee -a "$LOG"
        cat "$D/$base.xarch.build.err" | sed 's/^/  /' | tee -a "$LOG"
        fail=$((fail + 1))
        continue
    fi

    "$D/$base.host" >"$D/$base.host.out" 2>"$D/$base.host.err"
    hrc=$?
    "$SIM" "$D/$base.xarch" >"$D/$base.xarch.out" 2>"$D/$base.xarch.err"
    xrc=$?
    echo "host rc=$hrc xarch rc=$xrc" >>"$LOG"

    if [ "$hrc" -ne "$xrc" ]; then
        echo "FAIL: $base (exit $hrc vs $xrc)" | tee -a "$LOG"
        fail=$((fail + 1))
        continue
    fi
    if diff -u "$D/$base.host.out" "$D/$base.xarch.out" >"$D/$base.diff" 2>&1; then
        echo "PASS: $base" | tee -a "$LOG"
        pass=$((pass + 1))
    else
        echo "FAIL: $base (stdout differs)" | tee -a "$LOG"
        cat "$D/$base.diff" | sed 's/^/  /' | tee -a "$LOG"
        fail=$((fail + 1))
    fi
done

{
    echo "# 宿主 GCC 差分测试报告"
    echo
    echo "生成时间: $(date '+%Y-%m-%d %H:%M:%S')"
    echo "工程根: $ROOT"
    echo "宿主编译器: $HOSTCC"
    echo
    if [ "$fail" -eq 0 ]; then
        echo "## 总体结果: PASS"
    else
        echo "## 总体结果: FAIL"
    fi
    echo "- PASS 样例: $pass"
    echo "- FAIL 样例: $fail"
    echo
    echo "## 说明"
    echo "宿主使用 -funsigned-char，与 xarch 的 char 默认无符号保持一致；"
    echo "比较 stdout 与退出码，不比较指针地址/时间/随机数等非确定输出。"
} >"$D/SUMMARY.txt" 2>&1

if [ "$fail" -eq 0 ]; then
    echo PASS >"$D/RESULT.txt"
else
    echo FAIL >"$D/RESULT.txt"
fi
echo
echo "RESULT: $(cat "$D/RESULT.txt")  (PASS=$pass FAIL=$fail)"
echo "SUMMARY: $D/SUMMARY.txt"
exit "$fail"
