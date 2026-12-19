#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# run-full-tests.sh — 全体量测试 + 中间产物归档
#
# 设计目标：
#   1) 复用 scripts/run-tests.sh 跑 11 个测试套件（测试结果写入 logs/）；
#   2) 对 test-elf/myrelf.x.00–17 全部 18 个样例执行完整流程：
#      -E/-S/-c/链接/-g 链接/模拟器运行/objdump -d -S/readelf/DWARF，
#      产物统一放入 logs/intermediate/samples/；
#   3) 归档 RVC、OS 抢占等专项证据到 logs/intermediate/；
#   4) 汇总写入 logs/full-run.log 与 logs/FINAL-SUMMARY.txt。
#
# 注意：脚本只写 logs/，不修改源码或测试输入。

set -u
set -o pipefail
START_TS=$(date +%s)

ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"

LOGDIR="$ROOT/logs"
INT="$LOGDIR/intermediate"
BIN="$ROOT/tools/bin"
CC="$BIN/xarch-gcc"
SIM="$BIN/xarch-sim"
OD="$BIN/xarch-objdump"
RD="$BIN/xarch-readelf"

mkdir -p "$INT"
: > "$LOGDIR/full-run.log"

fail=0
log() { echo "$*" | tee -a "$LOGDIR/full-run.log"; }

# run：执行动作并把 stdout/stderr 追加到 full-run.log
run() {
    name=$1
    shift
    {
        echo "=== $name"
        echo "+ $*"
    } >>"$LOGDIR/full-run.log"
    if "$@" >>"$LOGDIR/full-run.log" 2>&1; then
        log "PASS: $name"
    else
        log "FAIL: $name (exit $?)"
        fail=1
    fi
}

# run_out：执行动作，stdout/stderr 分别写入指定中间文件
run_out() {
    name=$1
    out=$2
    shift 2
    {
        echo "=== $name"
        echo "+ $* > ${out#$ROOT/}"
    } >>"$LOGDIR/full-run.log"
    if "$@" >"$out" 2>"$out.err"; then
        log "PASS: $name -> ${out#$ROOT/}"
    else
        log "FAIL: $name (exit $?)"
        fail=1
    fi
}

# run_prog：运行样例程序，按预期退出码判定（样例 main 的返回值有语义）
run_prog() {
    name=$1
    out=$2
    expect=$3
    shift 3
    {
        echo "=== $name"
        echo "+ $* > ${out#$ROOT/} (expect exit $expect)"
    } >>"$LOGDIR/full-run.log"
    "$@" >"$out" 2>"$out.err"
    rc=$?
    if [ "$rc" -eq "$expect" ]; then
        log "PASS: $name (exit $rc)"
    else
        log "FAIL: $name (exit $rc, want $expect)"
        fail=1
    fi
}

log "=== xarch full tests @ $(date '+%Y-%m-%d %H:%M:%S') ==="
log "logdir: $LOGDIR"
log "intermediate dir: $INT"

# 1) 全量测试（内部会先构建各工具）
echo "=== run-tests.sh" >>"$LOGDIR/full-run.log"
if "$ROOT/scripts/run-tests.sh" >>"$LOGDIR/full-run.log" 2>&1; then
    log "PASS: all test suites"
else
    log "FAIL: all test suites"
    fail=1
fi

# 2) 代表性样例的中间产物
log "--- intermediate artifacts ---"

# 2.1 t_complex.c：预处理 / 汇编 / 目标文件 / 可执行文件
run_out "t_complex -E"  "$INT/t_complex.i"   "$CC" -E "$ROOT/tools/xarch-gcc/tests/t_complex.c"
run "t_complex -S" "$CC" -S "$ROOT/tools/xarch-gcc/tests/t_complex.c" -o "$INT/t_complex.s"
run "t_complex -c" "$CC" -c "$ROOT/tools/xarch-gcc/tests/t_complex.c" -o "$INT/t_complex.o"
run "t_complex link" "$CC" "$ROOT/tools/xarch-gcc/tests/t_complex.c" -o "$INT/t_complex.elf"
run_prog "t_complex run" "$INT/t_complex.run.log" 6 "$SIM" "$INT/t_complex.elf"
run_out "t_complex objdump -d" "$INT/t_complex.objdump.txt" "$OD" -d "$INT/t_complex.elf"
run_out "t_complex readelf -a" "$INT/t_complex.readelf.txt" "$RD" -a "$INT/t_complex.elf"

