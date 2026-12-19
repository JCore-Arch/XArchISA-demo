/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_readelf.c — xarch ELF64 / DWARF 查看器（C17）
 *
 * 面向 ELF64 小端（xarch 或 RISC-V）：
 *   -h 头；-l 程序头；-S 节头；-s 符号；-r 重定位；-d 动态；
 *   -n 注释；-x SECTION 十六进制转储；-a 全部；-W 宽输出；
 *   -w / --debug-dump=info|abbrev|line|str 打印 DWARF v5。
 *
 * 安全：所有 ELF 解析先经 xarch_elfcheck.h 校验；节表/程序头/符号/
 * 重定位/动态表使用对齐副本，避免未对齐访问与越界读。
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

#ifndef PT_GNU_EH_FRAME
#define PT_GNU_EH_FRAME 0x6474E550u
#endif
#ifndef PT_GNU_STACK
#define PT_GNU_STACK 0x6474E551u
#endif
#ifndef PT_GNU_RELRO
#define PT_GNU_RELRO 0x6474E552u
#endif
#ifndef PT_GNU_PROPERTY
#define PT_GNU_PROPERTY 0x6474E553u
#endif

#define NT_XARCH_ABI 1u

#ifndef NT_GNU_BUILD_ID
#define NT_GNU_BUILD_ID 3u
#endif

static _Noreturn void die(const char *msg)
{
    fprintf(stderr, "xarch-readelf: %s\n", msg);
    exit(1);
}

/* 返回对齐的节头表副本；错误由 die 处理。 */
static Elf64_Shdr *rd_shdrs(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *sh = xarch_elf_shdr_table(file, eh);
    if (sh == NULL && eh->e_shnum != 0)
        die("missing section table");
    return sh;
}

/* 返回对齐的程序头表副本；e_phnum==0 时返回 NULL。 */
static Elf64_Phdr *rd_phdrs(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Phdr *ph = xarch_elf_phdr_table(file, eh);
    if (ph == NULL && eh->e_phnum != 0)
        die("missing program header table");
    return ph;
}

