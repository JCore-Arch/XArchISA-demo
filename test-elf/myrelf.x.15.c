#ifndef STEPX
#define STEPX 15
#endif

//==================================================
#if STEPX == 15 // 进一步分析节数据及相关数据结构
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>

#include <ctype.h>
#include <string.h>
#include <assert.h>

#include <sys/stat.h>

int my_printf(char const *const format, ...)
{
  va_list args;
  va_start(args, format);
  int iret = vprintf(format, args);
  va_end(args);
  return iret;
}

// 增加变长参数函数;
#define xlog_info(...)      \
  do                        \
  {                         \
    my_printf(__VA_ARGS__); \
  } while (0)
// #define xlog_info(...)  do{printf(__VA_ARGS__);}while(0)

void xhexdump(void const *const pData, int iNum);
int parse_args(int argc, char const *const argv[]);
int parse_envs(char const *const *const penv);

uint8_t *getDataFromElfFile(char const *const pElfFileName, int *piElfFileLen);

void xhexdump(void const *const pData, int iNum)
{
  xlog_info("    =>> func:%s(%p, %d) is called. @line(%d)\n", __func__, pData, iNum, __LINE__);
  uint8_t const *const pHexData = pData;
  assert(pHexData != NULL);
  assert(iNum >= 0 && iNum < 16 * 10000);

  xlog_info("    =================================================================================\n");
  xlog_info("    %p", pHexData);
  xlog_info("|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|\n");
  xlog_info("        -----------------------------------------------------------------------------\n");

  int iCow = (iNum % 16 == 0) ? (iNum / 16) : (iNum / 16 + 1);
  for (int i = 0; i < iCow; i++)
  {
    xlog_info("        //%08x|", i * 16);

    xlog_info("\e[32m");
    for (int j = 0; j < 8; j++)
    {
      if ((i * 16 + j) < iNum)
        xlog_info("%02x ", pHexData[i * 16 + j]);
      else
        xlog_info("   ");
    }

    for (int j = 8; j < 16; j++)
    {
      if ((i * 16 + j) < iNum)
        xlog_info(" %02x", pHexData[i * 16 + j]);
      else
        xlog_info("   ");
    }
    xlog_info("\e[0m");

    xlog_info("|");
    for (int j = 0; j < 16; j++)
    {
      if ((i * 16 + j) < iNum)
      {
        uint8_t show_c = pHexData[i * 16 + j];
        do
        {
          if (isalpha(show_c))
            break;
          if (isdigit(show_c))
            break;
          if (ispunct(show_c))
            break;
          if (show_c == 0x20)
            break;
          if (show_c == 0x0)
            break;
          show_c = '.';
        } while (0);

        if (show_c == 0x0)
          xlog_info("\e[31m.\e[0m");
        else
          xlog_info("%c", show_c);
      }
      else
      {
        xlog_info(" ");
      }
    }
    xlog_info("|\n");
  }
  xlog_info("        =============================================================================\n");
  xlog_info("\n");
  return;
}

int parse_args(int argc, char const *const argv[])
{
  xlog_info("  >> func:%s(%d, %p) entry. ==> >>\n", __func__, argc, argv);
  for (int i = 0; i < argc; i++)
  {
    xlog_info("   ==> argv[%d](%p) = {\"%s\"};\n", i, argv[i], argv[i]);
  }

  xlog_info("  >> func:%s() quit. <== <<\n", __func__);

  return 0;
}

int parse_envs(char const *const *const penv)
{
  xlog_info("  >> func:%s(%p) entry. ==> >>\n", __func__, penv);
  for (int i = 0; penv[i] != NULL && i < 5; i++)
  {
    xlog_info("   ==> penv[%d](%p) = {\"%s\"};\n", *(penv + i), i, penv[i]);
  }

  xlog_info("  >> func:%s() quit. <== <<\n", __func__);

  return 0;
}

uint8_t *getDataFromElfFile(char const *const pElfFileName, int *piElfFileLen)
{
  xlog_info("    >>> func:%s(%p, %p) is called.\n", __func__, pElfFileName, piElfFileLen);

  struct stat elf_file_stat = {0};
  // int stat(const char *file_name, struct stat *buf);
  int iret = stat(pElfFileName, &elf_file_stat);
  if (iret != -1 && elf_file_stat.st_size > 0)
  {
    FILE *hFile = fopen(pElfFileName, "rb");
    if (hFile != NULL)
    {
      *piElfFileLen = elf_file_stat.st_size;

      uint8_t *pElfData = calloc((*piElfFileLen) + 16, sizeof(uint8_t));
      // size_t fread(void*buffer,size_t size,size_t count,FILE* stream);
      size_t read_bytes_ok = fread(pElfData, 1, elf_file_stat.st_size, hFile);
      fclose(hFile);
      if (read_bytes_ok == *piElfFileLen)
      {
        return pElfData;
      }
    }
  }

  return NULL;
}

//=================================//
typedef uint32_t Elf32_Word;
typedef uint32_t Elf64_Word;
typedef uint32_t Elf32_Addr;
typedef uint64_t Elf64_Addr;
typedef uint64_t Elf64_Off;
typedef uint64_t Elf64_Xword;
typedef int32_t Elf32_Sword;
typedef int64_t Elf64_Sxword;
typedef uint16_t Elf32_Half;
typedef uint16_t Elf64_Half;

#define EI_NIDENT 16
typedef struct
{
  unsigned char e_ident[EI_NIDENT];
  Elf64_Half e_type;
  Elf64_Half e_machine;
  Elf64_Word e_version;
  Elf64_Addr e_entry;
  Elf64_Off e_phoff;
  Elf64_Off e_shoff;
  Elf64_Word e_flags;
  Elf64_Half e_ehsize;
  Elf64_Half e_phentsize;
  Elf64_Half e_phnum;
  Elf64_Half e_shentsize;
  Elf64_Half e_shnum;
  Elf64_Half e_shstrndx;
} Elf64_Ehdr;

typedef struct
{
  Elf64_Word sh_name;
  Elf64_Word sh_type;
  Elf64_Xword sh_flags;
  Elf64_Addr sh_addr;
  Elf64_Off sh_offset;
  Elf64_Xword sh_size;
  Elf64_Word sh_link;
  Elf64_Word sh_info;
  Elf64_Xword sh_addralign;
  Elf64_Xword sh_entsize;
} Elf64_Shdr;

typedef struct
{
  Elf64_Word p_type;
  Elf64_Word p_flags;
  Elf64_Off p_offset;
  Elf64_Addr p_vaddr;
  Elf64_Addr p_paddr;
  Elf64_Xword p_filesz;
  Elf64_Xword p_memsz;
  Elf64_Xword p_align;
} Elf64_Phdr;

typedef struct
{
  Elf64_Word st_name;
  unsigned char st_info;
  unsigned char st_other;
  Elf64_Half st_shndx;
  Elf64_Addr st_value;
  Elf64_Xword st_size;
} Elf64_Sym;

typedef struct
{
  Elf64_Xword d_tag;
  union
  {
    Elf64_Xword d_val;
    Elf64_Addr d_ptr;
  } d_un;
} Elf64_Dyn;

typedef struct
{
  Elf64_Addr r_offset;
  Elf64_Xword r_info;
} Elf64_Rel;

typedef struct
{
  Elf64_Addr r_offset;
  Elf64_Xword r_info;
  Elf64_Sxword r_addend;
} Elf64_Rela;

struct S_ElfObj_t
{
  uint8_t *pElfData;
  int iElfDataLen;
  Elf64_Ehdr *pElf64Header;
  char *pElf64SHName;
  char **ppElf64SHNames;
  Elf64_Shdr **ppElf64SectHeaders;
  Elf64_Phdr **ppElf64ProgHeaders;
  Elf64_Sym **ppSymEnts; // elfObject.ppSymEnts
};

#define ELF64_ST_BIND(i) ((i) >> 4)
#define ELF64_ST_TYPE(i) ((i) & 0xf)
#define ELF64_ST_INFO(b, t) (((b) << 4) + ((t) & 0xf))
#define ELF64_ST_VISIBILITY(o) ((o) & 0x3)
#define ELF64_R_SYM(i) ((i) >> 32)
#define ELF64_R_TYPE(i) ((i) & 0xffffffffL)
#define ELF64_R_INFO(s, t) (((s) << 32) + ((t) & 0xffffffffL))

struct S_ElfObj_t elfObject = {0};

// 1.Elf Header
void printElf64Header(Elf64_Ehdr const *const pElf64Header)
{
  printf("          typedef struct {               \n");
  printf("              unsigned char e_ident[16] = { ");
  for (int i = 0; i < 16; i++)
  {
    printf("%02x ", pElf64Header->e_ident[i]);
  }
  printf("}; \n");
  printf("              Elf64_Half    e_type      = 0x%x ;\n", pElf64Header->e_type);
  printf("              Elf64_Half    e_machine   = 0x%x ;\n", pElf64Header->e_machine);
  printf("              Elf64_Word    e_version   = 0x%x ;\n", pElf64Header->e_version);
  printf("              Elf64_Addr    e_entry     = 0x%lx;\n", pElf64Header->e_entry);
  printf("              Elf64_Off     e_phoff     = 0x%lx;\n", pElf64Header->e_phoff);
  printf("              Elf64_Off     e_shoff     = 0x%lx;\n", pElf64Header->e_shoff);
  printf("              Elf64_Word    e_flags     = 0x%x ;\n", pElf64Header->e_flags);
  printf("              Elf64_Half    e_ehsize    = 0x%x ;\n", pElf64Header->e_ehsize);
  printf("              Elf64_Half    e_phentsize = 0x%x ;\n", pElf64Header->e_phentsize);
  printf("              Elf64_Half    e_phnum     = 0x%x ;\n", pElf64Header->e_phnum);
  printf("              Elf64_Half    e_shentsize = 0x%x ;\n", pElf64Header->e_shentsize);
  printf("              Elf64_Half    e_shnum     = 0x%x ;\n", pElf64Header->e_shnum);
  printf("              Elf64_Half    e_shstrndx  = 0x%x ;\n", pElf64Header->e_shstrndx);
  printf("          } Elf64_Ehdr* pElf64Header(%p);\n\n", pElf64Header);
  return;
}

void *parseElf64Header(uint8_t const *const pData, int iLen)
{
  // xlog_info("    >>> func:%s(%p, %d) is called.\n", __func__, pData, iLen);
  // xhexdump(pData, iLen);

  return (Elf64_Ehdr *)pData;
}

