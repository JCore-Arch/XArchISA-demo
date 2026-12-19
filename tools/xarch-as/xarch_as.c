/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_as.c — xarch 汇编器（C17）
 *
 * 输入：xarch 汇编文本；输出：ELF64 ET_REL（默认）或扁平二进制。
 *
 * 两遍设计：
 *   第一遍 pass1：去注释/识别标签/解析 fac() 前缀；对指令只记录位置、
 *                 factor、助记符与操作数文本，不编码；同时处理伪指令、
 *                 计算段大小与符号地址、记录同节符号差。
 *   第二遍 pass2：重新解析操作数并编码；跨段/未定义符号生成重定位项；
 *                 标签分支在同一遍内按最终地址回填。
 *
 * 支持：
 *   - 段：.text/.data/.bss/.rodata/.init/.fini/.init_array/.fini_array/.section
 *   - 符号/属性：.globl/.local/.weak/.type/.size/.extern/.equ/.set
 *   - 数据：.align/.p2align/.balign、.byte/.half/.word/.quad、.ascii/.asciz、.zero
 *   - xarch：fac(0xN)/.factor/.option（prefix profile）
 *   - 指令：RV64I + M + A 基础指令、常用伪指令、整数 RVC
 *   - 重定位：R_XARCH_32/64、BRANCH/JAL、HI20/LO12_I/S、
 *             PCREL_HI20/PCREL_LO12_I、同节符号差
 *
 * 明确限制：无 F/D 扩展；RVC 标签分支仅支持同节目标；无链接松弛。
 */

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../common/xarch_log.h"
#include "../common/xarch_version.h"
#include "../common/xarch_strmap.h"

#define MAX_OPS 8192
#define MAX_OP_LEN 128
#define MAX_LINE 131072
#define EM_XARCH 0x0A52u

/* ---------------- 基础工具 ----------------
 * 统一错误出口、带行号诊断、空白裁剪、转小写。
 */

static _Noreturn void die(const char *msg)
{
    fprintf(stderr, "xarch-as: %s\n", msg);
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

static void err_at(int line, const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "xarch-as:%d: error: ", line);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(1);
}

static void trim(char *s)
{
    char *p = s;
    size_t n;
    while (*p != '\0' && isspace((unsigned char)*p))
        p++;
    if (p != s)
        memmove(s, p, strlen(p) + 1);
    n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1]))
        s[--n] = '\0';
}

static void lower(char *s)
{
    for (; *s != '\0'; s++)
        *s = (char)tolower((unsigned char)*s);
}

/* ---------------- 动态缓冲 ----------------
 * Buf 用于拼接各输出段；所有整数按小端写入。
 * buf_align_zero 在需要时补 0 到指定对齐，供 .align/.balign 使用。
 */

typedef struct {
    uint8_t *p;
    size_t len;
    size_t cap;
} Buf;

static void buf_init(Buf *b)
{
    b->p = NULL;
    b->len = 0;
    b->cap = 0;
}

static void buf_reserve(Buf *b, size_t need)
{
    size_t cap;
    if (need <= b->cap)
        return;
    cap = b->cap ? b->cap : 64;
    while (cap < need)
        cap *= 2;
    b->p = xrealloc(b->p, cap);
    memset(b->p + b->cap, 0, cap - b->cap);
    b->cap = cap;
}

static void buf_put(Buf *b, const void *data, size_t n)
{
    buf_reserve(b, b->len + n);
    memcpy(b->p + b->len, data, n);
    b->len += n;
}

static void buf_byte(Buf *b, uint8_t v)
{
    buf_put(b, &v, 1);
}

static void buf_zero(Buf *b, size_t n)
{
    buf_reserve(b, b->len + n);
    memset(b->p + b->len, 0, n);
    b->len += n;
}

static void buf_align_zero(Buf *b, size_t a)
{
    while (a != 0 && (b->len % a) != 0)
        buf_byte(b, 0);
}

static void buf_w16(Buf *b, uint16_t v)
{
    buf_byte(b, (uint8_t)(v & 0xFF));
    buf_byte(b, (uint8_t)(v >> 8));
}

static void buf_w32(Buf *b, uint32_t v)
{
    int i;
    for (i = 0; i < 4; i++)
        buf_byte(b, (uint8_t)((v >> (8 * i)) & 0xFF));
}

static void buf_w64(Buf *b, uint64_t v)
{
    int i;
    for (i = 0; i < 8; i++)
        buf_byte(b, (uint8_t)((v >> (8 * i)) & 0xFF));
}

/* ---------------- 编码 profile ----------------
 * PROF_NOP : 每条指令写 16-bit 前缀；无因子时线缆值 0x0001（c.nop）
 * PROF_ZERO: 每条指令写 16-bit 前缀；无因子时线缆值 0x0000
 * PROF_NONE: 不写前缀（纯 RISC-V）
 * wire_factor 负责把逻辑因子 0 映射为对应 profile 的“无因子”线缆值。
 */

typedef enum {
    PROF_NOP = 0,
    PROF_ZERO = 1,
    PROF_NONE = 2
} profile_t;

static profile_t g_profile = PROF_NOP;
static uint16_t g_default_factor = 0x0012;
static uint16_t g_cur_factor = 0;
static uint16_t g_insn_factor = 0;

static size_t prefix_len(void)
{
    return g_profile == PROF_NONE ? 0u : 2u;
}

static uint16_t wire_factor(uint16_t f)
{
    if (f == 0x0000u)
        return g_profile == PROF_NOP ? 0x0001u : 0x0000u;
    return f;
}

/* ---------------- 段与符号 ----------------
 * 每个输出段一个 Buf（.bss 只记大小）；g_section 指向当前段。
 * Sym 保存名字、所属段、段内偏移、大小、绑定/类型；g_symmap 提供 O(1) 查找。
 * 未定义符号在第一次被引用时创建，非 .L 局部标签会提升为 GLOBAL。
 */

enum {
    SEC_NONE = 0,
    SEC_TEXT = 1,
    SEC_DATA = 2,
    SEC_BSS = 3,
    SEC_RODATA = 4,
    SEC_INIT = 5,
    SEC_FINI = 6,
    SEC_INIT_ARRAY = 7,
    SEC_FINI_ARRAY = 8,
    SEC_DEBUG_INFO = 9,
    SEC_DEBUG_ABBREV = 10,
    SEC_DEBUG_STR = 11,
    SEC_DEBUG_LINE = 12,
    SEC_ABS = 0xFFF1
};

enum { STB_LOCAL = 0, STB_GLOBAL = 1, STB_WEAK = 2 };
enum { STT_NOTYPE = 0, STT_OBJECT = 1, STT_FUNC = 2, STT_SECTION = 3 };

typedef struct {
    char *name;
    int section;
    uint64_t value;
    uint64_t size;
    int bind;
    int type;
    int defined;
    int explicit_local;     /* 由 .local 显式声明 */
    int id;                 /* ELF 符号表索引 */
} Sym;

static Sym *g_syms;
static size_t g_nsyms;
static size_t g_capsyms;
/* 名字 -> g_syms 下标；把逐个符号的线性扫描降为平均 O(1)。 */
static StrMap g_symmap;

static Buf g_text;
static Buf g_data;
static Buf g_rodata;
static Buf g_init;
static Buf g_fini;
static Buf g_init_array;
static Buf g_fini_array;
static Buf g_debug_info;
static Buf g_debug_abbrev;
static Buf g_debug_str;
static Buf g_debug_line;
static uint64_t g_bss_size;
static int g_section = SEC_TEXT;

static Buf *sec_buffer(int sec)
{
    switch (sec) {
    case SEC_TEXT: return &g_text;
    case SEC_DATA: return &g_data;
    case SEC_RODATA: return &g_rodata;
    case SEC_INIT: return &g_init;
    case SEC_FINI: return &g_fini;
    case SEC_INIT_ARRAY: return &g_init_array;
    case SEC_FINI_ARRAY: return &g_fini_array;
    case SEC_DEBUG_INFO: return &g_debug_info;
    case SEC_DEBUG_ABBREV: return &g_debug_abbrev;
    case SEC_DEBUG_STR: return &g_debug_str;
    case SEC_DEBUG_LINE: return &g_debug_line;
    default: return NULL;
    }
}

static Sym *get_sym(const char *name, int create)
{
    size_t idx;
    if (strmap_get(&g_symmap, name, &idx))
        return &g_syms[idx];
    if (!create)
        return NULL;
    if (g_nsyms == g_capsyms) {
        g_capsyms = g_capsyms ? g_capsyms * 2 : 32;
        g_syms = xrealloc(g_syms, g_capsyms * sizeof(*g_syms));
    }
    {
        Sym *s = &g_syms[g_nsyms];
        memset(s, 0, sizeof(*s));
        s->name = xstrdup(name);
        /* 先保存下标再插入哈希；g_syms 扩容不会影响已保存的下标。 */
        strmap_put(&g_symmap, s->name, g_nsyms);
        g_nsyms++;
        s->section = SEC_NONE;
        s->bind = STB_LOCAL;
        s->type = STT_NOTYPE;
        return s;
    }
}

/* ---------------- 重定位 ----------------
 * Reloc：跨段/未定义符号重定位，编码进 .rela.<section>。
 * DiffFix：同节符号差（.word A-B），因两符号地址都要等布局完成，
 *          在第一遍登记、布局结束后统一回填。
 * 重定位的 offset 指向前缀之后的指令体地址；链接器按对象 e_flags 决定是否加前缀。
 */

#define MAX_INSN_WORDS 16

#define R_XARCH_32 1u
#define R_XARCH_64 2u
#define R_XARCH_BRANCH 16u
#define R_XARCH_JAL 17u
#define R_XARCH_PCREL_HI20 23u
#define R_XARCH_PCREL_LO12_I 24u
#define R_XARCH_HI20 26u
#define R_XARCH_LO12_I 27u
#define R_XARCH_LO12_S 28u

typedef struct {
    int section;
    uint64_t offset;
    uint32_t type;
    char *sym;
    int64_t addend;
} Reloc;

typedef struct DiffFix DiffFix;
struct DiffFix {
    int section;
    uint64_t offset;
    int size;
    char *a;
    char *b;
    DiffFix *next;
};
static DiffFix *g_diffs;

static Reloc *g_relocs;
static size_t g_nrelocs;
static size_t g_caprelocs;

/* 登记一条重定位；若符号尚未出现则创建（外部符号提升为 GLOBAL）。
 * .L 前缀的局部标签不提升，避免前向引用污染全局符号表。 */
static void add_reloc(int section, uint64_t off, uint32_t type,
                      const char *sym, int64_t addend)
{
    if (g_nrelocs == g_caprelocs) {
        g_caprelocs = g_caprelocs ? g_caprelocs * 2 : 16;
        g_relocs = xrealloc(g_relocs, g_caprelocs * sizeof(*g_relocs));
    }
    {
        Sym *s = get_sym(sym, 0);
        if (s == NULL) {
            s = get_sym(sym, 1);
            /* .L* 是局部标签，前向引用不应提升为全局符号 */
            if (strncmp(sym, ".L", 2) != 0)
                s->bind = STB_GLOBAL;   /* 未定义外部符号 */
        }
    }
    g_relocs[g_nrelocs].section = section;
    g_relocs[g_nrelocs].offset = off;
    g_relocs[g_nrelocs].type = type;
    g_relocs[g_nrelocs].sym = xstrdup(sym);
    g_relocs[g_nrelocs].addend = addend;
    g_nrelocs++;
}

static uint64_t current_offset(void)
{
    Buf *b = sec_buffer(g_section);
    if (b != NULL)
        return b->len;
    return g_bss_size;
}

static void sec_advance(size_t n)
{
    Buf *b = sec_buffer(g_section);
    if (b != NULL) {
        buf_zero(b, n);
    } else {
        g_bss_size += n;
    }
}

static void sec_emit(const void *p, size_t n)
{
    Buf *b = sec_buffer(g_section);
    if (b != NULL) {
        buf_put(b, p, n);
    } else {
        g_bss_size += n;
    }
}

/* ---------------- 表达式与寄存器 ----------------
 * 表达式文法（简化）：
 *   expr := [+|-] (number | symbol) { (+|-) number }
 * 即“一个符号/数字 + 若干常量偏移”；不支持符号+符号、乘除、括号。
 * 数字接受 C 风格前缀（0x/0）。
 */

typedef struct {
    int has_sym;
    char sym[128];
    int64_t addend;
} Expr;

/* 解析 expr：首项可以是带符号常量或符号，后续只允许 +/- 常量。
 * 成功返回 0；语法错误返回 -1。符号名限制在 Expr.sym 的容量内。 */
static int parse_expr(const char *s, Expr *e)
{
    e->has_sym = 0;
    e->sym[0] = '\0';
    e->addend = 0;

    while (isspace((unsigned char)*s))
        s++;

    {
        int sign = 1;
        if (*s == '+' || *s == '-') {
            if (*s == '-')
                sign = -1;
            s++;
            while (isspace((unsigned char)*s))
                s++;
        }
        if (isdigit((unsigned char)*s)) {
            char *end = NULL;
            unsigned long long uv;
            errno = 0;
            uv = strtoull(s, &end, 0);
            if (end == s || errno != 0)
                return -1;
            e->addend = (int64_t)(sign < 0 ? (0ULL - uv) : uv);
            s = end;
        } else if (isalpha((unsigned char)*s) || *s == '_' || *s == '.' || *s == '$') {
            size_t n = 0;
            while ((isalnum((unsigned char)*s) || *s == '_' || *s == '.' || *s == '$') && n < sizeof(e->sym) - 1)
                e->sym[n++] = *s++;
            e->sym[n] = '\0';
            e->has_sym = 1;
        } else {
            return -1;
        }
    }

    for (;;) {
        int sign;
        while (isspace((unsigned char)*s))
            s++;
        if (*s != '+' && *s != '-')
            break;
        sign = (*s == '-') ? -1 : 1;
        s++;
        while (isspace((unsigned char)*s))
            s++;
        if (!isdigit((unsigned char)*s))
            return -1;
        {
            char *end = NULL;
            unsigned long long uv;
            errno = 0;
            uv = strtoull(s, &end, 0);
            if (end == s || errno != 0)
                return -1;
            e->addend += (int64_t)(sign < 0 ? (0ULL - uv) : uv);
            s = end;
        }
    }

    while (isspace((unsigned char)*s))
        s++;
    return (*s == '\0') ? 0 : -1;
}

static int parse_const(const char *s, int64_t *v)
{
    Expr e;
    if (parse_expr(s, &e) != 0 || e.has_sym)
        return -1;
    *v = e.addend;
    return 0;
}

static const char *const g_reg_names[32] = {
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2",
    "s0", "s1", "a0", "a1", "a2", "a3", "a4", "a5",
    "a6", "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6"
};

static int parse_reg(const char *s, int *r)
{
    int i;
    if (s[0] == 'x' && s[1] != '\0') {
        char *end = NULL;
        long v = strtol(s + 1, &end, 10);
        if (end != s + 1 && *end == '\0' && v >= 0 && v < 32) {
            *r = (int)v;
            return 0;
        }
    }
    if (strcmp(s, "fp") == 0) {
        *r = 8;
        return 0;
    }
    for (i = 0; i < 32; i++) {
        if (strcmp(s, g_reg_names[i]) == 0) {
            *r = i;
            return 0;
        }
    }
    return -1;
}

/* CSR 名称 -> 编号（也接受 0x300 形式）。 */
static int parse_csr(const char *s, int64_t *out)
{
    static const struct { const char *n; int v; } csrs[] = {
        {"mstatus", 0x300}, {"misa", 0x301}, {"medeleg", 0x302},
        {"mideleg", 0x303}, {"mie", 0x304}, {"mtvec", 0x305},
        {"mcounteren", 0x306}, {"mscratch", 0x340}, {"mepc", 0x341},
        {"mcause", 0x342}, {"mtval", 0x343}, {"mip", 0x344},
        {"pmpcfg0", 0x3A0}, {"pmpaddr0", 0x3B0},
        {"cycle", 0xC00}, {"time", 0xC01}, {"instret", 0xC02}
    };
    size_t i;
    for (i = 0; i < sizeof(csrs) / sizeof(csrs[0]); i++) {
        if (strcmp(s, csrs[i].n) == 0) {
            *out = csrs[i].v;
            return 0;
        }
    }
    return parse_const(s, out);
}

