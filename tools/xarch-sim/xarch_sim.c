/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_sim.c — xarch / RV64 用户态进程级模拟器（C17）
 *
 * 模型：不模拟特权态/MMU；用一张 64 MiB 宿主内存代表 guest 地址空间，
 * 通过宿主 syscall 提供 Linux 风格进程环境。
 *
 * 支持：
 *   - ELF64 ET_EXEC（EM_XARCH 或 EM_RISCV），映射 PT_LOAD；
 *   - xarch 16-bit 前缀（自动跳过/记录）；P1-RV 无前缀模式；
 *   - RV64I + M：LUI/AUIPC/JAL/JALR/分支/load/store/ALU/W/M；
 *   - RV64A：lr/sc/amo（单 hart，忽略 aq/rl）；
 *   - RV64C 整数压缩指令，可与 32 位指令混排；
 *   - ECALL：exit/write/read/close/lseek/openat/... 等 syscall；
 *   - 动态模块：dlopen/dlsym/dlclose（.xarch.mod 内的 ET_REL 成员）；
 *   - 标准 ET_DYN 共享对象：DT_NEEDED 递归加载 + dynsym；
 *   - --trace/--stats/--dump-regs/--max-steps。
 *
 * 不支持：浮点/浮点压缩、特权态、信号、完整 mmap/brk、多 hart。
 */

#define _POSIX_C_SOURCE 200809L

#include <elf.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../common/xarch_log.h"
#include "../common/xarch_version.h"
#include "../common/xarch_elfcheck.h"

#define EM_XARCH 0x0A52u
#define EF_XARCH_NO_PREFIX 0x2u
#define MEM_SIZE (64u * 1024u * 1024u)

#define R_XARCH_32 1u
#define R_XARCH_64 2u
#define R_XARCH_BRANCH 16u
#define R_XARCH_JAL 17u
#define R_XARCH_PCREL_HI20 23u
#define R_XARCH_PCREL_LO12_I 24u
#define R_XARCH_HI20 26u
#define R_XARCH_LO12_I 27u
#define R_XARCH_LO12_S 28u
#define DT_NEEDED 1

__extension__ typedef __int128 int128_t;
__extension__ typedef unsigned __int128 uint128_t;

static uint8_t *g_mem;
static uint64_t g_x[32];
static uint64_t g_csrs[4096];   /* 进程级模拟器的简化 CSR 存储 */
static int g_resv_valid;
static uint64_t g_resv_addr;
static uint64_t g_pc;
static int g_prefix;
static int g_trace;
static uint64_t g_max_steps = 20000000u;
static int g_halt;
static int g_exit_code;
static const char *g_prog_argv[256];
static int g_prog_argc;
static FILE *g_files[64];

/* 动态模块：宿主可执行文件与 dlopen 加载的 .so 的符号/地址。 */
typedef struct {
    char *name;
    uint64_t addr;
} XSym;

static XSym *g_host_syms;
static size_t g_nhost_syms;
static size_t g_host_syms_cap;

typedef struct {
    char *path;
    uint64_t base;
    XSym *syms;
    size_t nsyms;
} XModule;

static XModule *g_modules;
static size_t g_nmodules;
static uint64_t g_module_bump = 0x80000;
static char g_dlerr[512];

typedef struct {
    uint64_t lo, hi;
} MappedRange;

static MappedRange *g_mapped_ranges;
static size_t g_nmapped_ranges;
static size_t g_capmapped_ranges;

/* 运行统计与诊断开关 */
static int g_show_stats;
static int g_dump_regs;
static uint64_t g_insn_count;
static uint64_t g_rvc_count;
static uint64_t g_syscall_count;
static uint64_t g_cur_pc;
static uint32_t g_cur_insn;
static int g_cur_is_rvc;
static int g_in_step;

static _Noreturn void die(const char *msg)
{
    fprintf(stderr, "xarch-sim: %s", msg);
    /* 指令执行期间的错误附带上 PC/指令字，便于定位非法编码。 */
    if (g_in_step) {
        if (g_cur_is_rvc)
            fprintf(stderr, " at pc=0x%llx insn=0x%04x (RVC)",
                    (unsigned long long)g_cur_pc, (unsigned)g_cur_insn);
        else
            fprintf(stderr, " at pc=0x%llx insn=0x%08x",
                    (unsigned long long)g_cur_pc, (unsigned)g_cur_insn);
    }
    fputc('\n', stderr);
    exit(1);
}

static _Noreturn void die2(const char *msg, const char *arg)
{
    fprintf(stderr, "xarch-sim: %s%s\n", msg, arg);
    exit(1);
}

static void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (p == NULL)
        die("out of memory");
    return p;
}

static void *xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (q == NULL)
        die("out of memory");
    return q;
}

static char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = xmalloc(n);
    memcpy(p, s, n);
    return p;
}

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
    p = xmalloc((size_t)sz);
    if (sz > 0 && fread(p, 1, (size_t)sz, f) != (size_t)sz)
        die("read failed");
    fclose(f);
    *out_size = (size_t)sz;
    return p;
}

/* ---------------- 内存模型 ----------------
 * g_mem 是一张 64 MiB 的宿主缓冲区，直接代表 guest 物理/虚拟地址空间
 * （无 MMU）。所有访问都先经过 mem_check 做范围检查，越界直接 die。
 * mem 系列/store 系列负责小端读写；store 会更新 g_resv_valid（用于 lr/sc）。
 */
static void mem_check(uint64_t addr, uint64_t size)
{
    if (addr > MEM_SIZE || size > MEM_SIZE - addr)
        die("memory access out of bounds");
}

static uint8_t mem8(uint64_t addr)
{
    mem_check(addr, 1);
    return g_mem[addr];
}

static uint16_t mem16(uint64_t addr)
{
    mem_check(addr, 2);
    return (uint16_t)((uint16_t)g_mem[addr] |
                      ((uint16_t)g_mem[addr + 1] << 8));
}

static uint32_t mem32(uint64_t addr)
{
    mem_check(addr, 4);
    return (uint32_t)g_mem[addr] |
           ((uint32_t)g_mem[addr + 1] << 8) |
           ((uint32_t)g_mem[addr + 2] << 16) |
           ((uint32_t)g_mem[addr + 3] << 24);
}

static uint64_t mem64(uint64_t addr)
{
    uint64_t lo = mem32(addr);
    uint64_t hi = mem32(addr + 4);
    return lo | (hi << 32);
}

static void store8(uint64_t addr, uint8_t v)
{
    mem_check(addr, 1);
    g_mem[addr] = v;
}

static void store16(uint64_t addr, uint16_t v)
{
    mem_check(addr, 2);
    g_mem[addr] = (uint8_t)(v & 0xFF);
    g_mem[addr + 1] = (uint8_t)(v >> 8);
}

static void store32(uint64_t addr, uint32_t v)
{
    g_resv_valid = 0;
    mem_check(addr, 4);
    g_mem[addr] = (uint8_t)(v & 0xFF);
    g_mem[addr + 1] = (uint8_t)((v >> 8) & 0xFF);
    g_mem[addr + 2] = (uint8_t)((v >> 16) & 0xFF);
    g_mem[addr + 3] = (uint8_t)((v >> 24) & 0xFF);
}

static void store64(uint64_t addr, uint64_t v)
{
    store32(addr, (uint32_t)v);
    store32(addr + 4, (uint32_t)(v >> 32));
}

static int64_t sext(uint64_t v, int bits)
{
    uint64_t m = 1ULL << (bits - 1);
    return (int64_t)((v ^ m) - m);
}

/* ---------------- 立即数解码 ----------------
 * RISC-V 六种格式的立即数提取：I/S/B/U/J；sext 负责符号扩展。
 * 这些 helper 被 step() 的主 switch 与分支/jal 计算共用。
 */
static int64_t imm_i(uint32_t insn)
{
    return sext((uint64_t)(insn >> 20), 12);
}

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

