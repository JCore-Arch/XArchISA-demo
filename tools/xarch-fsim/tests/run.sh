#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# xarch-fsim 全系统模拟器回归测试：构建 xarch-os 并在模拟器中运行
set -u
. "$(dirname "$0")/../../common/log_preamble.sh"
cd "$(dirname "$0")/.."

CC=../xarch-gcc/xarch-gcc
FSIM=./xarch-fsim
fail=0
pass() { echo "PASS: $1"; }
bad()  { echo "FAIL: $1"; fail=1; }

make -C ../xarch-as >/dev/null 2>&1 || { echo "build xarch-as failed"; exit 1; }
make -C ../xarch-ld >/dev/null 2>&1 || { echo "build xarch-ld failed"; exit 1; }
make -C ../xarch-cc1 >/dev/null 2>&1 || { echo "build xarch-cc1 failed"; exit 1; }
make -C ../xarch-gcc all >/dev/null 2>&1 || { echo "build xarch-gcc failed"; exit 1; }
make >/dev/null 2>&1 || { echo "build xarch-fsim failed"; exit 1; }

rm -f tests/kernel.elf
$CC -nostdlib -nostartfiles ../../os/boot.s ../../os/csr.s ../../os/trap.s \
    ../../os/user.s ../../os/syscall.s ../../os/kernel.c \
    -o tests/kernel.elf 2>tests/build.err
if [ -f tests/kernel.elf ]; then
    pass "build xarch-os kernel"
else
    bad "build xarch-os kernel"
    cat tests/build.err
fi

INPUT=$'help\necho hello console\ntick\nuptime\nver\nhalt\n'
$FSIM --stats --input "$INPUT" tests/kernel.elf >tests/run.out 2>tests/run.err
rc=$?
if [ "$rc" -eq 0 ] &&
   grep -q 'xarch-os v0.7 console' tests/run.out &&
   grep -q '^commands:' tests/run.out &&
   grep -q '^hello console$' tests/run.out &&
   grep -q '^ticks=' tests/run.out &&
   grep -q 'xarch-os v0.7 (M-mode, U-mode demo)' tests/run.out &&
   grep -q '^\[os\] bye$' tests/run.out; then
    pass "console commands + timer interrupts"
else
    bad "console commands + timer interrupts (exit $rc)"
    cat tests/run.out
    cat tests/run.err
fi

if grep -Eq 'traps=[1-9]' tests/run.err &&
   grep -Eq 'uart=[1-9]' tests/run.err; then
    pass "full-system stats"
else
    bad "full-system stats"
fi

# 文件系统 + 用户态 + 调度器
FS_INPUT=$'write seed.txt hello fs\ncat seed.txt\nuser\nls\ncat u.txt\nfsstat\nhalt\n'
$FSIM --stats --input "$FS_INPUT" tests/kernel.elf >tests/run_fs.out 2>tests/run_fs.err
rc=$?
if [ "$rc" -eq 0 ] &&
   grep -q '^wrote seed.txt (8 bytes)$' tests/run_fs.out &&
   grep -q '^hello fs$' tests/run_fs.out &&
   grep -q '^userA: start$' tests/run_fs.out &&
   grep -q '^userB: start$' tests/run_fs.out &&
   grep -q '^userB: read u.txt = written by user A$' tests/run_fs.out &&
   grep -q '^userA: resumed$' tests/run_fs.out &&
   grep -q '^userB: resumed$' tests/run_fs.out &&
   grep -q '^\[sched\] all user tasks exited$' tests/run_fs.out &&
   grep -q 'files=2/12 bytes=25' tests/run_fs.out; then
    pass "ramfs + U-mode + scheduler"
else
    bad "ramfs + U-mode + scheduler (exit $rc)"
    cat tests/run_fs.out
    cat tests/run_fs.err
fi

# 内核 -> 模拟器日志（OSLOG MMIO）
$FSIM --oslog tests/os.log --input "$FS_INPUT" tests/kernel.elf >tests/run_oslog.out 2>tests/run_oslog.err
rc=$?
if [ "$rc" -eq 0 ] &&
   grep -q '^\[BOOT\] xarch-os v0.7' tests/os.log &&
   grep -q '^\[CMD\] write seed.txt hello fs$' tests/os.log &&
   grep -q '^\[FS\] write seed.txt size=8$' tests/os.log &&
   grep -q '^\[SYS\] pid=1 fs_write "u.txt"$' tests/os.log &&
   grep -q '^\[SCHED\] pid 1 -> 2$' tests/os.log &&
   grep -q '^\[SYS\] pid=2 fs_read "u.txt"$' tests/os.log &&
   grep -q '^\[SCHED\] all user tasks exited$' tests/os.log; then
    pass "kernel OSLOG events"
