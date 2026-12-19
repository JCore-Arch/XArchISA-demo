#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# xarch-gcc 回归测试
set -u
. "$(dirname "$0")/../../common/log_preamble.sh"
cd "$(dirname "$0")/.."

CC=./xarch-gcc
SIM=../xarch-sim/xarch-sim
AS=../xarch-as/xarch-as
LD=../xarch-ld/xarch-ld
CC1=../xarch-cc1/xarch-cc1
RD=../xarch-readelf/xarch-readelf
OD=../xarch-objdump/xarch-objdump
AR=../xarch-ar/xarch-ar
fail=0

pass() { echo "PASS: $1"; }
bad()  { echo "FAIL: $1"; fail=1; }

make -C ../xarch-as >/dev/null 2>&1 || { echo "build xarch-as failed"; exit 1; }
make -C ../xarch-ar >/dev/null 2>&1 || { echo "build xarch-ar failed"; exit 1; }
make -C ../xarch-ld >/dev/null 2>&1 || { echo "build xarch-ld failed"; exit 1; }
make -C ../xarch-sim >/dev/null 2>&1 || { echo "build xarch-sim failed"; exit 1; }
make -C ../xarch-cc1 >/dev/null 2>&1 || { echo "build xarch-cc1 failed"; exit 1; }
make -C ../xarch-readelf >/dev/null 2>&1 || { echo "build xarch-readelf failed"; exit 1; }
make -C ../xarch-objdump >/dev/null 2>&1 || { echo "build xarch-objdump failed"; exit 1; }
make >/dev/null 2>&1 || { echo "build xarch-gcc failed"; exit 1; }

# 1. -S
$CC -S tests/t_return.c -o tests/t_return.s
grep -q 'fac(0x0012) li a0, 42' tests/t_return.s && pass "-S return 42 (fac 0x0012)" || bad "-S return 42 (fac 0x0012)"

# 2. 常量折叠
$CC -S tests/t_arith.c -o tests/t_arith.s
grep -q 'li a0, 7' tests/t_arith.s && pass "constant folding" || bad "constant folding"

# 3. 函数调用
$CC -S tests/t_func.c -o tests/t_func.s
if grep -q 'call add' tests/t_func.s && grep -q 'add a0, a1, a0' tests/t_func.s; then
    pass "function call"
else
    bad "function call"
fi

# 4. 预处理
$CC -E tests/t_pp.c >tests/t_pp.i
grep -q 'return 7' tests/t_pp.i && pass "preprocessor" || bad "preprocessor"

# 5. -c
$CC -c tests/t_return.c -o tests/t_return.o
readelf -h tests/t_return.o | grep -q 'REL' && pass "-c object" || bad "-c object"

# 6. 链接
$CC tests/t_globals.c -o tests/t_globals.exe
readelf -h tests/t_globals.exe | grep -q 'EXEC' && pass "link executable" || bad "link executable"
readelf -s tests/t_globals.exe >tests/syms.txt
grep -q ' main' tests/syms.txt && grep -q ' g$' tests/syms.txt && grep -q ' msg$' tests/syms.txt &&
    pass "symbols" || bad "symbols"

# 6b. 符号类型与大小（.type/.size -> st_info/st_size）
if awk '$4 == "FUNC" && $8 == "main" && $3 + 0 > 0 { f = 1 }
       $4 == "OBJECT" && ($8 == "g" || $8 == "msg") && $3 + 0 > 0 { o++ }
       END { exit !(f && o >= 2) }' tests/syms.txt; then
    pass "symbol type and size"
else
    bad "symbol type and size"
    cat tests/syms.txt
fi

# 7. -mfactor
$CC -S -mfactor=0x12 tests/t_return.c -o tests/t_factor.s
grep -q 'fac(0x12) addi sp, sp, -16' tests/t_factor.s && pass "-mfactor" || bad "-mfactor"
$CC -c -mfactor=0x12 tests/t_return.c -o tests/t_factor.o
readelf -h tests/t_factor.o | grep -q 'Flags:.*0xc' && pass "-mfactor assemble" || bad "-mfactor assemble"
$CC -S -mfactor=none tests/t_return.c -o tests/t_factor_none.s
if ! grep -q '\.factor' tests/t_factor_none.s &&
   grep -q 'fac(0) addi sp, sp, -16' tests/t_factor_none.s; then
    pass "-mfactor=none"