static int64_t imm_u(uint32_t insn)
{
    return (int64_t)(int32_t)(insn & 0xFFFFF000u);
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

static uint64_t sext32(uint32_t v)
{
    return (uint64_t)(int64_t)(int32_t)v;
}

/* -------------------------------------------------------------------------
 * RV64C（压缩指令）解码
 *
 * 只实现整数子集；浮点压缩指令（C.FLD/C.FSD/C.FLW/C.FSW 等）按非法指令
 * 处理。C 指令与 32 位指令可自由混排：由低 2 位是否为 11 判定。
 * ------------------------------------------------------------------------- */
static int64_t rvc_imm6(uint16_t c)
{
    uint32_t v = ((((uint32_t)c >> 12) & 1u) << 5) |
                 (((uint32_t)c >> 2) & 0x1Fu);
    return sext(v, 6);
}

static int exec_rvc(uint16_t c, uint64_t pc, uint64_t total)
{
    uint32_t op = c & 3u;
    uint32_t f3 = ((uint32_t)c >> 13) & 7u;
    uint32_t rd = ((uint32_t)c >> 7) & 0x1Fu;
    uint32_t rs2 = ((uint32_t)c >> 2) & 0x1Fu;
    uint32_t rdp = (((uint32_t)c >> 2) & 7u) + 8u;   /* CIW/CL/CS：bits 4:2 */
    uint32_t rdpc = (((uint32_t)c >> 7) & 7u) + 8u;  /* CA/CB：bits 9:7 */
    uint32_t rs1p = (((uint32_t)c >> 7) & 7u) + 8u;
    uint64_t next = g_pc;   /* 取指后 g_pc 已指向顺序下一条 */

    g_rvc_count++;
    switch (op) {
    case 0: /* quadrant 0 */
        switch (f3) {
        case 0: { /* C.ADDI4SPN */
            uint32_t imm = ((((uint32_t)c >> 11) & 3u) << 4) |
                           ((((uint32_t)c >> 7) & 0xFu) << 6) |
                           ((((uint32_t)c >> 6) & 1u) << 2) |
                           ((((uint32_t)c >> 5) & 1u) << 3);
            if (imm == 0)
                die("illegal RVC: c.addi4spn with zero immediate");
            g_x[rdp] = g_x[2] + imm;
            break;
        }
        case 2: { /* C.LW */
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 6) & 1u) << 2) |
                           ((((uint32_t)c >> 5) & 1u) << 6);
            g_x[rdp] = (uint64_t)(int64_t)(int32_t)mem32(g_x[rs1p] + imm);
            break;
        }
        case 3: { /* C.LD */
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 5) & 3u) << 6);
            g_x[rdp] = mem64(g_x[rs1p] + imm);
            break;
        }
        case 6: { /* C.SW */
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 6) & 1u) << 2) |
                           ((((uint32_t)c >> 5) & 1u) << 6);
            store32(g_x[rs1p] + imm, (uint32_t)g_x[rdp]);
            break;
        }
        case 7: { /* C.SD */
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 5) & 3u) << 6);
            store64(g_x[rs1p] + imm, g_x[rdp]);
            break;
        }
        default:
            die("unsupported RVC float instruction (quadrant 0)");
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
            if (rd == 0)
                die("illegal RVC: c.addiw rd=0");
            g_x[rd] = sext32((uint32_t)(g_x[rd] + (uint64_t)imm));
            break;
        }
        case 2: { /* C.LI */
            if (rd == 0)
                die("illegal RVC: c.li rd=0");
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
                if (imm == 0)
                    die("illegal RVC: c.addi16sp with zero immediate");
                g_x[2] += (uint64_t)imm;
            } else if (rd != 0) {
                g_x[rd] = (uint64_t)sext(((((uint32_t)c >> 12) & 1u) << 17) |
                                         ((((uint32_t)c >> 2) & 0x1Fu) << 12), 18);
            } else {
                die("illegal RVC: c.lui rd=0");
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
                    case 0: g_x[rdpc] -= g_x[rs2p]; break;              /* c.sub */
                    case 1: g_x[rdpc] ^= g_x[rs2p]; break;              /* c.xor */
                    case 2: g_x[rdpc] |= g_x[rs2p]; break;              /* c.or */
                    default: g_x[rdpc] &= g_x[rs2p]; break;             /* c.and */
                    }
                } else {
                    if (f2b == 0)                                           /* c.subw */
                        g_x[rdpc] = sext32((uint32_t)(g_x[rdpc] - g_x[rs2p]));
                    else if (f2b == 1)                                      /* c.addw */
                        g_x[rdpc] = sext32((uint32_t)(g_x[rdpc] + g_x[rs2p]));
                    else
                        die("illegal RVC: reserved c.subw/c.addw encoding");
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
            if (rd == 0)
                die("illegal RVC: c.lwsp rd=0");
            g_x[rd] = (uint64_t)(int64_t)(int32_t)mem32(g_x[2] + imm);
            break;
        }
        case 3: { /* C.LDSP */
            uint32_t imm = ((((uint32_t)c >> 12) & 1u) << 5) |
                           ((((uint32_t)c >> 5) & 3u) << 3) |
                           ((((uint32_t)c >> 2) & 7u) << 6);
            if (rd == 0)
                die("illegal RVC: c.ldsp rd=0");
            g_x[rd] = mem64(g_x[2] + imm);
            break;
        }
        case 4: {
            uint32_t rs1 = rd;
            uint32_t rs2v = rs2;
            if ((((uint32_t)c >> 12) & 1u) == 0) {
                if (rs2v == 0) {            /* C.JR */
                    if (rs1 == 0)
                        die("illegal RVC: c.jr rs1=0");
                    next = g_x[rs1] & ~1ULL;
                } else {                    /* C.MV */
                    if (rs1 == 0)
                        die("illegal RVC: c.mv rd=0");
                    g_x[rs1] = g_x[rs2v];
                }
            } else {
                if (rs1 == 0 && rs2v == 0) { /* C.EBREAK */
                    g_halt = 1;
                    g_exit_code = 0;
                    return 1;
                } else if (rs2v == 0) {      /* C.JALR */
                    if (rs1 == 0)
                        die("illegal RVC: c.jalr rs1=0");
                    {
                        uint64_t target = g_x[rs1] & ~1ULL;
                        g_x[1] = pc + total;
                        next = target;
                    }
                } else {                     /* C.ADD */
                    g_x[rs1] += g_x[rs2v];
                }
            }
            break;
        }
        case 6: { /* C.SWSP */
            uint32_t imm = ((((uint32_t)c >> 9) & 0xFu) << 2) |
                           ((((uint32_t)c >> 7) & 3u) << 6);
            store32(g_x[2] + imm, (uint32_t)g_x[rs2]);
            break;
        }
        case 7: { /* C.SDSP */
            uint32_t imm = ((((uint32_t)c >> 10) & 7u) << 3) |
                           ((((uint32_t)c >> 7) & 7u) << 6);
            store64(g_x[2] + imm, g_x[rs2]);
            break;
        }
        default:
            die("unsupported RVC float instruction (quadrant 2)");
        }
        break;

    default:
        die("illegal RVC instruction");
    }

    g_x[0] = 0;
    g_pc = next;
    return 0;
}

static void host_symbols_load(Elf64_Ehdr *eh, uint8_t *file);
static void load_dynamic_deps(const char *owner, uint8_t *file, Elf64_Ehdr *eh);

static void mapped_range_add(uint64_t lo, uint64_t hi)
{
    if (g_nmapped_ranges == g_capmapped_ranges) {
        g_capmapped_ranges = g_capmapped_ranges ? g_capmapped_ranges * 2 : 16;
        g_mapped_ranges = xrealloc(g_mapped_ranges,
                                   g_capmapped_ranges * sizeof(*g_mapped_ranges));
    }
    g_mapped_ranges[g_nmapped_ranges].lo = lo;
    g_mapped_ranges[g_nmapped_ranges].hi = hi;
    g_nmapped_ranges++;
}

/* ---------------- ELF 加载 ----------------
 * 只接受 ET_EXEC；校验 ELF 头/段范围后，把每个 PT_LOAD 复制到 g_mem，
 * BSS（p_memsz > p_filesz）清零。加载完成后设置 g_pc、g_prefix，
 * 再建立宿主符号表与 DT_NEEDED 依赖。
 */
static void load_elf(const char *path)
{
    size_t fsize = 0;
    uint8_t *file = read_file(path, &fsize);
    Elf64_Ehdr *eh;
    Elf64_Phdr *phdrs;
    const char *verr;
    size_t i;

    if (fsize < sizeof(Elf64_Ehdr))
        die2("not an ELF file: ", path);
    eh = (Elf64_Ehdr *)file;
    if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0)
        die2("not an ELF file: ", path);
    if (eh->e_ident[EI_CLASS] != ELFCLASS64 ||
        eh->e_ident[EI_DATA] != ELFDATA2LSB)
        die2("only ELF64 little-endian is supported: ", path);
    if (eh->e_type != ET_EXEC)
        die2("only ET_EXEC is supported: ", path);
    if (eh->e_machine != EM_XARCH && eh->e_machine != EM_RISCV)
        die2("unsupported machine: ", path);
    verr = xarch_elf_validate(file, fsize);
    if (verr != NULL)
        die2(verr, path);

    g_prefix = (eh->e_machine == EM_XARCH) &&
               !(eh->e_flags & EF_XARCH_NO_PREFIX);

    g_mem = xmalloc(MEM_SIZE);
    memset(g_mem, 0, MEM_SIZE);

    phdrs = xarch_elf_phdr_table(file, eh);
    if (eh->e_phnum != 0 && phdrs == NULL)
        die("out of memory");
    for (i = 0; i < eh->e_phnum; i++) {
        Elf64_Phdr *ph = &phdrs[i];
        if (ph->p_type != PT_LOAD)
            continue;
        if (ph->p_vaddr > MEM_SIZE || ph->p_memsz > MEM_SIZE - ph->p_vaddr)
            die("segment does not fit in memory");
        if (ph->p_offset > fsize || ph->p_filesz > fsize - ph->p_offset)
            die("segment file range is invalid");
        if (ph->p_filesz > 0)
            memcpy(g_mem + ph->p_vaddr, file + ph->p_offset, (size_t)ph->p_filesz);
        if (ph->p_memsz > ph->p_filesz)
            memset(g_mem + ph->p_vaddr + ph->p_filesz, 0,
                   (size_t)(ph->p_memsz - ph->p_filesz));
        if (ph->p_filesz > 0)
            mapped_range_add(ph->p_vaddr, ph->p_vaddr + ph->p_filesz);
        XLOG("sim: PT_LOAD off=0x%llx vaddr=0x%llx filesz=0x%llx memsz=0x%llx",
             (unsigned long long)ph->p_offset,
             (unsigned long long)ph->p_vaddr,
             (unsigned long long)ph->p_filesz,
             (unsigned long long)ph->p_memsz);
    }

    g_pc = eh->e_entry;
    XLOG("sim: load %s entry=0x%llx machine=0x%x prefix=%d",
         path, (unsigned long long)eh->e_entry, eh->e_machine, g_prefix);
    host_symbols_load(eh, file);
    load_dynamic_deps(path, file, eh);
    free(file);
}

/*
 * 在模拟内存的高端构造进程启动参数区：
 *   [sp] argv[] / envp[] 指针数组，之后是参数字符串。
 * 入口时 a0=argc, a1=argv, a2=envp。
 */
