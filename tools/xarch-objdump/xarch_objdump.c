/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_objdump.c — xarch 反汇编/目标文件查看器（C17）
 *
 * 支持：
 *   -d 反汇编可执行段；-D 反汇编所有 PROGBITS；-j SECTION 指定节；
 *   -S 源码交错（依赖 .debug_line）；-g 打印行表；
 *   -h 节头；-t 符号；-r 重定位；-s 内容转储；-M xarch（兼容参数）。
 *
 * xarch 指令模型：
 *   前缀模式下每条指令 = [16-bit factor][16/32-bit RISC-V]；
 *   P0-NOP/P0-ZERO 有前缀，P1-RV 无前缀。反汇编时先判断前缀后的
 *   半字低 2 位：!=11 为 RVC（2 字节体），==11 为 32 位指令。
 *
 * 源码交错：
 *   解析 DWARF v5 .debug_line，按地址建立行表；反汇编时在地址变化处
 *   插入源码行；源码路径找不到时按 ELF 所在目录/相对路径兜底。
 *
 * 符号显示：
 *   每个节反汇编前一次性收集符号并按地址排序，避免逐指令扫描符号表。
 */

#include <elf.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../common/xarch_log.h"
#include "../common/xarch_version.h"
#include "../common/xarch_elfcheck.h"

#define EM_XARCH 0x0A52u
#define EF_XARCH_NO_PREFIX 0x2u

static _Noreturn void die(const char *msg)
{
    fprintf(stderr, "xarch-objdump: %s\n", msg);
    exit(1);
}

/* 读入整个 ELF 文件；失败直接退出。 */
static uint8_t *read_file(const char *path, size_t *out_size)
{
    FILE *f = fopen(path, "rb");
    long sz;
    uint8_t *p;
    if (f == NULL) {
        perror(path);
        exit(1);
    }
    if (fseek(f, 0, SEEK_END) != 0)
        die("seek failed");
    sz = ftell(f);
    if (sz < 0)
        die("ftell failed");
    if (fseek(f, 0, SEEK_SET) != 0)
        die("seek failed");
    p = malloc((size_t)sz ? (size_t)sz : 1);
    if (p == NULL)
        die("out of memory");
    if (sz > 0 && fread(p, 1, (size_t)sz, f) != (size_t)sz)
        die("read failed");
    fclose(f);
    *out_size = (size_t)sz;
    return p;
}

static const char *const g_regs[32] = {
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2",
    "s0", "s1", "a0", "a1", "a2", "a3", "a4", "a5",
    "a6", "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6"
};

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint64_t obj_uleb(const uint8_t **pp, const uint8_t *end)
{
    uint64_t v = 0;
    int sh = 0;
    while (*pp < end && sh < 64) {
        uint8_t b = *(*pp)++;
        v |= (uint64_t)(b & 0x7f) << sh;
        if ((b & 0x80) == 0)
            break;
        sh += 7;
    }
    return v;
}

static int64_t obj_sleb(const uint8_t **pp, const uint8_t *end)
{
    int64_t v = 0;
    int sh = 0;
    uint8_t b = 0;
    while (*pp < end && sh < 64) {
        b = *(*pp)++;
        v |= (int64_t)(b & 0x7f) << sh;
        sh += 7;
        if ((b & 0x80) == 0)
            break;
    }
    if (sh < 64 && (b & 0x40))
        v |= -((int64_t)1 << sh);
    return v;
}

static int64_t sext(uint64_t v, int bits)
{
    uint64_t m = 1ULL << (bits - 1);
    return (int64_t)((v ^ m) - m);
}

static int64_t imm_i(uint32_t insn) { return sext((uint64_t)(insn >> 20), 12); }

static int64_t imm_s(uint32_t insn)
{
    uint64_t v = ((uint64_t)(insn >> 25) << 5) | ((insn >> 7) & 0x1F);
    return sext(v, 12);
}

static int64_t imm_b(uint32_t insn)
{
    uint64_t v = 0;
    v |= ((uint64_t)(insn >> 31) & 1) << 12;
    v |= ((uint64_t)(insn >> 7) & 1) << 11;
    v |= ((uint64_t)(insn >> 25) & 0x3F) << 5;
    v |= ((uint64_t)(insn >> 8) & 0xF) << 1;
    return sext(v, 13);
}

static int64_t imm_j(uint32_t insn)
{
    uint64_t v = 0;
    v |= ((uint64_t)(insn >> 31) & 1) << 20;
    v |= ((uint64_t)(insn >> 12) & 0xFF) << 12;
    v |= ((uint64_t)(insn >> 20) & 1) << 11;
    v |= ((uint64_t)(insn >> 21) & 0x3FF) << 1;
    return sext(v, 21);
}

/* RV64C 整数子集反汇编；与 xarch-sim 的解码保持一致。
 * 浮点/保留编码输出 .half，避免误导。
 * 寄存器字段约定：
 *   rd/rs2   : bits 11:7 / 6:2（CI/CR 格式）
 *   rdp/rs1p : bits 4:2 + 8（CIW/CL/CS 压缩寄存器）
 *   rdpc     : bits 9:7 + 8（CA/CB 压缩寄存器）
 */
static int64_t rvc_imm6(uint16_t c)
{
    uint32_t v = ((((uint32_t)c >> 12) & 1u) << 5) |
                 (((uint32_t)c >> 2) & 0x1Fu);
    return sext(v, 6);
}