else
    bad "-mfactor=none"
fi

# 8. 错误路径
if $CC -S tests/t_bad.c -o tests/t_bad.s 2>tests/bad.err; then
    bad "unsupported bit-field (expected failure)"
elif grep -q 'bit-fields' tests/bad.err || grep -q 'not supported' tests/bad.err; then
    pass "unsupported bit-field rejected"
else
    bad "unsupported bit-field (wrong message)"
    cat tests/bad.err
fi

# 9. 复杂程序：指针/数组/while/do/递归/sizeof/无符号/char/short
$CC -c tests/t_complex.c -o tests/t_complex.o
readelf -s tests/t_complex.o >tests/t_complex.syms
if grep -q ' main$' tests/t_complex.syms && grep -q ' fib$' tests/t_complex.syms &&
   grep -q ' u$' tests/t_complex.syms && grep -q ' c$' tests/t_complex.syms &&
   grep -q ' s$' tests/t_complex.syms; then
    pass "complex program symbols"
else
    bad "complex program symbols"
fi
readelf -x .data tests/t_complex.o >tests/t_complex.data
grep -q 'feffff00' tests/t_complex.data && grep -q '286bee' tests/t_complex.data &&
    pass "short/char/unsigned layout" || bad "short/char/unsigned layout"
$CC tests/t_complex.c -o tests/t_complex.exe
readelf -h tests/t_complex.exe | grep -q 'EXEC' && pass "complex link" || bad "complex link"

# 10. -E -o
$CC -E -o tests/t_pp2.i tests/t_pp.c
grep -q 'return 7' tests/t_pp2.i && pass "-E -o" || bad "-E -o"

# 11. 查询
$CC --version | grep -q 'xarch-gcc' && pass "--version" || bad "--version"
$CC -dumpmachine | grep -q 'xarch-linux-gnu' && pass "-dumpmachine" || bad "-dumpmachine"

# 11b. gcc -v：配置横幅 + 实际子命令
$CC -v >tests/v.out 2>tests/v.err
rc=$?
if [ "$rc" -eq 0 ] &&
   grep -q 'Using built-in specs' tests/v.err &&
   grep -q 'Target: xarch-linux-gnu' tests/v.err &&
   grep -q 'Configured with:' tests/v.err &&
   grep -q 'gcc version 0.7.0' tests/v.err &&
   grep -q 'COLLECT_GCC_OPTIONS=-v' tests/v.err; then
    pass "-v configuration banner"
else
    bad "-v configuration banner (exit $rc)"
    cat tests/v.err
fi

rm -f /tmp/xarch_v.log
$CC -v --log /tmp/xarch_v.log -c tests/t_return.c -o tests/t_v.o 2>tests/v_build.err
if [ -f tests/t_v.o ] &&
   grep -q 'xarch-cc1' tests/v_build.err &&
   grep -q 'xarch-as' tests/v_build.err &&
   grep -q 'gcc: version=0.7.0' /tmp/xarch_v.log; then
    pass "-v prints subcommands"
else
    bad "-v prints subcommands"
    cat tests/v_build.err
fi

$CC -### -c tests/t_return.c 2>tests/v_dry.err
if grep -q 'xarch-cc1' tests/v_dry.err &&
   ! grep -q 'Using built-in specs' tests/v_dry.err; then
    pass "-### has no -v banner"
else
    bad "-### has no -v banner"
fi

# 12. 局部 char 数组初始化
$CC -S tests/t_char_array.c -o tests/t_char_array.s
grep -q 'addi a0, s0, -8' tests/t_char_array.s &&
    grep -q 'sb t0, 0(t1)' tests/t_char_array.s &&
    pass "local char array init" || bad "local char array init"

# 13. 递归调用
$CC -S tests/t_complex.c -o tests/t_complex.s
grep -q 'call fib' tests/t_complex.s && pass "recursive call" || bad "recursive call"

# 14. P1-RV（无前缀）+ 标准 RISC-V 模拟 profile
$CC -mno-prefix --emulate-riscv tests/t_return.c -o tests/t_return_rv.exe
readelf -h tests/t_return_rv.exe | grep -q 'Machine:.*RISC-V' &&
    pass "P1-RV compiler path" || bad "P1-RV compiler path"

