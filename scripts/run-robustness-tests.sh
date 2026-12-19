#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# ELF 输入健壮性测试：截断/损坏文件必须被拒绝，而不是越界读或崩溃。
# 适用于普通构建；若工具用 ASan/UBSan 构建，也会把 sanitizer 报告判为 FAIL。
set -u
set -o pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN="$ROOT/tools/bin"
CC="$BIN/xarch-gcc"
SIM="$BIN/xarch-sim"
OD="$BIN/xarch-objdump"
RD="$BIN/xarch-readelf"
FSIM="$BIN/xarch-fsim"
LD="$BIN/xarch-ld"
D="$ROOT/logs/robustness"

export ASAN_OPTIONS=detect_leaks=0
export UBSAN_OPTIONS=print_stacktrace=1

mkdir -p "$D"
LOG="$D/process.log"
: > "$LOG"

pass=0
fail=0

if [ ! -x "$CC" ] || [ ! -x "$SIM" ] || [ ! -x "$OD" ] || [ ! -x "$RD" ] || \
   [ ! -x "$FSIM" ] || [ ! -x "$LD" ]; then
    echo "tools not built; run make first" | tee -a "$LOG"
    exit 1
fi

pass_check() {
    echo "PASS: $1" | tee -a "$LOG"
    pass=$((pass + 1))
}

fail_check() {
    echo "FAIL: $1" | tee -a "$LOG"
    fail=$((fail + 1))
}

# 期望拒绝：退出码 1，且 stderr 不含 sanitizer 报告。
check_reject() {
    name=$1
    shift
    {
        echo "=== $name"
        echo "+ $*"
    } >> "$LOG"
    "$@" >"$D/$name.out" 2>"$D/$name.err"
    rc=$?
    if [ "$rc" -eq 1 ] && ! grep -qE "AddressSanitizer|runtime error|UndefinedBehaviorSanitizer" "$D/$name.err"; then
        pass_check "$name (rejected, rc=1)"
    else
        fail_check "$name (rc=$rc)"
        head -2 "$D/$name.err" | sed 's/^/  /' | tee -a "$LOG"
    fi
}

echo "== xarch ELF robustness ==" | tee -a "$LOG"
echo "date: $(date '+%Y-%m-%d %H:%M:%S')" | tee -a "$LOG"

# 构造合法样本
cat > "$D/hello.c" <<'EOF'
#include <stdio.h>
int main(void) { printf("hello\n"); return 0; }
EOF
"$CC" "$D/hello.c" -o "$D/hello.elf" >"$D/build.out" 2>"$D/build.err"
if [ "$?" -ne 0 ]; then
    echo "FAIL: cannot build hello.elf" | tee -a "$LOG"
    exit 1
fi
"$CC" -c "$D/hello.c" -o "$D/hello.o" >"$D/build-o.out" 2>"$D/build-o.err"

# 截断样本
for n in 64 200 1000 5000; do
    head -c "$n" "$D/hello.elf" > "$D/hello.$n.elf"
done
head -c 100 "$D/hello.o" > "$D/hello.100.o"

# 合法输入应继续正常工作（正对照）
out=$("$SIM" "$D/hello.elf" 2>"$D/valid-sim.err")
rc=$?
if [ "$rc" -eq 0 ] && [ "$out" = "hello" ]; then
    pass_check "valid ELF still runs"
else
    fail_check "valid ELF still runs (rc=$rc, out '$out')"
fi
if "$RD" -a "$D/hello.elf" >"$D/valid-readelf.out" 2>"$D/valid-readelf.err"; then
    pass_check "valid ELF readelf"
else
    fail_check "valid ELF readelf"
fi

# 截断 ELF：readelf / objdump / sim / fsim
check_reject readelf-trunc64 "$RD" -a "$D/hello.64.elf"
check_reject objdump-trunc64 "$OD" -d "$D/hello.64.elf"
check_reject sim-trunc64 "$SIM" "$D/hello.64.elf"
check_reject fsim-trunc1000 "$FSIM" "$D/hello.1000.elf"
check_reject readelf-trunc5000 "$RD" -a "$D/hello.5000.elf"
check_reject objdump-trunc5000 "$OD" -d "$D/hello.5000.elf"
check_reject sim-trunc5000 "$SIM" "$D/hello.5000.elf"

# 截断目标文件：链接器
check_reject ld-trunc-o "$LD" -e _start -o "$D/trunc-link.elf" "$D/hello.100.o"

# 随机垃圾输入
head -c 512 /dev/urandom > "$D/garbage.elf"
check_reject readelf-garbage "$RD" -a "$D/garbage.elf"
check_reject objdump-garbage "$OD" -d "$D/garbage.elf"
check_reject sim-garbage "$SIM" "$D/garbage.elf"

# 汇总
{
    echo "# ELF 输入健壮性测试报告"
    echo
    echo "生成时间: $(date '+%Y-%m-%d %H:%M:%S')"
    echo "工程根: $ROOT"
    echo
    if [ "$fail" -eq 0 ]; then
        echo "## 总体结果: PASS"
    else
        echo "## 总体结果: FAIL"
    fi
    echo "- PASS 检查: $pass"
    echo "- FAIL 检查: $fail"
    echo
    echo "## 覆盖项"
    echo "- 合法 ELF 正对照（sim/readelf）"
    echo "- 截断 ELF（64/1000/5000 字节）：readelf/objdump/sim/fsim"
    echo "- 截断目标文件（100 字节）：xarch-ld"
    echo "- 随机垃圾（512 字节）：readelf/objdump/sim"
    echo
    echo "## 说明"
    echo "所有拒绝用例要求退出码为 1，且 stderr 不含 AddressSanitizer/UBSan 报告。"
    echo
    echo "## 产物"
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