// 2.ElfSectHeaders
void printElf64SectHeader(Elf64_Shdr const *const pShdr)
{
  xlog_info("          typedef struct {\n");
  xlog_info("              Elf64_Word      sh_name      = 0x%x;\n", pShdr->sh_name);
  xlog_info("              Elf64_Word      sh_type      = 0x%x;\n", pShdr->sh_type);
  xlog_info("              Elf64_Xword     sh_flags     = 0x%lx;\n", pShdr->sh_flags);
  xlog_info("              Elf64_Addr      sh_addr      = 0x%lx;\n", pShdr->sh_addr);
  xlog_info("              Elf64_Off       sh_offset    = 0x%lx;\n", pShdr->sh_offset);
  xlog_info("              Elf64_Xword     sh_size      = 0x%lx;\n", pShdr->sh_size);
  xlog_info("              Elf64_Word      sh_link      = 0x%x;\n", pShdr->sh_link);
  xlog_info("              Elf64_Word      sh_info      = 0x%x;\n", pShdr->sh_info);
  xlog_info("              Elf64_Xword     sh_addralign = 0x%lx;\n", pShdr->sh_addralign);
  xlog_info("              Elf64_Xword     sh_entsize   = 0x%lx;\n", pShdr->sh_entsize);
  xlog_info("          } Elf64_Shdr* pShdr(%p);\n\n", pShdr);
}

void *parseElf64SectHeader(uint8_t const *const pData, uint32_t sectHdrSize)
{
  // xlog_info("      >>>>> func:%s(%p, %d) is called.\n", __func__, pData, sectHdrSize);
  // xhexdump(pData, sectHdrSize);
  // printElf64SectHeader((Elf64_Shdr*)pData);
  return (Elf64_Shdr *)pData;
}

void printElf64SectHeaders0()
{
  printf("    >> 官方readelf -S myrelf 参考例子>>\n");
  printf("    There are 37 section headers, starting at offset 0x7f78:                                                                     \n");
  printf("    Section Headers:                                                                                                             \n");
  printf("      [Nr] Name              Type       Address           Offset   Size              EntSize          Flags  Link  Info  Align   \n");
  printf("      [ 0]                   NULL       0000000000000000  00000000 0000000000000000  0000000000000000           0     0     0    \n");
  printf("      [ 1] .interp           PROGBITS   0000000000000318  00000318 000000000000001c  0000000000000000   A       0     0     1    \n");
  printf("      [ 2] .note.gnu.pr[...] NOTE       0000000000000338  00000338 0000000000000030  0000000000000000   A       0     0     8    \n");
  printf("      [ 3] .note.gnu.bu[...] NOTE       0000000000000368  00000368 0000000000000024  0000000000000000   A       0     0     4    \n");
  printf("      [ 4] .note.ABI-tag     NOTE       000000000000038c  0000038c 0000000000000020  0000000000000000   A       0     0     4    \n");
  printf("      [ 5] .gnu.hash         GNU_HASH   00000000000003b0  000003b0 0000000000000024  0000000000000000   A       6     0     8    \n");
  printf("      [ 6] .dynsym           DYNSYM     00000000000003d8  000003d8 0000000000000180  0000000000000018   A       7     1     8    \n");
  printf("      [ 7] .dynstr           STRTAB     0000000000000558  00000558 00000000000000f9  0000000000000000   A       0     0     1    \n");
  printf("      [ 8] .gnu.version      VERSYM     0000000000000652  00000652 0000000000000020  0000000000000002   A       6     0     2    \n");
  printf("      [ 9] .gnu.version_r    VERNEED    0000000000000678  00000678 0000000000000060  0000000000000000   A       7     1     8    \n");
  printf("      [10] .rela.dyn         RELA       00000000000006d8  000006d8 00000000000000c0  0000000000000018   A       6     0     8    \n");
  printf("      [11] .rela.plt         RELA       0000000000000798  00000798 00000000000000f0  0000000000000018  AI       6    24     8    \n");
  printf("      [12] .init             PROGBITS   0000000000001000  00001000 000000000000001b  0000000000000000  AX       0     0     4    \n");
  printf("      [13] .plt              PROGBITS   0000000000001020  00001020 00000000000000b0  0000000000000010  AX       0     0     16   \n");
  printf("      [14] .plt.got          PROGBITS   00000000000010d0  000010d0 0000000000000010  0000000000000010  AX       0     0     16   \n");
  printf("      [15] .plt.sec          PROGBITS   00000000000010e0  000010e0 00000000000000a0  0000000000000010  AX       0     0     16   \n");
  printf("      [16] .text             PROGBITS   0000000000001180  00001180 00000000000011ab  0000000000000000  AX       0     0     16   \n");
  printf("      [17] .fini             PROGBITS   000000000000232c  0000232c 000000000000000d  0000000000000000  AX       0     0     4    \n");
  printf("      [18] .rodata           PROGBITS   0000000000003000  00003000 0000000000000bbc  0000000000000000   A       0     0     16   \n");
  printf("      [19] .eh_frame_hdr     PROGBITS   0000000000003bbc  00003bbc 00000000000000c4  0000000000000000   A       0     0     4    \n");
  printf("      [20] .eh_frame         PROGBITS   0000000000003c80  00003c80 00000000000002f0  0000000000000000   A       0     0     8    \n");
  printf("      [21] .init_array       INIT_ARRAY 0000000000005d70  00004d70 0000000000000008  0000000000000008  WA       0     0     8    \n");
  printf("      [22] .fini_array       FINI_ARRAY 0000000000005d78  00004d78 0000000000000008  0000000000000008  WA       0     0     8    \n");
  printf("      [23] .dynamic          DYNAMIC    0000000000005d80  00004d80 00000000000001f0  0000000000000010  WA       7     0     8    \n");
  printf("      [24] .got              PROGBITS   0000000000005f70  00004f70 0000000000000090  0000000000000008  WA       0     0     8    \n");
  printf("      [25] .data             PROGBITS   0000000000006000  00005000 0000000000000010  0000000000000000  WA       0     0     8    \n");
  printf("      [26] .bss              NOBITS     0000000000006020  00005010 0000000000000040  0000000000000000  WA       0     0     32   \n");
  printf("      [27] .comment          PROGBITS   0000000000000000  00005010 000000000000002b  0000000000000001  MS       0     0     1    \n");
  printf("      [28] .debug_aranges    PROGBITS   0000000000000000  0000503b 0000000000000030  0000000000000000           0     0     1    \n");
  printf("      [29] .debug_info       PROGBITS   0000000000000000  0000506b 0000000000001104  0000000000000000           0     0     1    \n");
  printf("      [30] .debug_abbrev     PROGBITS   0000000000000000  0000616f 000000000000027b  0000000000000000           0     0     1    \n");
  printf("      [31] .debug_line       PROGBITS   0000000000000000  000063ea 0000000000000503  0000000000000000           0     0     1    \n");
  printf("      [32] .debug_str        PROGBITS   0000000000000000  000068ed 00000000000007ec  0000000000000001  MS       0     0     1    \n");
  printf("      [33] .debug_line_str   PROGBITS   0000000000000000  000070d9 000000000000013a  0000000000000001  MS       0     0     1    \n");
  printf("      [34] .symtab           SYMTAB     0000000000000000  00007218 0000000000000780  0000000000000018          35    34     8    \n");
  printf("      [35] .strtab           STRTAB     0000000000000000  00007998 0000000000000475  0000000000000000           0     0     1    \n");
  printf("      [36] .shstrtab         STRTAB     0000000000000000  00007e0d 000000000000016a  0000000000000000           0     0     1    \n");
  printf("      Key to Flags:                                                                                                              \n");
  printf("        W (write), A (alloc), X (execute), M (merge), S (strings), I (info),                                                     \n");
  printf("        L (link order), O (extra OS processing required), G (group), T (TLS),                                                    \n");
  printf("        C (compressed), x (unknown), o (OS specific), E (exclude),                                                               \n");
  printf("        D (mbind), l (large), p (processor specific)\n\n");

  return;
}