# 15. 端到端执行（xarch-sim）
run_exit() {
    name=$1
    src=$2
    want=$3
    $CC tests/$src -o tests/${src%.c}.exe || { bad "$name (compile)"; return; }
    $SIM tests/${src%.c}.exe
    got=$?
    [ "$got" = "$want" ] && pass "$name (exit $got)" || bad "$name (exit $got, want $want)"
}
run_exit "exit code" t_exit7.c 7
run_exit "fib(10)" t_fib.c 55
run_exit "loop sum" t_sum.c 55
run_exit "while/break/continue" t_loop.c 12
run_exit "complex program" t_complex.c 6
run_exit "struct/union/enum" t_struct.c 12
run_exit "nested struct" t_nested.c 64
run_exit "libc malloc/string" t_libc.c 5
run_exit "memcpy/memset" t_mem.c 0
run_exit "64-bit li constants" t_long64.c 0
run_exit "backslash line continuation macros" t_line_cont.c 0
run_exit "signed char / int8_t semantics" t_schar.c 0
run_exit "skipped #if 0 unknown directives" t_skip_hash.c 0

# 源文件最后一行没有换行符（x00/x02/x06 的真实情况）
printf 'int main(void){return 0;}' > tests/t_no_newline.c
run_exit "source without trailing newline" t_no_newline.c 0

$CC tests/t_hello.c -o tests/t_hello.exe
out=$($SIM tests/t_hello.exe)
[ "$out" = "Hello, xarch!" ] && pass "hello output" || { bad "hello output"; echo "  got: $out"; }

# -g: DWARF 调试信息
$CC -g tests/t_hello.c -o tests/t_hello_g.exe
out=$($SIM tests/t_hello_g.exe)
$RD --debug-dump=info tests/t_hello_g.exe >tests/t_hello_g.info 2>&1
$RD --debug-dump=line tests/t_hello_g.exe >tests/t_hello_g.line 2>&1
$OD -g tests/t_hello_g.exe >tests/t_hello_g.od 2>&1
if [ "$out" = "Hello, xarch!" ] &&
   grep -q 'DW_TAG_compile_unit' tests/t_hello_g.info &&
   grep -q 'DW_TAG_subprogram' tests/t_hello_g.info &&
   grep -q 't_hello.c' tests/t_hello_g.info &&
   grep -q 'main' tests/t_hello_g.info &&
   grep -q 't_hello.c' tests/t_hello_g.line &&
   grep -q 'Version:       5' tests/t_hello_g.info &&
   grep -q 't_hello.c' tests/t_hello_g.od; then
    pass "-g DWARF v5 (info/line/objdump)"
else
    bad "-g DWARF v5 (info/line/objdump)"
    cat tests/t_hello_g.info
fi

$CC -g tests/t_complex.c -o tests/t_complex_g.exe
$RD --debug-dump=info tests/t_complex_g.exe >tests/t_complex_g.info 2>&1
$RD --debug-dump=line tests/t_complex_g.exe >tests/t_complex_g.line 2>&1
if grep -q 'DW_TAG_subprogram' tests/t_complex_g.info &&
   grep -q 'DW_TAG_variable' tests/t_complex_g.info &&
   grep -q 'DW_TAG_formal_parameter' tests/t_complex_g.info &&
   grep -q 'DW_TAG_base_type' tests/t_complex_g.info &&
   grep -q 'DW_TAG_pointer_type' tests/t_complex_g.info &&
   grep -q 'DW_AT_location' tests/t_complex_g.info; then
    pass "-g DWARF v5 variables/types"
else
    bad "-g DWARF v5 variables/types"
    cat tests/t_complex_g.info
fi

# -g 语句级 line 表 + objdump -d -S 源码交错
$OD -d -S tests/t_complex_g.exe >tests/t_complex_S.txt 2>&1
if grep -qE ' +14 +tests/t_complex\.c' tests/t_complex_g.line &&
   grep -qE ' +22 +tests/t_complex\.c' tests/t_complex_g.line &&
   grep -q 'tests/t_complex.c:14' tests/t_complex_S.txt &&
   grep -q 'p = a;' tests/t_complex_S.txt &&
   grep -q 'tests/t_complex.c:22' tests/t_complex_S.txt; then
    pass "-g statement line table + objdump -d -S"
else
    bad "-g statement line table + objdump -d -S"
    head -30 tests/t_complex_g.line
fi