static void decode_rvc(uint16_t c, uint64_t addr, char *out, size_t n)
{
    uint32_t op = c & 3u;
    uint32_t f3 = ((uint32_t)c >> 13) & 7u;
    uint32_t rd = ((uint32_t)c >> 7) & 0x1Fu;
    uint32_t rs2 = ((uint32_t)c >> 2) & 0x1Fu;
    uint32_t rdp = (((uint32_t)c >> 2) & 7u) + 8u;   /* CIW/CL/CS：bits 4:2 */
    uint32_t rdpc = (((uint32_t)c >> 7) & 7u) + 8u;  /* CA/CB：bits 9:7 */
    uint32_t rs1p = (((uint32_t)c >> 7) & 7u) + 8u;

    switch (op) {
    case 0:
        switch (f3) {
        case 0: {
            uint32_t imm = ((((uint32_t)c >> 11) & 3u) << 4) |
                           ((((uint32_t)c >> 7) & 0xFu) << 6) |
                           ((((uint32_t)c >> 6) & 1u) << 2) |
                           ((((uint32_t)c >> 5) & 1u) << 3);
            snprintf(out, n, "c.addi4spn %s, sp, %u", g_regs[rdp], imm);
            return;
        }
        case 2: {
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 6) & 1u) << 2) |
                           ((((uint32_t)c >> 5) & 1u) << 6);
            snprintf(out, n, "c.lw %s, %u(%s)", g_regs[rdp], imm, g_regs[rs1p]);
            return;
        }
        case 3: {
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 5) & 3u) << 6);
            snprintf(out, n, "c.ld %s, %u(%s)", g_regs[rdp], imm, g_regs[rs1p]);
            return;
        }
        case 6: {
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 6) & 1u) << 2) |
                           ((((uint32_t)c >> 5) & 1u) << 6);
            snprintf(out, n, "c.sw %s, %u(%s)", g_regs[rdp], imm, g_regs[rs1p]);
            return;
        }
        case 7: {
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 5) & 3u) << 6);
            snprintf(out, n, "c.sd %s, %u(%s)", g_regs[rdp], imm, g_regs[rs1p]);
            return;
        }
        default:
            snprintf(out, n, ".half 0x%04x", c);
            return;
        }

    case 1:
        switch (f3) {
        case 0: {
            int64_t imm = rvc_imm6(c);
            if (rd == 0)
                snprintf(out, n, "c.nop");
            else
                snprintf(out, n, "c.addi %s, %lld", g_regs[rd], (long long)imm);
            return;
        }
        case 1:
            snprintf(out, n, "c.addiw %s, %lld", g_regs[rd],
                     (long long)rvc_imm6(c));
            return;
        case 2:
            snprintf(out, n, "c.li %s, %lld", g_regs[rd],
                     (long long)rvc_imm6(c));
            return;
        case 3: {
            if (rd == 2) {
                int64_t imm = sext(((((uint32_t)c >> 12) & 1u) << 9) |
                                   ((((uint32_t)c >> 6) & 1u) << 4) |
                                   ((((uint32_t)c >> 5) & 1u) << 6) |
                                   ((((uint32_t)c >> 3) & 3u) << 7) |
                                   ((((uint32_t)c >> 2) & 1u) << 5), 10);
                snprintf(out, n, "c.addi16sp sp, %lld", (long long)imm);
            } else {
                int64_t imm = sext(((((uint32_t)c >> 12) & 1u) << 17) |
                                   ((((uint32_t)c >> 2) & 0x1Fu) << 12), 18);
                snprintf(out, n, "c.lui %s, %lld", g_regs[rd],
                         (long long)(imm >> 12));
            }
            return;
        }
        case 4: {
            uint32_t f2 = ((uint32_t)c >> 10) & 3u;
            if (f2 == 0 || f2 == 1) {
                uint32_t shamt = ((((uint32_t)c >> 12) & 1u) << 5) |
                                 (((uint32_t)c >> 2) & 0x1Fu);
                snprintf(out, n, "%s %s, %u",
                         f2 == 0 ? "c.srli" : "c.srai", g_regs[rdpc], shamt);
            } else if (f2 == 2) {
                snprintf(out, n, "c.andi %s, %lld", g_regs[rdpc],
                         (long long)rvc_imm6(c));
            } else {
                uint32_t rs2p = ((((uint32_t)c >> 2) & 7u) + 8u);
                uint32_t f2b = ((uint32_t)c >> 5) & 3u;
                static const char *const names[4] = {
                    "c.sub", "c.xor", "c.or", "c.and"
                };
                if ((((uint32_t)c >> 12) & 1u) == 0)
                    snprintf(out, n, "%s %s, %s", names[f2b],
                             g_regs[rdpc], g_regs[rs2p]);
                else if (f2b == 0)
                    snprintf(out, n, "c.subw %s, %s", g_regs[rdpc], g_regs[rs2p]);
                else if (f2b == 1)
                    snprintf(out, n, "c.addw %s, %s", g_regs[rdpc], g_regs[rs2p]);
                else
                    snprintf(out, n, ".half 0x%04x", c);
            }
            return;
        }
        case 5: {
            uint32_t v = ((((uint32_t)c >> 12) & 1u) << 11) |
                         ((((uint32_t)c >> 11) & 1u) << 4) |
                         ((((uint32_t)c >> 9) & 3u) << 8) |
                         ((((uint32_t)c >> 8) & 1u) << 10) |
                         ((((uint32_t)c >> 7) & 1u) << 6) |
                         ((((uint32_t)c >> 6) & 1u) << 7) |
                         ((((uint32_t)c >> 3) & 7u) << 1) |
                         ((((uint32_t)c >> 2) & 1u) << 5);
            snprintf(out, n, "c.j 0x%llx",
                     (unsigned long long)(addr + (uint64_t)sext(v, 12)));
            return;
        }
        case 6:
        case 7: {
            uint32_t v = ((((uint32_t)c >> 12) & 1u) << 8) |
                         ((((uint32_t)c >> 10) & 3u) << 3) |
                         ((((uint32_t)c >> 5) & 3u) << 6) |
                         ((((uint32_t)c >> 3) & 3u) << 1) |
                         ((((uint32_t)c >> 2) & 1u) << 5);
            snprintf(out, n, "%s %s, 0x%llx",
                     f3 == 6 ? "c.beqz" : "c.bnez", g_regs[rs1p],
                     (unsigned long long)(addr + (uint64_t)sext(v, 9)));
            return;
        }
        default:
            snprintf(out, n, ".half 0x%04x", c);
            return;
        }

    case 2:
        switch (f3) {
        case 0: {
            uint32_t shamt = ((((uint32_t)c >> 12) & 1u) << 5) |
                             (((uint32_t)c >> 2) & 0x1Fu);
            snprintf(out, n, "c.slli %s, %u", g_regs[rd], shamt);
            return;
        }
        case 2: {
            uint32_t imm = ((((uint32_t)c >> 12) & 1u) << 5) |
                           ((((uint32_t)c >> 4) & 7u) << 2) |
                           ((((uint32_t)c >> 2) & 3u) << 6);
            snprintf(out, n, "c.lwsp %s, %u(sp)", g_regs[rd], imm);
            return;
        }
        case 3: {
            uint32_t imm = ((((uint32_t)c >> 12) & 1u) << 5) |
                           ((((uint32_t)c >> 5) & 3u) << 3) |
                           ((((uint32_t)c >> 2) & 7u) << 6);
            snprintf(out, n, "c.ldsp %s, %u(sp)", g_regs[rd], imm);
            return;
        }
        case 4: {
            uint32_t rs1 = rd;
            if ((((uint32_t)c >> 12) & 1u) == 0) {
                if (rs2 == 0)
                    snprintf(out, n, "c.jr %s", g_regs[rs1]);
                else
                    snprintf(out, n, "c.mv %s, %s", g_regs[rs1], g_regs[rs2]);
            } else {
                if (rs1 == 0 && rs2 == 0)
                    snprintf(out, n, "c.ebreak");
                else if (rs2 == 0)
                    snprintf(out, n, "c.jalr %s", g_regs[rs1]);
                else
                    snprintf(out, n, "c.add %s, %s", g_regs[rs1], g_regs[rs2]);
            }
            return;
        }
        case 6: {
            uint32_t imm = ((((uint32_t)c >> 9) & 0xFu) << 2) |
                           ((((uint32_t)c >> 7) & 3u) << 6);
            snprintf(out, n, "c.swsp %s, %u(sp)", g_regs[rs2], imm);
            return;
        }
        case 7: {
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 7) & 7u) << 6);
            snprintf(out, n, "c.sdsp %s, %u(sp)", g_regs[rs2], imm);
            return;
        }
        default:
            snprintf(out, n, ".half 0x%04x", c);
            return;
        }

    default:
        snprintf(out, n, ".half 0x%04x", c);
        return;
    }
}