# 2.2 myrelf.x.03.c：端到端样例（argv/envp）
run "x03 -S" "$CC" -S "$ROOT/test-elf/myrelf.x.03.c" -o "$INT/myrelf.x.03.s"
run "x03 link" "$CC" "$ROOT/test-elf/myrelf.x.03.c" -o "$INT/myrelf.x.03.elf"
run_prog "x03 run" "$INT/myrelf.x.03.run.log" 0 "$SIM" "$INT/myrelf.x.03.elf" aaaaaa bbbbbb

# 2.3 myrelf.x.16.c：大型真实样例（源码目录保留调试版 ELF）
run "x16 -S" "$CC" -S "$ROOT/test-elf/myrelf.x.16.c" -o "$INT/myrelf.x.16.s"
run "x16 -c" "$CC" -c "$ROOT/test-elf/myrelf.x.16.c" -o "$INT/myrelf.x.16.o"
run_out "x16 -M"    "$INT/myrelf.x.16.d"    "$CC" -M "$ROOT/test-elf/myrelf.x.16.c"
run "x16 link" "$CC" "$ROOT/test-elf/myrelf.x.16.c" -o "$INT/myrelf.x.16.elf"
run "x16 -g link" "$CC" -g "$ROOT/test-elf/myrelf.x.16.c" -o "$INT/myrelf.x.16.g.elf"
run_prog "x16 run" "$INT/myrelf.x.16.run.log" 0 "$SIM" "$INT/myrelf.x.16.elf" aaaaaa bbbbbb
run_out "x16 -d -S" "$INT/myrelf.x.16.objdump-dS.log" "$OD" -d -S "$INT/myrelf.x.16.g.elf"
run_out "x16 readelf -a" "$INT/myrelf.x.16.readelf.txt" "$RD" -a "$INT/myrelf.x.16.elf"
run_out "x16 debug info" "$INT/myrelf.x.16.debug-info.txt" "$RD" --debug-dump=info "$INT/myrelf.x.16.g.elf"
run_out "x16 debug line" "$INT/myrelf.x.16.debug-line.txt" "$RD" --debug-dump=line "$INT/myrelf.x.16.g.elf"

# 2.4 myrelf.x.17.c：大型真实样例的汇编/目标文件
run "x17 -S" "$CC" -S "$ROOT/test-elf/myrelf.x.17.c" -o "$INT/myrelf.x.17.s"
run "x17 -c" "$CC" -c "$ROOT/test-elf/myrelf.x.17.c" -o "$INT/myrelf.x.17.o"

# 2.5 runtime/libc.c：运行时主体的汇编中间结果
run "libc -S" "$BIN/xarch-cc1" -S "$ROOT/tools/xarch-gcc/runtime/libc.c" \
    -I "$ROOT/tools/xarch-gcc/include" -o "$INT/libc.s"

# 2.6 xarch-fsim：前缀 + 整数 RVC 全系统测试内核
run "fsim rvc build" "$CC" -nostdlib -nostartfiles \
    "$ROOT/tools/xarch-fsim/tests/rvc_kernel.s" -o "$INT/fsim_rvc.elf"
run_out "fsim rvc run" "$INT/fsim_rvc.run.log" \
    "$BIN/xarch-fsim" --stats "$INT/fsim_rvc.elf"
run_out "fsim rvc objdump" "$INT/fsim_rvc.objdump.txt" \
    "$OD" -d "$INT/fsim_rvc.elf"
run "fsim rvc no-prefix build" "$CC" -nostdlib -nostartfiles -mno-prefix \
    "$ROOT/tools/xarch-fsim/tests/rvc_kernel.s" -o "$INT/fsim_rvc_noprefix.elf"
run_out "fsim rvc no-prefix run" "$INT/fsim_rvc_noprefix.run.log" \
    "$BIN/xarch-fsim" --stats "$INT/fsim_rvc_noprefix.elf"

# 2.7 xarch-as 整数 RVC 语料：编码、目标文件与反汇编
run "rvc corpus elf" "$BIN/xarch-as" \
    "$ROOT/tools/xarch-as/tests/rvc_corpus.s" -o "$INT/rvc_corpus.o"
run "rvc corpus no-prefix" "$BIN/xarch-as" --format=binary --prefix=none \
    "$ROOT/tools/xarch-as/tests/rvc_corpus.s" -o "$INT/rvc_corpus.none.bin"
run "rvc corpus prefixed" "$BIN/xarch-as" --format=binary --prefix=nop \
    "$ROOT/tools/xarch-as/tests/rvc_corpus.s" -o "$INT/rvc_corpus.nop.bin"
run_out "rvc corpus bytes" "$INT/rvc_corpus.none.hex" \
    od -An -v -tx1 "$INT/rvc_corpus.none.bin"
