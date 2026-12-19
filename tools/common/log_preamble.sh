#!/bin/bash
# SPDX-License-Identifier: BSD-3-Clause
# 公共测试日志引导：所有测试输出同时写入 logs/<tool>-test.log
# 工具运行日志通过 XARCH_LOG 写入 logs/<tool>-runtime.log
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$SCRIPT_DIR/../../.." && pwd)
TOOL=$(basename "$(cd "$SCRIPT_DIR/.." && pwd)")
LOGDIR="$ROOT/logs"
mkdir -p "$LOGDIR"
export XARCH_LOG="${XARCH_LOG:-$LOGDIR/$TOOL-runtime.log}"
exec > >(tee "$LOGDIR/$TOOL-test.log") 2>&1