static const char *csr_name(uint32_t csr, char *buf, size_t n)
{
    switch (csr) {
    case 0x300: return "mstatus";
    case 0x301: return "misa";
    case 0x302: return "medeleg";
    case 0x303: return "mideleg";
    case 0x304: return "mie";
    case 0x305: return "mtvec";
    case 0x306: return "mcounteren";
    case 0x340: return "mscratch";
    case 0x341: return "mepc";
    case 0x342: return "mcause";
    case 0x343: return "mtval";
    case 0x344: return "mip";
    case 0xC00: return "cycle";
    case 0xC01: return "time";
    case 0xC02: return "instret";
    default:
        snprintf(buf, n, "0x%x", csr);
        return buf;
    }
}

/* 解码一条 32 位 RISC-V 指令；addr 用于计算分支/jal 的绝对目标。
 * 未识别/保留编码输出 .word 0x........，保证反汇编输出始终可读。 */
static void decode(uint32_t insn, uint64_t addr, char *out, size_t n)
{
    uint32_t op = insn & 0x7F;
    uint32_t rd = (insn >> 7) & 0x1F;
    uint32_t rs1 = (insn >> 15) & 0x1F;
    uint32_t rs2 = (insn >> 20) & 0x1F;
    uint32_t f3 = (insn >> 12) & 0x7;
    uint32_t f7 = (insn >> 25) & 0x7F;

    switch (op) {
    case 0x37:
        snprintf(out, n, "lui %s, 0x%x", g_regs[rd], (insn >> 12) & 0xFFFFF);
        return;
    case 0x17:
        snprintf(out, n, "auipc %s, 0x%x", g_regs[rd], (insn >> 12) & 0xFFFFF);
        return;
    case 0x6F:
        snprintf(out, n, "jal %s, 0x%llx", g_regs[rd],
                 (unsigned long long)(addr + (uint64_t)imm_j(insn)));
        return;
    case 0x67:
        snprintf(out, n, "jalr %s, %lld(%s)", g_regs[rd],
                 (long long)imm_i(insn), g_regs[rs1]);
        return;
    case 0x63: {
        static const char *const names[8] = {
            "beq", "bne", "", "", "blt", "bge", "bltu", "bgeu"
        };
        if (names[f3][0] == '\0') {
            snprintf(out, n, ".word 0x%08x", insn);
            return;
        }
        snprintf(out, n, "%s %s, %s, 0x%llx", names[f3], g_regs[rs1], g_regs[rs2],
                 (unsigned long long)(addr + (uint64_t)imm_b(insn)));
        return;
    }
    case 0x03: {
        static const char *const names[8] = {
            "lb", "lh", "lw", "ld", "lbu", "lhu", "lwu", ""
        };
        if (names[f3][0] == '\0') {
            snprintf(out, n, ".word 0x%08x", insn);
            return;
        }
        snprintf(out, n, "%s %s, %lld(%s)", names[f3], g_regs[rd],
                 (long long)imm_i(insn), g_regs[rs1]);
        return;
    }
    case 0x23: {
        static const char *const names[8] = {
            "sb", "sh", "sw", "sd", "", "", "", ""
        };
        if (names[f3][0] == '\0') {
            snprintf(out, n, ".word 0x%08x", insn);
            return;
        }
        snprintf(out, n, "%s %s, %lld(%s)", names[f3], g_regs[rs2],
                 (long long)imm_s(insn), g_regs[rs1]);
        return;
    }
    case 0x13: {
        static const char *const names[8] = {
            "addi", "slli", "slti", "sltiu", "xori", "srli", "ori", "andi"
        };
        if (f3 == 1) {
            snprintf(out, n, "slli %s, %s, %u", g_regs[rd], g_regs[rs1],
                     (unsigned)((insn >> 20) & 0x3F));
            return;
        }
        if (f3 == 5) {
            uint32_t funct6 = ((insn >> 26) & 0x3F);
            snprintf(out, n, "%s %s, %s, %u",
                     funct6 == 0x10 ? "srai" : "srli",
                     g_regs[rd], g_regs[rs1], (unsigned)((insn >> 20) & 0x3F));
            return;
        }
        snprintf(out, n, "%s %s, %s, %lld", names[f3], g_regs[rd], g_regs[rs1],
                 (long long)imm_i(insn));
        return;
    }
    case 0x1B: {
        if (f3 == 0) {
            snprintf(out, n, "addiw %s, %s, %lld", g_regs[rd], g_regs[rs1],
                     (long long)imm_i(insn));
            return;
        }
        if (f3 == 1) {
            snprintf(out, n, "slliw %s, %s, %u", g_regs[rd], g_regs[rs1],
                     (unsigned)((insn >> 20) & 0x1F));
            return;
        }
        if (f3 == 5) {
            snprintf(out, n, "%s %s, %s, %u",
                     f7 == 0x20 ? "sraiw" : "srliw",
                     g_regs[rd], g_regs[rs1], (unsigned)((insn >> 20) & 0x1F));
            return;
        }
        snprintf(out, n, ".word 0x%08x", insn);
        return;
    }
    case 0x33: {
        static const char *const base[8] = {
            "add", "sll", "slt", "sltu", "xor", "srl", "or", "and"
        };
        static const char *const mext[8] = {
            "mul", "mulh", "mulhsu", "mulhu", "div", "divu", "rem", "remu"
        };
        const char *mn;
        if (f7 == 0x01) {
            mn = mext[f3];
        } else if (f3 == 0 && f7 == 0x20) {
            mn = "sub";
        } else if (f3 == 5 && f7 == 0x20) {
            mn = "sra";
        } else if (f7 == 0x00) {
            mn = base[f3];
        } else {
            snprintf(out, n, ".word 0x%08x", insn);
            return;
        }
        snprintf(out, n, "%s %s, %s, %s", mn, g_regs[rd], g_regs[rs1], g_regs[rs2]);
        return;
    }
    case 0x3B: {
        static const char *const base[8] = {
            "addw", "sllw", "", "", "", "srlw", "", ""
        };
        static const char *const mext[8] = {
            "mulw", "", "", "", "divw", "divuw", "remw", "remuw"
        };
        const char *mn;
        if (f7 == 0x01) {
            mn = mext[f3];
        } else if (f3 == 0 && f7 == 0x20) {
            mn = "subw";
        } else if (f3 == 5 && f7 == 0x20) {
            mn = "sraw";
        } else if (f7 == 0x00) {
            mn = base[f3];
        } else {
            mn = NULL;
        }
        if (mn == NULL || mn[0] == '\0') {
            snprintf(out, n, ".word 0x%08x", insn);
            return;
        }
        snprintf(out, n, "%s %s, %s, %s", mn, g_regs[rd], g_regs[rs1], g_regs[rs2]);
        return;
    }
    case 0x2F: { /* A：lr/sc/amo */
        uint32_t f5 = insn >> 27;
        uint32_t aqrl = (insn >> 25) & 3;
        const char *w = (f3 == 2) ? "w" : (f3 == 3) ? "d" : NULL;
        const char *base = NULL;
        const char *suf = (aqrl == 1) ? ".rl" :
                          (aqrl == 2) ? ".aq" :
                          (aqrl == 3) ? ".aqrl" : "";
        if (w == NULL) {
            snprintf(out, n, ".word 0x%08x", insn);
            return;
        }
        if (f5 == 2) base = "lr";
        else if (f5 == 3) base = "sc";
        else {
            switch (f5) {
            case 0x00: base = "amoadd"; break;
            case 0x01: base = "amoswap"; break;
            case 0x04: base = "amoxor"; break;
            case 0x08: base = "amoor"; break;
            case 0x0C: base = "amoand"; break;
            case 0x10: base = "amomin"; break;
            case 0x14: base = "amomax"; break;
            case 0x18: base = "amominu"; break;
            case 0x1C: base = "amomaxu"; break;
            default: break;
            }
        }
        if (base == NULL) {
            snprintf(out, n, ".word 0x%08x", insn);
            return;
        }
        if (f5 == 2) {
            snprintf(out, n, "lr.%s%s %s, (%s)", w, suf,
                     g_regs[rd], g_regs[rs1]);
        } else {
            snprintf(out, n, "%s.%s%s %s, %s, (%s)", base, w, suf,
                     g_regs[rd], g_regs[rs2], g_regs[rs1]);
        }
        return;
    }
    case 0x0F:
        if (insn == 0x0000100Fu)
            snprintf(out, n, "fence.i");
        else
            snprintf(out, n, "fence");
        return;
    case 0x73: {
        uint32_t f3 = (insn >> 12) & 7;
        uint32_t rd = (insn >> 7) & 31;
        uint32_t rs1 = (insn >> 15) & 31;
        uint32_t csr = insn >> 20;
        char cbuf[16];
        if (f3 == 1 || f3 == 2 || f3 == 3) {
            const char *op = (f3 == 1) ? "csrrw" :
                             (f3 == 2) ? "csrrs" : "csrrc";
            snprintf(out, n, "%s %s, %s, %s", op, g_regs[rd],
                     csr_name(csr, cbuf, sizeof(cbuf)), g_regs[rs1]);
        } else if (f3 == 5 || f3 == 6 || f3 == 7) {
            const char *op = (f3 == 5) ? "csrrwi" :
                             (f3 == 6) ? "csrrsi" : "csrrci";
            snprintf(out, n, "%s %s, %s, %u", op, g_regs[rd],
                     csr_name(csr, cbuf, sizeof(cbuf)), rs1);
        } else if (insn == 0x00000073u)
            snprintf(out, n, "ecall");
        else if (insn == 0x00100073u)
            snprintf(out, n, "ebreak");
        else if (insn == 0x30200073u)
            snprintf(out, n, "mret");
        else if (insn == 0x10500073u)
            snprintf(out, n, "wfi");
        else
            snprintf(out, n, ".word 0x%08x", insn);
        return;
    }
    default:
        snprintf(out, n, ".word 0x%08x", insn);
        return;
    }
}