else
    bad "kernel OSLOG events (exit $rc)"
    cat tests/os.log
fi

# 日志行必须完整，不能被定时器中断切成半行
if awk 'BEGIN{bad=0} $0 != "" && $0 !~ /^\[/ {bad=1} END{exit bad}' tests/os.log; then
    pass "OSLOG atomic lines"
else
    bad "OSLOG atomic lines"
    cat tests/os.log
fi

# --oslog-echo：同时输出到 stderr
$FSIM --oslog /dev/null --oslog-echo --input $'halt\n' tests/kernel.elf >/dev/null 2>tests/oslog_echo.err
if grep -q '^\[BOOT\]' tests/oslog_echo.err && grep -q '^\[CMD\] halt' tests/oslog_echo.err; then
    pass "OSLOG echo"
else
    bad "OSLOG echo"
    cat tests/oslog_echo.err
fi

# 退格编辑：echo ab<DEL>c -> ac
$FSIM --input $'echo ab\x7fc\nhalt\n' tests/kernel.elf >tests/run_edit.out 2>/dev/null
if grep -q '^ac$' tests/run_edit.out; then
    pass "console line editing"
else
    bad "console line editing"
    cat tests/run_edit.out
fi

# 无输入：应停在提示符，达到步数上限
$FSIM --max-steps=20000 tests/kernel.elf >tests/run_noinput.out 2>/dev/null
rc=$?
if [ "$rc" -eq 124 ] && grep -q 'xarch-os> ' tests/run_noinput.out; then
    pass "idle console + step limit"
else
    bad "idle console + step limit (exit $rc)"
fi

# --console：从 stdin 读取
printf 'ver\nhalt\n' | $FSIM --console tests/kernel.elf >tests/run_console.out 2>/dev/null
rc=$?
if [ "$rc" -eq 0 ] && grep -q 'xarch-os v0.7 (M-mode, U-mode demo)' tests/run_console.out &&
   grep -q '^\[os\] bye$' tests/run_console.out; then
    pass "interactive --console stdin"
else
    bad "interactive --console stdin (exit $rc)"
fi

$FSIM --max-steps=1000 tests/kernel.elf >/dev/null 2>&1
rc=$?
[ "$rc" -eq 124 ] && pass "step limit" || bad "step limit (exit $rc)"

# RVC：factor 前缀 + 16 位压缩指令（无宿主 syscall，直接访问 MMIO）
rm -f tests/rvc_kernel.elf
$CC -nostdlib -nostartfiles tests/rvc_kernel.s -o tests/rvc_kernel.elf 2>tests/rvc_build.err
if [ -f tests/rvc_kernel.elf ]; then
    $FSIM --stats tests/rvc_kernel.elf >tests/rvc.out 2>tests/rvc.err
    rc=$?
    out=$(cat tests/rvc.out)
    if [ "$rc" -eq 0 ] && [ "$out" = $'AB\n0' ] &&
       grep -q 'traps=0' tests/rvc.err &&
       grep -Eq 'rvc=[1-9][0-9]*' tests/rvc.err; then
        pass "RVC prefixed compressed instructions"
    else
        bad "RVC prefixed compressed instructions (exit $rc)"
        cat tests/rvc.out
        cat tests/rvc.err
    fi
else
    bad "build RVC test kernel"
    cat tests/rvc_build.err
fi

# RVC 无前缀模式（P1-RV）：2 字节压缩指令与 4 字节普通指令混排
rm -f tests/rvc_kernel_noprefix.elf
$CC -nostdlib -nostartfiles -mno-prefix tests/rvc_kernel.s \
    -o tests/rvc_kernel_noprefix.elf 2>tests/rvc_noprefix_build.err
if [ -f tests/rvc_kernel_noprefix.elf ]; then
    $FSIM --stats tests/rvc_kernel_noprefix.elf >tests/rvc_noprefix.out 2>tests/rvc_noprefix.err
    rc=$?
    out=$(cat tests/rvc_noprefix.out)
    if [ "$rc" -eq 0 ] && [ "$out" = $'AB\n0' ] &&
       grep -q 'traps=0' tests/rvc_noprefix.err &&
       grep -Eq 'rvc=[1-9][0-9]*' tests/rvc_noprefix.err; then
        pass "RVC no-prefix compressed instructions"
    else
        bad "RVC no-prefix compressed instructions (exit $rc)"
        cat tests/rvc_noprefix.out
        cat tests/rvc_noprefix.err
    fi
else
    bad "build no-prefix RVC test kernel"
    cat tests/rvc_noprefix_build.err
fi