$CC -g tests/t_cu1.c tests/t_cu2.c -o tests/t_cu.exe
$SIM tests/t_cu.exe
rc=$?
$RD --debug-dump=info tests/t_cu.exe >tests/t_cu.info 2>&1
if [ "$rc" -eq 5 ] &&
   [ "$(grep -c 'Compilation Unit @' tests/t_cu.info)" -eq 2 ] &&
   grep -q 't_cu1.c' tests/t_cu.info &&
   grep -q 't_cu2.c' tests/t_cu.info &&
   grep -q 'DW_TAG_subprogram' tests/t_cu.info; then
    pass "-g multi-CU merge"
else
    bad "-g multi-CU merge (exit=$rc)"
    cat tests/t_cu.info
fi

$CC tests/t_puts.c -o tests/t_puts.exe
out=$($SIM tests/t_puts.exe)
[ "$out" = "hi" ] && pass "puts output" || { bad "puts output"; echo "  got: $out"; }

$CC tests/t_data.c -o tests/t_data.exe
out=$($SIM tests/t_data.exe)
[ "$out" = "data ok" ] && pass "global data output" || { bad "global data output"; echo "  got: $out"; }

$CC tests/t_struct.c -o tests/t_struct.exe
out=$($SIM tests/t_struct.exe)
[ "$out" = "ok" ] && pass "struct output" || { bad "struct output"; echo "  got: $out"; }

$CC tests/t_libc.c -o tests/t_libc.exe
out=$($SIM tests/t_libc.exe)
[ "$out" = "hello" ] && pass "libc puts output" || { bad "libc puts output"; echo "  got: $out"; }

# 扩展 runtime：string/stdlib/ctype/errno/snprintf/FILE I/O
$CC tests/t_libc2.c -o tests/t_libc2.exe
out=$($SIM tests/t_libc2.exe)
rc=$?
[ "$rc" -eq 0 ] && [ "$out" = "runtime ok" ] &&
    pass "extended runtime (libc2)" || {
    bad "extended runtime (libc2) exit=$rc"; echo "  got: $out";
}

$CC tests/t_mem.c -o tests/t_mem.exe
out=$($SIM tests/t_mem.exe)
[ "$out" = "AAAAAAAA" ] && pass "memcpy output" || { bad "memcpy output"; echo "  got: $out"; }

# 变长参数 + __func__ + 函数式宏 + printf
$CC tests/t_varargs.c -o tests/t_varargs.exe
out=$($SIM tests/t_varargs.exe)
[ "$out" = "main 7 7" ] && pass "varargs/__func__/printf" || {
    bad "varargs/__func__/printf"; echo "  got: $out";
}

# 真实样例：test-elf/myrelf.x.03.c（main 使用 argv/envp）
$CC ../../test-elf/myrelf.x.03.c -o tests/t_myrelf03.exe
out=$($SIM tests/t_myrelf03.exe aaaaaa bbbbbb ccccccc dddddd eeeeee)
rc=$?
if [ "$rc" -eq 0 ] &&
   echo "$out" | grep -q 'the app starting' &&
   echo "$out" | grep -q 'parse_args(6,' &&
   echo "$out" | grep -q 'argv\[05\].*eeeeee' &&
   echo "$out" | grep -q 'ver=x.03'; then
    pass "myrelf.x.03 compile/run (argc/argv/envp)"
else
    bad "myrelf.x.03 compile/run (argc/argv/envp) exit=$rc"
    echo "$out"
fi

# 大型真实样例：myrelf.x.17.c -> 汇编
$CC -S ../../test-elf/myrelf.x.17.c -o tests/t_x17.s --log tests/t_x17.log
if [ -s tests/t_x17.s ] &&
   grep -q 'fac(0x0012)' tests/t_x17.s &&
   grep -q '\.init_array' tests/t_x17.s &&
   grep -q '\.quad parse_sect_interp' tests/t_x17.s &&
   grep -q 'jalr ra, 0(t6)' tests/t_x17.s; then
    pass "real file x.17 -> assembly"
else
    bad "real file x.17 -> assembly"
fi