/* 返回对齐的节头表副本；错误由 die 处理。 */
static Elf64_Shdr *obj_shdrs(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *sh = xarch_elf_shdr_table(file, eh);
    if (sh == NULL && eh->e_shnum != 0)
        die("missing section table");
    return sh;
}

/* 返回对齐的节数据副本；SHT_NOBITS 或空节返回 NULL。 */
static void *obj_sec(uint8_t *file, Elf64_Shdr *sh)
{
    void *p = xarch_elf_sec_copy(file, sh);
    if (p == NULL && sh->sh_size != 0)
        die("out of memory");
    return p;
}

static const char *shstr_of(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *sh = obj_shdrs(eh, file);
    if (sh == NULL || eh->e_shnum == 0)
        return "";
    return (const char *)(file + sh[eh->e_shstrndx].sh_offset);
}

static void print_shdrs(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *sh = obj_shdrs(eh, file);
    const char *shstr = shstr_of(eh, file);
    uint32_t i;
    printf("Sections:\n");
    printf("Idx Name          Size      VMA               File off  Algn\n");
    for (i = 0; i < eh->e_shnum; i++) {
        printf("%3u %-13s %08llx  %016llx  %08llx  %2llu\n",
               i, shstr + sh[i].sh_name,
               (unsigned long long)sh[i].sh_size,
               (unsigned long long)sh[i].sh_addr,
               (unsigned long long)sh[i].sh_offset,
               (unsigned long long)sh[i].sh_addralign);
    }
}

/* 打印 .symtab：地址、绑定、类型、大小、名字。
 * 只处理 SHT_SYMTAB；动态符号请用 readelf -s。 */
static void print_syms(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *sh = obj_shdrs(eh, file);
    uint32_t i;
    for (i = 0; i < eh->e_shnum; i++) {
        Elf64_Sym *syms;
        const char *str;
        size_t n, j;
        if (sh[i].sh_type != SHT_SYMTAB)
            continue;
        syms = (Elf64_Sym *)obj_sec(file, &sh[i]);
        n = (size_t)(sh[i].sh_size / sizeof(Elf64_Sym));
        str = (const char *)(file + sh[sh[i].sh_link].sh_offset);
        printf("SYMBOL TABLE:\n");
        for (j = 0; j < n; j++) {
            char nb[32];
            const char *name = str + syms[j].st_name;
            if (syms[j].st_shndx == SHN_UNDEF) strcpy(nb, "UND");
            else if (syms[j].st_shndx == SHN_ABS) strcpy(nb, "ABS");
            else snprintf(nb, sizeof(nb), "%u", syms[j].st_shndx);
            printf("%016llx %-7s %-6s %-8s %10llu %s\n",
                   (unsigned long long)syms[j].st_value,
                   nb,
                   ELF64_ST_BIND(syms[j].st_info) == STB_LOCAL ? "LOCAL" :
                   (ELF64_ST_BIND(syms[j].st_info) == STB_GLOBAL ? "GLOBAL" : "WEAK"),
                   ELF64_ST_TYPE(syms[j].st_info) == STT_FUNC ? "FUNC" :
                   (ELF64_ST_TYPE(syms[j].st_info) == STT_OBJECT ? "OBJECT" :
                    (ELF64_ST_TYPE(syms[j].st_info) == STT_SECTION ? "SECTION" : "NOTYPE")),
                   (unsigned long long)syms[j].st_size,
                   name);
        }
    }
}

