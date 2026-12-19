/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_ld.c — xarch 最小链接器（C17）
 *
 * 输入：
 *   - xarch ELF64 ET_REL（由 xarch-as 生成）
 *   - .a 静态归档（按需拉取成员）
 *   - .so 动态共享对象（只读取导出符号与 SONAME，链接期预绑定）
 * 输出：
 *   - 默认：ELF64 ET_EXEC
 *   - --shared：ELF64 ET_DYN（固定基址 0x80000，含 PT_DYNAMIC/PT_INTERP）
 *
 * 处理流程：
 *   1) 解析输入对象，按节名建立 SecRef 视图；
 *   2) 收集全局符号，按需从归档中拉取能解决未定义符号的成员；
 *   3) 计算各输出节/段的偏移与虚拟地址（text/rodata/init/fini/
 *      init_array/fini_array/data/bss/debug/dynamic area）；
 *   4) 生成 .note.xarch 与 init/fini array 边界符号；
 *   5) 预解析每个符号的最终地址，再应用重定位；
 *   6) 组装符号表/字符串表/节名表/动态段/节头/程序头并写文件。
 *
 * 支持的 xarch 重定位：
 *   R_XARCH_32 / R_XARCH_64
 *   R_XARCH_HI20 / R_XARCH_LO12_I / R_XARCH_LO12_S
 *   R_XARCH_BRANCH / R_XARCH_JAL
 *   R_XARCH_PCREL_HI20 / R_XARCH_PCREL_LO12_I
 *
 * 明确不支持：PLT/GOT、懒绑定、符号版本、链接脚本、链接松弛、
 * 多共享对象地址分配（共享对象固定 0x80000）。
 *
 * 输入安全：所有 ELF 解析前先经 xarch_elfcheck.h 校验；
 * 节表/符号表/重定位表使用对齐副本，避免未对齐访问。
 */

#include <elf.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../common/xarch_log.h"
#include "../common/xarch_version.h"
#include "../common/xarch_strmap.h"
#include "../common/xarch_elfcheck.h"

#define EM_XARCH 0x0A52u
#define EF_XARCH_NO_PREFIX 0x2u

#ifndef PT_GNU_STACK
#define PT_GNU_STACK 0x6474E551u
#endif

/* xarch vendor note：owner="xarch"，type=1 表示 ABI 描述字符串 */
#define NT_XARCH_ABI 1u

#define R_XARCH_32 1u
#define R_XARCH_64 2u
#define R_XARCH_BRANCH 16u
#define R_XARCH_JAL 17u
#define R_XARCH_PCREL_HI20 23u
#define R_XARCH_PCREL_LO12_I 24u
#define R_XARCH_HI20 26u
#define R_XARCH_LO12_I 27u
#define R_XARCH_LO12_S 28u

/* 动态段预留区（放在 RW LOAD 内，避免新增段和复杂文件布局） */
#define DYN_AREA_SIZE 65536u
#define DT_NULL 0
#define DT_NEEDED 1
#define DT_HASH 4
#define DT_STRTAB 5
#define DT_SYMTAB 6
#define DT_STRSZ 10
#define DT_SYMENT 11
#define DT_SONAME 14

static int opt_shared;
static const char *opt_soname;
static int have_dynamic;
static char **g_needed;
static size_t g_nneeded;
static size_t g_capneeded;

static uint64_t g_dyn_area_off;      /* 在 data 段内的偏移 */
static uint64_t g_dyn_area_vaddr;
static uint64_t g_dyn_dynamic_vaddr, g_dyn_dynamic_size;
static uint64_t g_dyn_dynamic_off;
static uint64_t g_dyn_interp_vaddr, g_dyn_interp_size;
static uint64_t g_dyn_interp_off;
static uint64_t g_dyn_dynstr_off, g_dyn_dynstr_size;
static uint64_t g_dyn_dynsym_off, g_dyn_dynsym_size;
static uint64_t g_dyn_hash_off, g_dyn_hash_size;

/* ---------------- 基础工具 ----------------
 * Buf 是可增长的字节缓冲，用于拼接 ELF 输出；所有整数按小端写入。
 * rd32/wr32/wr64 直接操作目标缓冲区，便于重定位回填。
 * align_up 处理 a==0 的情况（按 1 对齐）。
 */

static _Noreturn void die(const char *msg)
{
    fprintf(stderr, "xarch-ld: %s\n", msg);
    exit(1);
}

static _Noreturn void die2(const char *a, const char *b)
{
    fprintf(stderr, "xarch-ld: %s%s\n", a, b);
    exit(1);
}

static void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (p == NULL)
        die("out of memory");
    return p;
}