/* 解析内存操作数 "imm(base)"；imm 可为空（视为 0），base 必须是寄存器。
 * 返回 0 成功，-1 格式错误。 */
static int parse_mem(const char *s, int64_t *imm, int *base)
{
    const char *lp = strchr(s, '(');
    const char *rp;
    char immbuf[MAX_OP_LEN];
    char regbuf[MAX_OP_LEN];
    size_t n;

    if (lp == NULL)
        return -1;
    rp = strchr(lp, ')');
    if (rp == NULL)
        return -1;

    n = (size_t)(lp - s);
    if (n >= sizeof(immbuf))
        return -1;
    memcpy(immbuf, s, n);
    immbuf[n] = '\0';
    trim(immbuf);
    if (immbuf[0] == '\0') {
        *imm = 0;
    } else if (parse_const(immbuf, imm) != 0) {
        return -1;
    }

    n = (size_t)(rp - lp - 1);
    if (n >= sizeof(regbuf))
        return -1;
    memcpy(regbuf, lp + 1, n);
    regbuf[n] = '\0';
    trim(regbuf);
    return parse_reg(regbuf, base);
}

/* 按顶层逗号切分操作数；括号/方括号内的逗号不切分（用于 fac(...) 等）。
 * 每项去空白后写入 ops；超过 MAX_OPS/MAX_OP_LEN 返回 -1。 */
static int split_ops(const char *s, char ops[MAX_OPS][MAX_OP_LEN], int *nops)
{
    int depth = 0;
    int n = 0;
    size_t len = 0;
    const char *p;

    if (s == NULL || *s == '\0') {
        *nops = 0;
        return 0;
    }
    for (p = s; ; p++) {
        char c = *p;
        if (c == '\0') {
            if (len > 0) {
                ops[n][len] = '\0';
                trim(ops[n]);
                n++;
            }
            break;
        }
        if (c == '(' || c == '[')
            depth++;
        else if (c == ')' || c == ']')
            depth--;
        if (c == ',' && depth == 0) {
            ops[n][len] = '\0';
            trim(ops[n]);
            n++;
            len = 0;
            if (n >= MAX_OPS)
                return -1;
            continue;
        }
        if (len + 1 >= MAX_OP_LEN)
            return -1;
        ops[n][len++] = c;
    }
    *nops = n;
    return 0;
}

/* ---------------- 指令编码 ----------------
 * enc_r/enc_i/enc_s/enc_b/enc_u/enc_j 按 RISC-V 六种基本格式拼 32 位指令；
 * 立即数只做“取低若干位”的掩码，范围检查由调用方/编码表负责。
 * g_insns 是助记符 -> (opcode/funct3/funct7/格式) 的查找表。
 */

static uint32_t enc_r(uint32_t op, uint32_t f3, uint32_t f7, int rd, int rs1, int rs2)
{
    return (f7 << 25) | ((uint32_t)rs2 << 20) | ((uint32_t)rs1 << 15) |
           (f3 << 12) | ((uint32_t)rd << 7) | op;
}

static uint32_t enc_i(uint32_t op, uint32_t f3, int rd, int rs1, int64_t imm)
{
    return ((uint32_t)(imm & 0xFFF) << 20) | ((uint32_t)rs1 << 15) |
           (f3 << 12) | ((uint32_t)rd << 7) | op;
}

static uint32_t enc_s(uint32_t op, uint32_t f3, int rs1, int rs2, int64_t imm)
{
    uint32_t u = (uint32_t)(imm & 0xFFF);
    return ((u >> 5) << 25) | ((uint32_t)rs2 << 20) | ((uint32_t)rs1 << 15) |
           (f3 << 12) | ((u & 0x1F) << 7) | op;
}

static uint32_t enc_b(uint32_t op, uint32_t f3, int rs1, int rs2, int64_t off)
{
    uint32_t u = (uint32_t)(off & 0x1FFF);
    return (((u >> 12) & 1u) << 31) | (((u >> 5) & 0x3Fu) << 25) |
           ((uint32_t)rs2 << 20) | ((uint32_t)rs1 << 15) | (f3 << 12) |
           (((u >> 1) & 0xFu) << 8) | (((u >> 11) & 1u) << 7) | op;
}

static uint32_t enc_u(uint32_t op, int rd, int64_t imm)
{
    return ((uint32_t)(imm & 0xFFFFF) << 12) | ((uint32_t)rd << 7) | op;
}

static uint32_t enc_j(uint32_t op, int rd, int64_t off)
{
    uint32_t u = (uint32_t)(off & 0x1FFFFF);
    return (((u >> 20) & 1u) << 31) | (((u >> 1) & 0x3FFu) << 21) |
           (((u >> 11) & 1u) << 20) | (((u >> 12) & 0xFFu) << 12) |
           ((uint32_t)rd << 7) | op;
}

typedef enum {
    FMT_R = 0,
    FMT_I,
    FMT_SHIFT,
    FMT_LOAD,
    FMT_S,
    FMT_B,
    FMT_U,
    FMT_J,
    FMT_CSR,
    FMT_CSRI,
    FMT_AMO,
    FMT_LR,
    FMT_SYS
} fmt_t;

typedef struct {
    const char *name;
    fmt_t fmt;
    uint32_t opcode;
    uint32_t funct3;
    uint32_t funct7;
    uint32_t sysimm;
} InsnDef;

static const InsnDef g_insns[] = {
    {"lui", FMT_U, 0x37, 0, 0, 0},
    {"auipc", FMT_U, 0x17, 0, 0, 0},
    {"jal", FMT_J, 0x6F, 0, 0, 0},
    {"jalr", FMT_I, 0x67, 0, 0, 0},

    {"beq", FMT_B, 0x63, 0, 0, 0},
    {"bne", FMT_B, 0x63, 1, 0, 0},
    {"blt", FMT_B, 0x63, 4, 0, 0},
    {"bge", FMT_B, 0x63, 5, 0, 0},
    {"bltu", FMT_B, 0x63, 6, 0, 0},
    {"bgeu", FMT_B, 0x63, 7, 0, 0},

    {"lb", FMT_LOAD, 0x03, 0, 0, 0},
    {"lh", FMT_LOAD, 0x03, 1, 0, 0},
    {"lw", FMT_LOAD, 0x03, 2, 0, 0},
    {"ld", FMT_LOAD, 0x03, 3, 0, 0},
    {"lbu", FMT_LOAD, 0x03, 4, 0, 0},
    {"lhu", FMT_LOAD, 0x03, 5, 0, 0},
    {"lwu", FMT_LOAD, 0x03, 6, 0, 0},

    {"sb", FMT_S, 0x23, 0, 0, 0},
    {"sh", FMT_S, 0x23, 1, 0, 0},
    {"sw", FMT_S, 0x23, 2, 0, 0},
    {"sd", FMT_S, 0x23, 3, 0, 0},

    {"addi", FMT_I, 0x13, 0, 0, 0},
    {"slti", FMT_I, 0x13, 2, 0, 0},
    {"sltiu", FMT_I, 0x13, 3, 0, 0},
    {"xori", FMT_I, 0x13, 4, 0, 0},
    {"ori", FMT_I, 0x13, 6, 0, 0},
    {"andi", FMT_I, 0x13, 7, 0, 0},
    {"addiw", FMT_I, 0x1B, 0, 0, 0},

    {"slli", FMT_SHIFT, 0x13, 1, 0x00, 0},
    {"srli", FMT_SHIFT, 0x13, 5, 0x00, 0},
    {"srai", FMT_SHIFT, 0x13, 5, 0x10, 0},
    {"slliw", FMT_SHIFT, 0x1B, 1, 0x00, 0},
    {"srliw", FMT_SHIFT, 0x1B, 5, 0x00, 0},
    {"sraiw", FMT_SHIFT, 0x1B, 5, 0x20, 0},

    {"add", FMT_R, 0x33, 0, 0x00, 0},
    {"sub", FMT_R, 0x33, 0, 0x20, 0},
    {"sll", FMT_R, 0x33, 1, 0x00, 0},
    {"slt", FMT_R, 0x33, 2, 0x00, 0},
    {"sltu", FMT_R, 0x33, 3, 0x00, 0},
    {"xor", FMT_R, 0x33, 4, 0x00, 0},
    {"srl", FMT_R, 0x33, 5, 0x00, 0},
    {"sra", FMT_R, 0x33, 5, 0x20, 0},
    {"or", FMT_R, 0x33, 6, 0x00, 0},
    {"and", FMT_R, 0x33, 7, 0x00, 0},

    {"addw", FMT_R, 0x3B, 0, 0x00, 0},
    {"subw", FMT_R, 0x3B, 0, 0x20, 0},
    {"sllw", FMT_R, 0x3B, 1, 0x00, 0},
    {"srlw", FMT_R, 0x3B, 5, 0x00, 0},
    {"sraw", FMT_R, 0x3B, 5, 0x20, 0},

    {"mul", FMT_R, 0x33, 0, 0x01, 0},
    {"mulh", FMT_R, 0x33, 1, 0x01, 0},
    {"mulhsu", FMT_R, 0x33, 2, 0x01, 0},
    {"mulhu", FMT_R, 0x33, 3, 0x01, 0},
    {"div", FMT_R, 0x33, 4, 0x01, 0},
    {"divu", FMT_R, 0x33, 5, 0x01, 0},
    {"rem", FMT_R, 0x33, 6, 0x01, 0},
    {"remu", FMT_R, 0x33, 7, 0x01, 0},
    {"mulw", FMT_R, 0x3B, 0, 0x01, 0},
    {"divw", FMT_R, 0x3B, 4, 0x01, 0},
    {"divuw", FMT_R, 0x3B, 5, 0x01, 0},
    {"remw", FMT_R, 0x3B, 6, 0x01, 0},
    {"remuw", FMT_R, 0x3B, 7, 0x01, 0},

    {"ecall", FMT_SYS, 0x73, 0, 0, 0x000},
    {"ebreak", FMT_SYS, 0x73, 0, 0, 0x001},
    {"mret", FMT_SYS, 0x73, 0, 0, 0x302},
    {"wfi", FMT_SYS, 0x73, 0, 0, 0x105},
    {"csrrw", FMT_CSR, 0x73, 1, 0, 0},
    {"csrrs", FMT_CSR, 0x73, 2, 0, 0},
    {"csrrc", FMT_CSR, 0x73, 3, 0, 0},
    {"csrrwi", FMT_CSRI, 0x73, 5, 0, 0},
    {"csrrsi", FMT_CSRI, 0x73, 6, 0, 0},
    {"csrrci", FMT_CSRI, 0x73, 7, 0, 0},

    {"lr.w", FMT_LR, 0x2F, 2, 0x08, 0},
    {"lr.d", FMT_LR, 0x2F, 3, 0x08, 0},
    {"sc.w", FMT_AMO, 0x2F, 2, 0x0C, 0},
    {"sc.d", FMT_AMO, 0x2F, 3, 0x0C, 0},
    {"amoswap.w", FMT_AMO, 0x2F, 2, 0x04, 0},
    {"amoswap.d", FMT_AMO, 0x2F, 3, 0x04, 0},
    {"amoadd.w", FMT_AMO, 0x2F, 2, 0x00, 0},
    {"amoadd.d", FMT_AMO, 0x2F, 3, 0x00, 0},
    {"amoxor.w", FMT_AMO, 0x2F, 2, 0x10, 0},
    {"amoxor.d", FMT_AMO, 0x2F, 3, 0x10, 0},
    {"amoand.w", FMT_AMO, 0x2F, 2, 0x30, 0},
    {"amoand.d", FMT_AMO, 0x2F, 3, 0x30, 0},
    {"amoor.w", FMT_AMO, 0x2F, 2, 0x20, 0},
    {"amoor.d", FMT_AMO, 0x2F, 3, 0x20, 0},
    {"amomin.w", FMT_AMO, 0x2F, 2, 0x40, 0},
    {"amomin.d", FMT_AMO, 0x2F, 3, 0x40, 0},
    {"amomax.w", FMT_AMO, 0x2F, 2, 0x50, 0},
    {"amomax.d", FMT_AMO, 0x2F, 3, 0x50, 0},
    {"amominu.w", FMT_AMO, 0x2F, 2, 0x60, 0},
    {"amominu.d", FMT_AMO, 0x2F, 3, 0x60, 0},
    {"amomaxu.w", FMT_AMO, 0x2F, 2, 0x70, 0},
    {"amomaxu.d", FMT_AMO, 0x2F, 3, 0x70, 0},
    {"fence", FMT_SYS, 0x0F, 0, 0, 0x0FF},
    {"fence.i", FMT_SYS, 0x0F, 1, 0, 0x000}
};

static const InsnDef *find_insn(const char *name)
{
    size_t i;
    for (i = 0; i < sizeof(g_insns) / sizeof(g_insns[0]); i++) {
        if (strcmp(g_insns[i].name, name) == 0)
            return &g_insns[i];
    }
    return NULL;
}

static int is_pseudo(const char *name)
{
    static const char *const p[] = {
        "nop", "ret", "mv", "li", "la", "j", "jr", "call", "beqz", "bnez",
        "neg", "not", "seqz", "snez", "sltz", "sgtz",
        "ble", "bgt", "bleu", "bgtu",
        "csrw", "csrs", "csrc", "csrr",
        "csrwi", "csrsi", "csrci"
    };
    size_t i;
    for (i = 0; i < sizeof(p) / sizeof(p[0]); i++) {
        if (strcmp(p[i], name) == 0)
            return 1;
    }
    return 0;
}

/* 支持的整数 RVC 助记符（2 字节指令体；带前缀时总长 4 字节）。 */
static int is_rvc_mnem(const char *name)
{
    static const char *const p[] = {
        "c.nop", "c.ebreak",
        "c.addi", "c.addiw", "c.li", "c.lui", "c.addi16sp", "c.addi4spn",
        "c.slli", "c.srli", "c.srai", "c.andi",
        "c.sub", "c.xor", "c.or", "c.and", "c.subw", "c.addw",
        "c.mv", "c.add", "c.jr", "c.jalr", "c.j", "c.beqz", "c.bnez",
        "c.lw", "c.sw", "c.ld", "c.sd",
        "c.lwsp", "c.swsp", "c.ldsp", "c.sdsp"
    };
    size_t i;
    for (i = 0; i < sizeof(p) / sizeof(p[0]); i++) {
        if (strcmp(p[i], name) == 0)
            return 1;
    }
    return 0;
}

/* 压缩寄存器 x8..x15 -> 3 位编号；其他返回 -1。 */
static int rvc_creg(int r)
{
    return (r >= 8 && r <= 15) ? r - 8 : -1;
}

static int rvc_range(int64_t v, int64_t lo, int64_t hi, int64_t align,
                     const char *what, char *err, size_t errsz)
{
    if (v < lo || v > hi || (align > 1 && (v % align) != 0)) {
        snprintf(err, errsz, "%s out of range: %lld", what, (long long)v);
        return -1;
    }
    return 0;
}

typedef struct {
    int is_reloc;
    int64_t off;
    uint32_t type;
    char sym[128];
    int64_t addend;
} Target;

static int resolve_target(const char *op, uint64_t pc, uint32_t reltype,
                          int cur_sec, Target *t, char *err, size_t errsz)
{
    Expr e;

    memset(t, 0, sizeof(*t));
    if (parse_expr(op, &e) != 0) {
        snprintf(err, errsz, "bad target: %s", op);
        return -1;
    }
    if (e.has_sym) {
        Sym *s = get_sym(e.sym, 0);
        if (s != NULL && s->defined &&
            (s->section == cur_sec || s->section == SEC_ABS)) {
            /* 同一输出节内才可直接算相对偏移；跨节必须交给链接器。 */
            t->is_reloc = 0;
            t->off = (int64_t)(s->value + (uint64_t)e.addend) - (int64_t)pc;
        } else {
            if (s == NULL)
                (void)get_sym(e.sym, 1);
            t->is_reloc = 1;
            t->type = reltype;
            snprintf(t->sym, sizeof(t->sym), "%s", e.sym);
            t->addend = e.addend;
            t->off = 0;
        }
    } else {
        t->is_reloc = 0;
        t->off = e.addend - (int64_t)pc;
    }
    if (!t->is_reloc && (t->off & 1) != 0) {
        snprintf(err, errsz, "target not 2-byte aligned: %s", op);
        return -1;
    }
    return 0;
}

