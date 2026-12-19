#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# xarch-sim 回归测试
set -u
. "$(dirname "$0")/../../common/log_preamble.sh"
cd "$(dirname "$0")/.."

AS=../xarch-as/xarch-as
LD=../xarch-ld/xarch-ld
SIM=./xarch-sim
GCC=../xarch-gcc/xarch-gcc
RD=../xarch-readelf/xarch-readelf
fail=0

pass() { echo "PASS: $1"; }
bad()  { echo "FAIL: $1"; fail=1; }

make -C ../xarch-as >/dev/null 2>&1 || { echo "build xarch-as failed"; exit 1; }
make -C ../xarch-ld >/dev/null 2>&1 || { echo "build xarch-ld failed"; exit 1; }
make -C ../xarch-readelf >/dev/null 2>&1 || { echo "build xarch-readelf failed"; exit 1; }
make -C ../xarch-cc1 >/dev/null 2>&1 || { echo "build xarch-cc1 failed"; exit 1; }
make -C ../xarch-gcc all >/dev/null 2>&1 || { echo "build xarch-gcc failed"; exit 1; }
make >/dev/null 2>&1 || { echo "build xarch-sim failed"; exit 1; }

run_exit() {
    name=$1
    src=$2
    want=$3
    $AS tests/$src -o tests/$src.o || { bad "$name (as)"; return; }
    $LD -o tests/$src.exe -e _start tests/$src.o || { bad "$name (ld)"; return; }
    $SIM tests/$src.exe
    got=$?
    [ "$got" = "$want" ] && pass "$name (exit $got)" || bad "$name (exit $got, want $want)"
}

run_exit "exit syscall" exit7.s 7
run_exit "alu add" alu.s 168
run_exit "load/store" mem.s 43
run_exit "mul" mul.s 42

# write syscall
$AS tests/write.s -o tests/write.o
$LD -o tests/write.exe -e _start tests/write.o
out=$($SIM tests/write.exe)
[ "$out" = "hello" ] && pass "write syscall" || { bad "write syscall"; echo "  got: $out"; }

# PCREL_HI20 + PCREL_LO12_I
$AS tests/pcrel.s -o tests/pcrel.o
$LD -o tests/pcrel.exe -e _start tests/pcrel.o
out=$($SIM tests/pcrel.exe)
[ "$out" = "hello" ] && pass "PCREL relocations" || { bad "PCREL relocations"; echo "  got: $out"; }

# --trace
$SIM --trace tests/exit7.s.exe 2>tests/trace.txt
grep -q 'insn=0x' tests/trace.txt && pass "--trace" || bad "--trace"

# -- 之后的参数交给 guest，避免 -v/-h 被模拟器截获
$SIM -- tests/exit7.s.exe -v >/dev/null 2>tests/dashdash.err
got=$?
[ "$got" = "7" ] && pass "-- guest argument separator" ||
    bad "-- guest argument separator (exit $got)"

# P1-RV 无前缀
$AS --prefix=none tests/alu.s -o tests/alu_rv.o
$LD --emulate-riscv -o tests/alu_rv.exe -e _start tests/alu_rv.o
$SIM tests/alu_rv.exe
got=$?
[ "$got" = "168" ] && pass "P1-RV no-prefix" || bad "P1-RV no-prefix (exit $got)"

# RV64C 压缩指令：P1-RV 无前缀
$AS --prefix=none tests/rvc.s -o tests/rvc.o
$LD --emulate-riscv -o tests/rvc.exe -e _start tests/rvc.o
$SIM tests/rvc.exe
got=$?
[ "$got" = "7" ] && pass "RVC no-prefix" || bad "RVC no-prefix (exit $got)"

# RV64C 与 xarch 前缀混排
$AS --prefix=nop tests/rvc_pref.s -o tests/rvc_pref.o
$LD -o tests/rvc_pref.exe -e _start tests/rvc_pref.o
$SIM tests/rvc_pref.exe
got=$?
[ "$got" = "7" ] && pass "RVC with xarch prefix" || bad "RVC with xarch prefix (exit $got)"

# RV64C CA/CB 目标寄存器位于 bits 9:7（c.add/c.sub/c.srli/c.andi）
run_exit "RVC CA/CB register fields" rvc_alu.s 9
run_exit "CSR immediate forms" csr_imm.s 6
run_exit "atomic lr/sc/amo" amo.s 10