static void *xcalloc(size_t n, size_t sz)
{
    void *p = calloc(n ? n : 1, sz ? sz : 1);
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

typedef struct {
    uint8_t *p;
    size_t len;
    size_t cap;
} Buf;

static void buf_init(Buf *b) { b->p = NULL; b->len = 0; b->cap = 0; }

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

static void buf_byte(Buf *b, uint8_t v) { buf_put(b, &v, 1); }

static void buf_zero(Buf *b, size_t n)
{
    buf_reserve(b, b->len + n);
    memset(b->p + b->len, 0, n);
    b->len += n;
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

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static void wr64(uint8_t *p, uint64_t v)
{
    int i;
    for (i = 0; i < 8; i++)
        p[i] = (uint8_t)((v >> (8 * i)) & 0xFF);
}

static uint64_t align_up(uint64_t v, uint64_t a)
{
    if (a == 0)
        return v;
    return (v + a - 1) / a * a;
}

/*
 * 构造 .note.xarch 内容（ELF note 格式）：
 *   namesz=6, descsz, type=NT_XARCH_ABI
 *   name  = "xarch\0"（补 0 到 4 字节对齐）
 *   desc  = "xarch ABI 1.0; profile=...; abi=lp64d; ..."（含结尾 NUL）
 */
static Buf build_xarch_note(uint32_t flags, int emulated)
{
    Buf b;
    const char *prof;
    char desc[192];
    uint32_t namesz = 6;
    uint32_t descsz;
    uint32_t type = NT_XARCH_ABI;

    switch (flags & 0x3u) {
    case 1u: prof = "P0-ZERO"; break;
    case 2u: prof = "P1-RV"; break;
    default: prof = "P0-NOP"; break;
    }
    if (emulated)
        prof = "P1-RV(emulated)";
    snprintf(desc, sizeof(desc),
             "xarch ABI 1.0; profile=%s; abi=lp64d; factor=16-bit; e_flags=0x%x",
             prof, flags);
    descsz = (uint32_t)strlen(desc) + 1;

    buf_init(&b);
    buf_w32(&b, namesz);
    buf_w32(&b, descsz);
    buf_w32(&b, type);
    buf_put(&b, "xarch\0", 6);
    while (b.len % 4 != 0)
        buf_byte(&b, 0);
    buf_put(&b, desc, descsz);
    while (b.len % 4 != 0)
        buf_byte(&b, 0);
    return b;
}

/* 读入整个文件；失败直接退出。缓冲区由 malloc 分配，天然满足 ELF 头对齐。 */
static uint8_t *read_file(const char *path, size_t *out_size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *p;
    long sz;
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

/* ---------------- 输入对象 ----------------
 * SecRef：一个输入节的视图。
 *   data/size/align 来自输入 ELF；out_off 由布局阶段填写（相对输出节起点）。
 * Obj：一个 ET_REL 输入对象，保存 ELF 头/节表/符号表以及各关注节的 SecRef。
 */
typedef struct {
    const char *name;       /* 节名（指向 shstrtab） */
    uint8_t *data;          /* 节内容；.rela.* 使用对齐副本 */
    uint64_t size;          /* 节大小 */
    uint64_t align;         /* sh_addralign */
    uint64_t out_off;       /* 在输出节中的偏移（布局阶段填写） */
    uint32_t shndx;         /* 输入节索引 */
    int present;            /* 输入中是否存在该节 */
} SecRef;

typedef struct {
    const char *path;
    uint8_t *file;
    size_t fsize;
    Elf64_Ehdr *eh;
    Elf64_Shdr *sh;
    size_t shnum;
    const char *shstr;
    Elf64_Sym *syms;
    size_t nsyms;
    const char *strtab;
    size_t strsz;
    /* 布局完成后一次性解析的符号最终地址；重定位阶段只做数组索引。 */
    uint64_t *sym_vals;
    SecRef text, data, bss, rodata, rela_text, rela_data, rela_rodata;
    SecRef init, fini, init_array, fini_array;
    SecRef rela_init, rela_fini, rela_init_array, rela_fini_array;
    SecRef debug_info, debug_abbrev, debug_str, debug_line;
    SecRef rela_debug_info, rela_debug_abbrev;
    SecRef rela_debug_str, rela_debug_line;
} Obj;

static Obj *g_objs;
static size_t g_nobjs;
static size_t g_capobjs;

static Obj *add_obj(void)
{
    if (g_nobjs == g_capobjs) {
        g_capobjs = g_capobjs ? g_capobjs * 2 : 8;
        g_objs = xrealloc(g_objs, g_capobjs * sizeof(*g_objs));
    }
    memset(&g_objs[g_nobjs], 0, sizeof(g_objs[g_nobjs]));
    return &g_objs[g_nobjs++];
}

/* 解析一个 ET_REL：
 *   - 校验 ELF 头/节表范围（xarch_elf_validate）；
 *   - 用对齐副本读取节表，避免未对齐访问；
 *   - 按节名把 .text/.data/.rela 系列/.debug 系列等映射到 Obj 的 SecRef；
 *   - .symtab/.strtab 单独保存；.rela 系列复制到对齐内存供重定位阶段直接索引。
 * 缺少 .text 或 .symtab/.strtab 视为错误。 */
static void parse_obj(Obj *o, const char *path, uint8_t *file, size_t fsize)
{
    size_t i;
    size_t shstrndx;
    const char *verr;

    o->path = path;
    o->file = file;
    o->fsize = fsize;
    if (o->fsize < sizeof(Elf64_Ehdr))
        die2("not an ELF file: ", path);
    o->eh = (Elf64_Ehdr *)o->file;
    if (memcmp(o->eh->e_ident, ELFMAG, SELFMAG) != 0)
        die2("not an ELF file: ", path);
    if (o->eh->e_ident[EI_CLASS] != ELFCLASS64 ||
        o->eh->e_ident[EI_DATA] != ELFDATA2LSB)
        die2("only ELF64 little-endian is supported: ", path);
    if (o->eh->e_machine != EM_XARCH && o->eh->e_machine != EM_RISCV)
        die2("unsupported machine: ", path);
    verr = xarch_elf_validate(file, fsize);
    if (verr != NULL)
        die2(verr, path);

    o->sh = xarch_elf_shdr_table(o->file, o->eh);
    o->shnum = o->eh->e_shnum;
    if (o->sh == NULL)
        die2("missing section table: ", path);
    shstrndx = o->eh->e_shstrndx;
    if (shstrndx >= o->shnum)
        die2("bad shstrndx: ", path);
    o->shstr = (const char *)(o->file + o->sh[shstrndx].sh_offset);

    for (i = 0; i < o->shnum; i++) {
        const char *n = o->shstr + o->sh[i].sh_name;
        SecRef *r = NULL;
        if (strcmp(n, ".text") == 0)
            r = &o->text;
        else if (strcmp(n, ".data") == 0)
            r = &o->data;
        else if (strcmp(n, ".bss") == 0)
            r = &o->bss;
        else if (strcmp(n, ".rodata") == 0)
            r = &o->rodata;
        else if (strcmp(n, ".init") == 0)
            r = &o->init;
        else if (strcmp(n, ".fini") == 0)
            r = &o->fini;
        else if (strcmp(n, ".init_array") == 0)
            r = &o->init_array;
        else if (strcmp(n, ".fini_array") == 0)
            r = &o->fini_array;
        else if (strcmp(n, ".rela.text") == 0)
            r = &o->rela_text;
        else if (strcmp(n, ".rela.data") == 0)
            r = &o->rela_data;
        else if (strcmp(n, ".rela.rodata") == 0)
            r = &o->rela_rodata;
        else if (strcmp(n, ".rela.init") == 0)
            r = &o->rela_init;
        else if (strcmp(n, ".rela.fini") == 0)
            r = &o->rela_fini;
        else if (strcmp(n, ".rela.init_array") == 0)
            r = &o->rela_init_array;
        else if (strcmp(n, ".rela.fini_array") == 0)
            r = &o->rela_fini_array;
        else if (strcmp(n, ".debug_info") == 0)
            r = &o->debug_info;
        else if (strcmp(n, ".debug_abbrev") == 0)
            r = &o->debug_abbrev;
        else if (strcmp(n, ".debug_str") == 0)
            r = &o->debug_str;
        else if (strcmp(n, ".debug_line") == 0)
            r = &o->debug_line;
        else if (strcmp(n, ".rela.debug_info") == 0)
            r = &o->rela_debug_info;
        else if (strcmp(n, ".rela.debug_abbrev") == 0)
            r = &o->rela_debug_abbrev;
        else if (strcmp(n, ".rela.debug_str") == 0)
            r = &o->rela_debug_str;
        else if (strcmp(n, ".rela.debug_line") == 0)
            r = &o->rela_debug_line;
        else if (strcmp(n, ".symtab") == 0) {
            o->syms = (Elf64_Sym *)xarch_elf_sec_copy(o->file, &o->sh[i]);
            o->nsyms = (size_t)(o->sh[i].sh_size / sizeof(Elf64_Sym));
            continue;
        } else if (strcmp(n, ".strtab") == 0) {
            o->strtab = (const char *)(o->file + o->sh[i].sh_offset);
            o->strsz = (size_t)o->sh[i].sh_size;
            continue;
        } else {
            continue;
        }
        r->name = n;
        r->size = o->sh[i].sh_size;
        r->align = o->sh[i].sh_addralign;
        r->shndx = (uint32_t)i;
        r->present = 1;
        if (o->sh[i].sh_type != SHT_NOBITS) {
            if (strncmp(n, ".rela", 5) == 0) {
                r->data = (uint8_t *)xarch_elf_sec_copy(o->file, &o->sh[i]);
                if (r->data == NULL && o->sh[i].sh_size != 0)
                    die2("out of memory: ", path);
            } else {
                r->data = o->file + o->sh[i].sh_offset;
            }
        }
    }

    if (!o->text.present)
        die2("missing .text: ", path);
    if (o->syms == NULL || o->strtab == NULL)
        die2("missing .symtab/.strtab: ", path);
}

/* 读取并解析一个普通输入对象；文件缓冲区生命周期到进程结束。 */
static void load_obj(Obj *o, const char *path)
{
    size_t fsize = 0;
    uint8_t *file = read_file(path, &fsize);
    parse_obj(o, path, file, fsize);
}

/* ---------------- 静态库归档（ar） ----------------
 * 只实现“按需拉取”所需的子集：
 *   - 解析 60 字节成员头；
 *   - 支持 GNU `//` 长名表 + `/N` 引用；
 *   - 支持 BSD `#1/len` 长名；
 *   - 成员按 2 字节对齐推进（奇数大小补 1 字节）。
 * 成员内容不复制；data 指向归档文件缓冲区，生命周期到进程结束。
 */
typedef struct {
    char *name;             /* 成员名（已展开长名） */
    const uint8_t *data;    /* 成员内容起始指针 */
    size_t size;            /* 成员内容长度 */
    int selected;           /* 是否已被拉取 */
} ArMember;

typedef struct {
    char *path;             /* 归档路径（用于日志/错误） */
    uint8_t *file;          /* 整个归档文件缓冲区 */
    size_t size;
    ArMember *m;            /* 成员数组 */
    size_t n;
    size_t cap;
} Archive;

static Archive *g_ars;
static size_t g_nars;
static size_t g_capars;

static int ends_with(const char *s, const char *suf)
{
    size_t n = strlen(s);
    size_t k = strlen(suf);
    return n >= k && strcmp(s + n - k, suf) == 0;
}

static void ar_add_member(Archive *a, const char *name, const uint8_t *data,
                          size_t size)
{
    ArMember *m;
    if (a->n == a->cap) {
        a->cap = a->cap ? a->cap * 2 : 16;
        a->m = xrealloc(a->m, a->cap * sizeof(*a->m));
    }
    m = &a->m[a->n++];
    m->name = xstrdup(name);
    m->data = data;
    m->size = size;
    m->selected = 0;
}

/* 解析十进制字段：跳过前导空格，读到非数字为止；用于成员大小/长名长度。 */
static size_t ar_dec(const char *p, size_t n)
{
    size_t v = 0;
    size_t i = 0;
    while (i < n && p[i] == ' ')
        i++;
    while (i < n && p[i] >= '0' && p[i] <= '9') {
        v = v * 10 + (size_t)(p[i] - '0');
        i++;
    }
    return v;
}

/* 读取 .a 归档：校验 "!<arch>\n" 魔数，逐成员解析 60 字节头。
 * 遇到 GNU 长名表（"//"）先记录；"/N" 成员从长名表取名字；
 * "#1/len" 是 BSD 长名，名字嵌在成员数据前 len 字节。
 * 普通成员名取头部前 16 字节，遇到空格或 '/' 结束。 */
static void load_archive_input(const char *path)
{
    size_t size = 0;
    size_t off = 8;
    uint8_t *file = read_file(path, &size);
    const char *longtab = NULL;
    size_t longlen = 0;
    Archive *a;

    if (size < 8 || memcmp(file, "!<arch>\n", 8) != 0)
        die2("not an ar archive: ", path);

    if (g_nars == g_capars) {
        g_capars = g_capars ? g_capars * 2 : 4;
        g_ars = xrealloc(g_ars, g_capars * sizeof(*g_ars));
    }
    a = &g_ars[g_nars++];
    memset(a, 0, sizeof(*a));
    a->path = xstrdup(path);
    a->file = file;
    a->size = size;

    while (off + 60 <= size) {
        const char *h = (const char *)(file + off);
        size_t msize = ar_dec(h + 48, 10);
        const uint8_t *data = file + off + 60;
        char nm[512];
        size_t nlen = 0;

        if (h[58] != '`' || h[59] != '\n')
            die2("bad archive header: ", path);
        if (off + 60 + msize > size)
            die2("truncated archive: ", path);

        if (h[0] == '/' && h[1] == '/') {
            longtab = (const char *)data;
            longlen = msize;
        } else if (h[0] == '/') {
            if (h[1] >= '0' && h[1] <= '9') {
                size_t lo = (size_t)strtoul(h + 1, NULL, 10);
                if (longtab == NULL || lo >= longlen)
                    die2("bad long name reference: ", path);
                while (lo < longlen && longtab[lo] != '\n' &&
                       nlen + 1 < sizeof(nm)) {
                    if (longtab[lo] != '/')
                        nm[nlen++] = longtab[lo];
                    lo++;
                }
                nm[nlen] = '\0';
                ar_add_member(a, nm, data, msize);
            }
        } else if (h[0] == '#' && h[1] == '1' && h[2] == '/') {
            size_t n = (size_t)strtoul(h + 3, NULL, 10);
            if (n > msize)
                die2("bad BSD long name: ", path);
            if (n >= sizeof(nm))
                n = sizeof(nm) - 1;
            memcpy(nm, data, n);
            nm[n] = '\0';
            ar_add_member(a, nm, data + n, msize - n);
        } else {
            size_t i = 0;
            while (i < 16 && h[i] != ' ' && h[i] != '/') {
                nm[i] = h[i];
                i++;
            }
            nm[i] = '\0';
            if (i > 0)
                ar_add_member(a, nm, data, msize);
        }

        off += 60 + msize;
        if (msize & 1)
            off++;
    }
}

/* 读取归档成员的 ELF 符号视图；非 ELF 或无符号表返回 0。 */
static int ar_member_syms(const ArMember *m, Elf64_Sym **psyms,
                          size_t *pnsyms, const char **pstr)
{
    Elf64_Ehdr eh_local;
    Elf64_Ehdr *eh = &eh_local;
    Elf64_Shdr *sh;
    size_t i;

    if (m->size < sizeof(Elf64_Ehdr))
        return 0;
    /* 归档成员在归档文件中不保证 8 字节对齐，统一用 memcpy/对齐副本访问。 */
    memcpy(&eh_local, m->data, sizeof(eh_local));
    if (xarch_elf_validate(m->data, m->size) != NULL)
        return 0;
    if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0)
        return 0;
    if (eh->e_ident[EI_CLASS] != ELFCLASS64 ||
        eh->e_ident[EI_DATA] != ELFDATA2LSB)
        return 0;
    if (eh->e_machine != EM_XARCH && eh->e_machine != EM_RISCV)
        return 0;
    sh = xarch_elf_shdr_table(m->data, eh);
    if (sh == NULL)
        return 0;
    *psyms = NULL;
    *pnsyms = 0;
    *pstr = NULL;
    for (i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type == SHT_SYMTAB) {
            uint32_t link = sh[i].sh_link;
            *psyms = (Elf64_Sym *)xarch_elf_sec_copy(m->data, &sh[i]);
            *pnsyms = (size_t)(sh[i].sh_size / sizeof(Elf64_Sym));
            if (link >= eh->e_shnum)
                return 0;
            *pstr = (const char *)(m->data + sh[link].sh_offset);
            break;
        }
    }
    return (*psyms != NULL && *pstr != NULL) ? 1 : 0;
}

/* 收集当前已加载对象的“已定义全局符号”和“未定义全局符号”两个集合：
 *   defined：非 local、非 SECTION/FILE、st_shndx != UNDEF；
 *   needed ：STB_GLOBAL 且 st_shndx == UNDEF、且不在 defined 中。
 * 只把真正未定义的全局符号作为归档拉取条件（弱符号不强制拉取）。 */
static void collect_archive_sets(StrMap *defined, StrMap *needed)
{
    size_t i, k;
    for (i = 0; i < g_nobjs; i++) {
        Obj *o = &g_objs[i];
        for (k = 1; k < o->nsyms; k++) {
            Elf64_Sym *s = &o->syms[k];
            int bind = ELF64_ST_BIND(s->st_info);
            int type = ELF64_ST_TYPE(s->st_info);
            const char *name;
            if (type == STT_SECTION || type == STT_FILE)
                continue;
            if (bind == STB_LOCAL)
                continue;
            name = o->strtab + s->st_name;
            if (name[0] == '\0' || s->st_shndx == SHN_UNDEF)
                continue;
            strmap_put(defined, name, 1);
        }
    }
    for (i = 0; i < g_nobjs; i++) {
        Obj *o = &g_objs[i];
        for (k = 1; k < o->nsyms; k++) {
            Elf64_Sym *s = &o->syms[k];
            int bind = ELF64_ST_BIND(s->st_info);
            int type = ELF64_ST_TYPE(s->st_info);
            const char *name;
            size_t v;
            if (type == STT_SECTION || type == STT_FILE)
                continue;
            if (bind != STB_GLOBAL || s->st_shndx != SHN_UNDEF)
                continue;
            name = o->strtab + s->st_name;
            if (name[0] == '\0')
                continue;
            if (!strmap_get(defined, name, &v))
                strmap_put(needed, name, 1);
        }
    }
}

/* 按需拉取归档成员：只加载能解决当前未定义全局符号的成员，反复扫描。 */
static void resolve_archives(void)
{
    for (;;) {
        StrMap defined, needed;
        size_t ai, mi;
        int got = 0;

        if (g_nars == 0)
            return;
        strmap_init(&defined);
        strmap_init(&needed);
        collect_archive_sets(&defined, &needed);

        for (ai = 0; ai < g_nars && !got; ai++) {
            Archive *a = &g_ars[ai];
            for (mi = 0; mi < a->n; mi++) {
                ArMember *m = &a->m[mi];
                Elf64_Sym *syms;
                size_t nsyms, k;
                const char *str;
                if (m->selected)
                    continue;
                if (!ar_member_syms(m, &syms, &nsyms, &str))
                    continue;
                for (k = 1; k < nsyms; k++) {
                    int bind = ELF64_ST_BIND(syms[k].st_info);
                    int type = ELF64_ST_TYPE(syms[k].st_info);
                    const char *name;
                    size_t v;
                    if (type == STT_SECTION || type == STT_FILE)
                        continue;
                    if (bind == STB_LOCAL || syms[k].st_shndx == SHN_UNDEF)
                        continue;
                    name = str + syms[k].st_name;
                    if (name[0] == '\0')
                        continue;
                    if (strmap_get(&needed, name, &v)) {
                        char disp[1024];
                        uint8_t *copy = xmalloc(m->size);
                        Obj *o;
                        if (m->size != 0)
                            memcpy(copy, m->data, m->size);
                        snprintf(disp, sizeof(disp), "%s(%s)", a->path, m->name);
                        o = add_obj();
                        parse_obj(o, xstrdup(disp), copy, m->size);
                        m->selected = 1;
                        got = 1;
                        break;
                    }
                }
                if (got)
                    break;
            }
        }
        strmap_free(&defined);
        strmap_free(&needed);
        if (!got)
            break;
    }
}

static const char *sym_name(const Obj *o, uint32_t idx)
{
    if (idx >= o->nsyms)
        die("symbol index out of range");
    return o->strtab + o->syms[idx].st_name;
}

/* ---------------- 全局符号 ----------------
 * GSym 保存符号最终值（地址）与 bind/type/size；g_symmap 用名字哈希到
 * g_syms 下标。合并规则：
 *   - 两个 STB_GLOBAL 同名 => duplicate symbol 错误；
 *   - 弱符号可被强符号覆盖；
 *   - type 从 NOTYPE 升级为更具体类型；size 取较大值。
 */

typedef struct {
    char *name;
    uint64_t value;
    uint64_t size;
    int bind;
    int type;
} GSym;

static GSym *g_syms;
static size_t g_nsyms;
static size_t g_capsyms;
/* 全局符号名 -> g_syms 下标（平均 O(1) 查找）。 */
static StrMap g_symmap;

static GSym *gsym_find(const char *name)
{
    size_t idx;
    if (!strmap_get(&g_symmap, name, &idx))
        return NULL;
    return &g_syms[idx];
}

/* 登记/合并一个全局符号。
 * 新符号追加到 g_syms 并在 g_symmap 中记录下标（扩容后下标仍有效）。
 * 已存在时：强-强冲突报错；弱->强允许覆盖；类型/大小按“更具体/更大”合并。 */
static void gsym_add(const char *name, uint64_t value, int bind,
                     int type, uint64_t size)
{
    GSym *g = gsym_find(name);
    if (g == NULL) {
        size_t idx;
        if (g_nsyms == g_capsyms) {
            g_capsyms = g_capsyms ? g_capsyms * 2 : 32;
            g_syms = xrealloc(g_syms, g_capsyms * sizeof(*g_syms));
        }
        idx = g_nsyms;
        g_syms[idx].name = xstrdup(name);
        g_syms[idx].value = value;
        g_syms[idx].size = size;
        g_syms[idx].bind = bind;
        g_syms[idx].type = type;
        g_nsyms++;
        /* 哈希保存下标，g_syms 扩容后仍然有效。 */
        strmap_put(&g_symmap, g_syms[idx].name, idx);
        return;
    }
    if (g->bind == STB_GLOBAL && bind == STB_GLOBAL)
        die2("duplicate symbol: ", name);
    if (bind == STB_GLOBAL) {
        g->value = value;
        g->bind = STB_GLOBAL;
    }
    /* 合并时优先保留更具体的类型与更大的已知大小。 */
    if (g->type == STT_NOTYPE && type != STT_NOTYPE)
        g->type = type;
    if (size > g->size)
        g->size = size;
}

/* ---------------- 动态共享对象输入 ----------------
 * 链接阶段只关心 .so 的导出符号与 SONAME：
 *   - dynsym 优先，symtab 兜底；
 *   - SONAME 从 .dynamic 的 DT_SONAME 读取；
 *   - 记录 DT_NEEDED，输出时写入可执行文件的 .dynamic；
 *   - 不做重定位、不分配地址（运行时由 xarch-sim 固定基址 0x80000 加载）。
 */

static const char *path_base(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

/* 登记一个 DT_NEEDED 条目；重复名称不去重（保持输入顺序，便于诊断）。 */
static void needed_add(const char *name)
{
    if (g_nneeded == g_capneeded) {
        g_capneeded = g_capneeded ? g_capneeded * 2 : 4;
        g_needed = xrealloc(g_needed, g_capneeded * sizeof(*g_needed));
    }
    g_needed[g_nneeded++] = xstrdup(name);
}

typedef struct {
    uint64_t lo, hi;
} DsoRange;

static DsoRange *g_dso_ranges;
static size_t g_ndso_ranges;
static size_t g_capdso_ranges;

/* 读取 ET_DYN 的导出符号（dynsym 优先，symtab 兜底），并登记 SONAME。 */
static void load_dso(const char *path)
{
    size_t fsize = 0;
    uint8_t *file = read_file(path, &fsize);
    Elf64_Ehdr *eh;
    Elf64_Shdr *sh;
    const char *shstr = NULL;
    Elf64_Sym *syms = NULL;
    const char *str = NULL;
    size_t nsyms = 0;
    const char *soname = NULL;
    const char *verr;
    size_t i, k;

    if (fsize < sizeof(Elf64_Ehdr) || memcmp(file, ELFMAG, SELFMAG) != 0 ||
        ((Elf64_Ehdr *)file)->e_type != ET_DYN)
        die2("not a shared object: ", path);
    eh = (Elf64_Ehdr *)file;
    verr = xarch_elf_validate(file, fsize);
    if (verr != NULL)
        die2(verr, path);
    {
        Elf64_Phdr *phdrs = xarch_elf_phdr_table(file, eh);
        if (eh->e_phnum != 0 && phdrs == NULL)
            die2("out of memory: ", path);
        for (i = 0; i < eh->e_phnum; i++) {
            uint64_t lo, hi;
            size_t q;
            if (phdrs[i].p_type != PT_LOAD || phdrs[i].p_memsz == 0)
                continue;
            lo = phdrs[i].p_vaddr;
            if (phdrs[i].p_memsz > UINT64_MAX - lo) {
                free(phdrs);
                die2("bad segment range: ", path);
            }
            hi = lo + phdrs[i].p_memsz;
            for (q = 0; q < g_ndso_ranges; q++)
                if (lo < g_dso_ranges[q].hi && g_dso_ranges[q].lo < hi) {
                    free(phdrs);
                    die2("shared object load address overlaps existing DSO (fixed 0x80000 base): ", path);
                }
        }
        for (i = 0; i < eh->e_phnum; i++) {
            uint64_t lo;
            if (phdrs[i].p_type != PT_LOAD || phdrs[i].p_memsz == 0)
                continue;
            lo = phdrs[i].p_vaddr;
            if (g_ndso_ranges == g_capdso_ranges) {
                g_capdso_ranges = g_capdso_ranges ? g_capdso_ranges * 2 : 8;
                g_dso_ranges = xrealloc(g_dso_ranges,
                                        g_capdso_ranges * sizeof(*g_dso_ranges));
            }
            g_dso_ranges[g_ndso_ranges].lo = lo;
            g_dso_ranges[g_ndso_ranges].hi = lo + phdrs[i].p_memsz;
            g_ndso_ranges++;
        }
        free(phdrs);
    }
    if (eh->e_shstrndx >= eh->e_shnum)
        die2("bad shared object: ", path);
    sh = xarch_elf_shdr_table(file, eh);
    if (sh == NULL)
        die2("bad shared object: ", path);
    shstr = (const char *)(file + sh[eh->e_shstrndx].sh_offset);

    for (i = 0; i < eh->e_shnum; i++) {
        const char *n = shstr + sh[i].sh_name;
        if (sh[i].sh_type == SHT_DYNSYM ||
            (syms == NULL && sh[i].sh_type == SHT_SYMTAB)) {
            if (sh[i].sh_link < eh->e_shnum) {
                syms = (Elf64_Sym *)xarch_elf_sec_copy(file, &sh[i]);
                nsyms = (size_t)(sh[i].sh_size / sizeof(Elf64_Sym));
                str = (const char *)(file + sh[sh[i].sh_link].sh_offset);
            }
        } else if (strcmp(n, ".dynamic") == 0 && sh[i].sh_link < eh->e_shnum) {
            const char *dstr = (const char *)(file +
                                              sh[sh[i].sh_link].sh_offset);
            const uint64_t *d =
                (const uint64_t *)xarch_elf_sec_copy(file, &sh[i]);
            size_t nd = (size_t)(sh[i].sh_size / 8);
            size_t q;
            if (d == NULL)
                continue;
            for (q = 0; q + 1 < nd; q += 2) {
                if (d[q] == DT_NULL)
                    break;
                if (d[q] == DT_SONAME)
                    soname = dstr + d[q + 1];
            }
        }
    }
    if (syms == NULL || str == NULL)
        die2("shared object has no symbol table: ", path);
    for (k = 1; k < nsyms; k++) {
        int bind = ELF64_ST_BIND(syms[k].st_info);
        int type = ELF64_ST_TYPE(syms[k].st_info);
        const char *name = str + syms[k].st_name;
        if (name[0] == '\0' || syms[k].st_shndx == SHN_UNDEF)
            continue;
        if (bind == STB_LOCAL || type == STT_SECTION || type == STT_FILE)
            continue;
        if (strcmp(name, "__init_array_start") == 0 ||
            strcmp(name, "__init_array_end") == 0 ||
            strcmp(name, "__fini_array_start") == 0 ||
            strcmp(name, "__fini_array_end") == 0)
            continue;
        if (gsym_find(name) == NULL)
            gsym_add(name, syms[k].st_value, bind, type, syms[k].st_size);
    }
    needed_add(soname ? soname : path_base(path));
    have_dynamic = 1;
    XLOG("ld: shared input %s soname=%s", path,
         soname ? soname : path_base(path));
    free(file);
}

/* ---------------- 布局与符号取值 ----------------
 * 输出布局（低 -> 高）：
 *   .text | .init | .fini | .rodata | .init_array | .fini_array |
 *   .data | [dynamic area] | .bss
 * 其中 .init/.fini 跨对象连续拼接，保证 crti/crtbeginS/crtn 的
 * “序言-循环-尾声”顺序；.init_array/.fini_array 按 8 字节对齐。
 * 调试节不进入 PT_LOAD，单独放在文件尾部。
 */

static uint64_t g_text_vaddr;
static uint64_t g_data_vaddr;
static uint64_t g_bss_vaddr;
static uint64_t g_rodata_vaddr;
static uint64_t g_text_total;
static uint64_t g_text_size;
static uint64_t g_data_total;
static uint64_t g_bss_total;
static uint64_t g_rodata_total;
static uint64_t g_init_off, g_init_total;
static uint64_t g_fini_off, g_fini_total;
static uint64_t g_init_array_off, g_init_array_total;
static uint64_t g_fini_array_off, g_fini_array_total;
static uint64_t g_data_off, g_data_size;
static uint64_t g_debug_info_total, g_debug_abbrev_total;
static uint64_t g_debug_str_total, g_debug_line_total;
static uint64_t g_debug_info_off, g_debug_abbrev_off;
static uint64_t g_debug_str_off, g_debug_line_off;

/* 计算符号的最终地址：
 *   - UNDEF：查全局符号表；弱符号未定义时取 0，强符号未定义报错；
 *   - ABS：直接使用 st_value；
 *   - 其余：根据所在输入节映射到输出节的 vaddr + out_off + st_value。
 * 调试节使用文件偏移（非虚拟地址），与 readelf/DWARF 的约定一致。 */
static uint64_t sym_value(const Obj *o, uint32_t idx)
{
    const Elf64_Sym *s = &o->syms[idx];
    const char *name = sym_name(o, idx);

    if (s->st_shndx == SHN_UNDEF) {
        GSym *g = gsym_find(name);
        if (g == NULL) {
            if (ELF64_ST_BIND(s->st_info) == STB_WEAK)
                return 0;
            die2("undefined symbol: ", name);
        }
        return g->value;
    }
    if (s->st_shndx == SHN_ABS)
        return s->st_value;
    if (s->st_shndx >= o->shnum)
        die2("unsupported section index for symbol: ", name);
    {
        const char *sn = o->shstr + o->sh[s->st_shndx].sh_name;
        if (strcmp(sn, ".text") == 0)
            return g_text_vaddr + o->text.out_off + s->st_value;
        if (strcmp(sn, ".init") == 0)
            return g_text_vaddr + o->init.out_off + s->st_value;
        if (strcmp(sn, ".fini") == 0)
            return g_text_vaddr + o->fini.out_off + s->st_value;
        if (strcmp(sn, ".init_array") == 0)
            return g_data_vaddr + o->init_array.out_off + s->st_value;
        if (strcmp(sn, ".fini_array") == 0)
            return g_data_vaddr + o->fini_array.out_off + s->st_value;
        if (strcmp(sn, ".data") == 0)
            return g_data_vaddr + o->data.out_off + s->st_value;
        if (strcmp(sn, ".bss") == 0)
            return g_bss_vaddr + o->bss.out_off + s->st_value;
        if (strcmp(sn, ".rodata") == 0)
            return g_rodata_vaddr + o->rodata.out_off + s->st_value;
        if (strcmp(sn, ".debug_info") == 0)
            return g_debug_info_off + o->debug_info.out_off + s->st_value;
        if (strcmp(sn, ".debug_abbrev") == 0)
            return g_debug_abbrev_off + o->debug_abbrev.out_off + s->st_value;
        if (strcmp(sn, ".debug_str") == 0)
            return g_debug_str_off + o->debug_str.out_off + s->st_value;
        if (strcmp(sn, ".debug_line") == 0)
            return g_debug_line_off + o->debug_line.out_off + s->st_value;
        die2("symbol in unsupported section: ", name);
    }
    return 0;
}

/* ---------------- 重定位 ----------------
 * patch_* 只改指令中的立即数字段，保留 opcode/寄存器位：
 *   HI20      : 高 20 位（带 +0x800 舍入），越界报错；
 *   LO12_I/S  : 低 12 位，分别对应 I 型与 S 型编码；
 *   BRANCH    : B 型 13 位偏移（2 字节对齐）；
 *   JAL       : J 型 21 位偏移（2 字节对齐）。
 * xarch 指令 = [16-bit factor][RISC-V insn]，因此文本重定位的写入位置
 * 需要加上前缀长度（prefix_len_of）。
 */

static void patch_hi20(uint8_t *p, int64_t v)
{
    int64_t hi = (v + 0x800) >> 12;
    uint32_t w;
    if (hi < -524288 || hi > 524287)
        die("HI20 relocation out of range");
    w = rd32(p);
    w = (w & 0x00000FFFu) | (((uint32_t)hi & 0xFFFFFu) << 12);
    wr32(p, w);
}

static void patch_lo12_i(uint8_t *p, int64_t v)
{
    uint32_t w = rd32(p);
    w = (w & 0x000FFFFFu) | (((uint32_t)v & 0xFFFu) << 20);
    wr32(p, w);
}

static void patch_lo12_s(uint8_t *p, int64_t v)
{
    uint32_t u = (uint32_t)v & 0xFFFu;
    uint32_t w = rd32(p);
    w &= ~((0x7Fu << 25) | (0x1Fu << 7));
    w |= (((u >> 5) & 0x7Fu) << 25) | ((u & 0x1Fu) << 7);
    wr32(p, w);
}

static void patch_branch(uint8_t *p, int64_t off)
{
    uint32_t u;
    uint32_t w;
    if ((off & 1) != 0)
        die("branch target not 2-byte aligned");
    if (off < -4096 || off > 4094)
        die("branch relocation out of range");
    u = (uint32_t)(off & 0x1FFF);
    w = rd32(p);
    w &= ~((1u << 31) | (0x3Fu << 25) | (0xFu << 8) | (1u << 7));
    w |= (((u >> 12) & 1u) << 31) | (((u >> 5) & 0x3Fu) << 25) |
         (((u >> 1) & 0xFu) << 8) | (((u >> 11) & 1u) << 7);
    wr32(p, w);
}

static void patch_jal(uint8_t *p, int64_t off)
{
    uint32_t u;
    uint32_t w;
    if ((off & 1) != 0)
        die("jal target not 2-byte aligned");
    if (off < -1048576 || off > 1048574)
        die("jal relocation out of range");
    u = (uint32_t)(off & 0x1FFFFF);
    w = rd32(p);
    w &= ~((1u << 31) | (0x3FFu << 21) | (1u << 20) | (0xFFu << 12));
    w |= (((u >> 20) & 1u) << 31) | (((u >> 1) & 0x3FFu) << 21) |
         (((u >> 11) & 1u) << 20) | (((u >> 12) & 0xFFu) << 12);
    wr32(p, w);
}

static size_t prefix_len_of(const Obj *o)
{
    return (o->eh->e_machine != EM_XARCH || (o->eh->e_flags & EF_XARCH_NO_PREFIX)) ? 0u : 2u;
}

/* 重定位热路径：直接读取预先解析好的符号最终地址。 */
static uint64_t sym_cached(const Obj *o, uint32_t idx)
{
    if (idx >= o->nsyms || o->sym_vals == NULL)
        die("internal: bad symbol index in relocation");
    return o->sym_vals[idx];
}

/* 应用一个对象的重定位。
 *
 * 两遍处理 PCREL_HI20 / PCREL_LO12_I：
 *   第一遍收集所有 PCREL_HI20 的 (P, V=S+A-P)；
 *   第二遍遇到 PCREL_LO12_I 时，按 S 找到对应的 HI20 项，复用其 V。
 * 这样避免 LO12 重新计算高 20 位时的舍入不一致。
 *
 * 文本重定位写入 buf + merged + plen（前缀之后）；
 * 数据重定位直接写 buf + merged（32/64 位）。
 * 所有写入前都检查不越过当前输出节末尾。 */
static void apply_relocs(Obj *o, SecRef *rsec, int is_text, uint8_t *buf,
                         uint64_t sec_vaddr, uint64_t sec_out_off,
                         uint64_t sec_size)
{
    size_t n;
    size_t i;
    size_t plen = prefix_len_of(o);
    Elf64_Rela *r;
    typedef struct { uint64_t P; int64_t V; } HiEntry;
    HiEntry *his = NULL;
    size_t nhi = 0;
    size_t k;

    if (!rsec->present || rsec->size == 0)
        return;
    n = (size_t)(rsec->size / sizeof(Elf64_Rela));
    r = (Elf64_Rela *)rsec->data;

    for (i = 0; i < n; i++) {
        if ((uint32_t)ELF64_R_TYPE(r[i].r_info) == R_XARCH_PCREL_HI20)
            nhi++;
    }
    his = xmalloc((nhi ? nhi : 1) * sizeof(*his));
    k = 0;
    for (i = 0; i < n; i++) {
        uint64_t merged, P, S;
        int64_t A;
        if ((uint32_t)ELF64_R_TYPE(r[i].r_info) != R_XARCH_PCREL_HI20)
            continue;
        merged = sec_out_off + r[i].r_offset;
        P = sec_vaddr + merged;
        S = sym_cached(o, (uint32_t)ELF64_R_SYM(r[i].r_info));
        A = (int64_t)r[i].r_addend;
        his[k].P = P;
        his[k].V = (int64_t)(S + (uint64_t)A) - (int64_t)P;
        k++;
    }
    if (k != nhi)
        die("internal: PCREL_HI20 count mismatch");

    for (i = 0; i < n; i++) {
        uint32_t type = (uint32_t)ELF64_R_TYPE(r[i].r_info);
        uint32_t si = (uint32_t)ELF64_R_SYM(r[i].r_info);
        uint64_t off = r[i].r_offset;
        if (off > sec_size)
            die("relocation offset out of range");
        int64_t A = (int64_t)r[i].r_addend;
        uint64_t merged = sec_out_off + off;
        uint64_t P = sec_vaddr + merged;
        uint64_t S = sym_cached(o, si);

        if (is_text) {
            uint64_t woff = merged + plen;
            if (plen > sec_size - off || sec_size - off - plen < 4)
                die("relocation overruns .text");
            switch (type) {
            case R_XARCH_HI20:
                patch_hi20(buf + woff, (int64_t)(S + (uint64_t)A));
                break;
            case R_XARCH_LO12_I:
                patch_lo12_i(buf + woff, (int64_t)(S + (uint64_t)A));
                break;
            case R_XARCH_LO12_S:
                patch_lo12_s(buf + woff, (int64_t)(S + (uint64_t)A));
                break;
            case R_XARCH_BRANCH:
                patch_branch(buf + woff, (int64_t)(S + (uint64_t)A) - (int64_t)P);
                break;
            case R_XARCH_JAL:
                patch_jal(buf + woff, (int64_t)(S + (uint64_t)A) - (int64_t)P);
                break;
            case R_XARCH_PCREL_HI20:
                patch_hi20(buf + woff, (int64_t)(S + (uint64_t)A) - (int64_t)P);
                break;
            case R_XARCH_PCREL_LO12_I: {
                size_t j;
                int found = 0;
                for (j = 0; j < nhi; j++) {
                    if (his[j].P == S) {
                        patch_lo12_i(buf + woff, his[j].V);
                        found = 1;
                        break;
                    }
                }
                if (!found)
                    die("PCREL_LO12_I: no matching PCREL_HI20");
                break;
            }
            default:
                die("unsupported text relocation type");
            }
        } else {
            switch (type) {
            case R_XARCH_32:
                if (sec_size - off < 4)
                    die("relocation overruns .data");
                wr32(buf + merged, (uint32_t)(S + (uint64_t)A));
                break;
            case R_XARCH_64:
                if (sec_size - off < 8)
                    die("relocation overruns .data");
                wr64(buf + merged, (uint64_t)(S + (uint64_t)A));
                break;
            default:
                die("unsupported data relocation type");
            }
        }
    }
    free(his);
}

/* ---------------- ELF 输出 ----------------
 * 以下 helper 向 Buf 追加小端编码的 ELF 结构；字段偏移与 <elf.h> 一致。
 * 先拼接各节内容，再回填节头/程序头中的偏移与大小（两阶段构造）。
 */

/* Elf64_Sym：name(4) info(1) other(1) shndx(2) value(8) size(8)。 */
static void wr_sym(Buf *b, uint32_t name, int bind, int type,
                   uint16_t shndx, uint64_t value, uint64_t size)
{
    buf_w32(b, name);
    buf_byte(b, (uint8_t)((bind << 4) | (type & 0xF)));
    buf_byte(b, 0);
    buf_w16(b, shndx);
    buf_w64(b, value);
    buf_w64(b, size);
}

/* Elf64_Shdr：name/type/flags/addr/offset/size/link/info/addralign/entsize。 */
static void wr_shdr(Buf *b, uint32_t name, uint32_t type, uint64_t flags,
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

/* Elf64_Phdr：type/flags/offset/vaddr/paddr/filesz/memsz/align。 */
static void wr_phdr(Buf *b, uint32_t type, uint32_t flags, uint64_t off,
                    uint64_t vaddr, uint64_t paddr, uint64_t filesz,
                    uint64_t memsz, uint64_t align)
{
    buf_w32(b, type);
    buf_w32(b, flags);
    buf_w64(b, off);
    buf_w64(b, vaddr);
    buf_w64(b, paddr);
    buf_w64(b, filesz);
    buf_w64(b, memsz);
    buf_w64(b, align);
}

/* ---------------- 主程序 ---------------- */

static void usage(const char *prog)
{
    printf("usage: %s [-o OUT] [-e ENTRY] [--base ADDR] [--emulate-riscv]\n"
           "          [--phdr|--no-phdr] [--note|--no-note]\n"
           "          [--gnu-stack|--no-gnu-stack] [-z noexecstack|execstack]\n"
           "          [--dump-text FILE] [--log FILE] OBJ|LIB.a...\n", prog);
}

int main(int argc, char **argv)
{
    const char *outpath = "a.out";
    const char *entry_name = "_start";
    const char *dump_text = NULL;
    const char *logpath = NULL;
    uint64_t base = 0x10000;
    uint32_t emachine = EM_XARCH;
    uint32_t out_flags = 0;
    int have_flags = 0;
    int opt_note = 1;
    int opt_phdr = 1;
    int gnu_stack = 1;   /* 0=不发射, 1=RW, 2=RWX */
    size_t i;
    size_t total_relocs = 0;
    uint8_t *text_buf;
    uint8_t *data_buf;
    uint8_t *rodata_buf;
    uint8_t *debug_info_buf, *debug_abbrev_buf, *debug_str_buf, *debug_line_buf;
    int have_rodata;
    int have_note;
    int have_stack;
    int have_debug;
    int sec_symtab;
    uint64_t debug_file, debug_info_file, debug_abbrev_file;
    uint64_t debug_str_file, debug_line_file;
    int have_crt_code = 0;
    int nph;
    int nsec;
    uint64_t note_off = 0, note_vaddr = 0;
    uint64_t text_end_off, text_end_vaddr;
    Buf note;
    uint64_t rodata_file;
    uint64_t text_file, data_file, bss_off, symtab_off, strtab_off, shstr_off, shoff, total;
    uint64_t hdr;
    Buf strtab, symtab, shstr, out;
    uint32_t n_text, n_data, n_bss, n_rodata, n_note = 0;
    uint32_t n_init, n_fini, n_init_array, n_fini_array;
    uint32_t n_debug_info, n_debug_abbrev, n_debug_str, n_debug_line;
    uint32_t n_symtab, n_strtab, n_shstrtab;
    uint32_t n_interp = 0, n_dynstr = 0, n_dynsym = 0, n_hash = 0, n_dynamic = 0;
    int dyn_interp;          /* 可执行文件需要 PT_INTERP/.interp */
    uint32_t sec_dyn_base;
    int dyn_sec_count;
    uint64_t entry;
    GSym *es;

    /* ---------------- 阶段 0：解析命令行与输入 ----------------
     * 普通对象立即解析；.a 先记录成员，.so 只读取导出符号；
     * 归档成员在阶段 1 按需拉取。 */
    for (i = 1; i < (size_t)argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-o") == 0 && i + 1 < (size_t)argc) {
            outpath = argv[++i];
        } else if (strcmp(a, "--log") == 0 && i + 1 < (size_t)argc) {
            logpath = argv[++i];
        } else if (strcmp(a, "-e") == 0 && i + 1 < (size_t)argc) {
            entry_name = argv[++i];
        } else if (strcmp(a, "--base") == 0 && i + 1 < (size_t)argc) {
            char *end = NULL;
            base = strtoull(argv[++i], &end, 0);
            if (end == argv[i] || *end != '\0')
                die("bad --base value");
        } else if (strcmp(a, "--emulate-riscv") == 0) {
            emachine = EM_RISCV;
        } else if (strcmp(a, "--shared") == 0) {
            opt_shared = 1;
            have_dynamic = 1;
        } else if (strcmp(a, "--soname") == 0 && i + 1 < (size_t)argc) {
            opt_soname = argv[++i];
        } else if (strcmp(a, "--note") == 0) {
            opt_note = 1;
        } else if (strcmp(a, "--no-note") == 0) {
            opt_note = 0;
        } else if (strcmp(a, "--phdr") == 0) {
            opt_phdr = 1;
        } else if (strcmp(a, "--no-phdr") == 0) {
            opt_phdr = 0;
        } else if (strcmp(a, "--gnu-stack") == 0) {
            gnu_stack = 1;
        } else if (strcmp(a, "--no-gnu-stack") == 0) {
            gnu_stack = 0;
        } else if (strcmp(a, "-z") == 0 && i + 1 < (size_t)argc) {
            const char *z = argv[++i];
            if (strcmp(z, "noexecstack") == 0)
                gnu_stack = 1;
            else if (strcmp(z, "execstack") == 0)
                gnu_stack = 2;
            else
                die2("unsupported -z option: ", z);
        } else if (strcmp(a, "--dump-text") == 0 && i + 1 < (size_t)argc) {
            dump_text = argv[++i];
        } else if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            usage(argv[0]);
            return 0;
        } else if (strcmp(a, "--version") == 0 || strcmp(a, "-v") == 0) {
            printf("xarch-ld (xarch-toolchain) %s\n", XARCH_FULL_VERSION);
            return 0;
        } else if (a[0] == '-') {
            fprintf(stderr, "unknown option: %s\n", a);
            usage(argv[0]);
            return 1;
        } else if (ends_with(a, ".so")) {
            load_dso(a);
        } else if (ends_with(a, ".a")) {
            load_archive_input(a);
        } else {
            Obj *o = add_obj();
            load_obj(o, a);
        }
    }

    /* ---------------- 阶段 1：按需拉取归档成员 ---------------- */
    /* 先加载普通对象，再按需从归档中拉取成员解决未定义符号。 */
    resolve_archives();

    if (g_nobjs == 0) {
        usage(argv[0]);
        return 1;
    }

    xlog_open(logpath);
    atexit(xlog_close);

    /* ---------------- 阶段 2：合并节并计算布局 ---------------- */
    /* 合并段布局（按输出节分组，保证 .init/.fini 跨对象连续） */
    g_text_total = 0;
    g_data_total = 0;
    g_bss_total = 0;
    g_rodata_total = 0;
    g_init_off = g_fini_off = 0;
    g_init_total = g_fini_total = 0;
    g_init_array_off = g_fini_array_off = 0;
    g_init_array_total = g_fini_array_total = 0;
    g_data_off = g_data_size = 0;

    for (i = 0; i < g_nobjs; i++) {
        Obj *o = &g_objs[i];
        uint64_t a;
        uint32_t f = o->eh->e_flags & 0xFFu;
        if (!have_flags) {
            out_flags = f;
            have_flags = 1;
        } else if ((out_flags & 0x3u) != (f & 0x3u)) {
            die("mixed prefix profiles in inputs");
        } else if ((out_flags & 0xFCu) != (f & 0xFCu)) {
            die("mixed ABI/ISA flags in inputs");
        }
        a = o->text.align >= 2 ? o->text.align : 2;
        g_text_total = align_up(g_text_total, a);
        o->text.out_off = g_text_total;
        g_text_total += o->text.size;

        a = o->rodata.align >= 8 ? o->rodata.align : 8;
        g_rodata_total = align_up(g_rodata_total, a);
        o->rodata.out_off = g_rodata_total;
        g_rodata_total += o->rodata.size;
        if (o->init.size != 0 || o->fini.size != 0)
            have_crt_code = 1;
    }
    g_text_size = g_text_total;

    if (!have_crt_code) {
        /* 没有 CRT 代码时保持原有最小布局 */
        g_init_off = g_text_size;
        g_fini_off = g_text_size;
        g_text_total = align_up(g_text_size, 2);
    } else {
        g_init_off = align_up(g_text_total, 4);
        for (i = 0; i < g_nobjs; i++) {
            Obj *o = &g_objs[i];
            g_init_total = align_up(g_init_total, 2);
            o->init.out_off = g_init_off + g_init_total;
            if (o->init.size != 0)
                XLOG("ld: init %s off=0x%llx size=%llu", o->path,
                     (unsigned long long)o->init.out_off,
                     (unsigned long long)o->init.size);
            g_init_total += o->init.size;
        }

        g_fini_off = align_up(g_init_off + g_init_total, 4);
        for (i = 0; i < g_nobjs; i++) {
            Obj *o = &g_objs[i];
            g_fini_total = align_up(g_fini_total, 2);
            o->fini.out_off = g_fini_off + g_fini_total;
            g_fini_total += o->fini.size;
        }
        g_text_total = align_up(g_fini_off + g_fini_total, 2);
    }

    for (i = 0; i < g_nobjs; i++) {
        Obj *o = &g_objs[i];
        uint64_t a = o->init_array.align >= 8 ? o->init_array.align : 8;
        g_init_array_total = align_up(g_init_array_total, a);
        o->init_array.out_off = g_init_array_total;
        g_init_array_total += o->init_array.size;
    }
    g_init_array_off = 0;

    g_fini_array_off = align_up(g_init_array_total, 8);
    for (i = 0; i < g_nobjs; i++) {
        Obj *o = &g_objs[i];
        uint64_t a = o->fini_array.align >= 8 ? o->fini_array.align : 8;
        g_fini_array_total = align_up(g_fini_array_total, a);
        o->fini_array.out_off = g_fini_array_off + g_fini_array_total;
        g_fini_array_total += o->fini_array.size;
    }

    g_data_off = align_up(g_fini_array_off + g_fini_array_total, 8);
    for (i = 0; i < g_nobjs; i++) {
        Obj *o = &g_objs[i];
        uint64_t a = o->data.align >= 8 ? o->data.align : 8;
        g_data_size = align_up(g_data_size, a);
        o->data.out_off = g_data_off + g_data_size;
        g_data_size += o->data.size;
    }
    g_data_total = g_data_off + g_data_size;

    /* 动态元数据预留区放在 RW LOAD 末尾，BSS 顺延。 */
    if (have_dynamic) {
        g_data_total = align_up(g_data_total, 8);
        g_dyn_area_off = g_data_total;
        g_data_total += DYN_AREA_SIZE;
    } else {
        g_dyn_area_off = g_data_total;
    }

    for (i = 0; i < g_nobjs; i++) {
        Obj *o = &g_objs[i];
        uint64_t a = o->bss.align >= 8 ? o->bss.align : 8;
        g_bss_total = align_up(g_bss_total, a);
        o->bss.out_off = g_bss_total;
        g_bss_total += o->bss.size;
    }
    g_debug_info_off = 0;
    g_debug_abbrev_off = 0;
    g_debug_str_off = 0;
    g_debug_line_off = 0;
    g_debug_info_total = g_debug_abbrev_total = 0;
    g_debug_str_total = g_debug_line_total = 0;
    for (i = 0; i < g_nobjs; i++) {
        Obj *o = &g_objs[i];
        o->debug_info.out_off = g_debug_info_total;
        g_debug_info_total += o->debug_info.size;
        o->debug_abbrev.out_off = g_debug_abbrev_total;
        g_debug_abbrev_total += o->debug_abbrev.size;
        o->debug_str.out_off = g_debug_str_total;
        g_debug_str_total += o->debug_str.size;
        o->debug_line.out_off = g_debug_line_total;
        g_debug_line_total += o->debug_line.size;
    }
    have_debug = (g_debug_info_total || g_debug_abbrev_total ||
                  g_debug_str_total || g_debug_line_total);
    g_text_total = align_up(g_text_total, 2);

    /* --emulate-riscv 时按标准 RISC-V 解释 e_flags；P0-ZERO 不可模拟 */
    if (emachine == EM_RISCV) {
        if ((out_flags & 0x3u) == 1u)
            die("P0-ZERO cannot be emulated on standard RISC-V");
        out_flags = 0;
    }

    /* 可选的 .note.xarch（PT_NOTE）内容，放在 .text 之后 */
    buf_init(&note);
    have_note = opt_note;
    if (have_note)
        note = build_xarch_note(out_flags, emachine == EM_RISCV);
    have_stack = (gnu_stack != 0);

    text_buf = xcalloc((size_t)(g_text_total ? g_text_total : 1), 1);
    data_buf = xcalloc((size_t)(g_data_total ? g_data_total : 1), 1);
    rodata_buf = xcalloc((size_t)(g_rodata_total ? g_rodata_total : 1), 1);
    debug_info_buf = xcalloc((size_t)(g_debug_info_total ? g_debug_info_total : 1), 1);
    debug_abbrev_buf = xcalloc((size_t)(g_debug_abbrev_total ? g_debug_abbrev_total : 1), 1);
    debug_str_buf = xcalloc((size_t)(g_debug_str_total ? g_debug_str_total : 1), 1);
    debug_line_buf = xcalloc((size_t)(g_debug_line_total ? g_debug_line_total : 1), 1);
    for (i = 0; i < g_nobjs; i++) {
        Obj *o = &g_objs[i];
        if (o->text.size != 0)
            memcpy(text_buf + o->text.out_off, o->text.data, (size_t)o->text.size);
        if (o->init.size != 0)
            memcpy(text_buf + o->init.out_off, o->init.data, (size_t)o->init.size);
        if (o->fini.size != 0)
            memcpy(text_buf + o->fini.out_off, o->fini.data, (size_t)o->fini.size);
        if (o->init_array.size != 0)
            memcpy(data_buf + o->init_array.out_off, o->init_array.data,
                   (size_t)o->init_array.size);
        if (o->fini_array.size != 0)
            memcpy(data_buf + o->fini_array.out_off, o->fini_array.data,
                   (size_t)o->fini_array.size);
        if (o->data.size != 0)
            memcpy(data_buf + o->data.out_off, o->data.data, (size_t)o->data.size);
        if (o->rodata.size != 0)
            memcpy(rodata_buf + o->rodata.out_off, o->rodata.data,
                   (size_t)o->rodata.size);
        if (o->debug_info.size != 0)
            memcpy(debug_info_buf + o->debug_info.out_off, o->debug_info.data,
                   (size_t)o->debug_info.size);
        if (o->debug_abbrev.size != 0)
            memcpy(debug_abbrev_buf + o->debug_abbrev.out_off,
                   o->debug_abbrev.data, (size_t)o->debug_abbrev.size);
        if (o->debug_str.size != 0)
            memcpy(debug_str_buf + o->debug_str.out_off, o->debug_str.data,
                   (size_t)o->debug_str.size);
        if (o->debug_line.size != 0)
            memcpy(debug_line_buf + o->debug_line.out_off, o->debug_line.data,
                   (size_t)o->debug_line.size);
    }

    /* ---------------- 阶段 3：确定虚拟地址与全局符号 ---------------- */
    /* 地址布局：note 紧随 .text 并纳入第一个 PT_LOAD */
    have_rodata = (g_rodata_total != 0);
    dyn_interp = have_dynamic && !opt_shared;
    nph = 2 + (have_rodata ? 1 : 0) + (have_note ? 1 : 0) +
          (have_stack ? 1 : 0) + (opt_phdr ? 1 : 0) +
          (have_dynamic ? 1 : 0) + (dyn_interp ? 1 : 0);
    hdr = 64 + (uint64_t)nph * 56;
    g_text_vaddr = align_up(base + hdr, 4);
    text_file = hdr;
    text_end_off = hdr + g_text_total;
    text_end_vaddr = g_text_vaddr + g_text_total;
    if (have_note) {
        note_off = align_up(text_end_off, 4);
        note_vaddr = g_text_vaddr + (note_off - hdr);
        text_end_off = note_off + note.len;
        text_end_vaddr = note_vaddr + note.len;
    }
    if (have_rodata) {
        g_rodata_vaddr = align_up(text_end_vaddr, 0x1000);
        rodata_file = align_up(text_end_off, 0x1000);
        g_data_vaddr = align_up(g_rodata_vaddr + g_rodata_total, 0x1000);
        data_file = align_up(rodata_file + g_rodata_total, 0x1000);
    } else {
        g_rodata_vaddr = align_up(text_end_vaddr, 8);
        rodata_file = 0;
        g_data_vaddr = align_up(text_end_vaddr, 0x1000);
        data_file = align_up(text_end_off, 0x1000);
    }
    g_bss_vaddr = align_up(g_data_vaddr + g_data_total, 8);
    bss_off = data_file + g_data_total;
    g_dyn_area_vaddr = g_data_vaddr + g_dyn_area_off;

    /* 全局符号 */
    for (i = 0; i < g_nobjs; i++) {
        Obj *o = &g_objs[i];
        size_t k;
        for (k = 1; k < o->nsyms; k++) {
            Elf64_Sym *s = &o->syms[k];
            int bind = ELF64_ST_BIND(s->st_info);
            int type = ELF64_ST_TYPE(s->st_info);
            if (type == STT_SECTION || type == STT_FILE)
                continue;
            if (bind == STB_LOCAL)
                continue;
            if (s->st_shndx == SHN_UNDEF)
                continue;
            gsym_add(sym_name(o, (uint32_t)k), sym_value(o, (uint32_t)k), bind,
                     type, s->st_size);
        }
    }

    /* 合成 init/fini array 边界符号，供启动代码遍历构造/析构函数 */
    gsym_add("__init_array_start", g_data_vaddr + g_init_array_off, STB_GLOBAL,
             STT_OBJECT, 0);
    gsym_add("__init_array_end",
             g_data_vaddr + g_init_array_off + g_init_array_total, STB_GLOBAL,
             STT_OBJECT, 0);
    gsym_add("__fini_array_start", g_data_vaddr + g_fini_array_off, STB_GLOBAL,
             STT_OBJECT, 0);
    gsym_add("__fini_array_end",
             g_data_vaddr + g_fini_array_off + g_fini_array_total, STB_GLOBAL,
             STT_OBJECT, 0);

    if (opt_shared) {
        entry = 0;
    } else {
        es = gsym_find(entry_name);
        if (es == NULL)
            die2("entry symbol not found: ", entry_name);
        entry = es->value;
    }

    /* 布局与全局符号已确定：为每个对象预解析符号最终地址。
     * 重定位数量通常远大于符号数量，这样可避免每条重定位重复做
     * 名字哈希与节名比较。 */
    for (i = 0; i < g_nobjs; i++) {
        Obj *o = &g_objs[i];
        size_t k;
        o->sym_vals = xmalloc((o->nsyms ? o->nsyms : 1) * sizeof(uint64_t));
        o->sym_vals[0] = 0;
        for (k = 1; k < o->nsyms; k++)
            o->sym_vals[k] = sym_value(o, (uint32_t)k);
    }

    XLOG("ld: objects=%zu text=%llu data=%llu bss=%llu rodata=%llu",
         g_nobjs,
         (unsigned long long)g_text_total,
         (unsigned long long)g_data_total,
         (unsigned long long)g_bss_total,
         (unsigned long long)g_rodata_total);
    for (i = 0; i < g_nobjs; i++) {
        total_relocs += (size_t)(g_objs[i].rela_text.size / sizeof(Elf64_Rela));
        total_relocs += (size_t)(g_objs[i].rela_data.size / sizeof(Elf64_Rela));
        total_relocs += (size_t)(g_objs[i].rela_rodata.size / sizeof(Elf64_Rela));
        total_relocs += (size_t)(g_objs[i].rela_init.size / sizeof(Elf64_Rela));
        total_relocs += (size_t)(g_objs[i].rela_fini.size / sizeof(Elf64_Rela));
        total_relocs += (size_t)(g_objs[i].rela_init_array.size / sizeof(Elf64_Rela));
        total_relocs += (size_t)(g_objs[i].rela_fini_array.size / sizeof(Elf64_Rela));
    }
    XLOG("ld: relocs=%zu", total_relocs);
    XLOG("ld: note=%s (%llu bytes) gnu_stack=%s",
         have_note ? ".note.xarch" : "none",
         (unsigned long long)(have_note ? note.len : 0),
         have_stack ? (gnu_stack == 2 ? "rwx" : "rw") : "absent");
    XLOG("ld: text=0x%llx rodata=0x%llx data=0x%llx bss=0x%llx entry=%s=0x%llx",
         (unsigned long long)g_text_vaddr,
         (unsigned long long)g_rodata_vaddr,
         (unsigned long long)g_data_vaddr,
         (unsigned long long)g_bss_vaddr,
         entry_name, (unsigned long long)entry);

    /* ---------------- 阶段 4：应用重定位 ---------------- */
    /* 应用重定位 */
    for (i = 0; i < g_nobjs; i++) {
        Obj *o = &g_objs[i];
        apply_relocs(o, &o->rela_text, 1, text_buf, g_text_vaddr,
                     o->text.out_off, o->text.size);
        apply_relocs(o, &o->rela_init, 1, text_buf, g_text_vaddr,
                     o->init.out_off, o->init.size);
        apply_relocs(o, &o->rela_fini, 1, text_buf, g_text_vaddr,
                     o->fini.out_off, o->fini.size);
        apply_relocs(o, &o->rela_data, 0, data_buf, g_data_vaddr,
                     o->data.out_off, o->data.size);
        apply_relocs(o, &o->rela_init_array, 0, data_buf, g_data_vaddr,
                     o->init_array.out_off, o->init_array.size);
        apply_relocs(o, &o->rela_fini_array, 0, data_buf, g_data_vaddr,
                     o->fini_array.out_off, o->fini_array.size);
        apply_relocs(o, &o->rela_rodata, 0, rodata_buf, g_rodata_vaddr,
                     o->rodata.out_off, o->rodata.size);
        apply_relocs(o, &o->rela_debug_info, 0, debug_info_buf, 0,
                     o->debug_info.out_off, o->debug_info.size);
        apply_relocs(o, &o->rela_debug_abbrev, 0, debug_abbrev_buf, 0,
                     o->debug_abbrev.out_off, o->debug_abbrev.size);
        apply_relocs(o, &o->rela_debug_str, 0, debug_str_buf, 0,
                     o->debug_str.out_off, o->debug_str.size);
        apply_relocs(o, &o->rela_debug_line, 0, debug_line_buf, 0,
                     o->debug_line.out_off, o->debug_line.size);
    }

    if (dump_text != NULL) {
        FILE *f = fopen(dump_text, "wb");
        if (f == NULL) {
            perror(dump_text);
            return 1;
        }
        if (g_text_total != 0 && fwrite(text_buf, 1, (size_t)g_text_total, f) != g_text_total)
            die("write dump-text failed");
        fclose(f);
    }

    /* ---------------- 阶段 5：构建符号表/字符串表/节名表 ---------------- */
    /* 构建符号表/字符串表/节名表 */
    buf_init(&strtab);
    buf_init(&symtab);
    buf_init(&shstr);
    buf_byte(&strtab, 0);
    buf_byte(&shstr, 0);

    n_text = (uint32_t)shstr.len;
    buf_put(&shstr, ".text", 6);
    n_init = (uint32_t)shstr.len;
    buf_put(&shstr, ".init", 6);
    n_fini = (uint32_t)shstr.len;
    buf_put(&shstr, ".fini", 6);
    n_init_array = (uint32_t)shstr.len;
    buf_put(&shstr, ".init_array", 12);
    n_fini_array = (uint32_t)shstr.len;
    buf_put(&shstr, ".fini_array", 12);
    n_data = (uint32_t)shstr.len;
    buf_put(&shstr, ".data", 6);
    n_bss = (uint32_t)shstr.len;
    buf_put(&shstr, ".bss", 5);
    n_rodata = (uint32_t)shstr.len;
    buf_put(&shstr, ".rodata", 8);
    n_symtab = (uint32_t)shstr.len;
    buf_put(&shstr, ".symtab", 8);
    n_strtab = (uint32_t)shstr.len;
    buf_put(&shstr, ".strtab", 8);
    n_shstrtab = (uint32_t)shstr.len;
    buf_put(&shstr, ".shstrtab", 10);
    if (have_note) {
        n_note = (uint32_t)shstr.len;
        buf_put(&shstr, ".note.xarch", 12);
    }
    n_debug_info = (uint32_t)shstr.len;
    buf_put(&shstr, ".debug_info", 12);
    n_debug_abbrev = (uint32_t)shstr.len;
    buf_put(&shstr, ".debug_abbrev", 14);
    n_debug_str = (uint32_t)shstr.len;
    buf_put(&shstr, ".debug_str", 11);
    n_debug_line = (uint32_t)shstr.len;
    buf_put(&shstr, ".debug_line", 12);
    if (have_dynamic) {
        if (!opt_shared) {
            n_interp = (uint32_t)shstr.len;
            buf_put(&shstr, ".interp", 8);
        }
        n_dynstr = (uint32_t)shstr.len;
        buf_put(&shstr, ".dynstr", 8);
        n_dynsym = (uint32_t)shstr.len;
        buf_put(&shstr, ".dynsym", 8);
        n_hash = (uint32_t)shstr.len;
        buf_put(&shstr, ".hash", 6);
        n_dynamic = (uint32_t)shstr.len;
        buf_put(&shstr, ".dynamic", 9);
    }

    wr_sym(&symtab, 0, STB_LOCAL, STT_NOTYPE, 0, 0, 0);
    wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, 1, 0, 0);
    wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, 2, 0, 0);
    wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, 3, 0, 0);
    wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, 4, 0, 0);
    wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, 5, 0, 0);
    wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, 6, 0, 0);
    wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, 7, 0, 0);
    wr_sym(&symtab, 0, STB_LOCAL, STT_SECTION, 8, 0, 0);
    for (i = 0; i < g_nsyms; i++) {
        GSym *g = &g_syms[i];
        uint32_t no = (uint32_t)strtab.len;
        uint16_t shndx;
        buf_put(&strtab, g->name, strlen(g->name) + 1);
        if (strcmp(g->name, "__init_array_start") == 0 ||
            strcmp(g->name, "__init_array_end") == 0)
            shndx = 4;
        else if (strcmp(g->name, "__fini_array_start") == 0 ||
                 strcmp(g->name, "__fini_array_end") == 0)
            shndx = 5;
        else if (g->value >= g_text_vaddr && g->value < g_text_vaddr + g_text_size)
            shndx = 1;
        else if (g->value >= g_text_vaddr + g_init_off &&
                 g->value < g_text_vaddr + g_init_off + g_init_total)
            shndx = 2;
        else if (g->value >= g_text_vaddr + g_fini_off &&
                 g->value < g_text_vaddr + g_fini_off + g_fini_total)
            shndx = 3;
        else if (g->value >= g_data_vaddr + g_init_array_off &&
                 g->value < g_data_vaddr + g_init_array_off + g_init_array_total)
            shndx = 4;
        else if (g->value >= g_data_vaddr + g_fini_array_off &&
                 g->value < g_data_vaddr + g_fini_array_off + g_fini_array_total)
            shndx = 5;
        else if (g->value >= g_data_vaddr + g_data_off &&
                 g->value < g_data_vaddr + g_data_off + g_data_size)
            shndx = 6;
        else if (g->value >= g_bss_vaddr && g->value < g_bss_vaddr + g_bss_total)
            shndx = 7;
        else if (g->value >= g_rodata_vaddr &&
                 g->value < g_rodata_vaddr + g_rodata_total)
            shndx = 8;
        else
            shndx = SHN_ABS;
        wr_sym(&symtab, no, g->bind, g->type, shndx, g->value, g->size);
    }

    /* ---------------- 阶段 6：动态元数据（.so 或含 DT_NEEDED 的可执行文件） ---------------- */
    /* 动态元数据：dynstr/dynsym/hash/dynamic（+ 可执行文件 interp）。
     * 全部放在 RW LOAD 的预留区，避免新增段。 */
    {
        Buf dynstr, dynsym, hash, dynamic;
        Buf interp;
        size_t di, dj;
        size_t interp_off = 0, dynstr_off, dynsym_off, hash_off, dynamic_off;
        size_t nbucket, nchain, i2;
        static const char interp_path[] = "/lib/ld-xarch.so.1";
        size_t *needed_off = NULL;
        size_t soname_off = 0;

        buf_init(&dynstr);
        buf_init(&dynsym);
        buf_init(&hash);
        buf_init(&dynamic);
        buf_init(&interp);
        buf_byte(&dynstr, 0);
        buf_put(&interp, interp_path, sizeof(interp_path));

        if (!have_dynamic) {
            /* 静态链接：不生成动态节 */
        } else {
            if (g_nneeded != 0)
                needed_off = xcalloc(g_nneeded, sizeof(size_t));
            for (di = 0; di < g_nneeded; di++) {
                needed_off[di] = dynstr.len;
                buf_put(&dynstr, g_needed[di], strlen(g_needed[di]) + 1);
            }
            if (opt_shared) {
                const char *son = opt_soname ? opt_soname : "libxarch.so";
                soname_off = dynstr.len;
                buf_put(&dynstr, son, strlen(son) + 1);
            }

            wr_sym(&dynsym, 0, STB_LOCAL, STT_NOTYPE, 0, 0, 0);
            for (di = 0; di < g_nsyms; di++) {
                GSym *g = &g_syms[di];
                uint32_t no = (uint32_t)dynstr.len;
                uint16_t shndx;
                buf_put(&dynstr, g->name, strlen(g->name) + 1);
                if (g->value >= g_text_vaddr && g->value < g_text_vaddr + g_text_size)
                    shndx = 1;
                else if (g->value >= g_text_vaddr + g_init_off &&
                         g->value < g_text_vaddr + g_init_off + g_init_total)
                    shndx = 2;
                else if (g->value >= g_text_vaddr + g_fini_off &&
                         g->value < g_text_vaddr + g_fini_off + g_fini_total)
                    shndx = 3;
                else if (g->value >= g_data_vaddr &&
                         g->value < g_data_vaddr + g_data_off + g_data_size)
                    shndx = 6;
                else if (g->value >= g_bss_vaddr &&
                         g->value < g_bss_vaddr + g_bss_total)
                    shndx = 7;
                else if (g->value >= g_rodata_vaddr &&
                         g->value < g_rodata_vaddr + g_rodata_total)
                    shndx = 8;
                else
                    shndx = SHN_ABS;
                wr_sym(&dynsym, no, g->bind, g->type, shndx, g->value, g->size);
            }

            nchain = g_nsyms + 1;
            nbucket = nchain / 4;
            if (nbucket == 0)
                nbucket = 1;
            {
                uint32_t *buckets = xcalloc(nbucket, sizeof(uint32_t));
                uint32_t *chains = xcalloc(nchain, sizeof(uint32_t));
                for (i2 = 1; i2 < nchain; i2++) {
                    const char *s = g_syms[i2 - 1].name;
                    uint32_t h = 0;
                    while (*s) {
                        h = (h << 4) + (unsigned char)*s++;
                        {
                            uint32_t g2 = h & 0xF0000000u;
                            if (g2)
                                h ^= g2 >> 24;
                            h &= ~g2;
                        }
                    }
                    dj = h % nbucket;
                    chains[i2] = buckets[dj];
                    buckets[dj] = (uint32_t)i2;
                }
                buf_w32(&hash, (uint32_t)nbucket);
                buf_w32(&hash, (uint32_t)nchain);
                for (i2 = 0; i2 < nbucket; i2++)
                    buf_w32(&hash, buckets[i2]);
                for (i2 = 0; i2 < nchain; i2++)
                    buf_w32(&hash, chains[i2]);
                free(buckets);
                free(chains);
            }
        }

        if (have_dynamic) {
            size_t off = 0;
            if (!opt_shared) {
                interp_off = off;
                off += interp.len;
                g_dyn_interp_off = interp_off;
                g_dyn_interp_size = interp.len;
                g_dyn_interp_vaddr = g_dyn_area_vaddr + interp_off;
            }
            dynstr_off = off;
            off += dynstr.len;
            dynsym_off = align_up(off, 8);
            off = dynsym_off + dynsym.len;
            hash_off = align_up(off, 8);
            off = hash_off + hash.len;
            dynamic_off = align_up(off, 8);

            for (di = 0; di < g_nneeded; di++) {
                buf_w64(&dynamic, DT_NEEDED);
                buf_w64(&dynamic, needed_off[di]);
            }
            if (opt_shared) {
                buf_w64(&dynamic, DT_SONAME);
                buf_w64(&dynamic, soname_off);
            }
            buf_w64(&dynamic, DT_STRTAB);
            buf_w64(&dynamic, g_dyn_area_vaddr + dynstr_off);
            buf_w64(&dynamic, DT_SYMTAB);
            buf_w64(&dynamic, g_dyn_area_vaddr + dynsym_off);
            buf_w64(&dynamic, DT_HASH);
            buf_w64(&dynamic, g_dyn_area_vaddr + hash_off);
            buf_w64(&dynamic, DT_STRSZ);
            buf_w64(&dynamic, dynstr.len);
            buf_w64(&dynamic, DT_SYMENT);
            buf_w64(&dynamic, sizeof(Elf64_Sym));
            buf_w64(&dynamic, DT_NULL);
            buf_w64(&dynamic, 0);

            if (dynamic_off + dynamic.len > DYN_AREA_SIZE)
                die("dynamic metadata area overflow");
            if (dynamic_off + dynamic.len > 0)
                memset(data_buf + g_dyn_area_off, 0, DYN_AREA_SIZE);
            if (!opt_shared)
                memcpy(data_buf + g_dyn_area_off + interp_off, interp.p, interp.len);
            memcpy(data_buf + g_dyn_area_off + dynstr_off, dynstr.p, dynstr.len);
            memcpy(data_buf + g_dyn_area_off + dynsym_off, dynsym.p, dynsym.len);
            memcpy(data_buf + g_dyn_area_off + hash_off, hash.p, hash.len);
            memcpy(data_buf + g_dyn_area_off + dynamic_off, dynamic.p, dynamic.len);
            g_dyn_dynamic_off = dynamic_off;
            g_dyn_dynamic_size = dynamic.len;
            g_dyn_dynamic_vaddr = g_dyn_area_vaddr + dynamic_off;

            {
                /* 记录给节头使用；用全局临时量 */
                g_dyn_dynstr_off = dynstr_off;
                g_dyn_dynstr_size = dynstr.len;
                g_dyn_dynsym_off = dynsym_off;
                g_dyn_dynsym_size = dynsym.len;
                g_dyn_hash_off = hash_off;
                g_dyn_hash_size = hash.len;
            }
        }
        free(needed_off);
    }

    debug_file = bss_off;
    debug_info_file = debug_file;
    debug_abbrev_file = debug_info_file + g_debug_info_total;
    debug_str_file = debug_abbrev_file + g_debug_abbrev_total;
    debug_line_file = debug_str_file + g_debug_str_total;
    symtab_off = align_up(debug_line_file + g_debug_line_total, 8);
    strtab_off = symtab_off + symtab.len;
    shstr_off = strtab_off + strtab.len;
    shoff = align_up(shstr_off + shstr.len, 8);
    (void)debug_file;
    sec_symtab = 9 + (have_note ? 1 : 0) + (have_debug ? 4 : 0);
    dyn_interp = have_dynamic && !opt_shared;
    dyn_sec_count = have_dynamic ? (4 + (dyn_interp ? 1 : 0)) : 0;
    sec_dyn_base = (uint32_t)(sec_symtab + 3);
    nsec = (int)(sec_dyn_base + (uint32_t)dyn_sec_count);
    total = shoff + (uint64_t)nsec * 64;

    buf_init(&out);
    buf_reserve(&out, (size_t)total);
    memset(out.p, 0, (size_t)total);

    {
        static const uint8_t ident[16] = {
            0x7F, 'E', 'L', 'F', 2, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0
        };
        buf_put(&out, ident, 16);
        buf_w16(&out, opt_shared ? ET_DYN : ET_EXEC);
        buf_w16(&out, (uint16_t)emachine);
        buf_w32(&out, 1);
        buf_w64(&out, entry);
        buf_w64(&out, 64);          /* e_phoff */
        buf_w64(&out, shoff);       /* e_shoff */
        buf_w32(&out, out_flags);
        buf_w16(&out, 64);
        buf_w16(&out, 56);
        buf_w16(&out, (uint16_t)nph);
        buf_w16(&out, 64);
        buf_w16(&out, (uint16_t)nsec);
        buf_w16(&out, (uint16_t)(sec_symtab + 2));
    }

    if (opt_phdr)
        wr_phdr(&out, PT_PHDR, 4, 64, base + 64, base + 64,
                (uint64_t)nph * 56, (uint64_t)nph * 56, 8);
    if (dyn_interp)
        wr_phdr(&out, PT_INTERP, 4, data_file + g_dyn_area_off + g_dyn_interp_off,
                g_dyn_interp_vaddr, g_dyn_interp_vaddr,
                g_dyn_interp_size, g_dyn_interp_size, 1);
    wr_phdr(&out, PT_LOAD, 5, 0, base, base, text_end_off,
            text_end_off, 0x1000);
    if (have_rodata)
        wr_phdr(&out, PT_LOAD, 4, rodata_file, g_rodata_vaddr, g_rodata_vaddr,
                g_rodata_total, g_rodata_total, 0x1000);
    wr_phdr(&out, PT_LOAD, 6, data_file, g_data_vaddr, g_data_vaddr,
            g_data_total, (g_bss_vaddr + g_bss_total) - g_data_vaddr, 0x1000);
    if (have_dynamic)
        wr_phdr(&out, PT_DYNAMIC, 6, data_file + g_dyn_area_off + g_dyn_dynamic_off,
                g_dyn_dynamic_vaddr, g_dyn_dynamic_vaddr,
                g_dyn_dynamic_size, g_dyn_dynamic_size, 8);
    if (have_note)
        wr_phdr(&out, PT_NOTE, 4, note_off, note_vaddr, note_vaddr,
                note.len, note.len, 4);
    if (have_stack)
        wr_phdr(&out, PT_GNU_STACK, gnu_stack == 2 ? 7u : 6u,
                0, 0, 0, 0, 0, 0x10);

    buf_zero(&out, (size_t)(text_file - out.len));
    buf_put(&out, text_buf, (size_t)g_text_total);
    if (have_note) {
        buf_zero(&out, (size_t)(note_off - out.len));
        buf_put(&out, note.p, note.len);
    }
    if (have_rodata) {
        buf_zero(&out, (size_t)(rodata_file - out.len));
        buf_put(&out, rodata_buf, (size_t)g_rodata_total);
    }
    buf_zero(&out, (size_t)(data_file - out.len));
    buf_put(&out, data_buf, (size_t)g_data_total);
    if (have_debug) {
        buf_zero(&out, (size_t)(debug_info_file - out.len));
        buf_put(&out, debug_info_buf, (size_t)g_debug_info_total);
        buf_put(&out, debug_abbrev_buf, (size_t)g_debug_abbrev_total);
        buf_put(&out, debug_str_buf, (size_t)g_debug_str_total);
        buf_put(&out, debug_line_buf, (size_t)g_debug_line_total);
    }
    buf_zero(&out, (size_t)(symtab_off - out.len));
    buf_put(&out, symtab.p, symtab.len);
    buf_put(&out, strtab.p, strtab.len);
    buf_put(&out, shstr.p, shstr.len);
    buf_zero(&out, (size_t)(shoff - out.len));

    wr_shdr(&out, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    wr_shdr(&out, n_text, SHT_PROGBITS, 0x6, g_text_vaddr, text_file,
            g_text_size, 0, 0, 2, 0);
    wr_shdr(&out, n_init, SHT_PROGBITS, 0x6, g_text_vaddr + g_init_off,
            text_file + g_init_off, g_init_total, 0, 0, 4, 0);
    wr_shdr(&out, n_fini, SHT_PROGBITS, 0x6, g_text_vaddr + g_fini_off,
            text_file + g_fini_off, g_fini_total, 0, 0, 4, 0);
    wr_shdr(&out, n_init_array, SHT_INIT_ARRAY, 0x3,
            g_data_vaddr + g_init_array_off,
            data_file + g_init_array_off, g_init_array_total, 0, 0, 8, 8);
    wr_shdr(&out, n_fini_array, SHT_FINI_ARRAY, 0x3,
            g_data_vaddr + g_fini_array_off,
            data_file + g_fini_array_off, g_fini_array_total, 0, 0, 8, 8);
    wr_shdr(&out, n_data, SHT_PROGBITS, 0x3, g_data_vaddr + g_data_off,
            data_file + g_data_off, g_data_size, 0, 0, 8, 0);
    wr_shdr(&out, n_bss, SHT_NOBITS, 0x3, g_bss_vaddr, bss_off,
            g_bss_total, 0, 0, 8, 0);
    wr_shdr(&out, n_rodata, SHT_PROGBITS, 0x2, g_rodata_vaddr,
            have_rodata ? rodata_file : bss_off, g_rodata_total, 0, 0, 8, 0);
    if (have_note)
        wr_shdr(&out, n_note, SHT_NOTE, SHF_ALLOC, note_vaddr, note_off,
                note.len, 0, 0, 4, 0);
    if (have_debug) {
        wr_shdr(&out, n_debug_info, SHT_PROGBITS, 0, 0, debug_info_file,
                g_debug_info_total, 0, 0, 1, 0);
        wr_shdr(&out, n_debug_abbrev, SHT_PROGBITS, 0, 0, debug_abbrev_file,
                g_debug_abbrev_total, 0, 0, 1, 0);
        wr_shdr(&out, n_debug_str, SHT_PROGBITS, 0, 0, debug_str_file,
                g_debug_str_total, 0, 0, 1, 0);
        wr_shdr(&out, n_debug_line, SHT_PROGBITS, 0, 0, debug_line_file,
                g_debug_line_total, 0, 0, 1, 0);
    }
    wr_shdr(&out, n_symtab, SHT_SYMTAB, 0, 0, symtab_off, symtab.len,
            (uint32_t)(sec_symtab + 1), 9, 8, 24);
    wr_shdr(&out, n_strtab, SHT_STRTAB, 0, 0, strtab_off, strtab.len, 0, 0, 1, 0);
    wr_shdr(&out, n_shstrtab, SHT_STRTAB, 0, 0, shstr_off, shstr.len, 0, 0, 1, 0);
    if (have_dynamic) {
        uint32_t si = sec_dyn_base;
        uint32_t si_dynstr;
        if (dyn_interp) {
            wr_shdr(&out, n_interp, SHT_PROGBITS, 0x2,
                    g_dyn_interp_vaddr,
                    data_file + g_dyn_area_off + g_dyn_interp_off,
                    g_dyn_interp_size, 0, 0, 1, 0);
            si++;
        }
        si_dynstr = si;
        wr_shdr(&out, n_dynstr, SHT_STRTAB, 0x2,
                g_dyn_area_vaddr + g_dyn_dynstr_off,
                data_file + g_dyn_area_off + g_dyn_dynstr_off,
                g_dyn_dynstr_size, 0, 0, 1, 0);
        wr_shdr(&out, n_dynsym, SHT_DYNSYM, 0x2,
                g_dyn_area_vaddr + g_dyn_dynsym_off,
                data_file + g_dyn_area_off + g_dyn_dynsym_off,
                g_dyn_dynsym_size, si_dynstr, 1, 8, 24);
        wr_shdr(&out, n_hash, SHT_HASH, 0x2,
                g_dyn_area_vaddr + g_dyn_hash_off,
                data_file + g_dyn_area_off + g_dyn_hash_off,
                g_dyn_hash_size, si_dynstr + 1, 0, 4, 4);
        wr_shdr(&out, n_dynamic, SHT_DYNAMIC, 0x3,
                g_dyn_dynamic_vaddr,
                data_file + g_dyn_area_off + g_dyn_dynamic_off,
                g_dyn_dynamic_size, si_dynstr, 0, 8, 16);
    }

    {
        FILE *f = fopen(outpath, "wb");
        if (f == NULL) {
            perror(outpath);
            return 1;
        }
        /* ---------------- 阶段 7：写输出文件 ---------------- */
        if (fwrite(out.p, 1, out.len, f) != out.len) {
            perror(outpath);
            fclose(f);
            return 1;
        }
        fclose(f);
    }

    return 0;
}