typedef struct {
    uint32_t type;
    char sym[128];
    int64_t addend;
    int word;
} RelocReq;

typedef enum {
    RK_NONE = 0,
    RK_HI20,
    RK_LO12,
    RK_PCREL_HI20,
    RK_PCREL_LO
} relkind_t;

static void add_req(RelocReq reqs[2], int *nreqs, uint32_t type,
                    const char *sym, int64_t addend, int word)
{
    RelocReq *r;
    if (*nreqs >= 2)
        return;
    r = &reqs[*nreqs];
    snprintf(r->sym, sizeof(r->sym), "%s", sym);
    r->type = type;
    r->addend = addend;
    r->word = word;
    (*nreqs)++;
}

static int parse_reloc_expr(const char *s, relkind_t *kind, Expr *e)
{
    const char *p;
    const char *end;
    char buf[MAX_OP_LEN];
    size_t n;

    *kind = RK_NONE;
    if (s == NULL || s[0] != '%')
        return 0;
    p = s + 1;
    if (strncmp(p, "pcrel_hi", 8) == 0 && p[8] == '(') {
        *kind = RK_PCREL_HI20;
        p += 9;
    } else if (strncmp(p, "pcrel_lo", 8) == 0 && p[8] == '(') {
        *kind = RK_PCREL_LO;
        p += 9;
    } else if (strncmp(p, "hi", 2) == 0 && p[2] == '(') {
        *kind = RK_HI20;
        p += 3;
    } else if (strncmp(p, "lo", 2) == 0 && p[2] == '(') {
        *kind = RK_LO12;
        p += 3;
    } else {
        return -1;
    }
    end = strrchr(p, ')');
    if (end == NULL)
        return -1;
    n = (size_t)(end - p);
    if (n >= sizeof(buf))
        return -1;
    memcpy(buf, p, n);
    buf[n] = '\0';
    trim(buf);
    if (parse_expr(buf, e) != 0 || !e->has_sym)
        return -1;
    return 1;
}

static int li_word_count(int64_t v)
{
    int n = 1;
    int i;
    uint64_t u;
    if (v >= -2048 && v <= 2047)
        return 1;
    if (v >= -2147483648LL && v <= 2147481599LL)
        return 2;
    u = (uint64_t)v;
    n = 1; /* 最高 4 位 */
    for (i = 4; i >= 0; i--) {
        if (((u >> (12 * i)) & 0xFFF) >= 2048)
            n += 3;
        else
            n += 2;
    }
    return n;
}

/* 展开 64 位 li；out 可为 NULL（仅计数）。返回字数。 */
static int li_expand(int rd, int64_t v, uint32_t *out)
{
    int n = 0;
    int i;
    uint64_t u;
    if (v >= -2048 && v <= 2047) {
        if (out) out[n] = enc_i(0x13, 0, rd, 0, v);
        return 1;
    }
    if (v >= -2147483648LL && v <= 2147481599LL) {
        uint64_t uhi = ((uint64_t)v + 0x800ULL) >> 12;
        int64_t lo = (int64_t)((uint64_t)v - (uhi << 12));
        if (out) {
            out[0] = enc_u(0x37, rd, (int64_t)(uhi & 0xfffffULL));
            out[1] = enc_i(0x13, 0, rd, rd, lo);
        }
        return 2;
    }
    u = (uint64_t)v;
    if (out) out[n] = enc_i(0x13, 0, rd, 0, (int64_t)((u >> 60) & 0xF));
    n++;
    for (i = 4; i >= 0; i--) {
        int c = (int)((u >> (12 * i)) & 0xFFF);
        if (c >= 2048) {
            if (out) out[n] = enc_i(0x13, 0, rd, rd, 1);
            n++;
            c -= 4096;
        }
        if (out) out[n] = enc_i(0x13, 1, rd, rd, 12);
        n++;
        if (out) out[n] = enc_i(0x13, 0, rd, rd, c);
        n++;
    }
    return n;
}

/* 编码一条整数 RVC 指令（16 位）。标签分支仅支持同节内已定义符号，
 * 跨节/外部目标需先展开为 32 位指令（链接器尚无 RVC 重定位）。 */
/* 编码一条整数 RVC（16 位指令体）。
 * 支持的 c.* 助记符见 is_rvc_mnem；标签分支只接受同节已定义目标。
 * 返回 0 成功，-1 失败并在 err 中写入原因。 */
static int encode_rvc(const char *mnem, char ops[MAX_OPS][MAX_OP_LEN], int nops,
                      uint64_t pc, int cur_sec, uint16_t *out,
                      char *err, size_t errsz)
{
    int rd, rs1, rs2, rdp, rs1p, rs2p;
    int64_t imm;
    uint32_t u;

    *out = 0;

    if (strcmp(mnem, "c.nop") == 0) {
        if (nops != 0) {
            snprintf(err, errsz, "c.nop takes no operands");
            return -1;
        }
        *out = 0x0001u;
        return 0;
    }
    if (strcmp(mnem, "c.ebreak") == 0) {
        if (nops != 0) {
            snprintf(err, errsz, "c.ebreak takes no operands");
            return -1;
        }
        *out = 0x9002u;
        return 0;
    }

    if (strcmp(mnem, "c.addi") == 0 || strcmp(mnem, "c.addiw") == 0 ||
        strcmp(mnem, "c.li") == 0) {
        uint32_t f3 = (strcmp(mnem, "c.addi") == 0) ? 0u :
                      (strcmp(mnem, "c.addiw") == 0) ? 1u : 2u;
        if (nops != 2 || parse_reg(ops[0], &rd) != 0 ||
            parse_const(ops[1], &imm) != 0) {
            snprintf(err, errsz, "%s expects rd, imm", mnem);
            return -1;
        }
        if (f3 != 0 && rd == 0) {
            snprintf(err, errsz, "%s: rd=0 is reserved", mnem);
            return -1;
        }
        if (imm < -32 || imm > 31) {
            snprintf(err, errsz, "%s immediate out of range: %lld",
                     mnem, (long long)imm);
            return -1;
        }
        u = (uint32_t)imm & 0x3Fu;
        *out = (uint16_t)((f3 << 13) | (((u >> 5) & 1u) << 12) |
                          ((uint32_t)rd << 7) | ((u & 0x1Fu) << 2) | 1u);
        return 0;
    }

    if (strcmp(mnem, "c.lui") == 0) {
        if (nops != 2 || parse_reg(ops[0], &rd) != 0 ||
            parse_const(ops[1], &imm) != 0) {
            snprintf(err, errsz, "c.lui expects rd, imm6");
            return -1;
        }
        if (rd == 0 || rd == 2) {
            snprintf(err, errsz, "c.lui: rd must not be zero/sp");
            return -1;
        }
        if (imm == 0 || imm < -32 || imm > 31) {
            snprintf(err, errsz, "c.lui immediate out of range: %lld",
                     (long long)imm);
            return -1;
        }
        u = (uint32_t)imm & 0x3Fu;
        *out = (uint16_t)(0x6000u | (((u >> 5) & 1u) << 12) |
                          ((uint32_t)rd << 7) | ((u & 0x1Fu) << 2) | 1u);
        return 0;
    }

    if (strcmp(mnem, "c.addi16sp") == 0) {
        if (nops == 2) {
            if (parse_reg(ops[0], &rd) != 0 || rd != 2 ||
                parse_const(ops[1], &imm) != 0) {
                snprintf(err, errsz, "c.addi16sp expects sp, imm");
                return -1;
            }
        } else if (nops == 1) {
            if (parse_const(ops[0], &imm) != 0) {
                snprintf(err, errsz, "c.addi16sp expects imm");
                return -1;
            }
        } else {
            snprintf(err, errsz, "c.addi16sp expects sp, imm");
            return -1;
        }
        if (imm == 0) {
            snprintf(err, errsz, "c.addi16sp immediate must be non-zero");
            return -1;
        }
        if (rvc_range(imm, -512, 496, 16, "c.addi16sp imm",
                      err, errsz) != 0)
            return -1;
        u = (uint32_t)imm & 0x3FFu;
        *out = (uint16_t)(0x6000u | (((u >> 9) & 1u) << 12) | (2u << 7) |
                          (((u >> 4) & 1u) << 6) | (((u >> 6) & 1u) << 5) |
                          (((u >> 7) & 3u) << 3) | (((u >> 5) & 1u) << 2) |
                          1u);
        return 0;
    }

    if (strcmp(mnem, "c.addi4spn") == 0) {
        if (nops == 3) {
            if (parse_reg(ops[0], &rd) != 0 || parse_reg(ops[1], &rs1) != 0 ||
                rs1 != 2 || parse_const(ops[2], &imm) != 0) {
                snprintf(err, errsz, "c.addi4spn expects rd, sp, imm");
                return -1;
            }
        } else if (nops == 2) {
            if (parse_reg(ops[0], &rd) != 0 ||
                parse_const(ops[1], &imm) != 0) {
                snprintf(err, errsz, "c.addi4spn expects rd, imm");
                return -1;
            }
        } else {
            snprintf(err, errsz, "c.addi4spn expects rd, sp, imm");
            return -1;
        }
        rdp = rvc_creg(rd);
        if (rdp < 0) {
            snprintf(err, errsz, "c.addi4spn: rd must be x8..x15");
            return -1;
        }
        if (imm == 0) {
            snprintf(err, errsz, "c.addi4spn immediate must be non-zero");
            return -1;
        }
        if (rvc_range(imm, 4, 1020, 4, "c.addi4spn imm",
                      err, errsz) != 0)
            return -1;
        u = (uint32_t)imm & 0xFFFu;
        *out = (uint16_t)((((u >> 4) & 3u) << 11) |
                          (((u >> 6) & 0xFu) << 7) |
                          (((u >> 2) & 1u) << 6) |
                          (((u >> 3) & 1u) << 5) |
                          ((uint32_t)rdp << 2));
        return 0;
    }

    if (strcmp(mnem, "c.lw") == 0 || strcmp(mnem, "c.ld") == 0 ||
        strcmp(mnem, "c.sw") == 0 || strcmp(mnem, "c.sd") == 0) {
        int is_load = (mnem[2] == 'l');
        uint32_t f3;
        if (nops != 2) {
            snprintf(err, errsz, "%s expects reg, offset(base)", mnem);
            return -1;
        }
        if (is_load) {
            if (parse_reg(ops[0], &rd) != 0 ||
                parse_mem(ops[1], &imm, &rs1) != 0) {
                snprintf(err, errsz, "%s expects rd, offset(base)", mnem);
                return -1;
            }
            rdp = rvc_creg(rd);
        } else {
            if (parse_reg(ops[0], &rs2) != 0 ||
                parse_mem(ops[1], &imm, &rs1) != 0) {
                snprintf(err, errsz, "%s expects rs2, offset(base)", mnem);
                return -1;
            }
            rdp = rvc_creg(rs2);
        }
        rs1p = rvc_creg(rs1);
        if (rdp < 0 || rs1p < 0) {
            snprintf(err, errsz, "%s: regs must be x8..x15", mnem);
            return -1;
        }
        if (mnem[3] == 'w') {
            if (rvc_range(imm, 0, 124, 4, mnem, err, errsz) != 0)
                return -1;
            f3 = is_load ? 2u : 6u;
            u = (uint32_t)imm;
            *out = (uint16_t)((f3 << 13) | (((u >> 3) & 7u) << 10) |
                              ((uint32_t)rs1p << 7) |
                              (((u >> 2) & 1u) << 6) |
                              (((u >> 6) & 1u) << 5) |
                              ((uint32_t)rdp << 2));
        } else {
            if (rvc_range(imm, 0, 248, 8, mnem, err, errsz) != 0)
                return -1;
            f3 = is_load ? 3u : 7u;
            u = (uint32_t)imm;
            *out = (uint16_t)((f3 << 13) | (((u >> 3) & 7u) << 10) |
                              ((uint32_t)rs1p << 7) |
                              (((u >> 6) & 3u) << 5) |
                              ((uint32_t)rdp << 2));
        }
        return 0;
    }

    if (strcmp(mnem, "c.lwsp") == 0 || strcmp(mnem, "c.ldsp") == 0 ||
        strcmp(mnem, "c.swsp") == 0 || strcmp(mnem, "c.sdsp") == 0) {
        int is_load = (mnem[2] == 'l');
        int is_64 = (mnem[3] == 'd');
        if (nops != 2 ||
            parse_mem(ops[1], &imm, &rs1) != 0 || rs1 != 2) {
            snprintf(err, errsz, "%s expects reg, offset(sp)", mnem);
            return -1;
        }
        if (is_load) {
            if (parse_reg(ops[0], &rd) != 0) {
                snprintf(err, errsz, "%s expects rd, offset(sp)", mnem);
                return -1;
            }
            if (rd == 0) {
                snprintf(err, errsz, "%s: rd=0 is reserved", mnem);
                return -1;
            }
            rs2 = rd;
        } else {
            if (parse_reg(ops[0], &rs2) != 0) {
                snprintf(err, errsz, "%s expects rs2, offset(sp)", mnem);
                return -1;
            }
        }
        u = (uint32_t)imm;
        if (!is_64) {
            if (rvc_range(imm, 0, 252, 4, mnem, err, errsz) != 0)
                return -1;
            if (is_load) {
                *out = (uint16_t)((2u << 13) | (((u >> 5) & 1u) << 12) |
                                  ((uint32_t)rs2 << 7) |
                                  (((u >> 2) & 7u) << 4) |
                                  (((u >> 6) & 3u) << 2) | 2u);
            } else {
                *out = (uint16_t)((6u << 13) | (((u >> 2) & 0xFu) << 9) |
                                  (((u >> 6) & 3u) << 7) |
                                  ((uint32_t)rs2 << 2) | 2u);
            }
        } else {
            if (rvc_range(imm, 0, 504, 8, mnem, err, errsz) != 0)
                return -1;
            if (is_load) {
                *out = (uint16_t)((3u << 13) | (((u >> 5) & 1u) << 12) |
                                  ((uint32_t)rs2 << 7) |
                                  (((u >> 3) & 3u) << 5) |
                                  (((u >> 6) & 7u) << 2) | 2u);
            } else {
                *out = (uint16_t)((7u << 13) | (((u >> 3) & 7u) << 10) |
                                  (((u >> 6) & 7u) << 7) |
                                  ((uint32_t)rs2 << 2) | 2u);
            }
        }
        return 0;
    }

    if (strcmp(mnem, "c.mv") == 0 || strcmp(mnem, "c.add") == 0) {
        uint32_t hi = (strcmp(mnem, "c.add") == 0) ? 0x1000u : 0u;
        if (nops != 2 || parse_reg(ops[0], &rd) != 0 ||
            parse_reg(ops[1], &rs2) != 0) {
            snprintf(err, errsz, "%s expects rd, rs2", mnem);
            return -1;
        }
        if (rd == 0 || rs2 == 0) {
            snprintf(err, errsz, "%s: rd/rs2 must be non-zero", mnem);
            return -1;
        }
        *out = (uint16_t)(0x8000u | hi | ((uint32_t)rd << 7) |
                          ((uint32_t)rs2 << 2) | 2u);
        return 0;
    }

    if (strcmp(mnem, "c.jr") == 0 || strcmp(mnem, "c.jalr") == 0) {
        int jalr = (mnem[3] == 'a');
        if (nops != 1 || parse_reg(ops[0], &rs1) != 0) {
            snprintf(err, errsz, "%s expects rs1", mnem);
            return -1;
        }
        if (rs1 == 0) {
            snprintf(err, errsz, "%s: rs1=0 is reserved", mnem);
            return -1;
        }
        *out = (uint16_t)((jalr ? 0x9000u : 0x8000u) |
                          ((uint32_t)rs1 << 7) | 2u);
        return 0;
    }

    if (strcmp(mnem, "c.slli") == 0) {
        if (nops != 2 || parse_reg(ops[0], &rd) != 0 ||
            parse_const(ops[1], &imm) != 0) {
            snprintf(err, errsz, "c.slli expects rd, shamt");
            return -1;
        }
        if (rd == 0) {
            snprintf(err, errsz, "c.slli: rd=0 is reserved");
            return -1;
        }
        if (rvc_range(imm, 0, 63, 1, "c.slli shamt", err, errsz) != 0)
            return -1;
        u = (uint32_t)imm;
        *out = (uint16_t)((((u >> 5) & 1u) << 12) |
                          ((uint32_t)rd << 7) | ((u & 0x1Fu) << 2) | 2u);
        return 0;
    }

    if (strcmp(mnem, "c.srli") == 0 || strcmp(mnem, "c.srai") == 0 ||
        strcmp(mnem, "c.andi") == 0) {
        uint32_t sel;
        if (strcmp(mnem, "c.srli") == 0) sel = 0;
        else if (strcmp(mnem, "c.srai") == 0) sel = 1;
        else sel = 2;
        if (nops != 2 || parse_reg(ops[0], &rd) != 0 ||
            parse_const(ops[1], &imm) != 0) {
            snprintf(err, errsz, "%s expects rd, imm", mnem);
            return -1;
        }
        rdp = rvc_creg(rd);
        if (rdp < 0) {
            snprintf(err, errsz, "%s: rd must be x8..x15", mnem);
            return -1;
        }
        if (sel == 2) {
            if (imm < -32 || imm > 31) {
                snprintf(err, errsz, "c.andi immediate out of range: %lld",
                         (long long)imm);
                return -1;
            }
        } else if (rvc_range(imm, 0, 63, 1, mnem, err, errsz) != 0) {
            return -1;
        }
        u = (uint32_t)imm & 0x3Fu;
        *out = (uint16_t)(0x8000u | (sel << 10) | ((uint32_t)rdp << 7) |
                          (((u >> 5) & 1u) << 12) |
                          ((u & 0x1Fu) << 2) | 1u);
        return 0;
    }

    if (strcmp(mnem, "c.sub") == 0 || strcmp(mnem, "c.xor") == 0 ||
        strcmp(mnem, "c.or") == 0 || strcmp(mnem, "c.and") == 0 ||
        strcmp(mnem, "c.subw") == 0 || strcmp(mnem, "c.addw") == 0) {
        uint32_t f2 = 0;
        uint32_t hi = 0;
        if (strcmp(mnem, "c.sub") == 0) { f2 = 0; hi = 0; }
        else if (strcmp(mnem, "c.xor") == 0) { f2 = 1; hi = 0; }
        else if (strcmp(mnem, "c.or") == 0) { f2 = 2; hi = 0; }
        else if (strcmp(mnem, "c.and") == 0) { f2 = 3; hi = 0; }
        else if (strcmp(mnem, "c.subw") == 0) { f2 = 0; hi = 1; }
        else { f2 = 1; hi = 1; }
        if (nops != 2 || parse_reg(ops[0], &rd) != 0 ||
            parse_reg(ops[1], &rs2) != 0) {
            snprintf(err, errsz, "%s expects rd, rs2", mnem);
            return -1;
        }
        rdp = rvc_creg(rd);
        rs2p = rvc_creg(rs2);
        if (rdp < 0 || rs2p < 0) {
            snprintf(err, errsz, "%s: regs must be x8..x15", mnem);
            return -1;
        }
        *out = (uint16_t)(0x8C00u | (hi << 12) | ((uint32_t)rdp << 7) |
                          (f2 << 5) | ((uint32_t)rs2p << 2) | 1u);
        return 0;
    }

    if (strcmp(mnem, "c.j") == 0) {
        Target t;
        if (nops != 1 ||
            resolve_target(ops[0], pc, R_XARCH_JAL, cur_sec, &t,
                           err, errsz) != 0)
            return -1;
        if (t.is_reloc) {
            snprintf(err, errsz,
                     "c.j target must be defined in the same section");
            return -1;
        }
        if (rvc_range(t.off, -2048, 2046, 2, "c.j offset", err, errsz) != 0)
            return -1;
        u = (uint32_t)t.off & 0xFFFu;
        *out = (uint16_t)((5u << 13) | (((u >> 11) & 1u) << 12) |
                          (((u >> 4) & 1u) << 11) |
                          (((u >> 8) & 3u) << 9) |
                          (((u >> 10) & 1u) << 8) |
                          (((u >> 6) & 1u) << 7) |
                          (((u >> 7) & 1u) << 6) |
                          (((u >> 1) & 7u) << 3) |
                          (((u >> 5) & 1u) << 2) | 1u);
        return 0;
    }

    if (strcmp(mnem, "c.beqz") == 0 || strcmp(mnem, "c.bnez") == 0) {
        Target t;
        uint32_t f3 = (strcmp(mnem, "c.beqz") == 0) ? 6u : 7u;
        if (nops != 2 || parse_reg(ops[0], &rs1) != 0 ||
            resolve_target(ops[1], pc, R_XARCH_BRANCH, cur_sec, &t,
                           err, errsz) != 0) {
            snprintf(err, errsz, "%s expects rs1, label", mnem);
            return -1;
        }
        rs1p = rvc_creg(rs1);
        if (rs1p < 0) {
            snprintf(err, errsz, "%s: rs1 must be x8..x15", mnem);
            return -1;
        }
        if (t.is_reloc) {
            snprintf(err, errsz,
                     "%s target must be defined in the same section", mnem);
            return -1;
        }
        if (rvc_range(t.off, -256, 254, 2, mnem, err, errsz) != 0)
            return -1;
        u = (uint32_t)t.off & 0x1FFu;
        *out = (uint16_t)((f3 << 13) | (((u >> 8) & 1u) << 12) |
                          (((u >> 3) & 3u) << 10) |
                          ((uint32_t)rs1p << 7) |
                          (((u >> 6) & 3u) << 5) |
                          (((u >> 1) & 3u) << 3) |
                          (((u >> 5) & 1u) << 2) | 1u);
        return 0;
    }

    snprintf(err, errsz, "internal: unhandled RVC mnemonic %s", mnem);
    return -1;
}