static const char *reloc_name(uint32_t t)
{
    switch (t) {
    case 1: return "R_XARCH_32";
    case 2: return "R_XARCH_64";
    case 16: return "R_XARCH_BRANCH";
    case 17: return "R_XARCH_JAL";
    case 23: return "R_XARCH_PCREL_HI20";
    case 24: return "R_XARCH_PCREL_LO12_I";
    case 26: return "R_XARCH_HI20";
    case 27: return "R_XARCH_LO12_I";
    case 28: return "R_XARCH_LO12_S";
    default: return "R_XARCH_UNKNOWN";
    }
}

/* 打印所有 SHT_RELA 节：offset、类型、符号+addend。
 * 重定位表与符号表都使用对齐副本，避免未对齐访问。 */
static void print_relocs(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *sh = obj_shdrs(eh, file);
    const char *shstr = shstr_of(eh, file);
    uint32_t i;
    for (i = 0; i < eh->e_shnum; i++) {
        Elf64_Rela *rel;
        Elf64_Sym *syms;
        const char *str;
        size_t n, j;
        if (sh[i].sh_type != SHT_RELA)
            continue;
        rel = (Elf64_Rela *)obj_sec(file, &sh[i]);
        n = (size_t)(sh[i].sh_size / sizeof(Elf64_Rela));
        syms = (Elf64_Sym *)obj_sec(file, &sh[sh[i].sh_link]);
        str = (const char *)(file + sh[sh[sh[i].sh_link].sh_link].sh_offset);
        printf("RELOCATION RECORDS FOR [%s]:\n", shstr + sh[i].sh_name);
        printf("OFFSET           TYPE                     VALUE\n");
        for (j = 0; j < n; j++) {
            uint32_t t = (uint32_t)ELF64_R_TYPE(rel[j].r_info);
            uint32_t si = (uint32_t)ELF64_R_SYM(rel[j].r_info);
            printf("%016llx %-24s %s+%lld\n",
                   (unsigned long long)rel[j].r_offset, reloc_name(t),
                   str + syms[si].st_name, (long long)rel[j].r_addend);
        }
    }
}

/* -s：以十六进制+ASCII 形式转储节内容；仅对 PROGBITS 调用。 */
static void dump_section(Elf64_Ehdr *eh, uint8_t *file, Elf64_Shdr *s,
                         const char *name)
{
    size_t off = 0;
    (void)eh;
    printf("Contents of section %s:\n", name);
    while (off < s->sh_size) {
        size_t k;
        size_t n = s->sh_size - off;
        if (n > 16)
            n = 16;
        printf(" %08llx ", (unsigned long long)(s->sh_addr + off));
        for (k = 0; k < n; k++)
            printf("%02x", file[s->sh_offset + off + k]);
        printf("\n");
        off += n;
    }
}

/* 每个节反汇编前一次性收集符号并按地址排序，避免逐指令全表扫描。
 * ObjSym.off 是相对节起的偏移；g_secsym_idx 在顺序反汇编中单向推进。 */
typedef struct {
    uint64_t off;
    const char *name;
} ObjSym;

static ObjSym *g_secsyms;
static size_t g_secsym_n;
static size_t g_secsym_idx;

static int sym_cmp(const void *a, const void *b)
{
    const ObjSym *x = (const ObjSym *)a;
    const ObjSym *y = (const ObjSym *)b;
    if (x->off < y->off)
        return -1;
    if (x->off > y->off)
        return 1;
    return 0;
}

/* 收集属于 shndx 的全局/局部函数/对象符号，转换为节内偏移并排序。
 * 过滤：STT_SECTION、无名符号、地址低于节基址的符号。 */
static void load_section_syms(Elf64_Ehdr *eh, uint8_t *file, uint32_t shndx)
{
    Elf64_Shdr *sh = obj_shdrs(eh, file);
    uint64_t base = sh[shndx].sh_addr;
    size_t cap = 0;
    uint32_t i;
    free(g_secsyms);
    g_secsyms = NULL;
    g_secsym_n = 0;
    g_secsym_idx = 0;
    for (i = 0; i < eh->e_shnum; i++) {
        Elf64_Sym *syms;
        const char *str;
        size_t n, j;
        if (sh[i].sh_type != SHT_SYMTAB)
            continue;
        syms = (Elf64_Sym *)obj_sec(file, &sh[i]);
        n = (size_t)(sh[i].sh_size / sizeof(Elf64_Sym));
        str = (const char *)(file + sh[sh[i].sh_link].sh_offset);
        for (j = 0; j < n; j++) {
            if (syms[j].st_shndx != shndx || syms[j].st_name == 0 ||
                ELF64_ST_TYPE(syms[j].st_info) == STT_SECTION ||
                syms[j].st_value < base)
                continue;
            if (g_secsym_n == cap) {
                ObjSym *p;
                cap = cap ? cap * 2 : 64;
                p = realloc(g_secsyms, sizeof(*g_secsyms) * cap);
                if (p == NULL)
                    die("out of memory");
                g_secsyms = p;
            }
            g_secsyms[g_secsym_n].off = syms[j].st_value - base;
            g_secsyms[g_secsym_n].name = str + syms[j].st_name;
            g_secsym_n++;
        }
    }
    if (g_secsym_n > 1)
        qsort(g_secsyms, g_secsym_n, sizeof(*g_secsyms), sym_cmp);
}

/* DWARF 行表条目：addr 为虚拟地址，line 为源码行号，file 为文件名；
 * is_end 标记 end_sequence（地址区间结束，不是真实语句）。 */
typedef struct {
    uint64_t addr;
    int64_t line;
    const char *file;
    int is_end;
} LineEnt;

static LineEnt *g_lines;
static int g_nlines;
static int g_show_source;
static int g_src_printed;

static void print_source_line(const char *path, int64_t line);

/* 反汇编一个节。
 * - prefix=1 时，每个指令前先读 2 字节 factor，再按低 2 位判断 RVC/32 位；
 * - 遇到符号地址插入 <name> 标签；
 * - -S 时按 .debug_line 在地址变化处插入源码行；
 * - 未识别编码输出 .half/.word，保证字节流完整可见。 */
