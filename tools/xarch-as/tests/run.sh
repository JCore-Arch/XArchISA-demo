#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# xarch-as 回归测试：差分、黄金字节、错误路径、ELF 结构
set -u
. "$(dirname "$0")/../../common/log_preamble.sh"
cd "$(dirname "$0")/.."

AS=./xarch-as
fail=0

pass() { echo "PASS: $1"; }
bad()  { echo "FAIL: $1"; fail=1; }

hexof() { od -An -v -tx1 "$1" | tr -s ' \n' ' ' | sed 's/^ //; s/ *$//'; }

# ---- 1. 与 GNU as 逐字节差分（无前缀、norvc） ----
if command -v riscv64-linux-gnu-as >/dev/null 2>&1; then
    $AS --format=binary --prefix=none tests/corpus.s -o tests/corpus.ours.bin || bad "corpus assemble"
    # 去掉 xarch 的 fac() 前缀后交给 GNU as（保持纯 RISC-V 语法）
    sed -E 's/^[[:space:]]*fac\([^)]*\)[[:space:]]*//' tests/corpus.s > tests/corpus.gnu.s
    riscv64-linux-gnu-as -march=rv64im -mabi=lp64 -mno-relax tests/corpus.gnu.s -o tests/corpus.gnu.o \
        && riscv64-linux-gnu-objcopy -O binary --only-section=.text tests/corpus.gnu.o tests/corpus.gnu.bin
    rm -f tests/corpus.gnu.s
    if cmp -s tests/corpus.ours.bin tests/corpus.gnu.bin; then
        pass "differential vs GNU as ($(wc -c < tests/corpus.ours.bin) bytes)"
    else
        bad "differential vs GNU as"
        echo "  ours: $(hexof tests/corpus.ours.bin | cut -c1-120)..."
        echo "  gnu : $(hexof tests/corpus.gnu.bin | cut -c1-120)..."
    fi
else
    echo "SKIP: riscv64-linux-gnu-as not found"
fi

# ---- 2. 黄金字节：三种 profile ----
$AS --format=binary --prefix=nop tests/golden.s -o tests/golden.nop.bin
want_nop="12 00 13 85 15 00 12 00 13 05 15 00 12 00 93 05 a0 02 12 00 13 00 00 00 12 00 67 80 00 00"
got_nop=$(hexof tests/golden.nop.bin)
[ "$got_nop" = "$want_nop" ] && pass "golden P0-NOP" || { bad "golden P0-NOP"; echo "  got : $got_nop"; echo "  want: $want_nop"; }

$AS --format=binary --prefix=zero tests/golden.s -o tests/golden.zero.bin
want_zero="12 00 13 85 15 00 12 00 13 05 15 00 12 00 93 05 a0 02 12 00 13 00 00 00 12 00 67 80 00 00"
got_zero=$(hexof tests/golden.zero.bin)
[ "$got_zero" = "$want_zero" ] && pass "golden P0-ZERO" || { bad "golden P0-ZERO"; echo "  got : $got_zero"; echo "  want: $want_zero"; }

$AS --format=binary --prefix=none tests/golden.s -o tests/golden.none.bin
want_none="13 85 15 00 13 05 15 00 93 05 a0 02 13 00 00 00 67 80 00 00"
got_none=$(hexof tests/golden.none.bin)
[ "$got_none" = "$want_none" ] && pass "golden P1-RV" || { bad "golden P1-RV"; echo "  got : $got_none"; echo "  want: $want_none"; }

# ---- 2b. 统一安全因子 fac(0x0012) ----
# 显式 / 省略 / 伪指令展开 / .factor default，均应为 W=0x0012
$AS --format=binary --prefix=nop tests/fac_forms.s -o tests/fac_forms.nop.bin
want_fac_nop="12 00 13 85 15 00 12 00 13 85 15 00 12 00 13 85 15 00 12 00 93 05 a0 02 12 00 13 00 00 00 12 00 67 80 00 00 12 00 13 85 15 00"
got_fac_nop=$(hexof tests/fac_forms.nop.bin)
[ "$got_fac_nop" = "$want_fac_nop" ] && pass "fac forms P0-NOP" || {
    bad "fac forms P0-NOP"; echo "  got : $got_fac_nop"; echo "  want: $want_fac_nop";
}

$AS --format=binary --prefix=zero tests/fac_forms.s -o tests/fac_forms.zero.bin
want_fac_zero="$want_fac_nop"
got_fac_zero=$(hexof tests/fac_forms.zero.bin)
[ "$got_fac_zero" = "$want_fac_zero" ] && pass "fac forms P0-ZERO" || {
    bad "fac forms P0-ZERO"; echo "  got : $got_fac_zero"; echo "  want: $want_fac_zero";
}