void printElf64SectHeaders1()
{
  printf("    >> 官方readelf -S myrelf 参考例子>>\n"
         "    There are 37 section headers, starting at offset 0x7f78:                                                                     \n"
         "    Section Headers:                                                                                                             \n"
         "      [Nr] Name              Type       Address           Offset   Size              EntSize          Flags  Link  Info  Align   \n"
         "      [ 0]                   NULL       0000000000000000  00000000 0000000000000000  0000000000000000           0     0     0    \n"
         "      [ 1] .interp           PROGBITS   0000000000000318  00000318 000000000000001c  0000000000000000   A       0     0     1    \n"
         "      [ 2] .note.gnu.pr[...] NOTE       0000000000000338  00000338 0000000000000030  0000000000000000   A       0     0     8    \n"
         "      [ 3] .note.gnu.bu[...] NOTE       0000000000000368  00000368 0000000000000024  0000000000000000   A       0     0     4    \n"
         "      [ 4] .note.ABI-tag     NOTE       000000000000038c  0000038c 0000000000000020  0000000000000000   A       0     0     4    \n"
         "      [ 5] .gnu.hash         GNU_HASH   00000000000003b0  000003b0 0000000000000024  0000000000000000   A       6     0     8    \n"
         "      [ 6] .dynsym           DYNSYM     00000000000003d8  000003d8 0000000000000180  0000000000000018   A       7     1     8    \n"
         "      [ 7] .dynstr           STRTAB     0000000000000558  00000558 00000000000000f9  0000000000000000   A       0     0     1    \n"
         "      [ 8] .gnu.version      VERSYM     0000000000000652  00000652 0000000000000020  0000000000000002   A       6     0     2    \n"
         "      [ 9] .gnu.version_r    VERNEED    0000000000000678  00000678 0000000000000060  0000000000000000   A       7     1     8    \n"
         "      [10] .rela.dyn         RELA       00000000000006d8  000006d8 00000000000000c0  0000000000000018   A       6     0     8    \n"
         "      [11] .rela.plt         RELA       0000000000000798  00000798 00000000000000f0  0000000000000018  AI       6    24     8    \n"
         "      [12] .init             PROGBITS   0000000000001000  00001000 000000000000001b  0000000000000000  AX       0     0     4    \n"
         "      [13] .plt              PROGBITS   0000000000001020  00001020 00000000000000b0  0000000000000010  AX       0     0     16   \n"
         "      [14] .plt.got          PROGBITS   00000000000010d0  000010d0 0000000000000010  0000000000000010  AX       0     0     16   \n"
         "      [15] .plt.sec          PROGBITS   00000000000010e0  000010e0 00000000000000a0  0000000000000010  AX       0     0     16   \n"
         "      [16] .text             PROGBITS   0000000000001180  00001180 00000000000011ab  0000000000000000  AX       0     0     16   \n"
         "      [17] .fini             PROGBITS   000000000000232c  0000232c 000000000000000d  0000000000000000  AX       0     0     4    \n"
         "      [18] .rodata           PROGBITS   0000000000003000  00003000 0000000000000bbc  0000000000000000   A       0     0     16   \n"
         "      [19] .eh_frame_hdr     PROGBITS   0000000000003bbc  00003bbc 00000000000000c4  0000000000000000   A       0     0     4    \n"
         "      [20] .eh_frame         PROGBITS   0000000000003c80  00003c80 00000000000002f0  0000000000000000   A       0     0     8    \n"
         "      [21] .init_array       INIT_ARRAY 0000000000005d70  00004d70 0000000000000008  0000000000000008  WA       0     0     8    \n"
         "      [22] .fini_array       FINI_ARRAY 0000000000005d78  00004d78 0000000000000008  0000000000000008  WA       0     0     8    \n"
         "      [23] .dynamic          DYNAMIC    0000000000005d80  00004d80 00000000000001f0  0000000000000010  WA       7     0     8    \n"
         "      [24] .got              PROGBITS   0000000000005f70  00004f70 0000000000000090  0000000000000008  WA       0     0     8    \n"
         "      [25] .data             PROGBITS   0000000000006000  00005000 0000000000000010  0000000000000000  WA       0     0     8    \n"
         "      [26] .bss              NOBITS     0000000000006020  00005010 0000000000000040  0000000000000000  WA       0     0     32   \n"
         "      [27] .comment          PROGBITS   0000000000000000  00005010 000000000000002b  0000000000000001  MS       0     0     1    \n"
         "      [28] .debug_aranges    PROGBITS   0000000000000000  0000503b 0000000000000030  0000000000000000           0     0     1    \n"
         "      [29] .debug_info       PROGBITS   0000000000000000  0000506b 0000000000001104  0000000000000000           0     0     1    \n"
         "      [30] .debug_abbrev     PROGBITS   0000000000000000  0000616f 000000000000027b  0000000000000000           0     0     1    \n"
         "      [31] .debug_line       PROGBITS   0000000000000000  000063ea 0000000000000503  0000000000000000           0     0     1    \n"
         "      [32] .debug_str        PROGBITS   0000000000000000  000068ed 00000000000007ec  0000000000000001  MS       0     0     1    \n"
         "      [33] .debug_line_str   PROGBITS   0000000000000000  000070d9 000000000000013a  0000000000000001  MS       0     0     1    \n"
         "      [34] .symtab           SYMTAB     0000000000000000  00007218 0000000000000780  0000000000000018          35    34     8    \n"
         "      [35] .strtab           STRTAB     0000000000000000  00007998 0000000000000475  0000000000000000           0     0     1    \n"
         "      [36] .shstrtab         STRTAB     0000000000000000  00007e0d 000000000000016a  0000000000000000           0     0     1    \n"
         "      Key to Flags:                                                                                                              \n"
         "        W (write), A (alloc), X (execute), M (merge), S (strings), I (info),                                                     \n"
         "        L (link order), O (extra OS processing required), G (group), T (TLS),                                                    \n"
         "        C (compressed), x (unknown), o (OS specific), E (exclude),                                                               \n"
         "        D (mbind), l (large), p (processor specific)\n\n");

  return;
}

void printElf64SectHeaders(Elf64_Shdr **ppElf64SectHeaders, uint64_t sectHdrCnt)
{
  printf("    There are 37 section headers, starting at offset 0x7f78:\n");
  printf("    Section Headers:\n");
  printf("      [idx] sh_name sh_type     sh_flags    sh_addr     sh_offset    sh_size    sh_link     sh_info     sh_addralign sh_entsize\n");

  for (int i = 0; i < sectHdrCnt; i++)
  {
    Elf64_Shdr *pShdr = ppElf64SectHeaders[i];
    printf("      [%3d] 0x%04x  0x%08x  0x%08lx  0x%08lx  0x%08lx  0x%08lx  0x%08x  0x%08x  0x%08lx   0x%08lx\n",
           i, pShdr->sh_name, pShdr->sh_type, pShdr->sh_flags, pShdr->sh_addr, pShdr->sh_offset,
           pShdr->sh_size, pShdr->sh_link, pShdr->sh_info, pShdr->sh_addralign, pShdr->sh_entsize);
  }

  printf("\n");

  return;
}

void parseElf64SectHeaders(const uint8_t *const pData, uint64_t sectHdrCnt, uint32_t sectHdrSize, Elf64_Shdr **ppElf64SectHeaders)
{
  // xlog_info("    >>> func:%s(%p, %d, %d, %p) is called.\n", __func__, pData, sectHdrCnt, sectHdrSize, ppElf64SectHeaders);
  // xhexdump(pData, 16*20);
  // xhexdump(ppElf64SectHeaders, 16*30);

  for (int i = 0; i < sectHdrCnt; i++)
  {
    ppElf64SectHeaders[i] = parseElf64SectHeader(pData + sectHdrSize * i, sectHdrSize);
  }

  // xhexdump(ppElf64SectHeaders, 16*30);
  return;
}

// 3.ElfProgHeaders
void printElf64ProgHeader(Elf64_Phdr const *const pPhdr)
{
  xlog_info("          typedef struct              \n");
  xlog_info("          {                           \n");
  xlog_info("               xElf64_Word      p_type   = 0x%x;\n", pPhdr->p_type);
  xlog_info("               xElf64_Word      p_flags  = 0x%x;\n", pPhdr->p_flags);
  xlog_info("               xElf64_Off       p_offset = 0x%x;\n", pPhdr->p_offset);
  xlog_info("               xElf64_Addr      p_vaddr  = 0x%x;\n", pPhdr->p_vaddr);
  xlog_info("               xElf64_Addr      p_paddr  = 0x%x;\n", pPhdr->p_paddr);
  xlog_info("               xElf64_Xword     p_filesz = 0x%x;\n", pPhdr->p_filesz);
  xlog_info("               xElf64_Xword     p_memsz  = 0x%x;\n", pPhdr->p_memsz);
  xlog_info("               xElf64_Xword     p_align  = 0x%x;\n", pPhdr->p_align);
  xlog_info("          } Elf64_Phdr;               \n");
}

void *parseElf64ProgHeader(const uint8_t *const pData, uint32_t progHdrSize)
{
  // xlog_info("      >>>>> func:%s(%p, %d) is called.\n", __func__, pData, progHdrSize);
  // xhexdump(pData, progHdrSize);
  // printElf64ProgHeader((Elf64_Phdr*)pData);

  return (Elf64_Phdr *)pData;
}

void printElf64ProgHeaders0()
{
  xlog_info("==========================================================================================================================\n");
  xlog_info("Elf file type is DYN (Position-Independent Executable file)                                                               \n");
  xlog_info("Entry point 0x11c0                                                                                                        \n");
  xlog_info("There are 13 program headers, starting at offset 64                                                                       \n");
  xlog_info("Program Headers:                                                                                                          \n");
  xlog_info("Type         Offset             VirtAddr           PhysAddr           FileSiz            MemSiz              Flags  Align \n");
  xlog_info("PHDR         0x0000000000000040 0x0000000000000040 0x0000000000000040 0x00000000000002d8 0x00000000000002d8  R      0x8   \n");
  xlog_info("INTERP       0x0000000000000318 0x0000000000000318 0x0000000000000318 0x000000000000001c 0x000000000000001c  R      0x1   \n");
  xlog_info("    [Requesting program interpreter: /lib64/ld-linux-x86-64.so.2]                                                         \n");
  xlog_info("LOAD         0x0000000000000000 0x0000000000000000 0x0000000000000000 0x00000000000008f8 0x00000000000008f8  R      0x1000\n");
  xlog_info("LOAD         0x0000000000001000 0x0000000000001000 0x0000000000001000 0x0000000000001789 0x0000000000001789  R E    0x1000\n");
  xlog_info("LOAD         0x0000000000003000 0x0000000000003000 0x0000000000003000 0x0000000000002888 0x0000000000002888  R      0x1000\n");
  xlog_info("LOAD         0x0000000000005d60 0x0000000000006d60 0x0000000000006d60 0x00000000000002b0 0x0000000000000308  RW     0x1000\n");
  xlog_info("DYNAMIC      0x0000000000005d70 0x0000000000006d70 0x0000000000006d70 0x00000000000001f0 0x00000000000001f0  RW     0x8   \n");
  xlog_info("NOTE         0x0000000000000338 0x0000000000000338 0x0000000000000338 0x0000000000000030 0x0000000000000030  R      0x8   \n");
  xlog_info("NOTE         0x0000000000000368 0x0000000000000368 0x0000000000000368 0x0000000000000044 0x0000000000000044  R      0x4   \n");
  xlog_info("GNU_PROPERTY 0x0000000000000338 0x0000000000000338 0x0000000000000338 0x0000000000000030 0x0000000000000030  R      0x8   \n");
  xlog_info("GNU_EH_FRAME 0x000000000000547c 0x000000000000547c 0x000000000000547c 0x00000000000000d4 0x00000000000000d4  R      0x4   \n");
  xlog_info("GNU_STACK    0x0000000000000000 0x0000000000000000 0x0000000000000000 0x0000000000000000 0x0000000000000000  RW     0x10  \n");
  xlog_info("GNU_RELRO    0x0000000000005d60 0x0000000000006d60 0x0000000000006d60 0x00000000000002a0 0x00000000000002a0  R      0x1   \n");
  xlog_info("                                                       \n");
  xlog_info("Section to Segment mapping:                            \n");
  xlog_info("Segment Sections...                                    \n");
  xlog_info(" 00                                                    \n");
  xlog_info(" 01  .interp                                           \n");
  xlog_info(" 02  .interp .note.gnu.property .note.gnu.build-id .note.ABI-tag .gnu.hash .dynsym .dynstr .gnu.version .gnu.version_r .rela.dyn .rela.plt\n");
  xlog_info(" 03  .init .plt .plt.got .plt.sec .text .fini          \n");
  xlog_info(" 04  .rodata .eh_frame_hdr .eh_frame                   \n");
  xlog_info(" 05  .init_array .fini_array .dynamic .got .data .bss  \n");
  xlog_info(" 06  .dynamic                                          \n");
  xlog_info(" 07  .note.gnu.property                                \n");
  xlog_info(" 08  .note.gnu.build-id .note.ABI-tag                  \n");
  xlog_info(" 09  .note.gnu.property                                \n");
  xlog_info(" 10  .eh_frame_hdr                                     \n");
  xlog_info(" 11                                                    \n");
  xlog_info(" 12  .init_array .fini_array .dynamic .got             \n");
  xlog_info("========================================================================================================================\n\n");
}