static void disassemble_section(Elf64_Ehdr *eh, uint8_t *file, uint32_t shndx,
                                const char *name, int prefix)
{
    Elf64_Shdr *sh = obj_shdrs(eh, file);
    Elf64_Shdr *s = &sh[shndx];
    const uint8_t *p = file + s->sh_offset;
    size_t off = 0;
    uint64_t base = s->sh_addr;
    int li = 0;
    int last_shown = -1;
    int is_exec = (s->sh_flags & 0x4u) != 0;   /* SHF_EXECINSTR */

    load_section_syms(eh, file, shndx);
    if (g_show_source) {
        while (li < g_nlines && g_lines[li].addr < base)
            li++;
    }

    printf("\nDisassembly of section %s:\n\n", name);
    while (off < s->sh_size) {
        uint64_t addr = base + off;
        const char *label = NULL;
        uint16_t factor = 0;
        uint16_t half;
        uint32_t insn;
        char text[256];
        size_t used;

        while (g_secsym_idx < g_secsym_n && g_secsyms[g_secsym_idx].off < off)
            g_secsym_idx++;
        if (g_secsym_idx < g_secsym_n && g_secsyms[g_secsym_idx].off == off)
            label = g_secsyms[g_secsym_idx].name;

        if (g_show_source) {
            int pick;
            while (li + 1 < g_nlines && g_lines[li + 1].addr <= addr)
                li++;
            /* 同址可能有 end_sequence，回退到真实行记录 */
            pick = li;
            while (pick > 0 && g_lines[pick].is_end &&
                   g_lines[pick - 1].addr == g_lines[pick].addr)
                pick--;
            if (g_nlines > 0 && g_lines[pick].addr <= addr &&
                !g_lines[pick].is_end && pick != last_shown) {
                print_source_line(g_lines[pick].file, g_lines[pick].line);
                last_shown = pick;
            }
        }

        if (label != NULL)
            printf("\n%016llx <%s>:\n", (unsigned long long)addr, label);

        if (prefix) {
            char fbuf[24];
            if (off + 2 > s->sh_size) {
                printf("  %08llx %02x\n", (unsigned long long)addr, p[off]);
                break;
            }
            factor = rd16(p + off);
            if (factor == 0x0000u || factor == 0x0001u)
                snprintf(fbuf, sizeof(fbuf), "fac(none)");
            else
                snprintf(fbuf, sizeof(fbuf), "fac(0x%04x)", factor);
            if (off + 4 > s->sh_size) {
                printf("  %08llx %02x%02x  %s\n",
                       (unsigned long long)addr, p[off], p[off + 1], fbuf);
                break;
            }
            half = rd16(p + off + 2);
            if (is_exec && (half & 3u) != 3u) {   /* 前缀 + RVC = 4 字节 */
                decode_rvc(half, addr, text, sizeof(text));
                printf("  %08llx %02x%02x%02x%02x  %s %s\n",
                       (unsigned long long)addr,
                       p[off], p[off + 1], p[off + 2], p[off + 3],
                       fbuf, text);
                off += 4;
                continue;
            }
            if (off + 6 > s->sh_size) {
                printf("  %08llx %02x%02x  %s\n",
                       (unsigned long long)addr, p[off], p[off + 1], fbuf);
                break;
            }
            insn = rd32(p + off + 2);
            decode(insn, addr, text, sizeof(text));
            printf("  %08llx %02x%02x%02x%02x%02x%02x  %s %s\n",
                   (unsigned long long)addr,
                   p[off], p[off + 1], p[off + 2], p[off + 3],
                   p[off + 4], p[off + 5], fbuf, text);
            off += 6;
        } else {
            if (off + 2 > s->sh_size) {
                printf("  %08llx %02x\n", (unsigned long long)addr, p[off]);
                break;
            }
            half = rd16(p + off);
            if (is_exec && (half & 3u) != 3u) {   /* 无前缀 RVC = 2 字节 */
                decode_rvc(half, addr, text, sizeof(text));
                printf("  %08llx %02x%02x  %s\n",
                       (unsigned long long)addr, p[off], p[off + 1], text);
                off += 2;
                continue;
            }
            if (off + 4 > s->sh_size) {
                printf("  %08llx %02x\n", (unsigned long long)addr, p[off]);
                break;
            }
            insn = rd32(p + off);
            decode(insn, addr, text, sizeof(text));
            used = 4;
            printf("  %08llx %02x%02x%02x%02x  %s\n",
                   (unsigned long long)addr, p[off], p[off + 1],
                   p[off + 2], p[off + 3], text);
            off += used;
        }
    }
    free(g_secsyms);
    g_secsyms = NULL;
    g_secsym_n = 0;
    g_secsym_idx = 0;
}

static int g_caplines;
static int g_have_debug_line;

static void line_add(uint64_t addr, int64_t line, const char *file, int is_end)
{
    if (g_nlines == g_caplines) {
        LineEnt *p;
        g_caplines = g_caplines ? g_caplines * 2 : 256;
        p = realloc(g_lines, sizeof(*g_lines) * (size_t)g_caplines);
        if (p == NULL)
            die("out of memory");
        g_lines = p;
    }
    g_lines[g_nlines].addr = addr;
    g_lines[g_nlines].line = line;
    g_lines[g_nlines].file = file;
    g_lines[g_nlines].is_end = is_end;
    g_nlines++;
}

/* 解析 .debug_line（优先 v5，兼容 v4 布局），建立按地址排序的行表。
 * 只覆盖本项目 xarch-cc1 生成的形态：单 CU、标准 opcode、文件/目录表。 */