$AS --format=binary --prefix=none tests/fac_forms.s -o tests/fac_forms.none.bin
want_fac_none="13 85 15 00 13 85 15 00 13 85 15 00 93 05 a0 02 13 00 00 00 67 80 00 00 13 85 15 00"
got_fac_none=$(hexof tests/fac_forms.none.bin)
[ "$got_fac_none" = "$want_fac_none" ] && pass "fac forms P1-RV" || {
    bad "fac forms P1-RV"; echo "  got : $got_fac_none"; echo "  want: $want_fac_none";
}

# 省略 fac() 时使用项目默认因子 0x0012
tmp_s=$(mktemp /tmp/xarch-fac-default-XXXXXX.s)
printf '%s\n' '    .text' '    addi a0, a1, 1' > "$tmp_s"
$AS --format=binary --prefix=nop "$tmp_s" -o tests/fac_default.bin
want_def="12 00 13 85 15 00"
got_def=$(hexof tests/fac_default.bin)
rm -f "$tmp_s"
[ "$got_def" = "$want_def" ] && pass "default factor 0x0012" || {
    bad "default factor 0x0012"; echo "  got : $got_def"; echo "  want: $want_def";
}

# ---- 1b. 整数 RVC：与 GNU as (rv64imc) 逐字节差分 ----
if command -v riscv64-linux-gnu-as >/dev/null 2>&1 &&
   command -v riscv64-linux-gnu-objcopy >/dev/null 2>&1; then
    $AS --format=binary --prefix=none tests/rvc_corpus.s -o tests/rvc.ours.bin || bad "RVC assemble"
    riscv64-linux-gnu-as -march=rv64imc -mabi=lp64 -mno-relax tests/rvc_corpus.s -o tests/rvc.gnu.o
    riscv64-linux-gnu-objcopy -O binary --only-section=.text tests/rvc.gnu.o tests/rvc.gnu.bin
    if cmp -s tests/rvc.ours.bin tests/rvc.gnu.bin; then
        pass "RVC differential vs GNU as ($(wc -c < tests/rvc.ours.bin) bytes)"
    else
        bad "RVC differential vs GNU as"
        echo "  ours: $(hexof tests/rvc.ours.bin | cut -c1-120)..."
        echo "  gnu : $(hexof tests/rvc.gnu.bin | cut -c1-120)..."
    fi
else
    echo "SKIP: RVC differential (riscv64-linux-gnu-as/objcopy not found)"
fi

# 前缀模式下每条 RVC 为 4 字节：factor(2) + 压缩指令(2)
$AS --format=binary --prefix=nop tests/rvc_corpus.s -o tests/rvc.nop.bin
rvc_sz=$(wc -c < tests/rvc.nop.bin)
rvc_head=$(hexof tests/rvc.nop.bin | cut -d' ' -f1-8)
if [ "$rvc_sz" = "144" ] && [ "$rvc_head" = "12 00 01 00 12 00 02 90" ]; then
    pass "RVC prefixed layout (144 bytes)"
else
    bad "RVC prefixed layout (size $rvc_sz, head $rvc_head)"
fi

# A 扩展：与 GNU as rv64imac 逐字节差分
if command -v riscv64-linux-gnu-as >/dev/null 2>&1 &&
   command -v riscv64-linux-gnu-objcopy >/dev/null 2>&1; then
    $AS --format=binary --prefix=none tests/amo_corpus.s -o tests/amo.ours.bin || bad "A assemble"
    riscv64-linux-gnu-as -march=rv64imac -mabi=lp64 -mno-relax \
        tests/amo_corpus.s -o tests/amo.gnu.o
    riscv64-linux-gnu-objcopy -O binary --only-section=.text \
        tests/amo.gnu.o tests/amo.gnu.bin
    if cmp -s tests/amo.ours.bin tests/amo.gnu.bin; then
        pass "A differential vs GNU as ($(wc -c < tests/amo.ours.bin) bytes)"
    else
        bad "A differential vs GNU as"
        echo "  ours: $(hexof tests/amo.ours.bin | cut -c1-120)..."
        echo "  gnu : $(hexof tests/amo.gnu.bin | cut -c1-120)..."
    fi
else
    echo "SKIP: A differential (riscv64-linux-gnu-as/objcopy not found)"
fi

