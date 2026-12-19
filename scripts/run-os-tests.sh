#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# xarch-os 独立测试：构建、运行、OSLOG、控制台/FS/U 模式/抢占/PMP
set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
D="$ROOT/logs/xarch-os.full"
CC="$ROOT/tools/bin/xarch-gcc"
FSIM="$ROOT/tools/bin/xarch-fsim"
OD="$ROOT/tools/bin/xarch-objdump"
RD="$ROOT/tools/bin/xarch-readelf"
LOG="$D/process.log"

mkdir -p "$D"
: > "$LOG"
fail=0

record() {
    if [ "$2" -eq 0 ]; then
        echo "PASS: $1" | tee -a "$LOG"
    else
        echo "FAIL: $1 (rc=$2)" | tee -a "$LOG"
        fail=1
    fi
}

check_case() {
    name=$1
    want=$2
    shift 2
    { echo "=== $name"; echo "+ $*"; } >> "$LOG"
    "$@" > "$D/$name.out" 2> "$D/$name.err"
    rc=$?
    echo "rc=$rc (want $want)" >> "$LOG"
    if [ "$rc" -eq "$want" ]; then
        record "$name" 0
    else
        echo "FAIL: $name (rc=$rc, want=$want)" | tee -a "$LOG"
        fail=1
    fi
}

need() {
    name=$1
    file=$2
    pat=$3
    if [ -f "$file" ] && grep -q "$pat" "$file"; then
        record "check $name" 0
    else
        echo "FAIL: check $name ($pat in ${file#$ROOT/})" | tee -a "$LOG"
        fail=1
    fi
}

{
    echo "# xarch-os test process"
    echo "开始时间: $(date '+%Y-%m-%d %H:%M:%S')"
} >> "$LOG"

check_case build 0 "$CC" -g -nostdlib -nostartfiles \
    os/boot.s os/csr.s os/trap.s os/user.s os/syscall.s os/kernel.c \
    -o "$D/kernel.elf"

check_case console 0 "$FSIM" --stats --oslog "$D/console.oslog" \
    --input $'help\necho os console\ntick\nuptime\nver\nhalt\n' "$D/kernel.elf"
need "console banner" "$D/console.out" "xarch-os v0.7 console"
need "console help" "$D/console.out" "^commands:"
need "console echo" "$D/console.out" "^os console$"
need "console tick" "$D/console.out" "^ticks="
need "console ver" "$D/console.out" "xarch-os v0.7 (M-mode, U-mode demo)"
need "console halt" "$D/console.out" "^\[os\] bye$"
need "console stats" "$D/console.err" "traps=[1-9]"

check_case fs-basic 0 "$FSIM" --stats --oslog "$D/fs-basic.oslog" \
    --input $'write a.txt hello os\ncat a.txt\nls\nfsstat\nhalt\n' "$D/kernel.elf"
need "fs write" "$D/fs-basic.out" "^wrote a.txt (8 bytes)$"
need "fs cat" "$D/fs-basic.out" "^hello os$"
need "fs ls" "$D/fs-basic.out" "a.txt"
need "fs stat" "$D/fs-basic.out" "files=1/12 bytes=8"

check_case fs-rm 0 "$FSIM" --stats --oslog "$D/fs-rm.oslog" \
    --input $'write tmp.txt x\nrm tmp.txt\ncat tmp.txt\nfsstat\nhalt\n' "$D/kernel.elf"
need "fs removed" "$D/fs-rm.out" "^removed tmp.txt$"
need "fs missing" "$D/fs-rm.out" "^no such file: tmp.txt$"
need "fs empty" "$D/fs-rm.out" "files=0/12"

check_case user 0 "$FSIM" --stats --oslog "$D/user.oslog" \
    --input $'write seed.txt hello fs\ncat seed.txt\nuser\nls\ncat u.txt\nfsstat\nhalt\n' \
    "$D/kernel.elf"
need "userA start" "$D/user.out" "^userA: start$"
need "userB start" "$D/user.out" "^userB: start$"
need "userB read" "$D/user.out" "^userB: read u.txt = written by user A$"
need "userA resumed" "$D/user.out" "^userA: resumed$"
need "userB resumed" "$D/user.out" "^userB: resumed$"
need "user finish" "$D/user.out" "^\[sched\] all user tasks exited$"
need "user OSLOG switch" "$D/user.oslog" "^\[SCHED\] pid 1 -> 2$"
awk 'BEGIN{bad=0} $0 != "" && $0 !~ /^\[/ {bad=1} END{exit bad}' "$D/user.oslog"
record "check user OSLOG atomic" "$?"

check_case preempt 0 "$FSIM" --stats --oslog "$D/preempt.oslog" \
    --input $'preempt\nver\nhalt\n' "$D/kernel.elf"