/* 编码一条 32 位指令或伪指令。
 * words 输出 1..MAX_INSN_WORDS 个字；reqs 输出最多 2 个重定位需求
 * （例如 la 需要 HI20 + LO12_I，或 PCREL_HI20 + PCREL_LO12_I）。
 * 返回 0 成功，-1 失败并在 err 中写入原因。 */
static int encode_one(const char *mnem, char ops[MAX_OPS][MAX_OP_LEN], int nops,
                      uint64_t pc, int cur_sec, uint32_t out[MAX_INSN_WORDS], int *nwords,
                      RelocReq reqs[2], int *nreqs,
                      char *err, size_t errsz)
{
    int rd, rs1, rs2;
    int64_t imm;

    *nwords = 1;
    *nreqs = 0;

    if (strcmp(mnem, "nop") == 0) {
        out[0] = 0x00000013u;
        return 0;
    }
    if (strcmp(mnem, "ret") == 0) {
        out[0] = enc_i(0x67, 0, 0, 1, 0);
        return 0;
    }
    if (strcmp(mnem, "csrw") == 0 || strcmp(mnem, "csrs") == 0 ||
        strcmp(mnem, "csrc") == 0) {
        int64_t csr;
        int f3 = (mnem[3] == 'w') ? 1 : (mnem[3] == 's' ? 2 : 3);
        if (nops != 2 || parse_csr(ops[0], &csr) != 0 ||
            parse_reg(ops[1], &rs1) != 0) {
            snprintf(err, errsz, "%s expects csr, rs", mnem);
            return -1;
        }
        out[0] = ((uint32_t)csr << 20) | ((uint32_t)rs1 << 15) |
                 ((uint32_t)f3 << 12) | 0x73u;
        return 0;
    }
    if (strcmp(mnem, "csrwi") == 0 || strcmp(mnem, "csrsi") == 0 ||
        strcmp(mnem, "csrci") == 0) {
        int64_t csr, uimm;
        int f3 = (mnem[3] == 'w') ? 5 : (mnem[3] == 's' ? 6 : 7);
        if (nops != 2 || parse_csr(ops[0], &csr) != 0 ||
            parse_const(ops[1], &uimm) != 0 || uimm < 0 || uimm > 31) {
            snprintf(err, errsz, "%s expects csr, uimm(0..31)", mnem);
            return -1;
        }
        out[0] = ((uint32_t)csr << 20) | ((uint32_t)uimm << 15) |
                 ((uint32_t)f3 << 12) | 0x73u;
        return 0;
    }
    if (strcmp(mnem, "csrr") == 0) {
        int64_t csr;
        if (nops != 2 || parse_reg(ops[0], &rd) != 0 ||
            parse_csr(ops[1], &csr) != 0) {
            snprintf(err, errsz, "csrr expects rd, csr");
            return -1;
        }        out[0] = ((uint32_t)csr << 20) | ((uint32_t)2 << 12) |
                 ((uint32_t)rd << 7) | 0x73u;
        return 0;
    }
    if (strcmp(mnem, "mv") == 0) {
        if (nops != 2 || parse_reg(ops[0], &rd) != 0 || parse_reg(ops[1], &rs1) != 0) {
            snprintf(err, errsz, "mv expects rd, rs");
            return -1;
        }
        out[0] = enc_i(0x13, 0, rd, rs1, 0);
        return 0;
    }
    if (strcmp(mnem, "li") == 0) {
        if (nops != 2 || parse_reg(ops[0], &rd) != 0 ||
            parse_const(ops[1], &imm) != 0) {
            snprintf(err, errsz, "li expects rd, constant");
            return -1;
        }
        *nwords = li_expand(rd, imm, out);
        return 0;
    }
    if (strcmp(mnem, "la") == 0) {
        Expr e;
        if (nops != 2 || parse_reg(ops[0], &rd) != 0 ||
            parse_expr(ops[1], &e) != 0 || !e.has_sym) {
            snprintf(err, errsz, "la expects rd, symbol");
            return -1;
        }
        out[0] = enc_u(0x37, rd, 0);
        out[1] = enc_i(0x13, 0, rd, rd, 0);
        *nwords = 2;
        add_req(reqs, nreqs, R_XARCH_HI20, e.sym, e.addend, 0);
        add_req(reqs, nreqs, R_XARCH_LO12_I, e.sym, e.addend, 1);
        return 0;
    }
    if (strcmp(mnem, "j") == 0) {
        Target t;
        if (nops != 1 || resolve_target(ops[0], pc, R_XARCH_JAL, cur_sec, &t, err, errsz) != 0)
            return -1;
        if (t.is_reloc) {
            out[0] = enc_j(0x6F, 0, 0);
            add_req(reqs, nreqs, t.type, t.sym, t.addend, 0);
        } else {
            if (t.off < -1048576 || t.off > 1048574) {
                snprintf(err, errsz, "jal offset out of range");
                return -1;
            }
            out[0] = enc_j(0x6F, 0, t.off);
        }
        return 0;
    }
    if (strcmp(mnem, "jr") == 0) {
        if (nops != 1 || parse_reg(ops[0], &rs1) != 0) {
            snprintf(err, errsz, "jr expects rs");
            return -1;
        }
        out[0] = enc_i(0x67, 0, 0, rs1, 0);
        return 0;
    }
    if (strcmp(mnem, "call") == 0) {
        Target t;
        if (nops != 1 || resolve_target(ops[0], pc, R_XARCH_JAL, cur_sec, &t, err, errsz) != 0)
            return -1;
        if (t.is_reloc) {
            out[0] = enc_j(0x6F, 1, 0);
            add_req(reqs, nreqs, t.type, t.sym, t.addend, 0);
        } else {
            if (t.off < -1048576 || t.off > 1048574) {
                snprintf(err, errsz, "call offset out of range");
                return -1;
            }
            out[0] = enc_j(0x6F, 1, t.off);
        }
        return 0;
    }
    if (strcmp(mnem, "beqz") == 0 || strcmp(mnem, "bnez") == 0) {
        uint32_t f3 = (mnem[1] == 'e') ? 0u : 1u;
        Target t;
        if (nops != 2 || parse_reg(ops[0], &rs1) != 0 ||
            resolve_target(ops[1], pc, R_XARCH_BRANCH, cur_sec, &t, err, errsz) != 0)
            return -1;
        if (t.is_reloc) {
            out[0] = enc_b(0x63, f3, rs1, 0, 0);
            add_req(reqs, nreqs, t.type, t.sym, t.addend, 0);
        } else {
            if (t.off < -4096 || t.off > 4094) {
                snprintf(err, errsz, "branch offset out of range");
                return -1;
            }
            out[0] = enc_b(0x63, f3, rs1, 0, t.off);
        }
        return 0;
    }
    if (strcmp(mnem, "neg") == 0) {
        if (nops != 2 || parse_reg(ops[0], &rd) != 0 || parse_reg(ops[1], &rs1) != 0) {
            snprintf(err, errsz, "neg expects rd, rs");
            return -1;
        }
        out[0] = enc_r(0x33, 0, 0x20, rd, 0, rs1);
        return 0;
    }
    if (strcmp(mnem, "not") == 0) {
        if (nops != 2 || parse_reg(ops[0], &rd) != 0 || parse_reg(ops[1], &rs1) != 0) {
            snprintf(err, errsz, "not expects rd, rs");
            return -1;
        }
        out[0] = enc_i(0x13, 4, rd, rs1, -1);
        return 0;
    }
    if (strcmp(mnem, "seqz") == 0 || strcmp(mnem, "snez") == 0) {
        if (nops != 2 || parse_reg(ops[0], &rd) != 0 || parse_reg(ops[1], &rs1) != 0) {
            snprintf(err, errsz, "%s expects rd, rs", mnem);
            return -1;
        }
        if (mnem[1] == 'e')
            out[0] = enc_i(0x13, 3, rd, rs1, 1);
        else
            out[0] = enc_r(0x33, 3, 0, rd, 0, rs1);
        return 0;
    }
    if (strcmp(mnem, "sltz") == 0 || strcmp(mnem, "sgtz") == 0) {
        if (nops != 2 || parse_reg(ops[0], &rd) != 0 || parse_reg(ops[1], &rs1) != 0) {
            snprintf(err, errsz, "%s expects rd, rs", mnem);
            return -1;
        }
        if (mnem[1] == 'l')
            out[0] = enc_r(0x33, 2, 0, rd, rs1, 0);
        else
            out[0] = enc_r(0x33, 2, 0, rd, 0, rs1);
        return 0;
    }
    if (strcmp(mnem, "ble") == 0 || strcmp(mnem, "bgt") == 0 ||
        strcmp(mnem, "bleu") == 0 || strcmp(mnem, "bgtu") == 0) {
        uint32_t f3;
        Target t;
        if (nops != 3 || parse_reg(ops[0], &rs1) != 0 ||
            parse_reg(ops[1], &rs2) != 0 ||
            resolve_target(ops[2], pc, R_XARCH_BRANCH, cur_sec, &t, err, errsz) != 0)
            return -1;
        if (strcmp(mnem, "ble") == 0) f3 = 5;
        else if (strcmp(mnem, "bgt") == 0) f3 = 4;
        else if (strcmp(mnem, "bleu") == 0) f3 = 7;
        else f3 = 6;
        /* 交换 rs1/rs2 */
        if (t.is_reloc) {
            out[0] = enc_b(0x63, f3, rs2, rs1, 0);
            add_req(reqs, nreqs, t.type, t.sym, t.addend, 0);
        } else {
            if (t.off < -4096 || t.off > 4094) {
                snprintf(err, errsz, "branch offset out of range");
                return -1;
            }
            out[0] = enc_b(0x63, f3, rs2, rs1, t.off);
        }
        return 0;
    }

    {
        const InsnDef *d = find_insn(mnem);
        if (d == NULL) {
            snprintf(err, errsz, "unknown mnemonic: %s", mnem);
            return -1;
        }
        switch (d->fmt) {
        case FMT_R:
            if (nops != 3 || parse_reg(ops[0], &rd) != 0 ||
                parse_reg(ops[1], &rs1) != 0 || parse_reg(ops[2], &rs2) != 0) {
                snprintf(err, errsz, "%s expects rd, rs1, rs2", mnem);
                return -1;
            }
            out[0] = enc_r(d->opcode, d->funct3, d->funct7, rd, rs1, rs2);
            return 0;

        case FMT_I:
            if (strcmp(mnem, "jalr") == 0) {
                if (nops == 2) {
                    if (parse_reg(ops[0], &rd) != 0 || parse_mem(ops[1], &imm, &rs1) != 0) {
                        snprintf(err, errsz, "jalr expects rd, imm(rs1)");
                        return -1;
                    }
                } else if (nops == 3) {
                    if (parse_reg(ops[0], &rd) != 0 || parse_reg(ops[1], &rs1) != 0 ||
                        parse_const(ops[2], &imm) != 0) {
                        snprintf(err, errsz, "jalr expects rd, rs1, imm");
                        return -1;
                    }
                } else {
                    snprintf(err, errsz, "jalr expects 2 or 3 operands");
                    return -1;
                }
            } else {
                relkind_t rk;
                Expr e;
                int rr;
                if (nops != 3 || parse_reg(ops[0], &rd) != 0 ||
                    parse_reg(ops[1], &rs1) != 0) {
                    snprintf(err, errsz, "%s expects rd, rs1, imm", mnem);
                    return -1;
                }
                rr = parse_reloc_expr(ops[2], &rk, &e);
                if (rr < 0) {
                    snprintf(err, errsz, "bad relocation expression: %s", ops[2]);
                    return -1;
                }
                if (rr > 0) {
                    uint32_t rt;
                    if (rk == RK_LO12)
                        rt = R_XARCH_LO12_I;
                    else if (rk == RK_PCREL_LO)
                        rt = R_XARCH_PCREL_LO12_I;
                    else {
                        snprintf(err, errsz, "%s expects %%lo(sym)", mnem);
                        return -1;
                    }
                    out[0] = enc_i(d->opcode, d->funct3, rd, rs1, 0);
                    add_req(reqs, nreqs, rt, e.sym, e.addend, 0);
                    return 0;
                }
                if (parse_const(ops[2], &imm) != 0) {
                    snprintf(err, errsz, "%s expects rd, rs1, imm", mnem);
                    return -1;
                }
            }
            if (imm < -2048 || imm > 2047) {
                snprintf(err, errsz, "immediate out of 12-bit range");
                return -1;
            }
            out[0] = enc_i(d->opcode, d->funct3, rd, rs1, imm);
            return 0;

        case FMT_SHIFT:
            if (nops != 3 || parse_reg(ops[0], &rd) != 0 ||
                parse_reg(ops[1], &rs1) != 0 || parse_const(ops[2], &imm) != 0) {
                snprintf(err, errsz, "%s expects rd, rs1, shamt", mnem);
                return -1;
            }
            if (d->opcode == 0x1B) {
                if (imm < 0 || imm > 31) {
                    snprintf(err, errsz, "shamt out of 5-bit range");
                    return -1;
                }
                out[0] = enc_i(d->opcode, d->funct3, rd, rs1,
                               (int64_t)((d->funct7 << 5) | (uint32_t)imm));
            } else {
                if (imm < 0 || imm > 63) {
                    snprintf(err, errsz, "shamt out of 6-bit range");
                    return -1;
                }
                out[0] = enc_i(d->opcode, d->funct3, rd, rs1,
                               (int64_t)((d->funct7 << 6) | (uint32_t)imm));
            }
            return 0;

        case FMT_LOAD:
            if (nops != 2 || parse_reg(ops[0], &rd) != 0 ||
                parse_mem(ops[1], &imm, &rs1) != 0) {
                snprintf(err, errsz, "%s expects rd, imm(rs1)", mnem);
                return -1;
            }
            if (imm < -2048 || imm > 2047) {
                snprintf(err, errsz, "load offset out of 12-bit range");
                return -1;
            }
            out[0] = enc_i(d->opcode, d->funct3, rd, rs1, imm);
            return 0;

        case FMT_S:
            if (nops != 2 || parse_reg(ops[0], &rs2) != 0 ||
                parse_mem(ops[1], &imm, &rs1) != 0) {
                snprintf(err, errsz, "%s expects rs2, imm(rs1)", mnem);
                return -1;
            }
            if (imm < -2048 || imm > 2047) {
                snprintf(err, errsz, "store offset out of 12-bit range");
                return -1;
            }
            out[0] = enc_s(d->opcode, d->funct3, rs1, rs2, imm);
            return 0;

        case FMT_B: {
            Target t;
            if (nops != 3 || parse_reg(ops[0], &rs1) != 0 ||
                parse_reg(ops[1], &rs2) != 0 ||
                resolve_target(ops[2], pc, R_XARCH_BRANCH, cur_sec, &t, err, errsz) != 0)
                return -1;
            if (t.is_reloc) {
                out[0] = enc_b(d->opcode, d->funct3, rs1, rs2, 0);
                add_req(reqs, nreqs, t.type, t.sym, t.addend, 0);
            } else {
                if (t.off < -4096 || t.off > 4094) {
                    snprintf(err, errsz, "branch offset out of range");
                    return -1;
                }
                out[0] = enc_b(d->opcode, d->funct3, rs1, rs2, t.off);
            }
            return 0;
        }

        case FMT_U: {
            relkind_t rk;
            Expr e;
            int rr;
            if (nops != 2 || parse_reg(ops[0], &rd) != 0) {
                snprintf(err, errsz, "%s expects rd, imm20", mnem);
                return -1;
            }
            rr = parse_reloc_expr(ops[1], &rk, &e);
            if (rr < 0) {
                snprintf(err, errsz, "bad relocation expression: %s", ops[1]);
                return -1;
            }
            if (rr > 0) {
                uint32_t rt;
                if (d->opcode == 0x37 && rk != RK_HI20) {
                    snprintf(err, errsz, "lui expects %%hi(sym)");
                    return -1;
                }
                if (d->opcode == 0x17 && rk != RK_PCREL_HI20) {
                    snprintf(err, errsz, "auipc expects %%pcrel_hi(sym)");
                    return -1;
                }
                rt = (d->opcode == 0x37) ? R_XARCH_HI20 : R_XARCH_PCREL_HI20;
                out[0] = enc_u(d->opcode, rd, 0);
                add_req(reqs, nreqs, rt, e.sym, e.addend, 0);
                return 0;
            }
            if (parse_const(ops[1], &imm) != 0) {
                snprintf(err, errsz, "%s expects rd, imm20", mnem);
                return -1;
            }
            if (imm < -524288 || imm > 1048575) {
                snprintf(err, errsz, "u-immediate out of range");
                return -1;
            }
            out[0] = enc_u(d->opcode, rd, imm);
            return 0;
        }

        case FMT_J: {
            Target t;
            if (nops == 1) {
                rd = 1;
                if (resolve_target(ops[0], pc, R_XARCH_JAL, cur_sec, &t, err, errsz) != 0)
                    return -1;
            } else if (nops == 2) {
                if (parse_reg(ops[0], &rd) != 0 ||
                    resolve_target(ops[1], pc, R_XARCH_JAL, cur_sec, &t, err, errsz) != 0)
                    return -1;
            } else {
                snprintf(err, errsz, "jal expects [rd,] target");
                return -1;
            }
            if (t.is_reloc) {
                out[0] = enc_j(d->opcode, rd, 0);
                add_req(reqs, nreqs, t.type, t.sym, t.addend, 0);
            } else {
                if (t.off < -1048576 || t.off > 1048574) {
                    snprintf(err, errsz, "jal offset out of range");
                    return -1;
                }
                out[0] = enc_j(d->opcode, rd, t.off);
            }
            return 0;
        }

        case FMT_CSR: {
            int64_t csr;
            if (nops != 3 || parse_reg(ops[0], &rd) != 0 ||
                parse_csr(ops[1], &csr) != 0 ||
                parse_reg(ops[2], &rs1) != 0) {
                snprintf(err, errsz, "%s expects rd, csr, rs1", mnem);
                return -1;
            }
            out[0] = ((uint32_t)csr << 20) | ((uint32_t)rs1 << 15) |
                     (d->funct3 << 12) | ((uint32_t)rd << 7) | d->opcode;
            return 0;
        }

        case FMT_CSRI: {
            int64_t csr, uimm;
            if (nops != 3 || parse_reg(ops[0], &rd) != 0 ||
                parse_csr(ops[1], &csr) != 0 ||
                parse_const(ops[2], &uimm) != 0 || uimm < 0 || uimm > 31) {
                snprintf(err, errsz, "%s expects rd, csr, uimm(0..31)", mnem);
                return -1;
            }
            out[0] = ((uint32_t)csr << 20) | ((uint32_t)uimm << 15) |
                     (d->funct3 << 12) | ((uint32_t)rd << 7) | d->opcode;
            return 0;
        }

        case FMT_SYS:
            if (nops != 0) {
                snprintf(err, errsz, "%s takes no operands", mnem);
                return -1;
            }
            out[0] = (d->sysimm << 20) | (d->funct3 << 12) | d->opcode;
            return 0;

        case FMT_AMO: {
            int64_t off;
            if (nops != 3 || parse_reg(ops[0], &rd) != 0 ||
                parse_reg(ops[1], &rs2) != 0 ||
                parse_mem(ops[2], &off, &rs1) != 0 || off != 0) {
                snprintf(err, errsz, "%s expects rd, rs2, (rs1)", mnem);
                return -1;
            }
            out[0] = ((uint32_t)d->funct7 << 25) | ((uint32_t)rs2 << 20) |
                     ((uint32_t)rs1 << 15) | (d->funct3 << 12) |
                     ((uint32_t)rd << 7) | d->opcode;
            return 0;
        }

        case FMT_LR: {
            int64_t off;
            if (nops != 2 || parse_reg(ops[0], &rd) != 0 ||
                parse_mem(ops[1], &off, &rs1) != 0 || off != 0) {
                snprintf(err, errsz, "%s expects rd, (rs1)", mnem);
                return -1;
            }
            out[0] = ((uint32_t)d->funct7 << 25) | ((uint32_t)rs1 << 15) |
                     (d->funct3 << 12) | ((uint32_t)rd << 7) | d->opcode;
            return 0;
        }
    }
    }

    snprintf(err, errsz, "internal: unhandled mnemonic %s", mnem);
    return -1;
}

