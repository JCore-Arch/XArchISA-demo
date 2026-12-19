/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_elfcheck.h — 共享的 ELF 输入校验与对齐访问辅助
 *
 * 说明：直接将 ELF 原始文件缓冲区强制转换为结构体指针解引用会带来两类问题：
 *   1) 截断/损坏文件会导致越界读（ASan 可复现 heap-buffer-overflow）；
 *   2) 节表/符号表在文件中的偏移不一定满足 8 字节对齐（UBSan 报 misaligned）。
 *
 * 本头文件提供：
 *   - xarch_elf_validate()     在解析前校验 Ehdr/Phdr/Shdr 与各节范围；
 *   - xarch_elf_shdr_table()   返回对齐的节头表副本；
 *   - xarch_elf_phdr_table()   返回对齐的程序头表副本；
 *   - xarch_elf_sec_copy()     返回对齐的节数据副本；
 *   - xarch_elf_aligned_copy() 通用对齐副本（调用方负责或允许进程退出回收）。
 *
 * 这些函数均为 static，供各工具以纯头文件方式复用，不引入额外链接依赖。
 */
#ifndef XARCH_ELFCHECK_H
#define XARCH_ELFCHECK_H

#include <elf.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* 判断 [off, off+len) 是否完全落在 [0, size) 内。 */
static inline int xarch_elf_range_ok(size_t size, uint64_t off, uint64_t len)
{
    return off <= (uint64_t)size && len <= (uint64_t)size - off;
}

/* 返回一段对齐副本；n==0 时返回一个可 free 的最小分配。 */
static inline void *xarch_elf_aligned_copy(const void *src, size_t n)
{
    void *p = malloc(n ? n : 1);
    if (p == NULL)
        return NULL;
    if (n != 0)
        memcpy(p, src, n);
    return p;
}

/* 校验 ELF 头、程序头表、节头表以及各节数据范围。
 * 成功返回 NULL；失败返回静态错误字符串。 */