# CRT 对象集：Scrt1.o crti.o crtbeginS.o myapp.o crtendS.o crtn.o
$CC -c tests/crt_main.c -o tests/crt_main.o
$AS tests/crt_ctor.s -o tests/crt_ctor.o
$CC1 -I include runtime/libc.c -o tests/libc_crt.s
$AS runtime/libminic.s -o tests/libminic_crt.o
$AS tests/libc_crt.s -o tests/libc_crt.o
$LD --base 0x10000 -e _start -o tests/crt_set.exe \
    crt/Scrt1.o crt/crti.o crt/crtbeginS.o \
    tests/crt_main.o tests/crt_ctor.o \
    crt/crtendS.o crt/crtn.o \
    tests/libminic_crt.o tests/libc_crt.o
out=$($SIM tests/crt_set.exe)
[ "$out" = "IF" ] && pass "CRT six-object link + init/fini arrays" || {
    bad "CRT six-object link + init/fini arrays"; echo "  got: $out";
}

# 驱动默认链接应使用同一套 CRT
$CC tests/crt_main.c tests/crt_ctor.s -o tests/crt_driver.exe 2>/dev/null
if [ -f tests/crt_driver.exe ]; then
    out=$($SIM tests/crt_driver.exe)
    [ "$out" = "IF" ] && pass "driver uses CRT objects" || {
        bad "driver uses CRT objects"; echo "  got: $out";
    }
else
    echo "SKIP: driver with .s input"
fi

# 构造函数可能破坏调用者保存寄存器（t0-t6），CRT init/fini 循环必须仍正确
cat > tests/t_ctor_clobber.c <<'EOF'
static int helper(int a) { volatile int x = a; return x + 3; }
int g;
__attribute__((constructor)) static void c1(void) { g += helper(1); }
__attribute__((constructor)) static void c2(void) { g += helper(2); }
__attribute__((destructor)) static void d1(void) { g += 100; }
int main(void) { return g; }
EOF
$CC tests/t_ctor_clobber.c -o tests/t_ctor_clobber.exe
$SIM tests/t_ctor_clobber.exe
rc=$?
[ "$rc" -eq 9 ] && pass "constructors may clobber t regs" ||
    bad "constructors may clobber t regs (exit $rc)"

# __libc_start_main：argc/argv/envp、构造函数、析构函数、退出码
cat > tests/t_startmain.c <<'EOF'
#include <string.h>
#include <unistd.h>
static int ctor_ran;
__attribute__((constructor)) static void c(void) { ctor_ran = 1; }
__attribute__((destructor)) static void d(void) { write(1, "D", 1); }
int main(int argc, char **argv, char **envp)
{
    if (argc < 1) return 1;
    if (argv == 0 || argv[0] == 0) return 2;
    if (envp == 0 || envp[0] == 0) return 3;
    if (strncmp(envp[0], "XARCH_SIM=", 10) != 0) return 4;
    if (!ctor_ran) return 5;
    return 7;
}
EOF
$CC tests/t_startmain.c -o tests/t_startmain.exe
out=$($SIM tests/t_startmain.exe)
rc=$?
if [ "$rc" -eq 7 ] && [ "$out" = "D" ]; then
    pass "__libc_start_main argc/argv/envp/ctor/dtor"
else
    bad "__libc_start_main (exit $rc, out '$out')"
fi

# atexit 与 exit()：用户处理器按 LIFO 执行，随后执行 .fini_array 析构函数
cat > tests/t_atexit.c <<'EOF'
#include <stdlib.h>
#include <unistd.h>
static void a(void) { write(1, "A", 1); }
static void b(void) { write(1, "B", 1); }
__attribute__((destructor)) static void d(void) { write(1, "D", 1); }
int main(void)
{
    atexit(a);
    atexit(b);
    exit(5);
    return 0;
}
EOF
$CC tests/t_atexit.c -o tests/t_atexit.exe
out=$($SIM tests/t_atexit.exe)
rc=$?
if [ "$rc" -eq 5 ] && [ "$out" = "BAD" ]; then
    pass "atexit LIFO + exit() runs destructors"
else
    bad "atexit/exit (exit $rc, out '$out')"
fi

# stat(): 运行时填充 st_size/st_mode
cat > tests/t_stat.c <<'EOF'
#include <sys/stat.h>
int main(int argc, char **argv)
{
    struct stat st;
    if (argc < 1) return 1;
    if (stat(argv[0], &st) != 0) return 2;
    if (st.st_size <= 0) return 3;
    if (!S_ISREG(st.st_mode)) return 4;
    return 0;
}
EOF
$CC tests/t_stat.c -o tests/t_stat.exe
$SIM tests/t_stat.exe
rc=$?
[ "$rc" -eq 0 ] && pass "stat() st_size/st_mode" || bad "stat() st_size/st_mode (exit $rc)"