/* ---------------- 解析辅助 ----------------
 * strip_comment：去掉 # 或 // 注释（字符串内的 # 不处理）。
 * find_label_colon：找顶层 ':'（跳过字符串与括号），用于一行多语句的标签。
 * parse_fac：解析 fac(0xN)/fac(none) 前缀，返回 0=无前缀, 1=有前缀, -1=错误。
 */

static void strip_comment(char *s)
{
    int in_str = 0;
    char *p;
    for (p = s; *p != '\0'; p++) {
        if (*p == '"') {
            in_str = !in_str;
            continue;
        }
        if (!in_str && (*p == '#' || (p[0] == '/' && p[1] == '/'))) {
            *p = '\0';
            return;
        }
    }
}

static char *find_label_colon(char *s)
{
    int in_str = 0;
    int depth = 0;
    char *p;
    for (p = s; *p != '\0'; p++) {
        if (*p == '"') {
            in_str = !in_str;
            continue;
        }
        if (in_str)
            continue;
        if (*p == '(')
            depth++;
        else if (*p == ')')
            depth--;
        else if (*p == ':' && depth == 0)
            return p;
    }
    return NULL;
}

static int parse_fac(char **ps)
{
    char *s = *ps;
    char *p;
    char *end;
    char buf[MAX_OP_LEN];
    size_t n;
    Expr e;

    if (strncmp(s, "fac", 3) != 0)
        return 0;
    p = s + 3;
    while (isspace((unsigned char)*p))
        p++;
    if (*p != '(')
        return 0;
    p++;
    end = strchr(p, ')');
    if (end == NULL)
        return -1;
    n = (size_t)(end - p);
    if (n >= sizeof(buf))
        return -1;
    memcpy(buf, p, n);
    buf[n] = '\0';
    trim(buf);
    if (strcmp(buf, "none") == 0) {
        g_insn_factor = 0;
    } else {
        if (parse_expr(buf, &e) != 0 || e.has_sym)
            return -1;
        if (e.addend < 0 || e.addend > 0xFFFF)
            return -1;
        if (e.addend == 0x0001)
            return -1;
        g_insn_factor = (uint16_t)e.addend;
    }
    *ps = end + 1;
    return 1;
}

/* ---------------- 第一遍：符号/布局 ----------------
 * pass1 只“记形状”，不编码：
 *   - 处理标签、伪指令、段切换与数据；
 *   - 对指令记录 (offset, factor, is_rvc, mnem, ops) 到 g_recs；
 *   - 更新段大小/符号地址，登记同节符号差（DiffFix）。
 * 这样第二遍编码前所有符号地址已知，标签分支可回填。
 */

typedef struct {
    uint64_t offset;
    uint16_t factor;
    int section;
    int is_rvc;
    char *mnem;
    char *ops;
    int line;
} InsnRec;

static InsnRec *g_recs;
static size_t g_nrecs;
static size_t g_caprecs;

static void add_rec(uint64_t off, uint16_t factor, int is_rvc,
                    const char *mnem, const char *ops, int line)
{
    if (g_nrecs == g_caprecs) {
        g_caprecs = g_caprecs ? g_caprecs * 2 : 64;
        g_recs = xrealloc(g_recs, g_caprecs * sizeof(*g_recs));
    }
    g_recs[g_nrecs].offset = off;
    g_recs[g_nrecs].factor = factor;
    g_recs[g_nrecs].section = g_section;
    g_recs[g_nrecs].is_rvc = is_rvc;
    g_recs[g_nrecs].mnem = xstrdup(mnem);
    g_recs[g_nrecs].ops = xstrdup(ops);
    g_recs[g_nrecs].line = line;
    g_nrecs++;
}

static int insn_nwords(const char *mnem, char ops[MAX_OPS][MAX_OP_LEN], int nops,
                       size_t *nwords, char *err, size_t errsz)
{
    if (strcmp(mnem, "li") == 0) {
        int64_t imm;
        if (nops != 2 || parse_const(ops[1], &imm) != 0) {
            snprintf(err, errsz, "li expects rd, constant");
            return -1;
        }
        *nwords = (size_t)li_word_count(imm);
        return 0;
    }
    if (strcmp(mnem, "la") == 0) {
        Expr e;
        if (nops != 2 || parse_expr(ops[1], &e) != 0 || !e.has_sym) {
            snprintf(err, errsz, "la expects rd, symbol");
            return -1;
        }
        *nwords = 2;
        return 0;
    }
    if (is_rvc_mnem(mnem)) {
        *nwords = 1;
        return 0;
    }
    if (is_pseudo(mnem) || find_insn(mnem) != NULL) {
        *nwords = 1;
        return 0;
    }
    snprintf(err, errsz, "unknown mnemonic: %s", mnem);
    return -1;
}

static void align_section(int64_t align, int line)
{
    if (align <= 0) {
        err_at(line, "bad alignment");
    }
    if (g_section == SEC_TEXT || g_section == SEC_INIT ||
        g_section == SEC_FINI) {
        Buf *b = sec_buffer(g_section);
        size_t guard = 0;
        while ((b->len % (size_t)align) != 0) {
            if (prefix_len() != 0) {
                uint16_t w = wire_factor(g_cur_factor);
                buf_byte(b, (uint8_t)(w & 0xFF));
                buf_byte(b, (uint8_t)(w >> 8));
            }
            buf_w32(b, 0x00000013u);
            if (++guard > 1000000) {
                err_at(line, "alignment unreachable in code section");
            }
        }
    } else if (g_section != SEC_BSS) {
        buf_align_zero(sec_buffer(g_section), (size_t)align);
    } else {
        while ((g_bss_size % (uint64_t)align) != 0)
            g_bss_size++;
    }
}

