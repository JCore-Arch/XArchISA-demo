#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# 对 test-elf/myrelf.x.NN.c 执行单样例全流程测试。
#
# 用法:
#   scripts/run-sample-full-flow.sh NN [OUTDIR]
#
# 默认输出目录: logs/myrelf.x.NN.full.<YYYY-MM-DD>/
# 脚本只读取源码与 tools/bin，所有产物写入 OUTDIR，不修改工程源码。
set -u
set -o pipefail

if [ "$#" -lt 1 ]; then
    echo "usage: $0 NN [OUTDIR]" >&2
    exit 2
fi

ROOT=$(cd "$(dirname "$0")/.." && pwd)
NN=$1
TAG=${2:-}
SRC="$ROOT/test-elf/myrelf.x.$NN.c"
if [ ! -f "$SRC" ]; then
    echo "source not found: $SRC" >&2
    exit 2
fi

if [ -n "$TAG" ]; then
    D="$ROOT/logs/myrelf.x.$NN.full.$TAG"
else
    D="$ROOT/logs/myrelf.x.$NN.full.$(date '+%Y-%m-%d')"
fi

CC="$ROOT/tools/bin/xarch-gcc"
SIM="$ROOT/tools/bin/xarch-sim"
OD="$ROOT/tools/bin/xarch-objdump"
RD="$ROOT/tools/bin/xarch-readelf"
LOG="$D/process.log"
BASE="myrelf.x.$NN"

mkdir -p "$D"
: > "$LOG"

pass=0
fail=0

run_step() {
    name=$1
    want=$2
    shift 2
    {
        echo "=== $name"
        echo "+ $*"
    } >> "$LOG"
    "$@" >"$D/$name.out" 2>"$D/$name.err"
    rc=$?
    echo "rc=$rc (want $want)" >> "$LOG"
    if [ "$rc" -eq "$want" ]; then
        echo "PASS: $name (rc=$rc)" | tee -a "$LOG"
        pass=$((pass + 1))
    else
        echo "FAIL: $name (rc=$rc, want $want)" | tee -a "$LOG"
        fail=$((fail + 1))
    fi
}

check_contains() {
    name=$1
    file=$2
    pat=$3
    if grep -q "$pat" "$file" 2>/dev/null; then
        echo "PASS: $name" | tee -a "$LOG"
        pass=$((pass + 1))
    else
        echo "FAIL: $name (pattern '$pat' not found in $(basename "$file"))" | tee -a "$LOG"
        fail=$((fail + 1))
    fi
}

check_nonempty() {
    name=$1
    file=$2
    if [ -s "$file" ]; then
        echo "PASS: $name" | tee -a "$LOG"
        pass=$((pass + 1))
    else
        echo "FAIL: $name (empty file $(basename "$file"))" | tee -a "$LOG"
        fail=$((fail + 1))
    fi
}

echo "== xarch full-flow: $BASE ==" | tee -a "$LOG"
echo "root: $ROOT" | tee -a "$LOG"
echo "date: $(date '+%Y-%m-%d %H:%M:%S')" | tee -a "$LOG"

# 0. 工具链与源码基线
run_step version 0 "$CC" --version
run_step sim-version 0 "$SIM" --version
run_step objdump-version 0 "$OD" -v
run_step readelf-version 0 "$RD" -v
sha256sum "$SRC" >"$D/source.sha256" 2>&1
echo "PASS: source sha256" | tee -a "$LOG"
pass=$((pass + 1))

# 1. 预处理
run_step preprocess 0 "$CC" -E "$SRC" -o "$D/$BASE.i"
check_nonempty preprocess-nonempty "$D/$BASE.i"

# 2. 依赖生成
run_step dependency 0 "$CC" -M "$SRC" -o "$D/$BASE.d"
check_contains dependency-source "$D/$BASE.d" "$BASE.c"

# 3. 编译到汇编
run_step assembly 0 "$CC" -S "$SRC" -o "$D/$BASE.s"
check_nonempty assembly-nonempty "$D/$BASE.s"
check_contains assembly-factor "$D/$BASE.s" "fac(0x0012)"