static void setup_process_args(void)
{
    static const char *const envv[] = { "XARCH_SIM=1", NULL };
    uint64_t top = MEM_SIZE - 16;
    uint64_t base = (top - 16384) & ~15UL;
    uint64_t p = base;
    uint64_t argv_addr, envp_addr;
    uint64_t str_addr[256];
    uint64_t env_addr[2];
    int argc = g_prog_argc;
    int i;

    if (argc < 0 || argc > 256)
        die("too many arguments");

    argv_addr = p;
    p += (uint64_t)(argc + 1) * 8;
    envp_addr = p;
    p += 2 * 8;
    if (p >= top)
        die("argument area too large");

    for (i = 0; i < argc; i++) {
        size_t n = strlen(g_prog_argv[i]) + 1;
        if (n >= top - p)
            die("argument area too large");
        str_addr[i] = p;
        memcpy(g_mem + p, g_prog_argv[i], n);
        p += n;
    }
    for (i = 0; envv[i] != NULL; i++) {
        size_t n = strlen(envv[i]) + 1;
        if (n >= top - p)
            die("argument area too large");
        env_addr[i] = p;
        memcpy(g_mem + p, envv[i], n);
        p += n;
    }
    if (p >= top)
        die("argument area too large");

    for (i = 0; i < argc; i++)
        store64(argv_addr + (uint64_t)i * 8, str_addr[i]);
    store64(argv_addr + (uint64_t)argc * 8, 0);
    store64(envp_addr, env_addr[0]);
    store64(envp_addr + 8, 0);

    g_x[2] = base;              /* sp */
    g_x[10] = (uint64_t)argc;   /* a0 */
    g_x[11] = argv_addr;        /* a1 */
    g_x[12] = envp_addr;        /* a2 */
    XLOG("sim: argc=%d argv=0x%llx envp=0x%llx sp=0x%llx",
         argc, (unsigned long long)argv_addr,
         (unsigned long long)envp_addr, (unsigned long long)base);
}

static void guest_str(uint64_t addr, char *buf, size_t cap)
{
    size_t i = 0;
    while (i + 1 < cap) {
        uint8_t c = mem8(addr + i);
        buf[i] = (char)c;
        if (c == 0)
            return;
        i++;
    }
    buf[cap - 1] = '\0';
}

/* ---------------- 动态模块加载（dlopen） ----------------
 * dlopen 支持两种容器：
 *   - .xarch.mod：ELF ET_DYN，模块成员放在名为 .xarch.mod 的节里；
 *   - 裸 ar 归档：成员直接是 ET_REL。
 * 每个成员解析为 ModObj，按顺序放置到 0x80000 起的模块区，完成
 * 跨模块/宿主符号解析与 R_XARCH_* 重定位。
 */

static uint64_t align_up_u64(uint64_t v, uint64_t a)
{
    if (a <= 1)
        return v;
    return (v + a - 1) & ~(a - 1);
}

static void xsym_push(XSym **arr, size_t *n, size_t *cap,
                      const char *name, uint64_t addr)
{
    if (*n == *cap) {
        *cap = *cap ? *cap * 2 : 32;
        *arr = xrealloc(*arr, *cap * sizeof(**arr));
    }
    (*arr)[*n].name = xstrdup(name);
    (*arr)[*n].addr = addr;
    (*n)++;
}

static int xsym_find(const XSym *arr, size_t n, const char *name, uint64_t *out)
{
    size_t i;
    for (i = 0; i < n; i++) {
        if (strcmp(arr[i].name, name) == 0) {
            *out = arr[i].addr;
            return 1;
        }
    }
    return 0;
}

static void host_symbols_load(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *sh;
    Elf64_Sym *syms = NULL;
    size_t nsyms = 0;
    const char *str = NULL;
    size_t i, k;
    if (eh->e_shoff == 0 || eh->e_shnum == 0)
        return;
    sh = xarch_elf_shdr_table(file, eh);
    if (sh == NULL)
        return;
    for (i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type == SHT_SYMTAB && sh[i].sh_link < eh->e_shnum) {
            syms = (Elf64_Sym *)xarch_elf_sec_copy(file, &sh[i]);
            nsyms = (size_t)(sh[i].sh_size / sizeof(Elf64_Sym));
            str = (const char *)(file + sh[sh[i].sh_link].sh_offset);
            break;
        }
    }
    if (syms == NULL || str == NULL)
        return;
    for (k = 1; k < nsyms; k++) {
        int bind = ELF64_ST_BIND(syms[k].st_info);
        int type = ELF64_ST_TYPE(syms[k].st_info);
        const char *name = str + syms[k].st_name;
        if (name[0] == '\0' || syms[k].st_shndx == SHN_UNDEF)
            continue;
        if (bind == STB_LOCAL || type == STT_SECTION || type == STT_FILE)
            continue;
        xsym_push(&g_host_syms, &g_nhost_syms, &g_host_syms_cap,
                  name, syms[k].st_value);
    }
}

typedef struct {
    char name[256];
    const uint8_t *data;
    size_t size;
} ModMember;

static size_t ar_parse(const uint8_t *buf, size_t len,
                       ModMember **out, size_t *outn)
{
    ModMember *ms = NULL;
    size_t n = 0, cap = 0, off = 8;
    const char *longtab = NULL;
    size_t longlen = 0;

    if (len < 8 || memcmp(buf, "!<arch>\n", 8) != 0)
        return 0;
    while (off + 60 <= len) {
        const char *h = (const char *)(buf + off);
        size_t msize = 0, i = 0;
        char nm[256] = {0};
        const uint8_t *data = buf + off + 60;
        if (h[58] != '`' || h[59] != '\n')
            break;
        for (i = 0; i < 10 && h[48 + i] >= '0' && h[48 + i] <= '9'; i++)
            msize = msize * 10 + (size_t)(h[48 + i] - '0');
        if (off + 60 + msize > len)
            break;
        if (h[0] == '/' && h[1] == '/') {
            longtab = (const char *)data;
            longlen = msize;
        } else if (h[0] == '/') {
            if (h[1] >= '0' && h[1] <= '9') {
                size_t lo = (size_t)strtoul(h + 1, NULL, 10);
                size_t k = 0;
                if (longtab != NULL) {
                    while (lo < longlen && longtab[lo] != '\n' &&
                           k + 1 < sizeof(nm)) {
                        if (longtab[lo] != '/')
                            nm[k++] = longtab[lo];
                        lo++;
                    }
                    nm[k] = '\0';
                    if (n == cap) {
                        cap = cap ? cap * 2 : 8;
                        ms = xrealloc(ms, cap * sizeof(*ms));
                    }
                    snprintf(ms[n].name, sizeof(ms[n].name), "%s", nm);
                    ms[n].data = data;
                    ms[n].size = msize;
                    n++;
                }
            }
        } else if (h[0] == '#' && h[1] == '1' && h[2] == '/') {
            size_t nl = (size_t)strtoul(h + 3, NULL, 10);
            if (nl <= msize && nl < sizeof(nm)) {
                memcpy(nm, data, nl);
                nm[nl] = '\0';
                if (n == cap) {
                    cap = cap ? cap * 2 : 8;
                    ms = xrealloc(ms, cap * sizeof(*ms));
                }
                snprintf(ms[n].name, sizeof(ms[n].name), "%s", nm);
                ms[n].data = data + nl;
                ms[n].size = msize - nl;
                n++;
            }
        } else {
            size_t k = 0;
            while (k < 16 && h[k] != ' ' && h[k] != '/') {
                nm[k] = h[k];
                k++;
            }
            nm[k] = '\0';
            if (k > 0) {
                if (n == cap) {
                    cap = cap ? cap * 2 : 8;
                    ms = xrealloc(ms, cap * sizeof(*ms));
                }
                snprintf(ms[n].name, sizeof(ms[n].name), "%s", nm);
                ms[n].data = data;
                ms[n].size = msize;
                n++;
            }
        }
        off += 60 + msize;
        if (msize & 1)
            off++;
    }
    *out = ms;
    *outn = n;
    return n;
}

/* 从 ELF ET_DYN 容器（.xarch.mod）或裸 ar 归档中取出模块字节。 */
static const uint8_t *module_blob(const uint8_t *file, size_t fsize,
                                  size_t *blen)
{
    Elf64_Ehdr eh_local;
    Elf64_Ehdr *eh = &eh_local;
    Elf64_Shdr *sh;
    const char *shstr;
    size_t i;
    if (fsize >= 8 && memcmp(file, "!<arch>\n", 8) == 0) {
        *blen = fsize;
        return file;
    }
    if (fsize < sizeof(Elf64_Ehdr) || memcmp(file, ELFMAG, SELFMAG) != 0)
        return NULL;
    memcpy(&eh_local, file, sizeof(eh_local));
    if (xarch_elf_validate(file, fsize) != NULL)
        return NULL;
    sh = xarch_elf_shdr_table(file, eh);
    if (sh == NULL || eh->e_shstrndx >= eh->e_shnum)
        return NULL;
    shstr = (const char *)(file + sh[eh->e_shstrndx].sh_offset);
    for (i = 0; i < eh->e_shnum; i++) {
        if (strcmp(shstr + sh[i].sh_name, ".xarch.mod") == 0) {
            if (!xarch_elf_range_ok(fsize, sh[i].sh_offset, sh[i].sh_size))
                return NULL;
            *blen = (size_t)sh[i].sh_size;
            return file + sh[i].sh_offset;
        }
    }
    return NULL;
}

typedef struct {
    Elf64_Ehdr *eh;
    Elf64_Shdr *sh;
    size_t shnum;
    const char *shstr;
    Elf64_Sym *syms;
    size_t nsyms;
    const char *strtab;
    uint64_t *sec_addr;
} ModObj;

static void patch_mod_hi20(uint64_t at, int64_t v)
{
    int64_t hi = (v + 0x800) >> 12;
    uint32_t w = mem32(at);
    if (hi < -524288 || hi > 524287) {
        snprintf(g_dlerr, sizeof(g_dlerr), "HI20 relocation out of range");
        return;
    }
    store32(at, (w & 0x00000FFFu) | (((uint32_t)hi & 0xFFFFFu) << 12));
}

static void patch_mod_lo12_i(uint64_t at, int64_t v)
{
    uint32_t w = mem32(at);
    store32(at, (w & 0x000FFFFFu) | (((uint32_t)v & 0xFFFu) << 20));
}

static void patch_mod_lo12_s(uint64_t at, int64_t v)
{
    uint32_t u = (uint32_t)v & 0xFFFu;
    uint32_t w = mem32(at);
    w &= ~((0x7Fu << 25) | (0x1Fu << 7));
    store32(at, w | (((u >> 5) & 0x7Fu) << 25) | ((u & 0x1Fu) << 7));
}