static void emit_data_value(int size, int64_t v)
{
    int i;
    if (g_section == SEC_BSS) {
        g_bss_size += (uint64_t)size;
        return;
    }
    for (i = 0; i < size; i++) {
        uint8_t b = (uint8_t)((uint64_t)v >> (8 * i));
        sec_emit(&b, 1);
    }
}

static void emit_string(const char *s, int nul)
{
    Buf tmp;
    buf_init(&tmp);
    if (*s != '"')
        return;
    s++;
    while (*s != '\0' && *s != '"') {
        if (*s == '\\') {
            s++;
            switch (*s) {
            case 'n': buf_byte(&tmp, '\n'); s++; break;
            case 't': buf_byte(&tmp, '\t'); s++; break;
            case 'r': buf_byte(&tmp, '\r'); s++; break;
            case '0': buf_byte(&tmp, 0); s++; break;
            case '\\': buf_byte(&tmp, '\\'); s++; break;
            case '"': buf_byte(&tmp, '"'); s++; break;
            default: buf_byte(&tmp, (uint8_t)*s); s++; break;
            }
        } else {
            buf_byte(&tmp, (uint8_t)*s);
            s++;
        }
    }
    if (nul)
        buf_byte(&tmp, 0);
    sec_emit(tmp.p, tmp.len);
    free(tmp.p);
}

/* 定义标签：记录到当前段偏移；重复定义报错。 */
static void define_label(const char *name, int line)
{
    Sym *s = get_sym(name, 1);
    if (s->defined)
        err_at(line, "duplicate label: %s", name);
    s->defined = 1;
    s->section = g_section;
    s->value = current_offset();
}

static int parse_two_syms(const char *s, char *a, size_t capa,
                          char *b, size_t capb)
{
    const char *minus = strchr(s, '-');
    size_t n;
    if (minus == NULL || strchr(minus + 1, '-') != NULL)
        return -1;
    n = (size_t)(minus - s);
    if (n >= capa)
        return -1;
    memcpy(a, s, n);
    a[n] = '\0';
    snprintf(b, capb, "%s", minus + 1);
    trim(a);
    trim(b);
    if (a[0] == '\0' || b[0] == '\0')
        return -1;
    if (!(isalpha((unsigned char)a[0]) || a[0] == '_' || a[0] == '.') ||
        !(isalpha((unsigned char)b[0]) || b[0] == '_' || b[0] == '.'))
        return -1;
    return 0;
}

static void add_diff_fix(int section, uint64_t offset, int size,
                         const char *a, const char *b)
{
    DiffFix *d = xmalloc(sizeof(*d));
    d->section = section;
    d->offset = offset;
    d->size = size;
    d->a = xstrdup(a);
    d->b = xstrdup(b);
    d->next = g_diffs;
    g_diffs = d;
}

/* 布局完成后回填同节符号差 A-B（用于 .word/.quad 等数据表达式）。 */
static void resolve_diffs(void)
{
    DiffFix *d;
    for (d = g_diffs; d != NULL; d = d->next) {
        Sym *sa = get_sym(d->a, 0);
        Sym *sb = get_sym(d->b, 0);
        Buf *buf;
        uint64_t v;
        int k;
        if (sa == NULL || sb == NULL || !sa->defined || !sb->defined)
            die("unresolved symbol difference");
        if (sa->section != sb->section)
            die("symbol difference across sections");
        v = sa->value - sb->value;
        buf = sec_buffer(d->section);
        if (buf == NULL || d->offset + (uint64_t)d->size > buf->len)
            die("internal: bad diff fixup");
        for (k = 0; k < d->size; k++)
            buf->p[d->offset + (uint64_t)k] = (uint8_t)(v >> (8 * k));
    }
}

/* 处理一条伪指令；s 已去注释/去空白，line 用于诊断。 */
static void handle_directive(char *s, int line)
{
    char *p = s;
    char name[64];
    size_t n = 0;

    while (*p != '\0' && !isspace((unsigned char)*p) && n < sizeof(name) - 1)
        name[n++] = *p++;
    name[n] = '\0';
    lower(name);
    while (isspace((unsigned char)*p))
        p++;
    trim(p);

    if (strcmp(name, ".text") == 0) {
        g_section = SEC_TEXT;
        return;
    }
    if (strcmp(name, ".data") == 0) {
        g_section = SEC_DATA;
        return;
    }
    if (strcmp(name, ".bss") == 0) {
        g_section = SEC_BSS;
        return;
    }
    if (strcmp(name, ".rodata") == 0) {
        g_section = SEC_RODATA;
        return;
    }
    if (strcmp(name, ".init") == 0) {
        g_section = SEC_INIT;
        return;
    }
    if (strcmp(name, ".fini") == 0) {
        g_section = SEC_FINI;
        return;
    }
    if (strcmp(name, ".init_array") == 0) {
        g_section = SEC_INIT_ARRAY;
        return;
    }
    if (strcmp(name, ".fini_array") == 0) {
        g_section = SEC_FINI_ARRAY;
        return;
    }
    if (strcmp(name, ".debug_info") == 0) {
        g_section = SEC_DEBUG_INFO;
        return;
    }
    if (strcmp(name, ".debug_abbrev") == 0) {
        g_section = SEC_DEBUG_ABBREV;
        return;
    }
    if (strcmp(name, ".debug_str") == 0) {
        g_section = SEC_DEBUG_STR;
        return;
    }
    if (strcmp(name, ".debug_line") == 0) {
        g_section = SEC_DEBUG_LINE;
        return;
    }
    if (strcmp(name, ".section") == 0) {
        if (strncmp(p, ".text", 5) == 0)
            g_section = SEC_TEXT;
        else if (strncmp(p, ".data", 5) == 0)
            g_section = SEC_DATA;
        else if (strncmp(p, ".rodata", 7) == 0)
            g_section = SEC_RODATA;
        else if (strncmp(p, ".bss", 4) == 0)
            g_section = SEC_BSS;
        else if (strncmp(p, ".debug_info", 11) == 0)
            g_section = SEC_DEBUG_INFO;
        else if (strncmp(p, ".debug_abbrev", 13) == 0)
            g_section = SEC_DEBUG_ABBREV;
        else if (strncmp(p, ".debug_str", 10) == 0)
            g_section = SEC_DEBUG_STR;
        else if (strncmp(p, ".debug_line", 11) == 0)
            g_section = SEC_DEBUG_LINE;
        else if (strncmp(p, ".init_array", 11) == 0)
            g_section = SEC_INIT_ARRAY;
        else if (strncmp(p, ".fini_array", 11) == 0)
            g_section = SEC_FINI_ARRAY;
        else if (strncmp(p, ".init", 5) == 0)
            g_section = SEC_INIT;
        else if (strncmp(p, ".fini", 5) == 0)
            g_section = SEC_FINI;
        else
            err_at(line, "unsupported section: %s", p);
        return;
    }
    if (strcmp(name, ".globl") == 0 || strcmp(name, ".global") == 0) {
        Sym *s = get_sym(p, 1);
        s->bind = STB_GLOBAL;
        s->explicit_local = 0;
        return;
    }
    if (strcmp(name, ".local") == 0) {
        Sym *s = get_sym(p, 1);
        s->bind = STB_LOCAL;
        s->explicit_local = 1;
        return;
    }
    if (strcmp(name, ".weak") == 0) {
        Sym *s = get_sym(p, 1);
        s->bind = STB_WEAK;
        s->explicit_local = 0;
        return;
    }
    if (strcmp(name, ".extern") == 0) {
        (void)get_sym(p, 1);
        return;
    }
    if (strcmp(name, ".type") == 0) {
        char *comma = strchr(p, ',');
        char *ty;
        if (comma == NULL)
            return;
        *comma = '\0';
        trim(p);
        ty = comma + 1;
        trim(ty);
        while (*ty == '@' || *ty == '%')
            ty++;
        {
            Sym *sym = get_sym(p, 1);
            if (strcmp(ty, "function") == 0)
                sym->type = STT_FUNC;
            else if (strcmp(ty, "object") == 0)
                sym->type = STT_OBJECT;
            else
                sym->type = STT_NOTYPE;
        }
        return;
    }
    if (strcmp(name, ".size") == 0) {
        /* .size sym, .-sym 或 .size sym, 常量
         * 记录符号字节大小；函数/对象大小会进入 ELF 符号表 st_size。 */
        char *comma = strchr(p, ',');
        char *rhs;
        Sym *sym;
        if (comma == NULL)
            return;
        *comma = '\0';
        trim(p);
        rhs = comma + 1;
        trim(rhs);
        sym = get_sym(p, 1);
        if (rhs[0] == '.' && rhs[1] == '-') {
            char *other = rhs + 2;
            Sym *base;
            trim(other);
            /* 支持 .-sym 与别名 .-other（如 _exit 与 exit 同址）。 */
            base = get_sym(other, 0);
            if (base != NULL && base->defined && base->section == g_section) {
                uint64_t cur = current_offset();
                sym->size = (cur >= base->value) ? (cur - base->value) : 0;
            }
        } else {
            int64_t v;
            if (parse_const(rhs, &v) == 0 && v >= 0)
                sym->size = (uint64_t)v;
        }
        return;
    }
    if (strcmp(name, ".file") == 0 || strcmp(name, ".ident") == 0 ||
        strcmp(name, ".hidden") == 0 || strcmp(name, ".protected") == 0 ||
        strcmp(name, ".internal") == 0 || strncmp(name, ".cfi_", 5) == 0) {
        return;
    }
    if (strcmp(name, ".option") == 0) {
        char optbuf[64];
        size_t olen;
        while (*p == ' ' || *p == '\t')
            p++;
        olen = strlen(p);
        while (olen > 0 && (p[olen - 1] == ' ' || p[olen - 1] == '\t' ||
                            p[olen - 1] == '\r' || p[olen - 1] == '\n'))
            olen--;
        if (olen >= sizeof(optbuf))
            err_at(line, "unsupported .option directive (use --prefix=nop|zero|none)");
        memcpy(optbuf, p, olen);
        optbuf[olen] = '\0';
        if (strcmp(optbuf, "rvc") == 0 || strcmp(optbuf, "norvc") == 0)
            return;
        err_at(line, "unsupported .option directive (use --prefix=nop|zero|none)");
    }
    if (strcmp(name, ".factor") == 0) {
        if (strcmp(p, "none") == 0) {
            g_cur_factor = 0;
        } else if (strcmp(p, "default") == 0) {
            g_cur_factor = g_default_factor;
        } else {
            Expr e;
            if (parse_expr(p, &e) != 0 || e.has_sym)
                err_at(line, "bad .factor value");
            if (e.addend < 0 || e.addend > 0xFFFF || e.addend == 0x0001)
                err_at(line, "invalid .factor value");
            g_cur_factor = (uint16_t)e.addend;
        }
        return;
    }
    if (strcmp(name, ".align") == 0 || strcmp(name, ".p2align") == 0) {
        int64_t v;
        if (parse_const(p, &v) != 0 || v < 0 || v > 20)
            err_at(line, "bad alignment");
        align_section((int64_t)1 << v, line);
        return;
    }
    if (strcmp(name, ".balign") == 0) {
        int64_t v;
        if (parse_const(p, &v) != 0 || v <= 0)
            err_at(line, "bad alignment");
        align_section(v, line);
        return;
    }
    if (strcmp(name, ".uleb128") == 0 || strcmp(name, ".sleb128") == 0) {
        int64_t v;
        int is_signed = (name[1] == 's');
        if (parse_const(p, &v) != 0)
            err_at(line, "bad LEB128 value");
        if (!is_signed) {
            uint64_t u = (uint64_t)v;
            do {
                uint8_t b = (uint8_t)(u & 0x7Fu);
                u >>= 7;
                if (u != 0)
                    b |= 0x80u;
                sec_emit(&b, 1);
            } while (u != 0);
        } else {
            int more = 1;
            while (more) {
                uint8_t b = (uint8_t)((uint64_t)v & 0x7Fu);
                int sign = (b & 0x40u) != 0;
                v >>= 7;
                if ((v == 0 && !sign) || (v == -1 && sign))
                    more = 0;
                else
                    b |= 0x80u;
                sec_emit(&b, 1);
            }
        }
        return;
    }
    if (strcmp(name, ".byte") == 0 || strcmp(name, ".half") == 0 ||
        strcmp(name, ".short") == 0 || strcmp(name, ".word") == 0 ||
        strcmp(name, ".long") == 0 || strcmp(name, ".quad") == 0) {
        char items[MAX_OPS][MAX_OP_LEN];
        int cnt = 0;
        int size;
        int i;
        if (strcmp(name, ".byte") == 0)
            size = 1;
        else if (strcmp(name, ".half") == 0 || strcmp(name, ".short") == 0)
            size = 2;
        else if (strcmp(name, ".word") == 0 || strcmp(name, ".long") == 0)
            size = 4;
        else
            size = 8;
        if (split_ops(p, items, &cnt) != 0)
            err_at(line, "bad data list");
        for (i = 0; i < cnt; i++) {
            int64_t v;
            Expr e;
            char sa[256], sb[256];
            if (parse_const(items[i], &v) == 0) {
                emit_data_value(size, v);
            } else if (parse_two_syms(items[i], sa, sizeof(sa),
                                      sb, sizeof(sb)) == 0) {
                uint64_t off = current_offset();
                emit_data_value(size, 0);
                add_diff_fix(g_section, off, size, sa, sb);
            } else if (parse_expr(items[i], &e) == 0 && e.has_sym && size >= 4) {
                Sym *s = get_sym(e.sym, 0);
                if (s != NULL && s->defined && s->section == SEC_ABS) {
                    emit_data_value(size, (int64_t)(s->value + (uint64_t)e.addend));
                } else {
                    uint64_t off;
                    if (g_section == SEC_BSS)
                        err_at(line, "relocation in .bss is not supported");
                    off = current_offset();
                    emit_data_value(size, 0);
                    add_reloc(g_section, off,
                              size == 4 ? R_XARCH_32 : R_XARCH_64,
                              e.sym, e.addend);
                }
            } else {
                err_at(line, "data value must be a constant or symbol");
            }
        }
        return;
    }
    if (strcmp(name, ".zero") == 0 || strcmp(name, ".space") == 0 ||
        strcmp(name, ".skip") == 0) {
        int64_t v;
        if (parse_const(p, &v) != 0 || v < 0)
            err_at(line, "bad .zero size");
        if (g_section == SEC_BSS)
            g_bss_size += (uint64_t)v;
        else
            buf_zero(sec_buffer(g_section), (size_t)v);
        return;
    }
    if (strcmp(name, ".ascii") == 0 || strcmp(name, ".asciz") == 0 ||
        strcmp(name, ".string") == 0) {
        emit_string(p, strcmp(name, ".ascii") != 0);
        return;
    }
    if (strcmp(name, ".equ") == 0 || strcmp(name, ".set") == 0) {
        char *comma = strchr(p, ',');
        int64_t v;
        Sym *sym;
        if (comma == NULL)
            err_at(line, ".equ expects name, value");
        *comma = '\0';
        trim(p);
        if (parse_const(comma + 1, &v) != 0)
            err_at(line, ".equ value must be a constant");
        sym = get_sym(p, 1);
        sym->defined = 1;
        sym->section = SEC_ABS;
        sym->value = (uint64_t)v;
        return;
    }

    err_at(line, "unsupported directive: %s", name);
}