need "preempt A" "$D/preempt.out" "^preemptA: done$"
need "preempt B" "$D/preempt.out" "^preemptB: done$"
need "preempt finish" "$D/preempt.out" "^\[sched\] all preemptive tasks exited$"
need "preempt OSLOG" "$D/preempt.oslog" "^\[SCHED\] preempt pid 3 -> 4"
need "preempt ver" "$D/preempt.out" "xarch-os v0.7 (M-mode, U-mode demo)"

check_case pmp 0 "$FSIM" --stats --oslog "$D/pmp.oslog" \
    --input $'pmp\nver\nhalt\n' "$D/kernel.elf"
need "PMP trying" "$D/pmp.out" "^pmp: trying U-mode MMIO...$"
need "PMP denied" "$D/pmp.out" "\[pmp\] U-mode access denied: pid=5 cause=7 addr=0x10000000"
need "PMP finish" "$D/pmp.out" "^\[pmp\] demo finished$"
need "PMP OSLOG" "$D/pmp.oslog" "^\[SCHED\] pid=5 access fault cause=7 addr=0x10000000"
need "PMP ver" "$D/pmp.out" "xarch-os v0.7 (M-mode, U-mode demo)"

check_case oslog-echo 0 "$FSIM" --oslog "$D/echo.oslog" --oslog-echo \
    --input $'ver\nhalt\n' "$D/kernel.elf"
need "echo BOOT" "$D/oslog-echo.err" "^\[BOOT\]"
need "echo CMD" "$D/oslog-echo.err" "^\[CMD\] halt$"
need "echo file" "$D/echo.oslog" "^\[CMD\] ver$"

check_case line-edit 0 "$FSIM" --input $'echo ab\x7fc\nhalt\n' "$D/kernel.elf"
need "line edit" "$D/line-edit.out" "^ac$"

check_case idle-limit 124 "$FSIM" --max-steps=20000 "$D/kernel.elf"
need "idle prompt" "$D/idle-limit.out" "xarch-os> "
need "idle limit" "$D/idle-limit.err" "step limit reached"

printf 'ver\nhalt\n' > "$D/console-input.txt"
check_case interactive 0 "$FSIM" --console "$D/kernel.elf" < "$D/console-input.txt"
need "interactive ver" "$D/interactive.out" "xarch-os v0.7 (M-mode, U-mode demo)"
need "interactive bye" "$D/interactive.out" "^\[os\] bye$"

check_case trace 0 "$FSIM" --trace --max-steps=200000 \
    --input $'ver\nhalt\n' "$D/kernel.elf"
need "trace fac" "$D/trace.err" "fac=0x0012"
need "trace trap" "$D/trace.err" "\[trap\] cause="
need "trace mtime" "$D/trace.err" "mtime="

check_case objdump 0 "$OD" -d -S "$D/kernel.elf"
check_case readelf 0 "$RD" -a "$D/kernel.elf"
check_case debug-line 0 "$RD" --debug-dump=line "$D/kernel.elf"

{
    echo "# xarch-os 测试报告"
    echo
    echo "生成时间: $(date '+%Y-%m-%d %H:%M:%S')"
    echo "内核: ${D#$ROOT/}/kernel.elf"
    echo
    if [ "$fail" -eq 0 ]; then echo "## 总体结果: PASS"; else echo "## 总体结果: FAIL"; fi
    echo "- PASS 检查: $(grep -c '^PASS:' "$LOG")"
    echo "- FAIL 检查: $(grep -c '^FAIL:' "$LOG")"
    echo
    echo "## 场景统计"
    for n in console fs-basic fs-rm user preempt pmp; do
        [ -f "$D/$n.err" ] && tail -1 "$D/$n.err" | sed "s/^/  $n: /"
    done
    echo
    echo "## 覆盖"
    echo "  console / fs-basic / fs-rm / user / preempt / pmp / oslog-echo"
    echo "  line-edit / idle-limit / interactive / trace / objdump / readelf / DWARF line"
    echo
    echo "## OSLOG 关键行"
    grep -hE '^\[(CMD|FS|SYS|SCHED|BOOT)\]' "$D/console.oslog" "$D/fs-basic.oslog" \
        "$D/user.oslog" "$D/preempt.oslog" "$D/pmp.oslog" 2>/dev/null | head -30 | sed 's/^/  /'
    echo
    echo "## 文件"
    ls -lh "$D" | sed '1d' | sed 's/^/  /'
} > "$D/SUMMARY.txt" 2>&1

if [ "$fail" -eq 0 ]; then echo PASS > "$D/RESULT.txt"; else echo FAIL > "$D/RESULT.txt"; fi
echo "RESULT: $(cat "$D/RESULT.txt")"
echo "summary: ${D#$ROOT/}/SUMMARY.txt"
exit "$fail"