run_out "rvc corpus objdump" "$INT/rvc_corpus.objdump.txt" \
    "$OD" -d "$INT/rvc_corpus.o"

# 2.8 xarch-fsim + OS：定时器抢占 U 模式任务
run "os preempt build" "$CC" -nostdlib -nostartfiles \
    "$ROOT/os/boot.s" "$ROOT/os/csr.s" "$ROOT/os/trap.s" \
    "$ROOT/os/user.s" "$ROOT/os/syscall.s" "$ROOT/os/kernel.c" \
    -o "$INT/os_preempt.elf"
run_out "os preempt run" "$INT/os_preempt.run.log" \
    "$BIN/xarch-fsim" --stats --oslog "$INT/os_preempt.oslog" \
    --input $'preempt\nver\nhalt\n' "$INT/os_preempt.elf"
run_out "os preempt objdump" "$INT/os_preempt.objdump.txt" \
    "$OD" -d -S "$INT/os_preempt.elf"

# 2.9 全样例：test-elf/myrelf.x.00–17 全流程
SAMPLE_DIR="$INT/samples"
mkdir -p "$SAMPLE_DIR"
for i in $(seq -w 0 17); do
    src="$ROOT/test-elf/myrelf.x.$i.c"
    d="$SAMPLE_DIR/myrelf.x.$i"
    mkdir -p "$d"
    run_out "x$i -E" "$d/preprocess.i" "$CC" -E "$src"
    run "x$i -S" "$CC" -S "$src" -o "$d/myrelf.x.$i.s"
    run "x$i -c" "$CC" -c "$src" -o "$d/myrelf.x.$i.o"
    run "x$i link" "$CC" "$src" -o "$d/myrelf.x.$i.elf"
    run "x$i -g link" "$CC" -g "$src" -o "$d/myrelf.x.$i.g.elf"
    run_prog "x$i run" "$d/run.log" 0 "$SIM" \
        --max-steps=100000000 --stats "$d/myrelf.x.$i.elf" aaaaaa bbbbbb
    run_out "x$i objdump -d -S" "$d/objdump-dS.txt" \
        "$OD" -d -S "$d/myrelf.x.$i.g.elf"
    run_out "x$i readelf -a" "$d/readelf.txt" "$RD" -a "$d/myrelf.x.$i.elf"
    run_out "x$i debug info" "$d/debug-info.txt" \
        "$RD" --debug-dump=info "$d/myrelf.x.$i.g.elf"
    run_out "x$i debug line" "$d/debug-line.txt" \
        "$RD" --debug-dump=line "$d/myrelf.x.$i.g.elf"
done

{
    echo "# test-elf 全样例索引"
    echo "生成时间: $(date '+%Y-%m-%d %H:%M:%S')"
    echo
    echo "每个目录包含：preprocess.i、.s、.o、普通/调试 ELF、run.log/run.log.err、"
    echo "objdump-dS.txt、readelf.txt、debug-info.txt、debug-line.txt。"
    echo
    for i in $(seq -w 0 17); do
        d="$SAMPLE_DIR/myrelf.x.$i"
        printf 'x%s: ' "$i"
        if [ -f "$d/myrelf.x.$i.elf" ]; then
            printf 'elf=%s ' "$(wc -c < "$d/myrelf.x.$i.elf")"
        fi
        if [ -f "$d/run.log.err" ]; then
            tail -1 "$d/run.log.err"
        else
            echo "(no run log)"
        fi
    done
} > "$SAMPLE_DIR/README.txt"

# 3) 中间产物索引（文件大小 + 生成命令说明）
{
    echo "# xarch 中间产物索引"
    echo "生成时间: $(date '+%Y-%m-%d %H:%M:%S')"
    echo
    echo "## 文件"
    ls -lh "$INT" | sed '1d' | grep -v ' README.txt$'
    echo
    echo "## 说明"
    echo "- *.i / *.s / *.o / *.elf：预处理、汇编、目标文件、可执行文件"
    echo "- *.objdump-dS.log：objdump -d -S 源码交错反汇编"
    echo "- *.readelf.txt / *.debug-*.txt：ELF 与 DWARF 视图"
    echo "- *.run.log：xarch-sim / xarch-fsim 运行输出"
    echo "- fsim_rvc.*：前缀 + RVC 全系统测试内核及其运行/反汇编（含无前缀变体）"
    echo "- rvc_corpus.*：整数 RVC 汇编语料、无前缀/带前缀字节流与反汇编"
    echo "- os_preempt.*：定时器抢占 U 模式任务的 OS ELF、运行日志、OSLOG 与反汇编"
    echo "- samples/myrelf.x.NN/：18 个样例的 -E/-S/-c/ELF/-g/运行/反汇编/readelf/DWARF"
    echo "- *.d：Makefile 依赖"
} >"$INT/README.txt"

