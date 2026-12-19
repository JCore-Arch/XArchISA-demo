/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_fsim.c — xarch 全系统模拟器（独立于 xarch-sim）
 *
 * 与进程级 xarch-sim 不同，本工具模拟一台最小机器，不依赖宿主 syscall：
 *
 * 地址映射：
 *   0x0000000-0x3ffffff  64 MiB RAM
 *   0x10000000           16550 风格 UART（THR/RBR/LSR）
 *   0x10001000           mtime / mtimecmp 定时器
 *   0x10002000           shutdown 端口
 *   0x10003000           OSLOG（内核结构化日志）
 *
 * 特权/异常：
 *   - M/U 两级特权；M 模式 CSR；
 *   - trap/mret/wfi/ecall；illegal instruction/CSR/RVC -> cause=2；
 *   - load/store access fault -> cause=5/7；
 *   - 定时器中断 -> mcause=0x8000000000000007；
 *   - PMP entry0（NAPOT）：U 模式只允许 RAM，禁止 MMIO。
 *
 * 指令：
 *   - xarch 16-bit 前缀 + RV64I/M/A/RVC（整数子集）；
 *   - P1-RV 无前缀模式。
 *
 * CLI：--trace/--stats/--dump-regs/--max-steps/--console/--input/
 *      --oslog/--oslog-echo。
 */
#define _POSIX_C_SOURCE 200809L

#include <elf.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <unistd.h>

#include "xarch_version.h"
#include "../common/xarch_elfcheck.h"

__extension__ typedef __int128 int128_t;
__extension__ typedef unsigned __int128 uint128_t;

#define EM_XARCH 0x0A52u
#define EF_XARCH_NO_PREFIX 0x2u
#define MEM_SIZE (64u * 1024u * 1024u)

#define UART_BASE 0x10000000u
#define TIMER_BASE 0x10001000u
#define SHUTDOWN  0x10002000u
#define OSLOG     0x10003000u

#define MSTATUS_MIE  (1ull << 3)
#define MSTATUS_MPIE (1ull << 7)

static uint8_t *g_mem;
static uint64_t g_x[32];
static int g_resv_valid;
static uint64_t g_resv_addr;
static uint64_t g_pc;
static uint64_t g_mtime = 1;
static uint64_t g_mtimecmp = ~0ull;
static uint64_t g_mstatus;
static uint64_t g_mie;
static uint64_t g_mip;
static uint64_t g_mtvec;
static uint64_t g_mepc;
static uint64_t g_mcause;
static uint64_t g_mtval;
static uint64_t g_mscratch;
static uint64_t g_pmpcfg0;
static uint64_t g_pmpaddr0;
static int g_prefix;
static int g_priv = 3;      /* 3=M, 0=U */
static int g_halt;
static int g_exit;
static uint64_t g_steps;
static uint64_t g_traps;
static uint64_t g_rvc;
static uint64_t g_uart_out;
static int g_trace;
static int g_show_stats;
static int g_dump_regs;
static FILE *g_oslog;
static int g_oslog_echo;
static uint64_t g_max_steps = 50000000ull;
static const char *g_uart_in;
static size_t g_uart_pos;
static int g_console;

static _Noreturn void die(const char *msg)
{
    fprintf(stderr, "xarch-fsim: %s\n", msg);
    exit(1);
}

static void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (p == NULL)
        die("out of memory");
    return p;
}