# U 模式定时器抢占：两个不主动 yield 的任务由 timer interrupt 轮转
PRE_INPUT=$'preempt\nver\nhalt\n'
$FSIM --stats --oslog tests/preempt_os.log --input "$PRE_INPUT" tests/kernel.elf \
    >tests/preempt.out 2>tests/preempt.err
rc=$?
if [ "$rc" -eq 0 ] &&
   grep -q '^preemptA: start$' tests/preempt.out &&
   grep -q '^preemptB: start$' tests/preempt.out &&
   grep -q '^preemptA: done$' tests/preempt.out &&
   grep -q '^preemptB: done$' tests/preempt.out &&
   grep -q '^\[sched\] all preemptive tasks exited$' tests/preempt.out &&
   grep -q 'xarch-os v0.7 (M-mode, U-mode demo)' tests/preempt.out &&
   grep -q '^\[os\] bye$' tests/preempt.out &&
   grep -q '^\[SCHED\] preempt pid 3 -> 4' tests/preempt_os.log &&
   grep -q '^\[SCHED\] preempt pid 4 -> 3' tests/preempt_os.log &&
   grep -q '^\[SCHED\] all preemptive tasks exited$' tests/preempt_os.log &&
   grep -Eq 'traps=[1-9][0-9]*' tests/preempt.err; then
    pass "U-mode timer preemption"
else
    bad "U-mode timer preemption (exit $rc)"
    cat tests/preempt.out
    cat tests/preempt.err
    cat tests/preempt_os.log
fi

# CSR 立即数形式：csrrwi/csrrsi/csrrci
$CC -nostdlib -nostartfiles tests/csr_imm_kernel.s -o tests/csr_imm_kernel.elf \
    >tests/csr_imm_kernel.build.log 2>&1
brc=$?
$FSIM --stats tests/csr_imm_kernel.elf >tests/csr_imm_kernel.out 2>tests/csr_imm_kernel.err
rc=$?
if [ "$brc" -eq 0 ] && [ "$rc" -eq 0 ] &&
   grep -q '^C$' tests/csr_imm_kernel.out &&
   grep -q 'traps=0' tests/csr_imm_kernel.err &&
   ! grep -q '^N$' tests/csr_imm_kernel.out; then
    pass "CSR immediate forms"
else
    bad "CSR immediate forms (build=$brc run=$rc)"
    cat tests/csr_imm_kernel.build.log
    cat tests/csr_imm_kernel.out
    cat tests/csr_imm_kernel.err
fi

# A 扩展：amoadd/amoswap/lr/sc
$CC -nostdlib -nostartfiles tests/amo_kernel.s -o tests/amo_kernel.elf \
    >tests/amo_kernel.build.log 2>&1
brc=$?
$FSIM --stats tests/amo_kernel.elf >tests/amo_kernel.out 2>tests/amo_kernel.err
rc=$?
if [ "$brc" -eq 0 ] && [ "$rc" -eq 0 ] &&
   grep -q '^A$' tests/amo_kernel.out &&
   grep -q 'traps=0' tests/amo_kernel.err &&
   ! grep -q '^N$' tests/amo_kernel.out; then
    pass "atomic lr/sc/amo"
else
    bad "atomic lr/sc/amo (build=$brc run=$rc)"
    cat tests/amo_kernel.build.log
    cat tests/amo_kernel.out
    cat tests/amo_kernel.err
fi

# PMP：U 模式访问 MMIO 应被拒绝（cause=7），并返回控制台
PMP_INPUT=$'pmp\nver\nhalt\n'
$FSIM --stats --oslog tests/pmp_os.log --input "$PMP_INPUT" tests/kernel.elf \
    >tests/pmp.out 2>tests/pmp.err
rc=$?
if [ "$rc" -eq 0 ] &&
   grep -q '^pmp: trying U-mode MMIO...$' tests/pmp.out &&
   grep -q '\[pmp\] U-mode access denied: pid=5 cause=7 addr=0x10000000' tests/pmp.out &&
   grep -q '^\[pmp\] demo finished$' tests/pmp.out &&
   ! grep -q 'pmp: NOT trapped' tests/pmp.out &&
   grep -q 'xarch-os v0.7 (M-mode, U-mode demo)' tests/pmp.out &&
   grep -q '^\[os\] bye$' tests/pmp.out &&
   grep -q '^\[SCHED\] pid=5 access fault cause=7 addr=0x10000000$' tests/pmp_os.log &&
   grep -Eq 'traps=[1-9][0-9]*' tests/pmp.err; then
    pass "U-mode PMP isolation"
else
    bad "U-mode PMP isolation (exit $rc)"
    cat tests/pmp.out
    cat tests/pmp.err
    cat tests/pmp_os.log
fi