# 4. 汇编到目标文件
run_step object 0 "$CC" -c "$SRC" -o "$D/$BASE.o"
run_step object-header 0 "$RD" -h "$D/$BASE.o"
check_contains object-type "$D/object-header.out" "REL"
check_contains object-machine "$D/object-header.out" "xarch"

# 5. 链接与调试链接
run_step link 0 "$CC" --log "$D/gcc-link.log" "$SRC" -o "$D/$BASE.elf"
run_step debug-link 0 "$CC" --log "$D/gcc-link-g.log" -g "$SRC" -o "$D/$BASE.g.elf"
run_step elf-header 0 "$RD" -h "$D/$BASE.elf"
check_contains elf-exec "$D/elf-header.out" "EXEC"
check_contains elf-machine "$D/elf-header.out" "xarch"

# 6. 运行（带参数，覆盖 argv/envp/CRT 启动路径）
run_step run 0 "$SIM" --max-steps=100000000 --stats --dump-regs \
    "$D/$BASE.elf" aaaaaa bbbbbb
check_contains run-stats "$D/run.err" "stats:"

# 7. 反汇编与 ELF/DWARF 观察
run_step objdump-d 0 "$OD" -d "$D/$BASE.elf"
check_contains objdump-text "$D/objdump-d.out" "\.text"
run_step objdump-dS 0 "$OD" -d -S "$D/$BASE.g.elf"
check_contains objdump-source "$D/objdump-dS.out" "$BASE.c"
run_step readelf-a 0 "$RD" -a "$D/$BASE.elf"
check_contains readelf-sections "$D/readelf-a.out" "\.symtab"
run_step readelf-debug-sections 0 "$RD" -S "$D/$BASE.g.elf"
check_contains debug-info-section "$D/readelf-debug-sections.out" "\.debug_info"
check_contains debug-line-section "$D/readelf-debug-sections.out" "\.debug_line"
run_step debug-info 0 "$RD" --debug-dump=info "$D/$BASE.g.elf"
check_contains dwarf-v5 "$D/debug-info.out" "Version:       5"
check_contains dwarf-cu "$D/debug-info.out" "DW_TAG_compile_unit"
run_step debug-line 0 "$RD" --debug-dump=line "$D/$BASE.g.elf"
check_contains dwarf-line-source "$D/debug-line.out" "$BASE.c"
run_step debug-abbrev 0 "$RD" --debug-dump=abbrev "$D/$BASE.g.elf"
check_nonempty debug-abbrev-nonempty "$D/debug-abbrev.out"
run_step debug-str 0 "$RD" --debug-dump=str "$D/$BASE.g.elf"
check_nonempty debug-str-nonempty "$D/debug-str.out"

# 8. 汇总
{
    echo "# $BASE 全流程测试报告"
    echo
    echo "生成时间: $(date '+%Y-%m-%d %H:%M:%S')"
    echo "工程根: $ROOT"
    echo "源码: ${SRC#$ROOT/}（$(wc -l < "$SRC") 行）"
    echo
    if [ "$fail" -eq 0 ]; then
        echo "## 总体结果: PASS"
    else
        echo "## 总体结果: FAIL"
    fi
    echo "- PASS 检查: $pass"
    echo "- FAIL 检查: $fail"
    echo
    echo "## 工具链版本"
    sed 's/^/  /' "$D/version.out"
    echo
    echo "## 运行统计"
    tail -1 "$D/run.err" | sed 's/^/  /'
    echo
    echo "## 程序输出（前 10 行）"
    head -10 "$D/run.out" | sed 's/^/  /'
    echo
    echo "## 关键产物"
    ls -lh "$D/$BASE.i" "$D/$BASE.s" "$D/$BASE.o" \
        "$D/$BASE.elf" "$D/$BASE.g.elf" | sed 's/^/  /'
    echo
    echo "## SHA256"
    sha256sum "$D/$BASE.elf" "$D/$BASE.g.elf" | sed 's/^/  /'
    echo
    echo "## 产物清单"
    ls -lh "$D" | sed '1d' | sed 's/^/  /'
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