/* 返回对齐的节数据副本；SHT_NOBITS 或空节返回 NULL。 */
static void *rd_sec(uint8_t *file, Elf64_Shdr *sh)
{
    void *p = xarch_elf_sec_copy(file, sh);
    if (p == NULL && sh->sh_size != 0)
        die("out of memory");
    return p;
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

/* ---------------- 名称表 ----------------
 * 把 ELF 枚举/常量翻译为可读字符串；未知值返回 "UNKNOWN" 或保留原值。
 * 这些函数只读常量表，无状态。
 */
static const char *machine_name(uint16_t m)
{
    if (m == EM_XARCH)
        return "xarch";
    if (m == EM_RISCV)
        return "RISC-V";
    return "unknown";
}

static const char *etype_name(uint16_t t)
{
    switch (t) {
    case ET_NONE: return "NONE (None)";
    case ET_REL: return "REL (Relocatable file)";
    case ET_EXEC: return "EXEC (Executable file)";
    case ET_DYN: return "DYN (Shared object file)";
    case ET_CORE: return "CORE (Core file)";
    default: return "unknown";
    }
}

static const char *shtype_name(uint32_t t)
{
    switch (t) {
    case SHT_NULL: return "NULL";
    case SHT_PROGBITS: return "PROGBITS";
    case SHT_SYMTAB: return "SYMTAB";
    case SHT_STRTAB: return "STRTAB";
    case SHT_RELA: return "RELA";
    case SHT_HASH: return "HASH";
    case SHT_DYNAMIC: return "DYNAMIC";
    case SHT_NOTE: return "NOTE";
    case SHT_NOBITS: return "NOBITS";
    case SHT_REL: return "REL";
    case SHT_DYNSYM: return "DYNSYM";
    case SHT_INIT_ARRAY: return "INIT_ARRAY";
    case SHT_FINI_ARRAY: return "FINI_ARRAY";
    case SHT_PREINIT_ARRAY: return "PREINIT_ARRAY";
    case SHT_GROUP: return "GROUP";
    case SHT_SYMTAB_SHNDX: return "SYMTAB SECTION INDICES";
    default: return "unknown";
    }
}

static const char *phtype_name(uint32_t t)
{
    switch (t) {
    case PT_NULL: return "NULL";
    case PT_LOAD: return "LOAD";
    case PT_DYNAMIC: return "DYNAMIC";
    case PT_INTERP: return "INTERP";
    case PT_NOTE: return "NOTE";
    case PT_SHLIB: return "SHLIB";
    case PT_PHDR: return "PHDR";
    case PT_TLS: return "TLS";
    case PT_GNU_EH_FRAME: return "GNU_EH_FRAME";
    case PT_GNU_STACK: return "GNU_STACK";
    case PT_GNU_RELRO: return "GNU_RELRO";
    case PT_GNU_PROPERTY: return "GNU_PROPERTY";
    default: return "unknown";
    }
}

static const char *symtype_name(int t)
{
    switch (t) {
    case STT_NOTYPE: return "NOTYPE";
    case STT_OBJECT: return "OBJECT";
    case STT_FUNC: return "FUNC";
    case STT_SECTION: return "SECTION";
    case STT_FILE: return "FILE";
    case STT_COMMON: return "COMMON";
    case STT_TLS: return "TLS";
    default: return "unknown";
    }
}

static const char *symbind_name(int b)
{
    switch (b) {
    case STB_LOCAL: return "LOCAL";
    case STB_GLOBAL: return "GLOBAL";
    case STB_WEAK: return "WEAK";
    default: return "unknown";
    }
}

static const char *reloc_name(uint16_t m, uint32_t t)
{
    if (m == EM_XARCH) {
        switch (t) {
        case 0: return "R_XARCH_NONE";
        case 1: return "R_XARCH_32";
        case 2: return "R_XARCH_64";
        case 3: return "R_XARCH_RELATIVE";
        case 4: return "R_XARCH_COPY";
        case 5: return "R_XARCH_JUMP_SLOT";
        case 6: return "R_XARCH_GLOB_DAT";
        case 16: return "R_XARCH_BRANCH";
        case 17: return "R_XARCH_JAL";
        case 18: return "R_XARCH_CALL";
        case 19: return "R_XARCH_CALL_PLT";
        case 23: return "R_XARCH_PCREL_HI20";
        case 24: return "R_XARCH_PCREL_LO12_I";
        case 25: return "R_XARCH_PCREL_LO12_S";
        case 26: return "R_XARCH_HI20";
        case 27: return "R_XARCH_LO12_I";
        case 28: return "R_XARCH_LO12_S";
        case 43: return "R_XARCH_ALIGN";
        case 51: return "R_XARCH_RELAX";
        default: return NULL;
        }
    }
    if (m == EM_RISCV) {
        switch (t) {
        case 16: return "R_RISCV_BRANCH";
        case 17: return "R_RISCV_JAL";
        case 18: return "R_RISCV_CALL";
        case 23: return "R_RISCV_PCREL_HI20";
        case 24: return "R_RISCV_PCREL_LO12_I";
        case 26: return "R_RISCV_HI20";
        case 27: return "R_RISCV_LO12_I";
        default: return NULL;
        }
    }
    return NULL;
}

/* -h：打印 ELF 头字段（魔数、类/字节序、类型、机器、入口、表偏移/数量）。 */
static void print_ehdr(Elf64_Ehdr *eh)
{
    int i;
    printf("ELF Header:\n");
    printf("  Magic:   ");
    for (i = 0; i < EI_NIDENT; i++)
        printf(" %02x", eh->e_ident[i]);
    printf("\n");
    printf("  Class:                             %s\n",
           eh->e_ident[EI_CLASS] == ELFCLASS64 ? "ELF64" : "ELF32");
    printf("  Data:                              %s\n",
           eh->e_ident[EI_DATA] == ELFDATA2LSB ?
           "2's complement, little endian" : "unknown");
    printf("  Type:                              %s\n", etype_name(eh->e_type));
    printf("  Machine:                           %s\n", machine_name(eh->e_machine));
    printf("  Version:                           0x%x\n", eh->e_version);
    printf("  Entry point address:               0x%llx\n",
           (unsigned long long)eh->e_entry);
    printf("  Start of program headers:          %llu (bytes into file)\n",
           (unsigned long long)eh->e_phoff);
    printf("  Start of section headers:          %llu (bytes into file)\n",
           (unsigned long long)eh->e_shoff);
    printf("  Flags:                             0x%x\n", eh->e_flags);
    printf("  Size of this header:               %u (bytes)\n", eh->e_ehsize);
    printf("  Size of program headers:           %u (bytes)\n", eh->e_phentsize);
    printf("  Number of program headers:         %u\n", eh->e_phnum);
    printf("  Size of section headers:           %u (bytes)\n", eh->e_shentsize);
    printf("  Number of section headers:         %u\n", eh->e_shnum);
    printf("  Section header string table index: %u\n", eh->e_shstrndx);
}

/* -l：打印程序头（类型、偏移、虚拟地址、文件/内存大小、标志、对齐）。 */
static void print_phdrs(Elf64_Ehdr *eh, uint8_t *file)
{
    uint32_t i;
    Elf64_Phdr *phdrs = rd_phdrs(eh, file);
    printf("\nElf file type is %s\n", etype_name(eh->e_type));
    printf("Entry point 0x%llx\n", (unsigned long long)eh->e_entry);
    printf("There are %u program headers, starting at offset %llu\n\n",
           eh->e_phnum, (unsigned long long)eh->e_phoff);
    printf("Program Headers:\n");
    printf("  %-14s %-18s %-18s\n", "Type", "Offset", "VirtAddr");
    printf("  %-14s %-18s %-18s %-6s %s\n", "", "FileSiz", "MemSiz", "Flags", "Align");
    for (i = 0; i < eh->e_phnum; i++) {
        Elf64_Phdr *ph = &phdrs[i];
        char flags[4];
        flags[0] = (ph->p_flags & PF_R) ? 'R' : ' ';
        flags[1] = (ph->p_flags & PF_W) ? 'W' : ' ';
        flags[2] = (ph->p_flags & PF_X) ? 'E' : ' ';
        flags[3] = '\0';
        printf("  %-14s 0x%016llx 0x%016llx\n", phtype_name(ph->p_type),
               (unsigned long long)ph->p_offset,
               (unsigned long long)ph->p_vaddr);
        printf("  %-14s 0x%016llx 0x%016llx %-6s 0x%llx\n", "",
               (unsigned long long)ph->p_filesz,
               (unsigned long long)ph->p_memsz,
               flags, (unsigned long long)ph->p_align);
    }
}

/* -S：打印节头（名字、类型、地址、偏移、大小、链接、对齐、条目大小）。 */
static void print_shdrs(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *sh = rd_shdrs(eh, file);
    const char *shstr = (sh != NULL && eh->e_shnum != 0) ? (const char *)(file + sh[eh->e_shstrndx].sh_offset) : "";
    uint32_t i;
    printf("\nThere are %u section headers, starting at offset 0x%llx:\n\n",
           eh->e_shnum, (unsigned long long)eh->e_shoff);
    printf("Section Headers:\n");
    printf("  [Nr] %-18s %-12s %-18s %-10s\n", "Name", "Type", "Address", "Offset");
    printf("       %-18s %-12s %-8s %-6s %s\n", "Size", "EntSize", "Flags", "Link", "Info Align");
    for (i = 0; i < eh->e_shnum; i++) {
        char flags[8];
        int f = 0;
        if (sh[i].sh_flags & SHF_WRITE) flags[f++] = 'W';
        if (sh[i].sh_flags & SHF_ALLOC) flags[f++] = 'A';
        if (sh[i].sh_flags & SHF_EXECINSTR) flags[f++] = 'X';
        if (sh[i].sh_flags & SHF_MERGE) flags[f++] = 'M';
        if (sh[i].sh_flags & SHF_STRINGS) flags[f++] = 'S';
        if (sh[i].sh_flags & SHF_INFO_LINK) flags[f++] = 'I';
        flags[f] = '\0';
        printf("  [%2u] %-18s %-12s 0x%016llx 0x%08llx\n",
               i, shstr + sh[i].sh_name, shtype_name(sh[i].sh_type),
               (unsigned long long)sh[i].sh_addr,
               (unsigned long long)sh[i].sh_offset);
        printf("       %-18llu %-12llu %-8s %-6u %u %llu\n",
               (unsigned long long)sh[i].sh_size,
               (unsigned long long)sh[i].sh_entsize,
               flags, sh[i].sh_link, sh[i].sh_info,
               (unsigned long long)sh[i].sh_addralign);
    }
}

static const char *ndx_name(uint16_t ndx, char *buf, size_t n)
{
    if (ndx == SHN_UNDEF) return "UND";
    if (ndx == SHN_ABS) return "ABS";
    if (ndx == SHN_COMMON) return "COM";
    snprintf(buf, n, "%u", ndx);
    return buf;
}

/* -s：打印 .symtab（或 -W 时的宽格式）：值、大小、类型、绑定、可见性、节索引、名字。 */
static void print_syms(Elf64_Ehdr *eh, uint8_t *file, int wide)
{
    Elf64_Shdr *sh = rd_shdrs(eh, file);
    uint32_t i;
    for (i = 0; i < eh->e_shnum; i++) {
        Elf64_Sym *syms;
        const char *str;
        size_t n;
        size_t j;
        if (sh[i].sh_type != SHT_SYMTAB && sh[i].sh_type != SHT_DYNSYM)
            continue;
        syms = (Elf64_Sym *)rd_sec(file, &sh[i]);
        n = (size_t)(sh[i].sh_size / sizeof(Elf64_Sym));
        str = (const char *)(file + sh[sh[i].sh_link].sh_offset);
        printf("\nSymbol table '%s' contains %zu entries:\n",
               (const char *)(file + sh[eh->e_shstrndx].sh_offset + sh[i].sh_name), n);
        if (wide)
            printf("   Num: Value            Size Type    Bind   Vis      Ndx Name\n");
        else
            printf("   Num:    Value          Size Type    Bind   Vis      Ndx Name\n");
        for (j = 0; j < n; j++) {
            char nb[32];
            const char *name = str + syms[j].st_name;
            printf("%6zu: %016llx %5llu %-7s %-6s %-8s %3s %s\n",
                   j,
                   (unsigned long long)syms[j].st_value,
                   (unsigned long long)syms[j].st_size,
                   symtype_name(ELF64_ST_TYPE(syms[j].st_info)),
                   symbind_name(ELF64_ST_BIND(syms[j].st_info)),
                   "DEFAULT",
                   ndx_name(syms[j].st_shndx, nb, sizeof(nb)),
                   name);
        }
    }
}

/* -r：打印所有 SHT_RELA 节：偏移、类型、符号+addend。 */
static void print_relocs(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *sh = rd_shdrs(eh, file);
    const char *shstr = (const char *)(file + sh[eh->e_shstrndx].sh_offset);
    uint32_t i;
    for (i = 0; i < eh->e_shnum; i++) {
        Elf64_Rela *rel;
        Elf64_Sym *syms;
        const char *str;
        size_t n;
        size_t j;
        if (sh[i].sh_type != SHT_RELA)
            continue;
        rel = (Elf64_Rela *)rd_sec(file, &sh[i]);
        n = (size_t)(sh[i].sh_size / sizeof(Elf64_Rela));
        syms = (Elf64_Sym *)rd_sec(file, &sh[sh[i].sh_link]);
        str = (const char *)(file + sh[sh[sh[i].sh_link].sh_link].sh_offset);
        printf("\nRelocation section '%s' at offset 0x%llx contains %zu entries:\n",
               shstr + sh[i].sh_name, (unsigned long long)sh[i].sh_offset, n);
        printf("  %-16s %-16s %-22s %s\n",
               "Offset", "Info", "Type", "Sym. Value  Sym. Name + Addend");
        for (j = 0; j < n; j++) {
            uint32_t type = (uint32_t)ELF64_R_TYPE(rel[j].r_info);
            uint32_t si = (uint32_t)ELF64_R_SYM(rel[j].r_info);
            const char *rn = reloc_name(eh->e_machine, type);
            char rbuf[64];
            if (rn == NULL) {
                snprintf(rbuf, sizeof(rbuf), "unknown: %u", type);
                rn = rbuf;
            }
            printf("  %016llx %016llx %-22s %016llx %s + %lld\n",
                   (unsigned long long)rel[j].r_offset,
                   (unsigned long long)rel[j].r_info,
                   rn,
                   (unsigned long long)syms[si].st_value,
                   str + syms[si].st_name,
                   (long long)rel[j].r_addend);
        }
    }
}

/* ---------------- DWARF 基础读取 ----------------
 * 小端定长读取 + ULEB128/SLEB128；所有函数都带 end 边界，越界即停止。
 * 这些 helper 被 abbrev/info/line 三个 dump 函数共用。
 */
static uint32_t rd32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd16le(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint64_t rd64le(const uint8_t *p)
{
    uint64_t lo = rd32le(p);
    uint64_t hi = rd32le(p + 4);
    return lo | (hi << 32);
}

static uint64_t rd_uleb(const uint8_t **pp, const uint8_t *end)
{
    const uint8_t *p = *pp;
    uint64_t v = 0;
    int shift = 0;
    while (p < end && shift < 64) {
        uint8_t b = *p++;
        v |= (uint64_t)(b & 0x7f) << shift;
        if ((b & 0x80) == 0)
            break;
        shift += 7;
    }
    *pp = p;
    return v;
}

static int64_t rd_sleb(const uint8_t **pp, const uint8_t *end)
{
    const uint8_t *p = *pp;
    int64_t v = 0;
    int shift = 0;
    uint8_t b = 0;
    while (p < end && shift < 64) {
        b = *p++;
        v |= (int64_t)(b & 0x7f) << shift;
        shift += 7;
        if ((b & 0x80) == 0)
            break;
    }
    if (shift < 64 && (b & 0x40))
        v |= -((int64_t)1 << shift);
    *pp = p;
    return v;
}

static Elf64_Shdr *find_section(Elf64_Ehdr *eh, uint8_t *file, const char *name)
{
    Elf64_Shdr *sh = rd_shdrs(eh, file);
    const char *shstr = (const char *)(file + sh[eh->e_shstrndx].sh_offset);
    uint32_t i;
    for (i = 0; i < eh->e_shnum; i++) {
        if (strcmp(shstr + sh[i].sh_name, name) == 0)
            return &sh[i];
    }
    return NULL;
}

static const char *dwarf_tag_name(uint64_t tag)
{
    switch (tag) {
    case 0x11: return "DW_TAG_compile_unit";
    case 0x2e: return "DW_TAG_subprogram";
    case 0x05: return "DW_TAG_formal_parameter";
    case 0x34: return "DW_TAG_variable";
    case 0x24: return "DW_TAG_base_type";
    case 0x01: return "DW_TAG_array_type";
    case 0x0f: return "DW_TAG_pointer_type";
    case 0x13: return "DW_TAG_structure_type";
    case 0x17: return "DW_TAG_union_type";
    case 0x21: return "DW_TAG_subrange_type";
    case 0x0d: return "DW_TAG_member";
    case 0x15: return "DW_TAG_subroutine_type";
    case 0x3b: return "DW_TAG_unspecified_type";
    case 0x16: return "DW_TAG_typedef";
    default: return "DW_TAG_unknown";
    }
}

static const char *dwarf_attr_name(uint64_t attr)
{
    switch (attr) {
    case 0x03: return "DW_AT_name";
    case 0x11: return "DW_AT_low_pc";
    case 0x12: return "DW_AT_high_pc";
    case 0x13: return "DW_AT_language";
    case 0x25: return "DW_AT_producer";
    case 0x1b: return "DW_AT_comp_dir";
    case 0x27: return "DW_AT_prototyped";
    case 0x10: return "DW_AT_stmt_list";
    case 0x3a: return "DW_AT_decl_file";
    case 0x3b: return "DW_AT_decl_line";
    case 0x49: return "DW_AT_type";
    case 0x02: return "DW_AT_location";
    case 0x3e: return "DW_AT_encoding";
    case 0x0b: return "DW_AT_byte_size";
    case 0x3f: return "DW_AT_external";
    case 0x40: return "DW_AT_frame_base";
    case 0x37: return "DW_AT_count";
    case 0x38: return "DW_AT_data_member_location";
    default: return "DW_AT_unknown";
    }
}

#define MAX_ABBREV 128
#define MAX_ABBREV_ATTR 32
typedef struct {
    uint64_t code, tag;
    int children;
    int nattrs;
    uint64_t aname[MAX_ABBREV_ATTR], aform[MAX_ABBREV_ATTR];
} Abbrev;

static int parse_abbrev_table(const uint8_t *p, const uint8_t *end, Abbrev *out)
{
    int n = 0;
    while (p < end) {
        uint64_t code = rd_uleb(&p, end);
        uint64_t tag;
        int children;
        if (code == 0)
            break;
        tag = rd_uleb(&p, end);
        if (p >= end)
            break;
        children = *p++;
        if (n < MAX_ABBREV) {
            Abbrev *a = &out[n++];
            memset(a, 0, sizeof(*a));
            a->code = code;
            a->tag = tag;
            a->children = children != 0;
            for (;;) {
                uint64_t an = rd_uleb(&p, end);
                uint64_t af = rd_uleb(&p, end);
                if (an == 0 && af == 0)
                    break;
                if (a->nattrs < MAX_ABBREV_ATTR) {
                    a->aname[a->nattrs] = an;
                    a->aform[a->nattrs] = af;
                    a->nattrs++;
                }
            }
        } else {
            for (;;) {
                uint64_t an = rd_uleb(&p, end);
                uint64_t af = rd_uleb(&p, end);
                if (an == 0 && af == 0)
                    break;
            }
        }
    }
    return n;
}

static Abbrev *find_abbrev(Abbrev *tab, int n, uint64_t code)
{
    int i;
    for (i = 0; i < n; i++)
        if (tab[i].code == code)
            return &tab[i];
    return NULL;
}

/* --debug-dump=abbrev：解析并打印 .debug_abbrev 的 abbrev 表。
 * 每个 code 对应一组 (tag, children, [attr, form, implicit_const]...)。 */
static void dump_debug_abbrev(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *s = find_section(eh, file, ".debug_abbrev");
    Abbrev tab[MAX_ABBREV];
    int n, i, j;
    if (s == NULL) {
        printf("\nNo .debug_abbrev section.\n");
        return;
    }
    n = parse_abbrev_table(file + s->sh_offset,
                           file + s->sh_offset + s->sh_size, tab);
    printf("\nContents of the .debug_abbrev section:\n\n");
    printf("  Number  TAG             Children  Attributes\n");
    for (i = 0; i < n; i++) {
        printf("  %-7llu %-15s %-9s", (unsigned long long)tab[i].code,
               dwarf_tag_name(tab[i].tag), tab[i].children ? "yes" : "no");
        for (j = 0; j < tab[i].nattrs; j++)
            printf(" %s/%s", dwarf_attr_name(tab[i].aname[j]),
                   tab[i].aform[j] == 0x0e ? "strp" :
                   tab[i].aform[j] == 0x01 ? "addr" :
                   tab[i].aform[j] == 0x0b ? "data1" :
                   tab[i].aform[j] == 0x05 ? "data2" :
                   tab[i].aform[j] == 0x06 ? "data4" :
                   tab[i].aform[j] == 0x07 ? "data8" : "other");
        printf("\n");
    }
}

/* --debug-dump=str：按 NUL 分隔打印 .debug_str 中的字符串。 */
static void dump_debug_str(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *s = find_section(eh, file, ".debug_str");
    size_t off = 0;
    if (s == NULL) {
        printf("\nNo .debug_str section.\n");
        return;
    }
    printf("\nContents of the .debug_str section:\n\n");
    while (off < s->sh_size) {
        const char *str = (const char *)(file + s->sh_offset + off);
        size_t len = strlen(str);
        printf("  0x%08llx %s\n", (unsigned long long)off, str);
        off += len + 1;
    }
}

/* --debug-dump=info：遍历 .debug_info 的编译单元与 DIE 树。
 * 依赖 .debug_abbrev 的 abbrev 表；DW_FORM_strp 从 .debug_str 取值。
 * 只覆盖本项目 xarch-cc1 生成的 DIE/form 形态。 */
static void dump_debug_info(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *si = find_section(eh, file, ".debug_info");
    Elf64_Shdr *sa = find_section(eh, file, ".debug_abbrev");
    Elf64_Shdr *ss = find_section(eh, file, ".debug_str");
    const uint8_t *p, *end;
    Abbrev tab[MAX_ABBREV];
    int ntab;
    if (si == NULL) {
        printf("\nNo .debug_info section.\n");
        return;
    }
    if (sa == NULL) {
        printf("\nMissing .debug_abbrev section.\n");
        return;
    }
    ntab = parse_abbrev_table(file + sa->sh_offset,
                              file + sa->sh_offset + sa->sh_size, tab);
    p = file + si->sh_offset;
    end = p + si->sh_size;
    printf("\nContents of the .debug_info section:\n");
    while (p + 4 <= end) {
        const uint8_t *unit_start = p;
        uint32_t len = rd32le(p);
        const uint8_t *unit_end;
        const uint8_t *die_start;
        uint16_t version;
        uint32_t aboff;
        int addr_size;
        int unit_type = -1;
        int depth = 0;
        if (len == 0xffffffffu)
            break;
        unit_end = p + 4 + len;
        if (unit_end > end || unit_end < p + 11)
            break;
        version = rd16le(p + 4);
        if (version >= 5) {
            unit_type = p[6];
            addr_size = p[7];
            aboff = rd32le(p + 8);
            die_start = p + 12;
        } else {
            aboff = rd32le(p + 6);
            addr_size = p[10];
            die_start = p + 11;
        }
        if (die_start > unit_end)
            break;
        printf("\n  Compilation Unit @ offset 0x%llx:\n",
               (unsigned long long)(unit_start - (file + si->sh_offset)));
        printf("   Length:        0x%x\n", len);
        printf("   Version:       %u\n", version);
        if (version >= 5)
            printf("   Unit Type:     %s (%d)\n",
                   unit_type == 1 ? "DW_UT_compile" : "other", unit_type);
        printf("   Abbrev Offset: %u\n", aboff);
        printf("   Pointer Size:  %d\n", addr_size);
        p = die_start;
        while (p < unit_end) {
            const uint8_t *die_start = p;
            uint64_t code = rd_uleb(&p, unit_end);
            Abbrev *a;
            int i;
            if (code == 0) {
                if (depth > 0)
                    depth--;
                continue;
            }
            a = find_abbrev(tab, ntab, code);
            printf(" <%d><%llx>: Abbrev Number: %llu",
                   depth, (unsigned long long)(die_start - (file + si->sh_offset)),
                   (unsigned long long)code);
            if (a == NULL) {
                printf(" (unknown)\n");
                break;
            }
            printf(" (%s)\n", dwarf_tag_name(a->tag));
            for (i = 0; i < a->nattrs; i++) {
                uint64_t an = a->aname[i], af = a->aform[i];
                printf("    <%llx>   %-18s: ",
                       (unsigned long long)(p - (file + si->sh_offset)),
                       dwarf_attr_name(an));
                if (af == 0x0e) {
                    uint32_t so = rd32le(p);
                    const char *str = "(bad)";
                    p += 4;
                    if (ss != NULL && so < ss->sh_size)
                        str = (const char *)(file + ss->sh_offset + so);
                    printf("(indirect string, offset: 0x%x): %s\n", so, str);
                } else if (af == 0x01) {
                    uint64_t v = 0;
                    int k;
                    for (k = 0; k < addr_size && p < unit_end; k++)
                        v |= (uint64_t)(*p++) << (8 * k);
                    printf("0x%llx\n", (unsigned long long)v);
                } else if (af == 0x0b) {
                    printf("%u\n", *p++);
                } else if (af == 0x05) {
                    printf("%u\n", rd16le(p)); p += 2;
                } else if (af == 0x06) {
                    printf("%u\n", rd32le(p)); p += 4;
                } else if (af == 0x07) {
                    printf("%llu\n", (unsigned long long)rd64le(p)); p += 8;
                } else if (af == 0x08) {
                    printf("%s\n", (const char *)p);
                    p += strlen((const char *)p) + 1;
                } else if (af == 0x0c) {
                    printf("%u\n", *p++);
                } else if (af == 0x19) {
                    printf("1\n");
                } else if (af == 0x0f) {
                    printf("%llu\n", (unsigned long long)rd_uleb(&p, unit_end));
                } else if (af == 0x18) {
                    uint64_t l = rd_uleb(&p, unit_end);
                    uint64_t k;
                    printf("%llu byte block:", (unsigned long long)l);
                    for (k = 0; k < l && p < unit_end; k++)
                        printf(" %02x", *p++);
                    printf("\n");
                } else if (af == 0x1f) {
                    printf("line_strp 0x%x\n", rd32le(p));
                    p += 4;
                } else if (af == 0x17 || af == 0x13) {
                    printf("0x%x\n", rd32le(p)); p += 4;
                } else {
                    printf("(unsupported form 0x%llx)\n",
                           (unsigned long long)af);
                    break;
                }
            }
            if (a->children)
                depth++;
        }
        p = unit_end;
    }
}

static const char *line_form_str(uint64_t form, const uint8_t **pp,
                                const uint8_t *end, const uint8_t *debug_str,
                                size_t debug_str_sz,
                                const uint8_t *line_str,
                                size_t line_str_sz)
{
    const uint8_t *p = *pp;
    const char *s = NULL;
    if (form == 0x08) {
        s = (const char *)p;
        p += strlen(s) + 1;
    } else if (form == 0x0e) {
        uint32_t off = rd32le(p);
        p += 4;
        if (debug_str != NULL && off < debug_str_sz)
            s = (const char *)(debug_str + off);
    } else if (form == 0x1f) {
        uint32_t off = rd32le(p);
        p += 4;
        if (line_str != NULL && off < line_str_sz)
            s = (const char *)(line_str + off);
    } else if (form == 0x0b) {
        p += 1;
    } else if (form == 0x05) {
        p += 2;
    } else if (form == 0x06) {
        p += 4;
    } else if (form == 0x07) {
        p += 8;
    } else if (form == 0x0f) {
        (void)rd_uleb(&p, end);
    }
    *pp = p;
    return s;
}

/* --debug-dump=line：解析 .debug_line 的 v5（兼容 v4）行号程序，
 * 执行状态机并打印 address/line/file 序列。 */
static void dump_debug_line(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *s = find_section(eh, file, ".debug_line");
    Elf64_Shdr *sd = find_section(eh, file, ".debug_str");
    Elf64_Shdr *sl = find_section(eh, file, ".debug_line_str");
    const uint8_t *p, *end;
    const char *filenames[64];
    if (s == NULL) {
        printf("\nNo .debug_line section.\n");
        return;
    }
    p = file + s->sh_offset;
    end = p + s->sh_size;
    printf("\nContents of the .debug_line section:\n");
    while (p + 10 <= end) {
        const uint8_t *unit = p;
        uint32_t len = rd32le(p);
        const uint8_t *unit_end;
        uint16_t version;
        uint32_t hlen;
        const uint8_t *hdr;
        const uint8_t *prog;
        uint64_t addr = 0;
        int64_t line = 1;
        int addr_size = 8;
        unsigned opcode_base;
        int nfiles = 0;
        int file_idx = 0;

        if (len == 0xffffffffu)
            break;
        unit_end = p + 4 + len;
        if (unit_end > end || unit_end < p + 10)
            break;
        version = rd16le(p + 4);
        if (version >= 5) {
            addr_size = p[6];
            hlen = rd32le(p + 8);
            hdr = p + 12;
        } else {
            hlen = rd32le(p + 6);
            hdr = p + 10;
        }
        prog = hdr + hlen;
        if (prog > unit_end)
            break;
        opcode_base = hdr[5];
        printf("\n  Offset: 0x%llx  Length: %u  Version: %u\n",
               (unsigned long long)(unit - (file + s->sh_offset)), len, version);
        if (version >= 5) {
            const uint8_t *q = hdr + 6 + (opcode_base - 1);
            uint64_t dir_fmt_count = rd_uleb(&q, prog);
            uint64_t i;
            uint64_t dir_count;
            uint8_t dir_forms[8];
            uint64_t file_fmt_count;
            uint8_t file_forms[8];
            uint64_t file_types[8];
            uint64_t file_count;
            if (dir_fmt_count > 8)
                dir_fmt_count = 8;
            for (i = 0; i < dir_fmt_count && q < prog; i++) {
                (void)rd_uleb(&q, prog); /* content type */
                dir_forms[i] = (uint8_t)rd_uleb(&q, prog);
            }
            dir_count = rd_uleb(&q, prog);
            for (i = 0; i < dir_count && q < prog; i++) {
                uint64_t k;
                for (k = 0; k < dir_fmt_count; k++)
                    (void)line_form_str(dir_forms[k], &q, prog,
                                        sd ? file + sd->sh_offset : NULL,
                                        sd ? sd->sh_size : 0,
                                        sl ? file + sl->sh_offset : NULL,
                                        sl ? sl->sh_size : 0);
            }
            file_fmt_count = rd_uleb(&q, prog);
            if (file_fmt_count > 8)
                file_fmt_count = 8;
            for (i = 0; i < file_fmt_count; i++) {
                file_types[i] = rd_uleb(&q, prog);
                file_forms[i] = (uint8_t)rd_uleb(&q, prog);
            }
            file_count = rd_uleb(&q, prog);
            for (i = 0; i < file_count && q < prog; i++) {
                uint64_t k;
                const char *fn = NULL;
                for (k = 0; k < file_fmt_count; k++) {
                    const char *v = line_form_str(file_forms[k], &q, prog,
                                                  sd ? file + sd->sh_offset : NULL,
                                                  sd ? sd->sh_size : 0,
                                                  sl ? file + sl->sh_offset : NULL,
                                                  sl ? sl->sh_size : 0);
                    if (file_types[k] == 1 && v != NULL)
                        fn = v;
                }
                if (nfiles < 64)
                    filenames[nfiles++] = fn ? fn : "?";
            }
            file_idx = nfiles > 1 ? 1 : 0;
        } else {
            const uint8_t *q = hdr + 6 + (opcode_base - 1);
            while (q < prog && *q)
                q += strlen((const char *)q) + 1;
            if (q < prog)
                q++;
            while (q < prog && *q) {
                if (nfiles < 64)
                    filenames[nfiles++] = (const char *)q;
                q += strlen((const char *)q) + 1;
                if (q < prog) q++;
                if (q < prog) q++;
                if (q < prog) q++;
            }
            file_idx = 0;
        }
        printf("  Addr               Line  File\n");
        p = prog;
        while (p < unit_end) {
            uint8_t op = *p++;
            if (op == 0) {
                uint64_t l = rd_uleb(&p, unit_end);
                const uint8_t *next = p + l;
                uint8_t sub = p < next ? *p++ : 0;
                if (sub == 1) {
                    printf("  0x%016llx %6lld  (end_sequence)\n",
                           (unsigned long long)addr, (long long)line);
                } else if (sub == 2) {
                    int k;
                    addr = 0;
                    for (k = 0; k < addr_size && p < next; k++)
                        addr |= (uint64_t)(*p++) << (8 * k);
                }
                p = next;
            } else if (op == 1) {
                printf("  0x%016llx %6lld  %s\n",
                       (unsigned long long)addr, (long long)line,
                       nfiles > 0 ? filenames[file_idx] : "?");
            } else if (op == 2) {
                addr += rd_uleb(&p, unit_end);
            } else if (op == 3) {
                line += rd_sleb(&p, unit_end);
            } else if (op == 8) {
                uint64_t adj = rd_uleb(&p, unit_end);
                addr += (255 - opcode_base) / 14 * adj;
            } else if (op >= opcode_base) {
                int adj = (int)(op - opcode_base);
                line += -5 + adj % 14;
                addr += (uint64_t)(adj / 14);
            }
        }
        p = unit_end;
    }
}

static void dump_debug(Elf64_Ehdr *eh, uint8_t *file, const char *what,
                       int all)
{
    if (all || strcmp(what, "info") == 0)
        dump_debug_info(eh, file);
    if (all || strcmp(what, "abbrev") == 0)
        dump_debug_abbrev(eh, file);
    if (all || strcmp(what, "line") == 0 ||
        strcmp(what, "decodedline") == 0)
        dump_debug_line(eh, file);
    if (all || strcmp(what, "str") == 0)
        dump_debug_str(eh, file);
}

/* 打印一个 SHT_NOTE 节中的全部 note 记录 */
static void print_note_section(const char *sname, const uint8_t *p, size_t size)
{
    size_t off = 0;
    printf("\nDisplaying notes found in: %s\n", sname);
    printf("  %-16s %-12s %s\n", "Owner", "Data size", "Description");
    while (off + 12 <= size) {
        uint32_t namesz = rd32le(p + off);
        uint32_t descsz = rd32le(p + off + 4);
        uint32_t type = rd32le(p + off + 8);
        size_t name_off, desc_off, k;
        char owner[64];
        size_t olen;
        uint64_t n_align = ((uint64_t)namesz + 3ULL) & ~3ULL;
        uint64_t d_align = ((uint64_t)descsz + 3ULL) & ~3ULL;

        if (size - off < 12 || n_align > size - off - 12 ||
            d_align > size - off - 12 - n_align)
            break;
        off += 12;
        name_off = off;
        off += (size_t)n_align;
        desc_off = off;
        off += (size_t)d_align;

        olen = namesz ? namesz - 1u : 0u;   /* 去掉结尾 NUL */
        if (olen >= sizeof(owner))
            olen = sizeof(owner) - 1u;
        memcpy(owner, p + name_off, olen);
        owner[olen] = '\0';

        printf("  %-16s 0x%08x   ", owner, descsz);
        if (strcmp(owner, "xarch") == 0 && type == NT_XARCH_ABI) {
            printf("%.*s\n", (int)descsz, (const char *)(p + desc_off));
        } else if (strcmp(owner, "GNU") == 0 && type == NT_GNU_BUILD_ID) {
            for (k = 0; k < descsz; k++)
                printf("%02x", p[desc_off + k]);
            printf("\n");
        } else {
            printf("type 0x%x:", type);
            for (k = 0; k < descsz && k < 16; k++)
                printf(" %02x", p[desc_off + k]);
            if (descsz > 16)
                printf(" ...");
            printf("\n");
        }
    }
}

/* -n：先扫描 SHT_NOTE 节；没有 note 节时回退到 PT_NOTE 段。
 * 识别 xarch ABI note（owner="xarch"）与 GNU build-id。 */
static void print_notes(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *sh = rd_shdrs(eh, file);
    const char *shstr = (sh != NULL && eh->e_shnum != 0) ? (const char *)(file + sh[eh->e_shstrndx].sh_offset) : "";
    uint32_t i;
    int found = 0;
    for (i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type != SHT_NOTE)
            continue;
        found = 1;
        print_note_section(shstr + sh[i].sh_name,
                           file + sh[i].sh_offset, (size_t)sh[i].sh_size);
    }
    if (found)
        return;

    /* 没有 note 节时退回到 PT_NOTE 段 */
    {
        Elf64_Phdr *phdrs = rd_phdrs(eh, file);
        for (i = 0; i < eh->e_phnum; i++) {
            Elf64_Phdr *ph = &phdrs[i];
            if (ph->p_type != PT_NOTE)
                continue;
            found = 1;
            print_note_section("PT_NOTE", file + ph->p_offset,
                               (size_t)ph->p_filesz);
        }
    }
    if (!found)
        printf("\nNo notes found in this file.\n");
}

static const char *dyn_tag_name(int64_t tag)
{
    switch (tag) {
    case DT_NULL: return "NULL";
    case DT_NEEDED: return "NEEDED";
    case DT_PLTRELSZ: return "PLTRELSZ";
    case DT_PLTGOT: return "PLTGOT";
    case DT_HASH: return "HASH";
    case DT_STRTAB: return "STRTAB";
    case DT_SYMTAB: return "SYMTAB";
    case DT_RELA: return "RELA";
    case DT_RELASZ: return "RELASZ";
    case DT_RELAENT: return "RELAENT";
    case DT_STRSZ: return "STRSZ";
    case DT_SYMENT: return "SYMENT";
    case DT_INIT: return "INIT";
    case DT_FINI: return "FINI";
    case DT_SONAME: return "SONAME";
    case DT_RPATH: return "RPATH";
    case DT_SYMBOLIC: return "SYMBOLIC";
    case DT_REL: return "REL";
    case DT_RELSZ: return "RELSZ";
    case DT_RELENT: return "RELENT";
    case DT_PLTREL: return "PLTREL";
    case DT_TEXTREL: return "TEXTREL";
    case DT_JMPREL: return "JMPREL";
    case DT_BIND_NOW: return "BIND_NOW";
    case DT_INIT_ARRAY: return "INIT_ARRAY";
    case DT_FINI_ARRAY: return "FINI_ARRAY";
    case DT_INIT_ARRAYSZ: return "INIT_ARRAYSZ";
    case DT_FINI_ARRAYSZ: return "FINI_ARRAYSZ";
    case DT_RUNPATH: return "RUNPATH";
    case DT_FLAGS: return "FLAGS";
    default: return "UNKNOWN";
    }
}

/* -d：打印 SHT_DYNAMIC 的标签/值；NEEDED/SONAME/RPATH/RUNPATH 从 .dynstr 取字符串。 */
static void print_dynamic(Elf64_Ehdr *eh, uint8_t *file)
{
    Elf64_Shdr *sh = rd_shdrs(eh, file);
    uint32_t i;
    for (i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type == SHT_DYNAMIC) {
            Elf64_Dyn *d = (Elf64_Dyn *)rd_sec(file, &sh[i]);
            size_t n = (size_t)(sh[i].sh_size / sizeof(Elf64_Dyn));
            const char *dstr = (sh[i].sh_link < eh->e_shnum) ?
                (const char *)(file + sh[sh[i].sh_link].sh_offset) : NULL;
            size_t k;
            printf("\nDynamic section at offset 0x%llx contains %llu entries:\n",
                   (unsigned long long)sh[i].sh_offset,
                   (unsigned long long)n);
            for (k = 0; k < n; k++) {
                const char *nm = dyn_tag_name(d[k].d_tag);
                if ((d[k].d_tag == DT_NEEDED || d[k].d_tag == DT_SONAME ||
                     d[k].d_tag == DT_RPATH || d[k].d_tag == DT_RUNPATH) &&
                    dstr != NULL) {
                    printf("  0x%016llx (%s) [%s]\n",
                           (unsigned long long)(uint64_t)d[k].d_tag, nm,
                           dstr + d[k].d_un.d_val);
                } else {
                    printf("  0x%016llx (%s) 0x%llx\n",
                           (unsigned long long)(uint64_t)d[k].d_tag, nm,
                           (unsigned long long)d[k].d_un.d_val);
                }
                if (d[k].d_tag == DT_NULL)
                    break;
            }
            return;
        }
    }
    printf("\nThere is no dynamic section in this file.\n");
}