/* 处理一条指令：第一遍只登记位置/助记符/操作数，编码在 pass2 完成。 */
static void handle_instruction(char *s, int line)
{
    char *p = s;
    char mnem[64];
    size_t n = 0;
    char ops[MAX_OPS][MAX_OP_LEN];
    int nops = 0;
    size_t nwords = 0;
    int is_rvc;
    char err[256];
    uint64_t off;

    while (*p != '\0' && !isspace((unsigned char)*p) && n < sizeof(mnem) - 1)
        mnem[n++] = *p++;
    mnem[n] = '\0';
    lower(mnem);
    while (isspace((unsigned char)*p))
        p++;

    if (g_section != SEC_TEXT && g_section != SEC_INIT &&
        g_section != SEC_FINI)
        err_at(line, "instructions are only allowed in code sections");

    if (split_ops(p, ops, &nops) != 0)
        err_at(line, "bad operand list");
    if (insn_nwords(mnem, ops, nops, &nwords, err, sizeof(err)) != 0)
        err_at(line, "%s", err);

    is_rvc = is_rvc_mnem(mnem);
    off = current_offset();
    add_rec(off, g_insn_factor, is_rvc, mnem, p, line);
    if (is_rvc)
        sec_advance(2 + prefix_len());
    else
        sec_advance(nwords * (4 + prefix_len()));
}

static void pass1(char **lines, size_t nlines)
{
    size_t i;
    for (i = 0; i < nlines; i++) {
        char *s = lines[i];
        char *rest;
        char *colon;

        strip_comment(s);
        trim(s);
        if (*s == '\0')
            continue;

        colon = find_label_colon(s);
        if (colon != NULL) {
            *colon = '\0';
            trim(s);
            if (*s != '\0')
                define_label(s, (int)i + 1);
            rest = colon + 1;
            trim(rest);
            if (*rest == '\0')
                continue;
            s = rest;
        }

        g_insn_factor = g_cur_factor;
        {
            int fr = parse_fac(&s);
            if (fr < 0)
                err_at((int)i + 1, "bad fac() prefix");
            if (fr > 0) {
                trim(s);
                if (g_section != SEC_TEXT && g_section != SEC_INIT &&
                    g_section != SEC_FINI)
                    err_at((int)i + 1,
                           "fac() prefix is only allowed in executable sections");
                if (*s == '\0' || *s == '.')
                    err_at((int)i + 1,
                           "fac() prefix must be followed by an instruction");
            }
        }

        if (*s == '\0')
            continue;
        if (*s == '.')
            handle_directive(s, (int)i + 1);
        else
            handle_instruction(s, (int)i + 1);
    }
}

/* ---------------- 第二遍：编码 ----------------
 * pass2 按 g_recs 顺序重新解析操作数并编码：
 *   - RVC：写 16 位指令体（若启用前缀，总长 4 字节）；
 *   - 普通指令：写 1..n 个 32 位字（伪指令可能展开多条）；
 *   - 编码过程中产生的重定位需求追加到 g_relocs。
 */

static void write_words(int section, uint64_t off, uint16_t factor,
                        const uint32_t *words, int nwords)
{
    size_t plen = prefix_len();
    Buf *b = sec_buffer(section);
    int i;
    if (b == NULL)
        die("internal: instruction in non-code section");
    for (i = 0; i < nwords; i++) {
        uint8_t *p = b->p + off + (size_t)i * (4 + plen);
        uint32_t v = words[i];
        if (plen != 0) {
            uint16_t w = wire_factor(factor);
            p[0] = (uint8_t)(w & 0xFF);
            p[1] = (uint8_t)(w >> 8);
        }
        p[plen + 0] = (uint8_t)(v & 0xFF);
        p[plen + 1] = (uint8_t)((v >> 8) & 0xFF);
        p[plen + 2] = (uint8_t)((v >> 16) & 0xFF);
        p[plen + 3] = (uint8_t)((v >> 24) & 0xFF);
    }
}

static void write_half(int section, uint64_t off, uint16_t factor, uint16_t half)
{
    size_t plen = prefix_len();
    Buf *b = sec_buffer(section);
    uint8_t *p;
    if (b == NULL)
        die("internal: instruction in non-code section");
    p = b->p + off;
    if (plen != 0) {
        uint16_t w = wire_factor(factor);
        p[0] = (uint8_t)(w & 0xFF);
        p[1] = (uint8_t)(w >> 8);
    }
    p[plen + 0] = (uint8_t)(half & 0xFF);
    p[plen + 1] = (uint8_t)(half >> 8);
}

static void pass2(void)
{
    size_t i;
    for (i = 0; i < g_nrecs; i++) {
        InsnRec *r = &g_recs[i];
        char ops[MAX_OPS][MAX_OP_LEN];
        int nops = 0;
        uint32_t words[MAX_INSN_WORDS];
        int nwords = 0;
        RelocReq reqs[2];
        int nreqs = 0;
        char err[256];
        int k;

        if (split_ops(r->ops, ops, &nops) != 0)
            err_at(r->line, "bad operand list");
        if (r->is_rvc) {
            uint16_t half;
            if (encode_rvc(r->mnem, ops, nops, r->offset, r->section,
                           &half, err, sizeof(err)) != 0)
                err_at(r->line, "%s", err);
            if (r->offset + 2 + prefix_len() >
                sec_buffer(r->section)->len)
                err_at(r->line, "internal: RVC instruction overruns section");
            write_half(r->section, r->offset, r->factor, half);
            continue;
        }
        if (encode_one(r->mnem, ops, nops, r->offset, r->section, words,
                       &nwords, reqs, &nreqs, err, sizeof(err)) != 0)
            err_at(r->line, "%s", err);
        if (r->offset + (uint64_t)nwords * (4 + prefix_len()) >
            sec_buffer(r->section)->len)
            err_at(r->line, "internal: instruction overruns section");
        write_words(r->section, r->offset, r->factor, words, nwords);
        for (k = 0; k < nreqs; k++) {
            add_reloc(r->section,
                      r->offset + (uint64_t)reqs[k].word * (4 + prefix_len()),
                      reqs[k].type, reqs[k].sym, reqs[k].addend);
        }
    }
}

/* ---------------- ELF64 输出 ----------------
 * build_elf 把各段 Buf 拼接为 ET_REL：
 *   ELF 头 -> 段数据 -> .symtab/.strtab/.rela 系列/.debug 系列 -> 节头表；
 * 同时生成 .note.xarch（ABI/profile）与 SHF_INFO_LINK 所需的链接字段。
 */

static void elf_wr_sym(Buf *b, uint32_t name, int bind, int type,
                       uint16_t shndx, uint64_t value, uint64_t size)
{
    buf_w32(b, name);
    buf_byte(b, (uint8_t)((bind << 4) | (type & 0xF)));
    buf_byte(b, 0);
    buf_w16(b, shndx);
    buf_w64(b, value);
    buf_w64(b, size);
}

static void elf_wr_shdr(Buf *b, uint32_t name, uint32_t type, uint64_t flags,
                        uint64_t addr, uint64_t off, uint64_t size,
                        uint32_t link, uint32_t info, uint64_t align,
                        uint64_t entsize)
{
    buf_w32(b, name);
    buf_w32(b, type);
    buf_w64(b, flags);
    buf_w64(b, addr);
    buf_w64(b, off);
    buf_w64(b, size);
    buf_w32(b, link);
    buf_w32(b, info);
    buf_w64(b, align);
    buf_w64(b, entsize);
}

static uint64_t align_up(uint64_t v, uint64_t a)
{
    if (a == 0)
        return v;
    return (v + a - 1) / a * a;
}