static void patch_mod_branch(uint64_t at, int64_t off)
{
    uint32_t u;
    uint32_t w;
    if ((off & 1) != 0 || off < -4096 || off > 4094) {
        snprintf(g_dlerr, sizeof(g_dlerr), "branch relocation out of range");
        return;
    }
    u = (uint32_t)(off & 0x1FFF);
    w = mem32(at);
    w &= ~((1u << 31) | (0x3Fu << 25) | (0xFu << 8) | (1u << 7));
    store32(at, w | (((u >> 12) & 1u) << 31) | (((u >> 5) & 0x3Fu) << 25) |
                   (((u >> 1) & 0xFu) << 8) | (((u >> 11) & 1u) << 7));
}

static void patch_mod_jal(uint64_t at, int64_t off)
{
    uint32_t u;
    uint32_t w;
    if ((off & 1) != 0 || off < -1048576 || off > 1048574) {
        snprintf(g_dlerr, sizeof(g_dlerr), "jal relocation out of range");
        return;
    }
    u = (uint32_t)(off & 0x1FFFFF);
    w = mem32(at);
    w &= ~((1u << 31) | (0x3FFu << 21) | (1u << 20) | (0xFFu << 12));
    store32(at, w | (((u >> 20) & 1u) << 31) | (((u >> 1) & 0x3FFu) << 21) |
                   (((u >> 11) & 1u) << 20) | (((u >> 12) & 0xFFu) << 12));
}

static int mod_resolve(ModObj *o, XSym *modsyms, size_t nmodsyms,
                       uint32_t idx, uint64_t *out)
{
    Elf64_Sym *s;
    const char *name;
    size_t i;
    if (idx >= o->nsyms) {
        snprintf(g_dlerr, sizeof(g_dlerr), "bad symbol index in relocation");
        return -1;
    }
    s = &o->syms[idx];
    if (s->st_shndx != SHN_UNDEF && s->st_shndx < o->shnum &&
        o->sec_addr[s->st_shndx] != 0) {
        *out = o->sec_addr[s->st_shndx] + s->st_value;
        return 0;
    }
    name = o->strtab + s->st_name;
    if (modsyms != NULL && xsym_find(modsyms, nmodsyms, name, out))
        return 0;
    if (xsym_find(g_host_syms, g_nhost_syms, name, out))
        return 0;
    for (i = 0; i < g_nmodules; i++) {
        if (xsym_find(g_modules[i].syms, g_modules[i].nsyms, name, out))
            return 0;
    }
    if (ELF64_ST_BIND(s->st_info) == STB_WEAK) {
        *out = 0;
        return 0;
    }
    snprintf(g_dlerr, sizeof(g_dlerr), "undefined symbol: %s", name);
    return -1;
}

static int apply_mod_relocs(ModObj *o, XSym *modsyms, size_t nmodsyms)
{
    size_t i, j;
    size_t plen = (o->eh->e_flags & EF_XARCH_NO_PREFIX) ? 0 : 2;
    for (i = 0; i < o->shnum; i++) {
        const char *rname = o->shstr + o->sh[i].sh_name;
        const char *tname;
        uint64_t taddr;
        Elf64_Rela *r;
        size_t nr, k;
        int is_text;
        if (strncmp(rname, ".rela.", 6) != 0)
            continue;
        tname = rname + 5;      /* ".rela.text" -> ".text" */
        for (j = 0; j < o->shnum; j++)
            if (strcmp(o->shstr + o->sh[j].sh_name, tname) == 0)
                break;
        if (j == o->shnum || o->sec_addr[j] == 0)
            continue;               /* 非分配节（如 .debug_*）不处理 */
        taddr = o->sec_addr[j];
        is_text = (o->sh[j].sh_flags & SHF_EXECINSTR) != 0;
        r = (Elf64_Rela *)xarch_elf_sec_copy((const uint8_t *)o->eh,
                                             &o->sh[i]);
        if (r == NULL)
            return -1;
        nr = (size_t)(o->sh[i].sh_size / sizeof(Elf64_Rela));
        for (k = 0; k < nr; k++) {
            uint32_t type = (uint32_t)ELF64_R_TYPE(r[k].r_info);
            uint32_t si = (uint32_t)ELF64_R_SYM(r[k].r_info);
            int64_t A = (int64_t)r[k].r_addend;
            uint64_t P = taddr + r[k].r_offset;
            uint64_t S = 0;
            uint64_t woff = P + (is_text ? plen : 0);
            if (mod_resolve(o, modsyms, nmodsyms, si, &S) != 0)
                return -1;
            if (is_text) {
                switch (type) {
                case R_XARCH_HI20:
                    patch_mod_hi20(woff, (int64_t)(S + (uint64_t)A));
                    break;
                case R_XARCH_LO12_I:
                    patch_mod_lo12_i(woff, (int64_t)(S + (uint64_t)A));
                    break;
                case R_XARCH_LO12_S:
                    patch_mod_lo12_s(woff, (int64_t)(S + (uint64_t)A));
                    break;
                case R_XARCH_BRANCH:
                    patch_mod_branch(woff, (int64_t)(S + (uint64_t)A) - (int64_t)P);
                    break;
                case R_XARCH_JAL:
                    patch_mod_jal(woff, (int64_t)(S + (uint64_t)A) - (int64_t)P);
                    break;
                case R_XARCH_PCREL_HI20:
                    patch_mod_hi20(woff, (int64_t)(S + (uint64_t)A) - (int64_t)P);
                    break;
                case R_XARCH_PCREL_LO12_I: {
                    size_t m;
                    int found = 0;
                    for (m = 0; m < nr; m++) {
                        if ((uint32_t)ELF64_R_TYPE(r[m].r_info) ==
                            R_XARCH_PCREL_HI20) {
                            uint32_t msi = (uint32_t)ELF64_R_SYM(r[m].r_info);
                            uint64_t mS = 0;
                            uint64_t mP = taddr + r[m].r_offset;
                            if (mod_resolve(o, modsyms, nmodsyms, msi, &mS) != 0)
                                return -1;
                            if (mP == S) {
                                patch_mod_lo12_i(woff,
                                    (int64_t)(mS + (uint64_t)r[m].r_addend) -
                                    (int64_t)mP);
                                found = 1;
                                break;
                            }
                        }
                    }
                    if (!found) {
                        snprintf(g_dlerr, sizeof(g_dlerr),
                                 "PCREL_LO12_I: no matching HI20");
                        return -1;
                    }
                    break;
                }
                default:
                    snprintf(g_dlerr, sizeof(g_dlerr),
                             "unsupported text relocation %u", type);
                    return -1;
                }
            } else {
                switch (type) {
                case R_XARCH_32:
                    store32(woff, (uint32_t)(S + (uint64_t)A));
                    break;
                case R_XARCH_64:
                    store64(woff, S + (uint64_t)A);
                    break;
                default:
                    snprintf(g_dlerr, sizeof(g_dlerr),
                             "unsupported data relocation %u", type);
                    return -1;
                }
            }
            if (g_dlerr[0] != '\0')
                return -1;
        }
    }
    return 0;
}

/* 加载并重定位一个 dlopen 模块：解析容器 -> 逐个成员放置/解析符号 ->
 * 应用重定位 -> 登记模块符号。失败时把原因写入 g_dlerr。 */
