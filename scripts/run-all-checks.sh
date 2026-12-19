#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# 全量门禁：构建 -> test -> full-test -> os-test -> robustness-test ->
#           fuzz-elf -> diff-gcc -> sanitize-test -> 恢复普通构建
#
# 每一步的完整输出写入 logs/all-checks/<step>.log；
# 汇总（命令、退出码、关键计数）写入 logs/ALL-CHECKS.txt。
# 任一步失败都会继续执行后续步骤，以便一次看到所有问题；
# 最终退出码反映是否存在失败。
set -u
set -o pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
D="$ROOT/logs/all-checks"
SUMMARY="$ROOT/logs/ALL-CHECKS.txt"

mkdir -p "$D"
: > "$SUMMARY"

pass=0
fail=0

log() {
    echo "$*" | tee -a "$SUMMARY"
}

# 每一步都是 shell 函数，便于复用 clean+build。
step_clean_build() {
    make -C "$ROOT" clean && make -C "$ROOT" -j4
}

step_test() {
    make -C "$ROOT" test
}

step_full() {
    make -C "$ROOT" full-test
}

step_os() {
    make -C "$ROOT" os-test
}

step_robustness() {
    make -C "$ROOT" robustness-test
}

step_fuzz() {
    make -C "$ROOT" fuzz-elf
}

step_diff() {
    make -C "$ROOT" diff-gcc
}

step_sanitize() {
    make -C "$ROOT" sanitize-test
}

run_step() {
    name=$1
    shift
    log "=== $name"
    log "+ $*"
    if "$@" >"$D/$name.log" 2>&1; then
        log "PASS: $name"
        pass=$((pass + 1))
    else
        rc=$?
        log "FAIL: $name (exit $rc)"
        tail -20 "$D/$name.log" | sed 's/^/  /' >>"$SUMMARY"
        fail=$((fail + 1))
    fi
}

count_lines() {
    # count_lines <file> <regex>：匹配行数（用于 all-tests 的 PASS/FAIL 行）
    if [ -f "$1" ]; then
        grep -Ec "$2" "$1" 2>/dev/null || true
    else
        echo 0
    fi
}

metric_num() {
    # metric_num <file> <label>：从 "label: N" 提取数字（用于 SUMMARY 的检查数）
    if [ -f "$1" ]; then
        sed -n "s/.*$2: *\\([0-9][0-9]*\\).*/\\1/p" "$1" 2>/dev/null | head -1
    else
        echo 0
    fi
}

log "# xarch 全量门禁报告"
log "生成时间: $(date '+%Y-%m-%d %H:%M:%S')"
log "工程根: $ROOT"
log

run_step build step_clean_build

run_step test step_test
log "  all-tests: PASS=$(count_lines "$ROOT/logs/all-tests.log" '^PASS') FAIL=$(count_lines "$ROOT/logs/all-tests.log" '^FAIL')"

run_step full-test step_full
log "  full-run: PASS=$(count_lines "$ROOT/logs/full-run.log" '^PASS') FAIL=$(count_lines "$ROOT/logs/full-run.log" '^FAIL')"

run_step os-test step_os
log "  os-test: PASS=$(metric_num "$ROOT/logs/xarch-os.full/SUMMARY.txt" 'PASS 检查')"

run_step robustness-test step_robustness
log "  robustness: PASS=$(metric_num "$ROOT/logs/robustness/SUMMARY.txt" 'PASS 检查') FAIL=$(metric_num "$ROOT/logs/robustness/SUMMARY.txt" 'FAIL 检查')"

run_step fuzz-elf step_fuzz
log "  fuzz-elf: samples=$(metric_num "$ROOT/logs/fuzz-elf/SUMMARY.txt" '样本数') runs=$(metric_num "$ROOT/logs/fuzz-elf/SUMMARY.txt" '总执行次数') failures=$(metric_num "$ROOT/logs/fuzz-elf/SUMMARY.txt" '失败数')"

run_step diff-gcc step_diff
log "  diff-gcc: PASS=$(metric_num "$ROOT/logs/diff-gcc/SUMMARY.txt" 'PASS 样例') FAIL=$(metric_num "$ROOT/logs/diff-gcc/SUMMARY.txt" 'FAIL 样例')"

run_step sanitize-test step_sanitize
log "  sanitize: PASS=$(count_lines "$ROOT/logs/all-tests.log" '^PASS') FAIL=$(count_lines "$ROOT/logs/all-tests.log" '^FAIL')"
san_err=$(count_lines "$ROOT/logs/all-tests.log" 'runtime error|AddressSanitizer|UndefinedBehaviorSanitizer')
log "  sanitize: runtime-error/ASan=$san_err"
if [ "${san_err:-0}" -gt 0 ]; then
    fail=$((fail + 1))
fi

# sanitizer 会替换 tools/bin；最后恢复普通构建，避免后续使用时误用 sanitizer 产物。
run_step restore-build step_clean_build

log
if [ "$fail" -eq 0 ]; then
    log "RESULT: PASS (PASS=$pass FAIL=$fail)"
else
    log "RESULT: FAIL (PASS=$pass FAIL=$fail)"
fi
log "SUMMARY: $SUMMARY"

if [ "$fail" -eq 0 ]; then
    echo PASS >"$D/RESULT.txt"
    exit 0
fi
echo FAIL >"$D/RESULT.txt"
exit 1