static uint8_t *read_file(const char *path, size_t *out)
{
    FILE *f = fopen(path, "rb");
    long sz;
    uint8_t *p;
    if (f == NULL) {
        perror(path);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    p = xmalloc((size_t)(sz > 0 ? sz : 1));
    if (sz > 0 && fread(p, 1, (size_t)sz, f) != (size_t)sz)
        die("read failed");
    fclose(f);
    *out = (size_t)(sz > 0 ? sz : 0);
    return p;
}

/* ---------------- MMIO 与内存 ----------------
 * 统一访问模型：
 *   - RAM 直接读写 g_mem；
 *   - MMIO 地址走 mmio_read/mmio_write（UART/定时器/shutdown/OSLOG）；
 *   - U 模式访问先过 PMP（entry0 NAPOT）；
 *   - 越界/无权限通过 data_fault 进入 guest trap，而不是宿主崩溃。
 */
static uint8_t uart_read(void)
{
    if (g_uart_in != NULL && g_uart_in[g_uart_pos] != '\0')
        return (uint8_t)g_uart_in[g_uart_pos++];
    if (g_console) {
        fd_set rfds;
        struct timeval tv;
        unsigned char ch;
        FD_ZERO(&rfds);
        FD_SET(0, &rfds);
        tv.tv_sec = 0;
        tv.tv_usec = 0;
        if (select(1, &rfds, NULL, NULL, &tv) > 0 &&
            read(0, &ch, 1) == 1)
            return ch;
    }
    return 0;
}

static int g_mem_fault;

static void take_trap(uint64_t cause, uint64_t tval, uint64_t epc);

/* guest 数据访问越界：load=5 / store=7，tval=地址 */
static void data_fault(int cause, uint64_t addr)
{
    take_trap((uint64_t)cause, addr, g_pc);
    g_mem_fault = 1;
}

/* 极简 PMP：M 模式不受限；U 模式只用 entry 0（NAPOT）检查 R/W。
 * NAPOT 的 addr/size 由 pmpaddr0/pmpcfg0 解码；只检查是否落在区域内，
 * 不做 execute 权限与多 entry 叠加。 */
static int pmp_check(uint64_t addr, uint64_t n, int write)
{
    uint64_t a, base, end;
    int t;

    if (g_priv != 0)
        return 0;
    if ((g_pmpcfg0 & 0x18u) != 0x18u) {   /* A=NAPOT 才支持 */
        data_fault(write ? 7 : 5, addr);
        return -1;
    }
    a = g_pmpaddr0;
    for (t = 0; t < 54 && (a & (1ull << t)); t++)
        ;
    base = (a & ~((1ull << (t + 1)) - 1)) << 2;
    end = base + (1ull << (t + 3));
    if (addr < base || addr > end || n > end - addr ||
        (write ? !(g_pmpcfg0 & 0x2u) : !(g_pmpcfg0 & 0x1u))) {
        data_fault(write ? 7 : 5, addr);
        return -1;
    }
    return 0;
}

static uint64_t mmio_read(uint64_t addr, int size)
{
    if (addr >= UART_BASE && addr < UART_BASE + 8) {
        if (addr == UART_BASE)
            return uart_read();
        if (addr == UART_BASE + 5)
            return 0x20;            /* LSR: THR empty */
        return 0;
    }
    if (addr >= TIMER_BASE && addr < TIMER_BASE + 16) {
        if (addr == TIMER_BASE)
            return g_mtime;
        if (addr == TIMER_BASE + 8)
            return g_mtimecmp;
        return 0;
    }
    if (addr >= SHUTDOWN && addr < SHUTDOWN + 8)
        return 0;
    if (addr >= OSLOG && addr < OSLOG + 8)
        return 0;
    (void)size;
    data_fault(5, addr);
    return 0;
}

static void mmio_write(uint64_t addr, uint64_t v, int size)
{
    if (addr >= UART_BASE && addr < UART_BASE + 8) {
        if (addr == UART_BASE) {
            fputc((int)(v & 0xFF), stdout);
            fflush(stdout);
            g_uart_out++;
        }
        return;
    }
    if (addr >= TIMER_BASE && addr < TIMER_BASE + 16) {
        if (addr == TIMER_BASE)
            g_mtime = v;
        else if (addr == TIMER_BASE + 8) {
            g_mtimecmp = v;
            if (g_mtime < g_mtimecmp)
                g_mip &= ~0x80ull;
        }
        return;
    }
    if (addr >= SHUTDOWN && addr < SHUTDOWN + 8) {
        g_halt = 1;
        g_exit = 0;
        return;
    }
    if (addr >= OSLOG && addr < OSLOG + 8) {
        if (addr == OSLOG) {
            if (g_oslog != NULL) {
                fputc((int)(v & 0xFF), g_oslog);
                fflush(g_oslog);
            }
            if (g_oslog_echo)
                fputc((int)(v & 0xFF), stderr);
        }
        return;
    }
    if (size == 1 && addr < MEM_SIZE)
        return;
    data_fault(7, addr);
}

static int is_mmio(uint64_t addr)
{
    return (addr >= UART_BASE && addr < UART_BASE + 8) ||
           (addr >= TIMER_BASE && addr < TIMER_BASE + 16) ||
           (addr >= SHUTDOWN && addr < SHUTDOWN + 8) ||
           (addr >= OSLOG && addr < OSLOG + 8);
}

static int mem_check(uint64_t addr, uint64_t n, int cause)
{
    if (addr > MEM_SIZE || n > MEM_SIZE - addr) {
        data_fault(cause, addr);
        return -1;
    }
    return 0;
}

static uint8_t rd8(uint64_t a)
{
    if (pmp_check(a, 1, 0))
        return 0;
    if (is_mmio(a))
        return (uint8_t)mmio_read(a, 1);
    if (mem_check(a, 1, 5))
        return 0;
    return g_mem[a];
}

static uint16_t rd16(uint64_t a)
{
    if (pmp_check(a, 2, 0))
        return 0;
    if (is_mmio(a))
        return (uint16_t)mmio_read(a, 2);
    if (mem_check(a, 2, 5))
        return 0;
    return (uint16_t)(g_mem[a] | ((uint16_t)g_mem[a + 1] << 8));
}

static uint32_t rd32(uint64_t a)
{
    if (pmp_check(a, 4, 0))
        return 0;
    if (is_mmio(a))
        return (uint32_t)mmio_read(a, 4);
    if (mem_check(a, 4, 5))
        return 0;
    return (uint32_t)g_mem[a] | ((uint32_t)g_mem[a + 1] << 8) |
           ((uint32_t)g_mem[a + 2] << 16) | ((uint32_t)g_mem[a + 3] << 24);
}

static uint64_t rd64(uint64_t a)
{
    uint64_t lo, hi;
    if (pmp_check(a, 8, 0))
        return 0;
    if (is_mmio(a))
        return mmio_read(a, 8);
    if (mem_check(a, 8, 5))
        return 0;
    lo = (uint64_t)rd32(a);
    hi = (uint64_t)rd32(a + 4);
    return lo | (hi << 32);
}

static void wr8(uint64_t a, uint8_t v)
{
    if (pmp_check(a, 1, 1))
        return;
    g_resv_valid = 0;
    if (is_mmio(a)) { mmio_write(a, v, 1); return; }
    if (mem_check(a, 1, 7))
        return;
    g_mem[a] = v;
}

static void wr16(uint64_t a, uint16_t v)
{
    if (pmp_check(a, 2, 1))
        return;
    g_resv_valid = 0;
    if (is_mmio(a)) { mmio_write(a, v, 2); return; }
    if (mem_check(a, 2, 7))
        return;
    g_mem[a] = (uint8_t)v;
    g_mem[a + 1] = (uint8_t)(v >> 8);
}

static void wr32(uint64_t a, uint32_t v)
{
    if (pmp_check(a, 4, 1))
        return;
    g_resv_valid = 0;
    if (is_mmio(a)) { mmio_write(a, v, 4); return; }
    if (mem_check(a, 4, 7))
        return;
    g_mem[a] = (uint8_t)v;
    g_mem[a + 1] = (uint8_t)(v >> 8);
    g_mem[a + 2] = (uint8_t)(v >> 16);
    g_mem[a + 3] = (uint8_t)(v >> 24);
}

static void wr64(uint64_t a, uint64_t v)
{
    if (pmp_check(a, 8, 1))
        return;
    g_resv_valid = 0;
    if (is_mmio(a)) { mmio_write(a, v, 8); return; }
    if (mem_check(a, 8, 7))
        return;
    wr32(a, (uint32_t)v);
    wr32(a + 4, (uint32_t)(v >> 32));
}

/* ---------------- CSR / trap ----------------
 * 只实现 OS 原型需要的 M 模式 CSR：mstatus/mie/mtvec/mscratch/mepc/
 * mcause/mtval/mip/pmpcfg0/pmpaddr0，以及只读 mtime/step。
 * take_trap 按 RISC-V 语义保存 mepc/mcause/mtval、切换 M 模式并置 MPIE；
 * 定时器中断通过 mip.MTIP 与 mie/mstatus 共同判定。
 */
static uint64_t csr_read(uint32_t csr)
{
    switch (csr) {
    case 0x300: return g_mstatus;
    case 0x304: return g_mie;
    case 0x305: return g_mtvec;
    case 0x340: return g_mscratch;
    case 0x341: return g_mepc;
    case 0x342: return g_mcause;
    case 0x343: return g_mtval;
    case 0x344: return g_mip;
    case 0x3A0: return g_pmpcfg0;
    case 0x3B0: return g_pmpaddr0;
    case 0xC00: return g_steps;
    case 0xC01: return g_mtime;
    default: return 0;
    }
}

static void csr_write(uint32_t csr, uint64_t v)
{
    switch (csr) {
    case 0x300: g_mstatus = v; break;
    case 0x304: g_mie = v; break;
    case 0x305: g_mtvec = v; break;
    case 0x340: g_mscratch = v; break;
    case 0x341: g_mepc = v; break;
    case 0x342: g_mcause = v; break;
    case 0x343: g_mtval = v; break;
    case 0x344: g_mip = v; break;
    case 0x3A0: g_pmpcfg0 = v; break;
    case 0x3B0: g_pmpaddr0 = v; break;
    default: break;
    }
}

static void take_trap(uint64_t cause, uint64_t tval, uint64_t epc)
{
    g_mepc = epc;
    g_mcause = cause;
    g_mtval = tval;
    {
        uint64_t mie = g_mstatus & MSTATUS_MIE;
        g_mstatus = (g_mstatus & ~(MSTATUS_MIE | MSTATUS_MPIE | 0x1800ull)) |
                    ((uint64_t)g_priv << 11);
        if (mie)
            g_mstatus |= MSTATUS_MPIE;
    }
    g_priv = 3;
    if (g_trace)
        fprintf(stderr, "[trap] cause=0x%llx epc=0x%llx mtvec=0x%llx priv=%d "
                        "mstatus=0x%llx mie=0x%llx mip=0x%llx "
                        "mtime=%llu mtimecmp=%llu\n",
                (unsigned long long)cause, (unsigned long long)epc,
                (unsigned long long)g_mtvec, g_priv,
                (unsigned long long)g_mstatus, (unsigned long long)g_mie,
                (unsigned long long)g_mip,
                (unsigned long long)g_mtime, (unsigned long long)g_mtimecmp);
    g_pc = g_mtvec & ~1ull;   /* xarch 指令 2 字节对齐 */
    g_traps++;
}

static void check_irq(void)
{
    if ((g_mip & 0x80) && (g_mie & 0x80) && (g_mstatus & MSTATUS_MIE))
        take_trap(0x8000000000000007ull, 0, g_pc);
}

/* ---------------- 指令执行 ----------------
 * step() 执行一条指令：
 *   - 有前缀：先读 factor，再按后半字低 2 位判断 RVC/32 位；
 *   - 无前缀（P1-RV）：直接按低 2 位判断；
 *   - 分支/jal/jalr 修改 g_pc；非法编码走 take_trap(cause=2)；
 *   - 数据访问错误走 data_fault(cause=5/7)。
 */
static int64_t sext(uint64_t v, int bits)
{
    uint64_t m = 1ull << (bits - 1);
    return (int64_t)((v ^ m) - m);
}

/* ---------------- 16 位压缩指令（RV64C 整数子集） ---------------- *
 *
 * xarch 中前缀 + RVC 共 4 字节（2 字节 factor + 2 字节压缩指令），
 * 无前缀模式下 RVC 为 2 字节。浮点压缩指令按非法指令处理。
 * ----------------------------------------------------------------- */
static int64_t rvc_imm6(uint16_t c)
{
    uint32_t v = ((((uint32_t)c >> 12) & 1u) << 5) |
                 (((uint32_t)c >> 2) & 0x1Fu);
    return sext(v, 6);
}

/* 执行一条 RV64C 整数压缩指令；保留编码/浮点编码进入 guest trap(cause=2)。
 * 与 xarch-sim 的 exec_rvc 保持同一解码规则。 */
static void exec_rvc(uint16_t c, uint64_t pc, uint64_t total)
{
    uint32_t op = c & 3u;
    uint32_t f3 = ((uint32_t)c >> 13) & 7u;
    uint32_t rd = ((uint32_t)c >> 7) & 0x1Fu;
    uint32_t rs2 = ((uint32_t)c >> 2) & 0x1Fu;
    uint32_t rdp = (((uint32_t)c >> 2) & 7u) + 8u;   /* CIW/CL/CS：bits 4:2 */
    uint32_t rdpc = (((uint32_t)c >> 7) & 7u) + 8u;  /* CA/CB：bits 9:7 */
    uint32_t rs1p = (((uint32_t)c >> 7) & 7u) + 8u;
    uint64_t next = pc + total;

    switch (op) {
    case 0: /* quadrant 0 */
        switch (f3) {
        case 0: { /* C.ADDI4SPN */
            uint32_t imm = ((((uint32_t)c >> 11) & 3u) << 4) |
                           ((((uint32_t)c >> 7) & 0xFu) << 6) |
                           ((((uint32_t)c >> 6) & 1u) << 2) |
                           ((((uint32_t)c >> 5) & 1u) << 3);
            if (imm == 0) {
                take_trap(2, c, pc);
                return;
            }
            g_x[rdp] = g_x[2] + imm;
            break;
        }
        case 2: { /* C.LW */
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 6) & 1u) << 2) |
                           ((((uint32_t)c >> 5) & 1u) << 6);
            { uint64_t v = rd32(g_x[rs1p] + imm); if (!g_mem_fault) g_x[rdp] = (uint64_t)(int64_t)(int32_t)v; }
            break;
        }
        case 3: { /* C.LD */
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 5) & 3u) << 6);
            { uint64_t v = rd64(g_x[rs1p] + imm); if (!g_mem_fault) g_x[rdp] = v; }
            break;
        }
        case 6: { /* C.SW */
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 6) & 1u) << 2) |
                           ((((uint32_t)c >> 5) & 1u) << 6);
            wr32(g_x[rs1p] + imm, (uint32_t)g_x[rdp]);
            break;
        }
        case 7: { /* C.SD */
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 5) & 3u) << 6);
            wr64(g_x[rs1p] + imm, g_x[rdp]);
            break;
        }
        default:
            take_trap(2, c, pc);
            return;
        }
        break;

    case 1: /* quadrant 1 */
        switch (f3) {
        case 0: { /* C.NOP / C.ADDI */
            int64_t imm = rvc_imm6(c);
            if (rd != 0)
                g_x[rd] += (uint64_t)imm;
            break;
        }
        case 1: { /* C.ADDIW (RV64) */
            int64_t imm = rvc_imm6(c);
            if (rd == 0) {
                take_trap(2, c, pc);
                return;
            }
            g_x[rd] = (uint64_t)(int64_t)(int32_t)
                        (uint32_t)(g_x[rd] + (uint64_t)imm);
            break;
        }
        case 2: { /* C.LI */
            if (rd == 0) {
                take_trap(2, c, pc);
                return;
            }
            g_x[rd] = (uint64_t)rvc_imm6(c);
            break;
        }
        case 3: { /* C.ADDI16SP / C.LUI */
            if (rd == 2) {
                int64_t imm = sext(((((uint32_t)c >> 12) & 1u) << 9) |
                                   ((((uint32_t)c >> 6) & 1u) << 4) |
                                   ((((uint32_t)c >> 5) & 1u) << 6) |
                                   ((((uint32_t)c >> 3) & 3u) << 7) |
                                   ((((uint32_t)c >> 2) & 1u) << 5), 10);
                if (imm == 0) {
                    take_trap(2, c, pc);
                    return;
                }
                g_x[2] += (uint64_t)imm;
            } else if (rd != 0) {
                g_x[rd] = (uint64_t)sext(((((uint32_t)c >> 12) & 1u) << 17) |
                                         ((((uint32_t)c >> 2) & 0x1Fu) << 12),
                                         18);
            } else {
                take_trap(2, c, pc);
                return;
            }
            break;
        }
        case 4: { /* 移位 / 逻辑 / 32 位算术 */
            uint32_t f2 = ((uint32_t)c >> 10) & 3u;
            if (f2 == 0 || f2 == 1) { /* C.SRLI / C.SRAI */
                uint32_t shamt = ((((uint32_t)c >> 12) & 1u) << 5) |
                                 (((uint32_t)c >> 2) & 0x1Fu);
                g_x[rdpc] = (f2 == 0) ? (g_x[rdpc] >> shamt)
                                      : (uint64_t)((int64_t)g_x[rdpc] >> shamt);
            } else if (f2 == 2) { /* C.ANDI */
                g_x[rdpc] &= (uint64_t)rvc_imm6(c);
            } else { /* f2 == 3：SUB/XOR/OR/AND 或 SUBW/ADDW */
                uint32_t rs2p = ((((uint32_t)c >> 2) & 7u) + 8u);
                uint32_t f2b = ((uint32_t)c >> 5) & 3u;
                if ((((uint32_t)c >> 12) & 1u) == 0) {
                    switch (f2b) {
                    case 0: g_x[rdpc] -= g_x[rs2p]; break;   /* c.sub */
                    case 1: g_x[rdpc] ^= g_x[rs2p]; break;   /* c.xor */
                    case 2: g_x[rdpc] |= g_x[rs2p]; break;   /* c.or */
                    default: g_x[rdpc] &= g_x[rs2p]; break;  /* c.and */
                    }
                } else {
                    if (f2b == 0)                            /* c.subw */
                        g_x[rdpc] = (uint64_t)(int64_t)(int32_t)
                            (uint32_t)(g_x[rdpc] - g_x[rs2p]);
                    else if (f2b == 1)                       /* c.addw */
                        g_x[rdpc] = (uint64_t)(int64_t)(int32_t)
                            (uint32_t)(g_x[rdpc] + g_x[rs2p]);
                    else {
                        take_trap(2, c, pc);
                        return;
                    }
                }
            }
            break;
        }
        case 5: { /* C.J */
            uint32_t v = ((((uint32_t)c >> 12) & 1u) << 11) |
                         ((((uint32_t)c >> 11) & 1u) << 4) |
                         ((((uint32_t)c >> 9) & 3u) << 8) |
                         ((((uint32_t)c >> 8) & 1u) << 10) |
                         ((((uint32_t)c >> 7) & 1u) << 6) |
                         ((((uint32_t)c >> 6) & 1u) << 7) |
                         ((((uint32_t)c >> 3) & 7u) << 1) |
                         ((((uint32_t)c >> 2) & 1u) << 5);
            next = pc + (uint64_t)sext(v, 12);
            break;
        }
        case 6:   /* C.BEQZ */
        case 7: { /* C.BNEZ */
            uint32_t v = ((((uint32_t)c >> 12) & 1u) << 8) |
                         ((((uint32_t)c >> 10) & 3u) << 3) |
                         ((((uint32_t)c >> 5) & 3u) << 6) |
                         ((((uint32_t)c >> 3) & 3u) << 1) |
                         ((((uint32_t)c >> 2) & 1u) << 5);
            int zero = (g_x[rs1p] == 0);
            if ((f3 == 6 && zero) || (f3 == 7 && !zero))
                next = pc + (uint64_t)sext(v, 9);
            break;
        }
        }
        break;

    case 2: /* quadrant 2 */
        switch (f3) {
        case 0: { /* C.SLLI */
            uint32_t shamt = ((((uint32_t)c >> 12) & 1u) << 5) |
                             (((uint32_t)c >> 2) & 0x1Fu);
            if (rd != 0)
                g_x[rd] <<= shamt;
            break;
        }
        case 2: { /* C.LWSP */
            uint32_t imm = ((((uint32_t)c >> 12) & 1u) << 5) |
                           ((((uint32_t)c >> 4) & 7u) << 2) |
                           ((((uint32_t)c >> 2) & 3u) << 6);
            if (rd == 0) {
                take_trap(2, c, pc);
                return;
            }
            { uint64_t v = rd32(g_x[2] + imm); if (!g_mem_fault) g_x[rd] = (uint64_t)(int64_t)(int32_t)v; }
            break;
        }
        case 3: { /* C.LDSP */
            uint32_t imm = ((((uint32_t)c >> 12) & 1u) << 5) |
                           ((((uint32_t)c >> 5) & 3u) << 3) |
                           ((((uint32_t)c >> 2) & 7u) << 6);
            if (rd == 0) {
                take_trap(2, c, pc);
                return;
            }
            { uint64_t v = rd64(g_x[2] + imm); if (!g_mem_fault) g_x[rd] = v; }
            break;
        }
        case 4: {
            uint32_t rs1 = rd;
            uint32_t rs2v = rs2;
            if ((((uint32_t)c >> 12) & 1u) == 0) {
                if (rs2v == 0) {            /* C.JR */
                    if (rs1 == 0) {
                        take_trap(2, c, pc);
                        return;
                    }
                    next = g_x[rs1] & ~1ull;
                } else {                    /* C.MV */
                    if (rs1 == 0) {
                        take_trap(2, c, pc);
                        return;
                    }
                    g_x[rs1] = g_x[rs2v];
                }
            } else {
                if (rs1 == 0 && rs2v == 0) { /* C.EBREAK */
                    take_trap(3, 0, pc);
                    return;
                } else if (rs2v == 0) {      /* C.JALR */
                    if (rs1 == 0) {
                        take_trap(2, c, pc);
                        return;
                    }
                    next = g_x[rs1] & ~1ull;
                    g_x[1] = pc + total;
                } else {                     /* C.ADD */
                    g_x[rs1] += g_x[rs2v];
                }
            }
            break;
        }
        case 6: { /* C.SWSP */
            uint32_t imm = ((((uint32_t)c >> 9) & 0xFu) << 2) |
                           ((((uint32_t)c >> 7) & 3u) << 6);
            wr32(g_x[2] + imm, (uint32_t)g_x[rs2]);
            break;
        }
        case 7: { /* C.SDSP */
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 7) & 7u) << 6);
            wr64(g_x[2] + imm, g_x[rs2]);
            break;
        }
        default:
            take_trap(2, c, pc);
            return;
        }
        break;

    default:
        take_trap(2, c, pc);
        return;
    }

    if (g_mem_fault) {
        g_mem_fault = 0;
        return;
    }
    g_x[0] = 0;
    g_pc = next;
}