# 代码生成修复回归：指针缩放 / 无符号复合运算 / 逗号副作用 / 大栈帧
cat > tests/t_ptr_comma.c <<'EOF'
static int g(void)
{
    int a[2];
    int *p;
    a[0] = 11;
    a[1] = 22;
    p = a;
    p++;
    if ((int)*p != 22) return 1;
    p--;
    if ((int)*p != 11) return 2;
    p += 1;
    if ((int)*p != 22) return 3;
    p -= 1;
    if ((int)*p != 11) return 4;
    return 0;
}
int main(void)
{
    unsigned long x;
    int i;
    int j;
    if (g() != 0) return 10;
    x = 0x8000000000000000UL;
    x >>= 1;
    if (x != 0x4000000000000000UL) return 11;
    x = 0x8000000000000000UL;
    x /= 2;
    if (x != 0x4000000000000000UL) return 12;
    i = 0;
    j = (i++, 1);
    if (j != 1 || i != 1) return 13;
    return 0;
}
EOF
$CC tests/t_ptr_comma.c -o tests/t_ptr_comma.exe
$SIM tests/t_ptr_comma.exe
rc=$?
[ "$rc" -eq 0 ] && pass "pointer/comma/unsigned compound codegen" ||
    bad "pointer/comma/unsigned compound codegen (exit $rc)"

cat > tests/t_bigframe.c <<'EOF'
int main(void)
{
    char big[4096];
    big[0] = 1;
    big[2047] = 2;
    big[4095] = 3;
    return (big[0] + big[2047] + big[4095] == 6) ? 0 : 1;
}
EOF
$CC tests/t_bigframe.c -o tests/t_bigframe.exe
$SIM tests/t_bigframe.exe
rc=$?
[ "$rc" -eq 0 ] && pass "large stack frame (>2047) immediates" ||
    bad "large stack frame (>2047) immediates (exit $rc)"

# 调用点必须 16 字节对齐（含奇数实参、>8 实参与间接调用）
cat > tests/t_align.c <<'EOF'
int nine(int a, int b, int c, int d, int e, int f, int g, int h, int i)
{
    return a + i;
}
int one(int a) { return a; }
int main(void)
{
    int (*fp)(int, int, int, int, int, int, int, int, int);
    int r;
    fp = nine;
    r = fp(1, 2, 3, 4, 5, 6, 7, 8, 9);
    r += one(1);
    return r == 11 ? 0 : 1;
}
EOF
$CC tests/t_align.c -o tests/t_align.exe
$SIM tests/t_align.exe
rc=$?
$OD -d tests/t_align.exe > tests/t_align.dis
if [ "$rc" -eq 0 ] && python3 - tests/t_align.dis <<'PY'
import re, sys
sp = 0
s0 = None
bad = 0
for line in open(sys.argv[1], encoding="utf-8", errors="replace"):
    m = re.match(r'^[0-9a-f]{16} <', line)
    if m:
        sp, s0 = 0, None
        continue
    m = re.match(r'^  [0-9a-f]{8} [0-9a-f]{12}  (.*)$', line.strip('\n'))
    if not m:
        continue
    t = re.sub(r'^fac\([^)]*\) ', '', m.group(1))
    a = re.match(r'addi sp, sp, (-?\d+)$', t)
    if a:
        sp += int(a.group(1))
        continue
    if t == 'addi s0, sp, 0':
        s0 = sp
        continue
    if t == 'addi sp, s0, 0':
        sp = s0 if s0 is not None else sp
        continue
    if re.match(r'(jal ra|jalr ra),', t) and sp % 16 != 0:
        bad += 1
sys.exit(1 if bad else 0)
PY
then
    pass "16-byte stack alignment at call sites"
else
    bad "16-byte stack alignment at call sites (exit $rc)"
fi

# 驱动：依赖生成 / 语言选择 / 参数透传 / 查询
rm -f tests/dep_main.d tests/dep_custom.d
$CC -M tests/dep_main.c >tests/dep_M.txt 2>&1
if grep -q '^dep_main.o: tests/dep_main.c' tests/dep_M.txt &&
   grep -q 'tests/dep_inc.h' tests/dep_M.txt &&
   grep -q 'stdio.h' tests/dep_M.txt; then
    pass "-M dependency generation"