static int module_load(const char *path)
{
    size_t fsize = 0;
    uint8_t *file;
    const uint8_t *blob;
    size_t blen = 0;
    ModMember *mems = NULL;
    size_t nmem = 0, mi;
    ModObj *objs;
    XSym *msyms = NULL;
    size_t nmsyms = 0, capsyms = 0;
    size_t i;
    int ret = -1;

    if (access(path, R_OK) != 0) {
        snprintf(g_dlerr, sizeof(g_dlerr), "cannot open module: %.400s", path);
        return -1;
    }
    file = read_file(path, &fsize);
    blob = module_blob(file, fsize, &blen);
    if (blob == NULL) {
        snprintf(g_dlerr, sizeof(g_dlerr), "not an xarch module: %.400s", path);
        free(file);
        return -1;
    }
    nmem = ar_parse(blob, blen, &mems, &nmem);
    if (nmem == 0) {
        snprintf(g_dlerr, sizeof(g_dlerr), "empty module: %.400s", path);
        free(file);
        return -1;
    }
    objs = xmalloc(nmem * sizeof(*objs));
    memset(objs, 0, nmem * sizeof(*objs));

    /* 第一遍：放置节、收集模块全局符号。 */
    for (mi = 0; mi < nmem; mi++) {
        uint8_t *mcopy;
        Elf64_Ehdr *eh;
        ModObj *o = &objs[mi];
        if (mems[mi].size < sizeof(Elf64_Ehdr)) {
            snprintf(g_dlerr, sizeof(g_dlerr), "bad module member: %s",
                     mems[mi].name);
            goto out;
        }
        /* 归档成员不保证对齐，整体复制到 malloc 缓冲区后再解析。 */
        mcopy = (uint8_t *)xarch_elf_aligned_copy(mems[mi].data, mems[mi].size);
        if (mcopy == NULL) {
            snprintf(g_dlerr, sizeof(g_dlerr), "out of memory: %s",
                     mems[mi].name);
            goto out;
        }
        eh = (Elf64_Ehdr *)mcopy;
        if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0 ||
            eh->e_type != ET_REL) {
            snprintf(g_dlerr, sizeof(g_dlerr), "bad module member: %s",
                     mems[mi].name);
            goto out;
        }
        if (xarch_elf_validate(mcopy, mems[mi].size) != NULL ||
            eh->e_shstrndx >= eh->e_shnum) {
            snprintf(g_dlerr, sizeof(g_dlerr), "bad section table: %s",
                     mems[mi].name);
            goto out;
        }
        o->eh = eh;
        o->sh = xarch_elf_shdr_table(mcopy, eh);
        if (o->sh == NULL) {
            snprintf(g_dlerr, sizeof(g_dlerr), "bad section table: %s",
                     mems[mi].name);
            goto out;
        }
        o->shnum = eh->e_shnum;
        o->shstr = (const char *)(mcopy +
                                  o->sh[eh->e_shstrndx].sh_offset);
        o->sec_addr = xmalloc(o->shnum * sizeof(uint64_t));
        memset(o->sec_addr, 0, o->shnum * sizeof(uint64_t));

        /* 找符号表 */
        for (i = 0; i < o->shnum; i++) {
            if (o->sh[i].sh_type == SHT_SYMTAB && o->sh[i].sh_link < o->shnum) {
                o->syms = (Elf64_Sym *)xarch_elf_sec_copy(mcopy, &o->sh[i]);
                o->nsyms = (size_t)(o->sh[i].sh_size / sizeof(Elf64_Sym));
                o->strtab = (const char *)(mcopy +
                                           o->sh[o->sh[i].sh_link].sh_offset);
                break;
            }
        }
        if (o->syms == NULL) {
            snprintf(g_dlerr, sizeof(g_dlerr), "module member has no symtab: %s",
                     mems[mi].name);
            goto out;
        }

        for (i = 0; i < o->shnum; i++) {
            uint64_t align = o->sh[i].sh_addralign;
            if (!(o->sh[i].sh_flags & SHF_ALLOC))
                continue;
            if (align == 0)
                align = 1;
            g_module_bump = align_up_u64(g_module_bump, align);
            if (g_module_bump >= 0x100000 || o->sh[i].sh_size > 0x100000 - g_module_bump) {
                snprintf(g_dlerr, sizeof(g_dlerr), "module too large or too many modules");
                goto out;
            }
            o->sec_addr[i] = g_module_bump;
            if (o->sh[i].sh_type != SHT_NOBITS && o->sh[i].sh_size != 0)
                memcpy(g_mem + g_module_bump,
                       (uint8_t *)eh + o->sh[i].sh_offset,
                       (size_t)o->sh[i].sh_size);
            g_module_bump += o->sh[i].sh_size;
        }

        for (i = 1; i < o->nsyms; i++) {
            Elf64_Sym *s = &o->syms[i];
            int bind = ELF64_ST_BIND(s->st_info);
            int type = ELF64_ST_TYPE(s->st_info);
            const char *name = o->strtab + s->st_name;
            if (name[0] == '\0' || s->st_shndx == SHN_UNDEF)
                continue;
            if (bind == STB_LOCAL || type == STT_SECTION || type == STT_FILE)
                continue;
            if (s->st_shndx >= o->shnum || o->sec_addr[s->st_shndx] == 0)
                continue;
            xsym_push(&msyms, &nmsyms, &capsyms, name,
                      o->sec_addr[s->st_shndx] + s->st_value);
        }
    }

    /* 第二遍：应用重定位。 */
    for (mi = 0; mi < nmem; mi++) {
        if (apply_mod_relocs(&objs[mi], msyms, nmsyms) != 0)
            goto out;
    }

    {
        size_t idx = g_nmodules;
        g_modules = xrealloc(g_modules, (g_nmodules + 1) * sizeof(*g_modules));
        g_modules[idx].path = xstrdup(path);
        g_modules[idx].base = 0x80000;
        g_modules[idx].syms = msyms;
        g_modules[idx].nsyms = nmsyms;
        g_nmodules++;
        XLOG("sim: dlopen %s symbols=%zu", path, nmsyms);
        ret = (int)idx;
    }

out:
    for (mi = 0; mi < nmem; mi++)
        free(objs[mi].sec_addr);
    free(objs);
    free(mems);
    free(file);
    if (ret < 0 && msyms != NULL) {
        size_t q;
        for (q = 0; q < nmsyms; q++)
            free(msyms[q].name);
        free(msyms);
    }
    return ret;
}

/* ---------------- 标准 ELF 共享对象（PT_DYNAMIC/DT_NEEDED） ---------------- */

static int load_std_path(const char *name, const char *base_dir);

static char *dir_name(const char *path)
{
    const char *s = strrchr(path, '/');
    size_t n;
    char *p;
    if (s == NULL)
        return xstrdup(".");
    n = (size_t)(s - path);
    p = xmalloc(n + 1);
    memcpy(p, path, n);
    p[n] = '\0';
    return p;
}

/* 从 .dynamic/.dynstr 节读取 DT_NEEDED 并递归加载。 */
static void load_dynamic_deps(const char *owner, uint8_t *file, Elf64_Ehdr *eh)
{
    Elf64_Shdr *sh;
    const char *shstr;
    const char *dynstr = NULL;
    const uint64_t *dyn = NULL;
    size_t ndyn = 0, i, k;
    size_t dynstr_size = 0;
    char *dir = NULL;

    if (eh->e_shoff == 0 || eh->e_shnum == 0 || eh->e_shstrndx >= eh->e_shnum)
        return;
    sh = xarch_elf_shdr_table(file, eh);
    if (sh == NULL)
        return;
    shstr = (const char *)(file + sh[eh->e_shstrndx].sh_offset);
    for (i = 0; i < eh->e_shnum; i++) {
        const char *n = shstr + sh[i].sh_name;
        if (strcmp(n, ".dynamic") == 0) {
            dyn = (const uint64_t *)xarch_elf_sec_copy(file, &sh[i]);
            ndyn = (size_t)(sh[i].sh_size / 8);
        } else if (strcmp(n, ".dynstr") == 0) {
            dynstr = (const char *)(file + sh[i].sh_offset);
            dynstr_size = (size_t)sh[i].sh_size;
        }
    }
    if (dyn == NULL || dynstr == NULL)
        return;
    dir = dir_name(owner);
    for (k = 0; k + 1 < ndyn; k += 2) {
        if (dyn[k] == DT_NULL)
            break;
        if (dyn[k] == DT_NEEDED) {
            if (dyn[k + 1] >= dynstr_size ||
                memchr(dynstr + dyn[k + 1], 0,
                       dynstr_size - (size_t)dyn[k + 1]) == NULL)
                die("bad DT_NEEDED string offset");
            const char *need = dynstr + dyn[k + 1];
            if (load_std_path(need, dir) < 0) {
                fprintf(stderr, "xarch-sim: cannot load %s (needed by %s)\n",
                        need, owner);
                exit(1);
            }
        }
    }
    free(dir);
}

/* 加载标准 ET_DYN：按 p_vaddr 映射 PT_LOAD，建立 dynsym 符号表。 */
/* 加载标准 ET_DYN：按 p_vaddr 映射 PT_LOAD，读取 dynsym 并登记导出符号。
 * 不执行 .init/.fini，也不做符号版本/PLT/GOT 处理。 */
static int load_std_file(const char *path, uint8_t *file, size_t fsize)
{
    Elf64_Ehdr *eh;
    Elf64_Shdr *sh;
    Elf64_Phdr *phdrs;
    Elf64_Sym *syms = NULL;
    const char *str = NULL;
    size_t nsyms = 0;
    size_t i, k;
    XSym *msyms = NULL;
    size_t nmsyms = 0, capsyms = 0;
    const char *verr;
    int idx;

    if (fsize < sizeof(Elf64_Ehdr) || memcmp(file, ELFMAG, SELFMAG) != 0)
        return -1;
    eh = (Elf64_Ehdr *)file;
    if (eh->e_ident[EI_CLASS] != ELFCLASS64 ||
        eh->e_ident[EI_DATA] != ELFDATA2LSB ||
        (eh->e_type != ET_DYN && eh->e_type != ET_EXEC))
        return -1;
    verr = xarch_elf_validate(file, fsize);
    if (verr != NULL)
        return -1;
    if (eh->e_phoff == 0 || eh->e_phnum == 0)
        return -1;
    phdrs = xarch_elf_phdr_table(file, eh);
    if (phdrs == NULL)
        return -1;
    for (i = 0; i < eh->e_phnum; i++) {
        Elf64_Phdr *ph = &phdrs[i];
        if (ph->p_type != PT_LOAD)
            continue;
        if (ph->p_vaddr > MEM_SIZE || ph->p_memsz > MEM_SIZE - ph->p_vaddr) {
            snprintf(g_dlerr, sizeof(g_dlerr), "segment does not fit: %.400s", path);
            free(phdrs);
            return -1;
        }
        if (ph->p_offset > fsize || ph->p_filesz > fsize - ph->p_offset) {
            snprintf(g_dlerr, sizeof(g_dlerr), "bad segment range: %.400s", path);
            free(phdrs);
            return -1;
        }
        if (ph->p_memsz > 0) {
            uint64_t lo = ph->p_vaddr;
            uint64_t hi = lo + ph->p_memsz;
            size_t q;
            for (q = 0; q < g_nmapped_ranges; q++) {
                if (lo < g_mapped_ranges[q].hi &&
                    g_mapped_ranges[q].lo < hi) {
                    snprintf(g_dlerr, sizeof(g_dlerr),
                             "segment address conflict: %.400s", path);
                    free(phdrs);
                    return -1;
                }
            }
        }
    }
    for (i = 0; i < eh->e_phnum; i++) {
        Elf64_Phdr *ph = &phdrs[i];
        if (ph->p_type != PT_LOAD)
            continue;
        if (ph->p_filesz > 0)
            memcpy(g_mem + ph->p_vaddr, file + ph->p_offset,
                   (size_t)ph->p_filesz);
        if (ph->p_memsz > ph->p_filesz)
            memset(g_mem + ph->p_vaddr + ph->p_filesz, 0,
                   (size_t)(ph->p_memsz - ph->p_filesz));
        if (ph->p_memsz > 0)
            mapped_range_add(ph->p_vaddr, ph->p_vaddr + ph->p_memsz);
    }
    free(phdrs);

    if (eh->e_shoff == 0 || eh->e_shnum == 0 || eh->e_shstrndx >= eh->e_shnum)
        return -1;
    sh = xarch_elf_shdr_table(file, eh);
    if (sh == NULL)
        return -1;
    for (i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type == SHT_DYNSYM || sh[i].sh_type == SHT_SYMTAB) {
            if (sh[i].sh_link < eh->e_shnum && syms == NULL) {
                syms = (Elf64_Sym *)xarch_elf_sec_copy(file, &sh[i]);
                nsyms = (size_t)(sh[i].sh_size / sizeof(Elf64_Sym));
                str = (const char *)(file + sh[sh[i].sh_link].sh_offset);
            }
        }
    }
    if (syms == NULL || str == NULL)
        return -1;

    for (k = 1; k < nsyms; k++) {
        int bind = ELF64_ST_BIND(syms[k].st_info);
        int type = ELF64_ST_TYPE(syms[k].st_info);
        const char *name = str + syms[k].st_name;
        if (name[0] == '\0' || syms[k].st_shndx == SHN_UNDEF)
            continue;
        if (bind == STB_LOCAL || type == STT_SECTION || type == STT_FILE)
            continue;
        xsym_push(&msyms, &nmsyms, &capsyms, name, syms[k].st_value);
    }

    idx = (int)g_nmodules;
    g_modules = xrealloc(g_modules, (g_nmodules + 1) * sizeof(*g_modules));
    g_modules[idx].path = xstrdup(path);
    g_modules[idx].base = 0;
    g_modules[idx].syms = msyms;
    g_modules[idx].nsyms = nmsyms;
    g_nmodules++;
    XLOG("sim: load %s dynsym=%zu", path, nmsyms);
    load_dynamic_deps(path, file, eh);
    return idx;
}

