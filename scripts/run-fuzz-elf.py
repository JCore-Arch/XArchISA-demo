#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""ELF mutation fuzz harness for the xarch toolchain.

对合法的 ELF 可执行文件与 .o 做确定性变异（截断/字节翻转/区间翻转/清零），
然后分别喂给 readelf / objdump / sim / ld，要求：
  - 不崩溃（没有 signal）；
  - 不 hang（subprocess timeout）；
  - 不触发 ASan/UBSan 报告；
  - 工具类允许退出码 0/1，sim 允许 0..127（guest exit code）。

失败样本与 stderr 保存到 logs/fuzz-elf/failures/，汇总写入
logs/fuzz-elf/SUMMARY.txt。
"""

import argparse
import os
import random
import shutil
import subprocess
import sys
from datetime import datetime

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(ROOT, "tools", "bin")
CC = os.path.join(BIN, "xarch-gcc")
SIM = os.path.join(BIN, "xarch-sim")
OD = os.path.join(BIN, "xarch-objdump")
RD = os.path.join(BIN, "xarch-readelf")
LD = os.path.join(BIN, "xarch-ld")
SRC = os.path.join(ROOT, "test-elf", "myrelf.x.00.c")
OUT = os.path.join(ROOT, "logs", "fuzz-elf")

# 若工具是 sanitizer 构建，禁止 LeakSanitizer 因短命进程泄漏而误报；
# UBSan 仍会打印 runtime error，分类逻辑会把它判为失败。
os.environ.setdefault("ASAN_OPTIONS", "detect_leaks=0")
os.environ.setdefault("UBSAN_OPTIONS", "print_stacktrace=1")


def run(cmd, timeout):
    """执行命令，返回 (returncode, stderr)。超时返回 124。"""
    try:
        p = subprocess.run(
            cmd,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            timeout=timeout,
        )
        return p.returncode, p.stderr
    except subprocess.TimeoutExpired:
        return 124, b"timeout"


def mutate(data, rng):
    """对字节串做一次确定性变异；返回 (mutated, mode)。"""
    b = bytearray(data)
    if len(b) == 0:
        return bytes(b), "empty"
    mode = rng.randrange(4)
    if mode == 0:  # 截断
        n = rng.randrange(1, len(b))
        return bytes(b[:n]), "truncate"
    if mode == 1:  # 单字节/少量字节翻转
        for _ in range(rng.randrange(1, 5)):
            i = rng.randrange(len(b))
            b[i] = rng.randrange(256)
        return bytes(b), "byte-flip"
    if mode == 2:  # 连续区间翻转
        i = rng.randrange(len(b))
        n = min(rng.randrange(1, 33), len(b) - i)
        for k in range(n):
            b[i + k] = rng.randrange(256)
        return bytes(b), "span-flip"
    # 清零一段
    i = rng.randrange(len(b))
    n = min(rng.randrange(1, 65), len(b) - i)
    b[i : i + n] = b"\x00" * n
    return bytes(b), "zero"


def classify(rc, err, is_sim):
    """返回 (bad, reason)。"""
    if rc < 0:
        return True, "signal %d" % (-rc)
    if rc == 124:
        return True, "timeout"
    if b"AddressSanitizer" in err or b"runtime error" in err:
        return True, "sanitizer report"
    if is_sim:
        if rc >= 128:
            return True, "exit %d" % rc
    else:
        if rc not in (0, 1):
            return True, "exit %d" % rc
    return False, ""


def build_samples():
    os.makedirs(OUT, exist_ok=True)
    elf = os.path.join(OUT, "hello.elf")
    obj = os.path.join(OUT, "hello.o")
    for cmd in (
        [CC, SRC, "-o", elf],
        [CC, "-c", SRC, "-o", obj],
    ):
        rc, err = run(cmd, 60)
        if rc != 0:
            sys.stderr.write("build failed: %s\n%s\n" % (" ".join(cmd), err.decode("utf-8", "replace")))
            sys.exit(1)
    return elf, obj


def main():
    ap = argparse.ArgumentParser(description="ELF mutation fuzz for xarch tools")
    ap.add_argument("--count", type=int, default=100, help="number of mutation samples (default 100)")
    ap.add_argument("--timeout", type=float, default=5.0, help="per-command timeout seconds (default 5)")
    args = ap.parse_args()

    os.makedirs(OUT, exist_ok=True)
    faildir = os.path.join(OUT, "failures")
    shutil.rmtree(faildir, ignore_errors=True)
    os.makedirs(faildir)

    elf_path, obj_path = build_samples()
    with open(elf_path, "rb") as f:
        elf_data = f.read()
    with open(obj_path, "rb") as f:
        obj_data = f.read()

    failures = []
    runs = 0
    by_mode = {}

    for seed in range(args.count):
        rng = random.Random(seed)
        m_elf, mode_e = mutate(elf_data, rng)
        m_obj, mode_o = mutate(obj_data, rng)
        by_mode[mode_e] = by_mode.get(mode_e, 0) + 1

        p_elf = os.path.join(OUT, "mut.elf")
        p_obj = os.path.join(OUT, "mut.o")
        p_out = os.path.join(OUT, "mut.out.elf")
        with open(p_elf, "wb") as f:
            f.write(m_elf)
        with open(p_obj, "wb") as f:
            f.write(m_obj)

        cases = [
            ("readelf", [RD, "-a", p_elf], False, m_elf),
            ("objdump", [OD, "-d", p_elf], False, m_elf),
            ("sim", [SIM, "--max-steps=200000", p_elf], True, m_elf),
            ("ld", [LD, "-e", "_start", "-o", p_out, p_obj], False, m_obj),
        ]
        for name, cmd, is_sim, blob in cases:
            rc, err = run(cmd, args.timeout)
            runs += 1
            bad, reason = classify(rc, err, is_sim)
            if bad:
                base = "seed%03d-%s-%s" % (seed, name, mode_e if name != "ld" else mode_o)
                with open(os.path.join(faildir, base + ".bin"), "wb") as f:
                    f.write(blob)
                with open(os.path.join(faildir, base + ".err"), "wb") as f:
                    f.write(err)
                failures.append((base, reason, rc))
                print("FAIL: %s (%s, rc=%d)" % (base, reason, rc), flush=True)

        # 通过的样本不保留，避免 logs 膨胀
        for p in (p_elf, p_obj, p_out):
            try:
                os.remove(p)
            except OSError:
                pass

        if (seed + 1) % 25 == 0:
            print("[%d/%d] failures=%d" % (seed + 1, args.count, len(failures)), flush=True)

    summary = os.path.join(OUT, "SUMMARY.txt")
    with open(summary, "w", encoding="utf-8") as f:
        f.write("# ELF mutation fuzz report\n\n")
        f.write("生成时间: %s\n" % datetime.now().strftime("%Y-%m-%d %H:%M:%S"))
        f.write("工程根: %s\n" % ROOT)
        f.write("样本数: %d\n" % args.count)
        f.write("工具: readelf / objdump / sim / ld\n")
        f.write("总执行次数: %d\n" % runs)
        f.write("失败数: %d\n\n" % len(failures))
        f.write("## 变异模式分布\n")
        for k in sorted(by_mode):
            f.write("- %s: %d\n" % (k, by_mode[k]))
        f.write("\n## 结果\n")
        f.write("RESULT: %s\n" % ("PASS" if not failures else "FAIL"))
        if failures:
            f.write("\n## 失败样本\n")
            for base, reason, rc in failures:
                f.write("- %s: %s (rc=%d)\n" % (base, reason, rc))

    print()
    print("RESULT: %s (samples=%d runs=%d failures=%d)" %
          ("PASS" if not failures else "FAIL", args.count, runs, len(failures)))
    print("SUMMARY: %s" % summary)
    return 0 if not failures else 1


if __name__ == "__main__":
    sys.exit(main())