void printElf64ProgHeaders(Elf64_Phdr **ppElf64ProgHeaders, uint64_t progHdrCnt)
{
  xlog_info("      =====================================================================================================================================================\n");
  xlog_info("      [idx]  p_type      p_flags     p_offset            p_vaddr             p_paddr             p_filesz            p_memsz             p_align \n");

  //%[flags][width][.precision][length]specifier
  for (int i = 0; i < progHdrCnt; i++)
  {
    Elf64_Phdr *pElf64ProgHeader = ppElf64ProgHeaders[i];

    printf("      [%3d]  0x%08x  0x%08x  0x%016lx  0x%016lx  0x%016lx  0x%016lx  0x%016lx  0x%016lx\n", i,
           pElf64ProgHeader->p_type, pElf64ProgHeader->p_flags, pElf64ProgHeader->p_offset, pElf64ProgHeader->p_vaddr,
           pElf64ProgHeader->p_paddr, pElf64ProgHeader->p_filesz, pElf64ProgHeader->p_memsz, pElf64ProgHeader->p_align);
  }
  xlog_info("      =====================================================================================================================================================\n\n");
}

void parseElf64ProgHeaders(const uint8_t *const pData, uint64_t progHdrCnt, uint32_t progHdrSize, Elf64_Phdr **ppElf64ProgHeaders)
{
  // xlog_info("    >>> func:%s() is called.\n", __func__);
  for (int i = 0; i < progHdrCnt; i++)
  {
    ppElf64ProgHeaders[i] = parseElf64ProgHeader(pData + i * progHdrSize, progHdrSize);
  }
  return;
}