/* 取指/译码/执行一条指令。g_pc 在函数内推进；分支目标直接写 g_pc。
 * 非法指令/非法 CSR/非法 RVC 进入 take_trap(2)，数据访问错误进入 cause=5/7。 */
static void step(void)
{
    uint16_t fac = 0;
    uint16_t half;
    uint32_t insn;
    uint64_t pc = g_pc;
    uint32_t op, rd, rs1, rs2, f3, f7;
    uint64_t a, b, next;
    int len = 4;

    if (g_prefix) {
        fac = rd16(pc);
        half = rd16(pc + 2);
        if ((half & 3u) != 3u) {        /* RVC：2 字节压缩指令 + 前缀 */
            g_rvc++;
            if (g_trace)
                fprintf(stderr, "pc=0x%llx fac=0x%04x insn=0x%04x (RVC)\n",
                        (unsigned long long)pc, (unsigned)fac,
                        (unsigned)half);
            exec_rvc(half, pc, 4);
            return;
        }
        insn = rd32(pc + 2);
        len = 6;
    } else {
        half = rd16(pc);
        if ((half & 3u) != 3u) {        /* P1-RV 下的 RVC：2 字节指令 */
            g_rvc++;
            if (g_trace)
                fprintf(stderr, "pc=0x%llx insn=0x%04x (RVC)\n",
                        (unsigned long long)pc, (unsigned)half);
            exec_rvc(half, pc, 2);
            return;
        }
        insn = rd32(pc);
    }
    next = pc + (uint64_t)len;
    op = insn & 0x7F;
    rd = (insn >> 7) & 0x1F;
    f3 = (insn >> 12) & 0x7;
    rs1 = (insn >> 15) & 0x1F;
    rs2 = (insn >> 20) & 0x1F;
    f7 = insn >> 25;

    if (g_trace) {
        if (g_prefix)
            fprintf(stderr, "pc=0x%llx fac=0x%04x insn=0x%08x\n",
                    (unsigned long long)pc, (unsigned)fac, insn);
        else
            fprintf(stderr, "pc=0x%llx insn=0x%08x\n",
                    (unsigned long long)pc, insn);
    }

    switch (op) {
    case 0x37: /* lui */
        g_x[rd] = (uint64_t)(int64_t)(int32_t)(insn & 0xFFFFF000u);
        break;
    case 0x17: /* auipc */
        g_x[rd] = pc + (uint64_t)(int64_t)(int32_t)(insn & 0xFFFFF000u);
        break;
    case 0x6F: { /* jal */
        int64_t imm = sext((((uint64_t)insn >> 31) & 1) << 20 |
                           (((uint64_t)insn >> 21) & 0x3FF) << 1 |
                           (((uint64_t)insn >> 20) & 1) << 11 |
                           (((uint64_t)insn >> 12) & 0xFF) << 12, 21);
        g_x[rd] = next;
        next = pc + (uint64_t)imm;
        break;
    }
    case 0x67: { /* jalr */
        int64_t imm = sext(insn >> 20, 12);
        uint64_t t = (g_x[rs1] + (uint64_t)imm) & ~1ull;
        g_x[rd] = next;
        next = t;
        break;
    }
    case 0x63: { /* branch */
        int64_t imm = sext((((uint64_t)insn >> 31) & 1) << 12 |
                           (((uint64_t)insn >> 25) & 0x3F) << 5 |
                           (((uint64_t)insn >> 8) & 0xF) << 1 |
                           (((uint64_t)insn >> 7) & 1) << 11, 13);
        int taken = 0;
        switch (f3) {
        case 0: taken = g_x[rs1] == g_x[rs2]; break;
        case 1: taken = g_x[rs1] != g_x[rs2]; break;
        case 4: taken = (int64_t)g_x[rs1] < (int64_t)g_x[rs2]; break;
        case 5: taken = (int64_t)g_x[rs1] >= (int64_t)g_x[rs2]; break;
        case 6: taken = g_x[rs1] < g_x[rs2]; break;
        case 7: taken = g_x[rs1] >= g_x[rs2]; break;
        default:
            take_trap(2, insn, pc);
            return;
        }
        if (taken)
            next = pc + (uint64_t)imm;
        break;
    }
    case 0x03: { /* load */
        int64_t imm = sext(insn >> 20, 12);
        uint64_t addr = g_x[rs1] + (uint64_t)imm;
        switch (f3) {
        case 0: { uint64_t v = rd8(addr); if (!g_mem_fault) g_x[rd] = (uint64_t)(int64_t)(int8_t)v; break; }
        case 1: { uint64_t v = rd16(addr); if (!g_mem_fault) g_x[rd] = (uint64_t)(int64_t)(int16_t)v; break; }
        case 2: { uint64_t v = rd32(addr); if (!g_mem_fault) g_x[rd] = (uint64_t)(int64_t)(int32_t)v; break; }
        case 3: { uint64_t v = rd64(addr); if (!g_mem_fault) g_x[rd] = v; break; }
        case 4: { uint64_t v = rd8(addr); if (!g_mem_fault) g_x[rd] = v; break; }
        case 5: { uint64_t v = rd16(addr); if (!g_mem_fault) g_x[rd] = v; break; }
        case 6: { uint64_t v = rd32(addr); if (!g_mem_fault) g_x[rd] = v; break; }
        default:
            take_trap(2, insn, pc);
            return;
        }
        break;
    }
    case 0x23: { /* store */
        int64_t imm = sext((((uint64_t)insn >> 25) << 5) |
                           ((insn >> 7) & 0x1F), 12);
        uint64_t addr = g_x[rs1] + (uint64_t)imm;
        switch (f3) {
        case 0: wr8(addr, (uint8_t)g_x[rs2]); break;
        case 1: wr16(addr, (uint16_t)g_x[rs2]); break;
        case 2: wr32(addr, (uint32_t)g_x[rs2]); break;
        case 3: wr64(addr, g_x[rs2]); break;
        default:
            take_trap(2, insn, pc);
            return;
        }
        break;
    }
    case 0x13: { /* OP-IMM */
        int64_t imm = sext(insn >> 20, 12);
        a = g_x[rs1];
        switch (f3) {
        case 0: g_x[rd] = a + (uint64_t)imm; break;
        case 1: g_x[rd] = a << ((uint64_t)imm & 63); break;
        case 2: g_x[rd] = (uint64_t)((int64_t)a < imm); break;
        case 3: g_x[rd] = a < (uint64_t)imm; break;
        case 4: g_x[rd] = a ^ (uint64_t)imm; break;
        case 5: g_x[rd] = (f7 & 0x20) ? (uint64_t)((int64_t)a >> (imm & 63))
                                     : (a >> (imm & 63)); break;
        case 6: g_x[rd] = a | (uint64_t)imm; break;
        case 7: g_x[rd] = a & (uint64_t)imm; break;
        }
        break;
    }
    case 0x1B: { /* OP-IMM-32 */
        int64_t imm = sext(insn >> 20, 12);
        a = g_x[rs1];
        switch (f3) {
        case 0: g_x[rd] = (uint64_t)(int64_t)(int32_t)(a + (uint64_t)imm); break;
        case 1: g_x[rd] = (uint64_t)(int64_t)(int32_t)
                    ((uint32_t)a << ((uint32_t)imm & 31)); break;
        case 5:
            if (f7 & 0x20)
                g_x[rd] = (uint64_t)(int64_t)((int32_t)a >> ((uint32_t)imm & 31));
            else
                g_x[rd] = (uint64_t)(int64_t)((uint32_t)a >> ((uint32_t)imm & 31));
            break;
        default:
            take_trap(2, insn, pc);
            return;
        }
        break;
    }
    case 0x33: { /* OP */
        a = g_x[rs1]; b = g_x[rs2];
        if (f7 == 0x01) {
            switch (f3) {
            case 0: g_x[rd] = a * b; break;
            case 1: g_x[rd] = (uint64_t)(((int128_t)(int64_t)a *
                                         (int128_t)(int64_t)b) >> 64); break;
            case 2: g_x[rd] = (uint64_t)(((int128_t)(int64_t)a *
                                         (uint128_t)b) >> 64); break;
            case 3: g_x[rd] = (uint64_t)(((uint128_t)a * (uint128_t)b) >> 64); break;
            case 4: g_x[rd] = (b == 0) ? ~0ull :
                        (a == 0x8000000000000000ull && b == ~0ull ? a :
                         (uint64_t)((int64_t)a / (int64_t)b)); break;
            case 5: g_x[rd] = (b == 0) ? ~0ull : a / b; break;
            case 6: g_x[rd] = (b == 0) ? a :
                        (a == 0x8000000000000000ull && b == ~0ull ? 0 :
                         (uint64_t)((int64_t)a % (int64_t)b)); break;
            case 7: g_x[rd] = (b == 0) ? a : a % b; break;
            }
        } else {
            switch (f3) {
            case 0: g_x[rd] = (f7 & 0x20) ? a - b : a + b; break;
            case 1: g_x[rd] = a << (b & 63); break;
            case 2: g_x[rd] = (uint64_t)((int64_t)a < (int64_t)b); break;
            case 3: g_x[rd] = a < b; break;
            case 4: g_x[rd] = a ^ b; break;
            case 5: g_x[rd] = (f7 & 0x20) ? (uint64_t)((int64_t)a >> (b & 63))
                                         : (a >> (b & 63)); break;
            case 6: g_x[rd] = a | b; break;
            case 7: g_x[rd] = a & b; break;
            }
        }
        break;
    }
    case 0x3B: { /* OP-32 */
        a = g_x[rs1]; b = g_x[rs2];
        if (f7 == 0x01) {
            switch (f3) {
            case 0: g_x[rd] = (uint64_t)(int64_t)(int32_t)(a * b); break;
            case 4: {
                uint32_t a32 = (uint32_t)a, b32 = (uint32_t)b;
                uint32_t r = (b32 == 0) ? UINT32_MAX :
                    ((int32_t)a32 == INT32_MIN && (int32_t)b32 == -1 ?
                     (uint32_t)INT32_MIN : (uint32_t)((int32_t)a32 / (int32_t)b32));
                g_x[rd] = (uint64_t)(int64_t)(int32_t)r;
                break;
            }
            case 5: {
                uint32_t a32 = (uint32_t)a, b32 = (uint32_t)b;
                uint32_t r = (b32 == 0) ? UINT32_MAX : (a32 / b32);
                g_x[rd] = (uint64_t)(int64_t)(int32_t)r;
                break;
            }
            case 6: {
                uint32_t a32 = (uint32_t)a, b32 = (uint32_t)b;
                uint32_t r = (b32 == 0) ? a32 :
                    ((int32_t)a32 == INT32_MIN && (int32_t)b32 == -1 ?
                     0u : (uint32_t)((int32_t)a32 % (int32_t)b32));
                g_x[rd] = (uint64_t)(int64_t)(int32_t)r;
                break;
            }
            case 7: {
                uint32_t a32 = (uint32_t)a, b32 = (uint32_t)b;
                uint32_t r = (b32 == 0) ? a32 : (a32 % b32);
                g_x[rd] = (uint64_t)(int64_t)(int32_t)r;
                break;
            }
            default:
                take_trap(2, insn, pc);
                return;
            }
        } else {
            switch (f3) {
            case 0: g_x[rd] = (uint64_t)(int64_t)(int32_t)((f7 & 0x20) ? a - b : a + b); break;
            case 1: g_x[rd] = (uint64_t)(int64_t)(int32_t)((uint32_t)a << (b & 31)); break;
            case 5:
                if (f7 & 0x20)
                    g_x[rd] = (uint64_t)(int64_t)((int32_t)a >> (b & 31));
                else
                    g_x[rd] = (uint64_t)(int64_t)((uint32_t)a >> (b & 31));
                break;
            default:
                take_trap(2, insn, pc);
                return;
            }
        }
        break;
    }
    case 0x2F: { /* A：lr/sc/amo（单 hart，忽略 aq/rl） */
        uint32_t f5 = insn >> 27;
        uint64_t addr = g_x[rs1];
        if (f3 == 2) {
            uint32_t old = rd32(addr);
            uint32_t s, nv;
            if (g_mem_fault)
                break;
            s = (uint32_t)g_x[rs2];
            if (f5 == 2) {          /* lr.w */
                g_x[rd] = (uint64_t)(int64_t)(int32_t)old;
                g_resv_valid = 1;
                g_resv_addr = addr;
                break;
            }
            if (f5 == 3) {          /* sc.w */
                int ok = g_resv_valid && g_resv_addr == addr;
                if (ok)
                    wr32(addr, s);
                if (!g_mem_fault)
                    g_x[rd] = ok ? 0 : 1;
                g_resv_valid = 0;
                break;
            }
            switch (f5) {
            case 0x00: nv = old + s; break;
            case 0x01: nv = s; break;
            case 0x04: nv = old ^ s; break;
            case 0x08: nv = old | s; break;
            case 0x0C: nv = old & s; break;
            case 0x10: nv = ((int32_t)old < (int32_t)s) ? old : s; break;
            case 0x14: nv = ((int32_t)old > (int32_t)s) ? old : s; break;
            case 0x18: nv = (old < s) ? old : s; break;
            case 0x1C: nv = (old > s) ? old : s; break;
            default: take_trap(2, insn, pc); return;
            }
            wr32(addr, nv);
            if (!g_mem_fault)
                g_x[rd] = (uint64_t)(int64_t)(int32_t)old;
        } else if (f3 == 3) {
            uint64_t old = rd64(addr);
            uint64_t s, nv;
            if (g_mem_fault)
                break;
            s = g_x[rs2];
            if (f5 == 2) {          /* lr.d */
                g_x[rd] = old;
                g_resv_valid = 1;
                g_resv_addr = addr;
                break;
            }
            if (f5 == 3) {          /* sc.d */
                int ok = g_resv_valid && g_resv_addr == addr;
                if (ok)
                    wr64(addr, s);
                if (!g_mem_fault)
                    g_x[rd] = ok ? 0 : 1;
                g_resv_valid = 0;
                break;
            }
            switch (f5) {
            case 0x00: nv = old + s; break;
            case 0x01: nv = s; break;
            case 0x04: nv = old ^ s; break;
            case 0x08: nv = old | s; break;
            case 0x0C: nv = old & s; break;
            case 0x10: nv = ((int64_t)old < (int64_t)s) ? old : s; break;
            case 0x14: nv = ((int64_t)old > (int64_t)s) ? old : s; break;
            case 0x18: nv = (old < s) ? old : s; break;
            case 0x1C: nv = (old > s) ? old : s; break;
            default: take_trap(2, insn, pc); return;
            }
            wr64(addr, nv);
            if (!g_mem_fault)
                g_x[rd] = old;
        } else {
            take_trap(2, insn, pc);
            return;
        }
        break;
    }
    case 0x0F: /* fence */
        break;
    case 0x73: { /* SYSTEM */
        uint32_t csr = insn >> 20;
        uint64_t old;
        if (f3 == 0) {
            if (csr == 0x000) {
                take_trap(g_priv == 0 ? 8 : 11, 0, pc);
                return;
            }
            if (csr == 0x001) { /* ebreak */
                take_trap(3, 0, pc);
                return;
            }
            if (csr == 0x302) { /* mret */
                uint64_t mpie;
                if (g_priv == 0) {
                    take_trap(2, insn, pc);
                    return;
                }
                g_priv = (int)((g_mstatus >> 11) & 3);
                g_mstatus &= ~0x1800ull;
                mpie = (g_mstatus & MSTATUS_MPIE) ? MSTATUS_MIE : 0;
                g_mstatus = (g_mstatus & ~MSTATUS_MIE) | mpie | MSTATUS_MPIE;
                if (g_trace)
                    fprintf(stderr, "[mret] -> 0x%llx priv=%d mstatus=0x%llx\n",
                            (unsigned long long)g_mepc, g_priv,
                            (unsigned long long)g_mstatus);
                g_pc = g_mepc;
                return;
            }
            if (csr == 0x105) { /* wfi */
                if (!(g_mip & 0x80) && g_mtimecmp != ~0ull) {
                    g_mtime = g_mtimecmp;
                    g_mip |= 0x80;
                }
            }
            break;
        }
        if (g_priv == 0) {
            take_trap(2, insn, pc);
            return;
        }
        old = csr_read(csr);
        if (f3 == 1) {          /* csrrw */
            csr_write(csr, g_x[rs1]);
            g_x[rd] = old;
        } else if (f3 == 2) {   /* csrrs */
            if (rs1 != 0)
                csr_write(csr, old | g_x[rs1]);
            g_x[rd] = old;
        } else if (f3 == 3) {   /* csrrc */
            if (rs1 != 0)
                csr_write(csr, old & ~g_x[rs1]);
            g_x[rd] = old;
        } else if (f3 == 5) {   /* csrrwi */
            csr_write(csr, rs1);            /* rs1 字段即 uimm */
            g_x[rd] = old;
        } else if (f3 == 6) {   /* csrrsi */
            if (rs1 != 0)
                csr_write(csr, old | rs1);
            g_x[rd] = old;
        } else if (f3 == 7) {   /* csrrci */
            if (rs1 != 0)
                csr_write(csr, old & ~(uint64_t)rs1);
            g_x[rd] = old;
        } else {
            take_trap(2, insn, pc);
            return;
        }
        break;
    }
    default:
        take_trap(2, insn, pc);
        return;
    }

    if (g_mem_fault) {
        g_mem_fault = 0;
        return;
    }
    g_x[0] = 0;
    g_pc = next;
}