static void build_elf(Buf *out)
{
    Buf strtab;
    Buf symtab;
    Buf shstr;
    Buf rela_text;
    Buf rela_data;
    Buf rela_rodata;
    Buf rela_init;
    Buf rela_fini;
    Buf rela_init_array;
    Buf rela_fini_array;
    Buf rela_debug_info;
    Buf rela_debug_abbrev;
    Buf rela_debug_str;
    Buf rela_debug_line;
    uint32_t n_text, n_data, n_bss, n_rodata;
    uint32_t n_init, n_fini, n_init_array, n_fini_array;
    uint32_t n_debug_info, n_debug_abbrev, n_debug_str, n_debug_line;
    uint32_t n_rela_text, n_rela_data, n_rela_rodata;
    uint32_t n_rela_init, n_rela_fini, n_rela_init_array, n_rela_fini_array;
    uint32_t n_rela_debug_info, n_rela_debug_abbrev;
    uint32_t n_rela_debug_str, n_rela_debug_line;
    uint32_t n_symtab, n_strtab, n_shstrtab;
    size_t nlocal = 0;
    size_t i;
    size_t pass;
    uint32_t sh_info;
    uint32_t next_id;
    uint64_t off_text, off_data, off_bss, off_rodata;
    uint64_t off_init, off_fini, off_init_array, off_fini_array;
    uint64_t off_debug_info, off_debug_abbrev, off_debug_str, off_debug_line;
    uint64_t off_rela_text, off_rela_data, off_rela_rodata;
    uint64_t off_rela_init, off_rela_fini, off_rela_init_array;
    uint64_t off_rela_fini_array;
    uint64_t off_rela_debug_info, off_rela_debug_abbrev;
    uint64_t off_rela_debug_str, off_rela_debug_line;
    uint64_t off_symtab, off_strtab, off_shstrtab, off_sh;
    uint64_t total;

    buf_init(&strtab);
    buf_init(&symtab);
    buf_init(&shstr);
    buf_init(&rela_text);
    buf_init(&rela_data);
    buf_init(&rela_rodata);
    buf_init(&rela_init);
    buf_init(&rela_fini);
    buf_init(&rela_init_array);
    buf_init(&rela_fini_array);
    buf_init(&rela_debug_info);
    buf_init(&rela_debug_abbrev);
    buf_init(&rela_debug_str);
    buf_init(&rela_debug_line);

    buf_byte(&strtab, 0);
    buf_byte(&shstr, 0);
    n_text = (uint32_t)shstr.len;
    buf_put(&shstr, ".text", 6);
    n_data = (uint32_t)shstr.len;
    buf_put(&shstr, ".data", 6);
    n_bss = (uint32_t)shstr.len;
    buf_put(&shstr, ".bss", 5);
    n_rodata = (uint32_t)shstr.len;
    buf_put(&shstr, ".rodata", 8);
    n_init = (uint32_t)shstr.len;
    buf_put(&shstr, ".init", 6);
    n_fini = (uint32_t)shstr.len;
    buf_put(&shstr, ".fini", 6);
    n_init_array = (uint32_t)shstr.len;
    buf_put(&shstr, ".init_array", 12);
    n_fini_array = (uint32_t)shstr.len;
    buf_put(&shstr, ".fini_array", 12);
    n_debug_info = (uint32_t)shstr.len;
    buf_put(&shstr, ".debug_info", 12);
    n_debug_abbrev = (uint32_t)shstr.len;
    buf_put(&shstr, ".debug_abbrev", 14);
    n_debug_str = (uint32_t)shstr.len;
    buf_put(&shstr, ".debug_str", 11);
    n_debug_line = (uint32_t)shstr.len;
    buf_put(&shstr, ".debug_line", 12);
    n_rela_text = (uint32_t)shstr.len;
    buf_put(&shstr, ".rela.text", 11);
    n_rela_data = (uint32_t)shstr.len;
    buf_put(&shstr, ".rela.data", 11);
    n_rela_rodata = (uint32_t)shstr.len;
    buf_put(&shstr, ".rela.rodata", 13);
    n_rela_init = (uint32_t)shstr.len;
    buf_put(&shstr, ".rela.init", 11);
    n_rela_fini = (uint32_t)shstr.len;
    buf_put(&shstr, ".rela.fini", 11);
    n_rela_init_array = (uint32_t)shstr.len;
    buf_put(&shstr, ".rela.init_array", 17);
    n_rela_fini_array = (uint32_t)shstr.len;
    buf_put(&shstr, ".rela.fini_array", 17);
    n_rela_debug_info = (uint32_t)shstr.len;
    buf_put(&shstr, ".rela.debug_info", 17);
    n_rela_debug_abbrev = (uint32_t)shstr.len;
    buf_put(&shstr, ".rela.debug_abbrev", 19);
    n_rela_debug_str = (uint32_t)shstr.len;
    buf_put(&shstr, ".rela.debug_str", 16);
    n_rela_debug_line = (uint32_t)shstr.len;
    buf_put(&shstr, ".rela.debug_line", 17);
    n_symtab = (uint32_t)shstr.len;
    buf_put(&shstr, ".symtab", 8);
    n_strtab = (uint32_t)shstr.len;
    buf_put(&shstr, ".strtab", 8);
    n_shstrtab = (uint32_t)shstr.len;
    buf_put(&shstr, ".shstrtab", 10);

    /* 未定义且未被 .local 显式声明的引用默认为 GLOBAL，
     * 这是 ELF 外部符号的常规表示，也让静态库按需拉取能识别外部引用。 */
    for (i = 0; i < g_nsyms; i++) {
        if (!g_syms[i].defined && g_syms[i].bind == STB_LOCAL &&
            !g_syms[i].explicit_local)
            g_syms[i].bind = STB_GLOBAL;
    }

    for (i = 0; i < g_nsyms; i++) {
        if (g_syms[i].bind == STB_LOCAL)
            nlocal++;
    }

    /* 0: null；1..8: 各输出节 section 符号 */
    elf_wr_sym(&symtab, 0, STB_LOCAL, STT_NOTYPE, 0, 0, 0);
    elf_wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, SEC_TEXT, 0, 0);
    elf_wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, SEC_DATA, 0, 0);
    elf_wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, SEC_BSS, 0, 0);
    elf_wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, SEC_RODATA, 0, 0);
    elf_wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, SEC_INIT, 0, 0);
    elf_wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, SEC_FINI, 0, 0);
    elf_wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, SEC_INIT_ARRAY, 0, 0);
    elf_wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, SEC_FINI_ARRAY, 0, 0);
    elf_wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, SEC_DEBUG_INFO, 0, 0);
    elf_wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, SEC_DEBUG_ABBREV, 0, 0);
    elf_wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, SEC_DEBUG_STR, 0, 0);
    elf_wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, SEC_DEBUG_LINE, 0, 0);

    next_id = 13;
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < g_nsyms; i++) {
            Sym *s = &g_syms[i];
            int is_local = (s->bind == STB_LOCAL);
            uint32_t nameoff = 0;
            uint16_t shndx;
            if ((pass == 0) != is_local)
                continue;
            s->id = (int)next_id++;
            if (s->name[0] != '\0') {
                nameoff = (uint32_t)strtab.len;
                buf_put(&strtab, s->name, strlen(s->name) + 1);
            }
            shndx = (uint16_t)(s->defined ? s->section : SEC_NONE);
            elf_wr_sym(&symtab, nameoff, s->bind, s->type, shndx, s->value, s->size);
        }
    }

    sh_info = (uint32_t)(13 + nlocal);

    /* 生成各 .rela.* */
    for (i = 0; i < g_nrelocs; i++) {
        Reloc *r = &g_relocs[i];
        Sym *s = get_sym(r->sym, 0);
        Buf *b;
        uint64_t info;
        if (s == NULL)
            die("internal: relocation symbol missing");
        info = ((uint64_t)(uint32_t)s->id << 32) | (uint64_t)r->type;
        switch (r->section) {
        case SEC_TEXT: b = &rela_text; break;
        case SEC_DATA: b = &rela_data; break;
        case SEC_RODATA: b = &rela_rodata; break;
        case SEC_INIT: b = &rela_init; break;
        case SEC_FINI: b = &rela_fini; break;
        case SEC_INIT_ARRAY: b = &rela_init_array; break;
        case SEC_FINI_ARRAY: b = &rela_fini_array; break;
        case SEC_DEBUG_INFO: b = &rela_debug_info; break;
        case SEC_DEBUG_ABBREV: b = &rela_debug_abbrev; break;
        case SEC_DEBUG_STR: b = &rela_debug_str; break;
        case SEC_DEBUG_LINE: b = &rela_debug_line; break;
        default:
            die("internal: relocation in unsupported section");
            b = NULL;
            break;
        }
        buf_w64(b, r->offset);
        buf_w64(b, info);
        buf_w64(b, (uint64_t)r->addend);
    }

    off_text = 64;
    off_init = align_up(off_text + g_text.len, 4);
    off_fini = align_up(off_init + g_init.len, 4);
    off_data = align_up(off_fini + g_fini.len, 8);
    off_init_array = align_up(off_data + g_data.len, 8);
    off_fini_array = align_up(off_init_array + g_init_array.len, 8);
    off_bss = off_fini_array + g_fini_array.len;
    off_rodata = align_up(off_bss, 8);
    off_debug_info = off_rodata + g_rodata.len;
    off_debug_abbrev = off_debug_info + g_debug_info.len;
    off_debug_str = off_debug_abbrev + g_debug_abbrev.len;
    off_debug_line = off_debug_str + g_debug_str.len;
    off_rela_text = align_up(off_debug_line + g_debug_line.len, 8);
    off_rela_data = align_up(off_rela_text + rela_text.len, 8);
    off_rela_rodata = align_up(off_rela_data + rela_data.len, 8);
    off_rela_init = align_up(off_rela_rodata + rela_rodata.len, 8);
    off_rela_fini = align_up(off_rela_init + rela_init.len, 8);
    off_rela_init_array = align_up(off_rela_fini + rela_fini.len, 8);
    off_rela_fini_array = align_up(off_rela_init_array + rela_init_array.len, 8);
    off_rela_debug_info = align_up(off_rela_fini_array + rela_fini_array.len, 8);
    off_rela_debug_abbrev = align_up(off_rela_debug_info + rela_debug_info.len, 8);
    off_rela_debug_str = align_up(off_rela_debug_abbrev + rela_debug_abbrev.len, 8);
    off_rela_debug_line = align_up(off_rela_debug_str + rela_debug_str.len, 8);
    off_symtab = align_up(off_rela_debug_line + rela_debug_line.len, 8);
    off_strtab = off_symtab + symtab.len;
    off_shstrtab = off_strtab + strtab.len;
    off_sh = align_up(off_shstrtab + shstr.len, 8);
    total = off_sh + 27 * 64;

    buf_reserve(out, (size_t)total);
    memset(out->p, 0, (size_t)total);
    out->len = 0;

    {
        static const uint8_t ident[16] = {
            0x7F, 'E', 'L', 'F', 2, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0
        };
        buf_put(out, ident, 16);
        buf_w16(out, 1);            /* ET_REL */
        buf_w16(out, EM_XARCH);
        buf_w32(out, 1);            /* EV_CURRENT */
        buf_w64(out, 0);            /* e_entry */
        buf_w64(out, 0);            /* e_phoff */
        buf_w64(out, off_sh);       /* e_shoff */
        buf_w32(out, (g_profile == PROF_NOP ? 0u :
                      (g_profile == PROF_ZERO ? 1u : 2u)) |
                     (3u << 2));    /* EF_XARCH_ABI = LP64D */
        buf_w16(out, 64);           /* e_ehsize */
        buf_w16(out, 0);            /* e_phentsize */
        buf_w16(out, 0);            /* e_phnum */
        buf_w16(out, 64);           /* e_shentsize */
        buf_w16(out, 27);           /* e_shnum */
        buf_w16(out, 26);           /* e_shstrndx */
    }

    buf_zero(out, (size_t)(off_text - out->len));
    buf_put(out, g_text.p ? g_text.p : (const uint8_t *)"", g_text.len);
    buf_zero(out, (size_t)(off_init - out->len));
    buf_put(out, g_init.p ? g_init.p : (const uint8_t *)"", g_init.len);
    buf_zero(out, (size_t)(off_fini - out->len));
    buf_put(out, g_fini.p ? g_fini.p : (const uint8_t *)"", g_fini.len);
    buf_zero(out, (size_t)(off_data - out->len));
    buf_put(out, g_data.p ? g_data.p : (const uint8_t *)"", g_data.len);
    buf_zero(out, (size_t)(off_init_array - out->len));
    buf_put(out, g_init_array.p ? g_init_array.p : (const uint8_t *)"",
            g_init_array.len);
    buf_zero(out, (size_t)(off_fini_array - out->len));
    buf_put(out, g_fini_array.p ? g_fini_array.p : (const uint8_t *)"",
            g_fini_array.len);
    buf_zero(out, (size_t)(off_rodata - out->len));
    buf_put(out, g_rodata.p ? g_rodata.p : (const uint8_t *)"", g_rodata.len);
    buf_put(out, g_debug_info.p ? g_debug_info.p : (const uint8_t *)"",
            g_debug_info.len);
    buf_put(out, g_debug_abbrev.p ? g_debug_abbrev.p : (const uint8_t *)"",
            g_debug_abbrev.len);
    buf_put(out, g_debug_str.p ? g_debug_str.p : (const uint8_t *)"",
            g_debug_str.len);
    buf_put(out, g_debug_line.p ? g_debug_line.p : (const uint8_t *)"",
            g_debug_line.len);
    buf_zero(out, (size_t)(off_rela_text - out->len));
    buf_put(out, rela_text.p ? rela_text.p : (const uint8_t *)"", rela_text.len);
    buf_put(out, rela_data.p ? rela_data.p : (const uint8_t *)"", rela_data.len);
    buf_put(out, rela_rodata.p ? rela_rodata.p : (const uint8_t *)"", rela_rodata.len);
    buf_put(out, rela_init.p ? rela_init.p : (const uint8_t *)"", rela_init.len);
    buf_put(out, rela_fini.p ? rela_fini.p : (const uint8_t *)"", rela_fini.len);
    buf_put(out, rela_init_array.p ? rela_init_array.p : (const uint8_t *)"",
            rela_init_array.len);
    buf_put(out, rela_fini_array.p ? rela_fini_array.p : (const uint8_t *)"",
            rela_fini_array.len);
    buf_put(out, rela_debug_info.p ? rela_debug_info.p : (const uint8_t *)"",
            rela_debug_info.len);
    buf_put(out, rela_debug_abbrev.p ? rela_debug_abbrev.p : (const uint8_t *)"",
            rela_debug_abbrev.len);
    buf_put(out, rela_debug_str.p ? rela_debug_str.p : (const uint8_t *)"",
            rela_debug_str.len);
    buf_put(out, rela_debug_line.p ? rela_debug_line.p : (const uint8_t *)"",
            rela_debug_line.len);
    buf_zero(out, (size_t)(off_symtab - out->len));
    buf_put(out, symtab.p, symtab.len);
    buf_put(out, strtab.p, strtab.len);
    buf_put(out, shstr.p, shstr.len);
    buf_zero(out, (size_t)(off_sh - out->len));

    elf_wr_shdr(out, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    elf_wr_shdr(out, n_text, 1, 0x6, 0, off_text, g_text.len, 0, 0, 2, 0);
    elf_wr_shdr(out, n_data, 1, 0x3, 0, off_data, g_data.len, 0, 0, 8, 0);
    elf_wr_shdr(out, n_bss, 8, 0x3, 0, off_bss, g_bss_size, 0, 0, 8, 0);
    elf_wr_shdr(out, n_rodata, 1, 0x2, 0, off_rodata, g_rodata.len, 0, 0, 8, 0);
    elf_wr_shdr(out, n_init, 1, 0x6, 0, off_init, g_init.len, 0, 0, 4, 0);
    elf_wr_shdr(out, n_fini, 1, 0x6, 0, off_fini, g_fini.len, 0, 0, 4, 0);
    elf_wr_shdr(out, n_init_array, 14, 0x3, 0, off_init_array,
                g_init_array.len, 0, 0, 8, 8);
    elf_wr_shdr(out, n_fini_array, 15, 0x3, 0, off_fini_array,
                g_fini_array.len, 0, 0, 8, 8);
    elf_wr_shdr(out, n_debug_info, 1, 0, 0, off_debug_info,
                g_debug_info.len, 0, 0, 1, 0);
    elf_wr_shdr(out, n_debug_abbrev, 1, 0, 0, off_debug_abbrev,
                g_debug_abbrev.len, 0, 0, 1, 0);
    elf_wr_shdr(out, n_debug_str, 1, 0, 0, off_debug_str,
                g_debug_str.len, 0, 0, 1, 0);
    elf_wr_shdr(out, n_debug_line, 1, 0, 0, off_debug_line,
                g_debug_line.len, 0, 0, 1, 0);
    elf_wr_shdr(out, n_rela_text, 4, 0, 0, off_rela_text, rela_text.len,
                24, 1, 8, 24);
    elf_wr_shdr(out, n_rela_data, 4, 0, 0, off_rela_data, rela_data.len,
                24, 2, 8, 24);
    elf_wr_shdr(out, n_rela_rodata, 4, 0, 0, off_rela_rodata, rela_rodata.len,
                24, 4, 8, 24);
    elf_wr_shdr(out, n_rela_init, 4, 0, 0, off_rela_init, rela_init.len,
                24, 5, 8, 24);
    elf_wr_shdr(out, n_rela_fini, 4, 0, 0, off_rela_fini, rela_fini.len,
                24, 6, 8, 24);
    elf_wr_shdr(out, n_rela_init_array, 4, 0, 0, off_rela_init_array,
                rela_init_array.len, 24, 7, 8, 24);
    elf_wr_shdr(out, n_rela_fini_array, 4, 0, 0, off_rela_fini_array,
                rela_fini_array.len, 24, 8, 8, 24);
    elf_wr_shdr(out, n_rela_debug_info, 4, 0, 0, off_rela_debug_info,
                rela_debug_info.len, 24, 9, 8, 24);
    elf_wr_shdr(out, n_rela_debug_abbrev, 4, 0, 0, off_rela_debug_abbrev,
                rela_debug_abbrev.len, 24, 10, 8, 24);
    elf_wr_shdr(out, n_rela_debug_str, 4, 0, 0, off_rela_debug_str,
                rela_debug_str.len, 24, 11, 8, 24);
    elf_wr_shdr(out, n_rela_debug_line, 4, 0, 0, off_rela_debug_line,
                rela_debug_line.len, 24, 12, 8, 24);
    elf_wr_shdr(out, n_symtab, 2, 0, 0, off_symtab, symtab.len,
                25, sh_info, 8, 24);
    elf_wr_shdr(out, n_strtab, 3, 0, 0, off_strtab, strtab.len, 0, 0, 1, 0);
    elf_wr_shdr(out, n_shstrtab, 3, 0, 0, off_shstrtab, shstr.len, 0, 0, 1, 0);

    free(strtab.p);
    free(symtab.p);
    free(shstr.p);
    free(rela_text.p);
    free(rela_data.p);
    free(rela_rodata.p);
}

/* ---------------- 文件读取与主程序 ----------------
 * read_lines 逐行读入并去掉 CR/LF；main 负责选项解析、调用两遍、
 * 选择 ELF/二进制输出并写文件。
 */

/* 逐行读入源文件；去掉行尾 CR/LF；每行单独 xstrdup 以便就地修改。 */
static char **read_lines(const char *path, size_t *out_n)
{
    FILE *f = fopen(path, "r");
    char **lines = NULL;
    size_t n = 0;
    size_t cap = 0;
    char buf[MAX_LINE];

    if (f == NULL) {
        perror(path);
        exit(1);
    }
    while (fgets(buf, sizeof(buf), f) != NULL) {
        size_t len = strlen(buf);
        if (len > 0 && buf[len - 1] == '\n')
            buf[--len] = '\0';
        if (len > 0 && buf[len - 1] == '\r')
            buf[--len] = '\0';
        if (n == cap) {
            cap = cap ? cap * 2 : 64;
            lines = xrealloc(lines, cap * sizeof(*lines));
        }
        lines[n++] = xstrdup(buf);
    }
    fclose(f);
    *out_n = n;
    return lines;
}

/* 参数用法摘要。 */
static void usage(const char *prog)
{
    printf("usage: %s [-o OUT] [--format=elf64|binary] "
           "[--prefix=nop|zero|none] [--factor-default=0xN|none] "
           "(默认 0x0012) [--log FILE] INPUT.s\n", prog);
}

int main(int argc, char **argv)
{
    const char *outpath = "a.out";
    const char *inpath = NULL;
    const char *logpath = NULL;
    int format_binary = 0;
    int i;
    char **lines;
    size_t nlines;
    Buf out;

    g_default_factor = 0x0012;   /* 项目默认安全因子 W=0x0012 */
    g_cur_factor = 0x0012;

    /* ---------------- 阶段 0：解析命令行 ----------------
     * 支持 ELF/扁平二进制两种输出；prefix profile 与默认因子来自命令行，
     * 单条指令仍可用 fac(0xN) 覆盖。因子 0x0001 是保留值，显式拒绝。 */
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-o") == 0 && i + 1 < argc) {
            outpath = argv[++i];
        } else if (strcmp(a, "--log") == 0 && i + 1 < argc) {
            logpath = argv[++i];
        } else if (strcmp(a, "--format=binary") == 0) {
            format_binary = 1;
        } else if (strcmp(a, "--format=elf64") == 0) {
            format_binary = 0;
        } else if (strcmp(a, "--prefix=nop") == 0 ||
                   strcmp(a, "-mprefix-encoding=nop") == 0) {
            g_profile = PROF_NOP;
        } else if (strcmp(a, "--prefix=zero") == 0 ||
                   strcmp(a, "-mprefix-encoding=zero") == 0) {
            g_profile = PROF_ZERO;
        } else if (strcmp(a, "--prefix=none") == 0 ||
                   strcmp(a, "-mno-prefix") == 0) {
            g_profile = PROF_NONE;
        } else if (strncmp(a, "--factor-default=", 17) == 0 ||
                   strncmp(a, "-mfactor-default=", 17) == 0) {
            const char *fv = a + 17;
            if (strcmp(fv, "none") == 0) {
                g_default_factor = 0;
                g_cur_factor = 0;
            } else {
                Expr e;
                if (parse_expr(fv, &e) != 0 || e.has_sym ||
                    e.addend < 0 || e.addend > 0xFFFF || e.addend == 0x0001) {
                    fprintf(stderr, "bad factor default: %s\n", fv);
                    return 1;
                }
                g_default_factor = (uint16_t)e.addend;
                g_cur_factor = g_default_factor;
            }
        } else if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            usage(argv[0]);
            return 0;
        } else if (strcmp(a, "--version") == 0 || strcmp(a, "-v") == 0) {
            printf("xarch-as (xarch-toolchain) %s\n", XARCH_FULL_VERSION);
            return 0;
        } else if (a[0] == '-') {
            fprintf(stderr, "unknown option: %s\n", a);
            usage(argv[0]);
            return 1;
        } else {
            if (inpath != NULL) {
                fprintf(stderr, "multiple input files not supported\n");
                return 1;
            }
            inpath = a;
        }
    }

    if (inpath == NULL) {
        usage(argv[0]);
        return 1;
    }

    xlog_open(logpath);
    atexit(xlog_close);

    buf_init(&g_text);
    buf_init(&g_data);
    buf_init(&g_rodata);
    buf_init(&out);

    /* ---------------- 阶段 1：两遍汇编 ----------------
     * pass1 建立符号/布局并记录指令；resolve_diffs 回填同节符号差；
     * pass2 编码指令并生成重定位。 */
    lines = read_lines(inpath, &nlines);
    pass1(lines, nlines);
    resolve_diffs();
    pass2();

    XLOG("as: input=%s output=%s format=%s text=%zu data=%zu bss=%llu syms=%zu relocs=%zu",
         inpath, outpath, format_binary ? "binary" : "elf64",
         g_text.len, g_data.len, (unsigned long long)g_bss_size,
         g_nsyms, g_nrelocs);

    /* ---------------- 阶段 2：生成输出并写文件 ---------------- */
    if (format_binary) {
        buf_put(&out, g_text.p ? g_text.p : (const uint8_t *)"", g_text.len);
    } else {
        build_elf(&out);
    }
    XLOG("as: wrote %zu bytes", out.len);

    {
        FILE *f = fopen(outpath, "wb");
        if (f == NULL) {
            perror(outpath);
            return 1;
        }
        if (out.len != 0 && fwrite(out.p, 1, out.len, f) != out.len) {
            perror(outpath);
            fclose(f);
            return 1;
        }
        fclose(f);
    }

    return 0;
}
