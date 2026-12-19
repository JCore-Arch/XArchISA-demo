#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# 全量测试：每个工具的结果写入 logs/<tool>-test.log 与 logs/all-tests.log
set -u
set -o pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
LOGDIR="$ROOT/logs"
mkdir -p "$LOGDIR"
: > "$LOGDIR/all-tests.log"

fail=0

echo "=== isa-table ===" | tee -a "$LOGDIR/all-tests.log"
if python3 "$ROOT/scripts/gen-isa-table.py" --check >"$LOGDIR/isa-table-test.log" 2>&1; then
    echo "PASS: isa-table" | tee -a "$LOGDIR/all-tests.log"
else
    echo "FAIL: isa-table" | tee -a "$LOGDIR/all-tests.log"
    fail=1
fi
cat "$LOGDIR/isa-table-test.log" >>"$LOGDIR/all-tests.log"

for t in xarch-refenc xarch-as xarch-ar xarch-ld xarch-sim xarch-fsim xarch-cc1 xarch-gcc xarch-objdump xarch-readelf; do
    echo "=== $t ===" | tee -a "$LOGDIR/all-tests.log"
    if make -C "$ROOT/tools/$t" test >>"$LOGDIR/all-tests.log" 2>&1; then
        echo "PASS: $t" | tee -a "$LOGDIR/all-tests.log"
    else
        echo "FAIL: $t" | tee -a "$LOGDIR/all-tests.log"
        fail=1
    fi
done

echo "all-tests exit=$fail" | tee -a "$LOGDIR/all-tests.log"
exit "$fail"