/* ---------------- ELF 加载与运行 ----------------
 * 仅接受 xarch ET_EXEC；校验后把 PT_LOAD 复制到 g_mem，BSS 清零。
 * 与 xarch-sim 不同，这里不建立宿主符号表，也不处理动态依赖。
 */
static void load_elf(const char *path)

{
    size_t fsize = 0;
    uint8_t *file = read_file(path, &fsize);
    Elf64_Ehdr *eh;
    Elf64_Phdr *phdrs;
    const char *verr;
    size_t i;

    if (fsize < sizeof(Elf64_Ehdr) || memcmp(file, ELFMAG, SELFMAG) != 0)
        die("not an ELF file");
    eh = (Elf64_Ehdr *)file;
    if (eh->e_type != ET_EXEC || eh->e_machine != EM_XARCH)
        die("expects an xarch ET_EXEC");
    verr = xarch_elf_validate(file, fsize);
    if (verr != NULL)
        die(verr);
    g_prefix = !(eh->e_flags & EF_XARCH_NO_PREFIX);
    g_pc = eh->e_entry;
    g_mem = xmalloc(MEM_SIZE);
    memset(g_mem, 0, MEM_SIZE);
    phdrs = xarch_elf_phdr_table(file, eh);
    if (eh->e_phnum != 0 && phdrs == NULL)
        die("out of memory");
    for (i = 0; i < eh->e_phnum; i++) {
        Elf64_Phdr *ph = &phdrs[i];
        if (ph->p_type != PT_LOAD)
            continue;
        if (ph->p_offset > fsize || ph->p_filesz > fsize - ph->p_offset)
            die("bad PT_LOAD range");
        if (ph->p_vaddr > MEM_SIZE || ph->p_memsz > MEM_SIZE - ph->p_vaddr)
            die("kernel does not fit in RAM");
        if (ph->p_filesz > 0)
            memcpy(g_mem + ph->p_vaddr, file + ph->p_offset,
                   (size_t)ph->p_filesz);
        if (ph->p_memsz > ph->p_filesz)
            memset(g_mem + ph->p_vaddr + ph->p_filesz, 0,
                   (size_t)(ph->p_memsz - ph->p_filesz));
    }
    free(file);
}