static int load_std_path(const char *name, const char *base_dir)
{
    char path[4096];
    const char *env;
    size_t i;

    for (i = 0; i < g_nmodules; i++)
        if (strcmp(g_modules[i].path, name) == 0)
            return (int)i;

    if (strchr(name, '/') != NULL)
        snprintf(path, sizeof(path), "%s", name);
    else if (base_dir != NULL && base_dir[0] != '\0')
        snprintf(path, sizeof(path), "%s/%s", base_dir, name);
    else
        snprintf(path, sizeof(path), "%s", name);
    if (access(path, R_OK) != 0 && strchr(name, '/') == NULL) {
        env = getenv("LD_LIBRARY_PATH");
        if (env != NULL) {
            char *dup = xstrdup(env);
            char *tok = strtok(dup, ":");
            int found = 0;
            while (tok != NULL) {
                snprintf(path, sizeof(path), "%s/%s", tok, name);
                if (access(path, R_OK) == 0) {
                    found = 1;
                    break;
                }
                tok = strtok(NULL, ":");
            }
            if (!found)
                snprintf(path, sizeof(path), "%s", name);
            /* dup 不释放：path 已复制，tok 指针仅用于查找 */
        }
        if (access(path, R_OK) != 0)
            snprintf(path, sizeof(path), "/lib/%s", name);
        if (access(path, R_OK) != 0)
            snprintf(path, sizeof(path), "/usr/lib/%s", name);
    }
    if (access(path, R_OK) != 0) {
        snprintf(g_dlerr, sizeof(g_dlerr), "cannot open module: %.400s", name);
        return -1;
    }
    {
        size_t fsize = 0;
        uint8_t *file = read_file(path, &fsize);
        int idx;
        g_dlerr[0] = '\0';
        idx = load_std_file(path, file, fsize);
        free(file);
        if (idx < 0 && g_dlerr[0] == '\0')
            snprintf(g_dlerr, sizeof(g_dlerr), "not a shared object: %.400s", path);
        return idx;
    }
}

/* 把 guest 内存中的路径字符串复制到宿主缓冲（有界、保证 NUL）。
 * 用于 dlopen/dlsym 等需要宿主文件路径的 syscall。 */
static uint64_t dl_open_guest(uint64_t pathp)
{
    char path[4096];
    int idx;
    guest_str(pathp, path, sizeof(path));
    g_dlerr[0] = '\0';
    if (access(path, R_OK) != 0) {
        snprintf(g_dlerr, sizeof(g_dlerr), "cannot open module: %.400s", path);
        fprintf(stderr, "xarch-sim: dlopen: %s\n", g_dlerr);
        return 0;
    }
    idx = load_std_path(path, ".");
    if (idx < 0 && strncmp(g_dlerr, "not a shared object:", 20) == 0)
        idx = module_load(path);
    if (idx < 0) {
        fprintf(stderr, "xarch-sim: dlopen: %s\n", g_dlerr);
        return 0;
    }
    return (uint64_t)(idx + 1);
}

static uint64_t dl_sym_guest(uint64_t handle, uint64_t namep)
{
    char name[512];
    uint64_t addr = 0;
    size_t idx;
    guest_str(namep, name, sizeof(name));
    if (handle == 0)
        return 0;
    idx = (size_t)(handle - 1);
    if (idx >= g_nmodules)
        return 0;
    if (xsym_find(g_modules[idx].syms, g_modules[idx].nsyms, name, &addr))
        return addr;
    return 0;
}

/* ---------------- 系统调用 ----------------
 * ECALL 约定：a7=调用号，a0-a5=参数，返回值写回 a0。
 * 模拟器用宿主 syscall/stdio 提供 Linux 风格语义；不支持时返回 -ENOSYS。
 * exit 通过 g_halt/g_exit_code 终止主循环。
 */
static int do_syscall(void){
    uint64_t n = g_x[17];
    g_syscall_count++;
    XLOG("sim: syscall %llu a0=0x%llx a1=0x%llx a2=0x%llx",
         (unsigned long long)n,
         (unsigned long long)g_x[10],
         (unsigned long long)g_x[11],
         (unsigned long long)g_x[12]);
    if (g_trace) {
        fprintf(stderr, "syscall=%llu a0=0x%llx a1=0x%llx a2=0x%llx\n",
                (unsigned long long)n,
                (unsigned long long)g_x[10],
                (unsigned long long)g_x[11],
                (unsigned long long)g_x[12]);
    }
    if (n == 93) { /* exit */
        g_halt = 1;
        g_exit_code = (int)(g_x[10] & 0xFF);
        XLOG("sim: exit(%d)", g_exit_code);
        return 1;
    }
    if (n == 64) { /* write */
        uint64_t fd = g_x[10], buf = g_x[11], len = g_x[12];
        FILE *f;
        mem_check(buf, len);
        if (fd >= 3 && fd < 64 && g_files[fd] != NULL) {
            if (len > 0)
                fwrite(g_mem + buf, 1, (size_t)len, g_files[fd]);
            fflush(g_files[fd]);
            g_x[10] = len;
            return 0;
        }
        f = (fd == 2) ? stderr : stdout;
        if (len > 0)
            fwrite(g_mem + buf, 1, (size_t)len, f);
        fflush(f);
        g_x[10] = len;
        return 0;
    }
    if (n == 63) { /* read */
        uint64_t fd = g_x[10], buf = g_x[11], len = g_x[12];
        size_t r = 0;
        mem_check(buf, len);
        if (fd >= 3 && fd < 64 && g_files[fd] != NULL) {
            if (len > 0)
                r = fread(g_mem + buf, 1, (size_t)len, g_files[fd]);
        } else if (fd == 0 && len > 0) {
            r = fread(g_mem + buf, 1, (size_t)len, stdin);
        }
        g_x[10] = (uint64_t)r;
        return 0;
    }
    if (n == 57) { /* close */
        uint64_t fd = g_x[10];
        if (fd >= 3 && fd < 64 && g_files[fd] != NULL) {
            fclose(g_files[fd]);
            g_files[fd] = NULL;
        }
        g_x[10] = 0;
        return 0;
    }
    if (n == 62) { /* lseek */
        uint64_t fd = g_x[10];
        long off = (long)(int64_t)g_x[11];
        int whence = (int)g_x[12];
        if (fd >= 3 && fd < 64 && g_files[fd] != NULL) {
            if (fseek(g_files[fd], off, whence) != 0) {
                g_x[10] = (uint64_t)-29;
                return 0;
            }
            g_x[10] = (uint64_t)ftell(g_files[fd]);
        } else {
            g_x[10] = (uint64_t)-29;
        }
        return 0;
    }
    if (n == 56) { /* openat */
        uint64_t dirfd = g_x[10], pathp = g_x[11];
        int flags = (int)g_x[12];
        char path[4096];
        const char *mode;
        int acc = flags & 3;
        int plus = (acc == 2);
        int fd;
        FILE *f;
        (void)dirfd;
        guest_str(pathp, path, sizeof(path));
        if (flags & 512)                 /* O_TRUNC */
            mode = plus ? "w+b" : "wb";
        else if (flags & 1024)           /* O_APPEND */
            mode = plus ? "a+b" : "ab";
        else if (flags & 64)             /* O_CREAT */
            mode = plus ? "w+b" : "wb";
        else if (acc == 1)
            mode = "wb";
        else
            mode = plus ? "r+b" : "rb";
        f = fopen(path, mode);
        if (f == NULL) {
            g_x[10] = (uint64_t)-2;
            return 0;
        }
        for (fd = 3; fd < 64; fd++)
            if (g_files[fd] == NULL)
                break;
        if (fd >= 64) {
            fclose(f);
            g_x[10] = (uint64_t)-24;
            return 0;
        }
        g_files[fd] = f;
        g_x[10] = (uint64_t)fd;
        return 0;
    }
    if (n == 35) { /* unlinkat */
        char path[4096];
        guest_str(g_x[11], path, sizeof(path));
        g_x[10] = (remove(path) == 0) ? 0 : (uint64_t)-2;
        return 0;
    }
    if (n == 38) { /* renameat */
        char oldp[4096], newp[4096];
        guest_str(g_x[11], oldp, sizeof(oldp));
        guest_str(g_x[13], newp, sizeof(newp));
        g_x[10] = (rename(oldp, newp) == 0) ? 0 : (uint64_t)-2;
        return 0;
    }
    if (n == 48) { /* access */
        char path[4096];
        guest_str(g_x[10], path, sizeof(path));
        g_x[10] = (access(path, (int)g_x[11]) == 0) ? 0 : (uint64_t)-13;
        return 0;
    }
    if (n == 49) { /* chdir */
        char path[4096];
        guest_str(g_x[10], path, sizeof(path));
        g_x[10] = (chdir(path) == 0) ? 0 : (uint64_t)-2;
        return 0;
    }
    if (n == 17) { /* getcwd */
        char *buf = (char *)(g_mem + g_x[10]);
        size_t size = (size_t)g_x[11];
        char *r;
        if (g_x[10] == 0 || size == 0) {
            g_x[10] = (uint64_t)-22;
            return 0;
        }
        mem_check(g_x[10], size);
        r = getcwd(buf, size);
        g_x[10] = (r == NULL) ? (uint64_t)-34 : (uint64_t)(strlen(buf) + 1);
        return 0;
    }
    if (n == 172) { /* getpid */
        g_x[10] = (uint64_t)getpid();
        return 0;
    }
    if (n == 173) { /* getppid */
        g_x[10] = (uint64_t)getppid();
        return 0;
    }
    if (n == 1101) { /* dlopen(path, flags) */
        g_x[10] = dl_open_guest(g_x[10]);
        return 0;
    }
    if (n == 1102) { /* dlsym(handle, name) */
        g_x[10] = dl_sym_guest(g_x[10], g_x[11]);
        return 0;
    }
    if (n == 1103) { /* dlclose(handle) */
        g_x[10] = 0;
        return 0;
    }
    if (n == 1104) { /* dlerror() */
        g_x[10] = 0;
        return 0;
    }
    fprintf(stderr, "xarch-sim: unknown syscall %llu\n",
            (unsigned long long)n);
    g_halt = 1;
    g_exit_code = 127;
    return 1;
}