else
    bad "-M dependency generation"; cat tests/dep_M.txt
fi

$CC -MM tests/dep_main.c >tests/dep_MM.txt 2>&1
if grep -q 'tests/dep_inc.h' tests/dep_MM.txt &&
   ! grep -q 'stdio.h' tests/dep_MM.txt; then
    pass "-MM excludes system headers"
else
    bad "-MM excludes system headers"; cat tests/dep_MM.txt
fi

$CC -MD -c tests/dep_main.c -o tests/dep_main.o
if [ -f tests/dep_main.d ] && grep -q '^tests/dep_main.o:' tests/dep_main.d &&
   grep -q 'tests/dep_inc.h' tests/dep_main.d; then
    pass "-MD writes .d next to -o"
else
    bad "-MD writes .d next to -o"; cat tests/dep_main.d 2>/dev/null
fi

$CC -MMD -MP -MF tests/dep_custom.d -MT custom.o -c tests/dep_main.c -o tests/dep_main.o
if grep -q '^custom.o: tests/dep_main.c' tests/dep_custom.d &&
   grep -q '^tests/dep_inc.h:$' tests/dep_custom.d; then
    pass "-MMD -MP -MF -MT"
else
    bad "-MMD -MP -MF -MT"; cat tests/dep_custom.d 2>/dev/null
fi

printf '#define FORCED 11\n' >tests/forced.h
printf 'int main(void) { return FORCED; }\n' >tests/t_forced.c
$CC -include tests/forced.h tests/t_forced.c -o tests/t_forced.exe
$SIM tests/t_forced.exe
rc=$?
[ "$rc" -eq 11 ] && pass "-include forced header" || bad "-include forced header (exit $rc)"

cp tests/t_return.c tests/t_return.lang
$CC -x c -c tests/t_return.lang -o tests/t_return_lang.o
$RD -h tests/t_return_lang.o 2>/dev/null | grep -q 'REL' && pass "-x c" || bad "-x c"

$CC -### -c tests/t_return.c 2>tests/dry.txt
if grep -q 'xarch-cc1' tests/dry.txt && grep -q 'xarch-as' tests/dry.txt &&
   ! grep -q 'xarch-ld' tests/dry.txt; then
    pass "-### dry run"
else
    bad "-### dry run"; cat tests/dry.txt
fi

printf 'int main(void) { return MAGIC; }\n' >tests/t_wp.c
$CC -Wp,-DMAGIC=13 -S tests/t_wp.c -o tests/t_wp.s
grep -q 'li a0, 13' tests/t_wp.s && pass "-Wp,-D passthrough" || bad "-Wp,-D passthrough"

$CC -Wl,--no-phdr tests/t_return.c -o tests/t_return_wl.exe
$SIM tests/t_return_wl.exe
rc=$?
[ "$rc" -eq 42 ] && pass "-Wl passthrough" || bad "-Wl passthrough (exit $rc)"

$CC -print-prog-name=xarch-as | grep -q 'xarch-as' && pass "-print-prog-name" || bad "-print-prog-name"
$CC -print-file-name=runtime/libc.c | grep -q 'libc.c' && pass "-print-file-name" || bad "-print-file-name"
$CC -dumpversion | grep -q '^0\.7' && pass "-dumpversion" || bad "-dumpversion"

# 多源文件：直接编译链接为一个 ELF
$CC tests/t_multi_a.c tests/t_multi_b.c tests/t_multi_c.c -o tests/t_multi.exe
$SIM tests/t_multi.exe
rc=$?
[ "$rc" -eq 21 ] && pass "multi-source link" || bad "multi-source link (exit $rc)"

# 多源文件：先 -c 再链接多个 .o
$CC -c tests/t_multi_a.c -o tests/t_multi_a.o
$CC -c tests/t_multi_b.c -o tests/t_multi_b.o
$CC -c tests/t_multi_c.c -o tests/t_multi_c.o
$CC tests/t_multi_a.o tests/t_multi_b.o tests/t_multi_c.o -o tests/t_multi_obj.exe
$SIM tests/t_multi_obj.exe
rc=$?
[ "$rc" -eq 21 ] && pass "multi-object link" || bad "multi-object link (exit $rc)"
if [ -f tests/t_multi_a.o ] && [ -f tests/t_multi_b.o ] && [ -f tests/t_multi_c.o ]; then
    pass "user objects preserved"