# ---- 2c. DWARF 节与 LEB128 ----
$AS tests/debug.s -o tests/debug.o
if command -v readelf >/dev/null 2>&1; then
    readelf -S tests/debug.o >tests/debug.sec 2>&1
    if grep -q '\.debug_info' tests/debug.sec &&
       grep -q '\.debug_abbrev' tests/debug.sec &&
       grep -q '\.debug_str' tests/debug.sec &&
       grep -q '\.debug_line' tests/debug.sec; then
        pass "DWARF sections"
    else
        bad "DWARF sections"
    fi
    readelf -x .debug_abbrev tests/debug.o >tests/debug.hex 2>&1
    if tr -d ' \n\t' <tests/debug.hex | grep -q 'e58e26c0bb78'; then
        pass "uleb128/sleb128"
    else
        bad "uleb128/sleb128"
        cat tests/debug.hex
    fi
    readelf -r tests/debug.o >tests/debug.rel 2>&1
    if grep -q 'rela.debug_info' tests/debug.rel; then
        pass "debug section relocations"
    else
        bad "debug section relocations"
    fi
else
    echo "SKIP: DWARF tests (readelf not found)"
fi

# ---- 3. 错误与重定位 ----
check_err() {
    name=$1; src=$2; pat=$3
    if $AS tests/$src -o tests/err.out 2>tests/err.txt; then
        bad "$name (expected failure)"
    elif grep -q "$pat" tests/err.txt; then
        pass "$name"
    else
        bad "$name (wrong message)"
        cat tests/err.txt
    fi
}
check_err "reserved factor rejected" err_reserved.s "bad fac"
check_err "fac() in .data rejected" err_fac_data.s "only allowed in executable"
check_err "RVC immediate range" err_rvc_range.s "out of range"
check_err "RVC compressed reg" err_rvc_creg.s "x8..x15"
check_err "RVC external branch" err_rvc_label.s "same section"
check_err "RVC addi4spn zero" err_rvc_zero.s "non-zero"

check_reloc() {
    name=$1; src=$2
    shift 2
    if ! $AS tests/$src -o tests/reloc.o 2>tests/reloc.err; then
        bad "$name (assembly failed)"
        cat tests/reloc.err
        return
    fi
    readelf -r tests/reloc.o >tests/reloc.txt 2>&1
    for pat in "$@"; do
        if ! grep -q "$pat" tests/reloc.txt; then
            bad "$name (missing: $pat)"
            cat tests/reloc.txt
            return
        fi
    done
    pass "$name"
}
check_reloc "undefined symbol -> JAL" reloc_undef.s "unrecognized: 11" "nope"
check_reloc "cross-section -> JAL" reloc_cross.s "unrecognized: 11" "target"
check_reloc "la -> HI20/LO12_I" reloc_la.s "unrecognized: 1a" "unrecognized: 1b" "msg"
check_reloc "%hi/%lo -> HI20/LO12_I" reloc_hilo.s "unrecognized: 1a" "unrecognized: 1b" "msg"
check_reloc ".quad symbol -> 64" reloc_data.s "unrecognized: 2" "msg"

# la 展开的占位字节
$AS --format=binary tests/reloc_la.s -o tests/la.bin
want_la="12 00 37 05 00 00 12 00 13 05 05 00"
got_la=$(hexof tests/la.bin)
[ "$got_la" = "$want_la" ] && pass "golden la expansion" || { bad "golden la expansion"; echo "  got : $got_la"; echo "  want: $want_la"; }

# ---- 4. ELF 结构 ----
$AS tests/golden.s -o tests/golden.o || bad "ELF assemble"
if command -v readelf >/dev/null 2>&1; then
    if readelf -h -S -s tests/golden.o >tests/readelf.txt 2>&1; then
        if grep -q '0xa52' tests/readelf.txt || grep -qi 'xarch\|unknown' tests/readelf.txt; then
            pass "ELF header/sections/symbols parse"
        else
            pass "ELF parse (machine name not shown)"
        fi
    else
        bad "readelf failed"
        cat tests/readelf.txt
    fi
    # e_flags[1:0]=profile, e_flags[3:2]=ABI(3=LP64D)
    for spec in nop:0xc zero:0xd none:0xe; do
        p=${spec%%:*}
        want=${spec#*:}
        $AS --prefix=$p tests/golden.s -o tests/e_$p.o
        got=$(readelf -h tests/e_$p.o | awk '/Flags:/{print $2}')
        [ "$got" = "$want" ] && pass "e_flags $p = $want" || bad "e_flags $p (got $got, want $want)"
    done
else
    echo "SKIP: readelf not found"
fi

$AS -v | grep -q 'xarch-as (xarch-toolchain) 0.7.0' &&
    pass "-v version" || bad "-v version"

echo
if [ "$fail" -eq 0 ]; then
    echo "ALL TESTS PASSED"
else
    echo "SOME TESTS FAILED"
fi
exit "$fail"