static inline const char *xarch_elf_validate(const uint8_t *buf, size_t size)
{
    Elf64_Ehdr eh_local;
    const Elf64_Ehdr *eh;
    uint64_t n;
    size_t i;

    if (size < sizeof(Elf64_Ehdr))
        return "not an ELF file";
    /* 用 memcpy 读取 Ehdr：buf 可能来自归档成员等非 8 字节对齐位置。 */
    memcpy(&eh_local, buf, sizeof(eh_local));
    eh = &eh_local;
    if (memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0)
        return "not an ELF file";
    if (eh->e_ident[EI_CLASS] != ELFCLASS64 ||
        eh->e_ident[EI_DATA] != ELFDATA2LSB)
        return "only ELF64 little-endian is supported";

    if (eh->e_phnum != 0) {
        if (eh->e_phentsize != sizeof(Elf64_Phdr))
            return "bad program header size";
        n = (uint64_t)eh->e_phnum * eh->e_phentsize;
        if (!xarch_elf_range_ok(size, eh->e_phoff, n))
            return "program header table is out of range";
        for (i = 0; i < eh->e_phnum; i++) {
            Elf64_Phdr ph;
            memcpy(&ph, buf + eh->e_phoff + i * sizeof(Elf64_Phdr),
                   sizeof(ph));
            if (ph.p_filesz != 0 &&
                !xarch_elf_range_ok(size, ph.p_offset, ph.p_filesz))
                return "segment data is out of range";
            if (ph.p_type == PT_LOAD && ph.p_filesz > ph.p_memsz)
                return "segment filesz exceeds memsz";
        }
    }

    if (eh->e_shnum != 0) {
        if (eh->e_shentsize != sizeof(Elf64_Shdr))
            return "bad section header size";
        n = (uint64_t)eh->e_shnum * eh->e_shentsize;
        if (!xarch_elf_range_ok(size, eh->e_shoff, n))
            return "section header table is out of range";
        for (i = 0; i < eh->e_shnum; i++) {
            Elf64_Shdr sh;
            const uint8_t *p = buf + eh->e_shoff + i * sizeof(Elf64_Shdr);
            memcpy(&sh, p, sizeof(sh));
            if (sh.sh_type != SHT_NOBITS && sh.sh_size != 0 &&
                !xarch_elf_range_ok(size, sh.sh_offset, sh.sh_size))
                return "section data is out of range";
            if (sh.sh_link != SHN_UNDEF && sh.sh_link >= eh->e_shnum)
                return "section link is out of range";
        }
        if (eh->e_shstrndx == SHN_UNDEF || eh->e_shstrndx >= eh->e_shnum)
            return "section name table index is out of range";

        /* 节名必须落在 .shstrtab 内且以 NUL 结尾，避免 strcmp 越界。 */
        {
            Elf64_Shdr shstr;
            memcpy(&shstr,
                   buf + eh->e_shoff + eh->e_shstrndx * sizeof(Elf64_Shdr),
                   sizeof(shstr));
            if (shstr.sh_type != SHT_STRTAB)
                return "bad section name table";
            for (i = 0; i < eh->e_shnum; i++) {
                Elf64_Shdr sh;
                memcpy(&sh, buf + eh->e_shoff + i * sizeof(Elf64_Shdr),
                       sizeof(sh));
                if ((uint64_t)sh.sh_name >= shstr.sh_size)
                    return "section name offset is out of range";
                if (memchr(buf + shstr.sh_offset + sh.sh_name, 0,
                           (size_t)(shstr.sh_size - sh.sh_name)) == NULL)
                    return "section name is not NUL-terminated";
            }
        }

        /* 符号名与重定位的符号索引：避免 strtab/符号表越界。 */
        for (i = 0; i < eh->e_shnum; i++) {
            Elf64_Shdr sh;
            memcpy(&sh, buf + eh->e_shoff + i * sizeof(Elf64_Shdr), sizeof(sh));
            if (sh.sh_type == SHT_SYMTAB || sh.sh_type == SHT_DYNSYM) {
                Elf64_Shdr strh;
                size_t nsyms, k;
                if (sh.sh_link >= eh->e_shnum)
                    return "symbol table link is out of range";
                memcpy(&strh,
                       buf + eh->e_shoff + sh.sh_link * sizeof(Elf64_Shdr),
                       sizeof(strh));
                if (strh.sh_type != SHT_STRTAB)
                    return "symbol table link is not a string table";
                nsyms = (size_t)(sh.sh_size / sizeof(Elf64_Sym));
                for (k = 0; k < nsyms; k++) {
                    Elf64_Sym sym;
                    memcpy(&sym, buf + sh.sh_offset + k * sizeof(Elf64_Sym),
                           sizeof(sym));
                    if ((uint64_t)sym.st_name >= strh.sh_size)
                        return "symbol name offset is out of range";
                    if (memchr(buf + strh.sh_offset + sym.st_name, 0,
                               (size_t)(strh.sh_size - sym.st_name)) == NULL)
                        return "symbol name is not NUL-terminated";
                }
            } else if (sh.sh_type == SHT_RELA) {
                Elf64_Shdr symh;
                size_t nsyms, nrel, k;
                if (sh.sh_link >= eh->e_shnum)
                    return "relocation link is out of range";
                memcpy(&symh,
                       buf + eh->e_shoff + sh.sh_link * sizeof(Elf64_Shdr),
                       sizeof(symh));
                if (symh.sh_type != SHT_SYMTAB && symh.sh_type != SHT_DYNSYM)
                    return "relocation link is not a symbol table";
                nsyms = (size_t)(symh.sh_size / sizeof(Elf64_Sym));
                nrel = (size_t)(sh.sh_size / sizeof(Elf64_Rela));
                for (k = 0; k < nrel; k++) {
                    Elf64_Rela rel;
                    memcpy(&rel, buf + sh.sh_offset + k * sizeof(Elf64_Rela),
                           sizeof(rel));
                    if (ELF64_R_SYM(rel.r_info) >= nsyms)
                        return "relocation symbol index is out of range";
                }
            } else if (sh.sh_type == SHT_DYNAMIC) {
                Elf64_Shdr strh;
                size_t ndyn, k;
                if (sh.sh_link >= eh->e_shnum)
                    return "dynamic section link is invalid";
                memcpy(&strh,
                       buf + eh->e_shoff + sh.sh_link * sizeof(Elf64_Shdr),
                       sizeof(strh));
                if (strh.sh_type != SHT_STRTAB)
                    return "dynamic section link is invalid";
                ndyn = (size_t)(sh.sh_size / sizeof(Elf64_Dyn));
                for (k = 0; k < ndyn; k++) {
                    Elf64_Dyn dyn;
                    memcpy(&dyn, buf + sh.sh_offset + k * sizeof(Elf64_Dyn),
                           sizeof(dyn));
                    if (dyn.d_tag == DT_NEEDED || dyn.d_tag == DT_SONAME ||
                        dyn.d_tag == DT_RPATH || dyn.d_tag == DT_RUNPATH) {
                        if (dyn.d_un.d_val >= strh.sh_size ||
                            memchr(buf + strh.sh_offset + dyn.d_un.d_val, 0,
                                   (size_t)(strh.sh_size - dyn.d_un.d_val)) == NULL)
                            return "dynamic string offset is out of range";
                    }
                }
            }
        }
    }
    return NULL;
}

/* 返回对齐的节头表副本；e_shnum==0 时返回 NULL。 */
static inline Elf64_Shdr *xarch_elf_shdr_table(const uint8_t *buf,
                                        const Elf64_Ehdr *eh)
{
    if (eh->e_shnum == 0)
        return NULL;
    return (Elf64_Shdr *)xarch_elf_aligned_copy(
        buf + eh->e_shoff, (size_t)eh->e_shnum * sizeof(Elf64_Shdr));
}

/* 返回对齐的程序头表副本；e_phnum==0 时返回 NULL。 */
static inline Elf64_Phdr *xarch_elf_phdr_table(const uint8_t *buf,
                                        const Elf64_Ehdr *eh)
{
    if (eh->e_phnum == 0)
        return NULL;
    return (Elf64_Phdr *)xarch_elf_aligned_copy(
        buf + eh->e_phoff, (size_t)eh->e_phnum * sizeof(Elf64_Phdr));
}

/* 返回对齐的节数据副本；SHT_NOBITS 或空节返回 NULL。 */
static inline void *xarch_elf_sec_copy(const uint8_t *buf, const Elf64_Shdr *sh)
{
    if (sh->sh_type == SHT_NOBITS || sh->sh_size == 0)
        return NULL;
    return xarch_elf_aligned_copy(buf + sh->sh_offset, (size_t)sh->sh_size);
}

#endif /* XARCH_ELFCHECK_H */