else
    bad "user objects preserved"
fi

# 多源文件：.c 与 .o 混合链接
$CC tests/t_multi_a.c tests/t_multi_b.o tests/t_multi_c.o -o tests/t_multi_mix.exe
$SIM tests/t_multi_mix.exe
rc=$?
[ "$rc" -eq 21 ] && pass "mixed c/object link" || bad "mixed c/object link (exit $rc)"

# 多输入 -S/-c：未指定 -o 时按输入基名产出到当前目录（与 GCC 一致）
rm -f t_multi_a.s t_multi_b.s t_multi_a.o t_multi_b.o
$CC -S tests/t_multi_a.c tests/t_multi_b.c
if [ -f t_multi_a.s ] && [ -f t_multi_b.s ]; then
    pass "multi-input -S"
else
    bad "multi-input -S"
fi
$CC -c tests/t_multi_a.c tests/t_multi_b.c
if [ -f t_multi_a.o ] && [ -f t_multi_b.o ]; then
    pass "multi-input -c"
else
    bad "multi-input -c"
fi
rm -f t_multi_a.s t_multi_b.s t_multi_a.o t_multi_b.o

# 多输入 + -o + -c：应拒绝
if $CC -c tests/t_multi_a.c tests/t_multi_b.c -o tests/t_multi_bad.o 2>tests/multi_bad.err; then
    bad "multi-input -c -o rejected (expected failure)"
else
    pass "multi-input -c -o rejected"
fi

# 重复符号：链接器应报错
printf 'int add(int a, int b) { return a - b; }\nint main(void) { return 0; }\n' >tests/t_multi_dup.c
if $CC tests/t_multi_a.c tests/t_multi_b.c tests/t_multi_dup.c -o tests/t_multi_dup.exe 2>tests/multi_dup.err; then
    bad "duplicate symbol rejected (expected failure)"
elif grep -q 'duplicate symbol' tests/multi_dup.err; then
    pass "duplicate symbol rejected"
else
    bad "duplicate symbol rejected (wrong message)"
    cat tests/multi_dup.err
fi

# 静态库：ar 创建 + -L/-l 按需链接
rm -f tests/libmulti.a
$AR rcs tests/libmulti.a tests/t_multi_a.o tests/t_multi_b.o
$CC tests/t_multi_c.o -L tests -lmulti -o tests/t_multi_lib.exe
$SIM tests/t_multi_lib.exe
rc=$?
[ "$rc" -eq 21 ] && pass "static library -L/-l" || bad "static library -L/-l (exit $rc)"

# 静态库：直接作为输入
$CC tests/t_multi_c.o tests/libmulti.a -o tests/t_multi_lib_direct.exe
$SIM tests/t_multi_lib_direct.exe
rc=$?
[ "$rc" -eq 21 ] && pass "static library direct input" || bad "static library direct input (exit $rc)"

# 静态库：未被引用的成员不应被拉入
printf 'int unused_func(int x) { return x + 99; }\n' >tests/t_multi_unused.c
$CC -c tests/t_multi_unused.c -o tests/t_multi_unused.o
$AR rcs tests/libmulti_unused.a tests/t_multi_a.o tests/t_multi_b.o tests/t_multi_unused.o
$CC tests/t_multi_c.o tests/libmulti_unused.a -o tests/t_multi_unused.exe
$SIM tests/t_multi_unused.exe
rc=$?
$RD -s tests/t_multi_unused.exe >tests/t_multi_unused.syms
if [ "$rc" -eq 21 ] && ! grep -q ' unused_func$' tests/t_multi_unused.syms; then
    pass "unused archive member not pulled"
else
    bad "unused archive member not pulled (exit $rc)"
fi

# 静态库：长成员名
cp tests/t_multi_b.o tests/this_is_a_very_long_object_name.o
$AR rcs tests/libmulti_long.a tests/t_multi_a.o tests/this_is_a_very_long_object_name.o
$CC tests/t_multi_c.o tests/libmulti_long.a -o tests/t_multi_long.exe
$SIM tests/t_multi_long.exe
rc=$?
[ "$rc" -eq 21 ] && pass "long archive member name" || bad "long archive member name (exit $rc)"

echo
if [ "$fail" -eq 0 ]; then
    echo "ALL TESTS PASSED"
else
    echo "SOME TESTS FAILED"
fi
exit "$fail"
