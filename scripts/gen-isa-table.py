#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""
gen-isa-table.py — 生成 xarch-isa 全表（对标 RISC-V 指令表）

输出：
  spec/xarch-instructions.csv   机器可读
  spec/xarch-instructions.md    人类可读

用法：
  python3 scripts/gen-isa-table.py
  python3 scripts/gen-isa-table.py --check   # 仅校验并打印统计
"""

import csv
import os
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SPEC = os.path.join(ROOT, "spec")

ROWS = []


def add(mnem, ext, fmt, op="", f3="", f7="", f6="", f5="", f2="",
        quad="", imm="", notes="", as_=False, sim=False, cc=False, od=False):
    ROWS.append({
        "mnemonic": mnem, "extension": ext, "format": fmt,
        "opcode": op, "funct3": f3, "funct7": f7, "funct6": f6,
        "funct5": f5, "funct2": f2, "quadrant": quad, "imm": imm,
        "xarch_len": 4 if quad != "" else 6,
        "as": as_, "sim": sim, "cc": cc, "objdump": od,
        "notes": notes,
    })


# ---------------- RV64I ----------------
add("lui", "RV64I", "U", op="0x37", imm="imm[31:12]", as_=True, sim=True, cc=True, od=True)
add("auipc", "RV64I", "U", op="0x17", imm="imm[31:12]", as_=True, sim=True, cc=True, od=True)
add("jal", "RV64I", "J", op="0x6F", imm="imm[20|10:1|11|19:12]", as_=True, sim=True, cc=True, od=True)

add("jalr", "RV64I", "I", op="0x67", f3="0", imm="imm[11:0]", as_=True, sim=True, cc=True, od=True)
for name, f3 in [("lb", "0"), ("lh", "1"), ("lw", "2"), ("ld", "3"),
                 ("lbu", "4"), ("lhu", "5"), ("lwu", "6")]:
    add(name, "RV64I", "I", op="0x03", f3=f3, imm="imm[11:0]", as_=True, sim=True, cc=True, od=True)
for name, f3, imm in [("addi", "0", "imm[11:0]"), ("slti", "2", "imm[11:0]"),
                      ("sltiu", "3", "imm[11:0]"), ("xori", "4", "imm[11:0]"),
                      ("ori", "6", "imm[11:0]"), ("andi", "7", "imm[11:0]")]:
    add(name, "RV64I", "I", op="0x13", f3=f3, imm=imm, as_=True, sim=True, cc=True, od=True)
add("slli", "RV64I", "I", op="0x13", f3="1", f6="0x00", imm="shamt[5:0]",
    as_=True, sim=True, cc=True, od=True)
add("srli", "RV64I", "I", op="0x13", f3="5", f6="0x00", imm="shamt[5:0]",
    as_=True, sim=True, cc=True, od=True)
add("srai", "RV64I", "I", op="0x13", f3="5", f6="0x10", imm="shamt[5:0]",
    as_=True, sim=True, cc=True, od=True)
for name, f3 in [("sb", "0"), ("sh", "1"), ("sw", "2"), ("sd", "3")]:
    add(name, "RV64I", "S", op="0x23", f3=f3, imm="imm[11:5|4:0]",
        as_=True, sim=True, cc=True, od=True)
for name, f3 in [("beq", "0"), ("bne", "1"), ("blt", "4"), ("bge", "5"),
                 ("bltu", "6"), ("bgeu", "7")]:
    add(name, "RV64I", "B", op="0x63", f3=f3, imm="imm[12|10:5|4:1|11]",
        as_=True, sim=True, cc=True, od=True)
for name, f3, f7 in [("add", "0", "0x00"), ("sub", "0", "0x20"),
                     ("sll", "1", "0x00"), ("slt", "2", "0x00"),
                     ("sltu", "3", "0x00"), ("xor", "4", "0x00"),
                     ("srl", "5", "0x00"), ("sra", "5", "0x20"),
                     ("or", "6", "0x00"), ("and", "7", "0x00")]:
    add(name, "RV64I", "R", op="0x33", f3=f3, f7=f7, as_=True, sim=True, cc=True, od=True)
add("addiw", "RV64I", "I", op="0x1B", f3="0", imm="imm[11:0]", as_=True, sim=True, cc=True, od=True)
add("slliw", "RV64I", "I", op="0x1B", f3="1", f7="0x00", imm="shamt[4:0]",
    as_=True, sim=True, cc=True, od=True)
add("srliw", "RV64I", "I", op="0x1B", f3="5", f7="0x00", imm="shamt[4:0]",
    as_=True, sim=True, cc=True, od=True)
add("sraiw", "RV64I", "I", op="0x1B", f3="5", f7="0x20", imm="shamt[4:0]",
    as_=True, sim=True, cc=True, od=True)
for name, f3, f7 in [("addw", "0", "0x00"), ("subw", "0", "0x20"),
                     ("sllw", "1", "0x00"), ("srlw", "5", "0x00"),
                     ("sraw", "5", "0x20")]:
    add(name, "RV64I", "R", op="0x3B", f3=f3, f7=f7, as_=True, sim=True, cc=True, od=True)

add("fence", "RV64I", "I", op="0x0F", f3="0", imm="fm|pred|succ",
    as_=True, sim=True, od=True)
add("fence.i", "Zifencei", "I", op="0x0F", f3="1", as_=True, sim=True, od=True)

add("ecall", "Priv", "SYSTEM", op="0x73", f3="0", imm="0x000", as_=True, sim=True, od=True)
add("ebreak", "Priv", "SYSTEM", op="0x73", f3="0", imm="0x001", as_=True, sim=True, od=True)
add("sret", "Priv", "SYSTEM", op="0x73", f3="0", imm="0x102", notes="特权态")
add("mret", "Priv", "SYSTEM", op="0x73", f3="0", imm="0x302", as_=True, notes="特权态")
add("wfi", "Priv", "SYSTEM", op="0x73", f3="0", imm="0x105", as_=True, notes="特权态")
add("sfence.vma", "Priv", "SYSTEM", op="0x73", f3="0", f7="0x09", imm="rs2|0x120",
    notes="特权态")

for name, f3 in [("csrrw", "1"), ("csrrs", "2"), ("csrrc", "3"),
                 ("csrrwi", "5"), ("csrrsi", "6"), ("csrrci", "7")]:
    add(name, "Zicsr", "I", op="0x73", f3=f3, imm="csr[11:0]",
        as_=True, sim=True, od=True)

# ---------------- M ----------------
for name, f3 in [("mul", "0"), ("mulh", "1"), ("mulhsu", "2"), ("mulhu", "3"),
                 ("div", "4"), ("divu", "5"), ("rem", "6"), ("remu", "7")]:
    add(name, "M", "R", op="0x33", f3=f3, f7="0x01", as_=True, sim=True, cc=True, od=True)
for name, f3 in [("mulw", "0"), ("divw", "4"), ("divuw", "5"),
                 ("remw", "6"), ("remuw", "7")]:
    add(name, "M", "R", op="0x3B", f3=f3, f7="0x01", as_=True, sim=True, cc=True, od=True)

# ---------------- A ----------------
amo = [("lr", "0x02", "0"), ("sc", "0x03", "1"),
       ("amoswap", "0x01", "2"), ("amoadd", "0x00", "3"),
       ("amoxor", "0x04", "4"), ("amoand", "0x0C", "5"),
       ("amoor", "0x08", "6"), ("amomin", "0x10", "7"),
       ("amomax", "0x14", "8"), ("amominu", "0x18", "9"),
       ("amomaxu", "0x1C", "10")]
for base, f5, _ in amo:
    for suf, f3 in [("w", "2"), ("d", "3")]:
        if base == "lr" and suf == "d":
            pass
        add(f"{base}.{suf}", "A", "R", op="0x2F", f3=f3, f5=f5,
            notes="aq/rl 位；" + ("rs2=0" if base == "lr" else ""),
            as_=True, sim=True, od=True)

# ---------------- F ----------------
add("flw", "F", "I", op="0x07", f3="2", imm="imm[11:0]", notes="FP load")
add("fsw", "F", "S", op="0x27", f3="2", imm="imm[11:0]", notes="FP store")
for name, op, fmt in [("fmadd.s", "0x43", "00"), ("fmsub.s", "0x47", "00"),
                      ("fnmsub.s", "0x4B", "00"), ("fnmadd.s", "0x4F", "00")]:
    add(name, "F", "R4", op=op, f3="rm", imm=f"fmt={fmt}", notes="rs3[31:27]")
for name, f7 in [("fadd.s", "0x00"), ("fsub.s", "0x04"), ("fmul.s", "0x08"),
                 ("fdiv.s", "0x0C"), ("fsqrt.s", "0x2C")]:
    add(name, "F", "R", op="0x53", f3="rm", f7=f7,
        notes="rs2=0（fsqrt）" if name == "fsqrt.s" else "")
for name, f3 in [("fsgnj.s", "0"), ("fsgnjn.s", "1"), ("fsgnjx.s", "2")]:
    add(name, "F", "R", op="0x53", f3=f3, f7="0x10")
for name, f3 in [("fmin.s", "0"), ("fmax.s", "1")]:
    add(name, "F", "R", op="0x53", f3=f3, f7="0x14")
add("fcvt.w.s", "F", "R", op="0x53", f3="rm", f7="0x60", notes="rs2=0")
add("fcvt.wu.s", "F", "R", op="0x53", f3="rm", f7="0x60", notes="rs2=1")
add("fmv.x.w", "F", "R", op="0x53", f3="0", f7="0x70", notes="rs2=0")
add("feq.s", "F", "R", op="0x53", f3="2", f7="0x50")
add("flt.s", "F", "R", op="0x53", f3="1", f7="0x50")
add("fle.s", "F", "R", op="0x53", f3="0", f7="0x50")
add("fclass.s", "F", "R", op="0x53", f3="1", f7="0x70", notes="rs2=0")
add("fcvt.s.w", "F", "R", op="0x53", f3="rm", f7="0x68", notes="rs2=0")
add("fcvt.s.wu", "F", "R", op="0x53", f3="rm", f7="0x68", notes="rs2=1")
add("fmv.w.x", "F", "R", op="0x53", f3="0", f7="0x78", notes="rs2=0")

# ---------------- D ----------------
add("fld", "D", "I", op="0x07", f3="3", imm="imm[11:0]")
add("fsd", "D", "S", op="0x27", f3="3", imm="imm[11:0]")
for name, op in [("fmadd.d", "0x43"), ("fmsub.d", "0x47"),
                 ("fnmsub.d", "0x4B"), ("fnmadd.d", "0x4F")]:
    add(name, "D", "R4", op=op, f3="rm", imm="fmt=01", notes="rs3[31:27]")
for name, f7 in [("fadd.d", "0x01"), ("fsub.d", "0x05"), ("fmul.d", "0x09"),
                 ("fdiv.d", "0x0D"), ("fsqrt.d", "0x2D")]:
    add(name, "D", "R", op="0x53", f3="rm", f7=f7,
        notes="rs2=0（fsqrt）" if name == "fsqrt.d" else "")
for name, f3 in [("fsgnj.d", "0"), ("fsgnjn.d", "1"), ("fsgnjx.d", "2")]:
    add(name, "D", "R", op="0x53", f3=f3, f7="0x11")
for name, f3 in [("fmin.d", "0"), ("fmax.d", "1")]:
    add(name, "D", "R", op="0x53", f3=f3, f7="0x15")
add("fcvt.s.d", "D", "R", op="0x53", f3="rm", f7="0x20", notes="rs2=1")
add("fcvt.d.s", "D", "R", op="0x53", f3="rm", f7="0x21", notes="rs2=0")
add("feq.d", "D", "R", op="0x53", f3="2", f7="0x51")
add("flt.d", "D", "R", op="0x53", f3="1", f7="0x51")
add("fle.d", "D", "R", op="0x53", f3="0", f7="0x51")
add("fclass.d", "D", "R", op="0x53", f3="1", f7="0x71", notes="rs2=0")
add("fcvt.w.d", "D", "R", op="0x53", f3="rm", f7="0x61", notes="rs2=0")
add("fcvt.wu.d", "D", "R", op="0x53", f3="rm", f7="0x61", notes="rs2=1")
add("fcvt.d.w", "D", "R", op="0x53", f3="rm", f7="0x69", notes="rs2=0")
add("fcvt.d.wu", "D", "R", op="0x53", f3="rm", f7="0x69", notes="rs2=1")
add("fmv.x.d", "D", "R", op="0x53", f3="0", f7="0x71", notes="rs2=0")
add("fmv.d.x", "D", "R", op="0x53", f3="0", f7="0x79", notes="rs2=0")

# ---------------- C (RVC) ----------------
rvc = [
    ("c.addi4spn", "0", "0", "", "nzuimm"),
    ("c.fld", "0", "1", "", "uimm（RV64）"),
    ("c.lw", "0", "2", "", "uimm"),
    ("c.ld", "0", "3", "", "uimm（RV64）"),
    ("c.fsd", "0", "5", "", "uimm"),
    ("c.sw", "0", "6", "", "uimm"),
    ("c.sd", "0", "7", "", "uimm（RV64）"),
    ("c.nop", "1", "0", "", "rd=0, imm=0"),
    ("c.addi", "1", "0", "", "imm"),
    ("c.addiw", "1", "1", "", "RV64；RV32 为 c.jal"),
    ("c.li", "1", "2", "", "imm"),
    ("c.addi16sp", "1", "3", "", "rd=2"),
    ("c.lui", "1", "3", "", "rd!=0,2"),
    ("c.srli", "1", "4", "00", "shamt"),
    ("c.srai", "1", "4", "01", "shamt"),
    ("c.andi", "1", "4", "10", "imm"),
    ("c.sub", "1", "4", "11", "funct2=00"),
    ("c.xor", "1", "4", "11", "funct2=01"),
    ("c.or", "1", "4", "11", "funct2=10"),
    ("c.and", "1", "4", "11", "funct2=11"),
    ("c.subw", "1", "4", "11", "funct2=00, bit12=1"),
    ("c.addw", "1", "4", "11", "funct2=01, bit12=1"),
    ("c.j", "1", "5", "", "imm"),
    ("c.beqz", "1", "6", "", "imm"),
    ("c.bnez", "1", "7", "", "imm"),
    ("c.slli", "2", "0", "", "shamt"),
    ("c.fldsp", "2", "1", "", "uimm（RV64）"),
    ("c.lwsp", "2", "2", "", "uimm"),
    ("c.ldsp", "2", "3", "", "uimm（RV64）"),
    ("c.jr", "2", "4", "", "bit12=0, rs2=0, rd!=0"),
    ("c.mv", "2", "4", "", "bit12=0, rs2!=0"),
    ("c.ebreak", "2", "4", "", "bit12=1, rd=0, rs2=0"),
    ("c.jalr", "2", "4", "", "bit12=1, rs2=0, rd!=0"),
    ("c.add", "2", "4", "", "bit12=1, rs2!=0"),
    ("c.fsdsp", "2", "5", "", "uimm"),
    ("c.swsp", "2", "6", "", "uimm"),
    ("c.sdsp", "2", "7", "", "uimm"),
]
for mnem, quad, f3, f2, note in rvc:
    impl = mnem not in ("c.fld", "c.fsd", "c.fldsp", "c.fsdsp")
    add(mnem, "C", "RVC", quad=quad, f3=f3, f2=f2,
        as_=impl, sim=impl, od=impl, notes=note)

# ---------------- 校验 ----------------
def validate():
    errors = []
    seen = {}
    for r in ROWS:
        if r["quadrant"] != "":
            q = int(r["quadrant"])
            if q < 0 or q > 2:
                errors.append(f"{r['mnemonic']}: bad quadrant {q}")
        else:
            try:
                op = int(r["opcode"], 16)
            except ValueError:
                errors.append(f"{r['mnemonic']}: bad opcode {r['opcode']}")
                continue
            if op > 0x7F:
                errors.append(f"{r['mnemonic']}: opcode out of 7 bits")
            if r["funct3"] not in ("", "rm"):
                if int(r["funct3"], 16) > 7:
                    errors.append(f"{r['mnemonic']}: funct3 out of 3 bits")
            if r["funct7"]:
                if int(r["funct7"], 16) > 0x7F:
                    errors.append(f"{r['mnemonic']}: funct7 out of 7 bits")
            if r["funct6"]:
                if int(r["funct6"], 16) > 0x3F:
                    errors.append(f"{r['mnemonic']}: funct6 out of 6 bits")
            if r["funct5"]:
                if int(r["funct5"], 16) > 0x1F:
                    errors.append(f"{r['mnemonic']}: funct5 out of 5 bits")
            # 32-bit duplicate key（SYSTEM 以 imm 区分）
            key = (r["opcode"], r["funct3"], r["funct7"],
                   r["funct6"], r["funct5"], r["format"], r["notes"])
            if r["opcode"] == "0x73" or r["format"] == "R4":
                key = key + (r["imm"],)
            if key in seen:
                errors.append(f"duplicate encoding: {seen[key]} / {r['mnemonic']}")
            else:
                seen[key] = r["mnemonic"]
    if len(ROWS) != len(set(r["mnemonic"] for r in ROWS)):
        errors.append("duplicate mnemonic")
    return errors


def yn(v):
    return "Y" if v else "—"


def esc(s):
    return str(s).replace("|", "\\|")


def enc_r(op, f3, f7, rd, rs1, rs2):
    return (f7 << 25) | (rs2 << 20) | (rs1 << 15) | (f3 << 12) | (rd << 7) | op


def enc_i(op, f3, rd, rs1, imm):
    return ((imm & 0xFFF) << 20) | (rs1 << 15) | (f3 << 12) | (rd << 7) | op


def enc_s(op, f3, rs1, rs2, imm):
    u = imm & 0xFFF
    return ((u >> 5) << 25) | (rs2 << 20) | (rs1 << 15) | \
           (f3 << 12) | ((u & 0x1F) << 7) | op


def enc_b(op, f3, rs1, rs2, off):
    u = off & 0x1FFF
    return (((u >> 12) & 1) << 31) | (((u >> 5) & 0x3F) << 25) | \
           (rs2 << 20) | (rs1 << 15) | (f3 << 12) | \
           (((u >> 1) & 0xF) << 8) | (((u >> 11) & 1) << 7) | op


def enc_u(op, rd, imm):
    return ((imm & 0xFFFFF) << 12) | (rd << 7) | op


def enc_j(op, rd, off):
    u = off & 0x1FFFFF
    return (((u >> 20) & 1) << 31) | (((u >> 1) & 0x3FF) << 21) | \
           (((u >> 11) & 1) << 20) | (((u >> 12) & 0xFF) << 12) | \
           (rd << 7) | op


def self_check():
    checks = [
        ("addi a0,a1,1", enc_i(0x13, 0, 10, 11, 1), 0x00158513),
        ("add a0,a1,a2", enc_r(0x33, 0, 0, 10, 11, 12), 0x00C58533),
        ("lui a0,0x12345", enc_u(0x37, 10, 0x12345), 0x12345537),
        ("jal x0,+8", enc_j(0x6F, 0, 8), 0x0080006F),
        ("beq a0,a1,+8", enc_b(0x63, 0, 10, 11, 8), 0x00B50463),
        ("sd a0,8(a1)", enc_s(0x23, 3, 11, 10, 8), 0x00A5B423),
        ("ld a0,8(a1)", enc_i(0x03, 3, 10, 11, 8), 0x0085B503),
    ]
    errors = []
    for name, got, want in checks:
        if got != want:
            errors.append(f"encoding mismatch {name}: 0x{got:08x} != 0x{want:08x}")
    return errors


def write_csv():
    path = os.path.join(SPEC, "xarch-instructions.csv")
    fields = ["mnemonic", "extension", "format", "opcode", "funct3",
              "funct7", "funct6", "funct5", "funct2", "quadrant", "imm",
              "xarch_len", "as", "sim", "cc", "objdump", "notes"]
    with open(path, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=fields, lineterminator="\n")
        w.writeheader()
        for r in ROWS:
            row = dict(r)
            for k in ("as", "sim", "cc", "objdump"):
                row[k] = yn(row[k])
            w.writerow(row)
    return path


def write_md():
    path = os.path.join(SPEC, "xarch-instructions.md")
    groups = [
        ("RV64I（基础整数）", "RV64I"),
        ("M（乘除）", "M"),
        ("A（原子）", "A"),
        ("F（单精度浮点）", "F"),
        ("D（双精度浮点）", "D"),
        ("C（压缩指令）", "C"),
        ("Zicsr（CSR）", "Zicsr"),
        ("Zifencei（指令流同步）", "Zifencei"),
        ("Priv（特权/系统）", "Priv"),
    ]
    with open(path, "w", encoding="utf-8") as f:
        f.write("# xarch 指令全表（对标 RISC-V）\n\n")
        f.write("- 版本：v1.0\n- 生成脚本：`scripts/gen-isa-table.py`\n")
        f.write("- 数据源：RISC-V 非特权/特权 ISA 手册 + xarch 前缀规则\n\n")
        f.write("## 编码约定\n\n")
        f.write("- 每条 xarch 指令 = `[16-bit 因子前缀 F][标准 RISC-V 指令 I]`。\n")
        f.write("- 32 位 I：总长 **6 字节**；16 位 RVC I：总长 **4 字节**。\n")
        f.write("- 无因子逻辑值 `F=0x0000`；P0-NOP 线缆编码为 `0x0001`，P0-ZERO 为 `0x0000`。\n")
        f.write("- 明确因子 `F=0x0002..0xFFFF` 原样写入（`0x0001` 保留）。\n")
        f.write("- PC 按字节计；所有指令首地址为偶数；分支目标必须指向某指令前缀首字节。\n\n")
        f.write("## 支持图例\n\n")
        f.write("- `as`：`xarch-as` 当前可汇编；`sim`：`xarch-sim` 可执行；\n")
        f.write("- `cc`：`xarch-cc1` 可生成；`objdump`：`xarch-objdump` 可反汇编。\n")
        f.write("- `—` 表示规范已定义但当前工具尚未实现。\n\n")
        f.write("## 指令表\n\n")
        for title, ext in groups:
            rows = [r for r in ROWS if r["extension"] == ext]
            if not rows:
                continue
            f.write(f"### {title}\n\n")
            if ext == "C":
                f.write("| 助记符 | 格式 | quadrant | funct3 | funct2 | 立即数/说明 | xarch 长度 | as | sim | cc | objdump |\n")
                f.write("|---|---|---|---|---|---|---|---|---|---|---|\n")
                for r in rows:
                    f.write(f"| `{r['mnemonic']}` | {r['format']} | {r['quadrant']} | {r['funct3']} | {r['funct2']} | {esc(r['imm'] or r['notes'])} | {r['xarch_len']} | {yn(r['as'])} | {yn(r['sim'])} | {yn(r['cc'])} | {yn(r['objdump'])} |\n")
            else:
                f.write("| 助记符 | 格式 | opcode | funct3 | funct7 | funct6 | funct5 | 立即数/说明 | xarch 长度 | as | sim | cc | objdump |\n")
                f.write("|---|---|---|---|---|---|---|---|---|---|---|---|---|\n")
                for r in rows:
                    f.write(f"| `{r['mnemonic']}` | {r['format']} | {r['opcode']} | {r['funct3']} | {r['funct7']} | {r['funct6']} | {r['funct5']} | {esc(r['imm'] or r['notes'])} | {r['xarch_len']} | {yn(r['as'])} | {yn(r['sim'])} | {yn(r['cc'])} | {yn(r['objdump'])} |\n")
            f.write("\n")
        f.write("## 伪指令（汇编器/编译器）\n\n")
        f.write("| 伪指令 | 展开 | 说明 |\n|---|---|---|\n")
        pseudo = [
            ("nop", "addi x0,x0,0", ""), ("ret", "jalr x0,0(ra)", ""),
            ("mv rd,rs", "addi rd,rs,0", ""), ("li rd,imm", "addi / lui+addi", "≤32 位"),
            ("la rd,sym", "lui+addi", "绝对地址；PC 相对版本待补"),
            ("j label", "jal x0,label", ""), ("jr rs", "jalr x0,0(rs)", ""),
            ("call label", "jal ra,label", "短程"),
            ("beqz/bnez", "beq/bne rs,x0", ""), ("neg", "sub rd,x0,rs", ""),
            ("not", "xori rd,rs,-1", ""), ("seqz", "sltiu rd,rs,1", ""),
            ("snez", "sltu rd,x0,rs", ""), ("sltz/sgtz", "slt", ""),
            ("ble/bgt/bleu/bgtu", "交换 rs1/rs2 的 bge/blt", ""),
        ]
        for p, e, n in pseudo:
            f.write(f"| `{p}` | `{e}` | {n} |\n")
        f.write("\n## 示例编码\n\n")
        f.write("| 汇编 | xarch 字节（P0-NOP） |\n|---|---|\n")
        f.write("| `fac(0x0012) addi a0,a1,1` | `12 00 13 85 15 00` |\n")
        f.write("| `fac(0) addi a0,a1,1` | `01 00 13 85 15 00` |\n")
        f.write("| `fac(0x2008) ld a0,0(a1)` | `08 20 03 b5 05 00` |\n")
        f.write("| `fac(0) c.nop` | `01 00 01 00` |\n")
        f.write("\n## 统计\n\n")
        f.write(f"- 指令行数：**{len(ROWS)}**\n")
        f.write(f"- 32 位：{sum(1 for r in ROWS if r['xarch_len'] == 6)}；RVC：{sum(1 for r in ROWS if r['xarch_len'] == 4)}\n")
        f.write("\n> 由 `scripts/gen-isa-table.py` 生成，请勿手工编辑。\n")
    return path


def main():
    errors = validate()
    errors += self_check()
    if errors:
        for e in errors:
            print("ERROR:", e)
        return 1
    if "--check" in sys.argv:
        global SPEC
        real_spec = SPEC
        with tempfile.TemporaryDirectory() as tmpdir:
            SPEC = tmpdir
            gen_csv = write_csv()
            gen_md = write_md()
            SPEC = real_spec
            for name, gen_path in [("xarch-instructions.csv", gen_csv),
                                   ("xarch-instructions.md", gen_md)]:
                target = os.path.join(real_spec, name)
                if not os.path.isfile(target):
                    print(f"ERROR: missing {target}")
                    return 1
                with open(target, "rb") as fa, open(gen_path, "rb") as fb:
                    if fa.read() != fb.read():
                        print(f"ERROR: {target} is out of date with generator")
                        return 1
        print(f"ok: {len(ROWS)} instructions, {7} encoding self-checks passed")
        return 0
    os.makedirs(SPEC, exist_ok=True)
    csv_path = write_csv()
    md_path = write_md()
    print(f"wrote {csv_path}")
    print(f"wrote {md_path}")
    print(f"instructions: {len(ROWS)}")
    print("encoding self-checks: 7 passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