/* ---------------- 取指/译码/执行 ----------------
 * step() 执行一条 xarch 指令：
 *   - 有前缀：先读 2 字节 factor，再根据后半字低 2 位决定 RVC/32 位；
 *   - 无前缀（P1-RV）：直接按低 2 位判断；
 *   - 执行后 g_pc 已指向顺序下一条；分支/jal/jalr 负责改写 g_pc；
 *   - 返回 1 表示 halt（exit），0 表示继续。
 */
static int step(void)
{
    uint64_t insn_pc = g_pc;
    uint16_t factor = 0;
    uint16_t half;
    uint32_t insn;
    uint64_t total;
    uint32_t opcode, rd, rs1, rs2, f3, f7;
    uint64_t a, b, next_pc;

    g_in_step = 1;
    g_insn_count++;

    if (g_prefix) {
        factor = mem16(g_pc);
        g_pc += 2;
        half = mem16(g_pc);
        if ((half & 3u) != 3u) {        /* RVC：2 字节指令 */
            g_pc += 2;
            total = 4;
            g_cur_pc = insn_pc;
            g_cur_insn = half;
            g_cur_is_rvc = 1;
            if (g_trace) {
                fprintf(stderr, "pc=0x%llx fac=0x%04x insn=0x%04x (RVC)\n",
                        (unsigned long long)insn_pc, (unsigned)factor,
                        (unsigned)half);
            }
            return exec_rvc(half, insn_pc, total);
        }
        insn = mem32(g_pc);
        g_pc += 4;
        total = 6;
    } else {
        half = mem16(g_pc);
        if ((half & 3u) != 3u) {        /* P1-RV 下的 RVC */
            g_pc += 2;
            total = 2;
            g_cur_pc = insn_pc;
            g_cur_insn = half;
            g_cur_is_rvc = 1;
            if (g_trace) {
                fprintf(stderr, "pc=0x%llx insn=0x%04x (RVC)\n",
                        (unsigned long long)insn_pc, (unsigned)half);
            }
            return exec_rvc(half, insn_pc, total);
        }
        insn = mem32(g_pc);
        g_pc += 4;
        total = 4;
    }

    g_cur_pc = insn_pc;
    g_cur_insn = insn;
    g_cur_is_rvc = 0;
    if (g_trace) {
        fprintf(stderr, "pc=0x%llx", (unsigned long long)insn_pc);
        if (g_prefix)
            fprintf(stderr, " fac=0x%04x", factor);
        fprintf(stderr, " insn=0x%08x\n", insn);
    }

    opcode = insn & 0x7F;
    rd = (insn >> 7) & 0x1F;
    rs1 = (insn >> 15) & 0x1F;
    rs2 = (insn >> 20) & 0x1F;
    f3 = (insn >> 12) & 0x7;
    f7 = (insn >> 25) & 0x7F;

    next_pc = g_pc;
    a = g_x[rs1];
    b = g_x[rs2];

    switch (opcode) {
    case 0x37: /* LUI */
        g_x[rd] = (uint64_t)imm_u(insn);
        break;
    case 0x17: /* AUIPC */
        g_x[rd] = insn_pc + (uint64_t)imm_u(insn);
        break;
    case 0x6F: /* JAL */
        g_x[rd] = insn_pc + total;
        next_pc = insn_pc + (uint64_t)imm_j(insn);
        break;
    case 0x67: { /* JALR */
        uint64_t target = (a + (uint64_t)imm_i(insn)) & ~1ULL;
        g_x[rd] = insn_pc + total;
        next_pc = target;
        break;
    }
    case 0x63: { /* branches */
        int64_t off = imm_b(insn);
        int taken = 0;
        switch (f3) {
        case 0: taken = (a == b); break;
        case 1: taken = (a != b); break;
        case 4: taken = ((int64_t)a < (int64_t)b); break;
        case 5: taken = ((int64_t)a >= (int64_t)b); break;
        case 6: taken = (a < b); break;
        case 7: taken = (a >= b); break;
        default: die("bad branch funct3");
        }
        if (taken)
            next_pc = insn_pc + (uint64_t)off;
        break;
    }
    case 0x03: { /* loads */
        uint64_t addr = a + (uint64_t)imm_i(insn);
        uint64_t v;
        switch (f3) {
        case 0: v = (uint64_t)(int64_t)(int8_t)mem8(addr); break;
        case 1: v = (uint64_t)(int64_t)(int16_t)mem16(addr); break;
        case 2: v = (uint64_t)(int64_t)(int32_t)mem32(addr); break;
        case 3: v = mem64(addr); break;
        case 4: v = (uint64_t)mem8(addr); break;
        case 5: v = (uint64_t)mem16(addr); break;
        case 6: v = (uint64_t)mem32(addr); break;
        default: die("bad load funct3");
        }
        g_x[rd] = v;
        break;
    }
    case 0x23: { /* stores */
        uint64_t addr = a + (uint64_t)imm_s(insn);
        switch (f3) {
        case 0: store8(addr, (uint8_t)b); break;
        case 1: store16(addr, (uint16_t)b); break;
        case 2: store32(addr, (uint32_t)b); break;
        case 3: store64(addr, b); break;
        default: die("bad store funct3");
        }
        break;
    }
    case 0x13: { /* OP-IMM */
        int64_t imm = imm_i(insn);
        uint32_t imm12 = (insn >> 20) & 0xFFF;
        uint32_t funct6 = (imm12 >> 6) & 0x3F;
        uint32_t shamt = imm12 & 0x3F;
        uint64_t v;
        switch (f3) {
        case 0: v = a + (uint64_t)imm; break;
        case 2: v = ((int64_t)a < imm) ? 1 : 0; break;
        case 3: v = (a < (uint64_t)imm) ? 1 : 0; break;
        case 4: v = a ^ (uint64_t)imm; break;
        case 6: v = a | (uint64_t)imm; break;
        case 7: v = a & (uint64_t)imm; break;
        case 1:
            if (funct6 != 0)
                die("bad SLLI funct6");
            v = a << shamt;
            break;
        case 5:
            if (funct6 == 0x00)
                v = a >> shamt;
            else if (funct6 == 0x10)
                v = (uint64_t)((int64_t)a >> shamt);
            else
                die("bad SRLI/SRAI funct6");
            break;
        default: die("bad OP-IMM funct3"); v = 0;
        }
        g_x[rd] = v;
        break;
    }
    case 0x1B: { /* OP-IMM-32 */
        int64_t imm = imm_i(insn);
        uint32_t v;
        switch (f3) {
        case 0: v = (uint32_t)((uint32_t)a + (uint32_t)imm); break;
        case 1: v = (uint32_t)a << (imm & 0x1F); break;
        case 5:
            if (f7 == 0x00)
                v = (uint32_t)a >> (imm & 0x1F);
            else if (f7 == 0x20)
                v = (uint32_t)((int32_t)a >> (imm & 0x1F));
            else
                die("bad SRLIW/SRAIW funct7");
            break;
        default: die("bad OP-IMM-32 funct3"); v = 0;
        }
        g_x[rd] = sext32(v);
        break;
    }
    case 0x33: { /* OP */
        uint64_t v = 0;
        if (f7 == 0x01) { /* M extension */
            switch (f3) {
            case 0: v = a * b; break;
            case 1: v = (uint64_t)(((int128_t)(int64_t)a * (int128_t)(int64_t)b) >> 64); break;
            case 2: v = (uint64_t)(((int128_t)(int64_t)a * (int128_t)(uint64_t)b) >> 64); break;
            case 3: v = (uint64_t)(((uint128_t)a * (uint128_t)b) >> 64); break;
            case 4:
                if (b == 0) v = (uint64_t)-1;
                else if ((int64_t)a == INT64_MIN && (int64_t)b == -1) v = (uint64_t)INT64_MIN;
                else v = (uint64_t)((int64_t)a / (int64_t)b);
                break;
            case 5:
                if (b == 0) v = UINT64_MAX;
                else v = a / b;
                break;
            case 6:
                if (b == 0) v = a;
                else if ((int64_t)a == INT64_MIN && (int64_t)b == -1) v = 0;
                else v = (uint64_t)((int64_t)a % (int64_t)b);
                break;
            case 7:
                if (b == 0) v = a;
                else v = a % b;
                break;
            default: die("bad M funct3");
            }
        } else {
            switch (f3) {
            case 0: v = (f7 == 0x20) ? (a - b) : (a + b); break;
            case 1: v = a << (b & 0x3F); break;
            case 2: v = ((int64_t)a < (int64_t)b) ? 1 : 0; break;
            case 3: v = (a < b) ? 1 : 0; break;
            case 4: v = a ^ b; break;
            case 5:
                if (f7 == 0x20) v = (uint64_t)((int64_t)a >> (b & 0x3F));
                else v = a >> (b & 0x3F);
                break;
            case 6: v = a | b; break;
            case 7: v = a & b; break;
            default: die("bad OP funct3");
            }
        }
        g_x[rd] = v;
        break;
    }
    case 0x3B: { /* OP-32 */
        uint32_t v = 0;
        if (f7 == 0x01) { /* M extension W */
            uint32_t a32 = (uint32_t)a, b32 = (uint32_t)b;
            switch (f3) {
            case 0: v = a32 * b32; break;
            case 4:
                if (b32 == 0) v = UINT32_MAX;
                else if ((int32_t)a32 == INT32_MIN && (int32_t)b32 == -1) v = (uint32_t)INT32_MIN;
                else v = (uint32_t)((int32_t)a32 / (int32_t)b32);
                break;
            case 5:
                if (b32 == 0) v = UINT32_MAX;
                else v = a32 / b32;
                break;
            case 6:
                if (b32 == 0) v = a32;
                else if ((int32_t)a32 == INT32_MIN && (int32_t)b32 == -1) v = 0;
                else v = (uint32_t)((int32_t)a32 % (int32_t)b32);
                break;
            case 7:
                if (b32 == 0) v = a32;
                else v = a32 % b32;
                break;
            default: die("bad M-W funct3");
            }
        } else {
            switch (f3) {
            case 0: v = (f7 == 0x20) ? ((uint32_t)a - (uint32_t)b)
                                    : ((uint32_t)a + (uint32_t)b); break;
            case 1: v = (uint32_t)a << (b & 0x1F); break;
            case 5:
                if (f7 == 0x20) v = (uint32_t)((int32_t)a >> (b & 0x1F));
                else v = (uint32_t)a >> (b & 0x1F);
                break;
            default: die("bad OP-32 funct3");
            }
        }
        g_x[rd] = sext32(v);
        break;
    }
    case 0x2F: { /* A：lr/sc/amo（单 hart，忽略 aq/rl） */
        uint32_t f5 = insn >> 27;
        uint64_t addr = g_x[rs1];
        if (f3 == 2) {
            uint32_t old = mem32(addr);
            uint32_t s = (uint32_t)g_x[rs2];
            uint32_t nv;
            if (f5 == 2) {          /* lr.w */
                g_x[rd] = sext32(old);
                g_resv_valid = 1;
                g_resv_addr = addr;
                break;
            }
            if (f5 == 3) {          /* sc.w */
                int ok = g_resv_valid && g_resv_addr == addr;
                if (ok)
                    store32(addr, s);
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
            default: die("bad AMO funct5");
            }
            store32(addr, nv);
            g_x[rd] = sext32(old);
        } else if (f3 == 3) {
            uint64_t old = mem64(addr);
            uint64_t s = g_x[rs2];
            uint64_t nv;
            if (f5 == 2) {          /* lr.d */
                g_x[rd] = old;
                g_resv_valid = 1;
                g_resv_addr = addr;
                break;
            }
            if (f5 == 3) {          /* sc.d */
                int ok = g_resv_valid && g_resv_addr == addr;
                if (ok)
                    store64(addr, s);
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
            default: die("bad AMO funct5");
            }
            store64(addr, nv);
            g_x[rd] = old;
        } else {
            die("bad AMO width");
        }
        break;
    }
    case 0x0F: /* FENCE / FENCE.I */
        break;
    case 0x73: /* SYSTEM */
        if (insn == 0x00000073u) {
            if (do_syscall())
                return 1;
        } else if (insn == 0x00100073u) { /* EBREAK */
            g_halt = 1;
            g_exit_code = 0;
            return 1;
        } else if ((f3 >= 1 && f3 <= 3) || (f3 >= 5 && f3 <= 7)) {
            uint32_t csr = (insn >> 20) & 0xFFFu;
            uint64_t old = g_csrs[csr];
            if (f3 == 1) {          /* csrrw */
                g_csrs[csr] = g_x[rs1];
            } else if (f3 == 2) {   /* csrrs */
                if (rs1 != 0)
                    g_csrs[csr] = old | g_x[rs1];
            } else if (f3 == 3) {   /* csrrc */
                if (rs1 != 0)
                    g_csrs[csr] = old & ~g_x[rs1];
            } else if (f3 == 5) {   /* csrrwi：rs1 字段为 uimm */
                g_csrs[csr] = rs1;
            } else if (f3 == 6) {   /* csrrsi */
                if (rs1 != 0)
                    g_csrs[csr] = old | rs1;
            } else {                /* csrrci */
                if (rs1 != 0)
                    g_csrs[csr] = old & ~(uint64_t)rs1;
            }
            g_x[rd] = old;
        } else {
            fprintf(stderr, "xarch-sim: unsupported system insn 0x%08x at 0x%llx\n",
                    insn, (unsigned long long)insn_pc);
            g_halt = 1;
            g_exit_code = 127;
            return 1;
        }
        break;
    default:
        fprintf(stderr, "xarch-sim: unsupported opcode 0x%02x at 0x%llx\n",
                opcode, (unsigned long long)insn_pc);
        g_halt = 1;
        g_exit_code = 127;
        return 1;
    }

    g_x[0] = 0;
    g_pc = next_pc;
    return 0;
}