# --oslog 自动创建父目录（逐级 mkdir -p）
rm -rf tests/oslog-auto
$FSIM --oslog tests/oslog-auto/a/b/os.log --input $'ver\nhalt\n' tests/kernel.elf \
    >tests/oslog_auto.out 2>tests/oslog_auto.err
rc=$?
if [ "$rc" -eq 0 ] && [ -f tests/oslog-auto/a/b/os.log ] &&
   grep -q '^\[CMD\] ver$' tests/oslog-auto/a/b/os.log; then
    pass "oslog parent directory auto-create"
else
    bad "oslog parent directory auto-create (exit $rc)"
    cat tests/oslog_auto.out
    cat tests/oslog_auto.err
fi

# CLI：version/help/dump-regs/未知选项
$FSIM -v >tests/cli_version.out 2>&1
vrc=$?
$FSIM --help >tests/cli_help.out 2>&1
hrc=$?
$FSIM --dump-regs --input $'ver\nhalt\n' tests/kernel.elf \
    >tests/cli_dumpregs.out 2>tests/cli_dumpregs.err
drc=$?
$FSIM --bogus >tests/cli_bad.out 2>&1
urc=$?
if [ "$vrc" -eq 0 ] && [ "$hrc" -eq 0 ] && [ "$drc" -eq 0 ] &&
   [ "$urc" -eq 1 ] &&
   grep -q 'xarch-fsim (xarch-toolchain) 0.7.0 (full-system)' tests/cli_version.out &&
   grep -q 'usage: xarch-fsim' tests/cli_help.out &&
   grep -q '^x0  = 0x' tests/cli_dumpregs.err &&
   grep -q '^pc  = 0x' tests/cli_dumpregs.err &&
   grep -q 'unknown option: --bogus' tests/cli_bad.out; then
    pass "CLI version/help/dump-regs/errors"
else
    bad "CLI version/help/dump-regs/errors (v=$vrc h=$hrc d=$drc u=$urc)"
    cat tests/cli_version.out tests/cli_help.out tests/cli_bad.out
    head -5 tests/cli_dumpregs.err
fi

# 非法指令/RVC 应进入 guest trap，而不是终止模拟器
check_illegal() {
    name=$1
    tag=$2
    $CC -nostdlib -nostartfiles "tests/$name.s" -o "tests/$name.elf" \
        >"tests/$name.build.log" 2>&1 || return 1
    $FSIM --stats "tests/$name.elf" >"tests/$name.out" 2>"tests/$name.err" || return 1
    grep -q "^$tag$" "tests/$name.out" || return 1
    grep -q 'traps=1' "tests/$name.err" || return 1
    ! grep -q 'illegal insn' "tests/$name.err" || return 1
}
if check_illegal illegal_kernel I && check_illegal illegal_rvc_kernel R; then
    pass "illegal instruction/RVC traps"
else
    bad "illegal instruction/RVC traps"
    for n in illegal_kernel illegal_rvc_kernel; do
        echo "--- $n build"; cat "tests/$n.build.log" 2>/dev/null
        echo "--- $n stdout"; cat "tests/$n.out" 2>/dev/null
        echo "--- $n stderr"; cat "tests/$n.err" 2>/dev/null
    done
fi

# 非法数据地址应进入 guest trap：load=5, store=7
check_data_fault() {
    name=$1
    tag=$2
    cause=$3
    $CC -nostdlib -nostartfiles "tests/$name.s" -o "tests/$name.elf" \
        >"tests/$name.build.log" 2>&1 || return 1
    $FSIM --stats --dump-regs "tests/$name.elf" \
        >"tests/$name.out" 2>"tests/$name.err" || return 1
    grep -q "^$tag$" "tests/$name.out" || return 1
    grep -q 'traps=1' "tests/$name.err" || return 1
    grep -q "mcause=0x$cause" "tests/$name.err" || return 1
    grep -q 'mtval=0x40000000' "tests/$name.err" || return 1
    ! grep -q 'RAM access out of bounds' "tests/$name.err" || return 1
}
if check_data_fault fault_load_kernel L 5 &&
   check_data_fault fault_store_kernel S 7; then
    pass "data access faults trap (load/store)"
else
    bad "data access faults trap (load/store)"
    for n in fault_load_kernel fault_store_kernel; do
        echo "--- $n build"; cat "tests/$n.build.log" 2>/dev/null
        echo "--- $n stdout"; cat "tests/$n.out" 2>/dev/null
        echo "--- $n stderr"; cat "tests/$n.err" 2>/dev/null
    done
fi

echo
if [ "$fail" -eq 0 ]; then
    echo "ALL TESTS PASSED"
else
    echo "SOME TESTS FAILED"
fi
exit "$fail"