static void load_line_table(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *sh = obj_shdrs(eh, file);
    const char *shstr = shstr_of(eh, file);
    uint32_t i;
    for (i = 0; i < eh->e_shnum; i++) {
        const uint8_t *p, *end;
        uint32_t len, hlen;
        uint16_t ver;
        const char *fname = "?";
        unsigned opcode_base;
        uint64_t addr = 0;
        int64_t line = 1;
        if (strcmp(shstr + sh[i].sh_name, ".debug_line") != 0)
            continue;
        g_have_debug_line = 1;
        p = file + sh[i].sh_offset;
        end = p + sh[i].sh_size;
        while (p + 10 <= end) {
            const uint8_t *hdr, *prog;
            int addr_size = 8;
            len = rd32(p);
            if (len == 0xffffffffu || len > (uint64_t)(end - p) - 4)
                break;
            const uint8_t *unit_end = p + 4 + len;
            ver = rd16(p + 4);
            if (ver >= 5) {
                if (unit_end - p < 12)
                    break;
                addr_size = p[6];
                hlen = rd32(p + 8);
                hdr = p + 12;
            } else {
                if (unit_end - p < 10)
                    break;
                hlen = rd32(p + 6);
                hdr = p + 10;
            }
            if (hlen > (uint64_t)(unit_end - hdr))
                break;
            prog = hdr + hlen;
            if (prog > end)
                break;
            if (unit_end - hdr < 6)
                break;
            opcode_base = hdr[5];
            if (opcode_base == 0 || prog < hdr + 6 ||
                (uint64_t)(opcode_base - 1) > (uint64_t)(prog - (hdr + 6)))
                break;
            if (ver >= 5) {
                const uint8_t *q = hdr + 6 + (opcode_base - 1);
                uint64_t dir_fmt = obj_uleb(&q, prog);
                uint64_t k;
                uint64_t dirs;
                uint64_t file_fmt;
                uint64_t files;
                for (k = 0; k < dir_fmt && q < prog; k++) {
                    (void)obj_uleb(&q, prog);
                    (void)obj_uleb(&q, prog);
                }
                dirs = obj_uleb(&q, prog);
                for (k = 0; k < dirs && q < prog; k++) {
                    uint64_t m;
                    for (m = 0; m < dir_fmt; m++) {
                        if (q < prog) {
                            const uint8_t *z = memchr(q, 0, (size_t)(prog - q));
                            if (z == NULL) {
                                q = prog;
                                break;
                            }
                            q = z + 1;
                        }
                    }
                }
                file_fmt = obj_uleb(&q, prog);
                for (k = 0; k < file_fmt && q < prog; k++) {
                    (void)obj_uleb(&q, prog); /* content type */
                    (void)obj_uleb(&q, prog); /* form */
                }
                files = obj_uleb(&q, prog);
                if (files > 0 && q < prog &&
                    memchr(q, 0, (size_t)(prog - q)) != NULL)
                    fname = (const char *)q;
            } else {
                const uint8_t *q = hdr + 6 + (opcode_base - 1);
                while (q < prog && *q) {
                    const uint8_t *z = memchr(q, 0, (size_t)(prog - q));
                    if (z == NULL) {
                        q = prog;
                        break;
                    }
                    q = z + 1;
                }
                if (q < prog)
                    q++;
                if (q < prog && *q)
                    fname = (const char *)q;
            }
            p = prog;
            while (p < unit_end) {
                uint8_t op = *p++;
                if (op == 0) {
                    uint64_t l = obj_uleb(&p, unit_end);
                    if (l > (uint64_t)(unit_end - p))
                        break;
                    const uint8_t *next = p + l;
                    uint8_t sub = p < next ? *p++ : 0;
                    if (sub == 1) {
                        line_add(addr, line, fname, 1);
                    } else if (sub == 2) {
                        int k;
                        addr = 0;
                        for (k = 0; k < addr_size && p < next; k++)
                            addr |= (uint64_t)(*p++) << (8 * k);
                    }
                    p = next;
                } else if (op == 1) {
                    line_add(addr, line, fname, 0);
                } else if (op == 2) {
                    addr += obj_uleb(&p, unit_end);
                } else if (op == 3) {
                    line += obj_sleb(&p, unit_end);
                } else if (op >= opcode_base) {
                    int adj = (int)(op - opcode_base);
                    line += -5 + adj % 14;
                    addr += (uint64_t)(adj / 14);
                }
            }
            p = unit_end;
        }
        return;
    }
}

static void print_dwarf_line(void)
{
    int i;
    if (!g_have_debug_line) {
        printf("\nNo .debug_line section.\n");
        return;
    }
    printf("\nDWARF line table:\n  Address            Line  File\n");
    for (i = 0; i < g_nlines; i++) {
        if (g_lines[i].is_end)
            printf("  0x%016llx %5lld  (end_sequence)\n",
                   (unsigned long long)g_lines[i].addr,
                   (long long)g_lines[i].line);
        else
            printf("  0x%016llx %5lld  %s\n",
                   (unsigned long long)g_lines[i].addr,
                   (long long)g_lines[i].line, g_lines[i].file);
    }
}

/* -S：按 .debug_line 把源码行与反汇编交错输出。 */
static char *g_src_path;
static char **g_src_lines;
static int g_src_nlines;
/* 被分析 ELF 所在目录：DWARF 中的源码路径通常相对编译目录，
 * 这里作为源码定位的兜底搜索根。 */
static char g_objdir[4096];

static void src_cache_clear(void)
{
    int i;
    if (g_src_lines != NULL) {
        for (i = 0; i < g_src_nlines; i++)
            free(g_src_lines[i]);
        free(g_src_lines);
    }
    free(g_src_path);
    g_src_lines = NULL;
    g_src_path = NULL;
    g_src_nlines = 0;
}

/* 载入并缓存源码文件，按行切分供 -S 交错输出。
 * 优先使用 DWARF 中的路径；失败时由调用方按 ELF 所在目录兜底。 */
static void src_cache_load(const char *path)
{
    FILE *f;
    uint8_t *data;
    long sz;
    size_t size, i, start;
    int cap;

    if (g_src_path != NULL && strcmp(g_src_path, path) == 0)
        return;
    src_cache_clear();
    g_src_path = malloc(strlen(path) + 1);
    if (g_src_path == NULL)
        die("out of memory");
    strcpy(g_src_path, path);

    f = fopen(path, "rb");
    if (f == NULL) {
        /* 兜底 1：相对 ELF 所在目录解析（DWARF 路径相对编译目录的常见情形）。 */
        char cand[8192];
        const char *base = strrchr(path, '/');
        base = (base != NULL) ? base + 1 : path;
        snprintf(cand, sizeof(cand), "%s/%s", g_objdir, path);
        f = fopen(cand, "rb");
        if (f == NULL) {
            /* 兜底 2：ELF 与源码位于同一目录（只取 basename）。 */
            snprintf(cand, sizeof(cand), "%s/%s", g_objdir, base);
            f = fopen(cand, "rb");
        }
    }
    if (f == NULL)
        return;                 /* 源文件不可访问：只显示 file:line */
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return;
    }
    sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return;
    }
    size = (size_t)sz;
    data = malloc(size ? size : 1);
    if (data == NULL) {
        fclose(f);
        die("out of memory");
    }
    if (size > 0 && fread(data, 1, size, f) != size) {
        free(data);
        fclose(f);
        return;
    }
    fclose(f);

    cap = (int)(size / 2 + 2);
    g_src_lines = malloc(sizeof(char *) * (size_t)cap);
    if (g_src_lines == NULL) {
        free(data);
        die("out of memory");
    }
    start = 0;
    for (i = 0; i <= size; i++) {
        if (i == size || data[i] == '\n') {
            size_t len = i - start;
            char *s;
            while (len > 0 && data[start + len - 1] == '\r')
                len--;
            s = malloc(len + 1);
            if (s == NULL)
                die("out of memory");
            memcpy(s, data + start, len);
            s[len] = '\0';
            if (g_src_nlines >= cap) {
                cap *= 2;
                g_src_lines = realloc(g_src_lines, sizeof(char *) * (size_t)cap);
                if (g_src_lines == NULL)
                    die("out of memory");
            }
            g_src_lines[g_src_nlines++] = s;
            start = i + 1;
        }
    }
    free(data);
}

