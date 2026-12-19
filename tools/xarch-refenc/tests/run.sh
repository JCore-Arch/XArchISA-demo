#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
set -u
. "$(dirname "$0")/../../common/log_preamble.sh"
cd "$(dirname "$0")/.."
make >/dev/null 2>&1 || { echo "build failed"; exit 1; }
fail=0
./xarch-refenc --selftest || fail=1

# ISA §5.1: fac(none) 与 fac(0) 等价，线缆值随 profile
out=$(./xarch-refenc --profile nop --factor none --insn 0x00158513)
[ "$out" = "01 00 13 85 15 00" ] && echo "PASS: --factor none (P0-NOP)" ||
    { echo "FAIL: --factor none (P0-NOP): $out"; fail=1; }
out=$(./xarch-refenc --profile zero --factor none --insn 0x00158513)
[ "$out" = "00 00 13 85 15 00" ] && echo "PASS: --factor none (P0-ZERO)" ||
    { echo "FAIL: --factor none (P0-ZERO): $out"; fail=1; }

./xarch-refenc -v | grep -q 'xarch-refenc (xarch-toolchain) 0.7.0' &&
    echo "PASS: -v version" || { echo "FAIL: -v version"; fail=1; }

exit "$fail"