# RV64C 控制流：c.li / c.addi / c.bnez 循环
$AS --prefix=none tests/rvc_flow.s -o tests/rvc_flow.o
$LD --emulate-riscv -o tests/rvc_flow.exe -e _start tests/rvc_flow.o
$SIM --stats tests/rvc_flow.exe 2>tests/rvc_flow_stats.txt
got=$?
if [ "$got" = "7" ] &&
   grep -q 'stats: insns=14 rvc=12 syscalls=1' tests/rvc_flow_stats.txt; then
    pass "RVC control flow"
else
    bad "RVC control flow (exit $got)"
    cat tests/rvc_flow_stats.txt
fi

# --stats / --dump-regs
$SIM --stats --dump-regs tests/rvc_pref.exe 2>tests/rvc_stats.txt
if grep -q 'stats: insns=3 rvc=1 syscalls=1' tests/rvc_stats.txt &&
   grep -q '^x10 = 0x0000000000000007' tests/rvc_stats.txt; then
    pass "--stats/--dump-regs"
else
    bad "--stats/--dump-regs"
    cat tests/rvc_stats.txt
fi

# 非法 RVC：应带 PC/指令字诊断并以 1 退出
$AS --prefix=none tests/rvc_bad.s -o tests/rvc_bad.o
$LD --emulate-riscv -o tests/rvc_bad.exe -e _start tests/rvc_bad.o
$SIM tests/rvc_bad.exe 2>tests/rvc_bad.err
got=$?
if [ "$got" = "1" ] &&
   grep -q 'illegal RVC' tests/rvc_bad.err &&
   grep -q 'insn=0x0000 (RVC)' tests/rvc_bad.err; then
    pass "illegal RVC diagnostics"
else
    bad "illegal RVC diagnostics (exit $got)"
    cat tests/rvc_bad.err
fi

$SIM -v | grep -q 'xarch-sim (xarch-toolchain) 0.7.0' &&
    pass "-v version" || bad "-v version"

# 动态库：-shared 生成 ET_DYN 容器，dlopen/dlsym 加载并重定位
$GCC -shared tests/dl_plugin.c -o tests/libdlplugin.so ||
    bad "shared library build"
if $RD -h tests/libdlplugin.so 2>/dev/null | grep -q 'DYN' &&
   $RD -S tests/libdlplugin.so 2>/dev/null | grep -q '\.dynsym' &&
   $RD -d tests/libdlplugin.so 2>/dev/null | grep -q 'SONAME'; then
    pass "standard shared ELF"
else
    bad "standard shared ELF"
fi
$GCC tests/dl_host.c -o tests/dl_host.exe || bad "dlopen host build"
out=$($SIM tests/dl_host.exe)
got=$?
if [ "$got" -eq 0 ] &&
   echo "$out" | grep -q 'plugin_value=5 add(2,3)=10 report=7'; then
    pass "dlopen/dlsym"
else
    bad "dlopen/dlsym (exit $got)"
    echo "$out"
fi

# 链接期动态依赖：DT_NEEDED 由模拟器自动加载
$GCC tests/dl_direct.c tests/libdlplugin.so -o tests/dl_direct.exe
out=$($SIM tests/dl_direct.exe)
got=$?
if [ "$got" -eq 0 ] &&
   echo "$out" | grep -q 'direct: plugin_value=5 add(2,3)=10'; then
    pass "DT_NEEDED autoload"
else
    bad "DT_NEEDED autoload (exit $got)"
    echo "$out"
fi

# 非法模块：dlopen 应失败但不终止模拟器
printf 'this is not an ELF module\n' > tests/not_a_module.so
$GCC tests/dl_host_bad.c -o tests/dl_host_bad.exe
out=$($SIM tests/dl_host_bad.exe)
got=$?
if [ "$got" -eq 0 ] && echo "$out" | grep -q 'dlopen failed as expected'; then
    pass "dlopen invalid module"
else
    bad "dlopen invalid module (exit $got)"
    echo "$out"
fi

# 不存在的模块：dlopen 返回 0
$GCC tests/dl_host_missing.c -o tests/dl_host_missing.exe
out=$($SIM tests/dl_host_missing.exe)
got=$?
if [ "$got" -eq 0 ] && echo "$out" | grep -q 'missing module handled'; then
    pass "dlopen missing module"
else
    bad "dlopen missing module (exit $got)"
    echo "$out"
fi

echo
if [ "$fail" -eq 0 ]; then
    echo "ALL TESTS PASSED"
else
    echo "SOME TESTS FAILED"
fi
exit "$fail"