/* -x SECTION：按 16 字节一行输出节内容的十六进制与 ASCII。 */
static void dump_section(Elf64_Ehdr *eh, uint8_t *file, const char *name)
{
    Elf64_Shdr *sh = rd_shdrs(eh, file);
    const char *shstr = (const char *)(file + sh[eh->e_shstrndx].sh_offset);
    uint32_t i;
    for (i = 0; i < eh->e_shnum; i++) {
        if (strcmp(shstr + sh[i].sh_name, name) == 0) {
            size_t off = 0;
            printf("\nHex dump of section '%s':\n", name);
            while (off < sh[i].sh_size) {
                size_t k;
                size_t n = sh[i].sh_size - off;
                if (n > 16)
                    n = 16;
                printf("  0x%08llx ", (unsigned long long)(sh[i].sh_addr + off));
                for (k = 0; k < n; k++)
                    printf("%02x", file[sh[i].sh_offset + off + k]);
                printf("\n");
                off += n;
            }
            return;
        }
    }
    fprintf(stderr, "xarch-readelf: section '%s' not found\n", name);
}

/* 参数用法摘要。 */
static void usage(void)
{
    printf("usage: xarch-readelf [-a] [-h] [-l] [-S] [-s] [-r] [-d] [-n] "
           "[-w|--debug-dump=info|abbrev|line|str] "
           "[-x SECTION] [--log FILE] ELF\n");
}