static void usage(void)
{
    printf("usage: xarch-fsim [-h|--help] [-v|--version]\n"
           "       [--trace] [--stats] [--dump-regs] [--max-steps=N]\n"
           "       [--input STRING] [--console] [--oslog FILE] [--oslog-echo]\n"
           "       KERNEL.elf\n");
}

/* ---------------- 诊断与入口 ----------------
 * dump_registers/print_run_stats 用于 --dump-regs/--stats；
 * mkdir_parents 支持 --oslog 自动创建父目录；
 * main 解析选项、加载内核并运行“定时器中断 + step”主循环。
 */
static void dump_registers(void)
{
    int i;
    for (i = 0; i < 32; i++)
        fprintf(stderr, "x%-2d = 0x%016llx\n", i,
                (unsigned long long)g_x[i]);
    fprintf(stderr, "pc  = 0x%016llx\n", (unsigned long long)g_pc);
    fprintf(stderr, "priv=%d mstatus=0x%llx mie=0x%llx mip=0x%llx "
                    "mepc=0x%llx mcause=0x%llx mtval=0x%llx\n",
            g_priv, (unsigned long long)g_mstatus,
            (unsigned long long)g_mie, (unsigned long long)g_mip,
            (unsigned long long)g_mepc, (unsigned long long)g_mcause,
            (unsigned long long)g_mtval);
}