// 4.ElfSectBodys
int parse_process(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_interp(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_note_gnu_property(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_note_gnu_build(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_note_ABI_tag(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_note_gnu_build_id(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_gnu_hash(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_dynsym(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_dynstr(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_gnu_version(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_gnu_version_r(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_rela_dyn(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_rela_plt(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_init(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_plt(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_plt_got(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_plt_sec(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_text(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_fini(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_rodata(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_eh_frame_hdr(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_eh_frame(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_init_array(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_fini_array(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_dynamic(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_got(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_got_plt(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_data(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_bss(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_comment(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_debug_aranges(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_debug_info(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_debug_abbrev(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_debug_line(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_debug_str(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_debug_line_str(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_debug_rnglists(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_symtab(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_strtab(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);
int parse_sect_shstrtab(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader);

// int parse_process               (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_interp           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_note_gnu_property(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_note_gnu_build   (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_note_ABI_tag     (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_note_gnu_build_id(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_gnu_hash         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_dynsym           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_dynstr           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_gnu_version      (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_gnu_version_r    (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_rela_dyn         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_rela_plt         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_init             (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_plt              (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_plt_got          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_plt_sec          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_text             (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_fini             (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_rodata           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_eh_frame_hdr     (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_eh_frame         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_init_array       (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_fini_array       (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_dynamic          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_got              (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_got_plt          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_data             (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_bss              (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_comment          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_debug_aranges    (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_debug_info       (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_debug_abbrev     (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_debug_line       (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_debug_str        (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_debug_line_str   (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_debug_rnglists   (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_symtab           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_strtab           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
// int parse_sect_shstrtab         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}

struct S_Elf64_SectFunc_t
{
  // int                i_index;
  char *pstr_name;
  int (*pfunc_process)(int, char *, unsigned char *, int, Elf64_Shdr *);
};

// 控制节数据解析顺序
struct S_Elf64_SectSeq_t
{
  // int                  i_index;
  const char *pstr_name;
  // int (*pfunc_process)(int, char*, unsigned char*, int, Elf64_Shdr*);
  // int (*)(int, char*, unsigned char*, int, Elf64_Shdr*) pfunc_process;//ref
};

struct S_Elf64_SectFunc_t sect_funcs[] = {
    {".interp", parse_sect_interp},
    {".note.gnu.property", parse_sect_note_gnu_property},
    {".note.gnu.build", parse_sect_note_gnu_build},
    {".note.ABI-tag", parse_sect_note_ABI_tag},
    {".note.gnu.build-id", parse_sect_note_gnu_build_id},
    {".gnu.hash", parse_sect_gnu_hash},
    {".dynsym", parse_sect_dynsym},
    {".dynstr", parse_sect_dynstr},
    {".gnu.version", parse_sect_gnu_version},
    {".gnu.version_r", parse_sect_gnu_version_r},
    {".rela.dyn", parse_sect_rela_dyn},
    {".rela.plt", parse_sect_rela_plt},
    {".init", parse_sect_init},
    {".plt", parse_sect_plt},
    {".plt.got", parse_sect_plt_got},
    {".plt.sec", parse_sect_plt_sec},
    {".text", parse_sect_text},
    {".fini", parse_sect_fini},
    {".rodata", parse_sect_rodata},
    {".eh_frame_hdr", parse_sect_eh_frame_hdr},
    {".eh_frame", parse_sect_eh_frame},
    {".init_array", parse_sect_init_array},
    {".fini_array", parse_sect_fini_array},
    {".dynamic", parse_sect_dynamic},
    {".got", parse_sect_got},
    {".got.plt", parse_sect_got_plt},
    {".data", parse_sect_data},
    {".bss", parse_sect_bss},
    {".comment", parse_sect_comment},
    {".debug_aranges", parse_sect_debug_aranges},
    {".debug_info", parse_sect_debug_info},
    {".debug_abbrev", parse_sect_debug_abbrev},
    {".debug_line", parse_sect_debug_line},
    {".debug_str", parse_sect_debug_str},
    {".debug_line_str", parse_sect_debug_line_str},
    {".debug_rnglists", parse_sect_debug_rnglists},
    {".symtab", parse_sect_symtab},
    {".strtab", parse_sect_strtab},
    {".shstrtab", parse_sect_shstrtab},
    {NULL, NULL}};

struct S_Elf64_SectSeq_t sect_run_seqs[] =
    {
#if 1 // 测试完的节section
        {".shstrtab"},
        {".strtab"},
        {".dynstr"},
        {".debug_str"},
        {".interp"},
        {".init_array"},
        {".fini_array"},
        {".got"},
        {".init"},
        {".text"},
        {".fini"},
        {".plt"},
        {".plt.got"},
        {".plt.sec"},
        {".data"},
        {".bss"},
        {".rodata"},
        {".comment"},
        // 四个关联表section
        {".dynsym"},
        {".dynamic"},
        {".symtab"},
        {".rela.dyn"},
        {".rela.plt"},
#else // 测试中的节section

#endif

#if 1 // 待测试的节section
        {".got.plt"},
        {".eh_frame_hdr"},
        {".eh_frame"},
        {".gnu.hash"},
        {".gnu.version"},
        {".gnu.version_r"},
        {".note.ABI-tag"},
        {".note.gnu.build-id"},
        {".note.gnu.property"},
        {".debug_aranges"},
        {".debug_info"},
        {".debug_abbrev"},
        {".debug_line"},
#endif
        {NULL}};

void parseElf64SectBody(int idx, char *pSectName, uint8_t *pSectData, uint32_t shBodySize, Elf64_Shdr *pElf64SectHeader)
{
  xlog_info("    >>> func:%s(idx=[%d], %p, %d, \"%s\", %p) is called.\n", __func__, idx, pSectData, shBodySize, pSectName, pElf64SectHeader);
  // xhexdump(pSectData, (shBodySize<16*3 ? shBodySize : 16*3));

  // 基于不同的类型调用对应的节分析函数
  char *pName = (char *)pSectName;
  int (*pfunc_process)(int, char *, unsigned char *, int, Elf64_Shdr *);
  pfunc_process = parse_process;

  for (int i = 0; i < (sizeof(sect_funcs) / sizeof(struct S_Elf64_SectFunc_t)); i++)
  {
    if (pName == NULL || sect_funcs[i].pstr_name == NULL)
    {
      continue;
    }

    if (strcmp(pName, sect_funcs[i].pstr_name) == 0)
    {
      pfunc_process = sect_funcs[i].pfunc_process;
      break;
    }
  }

  pfunc_process(idx, (char *)pName, pSectData, shBodySize, pElf64SectHeader);

  xlog_info("    <<< func:%s(idx=[%d], %p, %d, \"%s\", %p) is called.\n", __func__, idx, pSectData, shBodySize, pSectName, pElf64SectHeader);

  return;
}

void parseElf64SectBodys(uint8_t *pElfData, char *pSectNames, uint64_t sectHdrCnt, Elf64_Shdr **ppElf64SectHeaders)
{
  xlog_info("    >>> func:%s(%p, %p) is called.\n", __func__, pElfData, ppElf64SectHeaders);
  for (int i = 0; i < sectHdrCnt; i++)
  {
    Elf64_Shdr *pElf64SectHeader = ppElf64SectHeaders[i];
    // printf("    ====> section[%02d] name = \"%s\";  ===========>>\n", i, pSectNames+pElf64SectHeader->sh_name);
    // xhexdump(pElfData+pElf64SectHeader->sh_offset, (pElf64SectHeader->sh_size<16*2 ? pElf64SectHeader->sh_size : 16*2));

    parseElf64SectBody(i, pSectNames + pElf64SectHeader->sh_name, pElfData + pElf64SectHeader->sh_offset, pElf64SectHeader->sh_size, pElf64SectHeader);
  }

  xlog_info("    <<< func:%s(%p, %p) is called.\n", __func__, pElfData, ppElf64SectHeaders);
  return;
}

void parseElf64SectBodysEx(uint8_t *pElfData, char *pSectNames, uint64_t sectHdrCnt, Elf64_Shdr **ppElf64SectHeaders)
{
  // sect_run_seqs 指定节数据的分析顺序
  //{"","",""}; ->节数据对应的名？-> sect_funcs-> 找到名字与函数的对应关系；
  for (int i = 0; i < (sizeof(sect_run_seqs) / sizeof(struct S_Elf64_SectSeq_t)); i++)
  {
    if (sect_run_seqs[i].pstr_name == NULL)
    {
      break;
    }

    xlog_info("    >> func{%s:(%05d)} sect_run_seqs[%d]={\"%s\"}.\n", __func__, __LINE__, i, sect_run_seqs[i].pstr_name);
    for (int j = 0; i < sectHdrCnt; j++) // 查表；
    {
      if (ppElf64SectHeaders[j] == NULL)
        break;

      char *pSectName = pSectNames + ppElf64SectHeaders[j]->sh_name;
      // xlog_info("      >> func{%s:(%05d)} sect_run_seqs[%d]={\"%s\"}, pSectName={\"%-20s\"}.\n",
      //				__func__, __LINE__, i, sect_run_seqs[i].pstr_name, pSectName);

      if (strcmp(sect_run_seqs[i].pstr_name, pSectName) == 0)
      {
        parseElf64SectBody(j,
                           pSectNames + ppElf64SectHeaders[j]->sh_name,
                           pElfData + ppElf64SectHeaders[j]->sh_offset,
                           ppElf64SectHeaders[j]->sh_size,
                           ppElf64SectHeaders[j]);
        break;
      }
    }

    xlog_info("    << func{%s:(%05d)} sect_run_seqs[%d]={\"%s\"}.\n\n", __func__, __LINE__, i, sect_run_seqs[i].pstr_name);
  }
}

//==========================================================================
// 测试输出，指定地址的数据以指针的方式显示
void DumpPtr2Str(unsigned char *pDataStart, unsigned int iCnt, unsigned int iPtrMaxCnt)
{
  xlog_info("          ===========================================================================\n");

  for (unsigned int i = 0, j = 0; i < iPtrMaxCnt && j < iCnt; i++)
  {
    if (*(char *)pDataStart == '\0')
    {
      j++;
      pDataStart++;

      if (*(char *)pDataStart == 0xD || *(char *)pDataStart == 0xF)
      {
        break;
      }
    }

    xlog_info("          >> ptr[%03d]=%016p; str={\"%-36s\"};\n", i, pDataStart, (char *)pDataStart);

    if (*(char *)pDataStart == '\0')
    {
      break;
    }

    while (*(char *)pDataStart != '\0')
    {
      j++;
      pDataStart++;
    }
  }

  xlog_info("          ===========================================================================\n");
  xlog_info("\n");

  return;
}

// 测试输出，指定地址的数据以指针的方式显示
void DumpPtr(unsigned char *pDataStart, unsigned int iPtrCnt)
{
  void **ppVoidPtr = (void **)pDataStart;
  xlog_info("          ===============================================\n");
  for (unsigned int i = 0; i < iPtrCnt; i++)
  {
    xlog_info("          >> ptr[%03d](%p) = %016p;\n", i, ppVoidPtr + i, *(ppVoidPtr + i));
  }
  xlog_info("          ===============================================\n");
  xlog_info("\n");

  return;
}


int try_disa_isdn(char *name, unsigned char *pData, int iLen)
{
  xlog_info("    >>>>> func:\e[32m{%s(sect:\"%s\", %p, %d)}\e[0m is call. @line(%05d)\n", __func__, name, pData, iLen, __LINE__);
  // xhexdump(pData, iLen<16*10? iLen:16*10);

  // to be continue;
  xlog_info("    <<<<< func:\e[32m{%s(sect:\"%s\", %p, %d)}\e[0m is call. @line(%05d)\n", __func__, name, pData, iLen, __LINE__);
  return 0;
}

int parse_process(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  xhexdump(pData, iLen);
  return 0;
}

int parse_sect_interp(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);

  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  DumpPtr2Str(pData, iLen, 1000);

  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_note_gnu_property(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);

  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_note_gnu_build(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);

  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_note_ABI_tag(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_note_gnu_build_id(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_gnu_hash(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_dynsym(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);

  if (1)
  {
    unsigned char *pDynSymData = pData;
    Elf64_Sym **ppSymEnts = malloc(sizeof(Elf64_Sym *) * (pSectHeader->sh_size / pSectHeader->sh_entsize + 1));

    for (int i = 0; i < (pSectHeader->sh_size / pSectHeader->sh_entsize); i++)
    {
      *(ppSymEnts + i) = (Elf64_Sym *)(pDynSymData + sizeof(Elf64_Sym) * i);
    }

    elfObject.ppSymEnts = ppSymEnts;
    xhexdump(elfObject.ppSymEnts, 16 * 20);
    // DumpPtr((void*)elfObject.ppSymEnts, pSectHeader->sh_size/pSectHeader->sh_entsize+2);

    xlog_info("          ===========================================================================\n");
    xlog_info("          Symbol table '.dynsym' contains %d entries:\n", (int)(pSectHeader->sh_size / pSectHeader->sh_entsize));
    xlog_info("             Num:    Value          Size Type    Bind   Vis      Ndx  Name  NameStr\n");
    for (int i = 0; i < (pSectHeader->sh_size / pSectHeader->sh_entsize); i++)
    {
      Elf64_Sym *pSymEnt = elfObject.ppSymEnts[i];
      xlog_info("             \e[32m%03d: %016llx %5llx  %02x      %02x    %02x       %04x %04x \e[0m\n", i,
                pSymEnt->st_value,
                pSymEnt->st_size,
                (ELF64_ST_TYPE(pSymEnt->st_info)),
                (ELF64_ST_BIND(pSymEnt->st_info)),
                (ELF64_ST_VISIBILITY(pSymEnt->st_other)),
                pSymEnt->st_shndx,
                pSymEnt->st_name);
    }
    xlog_info("          ===========================================================================\n\n");
  }

  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_gnu_version(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_gnu_version_r(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_rela_dyn(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen < 16 * 10 ? iLen : 16 * 10);

  if (1)
  {
    Elf64_Rela **ppRelaEnts = malloc(sizeof(Elf64_Rela *) * (pSectHeader->sh_size / pSectHeader->sh_entsize + 1));
    unsigned char *pSecReladynBody = pData;

    for (int i = 0; i < (pSectHeader->sh_size / pSectHeader->sh_entsize); i++)
    {
      *(ppRelaEnts + i) = (Elf64_Rela *)(pSecReladynBody + sizeof(Elf64_Rela) * i);
    }

    xlog_info("          ============================================================================\n");
    xlog_info("          Relocation section '.rela.dyn' at offset ?? contains %d entries:\n", (int)(pSectHeader->sh_size / pSectHeader->sh_entsize));
    xlog_info("            Idx   Offset          Info         Type      Sym. Value Sym. Name + Addend\n");
    // for(int i=0; i<(pSectHeader->sh_size/pSectHeader->sh_entsize); i++)
    for (int i = 0; i < 20; i++)
    {
      Elf64_Rela *pRelaEnt = ppRelaEnts[i];

      xlog_info("            [%03d]\e[1m %012llx %012llx 0x%08llx      test    sym.name  + %lld\e[0m\n", i,
                pRelaEnt->r_offset,
                pRelaEnt->r_info,
                (ELF64_R_TYPE(pRelaEnt->r_info)),
                pRelaEnt->r_addend);
    }
    xlog_info("          ============================================================================\n\n");
  }

  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_rela_plt(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

// Procedure Linkage Table
int parse_sect_plt(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  try_disa_isdn(name, pData, iLen);
  xlog_info("          ===========================================================================\n");
  xlog_info(
      "          Disassembly of section .plt:                                                                     \n"
      "                                                                                                           \n"
      "          0000000000002020 <.plt>:                                                                         \n"
      "              2020:       ff 35 32 cf 00 00       push   0xcf32(%rip)   # ef58 <_GLOBAL_OFFSET_TABLE_+0x8> \n"
      "              2026:       f2 ff 25 33 cf 00 00    bnd jmp *0xcf33(%rip) # ef60 <_GLOBAL_OFFSET_TABLE_+0x10>\n"
      "              202d:       0f 1f 00                nopl   (%rax)                                            \n"
      "              2030:       f3 0f 1e fa             endbr64                                                  \n"
      "              2034:       68 00 00 00 00          push   $0x0                                              \n"
      "              2039:       f2 e9 e1 ff ff ff       bnd jmp 2020 <_init+0x20>                                \n"
      "              203f:       90                      nop                                                      \n"
      "              2040:       f3 0f 1e fa             endbr64                                                  \n"
      "              2044:       68 01 00 00 00          push   $0x1                                              \n"
      "              2049:       f2 e9 d1 ff ff ff       bnd jmp 2020 <_init+0x20>                                \n"
      "              204f:       90                      nop                                                      \n"
      "              2050:       f3 0f 1e fa             endbr64                                                  \n"
      "              2054:       68 02 00 00 00          push   $0x2                                              \n"
      "              2059:       f2 e9 c1 ff ff ff       bnd jmp 2020 <_init+0x20>                                \n"
      "              205f:       90                      nop                                                      \n"
      "              2060:       f3 0f 1e fa             endbr64                                                  \n"
      "              2064:       68 03 00 00 00          push   $0x3                                              \n"
      "              2069:       f2 e9 b1 ff ff ff       bnd jmp 2020 <_init+0x20>                                \n"
      "              206f:       90                      nop                                                      \n"
      "              2070:       f3 0f 1e fa             endbr64                                                  \n"
      "              2074:       68 04 00 00 00          push   $0x4                                              \n"
      "              2079:       f2 e9 a1 ff ff ff       bnd jmp 2020 <_init+0x20>                                \n"
      "              207f:       90                      nop                                                      \n"
      "              2080:       f3 0f 1e fa             endbr64                                                  \n"
      "              2084:       68 05 00 00 00          push   $0x5                                              \n"
      "              2089:       f2 e9 91 ff ff ff       bnd jmp 2020 <_init+0x20>                                \n"
      "              208f:       90                      nop                                                      \n"
      "              2090:       f3 0f 1e fa             endbr64                                                  \n"
      "              2094:       68 06 00 00 00          push   $0x6                                              \n"
      "              2099:       f2 e9 81 ff ff ff       bnd jmp 2020 <_init+0x20>                                \n"
      "              209f:       90                      nop                                                      \n"
      "              20a0:       f3 0f 1e fa             endbr64                                                  \n"
      "              20a4:       68 07 00 00 00          push   $0x7                                              \n"
      "              20a9:       f2 e9 71 ff ff ff       bnd jmp 2020 <_init+0x20>                                \n"
      "              20af:       90                      nop                                                      \n"
      "              20b0:       f3 0f 1e fa             endbr64                                                  \n"
      "              20b4:       68 08 00 00 00          push   $0x8                                              \n"
      "              20b9:       f2 e9 61 ff ff ff       bnd jmp 2020 <_init+0x20>                                \n"
      "              20bf:       90                      nop                                                      \n"
      "              20c0:       f3 0f 1e fa             endbr64                                                  \n"
      "              20c4:       68 09 00 00 00          push   $0x9                                              \n"
      "              20c9:       f2 e9 51 ff ff ff       bnd jmp 2020 <_init+0x20>                                \n"
      "              20cf:       90                      nop                                                      \n"
      "              20d0:       f3 0f 1e fa             endbr64                                                  \n"
      "              20d4:       68 0a 00 00 00          push   $0xa                                              \n"
      "              20d9:       f2 e9 41 ff ff ff       bnd jmp 2020 <_init+0x20>                                \n"
      "              20df:       90                      nop                                                      \n"
      "              20e0:       f3 0f 1e fa             endbr64                                                  \n"
      "              20e4:       68 0b 00 00 00          push   $0xb                                              \n"
      "              20e9:       f2 e9 31 ff ff ff       bnd jmp 2020 <_init+0x20>                                \n"
      "              20ef:       90                      nop                                                      \n"
      "              20f0:       f3 0f 1e fa             endbr64                                                  \n"
      "              20f4:       68 0c 00 00 00          push   $0xc                                              \n"
      "              20f9:       f2 e9 21 ff ff ff       bnd jmp 2020 <_init+0x20>                                \n"
      "              20ff:       90                      nop                                                      \n"
      "              2100:       f3 0f 1e fa             endbr64                                                  \n"
      "              2104:       68 0d 00 00 00          push   $0xd                                              \n"
      "              2109:       f2 e9 11 ff ff ff       bnd jmp 2020 <_init+0x20>                                \n"
      "              210f:       90                      nop                                                      \n");
  xlog_info("          ===========================================================================\n");
  xlog_info("\n");

  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_plt_got(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("          ===========================================================================\n");
  xlog_info(
      "          Disassembly of section .plt.got:                               \n"
      "          0000000000002110 <__cxa_finalize@plt>:                         \n"
      "              2110:       f3 0f 1e fa             endbr64                \n"
      "              2114:       f2 ff 25 dd ee 00 00    bnd jmp *0xeedd(%rip)  \n"
      "              211b:       0f 1f 44 00 00          nopl   0x0(%rax,%rax,1)\n");

  xlog_info("          ===========================================================================\n");
  xlog_info("\n");
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);

  return 0;
}

int parse_sect_plt_sec(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("          ===========================================================================\n");
  xlog_info(
      "          Disassembly of section .plt.sec:                                         \n"
      "                                                                                   \n"
      "          0000000000002120 <free@plt>:                                             \n"
      "              2120:       f3 0f 1e fa             endbr64                          \n"
      "              2124:       f2 ff 25 3d ee 00 00    bnd jmp QWORD PTR [rip+0xee3d]   \n"
      "              212b:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n"
      "                                                                                   \n"
      "          0000000000002130 <putchar@plt>:                                          \n"
      "              2130:       f3 0f 1e fa             endbr64                          \n"
      "              2134:       f2 ff 25 35 ee 00 00    bnd jmp QWORD PTR [rip+0xee35]   \n"
      "              213b:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n"
      "                                                                                   \n"
      "          0000000000002140 <puts@plt>:                                             \n"
      "              2140:       f3 0f 1e fa             endbr64                          \n"
      "              2144:       f2 ff 25 2d ee 00 00    bnd jmp QWORD PTR [rip+0xee2d]   \n"
      "              214b:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n"
      "                                                                                   \n"
      "          0000000000002150 <fread@plt>:                                            \n"
      "              2150:       f3 0f 1e fa             endbr64                          \n"
      "              2154:       f2 ff 25 25 ee 00 00    bnd jmp QWORD PTR [rip+0xee25]   \n"
      "              215b:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n"
      "                                                                                   \n"
      "          0000000000002160 <fclose@plt>:                                           \n"
      "              2160:       f3 0f 1e fa             endbr64                          \n"
      "              2164:       f2 ff 25 1d ee 00 00    bnd jmp QWORD PTR [rip+0xee1d]   \n"
      "              216b:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n"
      "                                                                                   \n"
      "          0000000000002170 <__stack_chk_fail@plt>:                                 \n"
      "              2170:       f3 0f 1e fa             endbr64                          \n"
      "              2174:       f2 ff 25 15 ee 00 00    bnd jmp QWORD PTR [rip+0xee15]   \n"
      "              217b:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n"
      "                                                                                   \n"
      "          0000000000002180 <printf@plt>:                                           \n"
      "              2180:       f3 0f 1e fa             endbr64                          \n"
      "              2184:       f2 ff 25 0d ee 00 00    bnd jmp QWORD PTR [rip+0xee0d]   \n"
      "              218b:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n"
      "                                                                                   \n"
      "          0000000000002190 <__assert_fail@plt>:                                    \n"
      "              2190:       f3 0f 1e fa             endbr64                          \n"
      "              2194:       f2 ff 25 05 ee 00 00    bnd jmp QWORD PTR [rip+0xee05]   \n"
      "              219b:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n"
      "                                                                                   \n"
      "          00000000000021a0 <calloc@plt>:                                           \n"
      "              21a0:       f3 0f 1e fa             endbr64                          \n"
      "              21a4:       f2 ff 25 fd ed 00 00    bnd jmp QWORD PTR [rip+0xedfd]   \n"
      "              21ab:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n"
      "                                                                                   \n"
      "          00000000000021b0 <strcmp@plt>:                                           \n"
      "              21b0:       f3 0f 1e fa             endbr64                          \n"
      "              21b4:       f2 ff 25 f5 ed 00 00    bnd jmp QWORD PTR [rip+0xedf5]   \n"
      "              21bb:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n"
      "                                                                                   \n"
      "          00000000000021c0 <stat@plt>:                                             \n"
      "              21c0:       f3 0f 1e fa             endbr64                          \n"
      "              21c4:       f2 ff 25 ed ed 00 00    bnd jmp QWORD PTR [rip+0xeded]   \n"
      "              21cb:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n"
      "                                                                                   \n"
      "          00000000000021d0 <vprintf@plt>:                                          \n"
      "              21d0:       f3 0f 1e fa             endbr64                          \n"
      "              21d4:       f2 ff 25 e5 ed 00 00    bnd jmp QWORD PTR [rip+0xede5]   \n"
      "              21db:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n"
      "                                                                                   \n"
      "          00000000000021e0 <fopen@plt>:                                            \n"
      "              21e0:       f3 0f 1e fa             endbr64                          \n"
      "              21e4:       f2 ff 25 dd ed 00 00    bnd jmp QWORD PTR [rip+0xeddd]   \n"
      "              21eb:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n"
      "                                                                                   \n"
      "          00000000000021f0 <__ctype_b_loc@plt>:                                    \n"
      "              21f0:       f3 0f 1e fa             endbr64                          \n"
      "              21f4:       f2 ff 25 d5 ed 00 00    bnd jmp QWORD PTR [rip+0xedd5]   \n"
      "              21fb:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n");

  xlog_info("          ===========================================================================\n");
  xlog_info("\n");
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);

  return 0;
}

int parse_sect_init(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  try_disa_isdn(name, pData, iLen);

  xlog_info("          ===========================================================================\n");
  xlog_info("          Disassembly of section .init:                                            \n");
  xlog_info("          0000000000002000 <_init>:                                                \n");
  xlog_info("              2000:       f3 0f 1e fa             endbr64                          \n");
  xlog_info("              2004:       48 83 ec 08             sub    rsp,0x8                   \n");
  xlog_info("              2008:       48 8b 05 d9 bf 00 00    mov    rax,QWORD PTR [rip+0xbfd9]\n");
  xlog_info("              200f:       48 85 c0                test   rax,rax                   \n");
  xlog_info("              2012:       74 02                   je     2016 <_init+0x16>         \n");
  xlog_info("              2014:       ff d0                   call   rax                       \n");
  xlog_info("              2016:       48 83 c4 08             add    rsp,0x8                   \n");
  xlog_info("              201a:       c3                      ret                              \n");
  xlog_info("          ===========================================================================\n");
  xlog_info("\n");
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_text(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, 16 * 20);
  try_disa_isdn(name, pData, iLen);

  xlog_info("          ===========================================================================\n");
  xlog_info(
      "          Disassembly of section .text:                                                    \n"
      "                                                                                           \n"
      "          0000000000002200 <_start>:                                                       \n"
      "              2200:       f3 0f 1e fa             endbr64                                  \n"
      "              2204:       31 ed                   xor    ebp,ebp                           \n"
      "              2206:       49 89 d1                mov    r9,rdx                            \n"
      "              2209:       5e                      pop    rsi                               \n"
      "              220a:       48 89 e2                mov    rdx,rsp                           \n"
      "              220d:       48 83 e4 f0             and    rsp,0xfffffffffffffff0            \n"
      "              2211:       50                      push   rax                               \n"
      "              2212:       54                      push   rsp                               \n"
      "              2213:       45 31 c0                xor    r8d,r8d                           \n"
      "              2216:       31 c9                   xor    ecx,ecx                           \n"
      "              2218:       48 8d 3d c6 36 00 00    lea    rdi,[rip+0x36c6]                  \n"
      "              221f:       ff 15 b3 bd 00 00       call   QWORD PTR [rip+0xbdb3]            \n"
      "              2225:       f4                      hlt                                      \n"
      "              2226:       66 2e 0f 1f 84 00 00    cs nop WORD PTR [rax+rax*1+0x0]          \n"
      "              222d:       00 00 00                                                         \n"
      "                                                                                           \n"
      "          0000000000002230 <deregister_tm_clones>:                                         \n"
      "              2230:       48 8d 3d 69 c0 00 00    lea    rdi,[rip+0xc069]                  \n"
      "              2237:       48 8d 05 62 c0 00 00    lea    rax,[rip+0xc062]                  \n"
      "              223e:       48 39 f8                cmp    rax,rdi                           \n"
      "              2241:       74 15                   je     2258 <deregister_tm_clones+0x28>  \n"
      "              2243:       48 8b 05 96 bd 00 00    mov    rax,QWORD PTR [rip+0xbd96]        \n"
      "              224a:       48 85 c0                test   rax,rax                           \n"
      "              224d:       74 09                   je     2258 <deregister_tm_clones+0x28>  \n"
      "              224f:       ff e0                   jmp    rax                               \n"
      "              2251:       0f 1f 80 00 00 00 00    nop    DWORD PTR [rax+0x0]               \n"
      "              2258:       c3                      ret                                      \n"
      "              2259:       0f 1f 80 00 00 00 00    nop    DWORD PTR [rax+0x0]               \n"
      "                                                                                           \n"
      "          0000000000002260 <register_tm_clones>:                                           \n"
      "              2260:       48 8d 3d 39 c0 00 00    lea    rdi,[rip+0xc039]                  \n"
      "              2267:       48 8d 35 32 c0 00 00    lea    rsi,[rip+0xc032]                  \n"
      "              226e:       48 29 fe                sub    rsi,rdi                           \n"
      "              2271:       48 89 f0                mov    rax,rsi                           \n"
      "              2274:       48 c1 ee 3f             shr    rsi,0x3f                          \n"
      "              2278:       48 c1 f8 03             sar    rax,0x3                           \n"
      "              227c:       48 01 c6                add    rsi,rax                           \n"
      "              227f:       48 d1 fe                sar    rsi,1                             \n"
      "              2282:       74 14                   je     2298 <register_tm_clones+0x38>    \n"
      "              2284:       48 8b 05 65 bd 00 00    mov    rax,QWORD PTR [rip+0xbd65]        \n"
      "              228b:       48 85 c0                test   rax,rax                           \n"
      "              228e:       74 08                   je     2298 <register_tm_clones+0x38>    \n"
      "              2290:       ff e0                   jmp    rax                               \n"
      "              2292:       66 0f 1f 44 00 00       nop    WORD PTR [rax+rax*1+0x0]          \n"
      "              2298:       c3                      ret                                      \n"
      "              2299:       0f 1f 80 00 00 00 00    nop    DWORD PTR [rax+0x0]               \n");
  xlog_info("\n");
  xlog_info("              ... ...\n");
  xlog_info("              ... ...\n");
  xlog_info("\n");
  xlog_info("          ===========================================================================\n");
  xlog_info("\n");
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_fini(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  try_disa_isdn(name, pData, iLen);
  xlog_info("          ===========================================================================\n");
  xlog_info("          Disassembly of section .fini:                         \n");
  xlog_info("          00000000000057cc <_fini>:                             \n");
  xlog_info("              57cc:       f3 0f 1e fa             endbr64       \n");
  xlog_info("              57d0:       48 83 ec 08             sub    rsp,0x8\n");
  xlog_info("              57d4:       48 83 c4 08             add    rsp,0x8\n");
  xlog_info("              57d8:       c3                      ret           \n");
  xlog_info("          ===========================================================================\n");
  xlog_info("\n");
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_rodata(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen < 16 * 10 ? iLen : 16 * 10);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_eh_frame_hdr(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_eh_frame(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_init_array(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  DumpPtr(pData, iLen / 8);

  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_fini_array(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  DumpPtr(pData, iLen / 8);

  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_dynamic(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);

  if (1)
  {
    Elf64_Dyn **ppDynEnts = malloc((sizeof(Elf64_Dyn *)) * (pSectHeader->sh_size / pSectHeader->sh_entsize + 2));
    unsigned char *pSecDynBody = pData;

    for (int i = 0; i < (pSectHeader->sh_size / pSectHeader->sh_entsize); i++)
    {
      *(ppDynEnts + i) = (Elf64_Dyn *)(pSecDynBody + sizeof(Elf64_Dyn) * i);
    }

    xlog_info("          Dynamic section at offset ? contains %d entries:\n", (int)(pSectHeader->sh_size / pSectHeader->sh_entsize));
    xlog_info("               Tag                 Type                Name                Value\n");

    for (int i = 0; i < (pSectHeader->sh_size / pSectHeader->sh_entsize); i++)
    {
      Elf64_Dyn *pDynEnt = ppDynEnts[i];

      xlog_info("          [%02d]\e[1m 0x%016llx  0x????????          0x%016llx  0x%016llx\e[0m\n",
                i,
                pDynEnt->d_tag,
                // 0,
                pDynEnt->d_un.d_val,
                pDynEnt->d_un.d_ptr);
    }
  }

  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

// Global Offset Table
int parse_sect_got(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  DumpPtr(pData, iLen / 8);
  // to be continue

  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

//////////////////////////////////////////////////////////////////////////
//.got:0000000000010F50 ; ===========================================================================
//.got:0000000000010F50
//.got:0000000000010F50 ; Segment type: Pure data
//.got:0000000000010F50 ; Segment permissions: Read/Write
//.got:0000000000010F50 _got            segment qword public 'DATA' use64
//.got:0000000000010F50                 assume cs:_got
//.got:0000000000010F50                 ;org 10F50h
//.got:0000000000010F50 _GLOBAL_OFFSET_TABLE_ dq offset _DYNAMIC
//.got:0000000000010F58 qword_10F58     dq 0                    ; DATA XREF: sub_2020↑r
//.got:0000000000010F60 qword_10F60     dq 0                    ; DATA XREF: sub_2020+6↑r
//.got:0000000000010F68 free_ptr        dq offset free          ; DATA XREF: _free+4↑r
//.got:0000000000010F70 putchar_ptr     dq offset putchar       ; DATA XREF: _putchar+4↑r
//.got:0000000000010F78 puts_ptr        dq offset puts          ; DATA XREF: _puts+4↑r
//.got:0000000000010F80 fread_ptr       dq offset fread         ; DATA XREF: _fread+4↑r
//.got:0000000000010F88 fclose_ptr      dq offset fclose        ; DATA XREF: _fclose+4↑r
//.got:0000000000010F90 __stack_chk_fail_ptr dq offset __stack_chk_fail
//.got:0000000000010F90                                         ; DATA XREF: ___stack_chk_fail+4↑r
//.got:0000000000010F98 printf_ptr      dq offset printf        ; DATA XREF: _printf+4↑r
//.got:0000000000010FA0 __assert_fail_ptr dq offset __assert_fail
//.got:0000000000010FA0                                         ; DATA XREF: ___assert_fail+4↑r
//.got:0000000000010FA8 calloc_ptr      dq offset calloc        ; DATA XREF: _calloc+4↑r
//.got:0000000000010FB0 strcmp_ptr      dq offset strcmp        ; DATA XREF: _strcmp+4↑r
//.got:0000000000010FB8 stat_ptr        dq offset stat_0        ; DATA XREF: _stat+4↑r
//.got:0000000000010FC0 vprintf_ptr     dq offset vprintf       ; DATA XREF: _vprintf+4↑r
//.got:0000000000010FC8 fopen_ptr       dq offset fopen         ; DATA XREF: _fopen+4↑r
//.got:0000000000010FD0 __ctype_b_loc_ptr dq offset __ctype_b_loc
//.got:0000000000010FD0                                         ; DATA XREF: ___ctype_b_loc+4↑r
//.got:0000000000010FD8 __libc_start_main_ptr dq offset __libc_start_main
//.got:0000000000010FD8                                         ; DATA XREF: _start+1F↑r
//.got:0000000000010FE0 _ITM_deregisterTMCloneTable_ptr dq offset _ITM_deregisterTMCloneTable
//.got:0000000000010FE0                                         ; DATA XREF: deregister_tm_clones+13↑r
//.got:0000000000010FE8 __gmon_start___ptr dq offset __gmon_start__
//.got:0000000000010FE8                                         ; DATA XREF: _init_proc+8↑r
//.got:0000000000010FF0 _ITM_registerTMCloneTable_ptr dq offset _ITM_registerTMCloneTable
//.got:0000000000010FF0                                         ; DATA XREF: register_tm_clones+24↑r
//.got:0000000000010FF8 __cxa_finalize_ptr dq offset __imp___cxa_finalize
//.got:0000000000010FF8                                         ; DATA XREF: __cxa_finalize+4↑r
//.got:0000000000010FF8                                         ; __do_global_dtors_aux+E↑r
//.got:0000000000010FF8 _got            ends
//.got:0000000000010FF8
//////////////////////////////////////////////////////////////////////////

int parse_sect_got_plt(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_data(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_bss(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_comment(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_debug_aranges(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_debug_info(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_debug_abbrev(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_debug_line(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_debug_str(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  DumpPtr2Str(pData, iLen, 1000);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_debug_line_str(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_debug_rnglists(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_symtab(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);

  xhexdump(pData, 16 * 10);
  if (1)
  {
    unsigned char *pSymTabData = pData;
    Elf64_Sym **ppSymEnts = malloc((sizeof(Elf64_Sym *)) * (pSectHeader->sh_size / pSectHeader->sh_entsize + 1));
    for (int i = 0; i < (pSectHeader->sh_size / pSectHeader->sh_entsize); i++)
    {
      Elf64_Sym *pSymEnt = (Elf64_Sym *)(pSymTabData + sizeof(Elf64_Sym) * i);
      *(ppSymEnts + i) = pSymEnt;
    }

    xlog_info("\n");
    xlog_info("          =================================================================\n");
    xlog_info("          Symbol table '.symtab' contains %d entries:\n", (int)(pSectHeader->sh_size / pSectHeader->sh_entsize));
    xlog_info("             Num:    Value  Size Type    Bind   Vis      Ndx  Name  NameStr\n");
    for (int i = 0; i < 10; i++)
    {
      Elf64_Sym *pSymEnt = ppSymEnts[i];
      xlog_info("             \e[1m%03d: %8llx %5lld  %02x      %02x    %02x       %04x %04x  %s\e[0m\n", i,
                pSymEnt->st_value,
                pSymEnt->st_size,
                (ELF64_ST_TYPE(pSymEnt->st_info)),
                (ELF64_ST_BIND(pSymEnt->st_info)),
                (ELF64_ST_VISIBILITY(pSymEnt->st_other)),
                pSymEnt->st_shndx,
                pSymEnt->st_name,
                "tempstr");
    }
    xlog_info("          =================================================================\n\n");
  }

  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_dynstr(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  DumpPtr2Str(pData, iLen, 1000);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_strtab(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);
  DumpPtr2Str(pData, iLen, 1000);
  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

int parse_sect_shstrtab(int idx, char *name, unsigned char *pData, int iLen, Elf64_Shdr *pSectHeader)
{
  xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  printElf64SectHeader(pSectHeader);
  xhexdump(pData, iLen);

  printf("          ========================================================\n\n");
  // DumpPtr2Str(pData, iLen, 2000);

  for (int i = 0; i < elfObject.pElf64Header->e_shnum; i++)
  {
    printf("          ==> sh[%02d].name(%p) = \"%s\".\n", i, elfObject.ppElf64SHNames[i], elfObject.ppElf64SHNames[i]);
  }
  printf("          ========================================================\n\n");

  xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n",
            __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
  return 0;
}

// 5.ElfProgBodys ///////////////////////////////////////////////////////////////////
void parseElf64ProgBody(int idx, const uint8_t *const pProgData, uint32_t pgBodySize, Elf64_Phdr *pElf64ProgHeader)
{
  xlog_info("      >>> func:%s(idx=[%02d], %p, %6d, %p) is called.\n", __func__, idx, pProgData, pgBodySize, pElf64ProgHeader);
  // xhexdump(pProgData, (pgBodySize<16*20 ? pgBodySize : 16*20));
  // printElf64ProgHeader(pElf64ProgHeader);

  return;
}

void parseElf64ProgBodys(const uint8_t *const pElfData, uint64_t progHdrCnt, Elf64_Phdr **ppElf64ProgHeaders)
{
  xlog_info("    >>> func:%s(%p, %d, %p) is called.\n", __func__, pElfData, progHdrCnt, ppElf64ProgHeaders);

  for (int i = 0; i < progHdrCnt; i++)
  {
    Elf64_Phdr *pElf64ProgHeader = ppElf64ProgHeaders[i];
    parseElf64ProgBody(i, pElfData + pElf64ProgHeader->p_offset, pElf64ProgHeader->p_filesz, pElf64ProgHeader);
  }

  return;
}

void *parseElfData(uint8_t *pElfData, int iElfDataLen)
{
  xlog_info("    >>> func:%s(%p, %d) is called.\n", __func__, pElfData, iElfDataLen);

  elfObject.pElfData = pElfData;
  elfObject.iElfDataLen = iElfDataLen;

  // 1.Elf Header
  elfObject.pElf64Header = parseElf64Header(pElfData, sizeof(Elf64_Ehdr));
  // printElf64Header(elfObject.pElf64Header);

  // 2.ElfSectHeaders
  elfObject.ppElf64SectHeaders = calloc((elfObject.pElf64Header->e_shnum + 1), sizeof(Elf64_Shdr *));
  elfObject.ppElf64SHNames = calloc((elfObject.pElf64Header->e_shnum + 1), sizeof(char *));

  //?TBC
  parseElf64SectHeaders(pElfData + elfObject.pElf64Header->e_shoff, elfObject.pElf64Header->e_shnum, elfObject.pElf64Header->e_shentsize, elfObject.ppElf64SectHeaders);

  //===================================================================
  Elf64_Shdr *pElf64SectHeader_Name = elfObject.ppElf64SectHeaders[elfObject.pElf64Header->e_shstrndx];
  elfObject.pElf64SHName = (char *)(pElfData + pElf64SectHeader_Name->sh_offset);

  for (int i = 0; i < elfObject.pElf64Header->e_shnum; i++)
  {
    char *pshName = elfObject.pElf64SHName + elfObject.ppElf64SectHeaders[i]->sh_name;
    elfObject.ppElf64SHNames[i] = pshName;
  }
  //===================================================================
  // xhexdump(elfObject.pElf64SHName, pElf64SectHeader_Name->sh_size);
  //
  // printf("          ========================================================\n");
  // for(int i=0; i<elfObject.pElf64Header->e_shnum; i++)
  //{
  //	printf("          ==> sh[%02d].name(off:%3d) = \"%s\".\n", i, elfObject.ppElf64SectHeaders[i]->sh_name, elfObject.ppElf64SHNames[i]);
  //}
  // printf("          ========================================================\n\n");

  // for(int i=0; i<elfObject.pElf64Header->e_shnum; i++)
  //{
  //	printf("          ==> sh[%02d].name = \"%s\".\n", i, elfObject.ppElf64SHNames[i]);
  // }
  // printf("          ========================================================\n\n");

  // printElf64SectHeaders0();
  // printElf64SectHeaders1();
  // printElf64SectHeaders(elfObject.ppElf64SectHeaders, elfObject.pElf64Header->e_shnum);

  // 3.ElfProgHeaders
  elfObject.ppElf64ProgHeaders = calloc((elfObject.pElf64Header->e_phnum + 1), sizeof(Elf64_Phdr *));
  parseElf64ProgHeaders(
      pElfData + elfObject.pElf64Header->e_phoff, //
      elfObject.pElf64Header->e_phnum,
      elfObject.pElf64Header->e_phentsize,
      elfObject.ppElf64ProgHeaders);
  printf("\n");
  // printElf64ProgHeaders0();
  // printElf64ProgHeaders(elfObject.ppElf64ProgHeaders, elfObject.pElf64Header->e_phnum);

  // 4.ElfSectBodys
  // parseElf64SectBodys(elfObject.pElfData, elfObject.pElf64SHName, elfObject.pElf64Header->e_shnum, elfObject.ppElf64SectHeaders);
  parseElf64SectBodysEx(elfObject.pElfData, elfObject.pElf64SHName, elfObject.pElf64Header->e_shnum, elfObject.ppElf64SectHeaders);

  // 5.ElfProgBodys
  // printElf64ProgHeaders(elfObject.ppElf64ProgHeaders, elfObject.pElf64Header->e_phnum);
  // parseElf64ProgBodys(elfObject.pElfData, elfObject.pElf64Header->e_phnum, elfObject.ppElf64ProgHeaders);

  return NULL;
}

void loadElf2Process()
{
  xlog_info("    >>> func:%s() is called.\n", __func__);
  return;
}

void relResource()
{
  xlog_info("    >>> func:%s() is called.\n", __func__);
  free(elfObject.ppElf64ProgHeaders);
  free(elfObject.ppElf64SHNames);
  free(elfObject.ppElf64SectHeaders);
  free(elfObject.pElfData);
  return;
}

int myrelf_main(int argc, const char *const argv[])
{
  xlog_info("   >>>> func:%s(%d, %p) entry. ==> >>\n", __func__, argc, argv);
  int iret = 0;
  do
  {
    // 0.确认目标ELF文件名和路径;
    char const *const pElfFileName = argv[0];
    xlog_info("    >>> pElfFileName = {\"%s\"};\n", pElfFileName);

    // 1.从ELF文件中取得ELF数据;
    int iElfDataLen = 0;
    uint8_t *pElfData = getDataFromElfFile(pElfFileName, &iElfDataLen);
    // xhexdump(pElfData, 16*30+3);

    // 2.分析ELF数据;
    parseElfData(pElfData, iElfDataLen);

    // 3.模拟加载ELF数据成为进程;
    loadElf2Process();

    // 4.释放资源;
    relResource();

    // 5.退出;
    // ret;
  } while (0);

  xlog_info("   >>>> func:%s() quit. <== <<\n", __func__);
  return iret;
}

#define x_lnx 1
#if x_lnx
void __attribute__((constructor)) before_main_func(void)
{
  xlog_info("\e[1;32m################################################{"
            "}##################################################\e[0m\n");
  xlog_info("  \e[1;31m#====>>>>\e[0m\n");
  xlog_info("  >> func{%s:(%05d)@(%s)} is call .\n", __func__, __LINE__, __FILE__);
  return;
}

void __attribute__((destructor)) after_main_func(void)
{
  xlog_info("  >> func{%s:(%05d)@(%s)} is call .\n", __func__, __LINE__, __FILE__);
  xlog_info("  \e[1;31m#<<<<====\e[0m\n");
  return;
}

void my_init01(void) __attribute__((constructor));
void my_init02(void) __attribute__((constructor));
void my_init03(void) __attribute__((constructor));

void my_init02(void)
{
  xlog_info("  \e[1;31m#====>>>>\e[0m\n");
  xlog_info("  >> func{%s:(%05d)@(%s)} is call .\n", __func__, __LINE__, __FILE__);
  return;
}

void my_init01(void)
{
  xlog_info("  \e[1;31m#====>>>>\e[0m\n");
  xlog_info("  >> func{%s:(%05d)@(%s)} is call .\n", __func__, __LINE__, __FILE__);
  return;
}

void my_init03(void)
{
  xlog_info("  \e[1;31m#====>>>>\e[0m\n");
  xlog_info("  >> func{%s:(%05d)@(%s)} is call .\n", __func__, __LINE__, __FILE__);
  return;
}

void my_fini01(void) __attribute__((destructor));
void my_fini02(void) __attribute__((destructor));
void my_fini03(void) __attribute__((destructor));

void my_fini01(void)
{
  xlog_info("  >> func{%s:(%05d)@(%s)} is call .\n", __func__, __LINE__, __FILE__);
  xlog_info("  \e[1;31m#<<<<====\e[0m\n");
  return;
}
void my_fini02(void)
{
  xlog_info("  >> func{%s:(%05d)@(%s)} is call .\n", __func__, __LINE__, __FILE__);
  xlog_info("  \e[1;31m#<<<<====\e[0m\n");
  return;
}
void my_fini03(void)
{
  xlog_info("  >> func{%s:(%05d)@(%s)} is call .\n", __func__, __LINE__, __FILE__);
  xlog_info("  \e[1;31m#<<<<====\e[0m\n");
  return;
}
#endif

// valgrind --tool=memcheck --leak-check=full --show-leak-kinds=all ./myrelf
// int main(int argc, const char* const argv[], const char* const * const penv)
int main(int argc, const char *const argv[])
{
  xlog_info("  >> the app starting ... ...\n\n");
  int iret = 0;
  do
  {
    // iret = parse_envs(penv);
    iret = parse_args(argc, argv);
    xlog_info("\n");

    iret = myrelf_main(argc, argv);
    xlog_info("\n");
  } while (0);

  xlog_info("  >> the app exit.(err=%d;ver=0.21)\n\n", iret);
  return 0;
}

#endif // #if STEPX==15