/* ---------------- 诊断与入口 ----------------
 * dump_registers：--dump-regs 时打印 x0-x31 与 pc；stats：打印指令/RVC/
 * syscall 计数与退出码；main 负责选项解析、加载、主循环与统计。
 */
static void dump_registers(void)
{
    int i;
    for (i = 0; i < 32; i++)
        fprintf(stderr, "x%-2d = 0x%016llx\n", i,
                (unsigned long long)g_x[i]);
    fprintf(stderr, "pc  = 0x%016llx\n", (unsigned long long)g_pc);
}

static void print_run_stats(void)
{
    fprintf(stderr,
            "xarch-sim: stats: insns=%llu rvc=%llu syscalls=%llu "
            "pc=0x%llx exit=%d\n",
            (unsigned long long)g_insn_count,
            (unsigned long long)g_rvc_count,
            (unsigned long long)g_syscall_count,
            (unsigned long long)g_pc, g_exit_code);
    XLOG("sim: stats insns=%llu rvc=%llu syscalls=%llu pc=0x%llx exit=%d",
         (unsigned long long)g_insn_count,
         (unsigned long long)g_rvc_count,
         (unsigned long long)g_syscall_count,
         (unsigned long long)g_pc, g_exit_code);
}

static void usage(const char *prog)
{
    printf("usage: %s [--trace] [--stats] [--dump-regs] "
           "[--max-steps=N] [--log FILE] [--] ELF [ARGS...]\n", prog);
}

/* ---------------- 主循环 ----------------
 * 选项：--trace/--stats/--dump-regs/--log/--max-steps/--help/--version；
 * "--" 之后的参数全部作为 guest argv。默认 2000 万步上限。
 * 加载 ELF -> 设置进程参数 -> 循环 step() -> 打印统计/寄存器。 */
int main(int argc, char **argv)
{
    const char *path = NULL;
    const char *logpath = NULL;
    int optsdone = 0;
    int i;
    uint64_t steps;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];

        /* "--" 之后的参数全部交给 guest，避免 -v/-h 被模拟器截获。 */
        if (!optsdone && strcmp(a, "--") == 0) {
            optsdone = 1;
            continue;
        }
        if (optsdone) {
            if (path == NULL)
                path = a;
            if (g_prog_argc < 255)
                g_prog_argv[g_prog_argc++] = a;
            else
                die("too many program arguments");
            continue;
        }

        if (strcmp(a, "--trace") == 0) {
            g_trace = 1;
        } else if (strcmp(a, "--stats") == 0) {
            g_show_stats = 1;
        } else if (strcmp(a, "--dump-regs") == 0) {
            g_dump_regs = 1;
        } else if (strcmp(a, "--log") == 0 && i + 1 < argc) {
            logpath = argv[++i];
        } else if (strncmp(a, "--max-steps=", 12) == 0) {
            char *end = NULL;
            unsigned long long v = strtoull(a + 12, &end, 0);
            if (end == a + 12 || *end != '\0')
                die("bad --max-steps value");
            g_max_steps = (uint64_t)v;
        } else if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            usage(argv[0]);
            return 0;
        } else if (strcmp(a, "--version") == 0 || strcmp(a, "-v") == 0) {
            printf("xarch-sim (xarch-toolchain) %s (RV64I+M+C)\n",
                   XARCH_FULL_VERSION);
            return 0;
        } else if (a[0] == '-') {
            fprintf(stderr, "xarch-sim: unknown option: %s\n", a);
            return 1;
        } else if (path == NULL) {
            path = a;
            if (g_prog_argc < 255)
                g_prog_argv[g_prog_argc++] = a;
        } else {
            if (g_prog_argc < 255)
                g_prog_argv[g_prog_argc++] = a;
            else
                die("too many program arguments");
        }
    }
    if (path == NULL) {
        usage(argv[0]);
        return 1;
    }

    xlog_open(logpath);
    atexit(xlog_close);
    load_elf(path);
    g_x[0] = 0;
    g_x[3] = 0;               /* gp */
    setup_process_args();

    for (steps = 0; steps < g_max_steps; steps++) {
        if (step()) {
            if (g_dump_regs)
                dump_registers();
            if (g_show_stats)
                print_run_stats();
            XLOG("sim: halted exit=%d steps=%llu", g_exit_code,
                 (unsigned long long)steps);
            return g_exit_code;
        }
    }
    if (g_dump_regs)
        dump_registers();
    if (g_show_stats)
        print_run_stats();
    XLOG("sim: step limit reached (%llu)", (unsigned long long)g_max_steps);
    fprintf(stderr, "xarch-sim: step limit reached (%llu)\n",
            (unsigned long long)g_max_steps);
    return 124;
}