log "intermediate index: ${INT#$ROOT/}/README.txt"

# 4) 最终汇总（过程见 full-run.log，套件细节见 xarch-*-test.log）
END_TS=$(date +%s)
{
    echo "# xarch 全体量测试最终汇总"
    echo "生成时间: $(date '+%Y-%m-%d %H:%M:%S')"
    echo "耗时: $((END_TS - START_TS)) 秒"
    echo
    echo "## 11 个测试套件"
    echo "all-tests PASS 行: $(grep -c '^PASS:' "$LOGDIR/all-tests.log")"
    echo "all-tests FAIL 行: $(grep -c '^FAIL:' "$LOGDIR/all-tests.log")"
    echo "all-tests 结果: $(tail -1 "$LOGDIR/all-tests.log")"
    echo
    echo "## 各套件 PASS 数"
    for f in "$LOGDIR"/xarch-*-test.log; do
        printf '%-32s %s\n' "$(basename "$f")" "$(grep -c '^PASS:' "$f")"
    done
    echo
    echo "## 全流程步骤"
    echo "full-run PASS 行: $(grep -c '^PASS:' "$LOGDIR/full-run.log")"
    echo "full-run FAIL 行: $(grep -c '^FAIL:' "$LOGDIR/full-run.log")"
    echo
    echo "## test-elf 全样例运行"
    for i in $(seq -w 0 17); do
        if grep -q "^PASS: x$i run" "$LOGDIR/full-run.log"; then
            printf 'myrelf.x.%s: PASS  ' "$i"
        else
            printf 'myrelf.x.%s: FAIL  ' "$i"
        fi
        d="$INT/samples/myrelf.x.$i"
        if [ -f "$d/run.log.err" ]; then
            tail -1 "$d/run.log.err"
        else
            echo "(no run log)"
        fi
    done
    echo
    echo "## 证据位置"
    echo "- 全流程过程: logs/full-run.log"
    echo "- 套件汇总:   logs/all-tests.log"
    echo "- 样例产物:   logs/intermediate/samples/"
    echo "- RVC 证据:   logs/intermediate/rvc_corpus.* / fsim_rvc*"
    echo "- OS 抢占:    logs/intermediate/os_preempt.*"
} > "$LOGDIR/FINAL-SUMMARY.txt"

log "final summary: ${LOGDIR#$ROOT/}/FINAL-SUMMARY.txt"

# 5) logs 目录索引
{
    echo "# xarch logs 目录索引"
    echo "生成时间: $(date '+%Y-%m-%d %H:%M:%S')"
    echo
    echo "- build-process.log      : make clean + make -j4 过程"
    echo "- test-process.log       : run-full-tests.sh 外层输出"
    echo "- all-tests.log          : 11 个测试套件汇总"
    echo "- full-run.log           : 全流程步骤、命令与 PASS/FAIL"
    echo "- FINAL-SUMMARY.txt      : 最终统计与 18 个样例运行结果"
    echo "- xarch-<tool>-test.log  : 单工具套件输出"
    echo "- xarch-<tool>-runtime.log: 带 --log 的工具运行记录"
    echo "- intermediate/README.txt: 中间产物索引"
    echo "- intermediate/samples/  : myrelf.x.00–17 的 -E/-S/-c/ELF/-g/运行/反汇编/DWARF"
    echo "- intermediate/rvc_corpus.* / fsim_rvc* : RVC 专项证据"
    echo "- intermediate/os_preempt.* : OS 定时抢占专项证据"
    for d in "$LOGDIR"/myrelf.x.*.full; do
        [ -d "$d" ] || continue
        b=$(basename "$d")
        n=${b#myrelf.x.}
        n=${n%.full}
        printf -- '- %-22s : x%s 专项全流程（-E/-S/-c/-g/运行/objdump/readelf/DWARF）\n' \
            "$b/" "$n"
    done
    if [ -d "$LOGDIR/xarch-os.full" ]; then
        echo "- xarch-os.full/         : xarch-os 独立测试（控制台/FS/U模式/抢占/PMP/OSLOG）"
    fi
    echo
    echo "常用命令: make test / make full-test"
} > "$LOGDIR/README.txt"
log "logs index: ${LOGDIR#$ROOT/}/README.txt"
if [ "$fail" -eq 0 ]; then
    log "full-run exit=0"
else
    log "full-run exit=1"
fi
exit "$fail"
