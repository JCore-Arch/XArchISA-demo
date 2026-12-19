#ifndef STEPX
#define STEPX 7
#endif


//==================================================
#if STEPX == 7 //进一步分析ELF Section Header
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <assert.h>
#include <ctype.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stdlib.h>

int my_printf(const char *format, ... )
{
	va_list args;
	va_start(args, format);
	int iret = vprintf(format, args);
	va_end(args);
	return iret;
}

//增加变长参数函数;
#define xlog_info(...) do{my_printf(__VA_ARGS__);}while(0)
//#define xlog_info(...)  do{printf(__VA_ARGS__);}while(0)

void xhexdump(const void* const pData, int iNum)
{
	xlog_info("    =>> func:%s(%p, %d) is called. @line(%d)\n", __func__, pData, iNum, __LINE__);
	const uint8_t* const pHexData = pData;
	assert(pHexData != NULL);
	assert(iNum>=0 && iNum<16*100000);
	xlog_info("    =================================================================================\n");
	xlog_info("    0x%012x", pHexData);
	xlog_info(                  "|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|\n");
	xlog_info("        //---------------------------------------------------------------------------\n");

	int iCow = (iNum%16==0) ? (iNum/16) : (iNum/16+1);
	for(int i=0; i<iCow; i++)
	{
		xlog_info("        //%08x|", i*16);

		xlog_info("\e[32m");
		for(int j=0; j<8; j++)
		{
			if((i*16+j)<iNum)
				xlog_info("%02x ", pHexData[i*16+j]);
			else
				xlog_info("   ");
		}

		for(int j=8; j<16; j++)
		{
			if((i*16+j)<iNum)
				xlog_info(" %02x", pHexData[i*16+j]);
			else
				xlog_info("   ");
		}
		xlog_info("\e[0m");

		xlog_info("|");
		for(int j=0; j<16; j++)
		{
			if((i*16+j)<iNum)
			{
				uint8_t show_c =  pHexData[i*16+j];
				do{
					if(isalpha(show_c)) break;
					if(isdigit(show_c)) break;
					if(ispunct(show_c)) break;
					if(show_c == 0x20 ) break;
					if(show_c == 0x0  ) break;
					show_c = '.';
				}while(0);

				if(show_c == 0x0)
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
	xlog_info("        //===========================================================================\n");
	xlog_info("\n");
	return ;
}

int parse_args(int argc, const char* const argv[])
{
	xlog_info("  >> func:%s(%d, %p) entry. ==> >>\n", __func__, argc, argv);
	for(int i=0; i<argc; i++)
	{
		xlog_info("   ==> (%p)argv[%02d] = {\"%s\"};\n", argv[i], i, argv[i]);
	}

	xlog_info("  >> func:%s() quit. <== <<\n", __func__);

	return 0;
}

int parse_envs(const char* const * const penv)
{
	xlog_info("  >> func:%s(%p) entry. ==> >>\n", __func__, penv);
	for(int i=0; penv[i]!=NULL && i<5; i++)
	{
		xlog_info("   ==> (%p)penv[%02d] = {\"%s\"};\n", *(penv+i), i, penv[i]);
	}

	xlog_info("  >> func:%s() quit. <== <<\n", __func__);

	return 0;
}

uint8_t* getDataFromElfFile(const char* pElfFileName, int* piElfFileLen)
{
	xlog_info("    >>> func:%s(%p, %p) is called.\n", __func__, pElfFileName, piElfFileLen);

	struct stat elf_file_stat = {0};
	//int stat(const char *file_name, struct stat *buf);
	int iret = stat(pElfFileName, &elf_file_stat);
	if(iret != -1 && elf_file_stat.st_size>0)
	{
		FILE* hFile = fopen(pElfFileName, "rb");
		if(hFile != NULL)
		{
			*piElfFileLen = elf_file_stat.st_size;

			uint8_t* pElfData = calloc((*piElfFileLen)+16, sizeof(uint8_t));
			//size_t fread(void*buffer,size_t size,size_t count,FILE* stream);
			size_t read_bytes_ok = fread(pElfData, 1, elf_file_stat.st_size, hFile);
			if(read_bytes_ok == *piElfFileLen)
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
typedef int32_t  Elf32_Sword;
typedef int64_t  Elf64_Sxword;
typedef uint16_t Elf32_Half;
typedef uint16_t Elf64_Half;

#define EI_NIDENT 16
typedef struct {
        unsigned char e_ident[EI_NIDENT];
        Elf64_Half    e_type;
        Elf64_Half    e_machine;
        Elf64_Word    e_version;
        Elf64_Addr    e_entry;
        Elf64_Off     e_phoff;
        Elf64_Off     e_shoff;
        Elf64_Word    e_flags;
        Elf64_Half    e_ehsize;
        Elf64_Half    e_phentsize;
        Elf64_Half    e_phnum;
        Elf64_Half    e_shentsize;
        Elf64_Half    e_shnum;
        Elf64_Half    e_shstrndx;
} Elf64_Ehdr;

typedef struct {
        Elf64_Word      sh_name;
        Elf64_Word      sh_type;
        Elf64_Xword     sh_flags;
        Elf64_Addr      sh_addr;
        Elf64_Off       sh_offset;
        Elf64_Xword     sh_size;
        Elf64_Word      sh_link;
        Elf64_Word      sh_info;
        Elf64_Xword     sh_addralign;
        Elf64_Xword     sh_entsize;
} Elf64_Shdr;

//1.Elf Header
void* parseElf64Header(const uint8_t* pData, int iLen)
{
	xlog_info("    >>> func:%s(%p, %d) is called.\n", __func__, pData, iLen);
	xhexdump(pData, iLen);

	return (Elf64_Ehdr*)pData;
}

//2.ElfSectHeaders
void printElf64SectHeader(const Elf64_Shdr* pShdr)
{
	printf("          typedef struct {\n");
	printf("              Elf64_Word      sh_name      = 0x%x  ;\n", pShdr->sh_name     );
	printf("              Elf64_Word      sh_type      = 0x%x  ;\n", pShdr->sh_type     );
	printf("              Elf64_Xword     sh_flags     = 0x%lx ;\n", pShdr->sh_flags    );
	printf("              Elf64_Addr      sh_addr      = 0x%lx ;\n", pShdr->sh_addr     );
	printf("              Elf64_Off       sh_offset    = 0x%lx ;\n", pShdr->sh_offset   );
	printf("              Elf64_Xword     sh_size      = 0x%lx ;\n", pShdr->sh_size     );
	printf("              Elf64_Word      sh_link      = 0x%x  ;\n", pShdr->sh_link     );
	printf("              Elf64_Word      sh_info      = 0x%x  ;\n", pShdr->sh_info     );
	printf("              Elf64_Xword     sh_addralign = 0x%lx ;\n", pShdr->sh_addralign);
	printf("              Elf64_Xword     sh_entsize   = 0x%lx ;\n", pShdr->sh_entsize  );
	printf("          } Elf64_Shdr* pShdr(%p);\n\n", pShdr);
}

void* parseElf64SectHeader(const uint8_t* const pData, uint32_t sectHdrSize)
{
	xlog_info("      >>>>> func:%s(%p, %d) is called.\n", __func__, pData, sectHdrSize);
	xhexdump(pData, sectHdrSize);
	printElf64SectHeader((Elf64_Shdr*)pData);
	return (Elf64_Shdr*)pData;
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

	return ;
}

void printElf64SectHeaders(Elf64_Shdr** ppElf64SectHeaders, uint64_t sectHdrCnt)
{
	printf("    There are 37 section headers, starting at offset 0x7f78:\n");
	printf("    Section Headers:\n");
	printf("      [idx] sh_name sh_type     sh_flags    sh_addr     sh_offset    sh_size    sh_link     sh_info     sh_addralign sh_entsize\n");

	for(int i=0; i<sectHdrCnt; i++)
	{
		Elf64_Shdr* pShdr = ppElf64SectHeaders[i];
		printf("      [%3d] 0x%04x  0x%08x  0x%08lx  0x%08lx  0x%08lx  0x%08lx  0x%08x  0x%08x  0x%08lx   0x%08lx\n",
			i, pShdr->sh_name, pShdr->sh_type, pShdr->sh_flags, pShdr->sh_addr, pShdr->sh_offset, 
			pShdr->sh_size, pShdr->sh_link, pShdr->sh_info, pShdr->sh_addralign,pShdr->sh_entsize);
	}

	printf("\n");

	return ;
}

void parseElf64SectHeaders(
	const uint8_t* const pData,
	uint64_t             sectHdrCnt,
	uint32_t             sectHdrSize,
	Elf64_Shdr**         ppElf64SectHeaders
	)
{
	xlog_info("    >>> func:%s(%p, %d, %d, %p) is called.\n", __func__, pData, sectHdrCnt, sectHdrSize, ppElf64SectHeaders);
	//xhexdump(pData, 16*20);
	//xhexdump(ppElf64SectHeaders, 16*30);

	for(int i=0; i<sectHdrCnt; i++)
	{
		ppElf64SectHeaders[i] = parseElf64SectHeader(pData+sectHdrSize*i, sectHdrSize);
	}

	xhexdump(ppElf64SectHeaders, 16*30);

	for(int i=0; i<sectHdrCnt; i++)
	{
		printElf64SectHeader(ppElf64SectHeaders[i]);
	}

	return ;
}

//3.ElfProgHeaders
void parseElf64ProgHeader()
{
	xlog_info("      >>>>> func:%s() is called.\n", __func__);
	return ;
}

void parseElf64ProgHeaders()
{
	xlog_info("    >>> func:%s() is called.\n", __func__);
	for(int i=0; i<5; i++)
	{
		parseElf64ProgHeader();
	}
	return ;
}

//4.ElfSectBodys
void parseElf64SectBodys()
{
	xlog_info("    >>> func:%s() is called.\n", __func__);
	return ;
}

//5.ElfProgBodys
void parseElf64ProgBodys()
{
	xlog_info("    >>> func:%s() is called.\n", __func__);
	return ;
}

struct S_ElfObj_t
{
	uint8_t*          pElfData;
	int               iElfDataLen;
	Elf64_Ehdr*       pElf64Header;
	Elf64_Shdr**      ppElf64SectHeaders;
};

struct S_ElfObj_t elfObject = {0};

void  printElf64Header(const Elf64_Ehdr* const pElf64Header)
{
	printf("          typedef struct {               \n");
	printf("              unsigned char e_ident[16] = { ");
	for(int i=0; i<16; i++)
	{
		printf("%02x ", pElf64Header->e_ident[i]);
	}
	printf(               "}; \n");
	printf("              Elf64_Half    e_type      = 0x%x ;\n" , pElf64Header->e_type     );
	printf("              Elf64_Half    e_machine   = 0x%x ;\n" , pElf64Header->e_machine  );
	printf("              Elf64_Word    e_version   = 0x%x ;\n" , pElf64Header->e_version  );
	printf("              Elf64_Addr    e_entry     = 0x%lx;\n",  pElf64Header->e_entry    );
	printf("              Elf64_Off     e_phoff     = 0x%lx;\n",  pElf64Header->e_phoff    );
	printf("              Elf64_Off     e_shoff     = 0x%lx;\n",  pElf64Header->e_shoff    );
	printf("              Elf64_Word    e_flags     = 0x%x ;\n" , pElf64Header->e_flags    );
	printf("              Elf64_Half    e_ehsize    = 0x%x ;\n" , pElf64Header->e_ehsize   );
	printf("              Elf64_Half    e_phentsize = 0x%x ;\n" , pElf64Header->e_phentsize);
	printf("              Elf64_Half    e_phnum     = 0x%x ;\n" , pElf64Header->e_phnum    );
	printf("              Elf64_Half    e_shentsize = 0x%x ;\n" , pElf64Header->e_shentsize);
	printf("              Elf64_Half    e_shnum     = 0x%x ;\n" , pElf64Header->e_shnum    );
	printf("              Elf64_Half    e_shstrndx  = 0x%x ;\n" , pElf64Header->e_shstrndx );
	printf("          } Elf64_Ehdr* pElf64Header(%p);\n\n", pElf64Header);

	return ;
}

void* parseElfData(uint8_t* pElfData, int iElfDataLen)
{
	xlog_info("    >>> func:%s(%p, %d) is called.\n", __func__, pElfData, iElfDataLen);

	elfObject.pElfData     = pElfData;
	elfObject.iElfDataLen  = iElfDataLen;

	//1.Elf Header
	elfObject.pElf64Header = parseElf64Header(pElfData, sizeof(Elf64_Ehdr));
	printElf64Header(elfObject.pElf64Header);

	//2.ElfSectHeaders
	elfObject.ppElf64SectHeaders = calloc((elfObject.pElf64Header->e_shnum+1), sizeof(Elf64_Shdr*));
	parseElf64SectHeaders(
						pElfData+elfObject.pElf64Header->e_shoff,
						elfObject.pElf64Header->e_shnum,
						elfObject.pElf64Header->e_shentsize,
						elfObject.ppElf64SectHeaders
						);

	//=========================================
	printElf64SectHeaders0();
	printElf64SectHeaders(elfObject.ppElf64SectHeaders, elfObject.pElf64Header->e_shnum);

	//3.ElfProgHeaders
	parseElf64ProgHeaders();

	//4.ElfSectBodys
	parseElf64SectBodys();

	//5.ElfProgBodys
	parseElf64ProgBodys();

	return NULL;
}

void loadElf2Process()
{
	xlog_info("    >>> func:%s() is called.\n", __func__);
	return ;
}

void relResource()
{
	xlog_info("    >>> func:%s() is called.\n", __func__);
	free(elfObject.ppElf64SectHeaders);
	free(elfObject.pElfData);
	return ;
}

int myrelf_main(int argc, const char* const argv[])
{
	xlog_info("   >>>> func:%s(%d, %p) entry. ==> >>\n", __func__, argc, argv);
	int iret = 0;
	do{
		//0.确认目标ELF文件名和路径;
		const char* pElfFileName = argv[0];
		xlog_info("    >>> pElfFileName = {\"%s\"};\n", pElfFileName);

		//1.从ELF文件中取得ELF数据;
		int iElfDataLen = 0;
		uint8_t* pElfData = getDataFromElfFile(pElfFileName, &iElfDataLen);
		xhexdump(pElfData, 16*30+3);

		//2.分析ELF数据;
		parseElfData(pElfData, iElfDataLen);

		//3.模拟加载ELF数据成为进程;
		loadElf2Process();

		//4.释放资源;
		relResource();

		//5.退出;
		//ret;
	}while(0);

	xlog_info("   >>>> func:%s() quit. <== <<\n", __func__);

	return iret;
}

//gcc -std=c17 -g -Wall -O0 myrelf.x.07.c -o myrelf.x.07.exe
int main(int argc, const char* const argv[], const char* const * const penv)
{
	xlog_info("  >> the app starting ... ...\n\n");

	int iret = 0;
	do{
		//iret = parse_envs(penv);
		iret = parse_args(argc, argv);
		xlog_info("\n");

		iret = myrelf_main(argc, argv);
		xlog_info("\n");
	}while(0);

	xlog_info("  >> the app exit.(err=%d;ver=x.07)\n\n", iret);

	return 0;
}


#endif //#if STEPX==7
