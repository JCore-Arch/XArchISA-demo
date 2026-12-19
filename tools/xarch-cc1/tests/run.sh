#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
set -u
. "$(dirname "$0")/../../common/log_preamble.sh"
cd "$(dirname "$0")/.."

make >/dev/null 2>&1 || { echo "build failed"; exit 1; }

cat > /tmp/cc1_test.c <<'EOF'
int main(void) { return 42; }
EOF

./xarch-cc1 -o /tmp/cc1_test.s /tmp/cc1_test.c || { echo "cc1 -S failed"; exit 1; }
grep -q 'li a0, 42' /tmp/cc1_test.s || { echo "assembly mismatch"; exit 1; }
echo "PASS: cc1 -S"

./xarch-cc1 -E /tmp/cc1_test.c > /tmp/cc1_test.i || { echo "cc1 -E failed"; exit 1; }
grep -q 'return 42' /tmp/cc1_test.i || { echo "preprocess mismatch"; exit 1; }
echo "PASS: cc1 -E"

mkdir -p /tmp/cc1_dep/sys
cat > /tmp/cc1_dep/local.h <<'EOF'
#define LOCAL 1
EOF
cat > /tmp/cc1_dep/sys/sys.h <<'EOF'
#define SYS 1
EOF
cat > /tmp/cc1_dep/dep.c <<'EOF'
#include <sys.h>
#include "local.h"
int main(void) { return LOCAL; }
EOF

./xarch-cc1 -M -isystem /tmp/cc1_dep/sys /tmp/cc1_dep/dep.c > /tmp/cc1_dep/t.dep || { echo "cc1 -M failed"; exit 1; }
grep -q 'dep.c' /tmp/cc1_dep/t.dep && grep -q 'local.h' /tmp/cc1_dep/t.dep &&
    grep -q 'sys.h' /tmp/cc1_dep/t.dep || { echo "-M deps mismatch"; cat /tmp/cc1_dep/t.dep; exit 1; }
echo "PASS: cc1 -M"

./xarch-cc1 -MM -isystem /tmp/cc1_dep/sys /tmp/cc1_dep/dep.c > /tmp/cc1_dep/mm.dep ||
    { echo "cc1 -MM failed"; exit 1; }
grep -q 'local.h' /tmp/cc1_dep/mm.dep && ! grep -q 'sys.h' /tmp/cc1_dep/mm.dep ||
    { echo "-MM deps mismatch"; cat /tmp/cc1_dep/mm.dep; exit 1; }
echo "PASS: cc1 -MM"

./xarch-cc1 -MD -MF /tmp/cc1_dep/md.dep -MT tgt.o -isystem /tmp/cc1_dep/sys \
    -o /tmp/cc1_dep/dep.s /tmp/cc1_dep/dep.c || { echo "cc1 -MD failed"; exit 1; }
grep -q '^tgt.o:' /tmp/cc1_dep/md.dep && grep -q 'local.h' /tmp/cc1_dep/md.dep &&
    test -s /tmp/cc1_dep/dep.s || { echo "-MD output mismatch"; exit 1; }
echo "PASS: cc1 -MD"

./xarch-cc1 -v | grep -q 'xarch-cc1 (xarch-toolchain) 0.7.0' &&
    echo "PASS: cc1 -v" || { echo "FAIL: cc1 -v"; exit 1; }

echo
echo "ALL TESTS PASSED"