static void print_source_line(const char *path, int64_t line)
{
    if (path == NULL || line <= 0)
        return;
    src_cache_load(path);
    printf("%s:%lld\n", path, (long long)line);
    g_src_printed++;
    if (line <= g_src_nlines)
        printf("%s\n", g_src_lines[line - 1]);
}

static void print_source_note(void)
{
    if (g_show_source && !g_have_debug_line)
        fprintf(stderr, "xarch-objdump: no .debug_line; -S disabled\n");
}


/* 参数用法摘要。 */
static void usage(void)
{
    printf("usage: xarch-objdump [-d] [-D] [-S] [-h] [-t] [-r] [-s] [-g] "
           "[-j SECTION] [--log FILE] FILE\n");
}

int main(int argc, char **argv)
{
    int do_d = 0, do_D = 0, do_h = 0, do_t = 0, do_r = 0, do_s = 0, do_g = 0;
    int do_S = 0;
    const char *jsec = NULL;
    const char *path = NULL;
    const char *logpath = NULL;
    uint8_t *file;
    size_t fsize;
    Elf64_Ehdr *eh;
    Elf64_Shdr *sh;
    const char *shstr;
    int prefix;
    uint32_t i;
    int any = 0;

    /* ---------------- 阶段 0：解析命令行 ----------------
     * 每个输出选项独立布尔量；未指定任何选项时默认 -d。 */
    for (i = 1; (int)i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-d") == 0) { do_d = 1; any = 1; continue; }
        if (strcmp(a, "-D") == 0) { do_D = 1; any = 1; continue; }
        if (strcmp(a, "-h") == 0) { do_h = 1; any = 1; continue; }
        if (strcmp(a, "-t") == 0) { do_t = 1; any = 1; continue; }
        if (strcmp(a, "-r") == 0) { do_r = 1; any = 1; continue; }
        if (strcmp(a, "-s") == 0) { do_s = 1; any = 1; continue; }
        if (strcmp(a, "-g") == 0) { do_g = 1; any = 1; continue; }
        if (strcmp(a, "-S") == 0) { do_S = 1; do_d = 1; any = 1; continue; }
        if (strcmp(a, "-j") == 0 && (int)i + 1 < argc) { jsec = argv[++i]; any = 1; continue; }
        if (strcmp(a, "--log") == 0 && (int)i + 1 < argc) { logpath = argv[++i]; continue; }
        if (strcmp(a, "-M") == 0 && (int)i + 1 < argc) { i++; continue; }
        if (strcmp(a, "--help") == 0 || strcmp(a, "-H") == 0) { usage(); return 0; }
        if (strcmp(a, "--version") == 0 || strcmp(a, "-v") == 0) {
            printf("xarch-objdump (xarch-toolchain) %s\n", XARCH_FULL_VERSION);
            return 0;
        }
        if (a[0] == '-') {
            fprintf(stderr, "xarch-objdump: unknown option: %s\n", a);
            return 1;
        }
        path = a;
    }
    if (path == NULL) {
        usage();
        return 1;
    }
    /* 记录 ELF 所在目录，供 -S 源码兜底搜索使用。 */
    {
        const char *slash = strrchr(path, '/');
        if (slash == NULL) {
            snprintf(g_objdir, sizeof(g_objdir), ".");
        } else if (slash == path) {
            snprintf(g_objdir, sizeof(g_objdir), "/");
        } else {
            size_t len = (size_t)(slash - path);
            if (len >= sizeof(g_objdir))
                len = sizeof(g_objdir) - 1;
            memcpy(g_objdir, path, len);
            g_objdir[len] = '\0';
        }
    }
    if (!any)
        do_d = 1;

    xlog_open(logpath);
    atexit(xlog_close);

    /* ---------------- 阶段 1：读取并校验 ELF ---------------- */
    file = read_file(path, &fsize);
    if (fsize < sizeof(Elf64_Ehdr))
        die("not an ELF file");
    eh = (Elf64_Ehdr *)file;
    if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0)
        die("not an ELF file");
    if (eh->e_ident[EI_CLASS] != ELFCLASS64 ||
        eh->e_ident[EI_DATA] != ELFDATA2LSB)
        die("only ELF64 little-endian is supported");
    {
        const char *verr = xarch_elf_validate(file, fsize);
        if (verr != NULL)
            die(verr);
    }

    sh = obj_shdrs(eh, file);
    shstr = shstr_of(eh, file);
    prefix = (eh->e_machine == EM_XARCH) &&
             !(eh->e_flags & EF_XARCH_NO_PREFIX);
    g_show_source = do_S;
    load_line_table(eh, file);
    print_source_note();
    XLOG("objdump: file=%s machine=0x%x prefix=%d d=%d D=%d S=%d h=%d t=%d r=%d s=%d",
         path, eh->e_machine, prefix, do_d, do_D, do_S, do_h, do_t, do_r, do_s);

    /* ---------------- 阶段 2：按选项输出 ---------------- */
    printf("\n%s:     file format elf64-%s\n", path,
           eh->e_machine == EM_XARCH ? "xarch" : "riscv");

    if (do_h) print_shdrs(eh, file);
    if (do_t) print_syms(eh, file);
    if (do_r) print_relocs(eh, file);
    if (do_g) print_dwarf_line();
    if (do_s) {
        for (i = 0; i < eh->e_shnum; i++) {
            if (sh[i].sh_type == SHT_NOBITS)
                continue;
            if (jsec != NULL && strcmp(shstr + sh[i].sh_name, jsec) != 0)
                continue;
            dump_section(eh, file, &sh[i], shstr + sh[i].sh_name);
        }
    }
    if (do_d || do_D) {
        for (i = 0; i < eh->e_shnum; i++) {
            int want = 0;
            if (sh[i].sh_type != SHT_PROGBITS)
                continue;
            if (jsec != NULL) {
                want = (strcmp(shstr + sh[i].sh_name, jsec) == 0);
            } else if (do_D) {
                want = 1;
            } else {
                want = (sh[i].sh_flags & SHF_EXECINSTR) != 0;
            }
            if (want)
                disassemble_section(eh, file, i, shstr + sh[i].sh_name, prefix);
        }
    }
    if (do_S && g_have_debug_line && g_src_printed == 0)
        fprintf(stderr, "xarch-objdump: -S produced no source lines "
                        "(no usable .debug_line)\n");

    free(file);
    return 0;
}