int main(int argc, char **argv)
{
    int do_h = 0, do_l = 0, do_S = 0, do_s = 0, do_r = 0, do_d = 0, do_n = 0;
    int wide = 0;
    int dump_all_debug = 0;
    const char *dump_debug_what = NULL;
    const char *dump = NULL;
    const char *path = NULL;
    const char *logpath = NULL;
    uint8_t *file;
    size_t fsize;
    Elf64_Ehdr *eh;
    int i;

    /* ---------------- 阶段 0：解析命令行 ----------------
     * -a 打开所有常规视图；-w/--debug-dump= 走 DWARF 路径；
     * 未指定任何视图时默认 -h。 */
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-a") == 0) { do_h = do_l = do_S = do_s = do_r = do_d = do_n = 1; continue; }
        if (strcmp(a, "-h") == 0) { do_h = 1; continue; }
        if (strcmp(a, "-l") == 0) { do_l = 1; continue; }
        if (strcmp(a, "-S") == 0) { do_S = 1; continue; }
        if (strcmp(a, "-s") == 0) { do_s = 1; continue; }
        if (strcmp(a, "-r") == 0) { do_r = 1; continue; }
        if (strcmp(a, "-d") == 0) { do_d = 1; continue; }
        if (strcmp(a, "-n") == 0) { do_n = 1; continue; }
        if (strcmp(a, "-w") == 0) { dump_all_debug = 1; continue; }
        if (strncmp(a, "--debug-dump=", 13) == 0) {
            dump_debug_what = a + 13;
            continue;
        }
        if (strcmp(a, "-W") == 0) { wide = 1; continue; }
        if (strcmp(a, "-x") == 0 && i + 1 < argc) { dump = argv[++i]; continue; }
        if (strcmp(a, "--log") == 0 && i + 1 < argc) { logpath = argv[++i]; continue; }
        if (strcmp(a, "--help") == 0 || strcmp(a, "-H") == 0) { usage(); return 0; }
        if (strcmp(a, "--version") == 0 || strcmp(a, "-v") == 0) {
            printf("xarch-readelf (xarch-toolchain) %s\n", XARCH_FULL_VERSION);
            return 0;
        }
        if (a[0] == '-') {
            fprintf(stderr, "xarch-readelf: unknown option: %s\n", a);
            return 1;
        }
        path = a;
    }
    if (path == NULL) {
        usage();
        return 1;
    }

    /* ---------------- 阶段 1：读取并校验 ELF ---------------- */
    xlog_open(logpath);
    atexit(xlog_close);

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

    XLOG("readelf: file=%s machine=0x%x type=0x%x",
         path, eh->e_machine, eh->e_type);

    /* ---------------- 阶段 2：按视图输出 ---------------- */
    if (!do_h && !do_l && !do_S && !do_s && !do_r && !do_d && !do_n &&
        dump == NULL && !dump_all_debug && dump_debug_what == NULL)
        do_h = 1;

    if (do_h) print_ehdr(eh);
    if (do_l) print_phdrs(eh, file);
    if (do_S) print_shdrs(eh, file);
    if (do_s) print_syms(eh, file, wide);
    if (do_r) print_relocs(eh, file);
    if (do_d) print_dynamic(eh, file);
    if (do_n) print_notes(eh, file);
    if (dump_all_debug || dump_debug_what != NULL)
        dump_debug(eh, file, dump_debug_what ? dump_debug_what : "info",
                   dump_all_debug);
    if (dump != NULL) dump_section(eh, file, dump);

    free(file);
    return 0;
}