static void print_run_stats(void)
{
    fprintf(stderr,
            "xarch-fsim: stats insns=%llu rvc=%llu traps=%llu uart=%llu pc=0x%llx\n",
            (unsigned long long)g_steps,
            (unsigned long long)g_rvc,
            (unsigned long long)g_traps,
            (unsigned long long)g_uart_out,
            (unsigned long long)g_pc);
}

/* 为 --oslog 路径创建父目录（等价于逐级 mkdir -p）。 */
static int mkdir_parents(const char *path)
{
    char buf[4096];
    size_t n = strlen(path);
    size_t i;

    if (n == 0 || n >= sizeof(buf))
        return -1;
    memcpy(buf, path, n + 1);
    for (i = 1; i < n; i++) {
        if (buf[i] == '/') {
            buf[i] = '\0';
            if (mkdir(buf, 0777) != 0 && errno != EEXIST)
                return -1;
            buf[i] = '/';
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *kernel = NULL;
    int i;

    /* 解析 CLI：--console 用 stdin 交互；--input 用脚本字符串注入 UART；
     * --oslog 打开日志文件（自动创建父目录）。最后一个非选项参数是内核 ELF。 */
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--trace") == 0) {
            g_trace = 1;
        } else if (strcmp(a, "--stats") == 0) {
            g_show_stats = 1;
        } else if (strcmp(a, "--dump-regs") == 0) {
            g_dump_regs = 1;
        } else if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            usage();
            return 0;
        } else if (strcmp(a, "--version") == 0 || strcmp(a, "-v") == 0) {
            printf("xarch-fsim (xarch-toolchain) %s (full-system)\n",
                   XARCH_FULL_VERSION);
            return 0;
        } else if (strncmp(a, "--max-steps=", 12) == 0) {
            g_max_steps = strtoull(a + 12, NULL, 0);
        } else if (strcmp(a, "--console") == 0) {
            g_console = 1;
        } else if (strcmp(a, "--oslog") == 0 && i + 1 < argc) {
            const char *oslog_path = argv[++i];
            if (mkdir_parents(oslog_path) != 0) {
                perror(oslog_path);
                return 1;
            }
            g_oslog = fopen(oslog_path, "w");
            if (g_oslog == NULL) {
                perror("oslog");
                return 1;
            }
        } else if (strcmp(a, "--oslog-echo") == 0) {
            g_oslog_echo = 1;
        } else if (strcmp(a, "--input") == 0 && i + 1 < argc) {
            g_uart_in = argv[++i];
            g_uart_pos = 0;
        } else if (a[0] == '-') {
            fprintf(stderr, "xarch-fsim: unknown option: %s\n", a);
            usage();
            return 1;
        } else {
            kernel = a;
        }
    }
    if (kernel == NULL) {
        usage();
        return 1;
    }

    /* 主循环：每次迭代先检查定时器中断，再执行一条指令；
     * mtime 每步递增，达到 mtimecmp 时置 mip.MTIP。
     * 正常 halt 返回 guest 退出码；步数耗尽返回 124（与 timeout 约定一致）。 */
    load_elf(kernel);
    while (!g_halt && g_steps < g_max_steps) {
        check_irq();
        if (g_halt)
            break;
        step();
        g_steps++;
        g_mtime++;
        if (g_mtime >= g_mtimecmp)
            g_mip |= 0x80;
        else
            g_mip &= ~0x80ull;
    }
    if (!g_halt) {
        fprintf(stderr, "xarch-fsim: step limit reached\n");
        if (g_dump_regs)
            dump_registers();
        if (g_show_stats)
            print_run_stats();
        if (g_oslog != NULL)
            fclose(g_oslog);
        return 124;
    }
    if (g_oslog != NULL)
        fclose(g_oslog);
    if (g_dump_regs)
        dump_registers();
    if (g_show_stats)
        print_run_stats();
    return g_exit;
}
