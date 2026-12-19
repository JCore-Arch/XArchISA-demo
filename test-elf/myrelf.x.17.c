#ifndef STEPX
#define STEPX 17
#endif

#if STEPX > 15  //common_code
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>

#include <ctype.h>
#include <string.h>
#include <assert.h>

#include <sys/stat.h>

int my_printf(char const * const format, ... )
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

void xhexdump(void const * const pData, int iNum)
{
	xlog_info("    =>> func:%s(%p, %d) is called. @line(%d)\n", __func__, pData, iNum, __LINE__);
	uint8_t const * const pHexData = pData;
	assert(pHexData != NULL);
	//assert(iNum>=0 && iNum<16*1000000);

	xlog_info("    =================================================================================\n");
	xlog_info("    %p", pHexData);
	xlog_info(                  "|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|\n");
	xlog_info("        -----------------------------------------------------------------------------\n");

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
	xlog_info("        =============================================================================\n");
	xlog_info("\n");
	return ;
}

int parse_args(int argc, char const * const argv[])
{
	xlog_info("  >> func:%s(%d, %p) entry. ==> >>\n", __func__, argc, argv);
	for(int i=0; i<argc; i++)
	{
		xlog_info("   ==> argv[%d](%p) = {\"%s\"};\n", i, argv[i], argv[i]);
	}

	xlog_info("  >> func:%s() quit. <== <<\n", __func__);

	return 0;
}

int parse_envs(char const * const * const penv)
{
	xlog_info("  >> func:%s(%p) entry. ==> >>\n", __func__, penv);
	for(int i=0; penv[i]!=NULL && i<5; i++)
	{
		xlog_info("   ==> penv[%d](%p) = {\"%s\"};\n", i, *(penv+i), penv[i]);
	}

	xlog_info("  >> func:%s() quit. <== <<\n", __func__);

	return 0;
}

uint8_t* getDataFromElfFile(char const * const pElfFileName, int* piElfFileLen)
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
			fclose(hFile);
			if(read_bytes_ok == *piElfFileLen)
			{
				return pElfData;
			}
		}
	}

	return NULL;
}

//==========================================================================
//测试输出，指定地址的数据以指针的方式显示
void DumpPtr2Str(unsigned char* pDataStart, unsigned int iCnt, unsigned int iPtrMaxCnt)
{
	printf("          ===========================================================================\n");

	for (unsigned int i=0,j=0; i<iPtrMaxCnt && j<iCnt; i++)
	{
		if (*(char*)pDataStart == '\0')
		{
			j++;
			pDataStart++;

			if(*(char*)pDataStart==0xD || *(char*)pDataStart==0xF){break;}
		}

		printf("          >> ptr[%03d]=%p; str={\"%-36s\"};\n", i, pDataStart, (char*)pDataStart);

		if(*(char*)pDataStart=='\0')
		{
			break;
		}

		while (*(char*)pDataStart != '\0')
		{
			j++;
			pDataStart++;
		}
	}

	printf("          ===========================================================================\n");
	printf("\n");

	return;
}

//测试输出，指定地址的数据以指针的方式显示
void DumpPtr(unsigned char * pDataStart, unsigned int iPtrCnt)
{
	void** ppVoidPtr = (void**)pDataStart;
	xlog_info("          ===============================================\n");
	for (unsigned int i = 0; i < iPtrCnt; i++)
	{
		xlog_info("          >> ptr[%03d](%p) = %016p;\n", i, ppVoidPtr + i, *(ppVoidPtr + i));
	}
	xlog_info("          ===============================================\n");
	xlog_info("\n");

	return;
}
#endif //common_code

#if STEPX == 17 //进一步确认调试节.debug_xxx的数据细节及协议结构意义

#if 1 //elf data type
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

typedef struct {
        Elf64_Word      p_type;
        Elf64_Word      p_flags;
        Elf64_Off       p_offset;
        Elf64_Addr      p_vaddr;
        Elf64_Addr      p_paddr;
        Elf64_Xword     p_filesz;
        Elf64_Xword     p_memsz;
        Elf64_Xword     p_align;
} Elf64_Phdr;

typedef struct {
        Elf64_Word      st_name;
        unsigned char   st_info;
        unsigned char   st_other;
        Elf64_Half      st_shndx;
        Elf64_Addr      st_value;
        Elf64_Xword     st_size;
} Elf64_Sym;

typedef struct {
        Elf64_Xword d_tag;
        union {
                Elf64_Xword     d_val;
                Elf64_Addr      d_ptr;
        } d_un;
} Elf64_Dyn;

typedef struct {
		Elf64_Addr      r_offset;
		Elf64_Xword     r_info;
} Elf64_Rel;

typedef struct {
		Elf64_Addr      r_offset;
		Elf64_Xword     r_info;
		Elf64_Sxword    r_addend;
} Elf64_Rela;

typedef Elf64_Half      Elf64_Versym;

typedef struct {
        Elf64_Half      vd_version;
        Elf64_Half      vd_flags;
        Elf64_Half      vd_ndx;
        Elf64_Half      vd_cnt;
        Elf64_Word      vd_hash;
        Elf64_Word      vd_aux;
        Elf64_Word      vd_next;
} Elf64_Verdef;

typedef struct {
        Elf64_Word      vda_name;
        Elf64_Word      vda_next;
} Elf64_Verdaux;

typedef struct {
         Elf64_Half      vn_version;
         Elf64_Half      vn_cnt;
         Elf64_Word      vn_file;
         Elf64_Word      vn_aux;
         Elf64_Word      vn_next;
} Elf64_Verneed;

typedef struct {
         Elf64_Word      vna_hash;
         Elf64_Half      vna_flags;
         Elf64_Half      vna_other;
         Elf64_Word      vna_name;
         Elf64_Word      vna_next;
} Elf64_Vernaux;

#define ELF64_ST_BIND(i)       ((i)>>4)
#define ELF64_ST_TYPE(i)       ((i)&0xf)
#define ELF64_ST_INFO(b,t)     (((b)<<4)+((t)&0xf))
#define ELF64_ST_VISIBILITY(o) ((o)&0x3)
#define ELF64_R_SYM(i)         ((i)>>32)
#define ELF64_R_TYPE(i)        ((i)&0xffffffffL)
#define ELF64_R_INFO(s,t)      (((s)<<32)+((t)&0xffffffffL))

int parse_process               (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_interp           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_note_gnu_property(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_note_gnu_build   (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_note_ABI_tag     (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_note_gnu_build_id(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_gnu_hash         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_dynsym           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_dynstr           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_gnu_version      (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_gnu_version_r    (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_rela_dyn         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_rela_plt         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_init             (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_plt              (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_plt_got          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_plt_sec          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_text             (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_fini             (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_rodata           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_eh_frame_hdr     (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_eh_frame         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_init_array       (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_fini_array       (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_dynamic          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_got              (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_got_plt          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_data             (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_bss              (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_comment          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_debug_aranges    (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_debug_info       (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_debug_abbrev     (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_debug_line       (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_debug_str        (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_debug_line_str   (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_debug_rnglists   (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_symtab           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_strtab           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);
int parse_sect_shstrtab         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader);

//int parse_process               (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_interp           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_note_gnu_property(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_note_gnu_build   (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_note_ABI_tag     (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_note_gnu_build_id(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_gnu_hash         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_dynsym           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_dynstr           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_gnu_version      (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_gnu_version_r    (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_rela_dyn         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_rela_plt         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_init             (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_plt              (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_plt_got          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_plt_sec          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_text             (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_fini             (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_rodata           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_eh_frame_hdr     (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_eh_frame         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_init_array       (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_fini_array       (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_dynamic          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_got              (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_got_plt          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_data             (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_bss              (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_comment          (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_debug_aranges    (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_debug_info       (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_debug_abbrev     (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_debug_line       (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_debug_str        (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_debug_line_str   (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_debug_rnglists   (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_symtab           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_strtab           (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
//int parse_sect_shstrtab         (int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader){return 0;}
#endif

struct S_Elf64_SectFunc_t
{
	//int                i_index;
	char*                pstr_name;
	int (*pfunc_process)(int, char*, unsigned char*, int, Elf64_Shdr*);
};

//控制节数据解析顺序
struct S_Elf64_SectSeq_t
{
	//int                  i_index;
	const char*            pstr_name;
	//int (*pfunc_process)(int, char*, unsigned char*, int, Elf64_Shdr*);
	//int (*)(int, char*, unsigned char*, int, Elf64_Shdr*) pfunc_process;//ref
};

struct S_Elf64_SectFunc_t sect_funcs[] = 
{
	{".interp"           , parse_sect_interp           },
	{".note.gnu.property", parse_sect_note_gnu_property},
	{".note.gnu.build"   , parse_sect_note_gnu_build   },
	{".note.ABI-tag"     , parse_sect_note_ABI_tag     },
	{".note.gnu.build-id", parse_sect_note_gnu_build_id},
	{".gnu.hash"         , parse_sect_gnu_hash         },
	{".dynsym"           , parse_sect_dynsym           },
	{".dynstr"           , parse_sect_dynstr           },
	{".gnu.version"      , parse_sect_gnu_version      },
	{".gnu.version_r"    , parse_sect_gnu_version_r    },
	{".rela.dyn"         , parse_sect_rela_dyn         },
	{".rela.plt"         , parse_sect_rela_plt         },
	{".init"             , parse_sect_init             },
	{".plt"              , parse_sect_plt              },
	{".plt.got"          , parse_sect_plt_got          },
	{".plt.sec"          , parse_sect_plt_sec          },
	{".text"             , parse_sect_text             },
	{".fini"             , parse_sect_fini             },
	{".rodata"           , parse_sect_rodata           },
	{".eh_frame_hdr"     , parse_sect_eh_frame_hdr     },
	{".eh_frame"         , parse_sect_eh_frame         },
	{".init_array"       , parse_sect_init_array       },
	{".fini_array"       , parse_sect_fini_array       },
	{".dynamic"          , parse_sect_dynamic          },
	{".got"              , parse_sect_got              },
	{".got.plt"          , parse_sect_got_plt          },
	{".data"             , parse_sect_data             },
	{".bss"              , parse_sect_bss              },
	{".comment"          , parse_sect_comment          },
	{".debug_aranges"    , parse_sect_debug_aranges    },  
	{".debug_info"       , parse_sect_debug_info       },
	{".debug_abbrev"     , parse_sect_debug_abbrev     },
	{".debug_line"       , parse_sect_debug_line       },
	{".debug_str"        , parse_sect_debug_str        },
	{".debug_line_str"   , parse_sect_debug_line_str   },
	{".debug_rnglists"   , parse_sect_debug_rnglists   },
	{".symtab"           , parse_sect_symtab           },
	{".strtab"           , parse_sect_strtab           },
	{".shstrtab"         , parse_sect_shstrtab         },
	{NULL, NULL}
};

struct S_Elf64_SectSeq_t sect_run_seqs[] = 
{
	{".eh_frame"         },
	//====================
	//{".debug_str"        },
	//{".debug_line_str"   },
	//
	//{".debug_abbrev"     },
	//{".debug_info"       },
	//{".debug_aranges"    },
	//{".debug_rnglists"   },
	//{".debug_line"       },

	{NULL}
};

//extern  Elf64_Addr  _GLOBAL_OFFSET_TABLE_[];

struct S_ElfObj_t
{
	uint8_t*          pElfData;
	int               iElfDataLen;
	Elf64_Ehdr*       pElf64Header;
	char*             pElf64SHName;
	char*             pElf64StrTab; //elfObject.pElf64StrTab
	char*             pElf64DynStr; //elfObject.pElf64DynStr
	char**            ppElf64SHNames;
	Elf64_Shdr**      ppElf64SectHeaders;
	Elf64_Phdr**      ppElf64ProgHeaders;
	Elf64_Sym**       ppSymEnts; //elfObject.ppSymEnts
};

struct S_ElfObj_t elfObject = {0}; 

//===================================================================
void printElf64Header(Elf64_Ehdr const * const pElf64Header);

void printElf64SectHeaders0();
void printElf64SectHeaders1();
void printElf64SectHeader(Elf64_Shdr const * const pShdr);
void printElf64SectHeaders(Elf64_Shdr** ppElf64SectHeaders, uint64_t sectHdrCnt);

void printElf64ProgHeaders0();
void printElf64ProgHeader(Elf64_Phdr const * const pPhdr);
void printElf64ProgHeaders(Elf64_Phdr** ppElf64ProgHeaders, uint64_t progHdrCnt);


int try_disa_isdn(char* name, unsigned char* pData, int iLen)
{
	xlog_info("    >>>>> func:\e[32m{%s(sect:\"%s\", %p, %d)}\e[0m is call. @line(%05d)\n", __func__, name, pData, iLen, __LINE__);
	//xhexdump(pData, iLen<16*10? iLen:16*10);

	//to be continue;
	xlog_info("    <<<<< func:\e[32m{%s(sect:\"%s\", %p, %d)}\e[0m is call. @line(%05d)\n", __func__, name, pData, iLen, __LINE__);
	return 0;
}

int parse_process(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	xhexdump(pData, iLen);
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n"  , __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

//字串
int parse_sect_interp(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", __func__, idx, name, pData, iLen, pSectHeader, __LINE__);

	printElf64SectHeader(pSectHeader);

	//typedef struct {
	//         Elf64_Word      sh_name      = 0x1b;
	//         Elf64_Word      sh_type      = 0x1;
	//         Elf64_Xword     sh_flags     = 0x2;
	//         Elf64_Addr      sh_addr      = 0x318;
	//         Elf64_Off       sh_offset    = 0x318;
	//         Elf64_Xword     sh_size      = 0x1c;
	//         Elf64_Word      sh_link      = 0x0;
	//         Elf64_Word      sh_info      = 0x0;
	//         Elf64_Xword     sh_addralign = 0x1;
	//         Elf64_Xword     sh_entsize   = 0x0;
	//     } Elf64_Shdr* pShdr(0x7f7bbb04c130);

	xhexdump(pData, iLen);
	// =>> func:xhexdump(0x7f7bbb02b328, 28) is called. @line(29582)
	//=================================================================================
	//0x7f7bbb02b328|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|2f 6c 69 62 36 34 2f 6c  64 2d 6c 69 6e 75 78 2d|/lib64/ld-linux-|
	//    //00000010|78 38 36 2d 36 34 2e 73  6f 2e 32 00            |x86-64.so.2.    |
	//    =============================================================================

	DumpPtr2Str(pData, iLen, 1000);
	//      ===========================================================================
	//      >> ptr[000]=0x007f7bbb02b328; str={"/lib64/ld-linux-x86-64.so.2         "};
	//      >> ptr[001]=0x007f7bbb02b344; str={"                                    "};
	//      ===========================================================================

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n"  , __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

int parse_sect_comment(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	//typedef struct {
	//     Elf64_Word      sh_name      = 0x111;
	//     Elf64_Word      sh_type      = 0x1;
	//     Elf64_Xword     sh_flags     = 0x30;
	//     Elf64_Addr      sh_addr      = 0x0;
	//     Elf64_Off       sh_offset    = 0x182b8;
	//     Elf64_Xword     sh_size      = 0x2b;
	//     Elf64_Word      sh_link      = 0x0;
	//     Elf64_Word      sh_info      = 0x0;
	//     Elf64_Xword     sh_addralign = 0x1;
	//     Elf64_Xword     sh_entsize   = 0x1;
	// } Elf64_Shdr* pShdr(0x7f7bbb04c7b0);

	xhexdump(pData, iLen+8);
	// =>> func:xhexdump(0x7fb0ef3fe2c8, 51) is called. @line(29582)
	//=================================================================================
	//0x7fb0ef3fe2c8|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000020|30 34 29 20 31 31 2e 33  2e 30 00 2c 00 00 00 02|04) 11.3.0.,....|
	//    //00000030|00 00 00                                        |...             |
	//    =============================================================================

	DumpPtr2Str(pData, iLen, 1000);
	//      ===========================================================================
	//      >> ptr[001]=0x007f7bbb0432f3; str={",                                   "};
	//      ===========================================================================

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

//字串集合数据块
int parse_sect_shstrtab(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	//typedef struct {
	//      Elf64_Word      sh_name      = 0x11;
	//      Elf64_Word      sh_type      = 0x3;
	//      Elf64_Xword     sh_flags     = 0x0;
	//      Elf64_Addr      sh_addr      = 0x0;
	//      Elf64_Off       sh_offset    = 0x20f93;
	//      Elf64_Xword     sh_size      = 0x17a;
	//      Elf64_Word      sh_link      = 0x0;
	//      Elf64_Word      sh_info      = 0x0;
	//      Elf64_Xword     sh_addralign = 0x1;
	//      Elf64_Xword     sh_entsize   = 0x0;
	//  } Elf64_Shdr* pShdr(0x7effa60cba60);

	xhexdump(pData, iLen+8);
	//=>> func:xhexdump(0x7effa60cafa3, 386) is called. @line(29582)
	//=================================================================================
	//0x7effa60cafa3|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|00 2e 73 79 6d 74 61 62  00 2e 73 74 72 74 61 62|..symtab..strtab|
	//    //00000010|00 2e 73 68 73 74 72 74  61 62 00 2e 69 6e 74 65|..shstrtab..inte|
	//    //00000020|72 70 00 2e 6e 6f 74 65  2e 67 6e 75 2e 70 72 6f|rp..note.gnu.pro|
	//    //00000030|70 65 72 74 79 00 2e 6e  6f 74 65 2e 67 6e 75 2e|perty..note.gnu.|
	//    //00000040|62 75 69 6c 64 2d 69 64  00 2e 6e 6f 74 65 2e 41|build-id..note.A|
	//    //00000050|42 49 2d 74 61 67 00 2e  67 6e 75 2e 68 61 73 68|BI-tag..gnu.hash|
	//    //00000060|00 2e 64 79 6e 73 79 6d  00 2e 64 79 6e 73 74 72|..dynsym..dynstr|
	//    //00000070|00 2e 67 6e 75 2e 76 65  72 73 69 6f 6e 00 2e 67|..gnu.version..g|
	//    //00000080|6e 75 2e 76 65 72 73 69  6f 6e 5f 72 00 2e 72 65|nu.version_r..re|
	//    //00000090|6c 61 2e 64 79 6e 00 2e  72 65 6c 61 2e 70 6c 74|la.dyn..rela.plt|
	//    //000000a0|00 2e 69 6e 69 74 00 2e  70 6c 74 2e 67 6f 74 00|..init..plt.got.|
	//    //000000b0|2e 70 6c 74 2e 73 65 63  00 2e 74 65 78 74 00 2e|.plt.sec..text..|
	//    //000000c0|66 69 6e 69 00 2e 72 6f  64 61 74 61 00 2e 65 68|fini..rodata..eh|
	//    //000000d0|5f 66 72 61 6d 65 5f 68  64 72 00 2e 65 68 5f 66|_frame_hdr..eh_f|
	//    //000000e0|72 61 6d 65 00 2e 69 6e  69 74 5f 61 72 72 61 79|rame..init_array|
	//    //000000f0|00 2e 66 69 6e 69 5f 61  72 72 61 79 00 2e 64 79|..fini_array..dy|
	//    //00000100|6e 61 6d 69 63 00 2e 64  61 74 61 00 2e 62 73 73|namic..data..bss|
	//    //00000110|00 2e 63 6f 6d 6d 65 6e  74 00 2e 64 65 62 75 67|..comment..debug|
	//    //00000120|5f 61 72 61 6e 67 65 73  00 2e 64 65 62 75 67 5f|_aranges..debug_|
	//    //00000130|69 6e 66 6f 00 2e 64 65  62 75 67 5f 61 62 62 72|info..debug_abbr|
	//    //00000140|65 76 00 2e 64 65 62 75  67 5f 6c 69 6e 65 00 2e|ev..debug_line..|
	//    //00000150|64 65 62 75 67 5f 73 74  72 00 2e 64 65 62 75 67|debug_str..debug|
	//    //00000160|5f 6c 69 6e 65 5f 73 74  72 00 2e 64 65 62 75 67|_line_str..debug|
	//    //00000170|5f 72 6e 67 6c 69 73 74  73 00 00 00 00 00 00 00|_rnglists.......|
	//    //00000180|00 00                                           |..              |
	//    =============================================================================
	printf("          ========================================================\n\n");	
	DumpPtr2Str(pData, iLen, 2000);

	for(int i=0; i<elfObject.pElf64Header->e_shnum; i++)
	{
		printf("          ==> sh[%02d].name(%p) = \"%s\".\n", i, elfObject.ppElf64SHNames[i], elfObject.ppElf64SHNames[i]);
	}
	printf("          ========================================================\n\n");
	//===========================================================================
	//>> ptr[000]=0x007effa60cafa4; str={".symtab                             "};
	//>> ptr[001]=0x007effa60cafac; str={".strtab                             "};
	//>> ptr[002]=0x007effa60cafb4; str={".shstrtab                           "};
	//>> ptr[003]=0x007effa60cafbe; str={".interp                             "};
	//>> ptr[004]=0x007effa60cafc6; str={".note.gnu.property                  "};
	//>> ptr[005]=0x007effa60cafd9; str={".note.gnu.build-id                  "};
	//>> ptr[006]=0x007effa60cafec; str={".note.ABI-tag                       "};
	//>> ptr[007]=0x007effa60caffa; str={".gnu.hash                           "};
	//>> ptr[008]=0x007effa60cb004; str={".dynsym                             "};
	//>> ptr[009]=0x007effa60cb00c; str={".dynstr                             "};
	//>> ptr[010]=0x007effa60cb014; str={".gnu.version                        "};
	//>> ptr[011]=0x007effa60cb021; str={".gnu.version_r                      "};
	//>> ptr[012]=0x007effa60cb030; str={".rela.dyn                           "};
	//>> ptr[013]=0x007effa60cb03a; str={".rela.plt                           "};
	//>> ptr[014]=0x007effa60cb044; str={".init                               "};
	//>> ptr[015]=0x007effa60cb04a; str={".plt.got                            "};
	//>> ptr[016]=0x007effa60cb053; str={".plt.sec                            "};
	//>> ptr[017]=0x007effa60cb05c; str={".text                               "};
	//>> ptr[018]=0x007effa60cb062; str={".fini                               "};
	//>> ptr[019]=0x007effa60cb068; str={".rodata                             "};
	//>> ptr[020]=0x007effa60cb070; str={".eh_frame_hdr                       "};
	//>> ptr[021]=0x007effa60cb07e; str={".eh_frame                           "};
	//>> ptr[022]=0x007effa60cb088; str={".init_array                         "};
	//>> ptr[023]=0x007effa60cb094; str={".fini_array                         "};
	//>> ptr[024]=0x007effa60cb0a0; str={".dynamic                            "};
	//>> ptr[025]=0x007effa60cb0a9; str={".data                               "};
	//>> ptr[026]=0x007effa60cb0af; str={".bss                                "};
	//>> ptr[027]=0x007effa60cb0b4; str={".comment                            "};
	//>> ptr[028]=0x007effa60cb0bd; str={".debug_aranges                      "};
	//>> ptr[029]=0x007effa60cb0cc; str={".debug_info                         "};
	//>> ptr[030]=0x007effa60cb0d8; str={".debug_abbrev                       "};
	//>> ptr[031]=0x007effa60cb0e6; str={".debug_line                         "};
	//>> ptr[032]=0x007effa60cb0f2; str={".debug_str                          "};
	//>> ptr[033]=0x007effa60cb0fd; str={".debug_line_str                     "};
	//>> ptr[034]=0x007effa60cb10d; str={".debug_rnglists                     "};
	//>> ptr[035]=0x007effa60cb11d; str={"                                    "};
	//===========================================================================
	//==> sh[00].name(0x7effa60cafa3) = "".
	//==> sh[01].name(0x7effa60cafbe) = ".interp".
	//==> sh[02].name(0x7effa60cafc6) = ".note.gnu.property".
	//==> sh[03].name(0x7effa60cafd9) = ".note.gnu.build-id".
	//==> sh[04].name(0x7effa60cafec) = ".note.ABI-tag".
	//==> sh[05].name(0x7effa60caffa) = ".gnu.hash".
	//==> sh[06].name(0x7effa60cb004) = ".dynsym".
	//==> sh[07].name(0x7effa60cb00c) = ".dynstr".
	//==> sh[08].name(0x7effa60cb014) = ".gnu.version".
	//==> sh[09].name(0x7effa60cb021) = ".gnu.version_r".
	//==> sh[10].name(0x7effa60cb030) = ".rela.dyn".
	//==> sh[11].name(0x7effa60cb03a) = ".rela.plt".
	//==> sh[12].name(0x7effa60cb044) = ".init".
	//==> sh[13].name(0x7effa60cb03f) = ".plt".
	//==> sh[14].name(0x7effa60cb04a) = ".plt.got".
	//==> sh[15].name(0x7effa60cb053) = ".plt.sec".
	//==> sh[16].name(0x7effa60cb05c) = ".text".
	//==> sh[17].name(0x7effa60cb062) = ".fini".
	//==> sh[18].name(0x7effa60cb068) = ".rodata".
	//==> sh[19].name(0x7effa60cb070) = ".eh_frame_hdr".
	//==> sh[20].name(0x7effa60cb07e) = ".eh_frame".
	//==> sh[21].name(0x7effa60cb088) = ".init_array".
	//==> sh[22].name(0x7effa60cb094) = ".fini_array".
	//==> sh[23].name(0x7effa60cb0a0) = ".dynamic".
	//==> sh[24].name(0x7effa60cb04e) = ".got".
	//==> sh[25].name(0x7effa60cb0a9) = ".data".
	//==> sh[26].name(0x7effa60cb0af) = ".bss".
	//==> sh[27].name(0x7effa60cb0b4) = ".comment".
	//==> sh[28].name(0x7effa60cb0bd) = ".debug_aranges".
	//==> sh[29].name(0x7effa60cb0cc) = ".debug_info".
	//==> sh[30].name(0x7effa60cb0d8) = ".debug_abbrev".
	//==> sh[31].name(0x7effa60cb0e6) = ".debug_line".
	//==> sh[32].name(0x7effa60cb0f2) = ".debug_str".
	//==> sh[33].name(0x7effa60cb0fd) = ".debug_line_str".
	//==> sh[34].name(0x7effa60cb10d) = ".debug_rnglists".
	//==> sh[35].name(0x7effa60cafa4) = ".symtab".
	//==> sh[36].name(0x7effa60cafac) = ".strtab".
	//==> sh[37].name(0x7effa60cafb4) = ".shstrtab".
	//========================================================

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

int parse_sect_strtab(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);

	printElf64SectHeader(pSectHeader);
	//typedef struct {
	//         Elf64_Word      sh_name      = 0x9;
	//         Elf64_Word      sh_type      = 0x3;
	//         Elf64_Xword     sh_flags     = 0x0;
	//         Elf64_Addr      sh_addr      = 0x0;
	//         Elf64_Off       sh_offset    = 0x203c8;
	//         Elf64_Xword     sh_size      = 0xbcb;
	//         Elf64_Word      sh_link      = 0x0;
	//         Elf64_Word      sh_info      = 0x0;
	//         Elf64_Xword     sh_addralign = 0x1;
	//         Elf64_Xword     sh_entsize   = 0x0;
	//     } Elf64_Shdr* pShdr(0x7effa60cba20);

	xhexdump(pData, iLen+8);
	// =>> func:xhexdump(0x7f8878be23e0, 3027) is called. @line(29582)
	//=================================================================================
	//0x7f8878be23e0|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|00 53 63 72 74 31 2e 6f  00 5f 5f 61 62 69 5f 74|.Scrt1.o.__abi_t|
	//    //00000010|61 67 00 63 72 74 73 74  75 66 66 2e 63 00 64 65|ag.crtstuff.c.de|
	//    //00000020|72 65 67 69 73 74 65 72  5f 74 6d 5f 63 6c 6f 6e|register_tm_clon|
	//    //00000030|65 73 00 5f 5f 64 6f 5f  67 6c 6f 62 61 6c 5f 64|es.__do_global_d|
	//    //00000040|74 6f 72 73 5f 61 75 78  00 63 6f 6d 70 6c 65 74|tors_aux.complet|
	//    //00000050|65 64 2e 30 00 5f 5f 64  6f 5f 67 6c 6f 62 61 6c|ed.0.__do_global|
	//    //00000060|5f 64 74 6f 72 73 5f 61  75 78 5f 66 69 6e 69 5f|_dtors_aux_fini_|
	//    //00000070|61 72 72 61 79 5f 65 6e  74 72 79 00 66 72 61 6d|array_entry.fram|
	//    //00000080|65 5f 64 75 6d 6d 79 00  5f 5f 66 72 61 6d 65 5f|e_dummy.__frame_|
	//    //00000090|64 75 6d 6d 79 5f 69 6e  69 74 5f 61 72 72 61 79|dummy_init_array|
	//    //000000b0|30 30 2d 32 33 2e 63 00  5f 5f 66 75 6e 63 5f 5f|00-23.c.__func__|
	//    //000000c0|2e 36 34 00 5f 5f 50 52  45 54 54 59 5f 46 55 4e|.64.__PRETTY_FUN|
	//    //000000d0|43 54 49 4f 4e 5f 5f 2e  36 33 00 5f 5f 66 75 6e|CTION__.63.__fun|
	//    //000000e0|63 5f 5f 2e 36 32 00 5f  5f 66 75 6e 63 5f 5f 2e|c__.62.__func__.|
	//    //000000f0|36 31 00 5f 5f 66 75 6e  63 5f 5f 2e 36 30 00 5f|61.__func__.60._|
	//    //00000100|5f 66 75 6e 63 5f 5f 2e  35 39 00 5f 5f 66 75 6e|_func__.59.__fun|
	//    //00000110|63 5f 5f 2e 35 38 00 5f  5f 66 75 6e 63 5f 5f 2e|c__.58.__func__.|
	//    //00000120|35 37 00 5f 5f 66 75 6e  63 5f 5f 2e 35 36 00 5f|57.__func__.56._|
	//    //00000130|5f 66 75 6e 63 5f 5f 2e  35 35 00 5f 5f 66 75 6e|_func__.55.__fun|
	//    //00000140|63 5f 5f 2e 35 34 00 5f  5f 66 75 6e 63 5f 5f 2e|c__.54.__func__.|
	//    //00000150|35 33 00 5f 5f 66 75 6e  63 5f 5f 2e 35 32 00 5f|53.__func__.52._|
	//    //00000160|5f 66 75 6e 63 5f 5f 2e  35 31 00 5f 5f 66 75 6e|_func__.51.__fun|
	//    //00000170|63 5f 5f 2e 35 30 00 5f  5f 66 75 6e 63 5f 5f 2e|c__.50.__func__.|
	//    //00000180|34 39 00 5f 5f 66 75 6e  63 5f 5f 2e 34 38 00 5f|49.__func__.48._|
	//    //00000190|5f 66 75 6e 63 5f 5f 2e  34 37 00 5f 5f 66 75 6e|_func__.47.__fun|
	//    //000001a0|63 5f 5f 2e 34 36 00 5f  5f 66 75 6e 63 5f 5f 2e|c__.46.__func__.|
	//    //000001b0|34 35 00 5f 5f 66 75 6e  63 5f 5f 2e 34 34 00 5f|45.__func__.44._|
	//    //000001c0|5f 66 75 6e 63 5f 5f 2e  34 33 00 5f 5f 66 75 6e|_func__.43.__fun|
	//    //000001d0|63 5f 5f 2e 34 32 00 5f  5f 66 75 6e 63 5f 5f 2e|c__.42.__func__.|
	//    //000001e0|34 31 00 5f 5f 66 75 6e  63 5f 5f 2e 34 30 00 5f|41.__func__.40._|
	//    //000001f0|5f 66 75 6e 63 5f 5f 2e  33 39 00 5f 5f 66 75 6e|_func__.39.__fun|
	//    //00000200|63 5f 5f 2e 33 38 00 5f  5f 66 75 6e 63 5f 5f 2e|c__.38.__func__.|
	//    //00000210|33 37 00 5f 5f 66 75 6e  63 5f 5f 2e 33 36 00 5f|37.__func__.36._|
	//    //00000220|5f 66 75 6e 63 5f 5f 2e  33 35 00 5f 5f 66 75 6e|_func__.35.__fun|
	//    //00000230|63 5f 5f 2e 33 34 00 5f  5f 66 75 6e 63 5f 5f 2e|c__.34.__func__.|
	//    //00000240|33 33 00 5f 5f 66 75 6e  63 5f 5f 2e 33 32 00 5f|33.__func__.32._|
	//    //00000250|5f 66 75 6e 63 5f 5f 2e  33 31 00 5f 5f 66 75 6e|_func__.31.__fun|
	//    //00000260|63 5f 5f 2e 33 30 00 5f  5f 66 75 6e 63 5f 5f 2e|c__.30.__func__.|
	//    //00000270|32 39 00 5f 5f 66 75 6e  63 5f 5f 2e 32 38 00 5f|29.__func__.28._|
	//    //00000280|5f 66 75 6e 63 5f 5f 2e  32 37 00 5f 5f 66 75 6e|_func__.27.__fun|
	//    //00000290|63 5f 5f 2e 32 36 00 5f  5f 66 75 6e 63 5f 5f 2e|c__.26.__func__.|
	//    //000002a0|32 35 00 5f 5f 66 75 6e  63 5f 5f 2e 32 34 00 5f|25.__func__.24._|
	//    //000002b0|5f 66 75 6e 63 5f 5f 2e  32 33 00 5f 5f 66 75 6e|_func__.23.__fun|
	//    //000002c0|63 5f 5f 2e 32 32 00 5f  5f 66 75 6e 63 5f 5f 2e|c__.22.__func__.|
	//    //000002d0|32 31 00 5f 5f 66 75 6e  63 5f 5f 2e 32 30 00 5f|21.__func__.20._|
	//    //000002e0|5f 66 75 6e 63 5f 5f 2e  31 39 00 5f 5f 66 75 6e|_func__.19.__fun|
	//    //000002f0|63 5f 5f 2e 31 38 00 5f  5f 66 75 6e 63 5f 5f 2e|c__.18.__func__.|
	//    //00000300|31 37 00 5f 5f 66 75 6e  63 5f 5f 2e 31 36 00 5f|17.__func__.16._|
	//    //00000310|5f 66 75 6e 63 5f 5f 2e  31 35 00 5f 5f 66 75 6e|_func__.15.__fun|
	//    //00000320|63 5f 5f 2e 31 34 00 5f  5f 66 75 6e 63 5f 5f 2e|c__.14.__func__.|
	//    //00000330|31 33 00 5f 5f 66 75 6e  63 5f 5f 2e 31 32 00 5f|13.__func__.12._|
	//    //00000340|5f 66 75 6e 63 5f 5f 2e  31 31 00 5f 5f 66 75 6e|_func__.11.__fun|
	//    //00000350|63 5f 5f 2e 31 30 00 5f  5f 66 75 6e 63 5f 5f 2e|c__.10.__func__.|
	//    //00000360|39 00 5f 5f 66 75 6e 63  5f 5f 2e 38 00 5f 5f 66|9.__func__.8.__f|
	//    //00000370|75 6e 63 5f 5f 2e 37 00  5f 5f 66 75 6e 63 5f 5f|unc__.7.__func__|
	//    //00000380|2e 36 00 5f 5f 66 75 6e  63 5f 5f 2e 35 00 5f 5f|.6.__func__.5.__|
	//    //00000390|66 75 6e 63 5f 5f 2e 34  00 5f 5f 66 75 6e 63 5f|func__.4.__func_|
	//    //000003a0|5f 2e 33 00 5f 5f 66 75  6e 63 5f 5f 2e 32 00 5f|_.3.__func__.2._|
	//    //000003b0|5f 66 75 6e 63 5f 5f 2e  31 00 5f 5f 66 75 6e 63|_func__.1.__func|
	//    //000003c0|5f 5f 2e 30 00 5f 5f 46  52 41 4d 45 5f 45 4e 44|__.0.__FRAME_END|
	//    //000003d0|5f 5f 00 5f 44 59 4e 41  4d 49 43 00 5f 5f 47 4e|__._DYNAMIC.__GN|
	//    //000003e0|55 5f 45 48 5f 46 52 41  4d 45 5f 48 44 52 00 5f|U_EH_FRAME_HDR._|
	//    //000003f0|47 4c 4f 42 41 4c 5f 4f  46 46 53 45 54 5f 54 41|GLOBAL_OFFSET_TA|
	//    //00000400|42 4c 45 5f 00 70 61 72  73 65 5f 73 65 63 74 5f|BLE_.parse_sect_|
	//    //00000410|64 65 62 75 67 5f 61 72  61 6e 67 65 73 00 66 72|debug_aranges.fr|
	//    //00000420|65 65 40 47 4c 49 42 43  5f 32 2e 32 2e 35 00 70|ee@GLIBC_2.2.5.p|
	//    //00000430|61 72 73 65 5f 73 65 63  74 5f 69 6e 74 65 72 70|arse_sect_interp|
	//    //00000440|00 70 75 74 63 68 61 72  40 47 4c 49 42 43 5f 32|.putchar@GLIBC_2|
	//    //00000450|2e 32 2e 35 00 5f 5f 6c  69 62 63 5f 73 74 61 72|.2.5.__libc_star|
	//    //00000460|74 5f 6d 61 69 6e 40 47  4c 49 42 43 5f 32 2e 33|t_main@GLIBC_2.3|
	//    //00000470|34 00 70 61 72 73 65 45  6c 66 36 34 53 65 63 74|4.parseElf64Sect|
	//    //00000480|48 65 61 64 65 72 73 00  70 61 72 73 65 5f 73 65|Headers.parse_se|
	//    //00000490|63 74 5f 67 6e 75 5f 76  65 72 73 69 6f 6e 00 70|ct_gnu_version.p|
	//    //000004a0|61 72 73 65 5f 73 65 63  74 5f 66 69 6e 69 5f 61|arse_sect_fini_a|
	//    //000004b0|72 72 61 79 00 5f 49 54  4d 5f 64 65 72 65 67 69|rray._ITM_deregi|
	//    //000004c0|73 74 65 72 54 4d 43 6c  6f 6e 65 54 61 62 6c 65|sterTMCloneTable|
	//    //000004d0|00 70 61 72 73 65 5f 65  6e 76 73 00 70 61 72 73|.parse_envs.pars|
	//    //000004e0|65 45 6c 66 36 34 48 65  61 64 65 72 00 70 72 69|eElf64Header.pri|
	//    //000004f0|6e 74 45 6c 66 36 34 50  72 6f 67 48 65 61 64 65|ntElf64ProgHeade|
	//    //00000500|72 73 00 65 6c 66 4f 62  6a 65 63 74 00 70 61 72|rs.elfObject.par|
	//    //00000510|73 65 5f 73 65 63 74 5f  69 6e 69 74 00 70 75 74|se_sect_init.put|
	//    //00000520|73 40 47 4c 49 42 43 5f  32 2e 32 2e 35 00 66 72|s@GLIBC_2.2.5.fr|
	//    //00000530|65 61 64 40 47 4c 49 42  43 5f 32 2e 32 2e 35 00|ead@GLIBC_2.2.5.|
	//    //00000540|6d 79 5f 66 69 6e 69 30  31 00 72 65 6c 52 65 73|my_fini01.relRes|
	//    //00000550|6f 75 72 63 65 00 6d 79  5f 66 69 6e 69 30 33 00|ource.my_fini03.|
	//    //00000560|70 72 69 6e 74 45 6c 66  36 34 53 65 63 74 48 65|printElf64SectHe|
	//    //00000570|61 64 65 72 73 30 00 70  61 72 73 65 5f 73 65 63|aders0.parse_sec|
	//    //00000580|74 5f 64 65 62 75 67 5f  73 74 72 00 5f 65 64 61|t_debug_str._eda|
	//    //00000590|74 61 00 66 63 6c 6f 73  65 40 47 4c 49 42 43 5f|ta.fclose@GLIBC_|
	//    //000005a0|32 2e 32 2e 35 00 70 61  72 73 65 5f 73 65 63 74|2.2.5.parse_sect|
	//    //000005b0|5f 66 69 6e 69 00 70 61  72 73 65 5f 73 65 63 74|_fini.parse_sect|
	//    //000005c0|5f 6e 6f 74 65 5f 41 42  49 5f 74 61 67 00 70 61|_note_ABI_tag.pa|
	//    //000005d0|72 73 65 5f 73 65 63 74  5f 64 65 62 75 67 5f 72|rse_sect_debug_r|
	//    //000005e0|6e 67 6c 69 73 74 73 00  73 74 72 6c 65 6e 40 47|nglists.strlen@G|
	//    //000005f0|4c 49 42 43 5f 32 2e 32  2e 35 00 70 61 72 73 65|LIBC_2.2.5.parse|
	//    //00000600|5f 73 65 63 74 5f 72 65  6c 61 5f 64 79 6e 00 70|_sect_rela_dyn.p|
	//    //00000610|61 72 73 65 5f 73 65 63  74 5f 63 6f 6d 6d 65 6e|arse_sect_commen|
	//    //00000620|74 00 5f 5f 73 74 61 63  6b 5f 63 68 6b 5f 66 61|t.__stack_chk_fa|
	//    //00000630|69 6c 40 47 4c 49 42 43  5f 32 2e 34 00 70 61 72|il@GLIBC_2.4.par|
	//    //00000640|73 65 5f 73 65 63 74 5f  73 74 72 74 61 62 00 70|se_sect_strtab.p|
	//    //00000650|72 69 6e 74 45 6c 66 36  34 50 72 6f 67 48 65 61|rintElf64ProgHea|
	//    //00000660|64 65 72 73 30 00 70 61  72 73 65 5f 73 65 63 74|ders0.parse_sect|
	//    //00000670|5f 6e 6f 74 65 5f 67 6e  75 5f 70 72 6f 70 65 72|_note_gnu_proper|
	//    //00000680|74 79 00 6d 79 5f 69 6e  69 74 30 32 00 70 61 72|ty.my_init02.par|
	//    //00000690|73 65 5f 73 65 63 74 5f  67 6f 74 00 70 61 72 73|se_sect_got.pars|
	//    //000006a0|65 5f 73 65 63 74 5f 65  68 5f 66 72 61 6d 65 00|e_sect_eh_frame.|
	//    //000006b0|70 61 72 73 65 5f 73 65  63 74 5f 64 65 62 75 67|parse_sect_debug|
	//    //000006c0|5f 69 6e 66 6f 00 5f 5f  61 73 73 65 72 74 5f 66|_info.__assert_f|
	//    //000006d0|61 69 6c 40 47 4c 49 42  43 5f 32 2e 32 2e 35 00|ail@GLIBC_2.2.5.|
	//    //000006e0|70 61 72 73 65 5f 73 65  63 74 5f 70 6c 74 00 70|parse_sect_plt.p|
	//    //000006f0|61 72 73 65 5f 73 65 63  74 5f 64 79 6e 61 6d 69|arse_sect_dynami|
	//    //00000700|63 00 70 61 72 73 65 5f  73 65 63 74 5f 64 79 6e|c.parse_sect_dyn|
	//    //00000710|73 79 6d 00 70 61 72 73  65 45 6c 66 36 34 53 65|sym.parseElf64Se|
	//    //00000720|63 74 42 6f 64 79 00 70  61 72 73 65 45 6c 66 36|ctBody.parseElf6|
	//    //00000730|34 50 72 6f 67 42 6f 64  79 73 00 70 61 72 73 65|4ProgBodys.parse|
	//    //00000740|5f 73 65 63 74 5f 6e 6f  74 65 5f 67 6e 75 5f 62|_sect_note_gnu_b|
	//    //00000750|75 69 6c 64 00 70 61 72  73 65 45 6c 66 36 34 50|uild.parseElf64P|
	//    //00000760|72 6f 67 42 6f 64 79 00  6d 79 5f 70 72 69 6e 74|rogBody.my_print|
	//    //00000770|66 00 70 61 72 73 65 5f  61 72 67 73 00 70 61 72|f.parse_args.par|
	//    //00000780|73 65 5f 73 65 63 74 5f  73 68 73 74 72 74 61 62|se_sect_shstrtab|
	//    //00000790|00 70 61 72 73 65 45 6c  66 36 34 53 65 63 74 42|.parseElf64SectB|
	//    //000007a0|6f 64 79 73 45 78 00 63  61 6c 6c 6f 63 40 47 4c|odysEx.calloc@GL|
	//    //000007b0|49 42 43 5f 32 2e 32 2e  35 00 70 61 72 73 65 5f|IBC_2.2.5.parse_|
	//    //000007c0|73 65 63 74 5f 67 6f 74  5f 70 6c 74 00 70 61 72|sect_got_plt.par|
	//    //000007d0|73 65 5f 73 65 63 74 5f  73 79 6d 74 61 62 00 5f|se_sect_symtab._|
	//    //000007e0|5f 64 61 74 61 5f 73 74  61 72 74 00 73 74 72 63|_data_start.strc|
	//    //000007f0|6d 70 40 47 4c 49 42 43  5f 32 2e 32 2e 35 00 70|mp@GLIBC_2.2.5.p|
	//    //00000800|61 72 73 65 5f 73 65 63  74 5f 6e 6f 74 65 5f 67|arse_sect_note_g|
	//    //00000810|6e 75 5f 62 75 69 6c 64  5f 69 64 00 6c 6f 61 64|nu_build_id.load|
	//    //00000820|45 6c 66 32 50 72 6f 63  65 73 73 00 5f 5f 67 6d|Elf2Process.__gm|
	//    //00000830|6f 6e 5f 73 74 61 72 74  5f 5f 00 73 74 61 74 40|on_start__.stat@|
	//    //00000840|47 4c 49 42 43 5f 32 2e  33 33 00 5f 5f 64 73 6f|GLIBC_2.33.__dso|
	//    //00000850|5f 68 61 6e 64 6c 65 00  70 61 72 73 65 5f 73 65|_handle.parse_se|
	//    //00000860|63 74 5f 70 6c 74 5f 67  6f 74 00 5f 49 4f 5f 73|ct_plt_got._IO_s|
	//    //00000870|74 64 69 6e 5f 75 73 65  64 00 70 61 72 73 65 45|tdin_used.parseE|
	//    //00000880|6c 66 44 61 74 61 00 70  61 72 73 65 5f 73 65 63|lfData.parse_sec|
	//    //00000890|74 5f 69 6e 69 74 5f 61  72 72 61 79 00 73 65 63|t_init_array.sec|
	//    //000008a0|74 5f 72 75 6e 5f 73 65  71 73 00 70 61 72 73 65|t_run_seqs.parse|
	//    //000008b0|5f 70 72 6f 63 65 73 73  00 44 75 6d 70 50 74 72|_process.DumpPtr|
	//    //000008c0|32 53 74 72 00 6d 61 6c  6c 6f 63 40 47 4c 49 42|2Str.malloc@GLIB|
	//    //000008d0|43 5f 32 2e 32 2e 35 00  73 65 63 74 5f 66 75 6e|C_2.2.5.sect_fun|
	//    //000008e0|63 73 00 61 66 74 65 72  5f 6d 61 69 6e 5f 66 75|cs.after_main_fu|
	//    //000008f0|6e 63 00 5f 65 6e 64 00  76 70 72 69 6e 74 66 40|nc._end.vprintf@|
	//    //00000900|47 4c 49 42 43 5f 32 2e  32 2e 35 00 6d 79 72 65|GLIBC_2.2.5.myre|
	//    //00000910|6c 66 5f 6d 61 69 6e 00  70 61 72 73 65 5f 73 65|lf_main.parse_se|
	//    //00000920|63 74 5f 74 65 78 74 00  44 75 6d 70 50 74 72 00|ct_text.DumpPtr.|
	//    //00000930|6d 79 5f 66 69 6e 69 30  32 00 70 61 72 73 65 5f|my_fini02.parse_|
	//    //00000940|73 65 63 74 5f 64 61 74  61 00 70 72 69 6e 74 45|sect_data.printE|
	//    //00000950|6c 66 36 34 53 65 63 74  48 65 61 64 65 72 73 31|lf64SectHeaders1|
	//    //00000960|00 70 61 72 73 65 5f 73  65 63 74 5f 64 65 62 75|.parse_sect_debu|
	//    //00000970|67 5f 6c 69 6e 65 00 70  61 72 73 65 45 6c 66 36|g_line.parseElf6|
	//    //00000980|34 53 65 63 74 42 6f 64  79 73 00 5f 5f 62 73 73|4SectBodys.__bss|
	//    //00000990|5f 73 74 61 72 74 00 70  61 72 73 65 5f 73 65 63|_start.parse_sec|
	//    //000009a0|74 5f 64 79 6e 73 74 72  00 70 61 72 73 65 5f 73|t_dynstr.parse_s|
	//    //000009b0|65 63 74 5f 72 65 6c 61  5f 70 6c 74 5f 62 61 6b|ect_rela_plt_bak|
	//    //000009c0|00 70 72 69 6e 74 45 6c  66 36 34 50 72 6f 67 48|.printElf64ProgH|
	//    //000009d0|65 61 64 65 72 00 70 61  72 73 65 5f 73 65 63 74|eader.parse_sect|
	//    //000009e0|5f 64 65 62 75 67 5f 61  62 62 72 65 76 00 70 61|_debug_abbrev.pa|
	//    //000009f0|72 73 65 5f 73 65 63 74  5f 62 73 73 00 70 61 72|rse_sect_bss.par|
	//    //00000a00|73 65 5f 73 65 63 74 5f  65 68 5f 66 72 61 6d 65|se_sect_eh_frame|
	//    //00000a10|5f 68 64 72 00 74 72 79  5f 64 69 73 61 5f 69 73|_hdr.try_disa_is|
	//    //00000a20|64 6e 00 70 72 69 6e 74  45 6c 66 36 34 53 65 63|dn.printElf64Sec|
	//    //00000a30|74 48 65 61 64 65 72 73  00 70 61 72 73 65 5f 73|tHeaders.parse_s|
	//    //00000a40|65 63 74 5f 72 6f 64 61  74 61 00 70 72 69 6e 74|ect_rodata.print|
	//    //00000a50|45 6c 66 36 34 48 65 61  64 65 72 00 70 61 72 73|Elf64Header.pars|
	//    //00000a60|65 45 6c 66 36 34 50 72  6f 67 48 65 61 64 65 72|eElf64ProgHeader|
	//    //00000a70|73 00 6d 79 5f 69 6e 69  74 30 33 00 6d 79 5f 69|s.my_init03.my_i|
	//    //00000a80|6e 69 74 30 31 00 66 6f  70 65 6e 40 47 4c 49 42|nit01.fopen@GLIB|
	//    //00000a90|43 5f 32 2e 32 2e 35 00  67 65 74 44 61 74 61 46|C_2.2.5.getDataF|
	//    //00000aa0|72 6f 6d 45 6c 66 46 69  6c 65 00 62 65 66 6f 72|romElfFile.befor|
	//    //00000ab0|65 5f 6d 61 69 6e 5f 66  75 6e 63 00 70 61 72 73|e_main_func.pars|
	//    //00000ac0|65 5f 73 65 63 74 5f 72  65 6c 61 5f 70 6c 74 00|e_sect_rela_plt.|
	//    //00000ad0|70 61 72 73 65 45 6c 66  36 34 50 72 6f 67 48 65|parseElf64ProgHe|
	//    //00000ae0|61 64 65 72 00 70 61 72  73 65 5f 73 65 63 74 5f|ader.parse_sect_|
	//    //00000af0|70 6c 74 5f 73 65 63 00  70 61 72 73 65 5f 73 65|plt_sec.parse_se|
	//    //00000b00|63 74 5f 67 6e 75 5f 68  61 73 68 00 70 72 69 6e|ct_gnu_hash.prin|
	//    //00000b10|74 45 6c 66 36 34 53 65  63 74 48 65 61 64 65 72|tElf64SectHeader|
	//    //00000b20|00 5f 5f 54 4d 43 5f 45  4e 44 5f 5f 00 5f 49 54|.__TMC_END__._IT|
	//    //00000b30|4d 5f 72 65 67 69 73 74  65 72 54 4d 43 6c 6f 6e|M_registerTMClon|
	//    //00000b40|65 54 61 62 6c 65 00 70  61 72 73 65 45 6c 66 36|eTable.parseElf6|
	//    //00000b50|34 53 65 63 74 48 65 61  64 65 72 00 70 61 72 73|4SectHeader.pars|
	//    //00000b60|65 5f 73 65 63 74 5f 64  65 62 75 67 5f 6c 69 6e|e_sect_debug_lin|
	//    //00000b70|65 5f 73 74 72 00 5f 5f  63 78 61 5f 66 69 6e 61|e_str.__cxa_fina|
	//    //00000b80|6c 69 7a 65 40 47 4c 49  42 43 5f 32 2e 32 2e 35|lize@GLIBC_2.2.5|
	//    //00000b90|00 70 61 72 73 65 5f 73  65 63 74 5f 67 6e 75 5f|.parse_sect_gnu_|
	//    //00000ba0|76 65 72 73 69 6f 6e 5f  72 00 78 68 65 78 64 75|version_r.xhexdu|
	//    //00000bb0|6d 70 00 5f 5f 63 74 79  70 65 5f 62 5f 6c 6f 63|mp.__ctype_b_loc|
	//    //00000bc0|40 47 4c 49 42 43 5f 32  2e 33 00 00 2e 73 79 6d|@GLIBC_2.3...sym|
	//    //00000bd0|74 61 62                                        |tab             |
	//    =============================================================================
	DumpPtr2Str(pData, iLen, 1000);
	//===========================================================================
	// >> ptr[000]=0x007f8878be23e1; str={"Scrt1.o                             "};
	// >> ptr[001]=0x007f8878be23e9; str={"__abi_tag                           "};
	// >> ptr[002]=0x007f8878be23f3; str={"crtstuff.c                          "};
	// >> ptr[003]=0x007f8878be23fe; str={"deregister_tm_clones                "};
	// >> ptr[004]=0x007f8878be2413; str={"__do_global_dtors_aux               "};
	// >> ptr[005]=0x007f8878be2429; str={"completed.0                         "};
	// >> ptr[006]=0x007f8878be2435; str={"__do_global_dtors_aux_fini_array_entry"};
	// >> ptr[007]=0x007f8878be245c; str={"frame_dummy                         "};
	// >> ptr[008]=0x007f8878be2468; str={"__frame_dummy_init_array_entry      "};
	// >> ptr[009]=0x007f8878be2487; str={"sample_elf.c                    "};
	// >> ptr[010]=0x007f8878be2498; str={"__func__.64                         "};
	// >> ptr[011]=0x007f8878be24a4; str={"__PRETTY_FUNCTION__.63              "};
	// >> ptr[012]=0x007f8878be24bb; str={"__func__.62                         "};
	// >> ptr[013]=0x007f8878be24c7; str={"__func__.61                         "};
	// >> ptr[014]=0x007f8878be24d3; str={"__func__.60                         "};
	// >> ptr[015]=0x007f8878be24df; str={"__func__.59                         "};
	// >> ptr[016]=0x007f8878be24eb; str={"__func__.58                         "};
	// >> ptr[017]=0x007f8878be24f7; str={"__func__.57                         "};
	// >> ptr[018]=0x007f8878be2503; str={"__func__.56                         "};
	// >> ptr[019]=0x007f8878be250f; str={"__func__.55                         "};
	// >> ptr[020]=0x007f8878be251b; str={"__func__.54                         "};
	// >> ptr[021]=0x007f8878be2527; str={"__func__.53                         "};
	// >> ptr[022]=0x007f8878be2533; str={"__func__.52                         "};
	// >> ptr[023]=0x007f8878be253f; str={"__func__.51                         "};
	// >> ptr[024]=0x007f8878be254b; str={"__func__.50                         "};
	// >> ptr[025]=0x007f8878be2557; str={"__func__.49                         "};
	// >> ptr[026]=0x007f8878be2563; str={"__func__.48                         "};
	// >> ptr[027]=0x007f8878be256f; str={"__func__.47                         "};
	// >> ptr[028]=0x007f8878be257b; str={"__func__.46                         "};
	// >> ptr[029]=0x007f8878be2587; str={"__func__.45                         "};
	// >> ptr[030]=0x007f8878be2593; str={"__func__.44                         "};
	// >> ptr[031]=0x007f8878be259f; str={"__func__.43                         "};
	// >> ptr[032]=0x007f8878be25ab; str={"__func__.42                         "};
	// >> ptr[033]=0x007f8878be25b7; str={"__func__.41                         "};
	// >> ptr[034]=0x007f8878be25c3; str={"__func__.40                         "};
	// >> ptr[035]=0x007f8878be25cf; str={"__func__.39                         "};
	// >> ptr[036]=0x007f8878be25db; str={"__func__.38                         "};
	// >> ptr[037]=0x007f8878be25e7; str={"__func__.37                         "};
	// >> ptr[038]=0x007f8878be25f3; str={"__func__.36                         "};
	// >> ptr[039]=0x007f8878be25ff; str={"__func__.35                         "};
	// >> ptr[040]=0x007f8878be260b; str={"__func__.34                         "};
	// >> ptr[041]=0x007f8878be2617; str={"__func__.33                         "};
	// >> ptr[042]=0x007f8878be2623; str={"__func__.32                         "};
	// >> ptr[043]=0x007f8878be262f; str={"__func__.31                         "};
	// >> ptr[044]=0x007f8878be263b; str={"__func__.30                         "};
	// >> ptr[045]=0x007f8878be2647; str={"__func__.29                         "};
	// >> ptr[046]=0x007f8878be2653; str={"__func__.28                         "};
	// >> ptr[047]=0x007f8878be265f; str={"__func__.27                         "};
	// >> ptr[048]=0x007f8878be266b; str={"__func__.26                         "};
	// >> ptr[049]=0x007f8878be2677; str={"__func__.25                         "};
	// >> ptr[050]=0x007f8878be2683; str={"__func__.24                         "};
	// >> ptr[051]=0x007f8878be268f; str={"__func__.23                         "};
	// >> ptr[052]=0x007f8878be269b; str={"__func__.22                         "};
	// >> ptr[053]=0x007f8878be26a7; str={"__func__.21                         "};
	// >> ptr[054]=0x007f8878be26b3; str={"__func__.20                         "};
	// >> ptr[055]=0x007f8878be26bf; str={"__func__.19                         "};
	// >> ptr[056]=0x007f8878be26cb; str={"__func__.18                         "};
	// >> ptr[057]=0x007f8878be26d7; str={"__func__.17                         "};
	// >> ptr[058]=0x007f8878be26e3; str={"__func__.16                         "};
	// >> ptr[059]=0x007f8878be26ef; str={"__func__.15                         "};
	// >> ptr[060]=0x007f8878be26fb; str={"__func__.14                         "};
	// >> ptr[061]=0x007f8878be2707; str={"__func__.13                         "};
	// >> ptr[062]=0x007f8878be2713; str={"__func__.12                         "};
	// >> ptr[063]=0x007f8878be271f; str={"__func__.11                         "};
	// >> ptr[064]=0x007f8878be272b; str={"__func__.10                         "};
	// >> ptr[065]=0x007f8878be2737; str={"__func__.9                          "};
	// >> ptr[066]=0x007f8878be2742; str={"__func__.8                          "};
	// >> ptr[067]=0x007f8878be274d; str={"__func__.7                          "};
	// >> ptr[068]=0x007f8878be2758; str={"__func__.6                          "};
	// >> ptr[069]=0x007f8878be2763; str={"__func__.5                          "};
	// >> ptr[070]=0x007f8878be276e; str={"__func__.4                          "};
	// >> ptr[071]=0x007f8878be2779; str={"__func__.3                          "};
	// >> ptr[072]=0x007f8878be2784; str={"__func__.2                          "};
	// >> ptr[073]=0x007f8878be278f; str={"__func__.1                          "};
	// >> ptr[074]=0x007f8878be279a; str={"__func__.0                          "};
	// >> ptr[075]=0x007f8878be27a5; str={"__FRAME_END__                       "};
	// >> ptr[076]=0x007f8878be27b3; str={"_DYNAMIC                            "};
	// >> ptr[077]=0x007f8878be27bc; str={"__GNU_EH_FRAME_HDR                  "};
	// >> ptr[078]=0x007f8878be27cf; str={"_GLOBAL_OFFSET_TABLE_               "};
	// >> ptr[079]=0x007f8878be27e5; str={"parse_sect_debug_aranges            "};
	// >> ptr[080]=0x007f8878be27fe; str={"free@GLIBC_2.2.5                    "};
	// >> ptr[081]=0x007f8878be280f; str={"parse_sect_interp                   "};
	// >> ptr[082]=0x007f8878be2821; str={"putchar@GLIBC_2.2.5                 "};
	// >> ptr[083]=0x007f8878be2835; str={"__libc_start_main@GLIBC_2.34        "};
	// >> ptr[084]=0x007f8878be2852; str={"parseElf64SectHeaders               "};
	// >> ptr[085]=0x007f8878be2868; str={"parse_sect_gnu_version              "};
	// >> ptr[086]=0x007f8878be287f; str={"parse_sect_fini_array               "};
	// >> ptr[087]=0x007f8878be2895; str={"_ITM_deregisterTMCloneTable         "};
	// >> ptr[088]=0x007f8878be28b1; str={"parse_envs                          "};
	// >> ptr[089]=0x007f8878be28bc; str={"parseElf64Header                    "};
	// >> ptr[090]=0x007f8878be28cd; str={"printElf64ProgHeaders               "};
	// >> ptr[091]=0x007f8878be28e3; str={"elfObject                           "};
	// >> ptr[092]=0x007f8878be28ed; str={"parse_sect_init                     "};
	// >> ptr[093]=0x007f8878be28fd; str={"puts@GLIBC_2.2.5                    "};
	// >> ptr[094]=0x007f8878be290e; str={"fread@GLIBC_2.2.5                   "};
	// >> ptr[095]=0x007f8878be2920; str={"my_fini01                           "};
	// >> ptr[096]=0x007f8878be292a; str={"relResource                         "};
	// >> ptr[097]=0x007f8878be2936; str={"my_fini03                           "};
	// >> ptr[098]=0x007f8878be2940; str={"printElf64SectHeaders0              "};
	// >> ptr[099]=0x007f8878be2957; str={"parse_sect_debug_str                "};
	// >> ptr[100]=0x007f8878be296c; str={"_edata                              "};
	// >> ptr[101]=0x007f8878be2973; str={"fclose@GLIBC_2.2.5                  "};
	// >> ptr[102]=0x007f8878be2986; str={"parse_sect_fini                     "};
	// >> ptr[103]=0x007f8878be2996; str={"parse_sect_note_ABI_tag             "};
	// >> ptr[104]=0x007f8878be29ae; str={"parse_sect_debug_rnglists           "};
	// >> ptr[105]=0x007f8878be29c8; str={"strlen@GLIBC_2.2.5                  "};
	// >> ptr[106]=0x007f8878be29db; str={"parse_sect_rela_dyn                 "};
	// >> ptr[107]=0x007f8878be29ef; str={"parse_sect_comment                  "};
	// >> ptr[108]=0x007f8878be2a02; str={"__stack_chk_fail@GLIBC_2.4          "};
	// >> ptr[109]=0x007f8878be2a1d; str={"parse_sect_strtab                   "};
	// >> ptr[110]=0x007f8878be2a2f; str={"printElf64ProgHeaders0              "};
	// >> ptr[111]=0x007f8878be2a46; str={"parse_sect_note_gnu_property        "};
	// >> ptr[112]=0x007f8878be2a63; str={"my_init02                           "};
	// >> ptr[113]=0x007f8878be2a6d; str={"parse_sect_got                      "};
	// >> ptr[114]=0x007f8878be2a7c; str={"parse_sect_eh_frame                 "};
	// >> ptr[115]=0x007f8878be2a90; str={"parse_sect_debug_info               "};
	// >> ptr[116]=0x007f8878be2aa6; str={"__assert_fail@GLIBC_2.2.5           "};
	// >> ptr[117]=0x007f8878be2ac0; str={"parse_sect_plt                      "};
	// >> ptr[118]=0x007f8878be2acf; str={"parse_sect_dynamic                  "};
	// >> ptr[119]=0x007f8878be2ae2; str={"parse_sect_dynsym                   "};
	// >> ptr[120]=0x007f8878be2af4; str={"parseElf64SectBody                  "};
	// >> ptr[121]=0x007f8878be2b07; str={"parseElf64ProgBodys                 "};
	// >> ptr[122]=0x007f8878be2b1b; str={"parse_sect_note_gnu_build           "};
	// >> ptr[123]=0x007f8878be2b35; str={"parseElf64ProgBody                  "};
	// >> ptr[124]=0x007f8878be2b48; str={"my_printf                           "};
	// >> ptr[125]=0x007f8878be2b52; str={"parse_args                          "};
	// >> ptr[126]=0x007f8878be2b5d; str={"parse_sect_shstrtab                 "};
	// >> ptr[127]=0x007f8878be2b71; str={"parseElf64SectBodysEx               "};
	// >> ptr[128]=0x007f8878be2b87; str={"calloc@GLIBC_2.2.5                  "};
	// >> ptr[129]=0x007f8878be2b9a; str={"parse_sect_got_plt                  "};
	// >> ptr[130]=0x007f8878be2bad; str={"parse_sect_symtab                   "};
	// >> ptr[131]=0x007f8878be2bbf; str={"__data_start                        "};
	// >> ptr[132]=0x007f8878be2bcc; str={"strcmp@GLIBC_2.2.5                  "};
	// >> ptr[133]=0x007f8878be2bdf; str={"parse_sect_note_gnu_build_id        "};
	// >> ptr[134]=0x007f8878be2bfc; str={"loadElf2Process                     "};
	// >> ptr[135]=0x007f8878be2c0c; str={"__gmon_start__                      "};
	// >> ptr[136]=0x007f8878be2c1b; str={"stat@GLIBC_2.33                     "};
	// >> ptr[137]=0x007f8878be2c2b; str={"__dso_handle                        "};
	// >> ptr[138]=0x007f8878be2c38; str={"parse_sect_plt_got                  "};
	// >> ptr[139]=0x007f8878be2c4b; str={"_IO_stdin_used                      "};
	// >> ptr[140]=0x007f8878be2c5a; str={"parseElfData                        "};
	// >> ptr[141]=0x007f8878be2c67; str={"parse_sect_init_array               "};
	// >> ptr[142]=0x007f8878be2c7d; str={"sect_run_seqs                       "};
	// >> ptr[143]=0x007f8878be2c8b; str={"parse_process                       "};
	// >> ptr[144]=0x007f8878be2c99; str={"DumpPtr2Str                         "};
	// >> ptr[145]=0x007f8878be2ca5; str={"malloc@GLIBC_2.2.5                  "};
	// >> ptr[146]=0x007f8878be2cb8; str={"sect_funcs                          "};
	// >> ptr[147]=0x007f8878be2cc3; str={"after_main_func                     "};
	// >> ptr[148]=0x007f8878be2cd3; str={"_end                                "};
	// >> ptr[149]=0x007f8878be2cd8; str={"vprintf@GLIBC_2.2.5                 "};
	// >> ptr[150]=0x007f8878be2cec; str={"myrelf_main                         "};
	// >> ptr[151]=0x007f8878be2cf8; str={"parse_sect_text                     "};
	// >> ptr[152]=0x007f8878be2d08; str={"DumpPtr                             "};
	// >> ptr[153]=0x007f8878be2d10; str={"my_fini02                           "};
	// >> ptr[154]=0x007f8878be2d1a; str={"parse_sect_data                     "};
	// >> ptr[155]=0x007f8878be2d2a; str={"printElf64SectHeaders1              "};
	// >> ptr[156]=0x007f8878be2d41; str={"parse_sect_debug_line               "};
	// >> ptr[157]=0x007f8878be2d57; str={"parseElf64SectBodys                 "};
	// >> ptr[158]=0x007f8878be2d6b; str={"__bss_start                         "};
	// >> ptr[159]=0x007f8878be2d77; str={"parse_sect_dynstr                   "};
	// >> ptr[160]=0x007f8878be2d89; str={"parse_sect_rela_plt_bak             "};
	// >> ptr[161]=0x007f8878be2da1; str={"printElf64ProgHeader                "};
	// >> ptr[162]=0x007f8878be2db6; str={"parse_sect_debug_abbrev             "};
	// >> ptr[163]=0x007f8878be2dce; str={"parse_sect_bss                      "};
	// >> ptr[164]=0x007f8878be2ddd; str={"parse_sect_eh_frame_hdr             "};
	// >> ptr[165]=0x007f8878be2df5; str={"try_disa_isdn                       "};
	// >> ptr[166]=0x007f8878be2e03; str={"printElf64SectHeaders               "};
	// >> ptr[167]=0x007f8878be2e19; str={"parse_sect_rodata                   "};
	// >> ptr[168]=0x007f8878be2e2b; str={"printElf64Header                    "};
	// >> ptr[169]=0x007f8878be2e3c; str={"parseElf64ProgHeaders               "};
	// >> ptr[170]=0x007f8878be2e52; str={"my_init03                           "};
	// >> ptr[171]=0x007f8878be2e5c; str={"my_init01                           "};
	// >> ptr[172]=0x007f8878be2e66; str={"fopen@GLIBC_2.2.5                   "};
	// >> ptr[173]=0x007f8878be2e78; str={"getDataFromElfFile                  "};
	// >> ptr[174]=0x007f8878be2e8b; str={"before_main_func                    "};
	// >> ptr[175]=0x007f8878be2e9c; str={"parse_sect_rela_plt                 "};
	// >> ptr[176]=0x007f8878be2eb0; str={"parseElf64ProgHeader                "};
	// >> ptr[177]=0x007f8878be2ec5; str={"parse_sect_plt_sec                  "};
	// >> ptr[178]=0x007f8878be2ed8; str={"parse_sect_gnu_hash                 "};
	// >> ptr[179]=0x007f8878be2eec; str={"printElf64SectHeader                "};
	// >> ptr[180]=0x007f8878be2f01; str={"__TMC_END__                         "};
	// >> ptr[181]=0x007f8878be2f0d; str={"_ITM_registerTMCloneTable           "};
	// >> ptr[182]=0x007f8878be2f27; str={"parseElf64SectHeader                "};
	// >> ptr[183]=0x007f8878be2f3c; str={"parse_sect_debug_line_str           "};
	// >> ptr[184]=0x007f8878be2f56; str={"__cxa_finalize@GLIBC_2.2.5          "};
	// >> ptr[185]=0x007f8878be2f71; str={"parse_sect_gnu_version_r            "};
	// >> ptr[186]=0x007f8878be2f8a; str={"xhexdump                            "};
	// >> ptr[187]=0x007f8878be2f93; str={"__ctype_b_loc@GLIBC_2.3             "};
	// >> ptr[188]=0x007f8878be2fab; str={"                                    "};
	// ===========================================================================
	elfObject.pElf64StrTab = (char*)pData;

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

int parse_sect_dynstr(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	//typedef struct {
	//        Elf64_Word      sh_name      = 0x69;
	//        Elf64_Word      sh_type      = 0x3;
	//        Elf64_Xword     sh_flags     = 0x2;
	//        Elf64_Addr      sh_addr      = 0x5e8;
	//        Elf64_Off       sh_offset    = 0x5e8;
	//        Elf64_Xword     sh_size      = 0x122;
	//        Elf64_Word      sh_link      = 0x0;
	//        Elf64_Word      sh_info      = 0x0;
	//        Elf64_Xword     sh_addralign = 0x1;
	//        Elf64_Xword     sh_entsize   = 0x0;
	//    } Elf64_Shdr* pShdr(0x7f6ee76ff2f0);

	xhexdump(pData, iLen+8);
	// =>> func:xhexdump(0x7fbe2fa365f8, 298) is called. @line(29582)
	//=================================================================================
	//0x7fbe2fa365f8|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|00 5f 5f 63 78 61 5f 66  69 6e 61 6c 69 7a 65 00|.__cxa_finalize.|
	//    //00000010|6d 61 6c 6c 6f 63 00 5f  5f 61 73 73 65 72 74 5f|malloc.__assert_|
	//    //00000020|66 61 69 6c 00 73 74 61  74 00 5f 5f 6c 69 62 63|fail.stat.__libc|
	//    //00000030|5f 73 74 61 72 74 5f 6d  61 69 6e 00 73 74 72 63|_start_main.strc|
	//    //00000040|6d 70 00 66 6f 70 65 6e  00 66 63 6c 6f 73 65 00|mp.fopen.fclose.|
	//    //00000050|5f 5f 63 74 79 70 65 5f  62 5f 6c 6f 63 00 70 75|__ctype_b_loc.pu|
	//    //00000060|74 73 00 66 72 65 65 00  73 74 72 6c 65 6e 00 76|ts.free.strlen.v|
	//    //00000070|70 72 69 6e 74 66 00 66  72 65 61 64 00 70 75 74|printf.fread.put|
	//    //00000080|63 68 61 72 00 5f 5f 73  74 61 63 6b 5f 63 68 6b|char.__stack_chk|
	//    //00000090|5f 66 61 69 6c 00 63 61  6c 6c 6f 63 00 6c 69 62|_fail.calloc.lib|
	//    //000000a0|63 2e 73 6f 2e 36 00 47  4c 49 42 43 5f 32 2e 33|c.so.6.GLIBC_2.3|
	//    //000000b0|00 47 4c 49 42 43 5f 32  2e 33 33 00 47 4c 49 42|.GLIBC_2.33.GLIB|
	//    //000000c0|43 5f 32 2e 34 00 47 4c  49 42 43 5f 32 2e 33 34|C_2.4.GLIBC_2.34|
	//    //000000d0|00 47 4c 49 42 43 5f 32  2e 32 2e 35 00 5f 49 54|.GLIBC_2.2.5._IT|
	//    //000000e0|4d 5f 64 65 72 65 67 69  73 74 65 72 54 4d 43 6c|M_deregisterTMCl|
	//    //000000f0|6f 6e 65 54 61 62 6c 65  00 5f 5f 67 6d 6f 6e 5f|oneTable.__gmon_|
	//    //00000100|73 74 61 72 74 5f 5f 00  5f 49 54 4d 5f 72 65 67|start__._ITM_reg|
	//    //00000110|69 73 74 65 72 54 4d 43  6c 6f 6e 65 54 61 62 6c|isterTMCloneTabl|
	//    //00000120|65 00 00 00 02 00 02 00  03 00                  |e.........      |
	//    =============================================================================

	DumpPtr2Str(pData, iLen, 1000);
	//===========================================================================
	//>> ptr[000]=0x007fbe2fa365f9; str={"__cxa_finalize                      "};
	//>> ptr[001]=0x007fbe2fa36608; str={"malloc                              "};
	//>> ptr[002]=0x007fbe2fa3660f; str={"__assert_fail                       "};
	//>> ptr[003]=0x007fbe2fa3661d; str={"stat                                "};
	//>> ptr[004]=0x007fbe2fa36622; str={"__libc_start_main                   "};
	//>> ptr[005]=0x007fbe2fa36634; str={"strcmp                              "};
	//>> ptr[006]=0x007fbe2fa3663b; str={"fopen                               "};
	//>> ptr[007]=0x007fbe2fa36641; str={"fclose                              "};
	//>> ptr[008]=0x007fbe2fa36648; str={"__ctype_b_loc                       "};
	//>> ptr[009]=0x007fbe2fa36656; str={"puts                                "};
	//>> ptr[010]=0x007fbe2fa3665b; str={"free                                "};
	//>> ptr[011]=0x007fbe2fa36660; str={"strlen                              "};
	//>> ptr[012]=0x007fbe2fa36667; str={"vprintf                             "};
	//>> ptr[013]=0x007fbe2fa3666f; str={"fread                               "};
	//>> ptr[014]=0x007fbe2fa36675; str={"putchar                             "};
	//>> ptr[015]=0x007fbe2fa3667d; str={"__stack_chk_fail                    "};
	//>> ptr[016]=0x007fbe2fa3668e; str={"calloc                              "};
	//>> ptr[017]=0x007fbe2fa36695; str={"libc.so.6                           "};
	//>> ptr[018]=0x007fbe2fa3669f; str={"GLIBC_2.3                           "};
	//>> ptr[019]=0x007fbe2fa366a9; str={"GLIBC_2.33                          "};
	//>> ptr[020]=0x007fbe2fa366b4; str={"GLIBC_2.4                           "};
	//>> ptr[021]=0x007fbe2fa366be; str={"GLIBC_2.34                          "};
	//>> ptr[022]=0x007fbe2fa366c9; str={"GLIBC_2.2.5                         "};
	//>> ptr[023]=0x007fbe2fa366d5; str={"_ITM_deregisterTMCloneTable         "};
	//>> ptr[024]=0x007fbe2fa366f1; str={"__gmon_start__                      "};
	//>> ptr[025]=0x007fbe2fa36700; str={"_ITM_registerTMCloneTable           "};
	//>> ptr[026]=0x007fbe2fa3671a; str={"                                    "};
	//===========================================================================

	elfObject.pElf64DynStr = (char*)pData;

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

//变长数据结构
int parse_sect_gnu_version(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);

	#define SHT_SUNW_verdef  0x6ffffffd
	#define SHT_SUNW_verneed 0x6ffffffe
	#define SHT_SUNW_versym  0x6fffffff

	//typedef struct {
	//	Elf64_Word      sh_name      = 0x71;       //.gnu.version
	//	Elf64_Word      sh_type      = 0x6fffffff; /* Symbol versions */
	//	Elf64_Xword     sh_flags     = 0x2;
	//	Elf64_Addr      sh_addr      = 0x70c;
	//	Elf64_Off       sh_offset    = 0x70c;
	//	Elf64_Xword     sh_size      = 0x2c;
	//	Elf64_Word      sh_link      = 0x6;
	//	Elf64_Word      sh_info      = 0x0;
	//	Elf64_Xword     sh_addralign = 0x2;
	//	Elf64_Xword     sh_entsize   = 0x2;
	//} Elf64_Shdr* pShdr(0x55803e581890);

	xhexdump(pData, iLen+8);
	//=>> func:xhexdump(0x7f6cfc71371a, 52) is called. @line(29582)
	//=================================================================================
	//0x7f6cfc71371a|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|00 00 02 00 02 00 03 00  01 00 02 00 02 00 02 00|................|
	//    //00000010|02 00 04 00 02 00 02 00  02 00 02 00 01 00 05 00|................|
	//    //00000020|02 00 02 00 02 00 01 00  06 00 02 00 00 00 01 00|................|
	//    //00000030|05 00 9d 00                                     |....            |
	//    =============================================================================

	printf("        Version symbols section .gnu.version contains %ld entries: \n", pSectHeader->sh_size/pSectHeader->sh_entsize);

	for(int i=0; i<pSectHeader->sh_size/pSectHeader->sh_entsize ; i++)
	{
		printf("        >> sect->gnu_version[%02d] = 0x%08x;\n", i, *(Elf64_Word*)(pData+pSectHeader->sh_entsize*i));
	}

	//Version symbols section .gnu.version contains 22 entries:
	//    >> sect->gnu_version[00] = 0x00020000;
	//    >> sect->gnu_version[01] = 0x00020002;
	//    >> sect->gnu_version[02] = 0x00030002;
	//    >> sect->gnu_version[03] = 0x00010003;
	//    >> sect->gnu_version[04] = 0x00020001;
	//    >> sect->gnu_version[05] = 0x00020002;
	//    >> sect->gnu_version[06] = 0x00020002;
	//    >> sect->gnu_version[07] = 0x00020002;
	//    >> sect->gnu_version[08] = 0x00040002;
	//    >> sect->gnu_version[09] = 0x00020004;
	//    >> sect->gnu_version[10] = 0x00020002;
	//    >> sect->gnu_version[11] = 0x00020002;
	//    >> sect->gnu_version[12] = 0x00020002;
	//    >> sect->gnu_version[13] = 0x00010002;
	//    >> sect->gnu_version[14] = 0x00050001;
	//    >> sect->gnu_version[15] = 0x00020005;
	//    >> sect->gnu_version[16] = 0x00020002;
	//    >> sect->gnu_version[17] = 0x00020002;
	//    >> sect->gnu_version[18] = 0x00010002;
	//    >> sect->gnu_version[19] = 0x00060001;
	//    >> sect->gnu_version[20] = 0x00020006;
	//    >> sect->gnu_version[21] = 0x00000002;

	printf(
		"        Version symbols section .gnu.version contains 21 entries:                    \n"
		"        Addr: 0x00000000000006ec  Offset: 0x0006ec  Link: 6 (.dynsym)                \n"
		"        000:   0 (*local*)       2 (GLIBC_2.2.5)   2 (GLIBC_2.2.5)   3 (GLIBC_2.34)  \n"
		"        004:   1 (*global*)      2 (GLIBC_2.2.5)   2 (GLIBC_2.2.5)   2 (GLIBC_2.2.5) \n"
		"        008:   4 (GLIBC_2.4)     2 (GLIBC_2.2.5)   2 (GLIBC_2.2.5)   2 (GLIBC_2.2.5) \n"
		"        00c:   2 (GLIBC_2.2.5)   1 (*global*)      5 (GLIBC_2.33)    2 (GLIBC_2.2.5) \n"
		"        010:   2 (GLIBC_2.2.5)   2 (GLIBC_2.2.5)   1 (*global*)      6 (GLIBC_2.3)   \n"
		"        014:   2 (GLIBC_2.2.5)                                                       \n"
		);

	xlog_info("        \e[32m====================================================================\e[0m\n\n");
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}


int parse_sect_gnu_version_r(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);

	//typedef struct {
	//		Elf64_Word      sh_name      = 0x7e;
	//		Elf64_Word      sh_type      = 0x6ffffffe;
	//		Elf64_Xword     sh_flags     = 0x2;
	//		Elf64_Addr      sh_addr      = 0x738;
	//		Elf64_Off       sh_offset    = 0x738;
	//		Elf64_Xword     sh_size      = 0x60;
	//		Elf64_Word      sh_link      = 0x7;
	//		Elf64_Word      sh_info      = 0x1;
	//		Elf64_Xword     sh_addralign = 0x8;
	//		Elf64_Xword     sh_entsize   = 0x0;
	//	} Elf64_Shdr* pShdr(0x55803e5818d0);

	xhexdump(pData, iLen+8);

	for(int i=0; i<pSectHeader->sh_info; i++)
	{
		//typedef struct {
		//Elf64_Half      vn_version;
		//Elf64_Half      vn_cnt;
		//Elf64_Word      vn_file;
		//Elf64_Word      vn_aux;
		//Elf64_Word      vn_next;
		//} Elf64_Verneed;

		Elf64_Verneed* pent = (Elf64_Verneed*)(pData+i*sizeof(Elf64_Verneed));

		printf("        typedef struct {\n");
		printf("              Elf64_Half      vn_version   = 0x%x;    \n", pent->vn_version);
		printf("              Elf64_Half      vn_cnt       = 0x%x;    \n", pent->vn_cnt    );
		printf("              Elf64_Word      vn_file      = 0x%x;    \n", pent->vn_file   );
		printf("              Elf64_Word      vn_aux       = 0x%x;    \n", pent->vn_aux    );
		printf("              Elf64_Word      vn_next      = 0x%x;    \n", pent->vn_next   );
		printf("        } Elf64_Verneed(%p);\n\n", pent);

		//        typedef struct {
		//              Elf64_Half      vn_version   = 0x1;
		//              Elf64_Half      vn_cnt       = 0x5;
		//              Elf64_Word      vn_file      = 0x9d;
		//              Elf64_Word      vn_aux       = 0x10;
		//              Elf64_Word      vn_next      = 0x0;
		//        } Elf64_Verneed(0x7f926f5f1748);

		printf("        vna_hash   vna_flags  vna_other  vna_name   vna_next\n");
		for(int j=0; j<pent->vn_cnt; j++)
		{
			Elf64_Vernaux *eaux = (Elf64_Vernaux*)(pData+i*sizeof(Elf64_Verneed)+j*sizeof(Elf64_Vernaux));
			//printf("        typedef struct {\n");
			//printf("            Elf64_Word      vna_hash  = 0x%x;  \n", eaux->vna_hash );
			//printf("            Elf64_Half      vna_flags = 0x%x;  \n", eaux->vna_flags);
			//printf("            Elf64_Half      vna_other = 0x%x;  \n", eaux->vna_other);
			//printf("            Elf64_Word      vna_name  = 0x%x;  \n", eaux->vna_name );
			//printf("            Elf64_Word      vna_next  = 0x%x;  \n", eaux->vna_next );
			//printf("        } Elf64_Vernaux(%p);\n", eaux);

			//printf(" vna_hash   vna_flags  vna_other  vna_name   vna_next\n");
			printf("        0x%08x 0x%08x 0x%08x 0x%08x 0x%08x\n",
							eaux->vna_hash ,
							eaux->vna_flags,
							eaux->vna_other,
							eaux->vna_name ,
							eaux->vna_next );
		}

		//vna_hash   vna_flags  vna_other  vna_name   vna_next
		//0x00050001 0x0000009d 0x00000000 0x00000010 0x00000000
		//0x0d696913 0x00000000 0x00000006 0x000000a7 0x00000010
		//0x069691b3 0x00000000 0x00000005 0x000000b1 0x00000010
		//0x0d696914 0x00000000 0x00000004 0x000000bc 0x00000010
		//0x069691b4 0x00000000 0x00000003 0x000000c6 0x00000010
	}

	printf("        section data size = %ld/%d\n", sizeof(Elf64_Verneed)+5*sizeof(Elf64_Vernaux), iLen);
	//section data size = 96/96

	printf(
		"        //Version needs section '.gnu.version_r' contains 1 entry:      \n"
		"        // Addr: 0x0000000000000718  Offset: 0x000718  Link: 7 (.dynstr)\n"
		"        //  000000:   Version: 1      File: libc.so.6  Cnt: 5           \n"
		"        //  0x0010:   Name: GLIBC_2.3  Flags: none  Version: 6          \n"
		"        //  0x0020:   Name: GLIBC_2.33  Flags: none  Version: 5         \n"
		"        //  0x0030:   Name: GLIBC_2.4  Flags: none  Version: 4          \n"
		"        //  0x0040:   Name: GLIBC_2.34  Flags: none  Version: 3         \n"
		"        //  0x0050:   Name: GLIBC_2.2.5  Flags: none  Version: 2        \n"
	);

	//typedef struct {
    //    Elf64_Half      vd_version;
    //    Elf64_Half      vd_flags;
    //    Elf64_Half      vd_ndx;
    //    Elf64_Half      vd_cnt;
    //    Elf64_Word      vd_hash;
    //    Elf64_Word      vd_aux;
    //    Elf64_Word      vd_next;
	//} Elf64_Verdef;
	//Elf64_Verdef* pVerDef = pData;

	xlog_info("        \e[32m========================================================\e[0m\n\n");
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

int parse_sect_note_ABI_tag(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	//typedef struct {
	//         Elf64_Word      sh_name      = 0x49;
	//         Elf64_Word      sh_type      = 0x7;
	//         Elf64_Xword     sh_flags     = 0x2;
	//         Elf64_Addr      sh_addr      = 0x38c;
	//         Elf64_Off       sh_offset    = 0x38c;
	//         Elf64_Xword     sh_size      = 0x20;
	//         Elf64_Word      sh_link      = 0x0;
	//         Elf64_Word      sh_info      = 0x0;
	//         Elf64_Xword     sh_addralign = 0x4;
	//         Elf64_Xword     sh_entsize   = 0x0;
	//     } Elf64_Shdr* pShdr(0x7f95c11e0208);

	xhexdump(pData, iLen+8);
    //=>> func:xhexdump(0x7f00c576e39c, 40) is called. @line(29582)
    //=================================================================================
    //0x7f00c576e39c|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
    //    -----------------------------------------------------------------------------
    //    //00000000|04 00 00 00 10 00 00 00  01 00 00 00 47 4e 55 00|............GNU.|
    //    //00000010|00 00 00 00 03 00 00 00  02 00 00 00 00 00 00 00|................|
    //    //00000020|00 00 00 00 02 00 00 00                         |........        |
    //    =============================================================================

	typedef struct {
			unsigned char	namesz[4];
			unsigned char	descsz[4];
			unsigned char	type[4];
			char			name[1];
		} NoteRawHdr;
	NoteRawHdr* pNote = (NoteRawHdr*)pData;
	printf("        >> pNote = {%08x, %08x, %08x, %s};\n\n", 
			*(unsigned int*)pNote->namesz, *(unsigned int*)pNote->descsz, *(unsigned int*)pNote->type, pNote->name);

	// >> pNote = {00000004, 00000010, 00000001, GNU};

	typedef struct NoteParsed {
		unsigned long	namesz;
		unsigned long	descsz;
		unsigned long	type;
		char *			namedata;
		char *			descdata;
		} NoteParsed;

	NoteParsed note_obj;
	note_obj.namesz = *(unsigned int*)pNote->namesz;
	note_obj.descsz = *(unsigned int*)pNote->descsz;
	note_obj.type   = *(unsigned int*)pNote->type;
	note_obj.namedata = (char*)(pNote->name);
	note_obj.descdata = (char*)(pNote->name)+note_obj.namesz;
	printf("        >> note_obj = {%08lx, %08lx, %08lx, %s, %s};\n\n", 
			note_obj.namesz, 
			note_obj.descsz, 
			note_obj.type, 
			note_obj.namedata, 
			"temp");

	xhexdump(note_obj.descdata, note_obj.descsz);
	//=>> func:xhexdump(0x7f00c576e3ac, 16) is called. @line(29582)
	//   =================================================================================
	//   0x7f00c576e3ac|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//       -----------------------------------------------------------------------------
	//       //00000000|00 00 00 00 03 00 00 00  02 00 00 00 00 00 00 00|................|
	//       =============================================================================

	// >> pNote    = {00000004, 00000010, 00000001, GNU};
	// >> note_obj = {00000004, 00000010, 00000001, GNU, };
	////00000000|00 00 00 00 03 00 00 00  02 00 00 00 00 00 00 00|
	//#define NT_GNU_ABI_TAG		1  //note_obj.type

	printf(
		"        //Displaying notes found in: .note.ABI-tag                                \n"
		"        //  Owner                Data size        Description                     \n"
		"        //  GNU                  0x00000010       NT_GNU_ABI_TAG (ABI version tag)\n"
		"        //    OS: Linux, ABI: 3.2.0                                               \n"
	);

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

int parse_sect_note_gnu_build(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);

	xhexdump(pData, iLen+8);

	typedef struct {
		unsigned char	namesz[4];
		unsigned char	descsz[4];
		unsigned char	type  [4];
		char			name  [1];
	} NoteRawHdr;

	NoteRawHdr* pNote = (NoteRawHdr*)pData;
	printf("        >> pNote = {%08x, %08x, %08x, %s};\n\n", 
				*(unsigned int*)pNote->namesz, *(unsigned int*)pNote->descsz, *(unsigned int*)pNote->type, pNote->name);

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

int parse_sect_note_gnu_build_id(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	//typedef struct {
	//        Elf64_Word      sh_name      = 0x36;
	//        Elf64_Word      sh_type      = 0x7;
	//        Elf64_Xword     sh_flags     = 0x2;
	//        Elf64_Addr      sh_addr      = 0x368;
	//        Elf64_Off       sh_offset    = 0x368;
	//        Elf64_Xword     sh_size      = 0x24;
	//        Elf64_Word      sh_link      = 0x0;
	//        Elf64_Word      sh_info      = 0x0;
	//        Elf64_Xword     sh_addralign = 0x4;
	//        Elf64_Xword     sh_entsize   = 0x0;
	//    } Elf64_Shdr* pShdr(0x7f0e96de01d8);

	xhexdump(pData, iLen);
	//=>> func:xhexdump(0x7f1c66c2c378, 36) is called. @line(29582)
	//=================================================================================
	//0x7f1c66c2c378|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|04 00 00 00 14 00 00 00  03 00 00 00 47 4e 55 00|............GNU.|
	//    //00000010|22 73 e6 0b ca df bf 41  4d e9 a7 cf 02 21 eb 76|"s.....AM....!.v|
	//    //00000020|fe 94 08 8e                                     |....            |
	//    =============================================================================

	typedef struct {
		unsigned char	namesz[4];
		unsigned char	descsz[4];
		unsigned char	type  [4];
		char			name  [1];
	} NoteRawHdr;

	NoteRawHdr* pNote = (NoteRawHdr*)pData;
	printf("        >> pNote = {%08x, %08x, %08x, %s};\n\n", 
				*(unsigned int*)pNote->namesz, *(unsigned int*)pNote->descsz, *(unsigned int*)pNote->type, pNote->name);

	typedef struct NoteParsed {
		unsigned long	namesz;
		unsigned long	descsz;
		unsigned long	type;
		char *			namedata;
		char *			descdata;
		} NoteParsed;

	NoteParsed note_obj;
	note_obj.namesz = *(unsigned int*)pNote->namesz;
	note_obj.descsz = *(unsigned int*)pNote->descsz;
	note_obj.type   = *(unsigned int*)pNote->type;
	note_obj.namedata = (char*)(pNote->name);
	note_obj.descdata = (char*)(pNote->name)+note_obj.namesz;
	printf("        >> note_obj = {%08lx, %08lx, %08lx, %s, %s};\n\n", 
			note_obj.namesz, note_obj.descsz, note_obj.type, note_obj.namedata, "temp");

	//    >> pNote = {00000004, 00000014, 00000003, GNU};
	//    >> note_obj = {00000004, 00000014, 00000003, GNU, temp};

	xhexdump(note_obj.descdata, note_obj.descsz);
	//=>> func:xhexdump(0x7f1c66c2c388, 20) is called. @line(29582)
	//=================================================================================
	//0x7f1c66c2c388|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|22 73 e6 0b ca df bf 41  4d e9 a7 cf 02 21 eb 76|"s.....AM....!.v|
	//    //00000010|fe 94 08 8e                                     |....            |
	//    =============================================================================

	printf(
		"        //Displaying notes found in: .note.gnu.build-id                                       \n"
		"        //  Owner                Data size        Description                                 \n"
		"        //  GNU                  0x00000014       NT_GNU_BUILD_ID (unique build ID bitstring) \n"
		"        //    Build ID: ef71a2e5cdad087b67bdfaa983d5a62bf1058d42                              \n"
	);
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);

	return 0;
}

int parse_sect_note_gnu_property(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);

	//typedef struct {
	//          Elf64_Word      sh_name      = 0x23;
	//          Elf64_Word      sh_type      = 0x7;
	//          Elf64_Xword     sh_flags     = 0x2;
	//          Elf64_Addr      sh_addr      = 0x338;
	//          Elf64_Off       sh_offset    = 0x338;
	//          Elf64_Xword     sh_size      = 0x30;
	//          Elf64_Word      sh_link      = 0x0;
	//          Elf64_Word      sh_info      = 0x0;
	//          Elf64_Xword     sh_addralign = 0x8;
	//          Elf64_Xword     sh_entsize   = 0x0;
	//      } Elf64_Shdr* pShdr(0x7f28f66bf198);

	xhexdump(pData, iLen+8);
	//=>> func:xhexdump(0x7f28f669e348, 56) is called. @line(29582)
	//=================================================================================
	//0x7f28f669e348|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|04 00 00 00 20 00 00 00  05 00 00 00 47 4e 55 00|.... .......GNU.|
	//    //00000010|02 00 00 c0 04 00 00 00  03 00 00 00 00 00 00 00|................|
	//    //00000020|02 80 00 c0 04 00 00 00  01 00 00 00 00 00 00 00|................|
	//    //00000030|04 00 00 00 14 00 00 00                         |........        |
	//    =============================================================================

	typedef struct {
		unsigned char	namesz[4];
		unsigned char	descsz[4];
		unsigned char	type  [4];
		char			name  [1];
	} NoteRawHdr;

	NoteRawHdr* pNote = (NoteRawHdr*)pData;
	printf("        >> pNote = {%08x, %08x, %08x, %s};\n\n", 
				*(unsigned int*)pNote->namesz, *(unsigned int*)pNote->descsz, *(unsigned int*)pNote->type, pNote->name);

	typedef struct NoteParsed {
		unsigned long	namesz;
		unsigned long	descsz;
		unsigned long	type;
		char *			namedata;
		char *			descdata;
		} NoteParsed;

	NoteParsed note_obj;
	note_obj.namesz = *(unsigned int*)pNote->namesz;
	note_obj.descsz = *(unsigned int*)pNote->descsz;
	note_obj.type   = *(unsigned int*)pNote->type;
	note_obj.namedata = (char*)(pNote->name);
	note_obj.descdata = (char*)(pNote->name)+note_obj.namesz;
	printf("        >> note_obj = {%08lx, %08lx, %08lx, %s, %s};\n\n", 
			note_obj.namesz, 
			note_obj.descsz, 
			note_obj.type, 
			note_obj.namedata, 
			"temp");

	xhexdump(note_obj.descdata, note_obj.descsz);

	//=>> func:xhexdump(0x7f28f669e358, 32) is called. @line(29582)
	//=================================================================================
	//0x7f28f669e358|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|02 00 00 c0 04 00 00 00  03 00 00 00 00 00 00 00|................|
	//    //00000010|02 80 00 c0 04 00 00 00  01 00 00 00 00 00 00 00|................|
	//    =============================================================================

	printf(
		"        Displaying notes found in: .note.gnu.property               \n"
		"        Owner                Data size        Description           \n"
		"        GNU                  0x00000020       NT_GNU_PROPERTY_TYPE_0\n"
		"           Properties: x86 feature: IBT, SHSTK                      \n"
		"               x86 ISA needed: x86-64-baseline                      \n"
		);

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}


//#大致意思就是目前默认生成新的hash表, 也就是.gnu.hash
//#实例代码更接近实际
//#最为详细

int parse_sect_gnu_hash(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	//typedef struct {
	//         Elf64_Word      sh_name      = 0x57;
	//         Elf64_Word      sh_type      = 0x6ffffff6;
	//         Elf64_Xword     sh_flags     = 0x2;
	//         Elf64_Addr      sh_addr      = 0x3b0;
	//         Elf64_Off       sh_offset    = 0x3b0;
	//         Elf64_Xword     sh_size      = 0x24;
	//         Elf64_Word      sh_link      = 0x6;
	//         Elf64_Word      sh_info      = 0x0;
	//         Elf64_Xword     sh_addralign = 0x8;
	//         Elf64_Xword     sh_entsize   = 0x0;
	//     } Elf64_Shdr* pShdr(0x7f28f66bf258);

	xhexdump(pData, iLen+8);
	//=>> func:xhexdump(0x7f07a7d0f3c0, 44) is called. @line(29582)
	//=================================================================================
	//0x7f07a7d0f3c0|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|02 00 00 00 15 00 00 00  01 00 00 00 06 00 00 00|................|
	//    //00000010|00 00 81 00 00 00 00 00  15 00 00 00 00 00 00 00|................|
	//    //00000020|d1 65 ce 6d 00 00 00 00  00 00 00 00            |.e.m........    |
	//    =============================================================================

	int nbucket = *(int*)pData;
	int nchain  = *(int*)(pData+sizeof(int));
	printf("        >>>> elf hash nbucket = %d; nchain = %d; \n", nbucket, nchain);
	for(int i=0; i<nbucket; i++)
	{

		printf("        >>>> backet[%02d] = 0x%08x;\n", i, *(int*)(pData+(2+i)*sizeof(int)));
	}

	for(int i=0; i<nchain; i++)
	{
		printf("        >>>> chains[%02d] = 0x%02x;\n", i, *(unsigned char*)(pData+(2+nbucket+i)*sizeof(int)));
	}

	//    >>>> elf hash nbucket = 2; nchain = 21;
	//    >>>> backet[00] = 0x00000001;
	//    >>>> backet[01] = 0x00000006;
	//    >>>> chains[00] = 0x00;
	//    >>>> chains[01] = 0x00;
	//    >>>> chains[02] = 0x15;
	//    >>>> chains[03] = 0x00;
	//    >>>> chains[04] = 0xd1;
	//    >>>> chains[05] = 0x00;
	//    >>>> chains[06] = 0x00;
	//    >>>> chains[07] = 0x00;
	//    >>>> chains[08] = 0x00;
	//    >>>> chains[09] = 0x00;
	//    >>>> chains[10] = 0x00;
	//    >>>> chains[11] = 0x00;
	//    >>>> chains[12] = 0x63;
	//    >>>> chains[13] = 0x12;
	//    >>>> chains[14] = 0x00;
	//    >>>> chains[15] = 0x00;
	//    >>>> chains[16] = 0x00;
	//    >>>> chains[17] = 0x00;
	//    >>>> chains[18] = 0x7d;
	//    >>>> chains[19] = 0x12;
	//    >>>> chains[20] = 0x00;

	printf(
		"        //Histogram for .gnu.hash bucket list length (total of 2 buckets): \n"
		"        // Length  Number     ? of total  Coverage                         \n"
		"        //      0  1          ( 50.0 p)                                    \n"
		"        //      1  1          ( 50.0 p)    100.0p                          \n"
	);

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

//=================================================================================================
//一个符号表，存放在程序中定义和引用的函数和全局变量的信息
int parse_sect_symtab(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);

	xhexdump(pData, 16*10);
	if(1)
	{
		unsigned char* pSymTabData = pData;
		Elf64_Sym** ppSymEnts = malloc((sizeof(Elf64_Sym*))*(pSectHeader->sh_size/pSectHeader->sh_entsize+1));
		for(int i=0; i<(pSectHeader->sh_size/pSectHeader->sh_entsize); i++)
		{
			Elf64_Sym* pSymEnt = (Elf64_Sym*)(pSymTabData + sizeof(Elf64_Sym)*i);
			*(ppSymEnts+i) = pSymEnt;
		}

		xlog_info("\n");
		char* pStrTab = elfObject.pElf64StrTab; //strtab 临时数据
		xlog_info("          =================================================================\n");
		xlog_info("          Symbol table '.symtab' contains %d entries:\n", (int)(pSectHeader->sh_size/pSectHeader->sh_entsize));
		xlog_info("             Num:    Value  Size Type    Bind   Vis      Ndx  Name  NameStr\n");
		int icnt = 0;
		for(int i=0; i<pSectHeader->sh_size/pSectHeader->sh_entsize; i++)
		{
			Elf64_Sym* pSymEnt = ppSymEnts[i];
			if(//    (ELF64_ST_TYPE(pSymEnt->st_info)) == 2
				//&& (ELF64_ST_BIND(pSymEnt->st_info)) == 1 
				//&& pSymEnt->st_shndx == 0x10
				1)
			{
				xlog_info("             \e[1m%03d: %8llx %5lld  %02x      %02x    %02x       %04x %04x  %s\e[0m\n", icnt++, 
										pSymEnt->st_value, 
										pSymEnt->st_size, 
										(ELF64_ST_TYPE(pSymEnt->st_info)), 
										(ELF64_ST_BIND(pSymEnt->st_info)), 
										(ELF64_ST_VISIBILITY(pSymEnt->st_other)), 
										pSymEnt->st_shndx,
										pSymEnt->st_name,
										pStrTab == NULL ? "tempstr":(pStrTab+pSymEnt->st_name));
			}
		}
		//xlog_info("             ... ...\n");
		xlog_info("          =================================================================\n\n");
	}

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

int parse_sect_dynamic(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, iLen);

	if(1)
	{
		Elf64_Dyn** ppDynEnts = malloc((sizeof(Elf64_Dyn*))*(pSectHeader->sh_size/pSectHeader->sh_entsize+2));
		unsigned char* pSecDynBody = pData;

		for(int i=0; i<(pSectHeader->sh_size/pSectHeader->sh_entsize); i++)
		{
			*(ppDynEnts+i) = (Elf64_Dyn*)(pSecDynBody + sizeof(Elf64_Dyn)*i);
		}

		xlog_info("          Dynamic section at offset ? contains %d entries:\n", (int)(pSectHeader->sh_size/pSectHeader->sh_entsize));
		xlog_info("               Tag                 Type                Name                Value\n");

		for(int i=0; i<(pSectHeader->sh_size/pSectHeader->sh_entsize); i++)
		{
			Elf64_Dyn* pDynEnt = ppDynEnts[i];

			xlog_info("          [%02d]\e[1m 0x%016llx  0x????????          0x%016llx  0x%016llx\e[0m\n",
										i,
										pDynEnt->d_tag,
										//0,
										pDynEnt->d_un.d_val,
										pDynEnt->d_un.d_ptr
										);
		}
	}

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}


int parse_sect_dynsym(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, iLen);

	if(1)
	{
		unsigned char* pDynSymData = pData;
		Elf64_Sym** ppSymEnts = malloc(sizeof(Elf64_Sym*) * (pSectHeader->sh_size/pSectHeader->sh_entsize+1));

		for(int i=0; i<(pSectHeader->sh_size/pSectHeader->sh_entsize); i++)
		{
			*(ppSymEnts+i) = (Elf64_Sym*)(pDynSymData + sizeof(Elf64_Sym)*i);
		}

		elfObject.ppSymEnts = ppSymEnts;

		xhexdump(elfObject.ppSymEnts, 16*20);
		DumpPtr((void*)elfObject.ppSymEnts, pSectHeader->sh_size/pSectHeader->sh_entsize+2);

		char* pDynStr = elfObject.pElf64DynStr;

		xlog_info("          ===========================================================================\n");
		xlog_info("          Symbol table '.dynsym' contains %d entries:\n", (int)(pSectHeader->sh_size/pSectHeader->sh_entsize));
		xlog_info("             Num:    Value          Size Type    Bind   Vis      Ndx  Name  NameStr\n");
		for(int i=0; i<(pSectHeader->sh_size/pSectHeader->sh_entsize); i++)
		{
			Elf64_Sym* pSymEnt = elfObject.ppSymEnts[i];
			xlog_info("             \e[32m%03d: %016llx %5llx  %02x      %02x    %02x       %04x %04x %s\e[0m\n", i, 
										pSymEnt->st_value, 
										pSymEnt->st_size, 
										(ELF64_ST_TYPE(pSymEnt->st_info)), 
										(ELF64_ST_BIND(pSymEnt->st_info)), 
										(ELF64_ST_VISIBILITY(pSymEnt->st_other)), 
										pSymEnt->st_shndx,
										pSymEnt->st_name,
										pDynStr==NULL ? "tempstr": (pDynStr+pSymEnt->st_name));
		}
		xlog_info("          ===========================================================================\n\n");
	}

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

int parse_sect_rela_dyn(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, iLen<16*10? iLen:16*10);

	if(1)
	{
		Elf64_Rela** ppRelaEnts = malloc(sizeof(Elf64_Rela*)*(pSectHeader->sh_size/pSectHeader->sh_entsize+1));
		unsigned char* pSecReladynBody = pData;

		for(int i=0; i<(pSectHeader->sh_size/pSectHeader->sh_entsize); i++)
		{
			*(ppRelaEnts+i) = (Elf64_Rela*)(pSecReladynBody + sizeof(Elf64_Rela)*i);
		}

		xlog_info("          ============================================================================\n");
		xlog_info("          Relocation section '.rela.dyn' at offset ?? contains %d entries:\n", (int)(pSectHeader->sh_size/pSectHeader->sh_entsize));
		xlog_info("            Idx   Offset          Info         Type      Sym. Value Sym. Name + Addend\n");
		for(int i=0; i<(pSectHeader->sh_size/pSectHeader->sh_entsize); i++)
		{
			Elf64_Rela* pRelaEnt = ppRelaEnts[i];

			xlog_info("            [%03d]\e[1m %012llx %012llx 0x%08llx      test    sym.name  + %lld\e[0m\n", i, 
										pRelaEnt->r_offset, 
										pRelaEnt->r_info,
										(ELF64_R_TYPE(pRelaEnt->r_info)),
										pRelaEnt->r_addend );
		}
		xlog_info("          ============================================================================\n\n");
	}

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}
int parse_sect_rela_plt(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, iLen<16*10? iLen:16*10);

	if(1)
	{
		Elf64_Rela** ppRelaEnts = malloc(sizeof(Elf64_Rela*)*(pSectHeader->sh_size/pSectHeader->sh_entsize+1));
		unsigned char* pSecReladynBody = pData;

		for(int i=0; i<(pSectHeader->sh_size/pSectHeader->sh_entsize); i++)
		{
			*(ppRelaEnts+i) = (Elf64_Rela*)(pSecReladynBody + sizeof(Elf64_Rela)*i);
		}

		printf("          ============================================================================\n");
		printf("          Relocation section '.rela.plt' at offset ?? contains %d entries:\n", (int)(pSectHeader->sh_size/pSectHeader->sh_entsize));
		printf("            Idx   Offset          Info         Type      Sym. Value Sym. Name + Addend\n");
		for(int i=0; i<(pSectHeader->sh_size/pSectHeader->sh_entsize); i++)
		{
			Elf64_Rela* pRelaEnt = ppRelaEnts[i];

			printf("            [%03d]\e[1m %012lx %012lx 0x%08lx      test    sym.name  + %ld\e[0m\n", i, 
										pRelaEnt->r_offset, 
										pRelaEnt->r_info,
										(ELF64_R_TYPE(pRelaEnt->r_info)),
										pRelaEnt->r_addend );
		}
		xlog_info("          ============================================================================\n\n");
	}

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}


int parse_sect_rela_plt_bak(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, iLen);
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

int parse_sect_init_array(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, iLen);
	DumpPtr(pData, iLen/8);

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

int parse_sect_fini_array(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, iLen);
	DumpPtr(pData, iLen/8);

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

//Global Offset Table GOT：shared object用来存储动态符号的表格。库函数有，可执行文件也有。
int parse_sect_got(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, iLen);
	DumpPtr(pData, iLen/8);
	//to be continue

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

int parse_sect_init(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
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

int parse_sect_text(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, 16*20);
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
			"              2299:       0f 1f 80 00 00 00 00    nop    DWORD PTR [rax+0x0]               \n"
			);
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

int parse_sect_fini(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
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

//Procedure Linkage Table
int parse_sect_plt(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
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
		"              210f:       90                      nop                                                      \n"
		);
	xlog_info("          ===========================================================================\n");
	xlog_info("\n");

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

int parse_sect_plt_got(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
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
			  "              211b:       0f 1f 44 00 00          nopl   0x0(%rax,%rax,1)\n"
		);

	xlog_info("          ===========================================================================\n");
	xlog_info("\n");
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

int parse_sect_plt_sec(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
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
			"              21fb:       0f 1f 44 00 00          nop    DWORD PTR [rax+rax*1+0x0] \n"
		);

	xlog_info("          ===========================================================================\n");
	xlog_info("\n");
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);

	return 0;
}


int parse_sect_got_plt(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, iLen);
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

//已初始化的全局变量和静态变量
int parse_sect_data(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, iLen);
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

//未初始化的全局变量和静态变量
int parse_sect_bss(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, iLen);
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

//只读数据
int parse_sect_rodata(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, iLen<16*10? iLen:16*10);
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}


int parse_sect_eh_frame_hdr(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	struct s_eh_frame_hdr_t
	{
		unsigned char version           ;
		unsigned char eh_frame_ptr_enc  ;
		unsigned char fde_count_enc     ;
		unsigned char table_enc         ;
		unsigned int  eh_frame_ptr      ;
		unsigned int  fde_count         ;
	};

	struct s_eh_frame_hdr_t* pEHFrameHdr = (struct s_eh_frame_hdr_t*)pData;
	printf("        struct s_eh_frame_hdr_t* pEHFrameHdr = \n");
	printf("        {\n");
	printf("             unsigned char version          = 0x%02x ;\n", pEHFrameHdr->version         );
	printf("             unsigned char eh_frame_ptr_enc = 0x%02x ;\n", pEHFrameHdr->eh_frame_ptr_enc);
	printf("             unsigned char fde_count_enc    = 0x%02x ;\n", pEHFrameHdr->fde_count_enc   );
	printf("             unsigned char table_enc        = 0x%02x ;\n", pEHFrameHdr->table_enc       );
	printf("             unsigned int  eh_frame_ptr     = 0x%08x ;\n", pEHFrameHdr->eh_frame_ptr    );
	printf("             unsigned int  fde_count        = 0x%08x(%d) ;\n", pEHFrameHdr->fde_count, pEHFrameHdr->fde_count);
	printf("        };\n\n");

	//struct s_eh_frame_hdr_t* pEHFrameHdr =
	//{
	//     unsigned char version          = 0x1 ;
	//     unsigned char eh_frame_ptr_enc = 0x1b ;
	//     unsigned char fde_count_enc    = 0x3 ;   //DW_EH_PE_udata4	0x03	A 4 bytes unsigned value.
	//     unsigned char table_enc        = 0x3b ;
	//     unsigned int  eh_frame_ptr     = 0x2a8 ;
	//     unsigned int  fde_count        = 0x54 ;
	//};
	//        01: Version 1
	//        1b: eh_frame_ptr_enc 
	//            1, value is relative to the current program counter
	//            b, A 4 bytes signed value
	//        03: fde_count_enc
	//            0, Value is used with no modification
	//            3, A 4 bytes unsigned value
	//        3b: table_enc
	//            3, Value is relative to the beginning of the .eh_frame_hdr section
	//            b, A 4 bytes signed value

	xhexdump(pData+12, iLen-12);

	//=>> func:xhexdump(0x7f8e52c88d28, 672) is called. @line(29582)
	//=================================================================================
	//0x7f8e52c88d28|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|14 b3 fe ff dc 02 00 00  24 b4 fe ff 04 03 00 00|........$.......|
	//    //00000010|34 b4 fe ff 1c 03 00 00  34 b5 fe ff c4 02 00 00|4.......4.......|
	//    //00000020|1d b6 fe ff 34 03 00 00  f7 b6 fe ff 54 03 00 00|....4.......T...|
	//    //00000030|9e ba fe ff 74 03 00 00  5c bb fe ff 94 03 00 00|....t...\.......|
	//    //00000040|2c bc fe ff b4 03 00 00  af bd fe ff d4 03 00 00|,...............|
	//    //00000050|97 be fe ff f4 03 00 00  4d bf fe ff 14 04 00 00|........M.......|
	//    //00000060|db bf fe ff 34 04 00 00  97 c0 fe ff 54 04 00 00|....4.......T...|
	//    //00000070|75 c1 fe ff 74 04 00 00  56 c2 fe ff 94 04 00 00|u...t...V.......|
	//    //00000080|ba c3 fe ff b4 04 00 00  a6 c4 fe ff d4 04 00 00|................|
	//    //00000090|92 c5 fe ff f4 04 00 00  12 c7 fe ff 14 05 00 00|................|
	//    //000000a0|ab c9 fe ff 34 05 00 00  58 cb fe ff 54 05 00 00|....4...X...T...|
	//    //000000b0|66 cc fe ff 74 05 00 00  10 ce fe ff 94 05 00 00|f...t...........|
	//    //000000c0|bd cf fe ff b4 05 00 00  5d d1 fe ff d4 05 00 00|........].......|
	//    //000000d0|73 d3 fe ff f4 05 00 00  7d d6 fe ff 14 06 00 00|s.......}.......|
	//    //000000e0|e0 d8 fe ff 34 06 00 00  43 db fe ff 54 06 00 00|....4...C...T...|
	//    //000000f0|0b dc fe ff 74 06 00 00  39 dd fe ff 94 06 00 00|....t...9.......|
	//    //00000100|51 de fe ff b4 06 00 00  69 df fe ff d4 06 00 00|Q.......i.......|
	//    //00000110|4b e1 fe ff f4 06 00 00  c9 e2 fe ff 14 07 00 00|K...............|
	//    //00000120|5b e4 fe ff 34 07 00 00  41 e5 fe ff 54 07 00 00|[...4...A...T...|
	//    //00000130|27 e6 fe ff 74 07 00 00  0d e7 fe ff 94 07 00 00|'...t...........|
	//    //00000140|d5 e7 fe ff b4 07 00 00  a7 e8 fe ff d4 07 00 00|................|
	//    //00000150|6f e9 fe ff f4 07 00 00  37 ea fe ff 14 08 00 00|o.......7.......|
	//    //00000160|1f eb fe ff 34 08 00 00  f6 eb fe ff 54 08 00 00|....4.......T...|
	//    //00000170|d1 ef fe ff 74 08 00 00  a8 f0 fe ff 94 08 00 00|....t...........|
	//    //00000180|8e f1 fe ff b4 08 00 00  6a f2 fe ff d4 08 00 00|........j.......|
	//    //00000190|41 f3 fe ff f4 08 00 00  35 f6 fe ff 18 09 00 00|A.......5.......|
	//    //000001a0|8e f8 fe ff 38 09 00 00  6b 00 ff ff 58 09 00 00|....8...k...X...|
	//    //000001b0|a3 02 ff ff 78 09 00 00  f7 02 ff ff 98 09 00 00|....x...........|
	//    //000001c0|66 04 ff ff b8 09 00 00  7b 04 ff ff d8 09 00 00|f.......{.......|
	//    //000001d0|38 07 ff ff f8 09 00 00  52 07 ff ff 18 0a 00 00|8.......R.......|
	//    //000001e0|75 08 ff ff 3c 0a 00 00  e5 08 ff ff 60 0a 00 00|u...<.......`...|
	//    //000001f0|2e 0a ff ff 80 0a 00 00  43 0a ff ff a0 0a 00 00|........C.......|
	//    //00000200|32 0d ff ff c0 0a 00 00  25 0e ff ff e0 0a 00 00|2.......%.......|
	//    //00000210|95 0e ff ff 04 0b 00 00  eb 0f ff ff 24 0b 00 00|............$...|
	//    //00000220|d1 10 ff ff 44 0b 00 00  d6 12 ff ff 64 0b 00 00|....D.......d...|
	//    //00000230|2a 13 ff ff 84 0b 00 00  d8 13 ff ff a4 0b 00 00|*...............|
	//    //00000240|1d 17 ff ff c4 0b 00 00  46 17 ff ff e4 0b 00 00|........F.......|
	//    //00000250|ab 17 ff ff 04 0c 00 00  9e 18 ff ff 24 0c 00 00|............$...|
	//    //00000260|fe 18 ff ff 44 0c 00 00  4a 19 ff ff 64 0c 00 00|....D...J...d...|
	//    //00000270|96 19 ff ff 84 0c 00 00  e2 19 ff ff a4 0c 00 00|................|
	//    //00000280|2e 1a ff ff c4 0c 00 00  7a 1a ff ff e4 0c 00 00|........z.......|
	//    //00000290|c6 1a ff ff 04 0d 00 00  12 1b ff ff 24 0d 00 00|............$...|
	//    =============================================================================


	struct binary_search
	{
		uint32_t     start_ip; // first address covered by this FDE，地址是基于eh_frame_hdr地址的偏移，不是映射地址
		unsigned int fde_addr; // address of the FDE
	};

	printf("        ==========================================\n");
	for(int i=0; i<pEHFrameHdr->fde_count; i++)
	{
		//xhexdump(pData+12+i*8, 8);
		struct binary_search* pbs_ent = (struct binary_search*)(pData+12+i*8);
		printf("        >>binary_search[%02d] = {%08x, %08x}; \n", i, pbs_ent->start_ip, pbs_ent->fde_addr);
	}
	printf("        ==========================================\n");

	//    ==========================================
	//    >>binary_search[00] = {fffeb314, 000002dc};
	//    >>binary_search[01] = {fffeb424, 00000304};
	//    >>binary_search[02] = {fffeb434, 0000031c};
	//    >>binary_search[03] = {fffeb534, 000002c4};
	//    >>binary_search[04] = {fffeb61d, 00000334};
	//    >>binary_search[05] = {fffeb6f7, 00000354};
	//    >>binary_search[06] = {fffeba9e, 00000374};
	//    >>binary_search[07] = {fffebb5c, 00000394};
	//    >>binary_search[08] = {fffebc2c, 000003b4};
	//    >>binary_search[09] = {fffebdaf, 000003d4};
	//    >>binary_search[10] = {fffebe97, 000003f4};
	//    >>binary_search[11] = {fffebf4d, 00000414};
	//    >>binary_search[12] = {fffebfdb, 00000434};
	//    >>binary_search[13] = {fffec097, 00000454};
	//    >>binary_search[14] = {fffec175, 00000474};
	//    >>binary_search[15] = {fffec256, 00000494};
	//    >>binary_search[16] = {fffec3ba, 000004b4};
	//    >>binary_search[17] = {fffec4a6, 000004d4};
	//    >>binary_search[18] = {fffec592, 000004f4};
	//    >>binary_search[19] = {fffec712, 00000514};
	//    >>binary_search[20] = {fffec9ab, 00000534};
	//    >>binary_search[21] = {fffecb58, 00000554};
	//    >>binary_search[22] = {fffecc66, 00000574};
	//    >>binary_search[23] = {fffece10, 00000594};
	//    >>binary_search[24] = {fffecfbd, 000005b4};
	//    >>binary_search[25] = {fffed15d, 000005d4};
	//    >>binary_search[26] = {fffed373, 000005f4};
	//    >>binary_search[27] = {fffed67d, 00000614};
	//    >>binary_search[28] = {fffed8e0, 00000634};
	//    >>binary_search[29] = {fffedb43, 00000654};
	//    >>binary_search[30] = {fffedc0b, 00000674};
	//    >>binary_search[31] = {fffedd39, 00000694};
	//    >>binary_search[32] = {fffede51, 000006b4};
	//    >>binary_search[33] = {fffedf69, 000006d4};
	//    >>binary_search[34] = {fffee14b, 000006f4};
	//    >>binary_search[35] = {fffee2c9, 00000714};
	//    >>binary_search[36] = {fffee45b, 00000734};
	//    >>binary_search[37] = {fffee541, 00000754};
	//    >>binary_search[38] = {fffee627, 00000774};
	//    >>binary_search[39] = {fffee70d, 00000794};
	//    >>binary_search[40] = {fffee7d5, 000007b4};
	//    >>binary_search[41] = {fffee8a7, 000007d4};
	//    >>binary_search[42] = {fffee96f, 000007f4};
	//    >>binary_search[43] = {fffeea37, 00000814};
	//    >>binary_search[44] = {fffeeb1f, 00000834};
	//    >>binary_search[45] = {fffeebf6, 00000854};
	//    >>binary_search[46] = {fffeefd1, 00000874};
	//    >>binary_search[47] = {fffef0a8, 00000894};
	//    >>binary_search[48] = {fffef18e, 000008b4};
	//    >>binary_search[49] = {fffef26a, 000008d4};
	//    >>binary_search[50] = {fffef341, 000008f4};
	//    >>binary_search[51] = {fffef635, 00000918};
	//    >>binary_search[52] = {fffef88e, 00000938};
	//    >>binary_search[53] = {ffff006b, 00000958};
	//    >>binary_search[54] = {ffff02a3, 00000978};
	//    >>binary_search[55] = {ffff02f7, 00000998};
	//    >>binary_search[56] = {ffff0466, 000009b8};
	//    >>binary_search[57] = {ffff047b, 000009d8};
	//    >>binary_search[58] = {ffff0738, 000009f8};
	//    >>binary_search[59] = {ffff0752, 00000a18};
	//    >>binary_search[60] = {ffff0875, 00000a3c};
	//    >>binary_search[61] = {ffff08e5, 00000a60};
	//    >>binary_search[62] = {ffff0a2e, 00000a80};
	//    >>binary_search[63] = {ffff0a43, 00000aa0};
	//    >>binary_search[64] = {ffff0d32, 00000ac0};
	//    >>binary_search[65] = {ffff0e25, 00000ae0};
	//    >>binary_search[66] = {ffff0e95, 00000b04};
	//    >>binary_search[67] = {ffff0feb, 00000b24};
	//    >>binary_search[68] = {ffff10d1, 00000b44};
	//    >>binary_search[69] = {ffff12d6, 00000b64};
	//    >>binary_search[70] = {ffff132a, 00000b84};
	//    >>binary_search[71] = {ffff13d8, 00000ba4};
	//    >>binary_search[72] = {ffff171d, 00000bc4};
	//    >>binary_search[73] = {ffff1746, 00000be4};
	//    >>binary_search[74] = {ffff17ab, 00000c04};
	//    >>binary_search[75] = {ffff189e, 00000c24};
	//    >>binary_search[76] = {ffff18fe, 00000c44};
	//    >>binary_search[77] = {ffff194a, 00000c64};
	//    >>binary_search[78] = {ffff1996, 00000c84};
	//    >>binary_search[79] = {ffff19e2, 00000ca4};
	//    >>binary_search[80] = {ffff1a2e, 00000cc4};
	//    >>binary_search[81] = {ffff1a7a, 00000ce4};
	//    >>binary_search[82] = {ffff1ac6, 00000d04};
	//    >>binary_search[83] = {ffff1b12, 00000d24};
	//    ===========================================

	printf("\n");
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", __func__, idx, name, pData, iLen, pSectHeader, __LINE__);

	return 0;
}

//readelf->display_debug_frames()

int parse_sect_eh_frame(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, iLen);

	//Linux Standard Base Core Specification, Generic Part
	//The .eh_frame section shall contain 1 or more Call Frame Information (CFI) records.
	//Each CFI record contains a Common Information Entry (CIE) record followed by 1 or more Frame Description Entry (FDE) records.

	//|========================================|
	//|Table 10-8 Call Frame Information Format|
	//|========================================|
	//|Common Information Entry Record         |
	//|----------------------------------------|
	//|Frame Description Entry Record(s)       |
	//|========================================|

	//CIE结构
	//CIE结构在文件中的组织架构如下：
	//Field                     Description
	//-------------------------------------
	//Length                    Required  //CIE占据的长度，固定为4个字节，当该值为0xFFFFFFFF时，表示该FDE为64位DWARF格式，CIE长度记录在紧接着的64位数据中。
	//Extended Length           Optional  //当CIE为64位DWARF格式时，才包含该成员，表示CIE占据的长度。
	//CIE ID                    Required  //0。
	//version                   Required  //固定为1。
	//Augmentation String       Required  //扩充参数字符串，以NULL字符结尾。
	//Code Alignment Factor     Required  //代码对齐因子。
	//Data Alignment Factor     Required  //数据对齐因子。
	//Return Address Register   Required  //返回地址寄存器，指明哪一个寄存器中保存了返回地址。
	//Augmentation Data Length  Optional  //
	//Augmentation Data         Optional  //依赖于Augmentation String中的字符序列，‘R’字符对应fde encoding。
	//Inital Instructions       Optional  //指令码 Initial Instructions。其余字节是DW_CFA_xxx操作码数组，它们定义帧表的初始值。然后，根据需要跟在DW_CFA_nop填充字节之后，以匹配CIE的总长度。
	//Padding ?? 填充区 ?? TBC 

	//14000000: lenggth 20
	//00000000: CIE 0
	//01:       Version,  1
	//7a5200:   Augmentation,  "zR"
	//01:       Code alignment factor, 1  (unsigned LEB128)
	//78:       Data alignment factor, -8 (signed LEB128)
	//10:       Return address column, 16
	//01:       Register, 1
	//
	//1b:       Augmentation data,    1b
	//
	//0c0708:   DW_CFA_def_cfa: r7 (rsp) ofs 8  (see DWARF4.pdf p 181)
	//9001:     DW_CFA_offset: r16 (rip) at cfa-8 
	//          (10,DW_CFA_offset; 010000,r16, offset N is factored offset*data alignment factor, DWARF4 p134)
	//0710:     DW_CFA_undefined: r16 (rip)   (see DWARF4.pdf p 181)


	do
	{
		//=================================================================================
		//0x55a9afdafa08|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
		//    -----------------------------------------------------------------------------
		//    //00000000|14 00 00 00 00 00 00 00  01 7a 52 00 01 78 10 01|.........zR..x..|
		//    //00000010|1b 0c 07 08 90 01 00 00  14 00 00 00 1c 00 00 00|................|
		//    //00000020|88 d0 fe ff 26 00 00 00  00 44 07 10 00 00 00 00|....&....D......|
		//    //00000030|24 00 00 00 34 00 00 00  70 ce fe ff 00 01 00 00|$...4...p.......|
		//    //00000040|00 0e 10 46 0e 18 4a 0f  0b 77 08 80 00 3f 1a 3a|...F..J..w...?.:|
		//    //00000050|2a 33 24 22 00 00 00 00  14 00 00 00 5c 00 00 00|*3$"........\...|
		//    //00000060|48 cf fe ff 10 00 00 00  00 00 00 00 00 00 00 00|H...............|
		//    //00000070|14 00 00 00 74 00 00 00  40 cf fe ff f0 00 00 00|....t...@.......|
		//    //00000080|00 00 00 00 00 00 00 00  1c 00 00 00 8c 00 00 00|................|
		//    //00000090|01 d1 fe ff da 00 00 00  00 45 0e 10 86 02 43 0d|.........E....C.|
		//    =============================================================================
		//    
		//    >> cie_Length=14; cie_id=0; cie_ver=1; cie_aug_str=zR
		//    Contents of the .eh_frame section:
		//    00000000 0000000000000014 00000000 CIE
		//    Version:               1
		//    Augmentation:          zR
		//    Code alignment factor: 1
		//    Data alignment factor: -8
		//    Return address column: 16
		//    Augmentation data:     1b
		//    DW_CFA_def_cfa: r7 (rsp) ofs 8
		//    DW_CFA_offset: r16 (rip) at cfa-8
		//    DW_CFA_nop
		//    DW_CFA_nop
		//EH_PE encoding below refers to the pointer encoding as specified in the enhanced LSB Chapter 7 for Eh_Frame_Hdr.
		//Common Information Entry (CIE)

		uint32_t iOff = 0;

		uint32_t cie_Length = *(uint32_t*)(pData+iOff);
		iOff = iOff + sizeof(uint32_t);

		uint32_t cie_id     = *(uint32_t*)(pData+iOff);
		iOff = iOff + sizeof(uint32_t);

		uint8_t  cie_ver    = *(uint8_t*)(pData+iOff);
		iOff = iOff + sizeof(uint8_t);

		char*    cie_aug_str = (char*)(pData+iOff);
		iOff = iOff + strlen(cie_aug_str)+1;

		//Code Align Factor uleb128 To be multiplied with the "Advance Location" instructions in the Call Frame Instructions
		//uleb128编码，是一种可变长度的编码，长度大小为1-5字节。
		//uleb128通过字节的最高位来决定是否用到下一个字节。
		//如果最高位为1，则用到下一个字节，直到某个字节最高位为0或已经读取了5个字节为止。
		//接下来通过一个实例来理解uleb128编码。
		//
		//假设有以下经过uleb128编码的数据(都为16进制)--81 80 04
		//首先来看第一个字节81，他的二进制为10000001，他的最高位为1，则说明还要用到下一个字节，它存放的数据则为0000001；
		//再来看第二个字节80，它的二进制为10000000，它的最高位为1，则说明还需要用到第三个字节，存放的数据为0000000；
		//再来看第三个字节04，它的二进制为00000100，最高位为0，说明一共使用了三个字节，它存放的数据为0000100；
		//通过上面的数据我们已经获取了存放的数据，接下来就是把这些bit组合起来获取解码后的数据。
		//dex文件里面的数据都是采用的小端序的方式，uleb128也不例外，在这三个字节，也不例外，
		//第三个字节04存放的数据0000100作为解码后的数据的高7位，
		//第二个字节80存放的数据0000000作为解码后的数据的中7位，
		//第一个字节81存放的数据0000001作为解码后的数据的低7位；
		//那么解码后的数据二进制则为0000100 0000000 0000001，转换为16进制则为0x10001。其他使用5个字节、4个字节照此类推即可。
		//
		//在举个简单例子：
		//uleb128p1类型很简单，值为uleb128的值加1。
		//C0 83 92 25计算uleb128值：
		//第1个字节0xc0大于0x7f，表示需要用到第2个字节。result1 =           (0xC0 & 0x7F) << 0   //i*7
		//第2个字节0x83大于0x7f，表示需要用到第3个字节。result2 = result1 + (0x83 & 0x7f) << 7   //
		//第3个字节0x92大于0x7f，表示需要用到第4个字节。result3 = result2 + (0x92 & 0x7f) << 14  //
		//第4个字节0x25小于0x7f，表示到了结尾。         result4 = result3 + (0x25 & 0x7f) << 21
		//最后计算结果为0x40 + 0x180 + 0x48000 + 0x4a00000 = 0x4a481c0

		//Code alignment factor
		unsigned int cie_Code_alignment_factor = 0;
		for(int i=0; i<5; i++)
		{
			uint32_t tstByte = *(uint8_t*)(pData+iOff);
			iOff = iOff + sizeof(uint8_t);

			cie_Code_alignment_factor = cie_Code_alignment_factor + ((tstByte&0x7F)<<(i*7));
			if((tstByte&0x80) >0)
			{
				continue;
			}
			else
			{
				break;
			}
		}


		//Data Align Factor sleb128 To be multiplied with all offset in the Call Frame Instructions
		//Data alignment factor
		int result = *(signed char*)(pData+iOff);
		iOff = iOff + sizeof(signed char);
		if (result <= 0x7f)
		{
			result = (result << 25) >> 25;
		}
		else
		{
			int cur = *(signed char*)(pData+iOff);
			iOff = iOff + sizeof(signed char);
			result = (result & 0x7f) | ((cur & 0x7f) << 7);
			if (cur <= 0x7f)
			{
				result = (result << 18) >> 18;
			}
			else
			{
				int cur = *(signed char*)(pData+iOff);
				iOff = iOff + sizeof(signed char);

				result |= (cur & 0x7f) << 14;

				if (cur <= 0x7f)
				{
					result = (result << 11) >> 11;
				}
				else 
				{
					int cur = *(signed char*)(pData+iOff);
					iOff = iOff + sizeof(signed char);
					result |= (cur & 0x7f) << 21;
					if (cur <= 0x7f)
					{
						result = (result << 4) >> 4;
					}
					else
					{
						int cur = *(signed char*)(pData+iOff);
						iOff = iOff + sizeof(signed char);
						result |= cur << 28;
					}
				}
			}

		}
		int cie_Data_alignment_factor = result;

		//------------------------------------------
		//xhexdump(pData+iOff, 16*5);

		//Return Address Register
		uint32_t retAddrReg =  *(uint8_t*)(pData+iOff);
		iOff = iOff + sizeof(uint8_t);

		//------------------------------------------
		//Augmentation:          zR z??
		//Augmentation Data Length
		unsigned int cie_Augmentation_Data_Length = 0;
		for(int i=0; i<5; i++)
		{
			uint32_t tstByte = *(uint8_t*)(pData+iOff);
			iOff = iOff + sizeof(uint8_t);

			cie_Augmentation_Data_Length = cie_Augmentation_Data_Length + ((tstByte&0x7F)<<(i*7));
			if((tstByte&0x80) >0)
			{
				continue;
			}
			else
			{
				break;
			}
		}

		//------------------------------------------
		//Augmentation Data
		unsigned int cie_Augmentation_Data = 0;
		for(int i=0; i<5; i++)
		{
			uint32_t tstByte = *(uint8_t*)(pData+iOff);
			iOff = iOff + sizeof(uint8_t);

			cie_Augmentation_Data = cie_Augmentation_Data + ((tstByte&0x7F)<<(i*7));
			if((tstByte&0x80) >0)
			{
				continue;
			}
			else
			{
				break;
			}
		}

		//=========================================================================
		//Call Frame Instructions Initial Instructions：指令码
		//DW_EH_PE_xxx
		//Contents of the .eh_frame section:
		//00000000 0000000000000014 00000000 CIE "zR" cf=1 df=-8 ra=16
		//LOC              CFA      ra
		//0000000000000000 rsp+8    c-8
		//=========================================================================

		printf("\e[36m");
		printf("        >> cie_Length=%x; cie_id=%x; cie_ver=%x; cie_aug_str=\"%s\";\n", cie_Length, cie_id, cie_ver, cie_aug_str);
		printf("        >> cie_Code_alignment_factor=%d;\n", cie_Code_alignment_factor);
		printf("        >> cie_Data_alignment_factor=%d;\n", cie_Data_alignment_factor);
		printf("        >> retAddrReg  =  %d;\n", retAddrReg);
		printf("        >> cie_Augmentation_Data_Length=%d;\n", cie_Augmentation_Data_Length);
		printf("        >> cie_Augmentation_Data=0x%x;\n", cie_Augmentation_Data);
		printf("        >>> iOff = %x;\n", iOff);
		printf("\e[0m");

		/*
			>> cie_Length=14; cie_id=0; cie_ver=1; cie_aug_str=zR;
			>> cie_Code_alignment_factor=1;
			>> cie_Data_alignment_factor=-8;
			>> retAddrReg=16;
			>> cie_Augmentation_Data_Length=1;
			>> cie_Augmentation_Data=0x1b;
		*/
		printf("\n");
		printf(
			"        =======================================\n"
			"        Contents of the .eh_frame section:     \n"
			"        00000000 0000000000000014 00000000 CIE \n"
			"        Version:               1               \n"
			"        Augmentation:          \"zR\"          \n"
			"        Code alignment factor: 1               \n"
			"        Data alignment factor: -8              \n"
			"        Return address column: 16              \n"
			"        Augmentation data:     1b              \n"
			"        DW_CFA_def_cfa: r7 (rsp) ofs 8         \n"
			"        DW_CFA_offset: r16 (rip) at cfa-8      \n"
			"        DW_CFA_nop                             \n"
			"        DW_CFA_nop                             \n"
			"        =======================================\n"
			);
		printf("\n");

		//>> cie_Length=14; cie_id=0; cie_ver=1; cie_aug_str="zR";
		//>> cie_Code_alignment_factor=1;
		//>> cie_Data_alignment_factor=-8;
		//>> retAddrReg  =  16;
		//>> cie_Augmentation_Data_Length=1;
		//>> cie_Augmentation_Data=0x1b;
		//>>> iOff = 11;
		//=======================================
		//Contents of the .eh_frame section:
		//00000000 0000000000000014 00000000 CIE
		//Version:               1
		//Augmentation:          "zR"
		//Code alignment factor: 1
		//Data alignment factor: -8
		//Return address column: 16
		//Augmentation data:     1b
		//DW_CFA_def_cfa: r7 (rsp) ofs 8
		//DW_CFA_offset: r16 (rip) at cfa-8
		//DW_CFA_nop
		//DW_CFA_nop
		//=======================================

		xhexdump(pData             , cie_Length+4);

		//=>> func:xhexdump(0x7f4a6d4d42b8, 24) is called. @line(30241)
		//=================================================================================
		//0x7f4a6d4d42b8|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
		//    -----------------------------------------------------------------------------
		//    //00000000|14 00 00 00 00 00 00 00  01 7a 52 00 01 78 10 01|.........zR..x..|
		//    //00000010|1b 0c 07 08 90 01 00 00                         |........        |
		//    =============================================================================
		//=====================================================

		//=================================================================================
		//0x7f3d9b1042b8|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
		//    -----------------------------------------------------------------------------
		//    //00000000|14 00 00 00 00 00 00 00  01 7a 52 00 01 78 10 01|.........zR..x..|
		//    //00000010|1b 0c 07 08 90 01 00 00                         |........        |
		//    =============================================================================
		//0c 07 08
		//                                              字节[高2位] [低6位]    [op1]              [op2]
		//DW_CFA (DW_CFA_def_cfa,    0x0c) //DW_CFA_def_cfa [00]    [0x0c]     [ULEB128 register] [ULEB128 offset]
		                                   //DW_CFA_def_cfa                    [r7 (rsp)        ] [ofs 8         ]
		//DW_CFA (DW_CFA_offset,     0x80) //DW_CFA_offset  [11]    [register] [ULEB128 offset]
		//DW_CFA (DW_CFA_nop,        0x00) //
		//DW_CFA (DW_CFA_nop,        0x00) //

		xhexdump(pData+cie_Length+4, 16*20);

		//=>> func:xhexdump(0x7f4a6d4d42d0, 320) is called. @line(30241)
		//=================================================================================
		//0x7f4a6d4d42d0|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
		//    -----------------------------------------------------------------------------
		//    //00000000|14 00 00 00 1c 00 00 00  78 bf fe ff 26 00 00 00|........x...&...|
		//    //00000010|00 44 07 10 00 00 00 00  24 00 00 00 34 00 00 00|.D......$...4...|
		//    //00000020|40 bd fe ff 10 01 00 00  00 0e 10 46 0e 18 4a 0f|@..........F..J.|
		//    //00000030|0b 77 08 80 00 3f 1a 3a  2a 33 24 22 00 00 00 00|.w...?.:*3$"....|
		//    //00000040|14 00 00 00 5c 00 00 00  28 be fe ff 10 00 00 00|....\...(.......|
		//    //00000050|00 00 00 00 00 00 00 00  14 00 00 00 74 00 00 00|............t...|
		//    //00000060|20 be fe ff 00 01 00 00  00 00 00 00 00 00 00 00| ...............|
		//    //00000070|1c 00 00 00 8c 00 00 00  f1 bf fe ff da 00 00 00|................|
		//    //00000080|00 45 0e 10 86 02 43 0d  06 02 d1 0c 07 08 00 00|.E....C.........|
		//    //00000090|1c 00 00 00 ac 00 00 00  ab c0 fe ff a7 03 00 00|................|
		//    //000000a0|00 45 0e 10 86 02 43 0d  06 03 9e 03 0c 07 08 00|.E....C.........|
		//    //000000b0|1c 00 00 00 cc 00 00 00  32 c4 fe ff be 00 00 00|........2.......|
		//    //000000c0|00 45 0e 10 86 02 43 0d  06 02 b5 0c 07 08 00 00|.E....C.........|
		//    //000000d0|1c 00 00 00 ec 00 00 00  d0 c4 fe ff d0 00 00 00|................|
		//    //000000e0|00 45 0e 10 86 02 43 0d  06 02 c7 0c 07 08 00 00|.E....C.........|
		//    //000000f0|1c 00 00 00 0c 01 00 00  80 c5 fe ff 83 01 00 00|................|
		//    //00000100|00 45 0e 10 86 02 43 0d  06 03 7a 01 0c 07 08 00|.E....C...z.....|
		//    //00000110|1c 00 00 00 2c 01 00 00  e3 c6 fe ff e8 00 00 00|....,...........|
		//    //00000120|00 45 0e 10 86 02 43 0d  06 02 df 0c 07 08 00 00|.E....C.........|
		//    //00000130|1c 00 00 00 4c 01 00 00  ab c7 fe ff b6 00 00 00|....L...........|
		//    =============================================================================

		uint8_t* pFDE_start = pData + cie_Length + 4;
		uint8_t* pFDE_end   = pData + iLen;
		uint8_t* pFDE_pos   = pFDE_start;

		//=>> func:xhexdump(0x7f4a6d4d42d0, 24) is called. @line(30241)
		//=================================================================================
		//0x7f4a6d4d42d0|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
		//    -----------------------------------------------------------------------------
		//    //00000000|14 00 00 00 1c 00 00 00  78 bf fe ff 26 00 00 00|........x...&...|
		//    //00000010|00 44 07 10 00 00 00 00                         |.D......        |
		//    =============================================================================
		//    >> fde_Length = 0x14;

		//=>> func:xhexdump(0x7f4a6d4d42e8, 40) is called. @line(30241)
		//=================================================================================
		//0x7f4a6d4d42e8|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
		//    -----------------------------------------------------------------------------
		//    //00000000|24 00 00 00 34 00 00 00  40 bd fe ff 10 01 00 00|$...4...@.......|
		//    //00000010|00 0e 10 46 0e 18 4a 0f  0b 77 08 80 00 3f 1a 3a|...F..J..w...?.:|
		//    //00000020|2a 33 24 22 00 00 00 00                         |*3$"....        |
		//    =============================================================================
		//    >> fde_Length = 0x24;

		//=>> func:xhexdump(0x7f4a6d4d4310, 24) is called. @line(30241)
		//=================================================================================
		//0x7f4a6d4d4310|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
		//    -----------------------------------------------------------------------------
		//    //00000000|14 00 00 00 5c 00 00 00  28 be fe ff 10 00 00 00|....\...(.......|
		//    //00000010|00 00 00 00 00 00 00 00                         |........        |
		//    =============================================================================
		//    >> fde_Length = 0x14;

		//=>> func:xhexdump(0x7f4a6d4d4328, 24) is called. @line(30241)
		//=================================================================================
		//0x7f4a6d4d4328|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
		//    -----------------------------------------------------------------------------
		//    //00000000|14 00 00 00 74 00 00 00  20 be fe ff 00 01 00 00|....t... .......|
		//    //00000010|00 00 00 00 00 00 00 00                         |........        |
		//    =============================================================================
		//    >> fde_Length = 0x14;

		//=>> func:xhexdump(0x7f4a6d4d4340, 32) is called. @line(30241)
		//=================================================================================
		//0x7f4a6d4d4340|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
		//    -----------------------------------------------------------------------------
		//    //00000000|1c 00 00 00 8c 00 00 00  f1 bf fe ff da 00 00 00|................|
		//    //00000010|00 45 0e 10 86 02 43 0d  06 02 d1 0c 07 08 00 00|.E....C.........|
		//    =============================================================================
		int iOff_g = cie_Length+4;

		printf("\e[36m");
		printf("        >> iOff_g          = 0x%x;\n", iOff_g);
		printf("\e[0m\n");

		while(pFDE_pos<pFDE_end) //??TBC
		{
			printf("\e[32m    =================================================================================\e[0m\n");
			printf("\e[32m    >>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>\e[0m\n");
			int iOff_a = 0;
			uint32_t fde_Length = *(uint32_t*)(pFDE_pos+iOff_a);
			iOff_a = iOff_a + sizeof(uint32_t); //在FDE内部的偏移

			xhexdump(pFDE_pos, fde_Length>0x190 ? 190+4:fde_Length+4);

			//>> fde_Length      = 0x14;
			//>> fde_cie_pointer = 0x1c;
			//>> fde_pc_begin    = 0xfffebec8;
			//>> fde_pc_range    = 0x26;
			//>> fde_aug_size    = 0x0;

			//=>> func:xhexdump(0x7f4a6d4d42d0, 24) is called. @line(30241)
			//=================================================================================
			//0x7f4a6d4d42d0|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
			//    -----------------------------------------------------------------------------
			//    //00000000|14 00 00 00 1c 00 00 00  78 bf fe ff 26 00 00 00|........x...&...|
			//    //00000010|00 44 07 10 00 00 00 00                         |.D......        |
			//    =============================================================================
			//    >> fde_Length = 0x14;

			//==============================================
			//  14000000: lenggth 20
			//  1c000000: FDE 1c, (CIE 0)
			//  c8fdffff:  400668 + fffffdc8 =  400430 pc
			//  2a000000:  400430 + 2a = 40045a
			//  00000000 00000000:
			//    DW_CFA_nop
			//    DW_CFA_nop
			//    DW_CFA_nop
			//    DW_CFA_nop
			//    DW_CFA_nop
			//    DW_CFA_nop
			//    DW_CFA_nop
			//==============================================

			//FDE结构在文件中的组织如下：
			//    Field                       Description
			// --------------------------------------------
			//    Length                      Required FDE占据的长度，固定为4个字节，注意，Length本身不包含在占据的长度中。
			//    Extended Length             Optional
			//    CIE Pointer                 Required
			//    PC begin                    Required
			//    PC Range                    Required
			//    Augmentation Data Length    Optional
			//    Augmentation Data           Optional
			//    ??
			//    Call Frame Instructions     Required
			//    Padding ??
			//pFDEs = pFDEs + iOff_a;

			//===================================================
			//14 00 00 00
			//1c 00 00 00
			//
			uint32_t fde_cie_pointer = *(uint32_t*)(pFDE_pos+iOff_a);
			iOff_a = iOff_a + sizeof(uint32_t);

			uint32_t fde_pc_begin    = *(uint32_t*)(pFDE_pos+iOff_a);
			iOff_a = iOff_a + sizeof(uint32_t);

			uint32_t fde_pc_range    = *(uint32_t*)(pFDE_pos+iOff_a);
			iOff_a = iOff_a + sizeof(uint32_t);

			uint8_t fde_aug_size     = *(uint8_t*)(pFDE_pos+iOff_a);
			iOff_a = iOff_a + sizeof(uint8_t);

			printf("\e[36m");
			printf("        >> iOff_g          = 0x%x;\n", iOff_g);
			printf("        >> fde_Length      = 0x%x;\n", fde_Length);
			printf("        >> fde_cie_pointer = 0x%x;\n", fde_cie_pointer);
			printf("        >> fde_pc_begin    = 0x%x;\n", fde_pc_begin);
			printf("        >> fde_pc_range    = 0x%x;\n", fde_pc_range);
			printf("        >> fde_aug_size    = 0x%x;\n", fde_aug_size);
			printf("\e[0m\n");

			xhexdump(pFDE_pos+iOff_a, 4+fde_Length-iOff_a);

			//    >> fde_Length      = 0x14;
			//    >> fde_cie_pointer = 0x1c;
			//    >> fde_pc_begin    = 0xfffebec8;
			//    >> fde_pc_range    = 0x26;
			//    >> fde_aug_size    = 0x0;

			//=>> func:xhexdump(0x7f04a2a46391, 7) is called. @line(30241)
			//=================================================================================
			//0x7f04a2a46391|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
			//    -----------------------------------------------------------------------------
			//    //00000000|44 07 10 00 00 00 00                            |D......         |
			//    =============================================================================
			//Instruction              [High 2Bits] [Low 6 Bits] [Operand 1       ] [Operand 2]
			//DW_CFA_advance_loc 44 -> [0x1       ] [delta     ] [                ] [         ]
			//DW_CFA_undefined         [  0       ] [0x07      ] [ULEB128 register] [         ]
			//DW_CFA_nop               [  0       ] [   0      ] [                ] [         ]
			//DW_CFA_nop               [  0       ] [   0      ] [                ] [         ]
			//DW_CFA_nop               [  0       ] [   0      ] [                ] [         ]
			//DW_CFA_nop               [  0       ] [   0      ] [                ] [         ]
			//=================================================================================

			//=================================================================================
			//0x7ff83f866549|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
			//    -----------------------------------------------------------------------------
			//    //00000000|0e 10 46 0e 18 4a 0f 0b  77 08 80 00 3f 1a 3a 2a|..F..J..w...?.:*|
			//    //00000010|33 24 22 00 00 00 00                            |3$"....         |
			//    =============================================================================
			//Instruction              [High 2Bits] [Low 6 Bits] [Operand 1       ] [Operand 2]
			//---------------------------------------------------------------------------------
			//DW_CFA_def_cfa_offset    [          ] [0x0e      ] [ULEB128 offset  ] [         ]
			//DW_CFA_advance_loc       [          ] [delta     ] [                ] [         ]
			//DW_CFA_def_cfa_offset    [          ] [          ] [                ] [         ]
			//DW_CFA_advance_loc       [          ] [delta     ] [                ] [         ]
			//DW_CFA_def_cfa_expression[          ] [0x07      ] [ULEB128 register] [         ]
			//DW_CFA_nop               [          ] [   0      ] [                ] [         ]
			//DW_CFA_nop               [  0       ] [   0      ] [                ] [         ]
			//DW_CFA_nop               [  0       ] [   0      ] [                ] [         ]
			//DW_CFA_nop               [  0       ] [   0      ] [                ] [         ]
			//=================================================================================

			//  14000000: lenggth 20
			//  1c000000: FDE 1c, (CIE 0)
			//  c8fdffff:  400668 + fffffdc8 =  400430 pc
			//  2a000000:  400430 + 2a = 40045a
			//  00000000 00000000:
			//    DW_CFA_nop
			//    DW_CFA_nop
			//    DW_CFA_nop
			//    DW_CFA_nop
			//    DW_CFA_nop
			//    DW_CFA_nop
			//    DW_CFA_nop
			//==============================================

			//xhexdump(pFDE_pos+iOff_a, 16*3);
			iOff_g = iOff_g + fde_Length + 4;
			pFDE_pos = pFDE_pos+fde_Length+4;
			printf("\e[32m    <<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<\e[0m\n");
			printf("\e[32m    =================================================================================\e[0m\n\n");
		}
	}while(0); //for test

	//每个.eh_frame section 包含一个或多个CFI(Call Frame Information)记录，记录的条目数量由.eh_frame 段大小决定。
	//每条CFI记录包含一个CIE(Common Information Entry Record)记录，
	//每个CIE包含一个或者多个FDE(Frame Description Entry)记录。

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

//.debug_info中使用到的字符串表
int parse_sect_debug_str(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);

	//    typedef struct {
	//        Elf64_Word      sh_name      = 0x14f;
	//        Elf64_Word      sh_type      = 0x1;
	//        Elf64_Xword     sh_flags     = 0x30;
	//        Elf64_Addr      sh_addr      = 0x0;
	//        Elf64_Off       sh_offset    = 0x1dad9;
	//        Elf64_Xword     sh_size      = 0x11ef;
	//        Elf64_Word      sh_link      = 0x0;
	//        Elf64_Word      sh_info      = 0x0;
	//        Elf64_Xword     sh_addralign = 0x1;
	//        Elf64_Xword     sh_entsize   = 0x1;
	//    } Elf64_Shdr* pShdr(0x7fd6547d9668);

	xhexdump(pData, (iLen>16*10 ? 16*10 : iLen));
	//=================================================================================
	//0x7fd6547d5ae9|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|45 6c 66 36 34 5f 41 64  64 72 00 76 6e 5f 63 6e|Elf64_Addr.vn_cn|
	//    //00000010|74 00 70 48 65 78 44 61  74 61 00 70 61 72 73 65|t.pHexData.parse|
	//    //00000020|5f 73 65 63 74 5f 6e 6f  74 65 5f 67 6e 75 5f 70|_sect_note_gnu_p|
	//    //00000030|72 6f 70 65 72 74 79 00  45 6c 66 5f 49 6e 74 65|roperty.Elf_Inte|
	//    //00000040|72 6e 61 6c 5f 4e 6f 74  65 00 5f 73 68 6f 72 74|rnal_Note._short|
	//    //00000050|62 75 66 00 70 70 45 6c  66 36 34 53 65 63 74 48|buf.ppElf64SectH|
	//    //00000060|65 61 64 65 72 73 00 73  68 5f 6c 69 6e 6b 00 5f|eaders.sh_link._|
	//    //00000070|49 4f 5f 6c 6f 63 6b 5f  74 00 63 69 65 5f 44 61|IO_lock_t.cie_Da|
	//    //00000080|74 61 5f 61 6c 69 67 6e  6d 65 6e 74 5f 66 61 63|ta_alignment_fac|
	//    //00000090|74 6f 72 00 67 70 5f 6f  66 66 73 65 74 00 73 74|tor.gp_offset.st|
	//    =============================================================================

	DumpPtr2Str(pData, iLen, 1000);
	//   ===========================================================================
	//    >> ptr[000]=0x007fd6547d5ae9; str={"Elf64_Addr                          "};
	//    >> ptr[001]=0x007fd6547d5af4; str={"vn_cnt                              "};
	//    >> ptr[002]=0x007fd6547d5afb; str={"pHexData                            "};
	//    >> ptr[003]=0x007fd6547d5b04; str={"parse_sect_note_gnu_property        "};
	//    >> ptr[005]=0x007fd6547d5b33; str={"_shortbuf                           "};
	//    >> ptr[006]=0x007fd6547d5b3d; str={"ppElf64SectHeaders                  "};
	//    >> ptr[007]=0x007fd6547d5b50; str={"sh_link                             "};

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}


int parse_sect_debug_line_str(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	xhexdump(pData, iLen);
	//xhexdump(pData, (iLen>16*10 ? 16*10 : iLen));
	DumpPtr2Str(pData, iLen, iLen);
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}


//范围表。每个编译单元对应一个范围表，记录一些 entry 的范围，方便多个编译单元间快速查询。
int parse_sect_debug_aranges(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	//    typedef struct {
	//        Elf64_Word      sh_name      = 0x11a;
	//        Elf64_Word      sh_type      = 0x1;
	//        Elf64_Xword     sh_flags     = 0x0;
	//        Elf64_Addr      sh_addr      = 0x0;
	//        Elf64_Off       sh_offset    = 0x1830b;
	//        Elf64_Xword     sh_size      = 0x30;
	//        Elf64_Word      sh_link      = 0x0;
	//        Elf64_Word      sh_info      = 0x0;
	//        Elf64_Xword     sh_addralign = 0x1;
	//        Elf64_Xword     sh_entsize   = 0x0;
	//    } Elf64_Shdr* pShdr(0x7f7cc44f5570);

	xhexdump(pData, iLen+9);
	//xhexdump(pData, (iLen>16*10 ? 16*10 : iLen));

	//=>> func:xhexdump(0x7f59fe8f52eb, 48) is called. @line(29599)
	//=================================================================================
	//0x7f59fe8f52eb|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|2c 00 00 00 02 00 00 00  00 00 08 00 00 00 00 00|,...............|
	//    //00000010|29 23 00 00 00 00 00 00  91 6b 00 00 00 00 00 00|)#.......k......|
	//    //00000020|00 00 00 00 00 00 00 00  00 00 00 00 00 00 00 00|................|
	//    =============================================================================
	if(1)
	{
		int iOff_a = 0;

		uint32_t debug_aranges_length       = *(uint32_t*)(pData+iOff_a);
		iOff_a = iOff_a + sizeof(uint32_t);

		uint32_t debug_aranges_version      = *(uint32_t*)(pData+iOff_a);
		iOff_a = iOff_a + sizeof(uint32_t);

		uint32_t debug_aranges_off_at_info  = *(uint16_t*)(pData+iOff_a);
		iOff_a = iOff_a + sizeof(uint16_t);

		uint32_t debug_aranges_PointerSize  = *(uint32_t*)(pData+iOff_a);
		iOff_a = iOff_a + sizeof(uint32_t);

		uint32_t debug_aranges_SegmentSize  = *(uint16_t*)(pData+iOff_a);
		iOff_a = iOff_a + sizeof(uint16_t);

		printf("        ==============================================================\n");
		printf("        ==> debug_aranges_length      = 0x%x(%d)\n", debug_aranges_length     , debug_aranges_length);
		printf("        ==> debug_aranges_version     = 0x%x(%d)\n", debug_aranges_version    , debug_aranges_version);
		printf("        ==> debug_aranges_off_at_info = 0x%x(%d)\n", debug_aranges_off_at_info, debug_aranges_off_at_info);
		printf("        ==> debug_aranges_PointerSize = 0x%x(%d)\n", debug_aranges_PointerSize, debug_aranges_PointerSize);
		printf("        ==> debug_aranges_SegmentSize = 0x%x(%d)\n", debug_aranges_SegmentSize, debug_aranges_SegmentSize);

		struct S_TestVal_t
		{
			uint64_t Address;
			uint64_t Length;
		};
		printf("        Address            Length                \n");
		for(int i=0; i<(iLen-iOff_a)/sizeof(struct S_TestVal_t); i++)
		{
			struct S_TestVal_t* pTestVal = (struct S_TestVal_t*)(pData+iOff_a+i*sizeof(struct S_TestVal_t));
			printf("        %016lx   %016lx \n", pTestVal->Address, pTestVal->Length);
		}
		printf("        ==============================================================\n\n");
	}
	/*
	==============================================================
	==> debug_aranges_length      = 0x2c(44)
	==> debug_aranges_version     = 0x2(2)
	==> debug_aranges_off_at_info = 0x0(0)
	==> debug_aranges_PointerSize = 0x8(8)
	==> debug_aranges_SegmentSize = 0x0(0)
	Address            Length
	0000000000002329   0000000000006d59
	0000000000000000   0000000000000000
	==============================================================

	Contents of the .debug_aranges section:
	Length:                   44
	Version:                  2
	Offset into .debug_info:  0x0
	Pointer Size:             8
	Segment Size:             0
	Address            Length
	0000000000002329 0000000000006d59
	0000000000000000 0000000000000000
	*/
	printf(
		"        Contents of the .debug_aranges section:  \n"
		"                                                 \n"
		"        Length:                   44             \n"
		"        Version:                  2              \n"
		"        Offset into .debug_info:  0x0            \n"
		"        Pointer Size:             8              \n"
		"        Segment Size:             0              \n"
		"                                                 \n"
		"        Address            Length                \n"
		"        0000000000002309 0000000000004e51        \n"
		"        0000000000000000 0000000000000000        \n"
		);
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}


#include <stdbool.h>

typedef unsigned long uleb_val_t;

uleb_val_t read_leb128(unsigned char *p, const unsigned char *end, bool sign,
                      unsigned int *nread, int *st)
{
    uleb_val_t val = 0;
    unsigned int cnt = 0;
    unsigned int sh = 0;
    int err = 1;
    unsigned int bits = (unsigned int)(sizeof(uleb_val_t) * 8);

    while (p < end) {
        unsigned char b = *p++;
        cnt++;
        if (sh < bits) {
            val |= ((uleb_val_t)(b & 0x7fu)) << sh;
            sh += 7;
        } else {
            err |= 2;
        }
        if ((b & 0x80u) == 0) {
            err &= ~1;
            if (sign && sh < bits && (b & 0x40u) != 0)
                val |= ~(((uleb_val_t)1 << sh) - 1);
            break;
        }
    }
    if (nread != NULL)
        *nread = cnt;
    if (st != NULL)
        *st = err;
    return val;
}

//调试信息缩写表。每个编译单元对应一个缩写表，缩写表是该编译单元的一系列缩写。
//.debug_info和.debug_abbrev这两个节是天生在一起的两个节，它们是一个“实例和类型”的关系，
//也就是info节中的内容是abbrev节中的一个结构的实例。
//在abbrev节中声明了很多中不同的Dwarf类型组合
//(我们可以想象为C语言中的结构声明，而这些类型都是DWARF格式约定好的类型)，
//然后在info节的每一项都声明自己使用的是abbrev节中的那个类型，
//也就是说明自己是那个结构的实例。这样两者结合就可以得到系统中的所有类型声明信息。
//<0>: Abbrev Number: 1 (DW_TAG_compile_unit) 这里声明了自己是abbrev节中第一个类型的一个实例，
//		我们可以交叉到abbrev节的第一个类型声明看一下其中关于这个结构类型的声明，通过这个类型的声明，
//		我们可以知道这里存放的字节流如何划分，它们的长度，代表的意义等逻辑信息。

int parse_sect_debug_abbrev(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", __func__, idx, name, pData, iLen, pSectHeader, __LINE__);

	printElf64SectHeader(pSectHeader);
	//typedef struct {
	//         Elf64_Word      sh_name      = 0x135;
	//         Elf64_Word      sh_type      = 0x1;
	//         Elf64_Xword     sh_flags     = 0x0;
	//         Elf64_Addr      sh_addr      = 0x0;
	//         Elf64_Off       sh_offset    = 0x1c08b;
	//         Elf64_Xword     sh_size      = 0x30e;
	//         Elf64_Word      sh_link      = 0x0;
	//         Elf64_Word      sh_info      = 0x0;
	//         Elf64_Xword     sh_addralign = 0x1;
	//         Elf64_Xword     sh_entsize   = 0x0;
	//     } Elf64_Shdr* pShdr(0x7f2494d71860);

	xhexdump(pData, 16*20);
	//xhexdump(pData, (iLen>16*10 ? 16*10 : iLen));

	//===============================================================================
	//7f340d68209b|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//  //---------------------------------------------------------------------------
	//  //00000000|01 05 00 03 0e 3a 21 01  3b 05 39 0b 49 13 02 18|.....:!.;.9.I...|
	//  //00000010|00 00 02 0d 00 03 0e 3a  21 01 3b 05 39 0b 49 13|.......:!.;.9.I.|
	//  //00000020|38 0b 00 00 03 34 00 03  0e 3a 21 01 3b 05 39 0b|8....4...:!.;.9.|
	//  //00000030|49 13 02 18 00 00 04 34  00 03 0e 49 13 34 19 02|I......4...I.4..|
	//  //00000040|18 00 00 05 0b 01 11 01  12 07 00 00 06 2e 01 3f|...............?|
	//  //00000050|19 03 0e 3a 21 01 3b 05  39 0b 27 19 49 13 11 01|...:!.;.9.'.I...|
	//  //00000060|12 07 40 18 7c 19 01 13  00 00 07 0d 00 03 0e 3a|..@.|..........:|
	//  //00000070|0b 3b 0b 39 0b 49 13 38  0b 00 00 08 34 00 03 08|.;.9.I.8....4...|
	//  //00000080|3a 21 01 3b 05 39 0b 49  13 02 18 00 00 09 0f 00|:!.;.9.I........|
	//  //00000090|0b 21 08 49 13 00 00 0a  05 00 03 08 3a 21 01 3b|.!.I........:!.;|
	//  //000000a0|05 39 0b 49 13 02 18 00  00 0b 26 00 49 13 00 00|.9.I......&.I...|
	//  //000000b0|0c 05 00 49 13 00 00 0d  16 00 03 0e 3a 0b 3b 0b|...I........:.;.|
	//  //000000c0|39 0b 49 13 00 00 0e 01  01 49 13 01 13 00 00 0f|9.I......I......|
	//  //000000d0|21 00 49 13 2f 0b 00 00  10 2e 01 3f 19 03 0e 3a|!.I./......?...:|
	//  //000000e0|21 01 3b 05 39 0b 27 19  11 01 12 07 40 18 7c 19|!.;.9.'.....@.|.|
	//  //000000f0|01 13 00 00 11 16 00 03  0e 3a 21 01 3b 05 39 0b|.........:!.;.9.|
	//  //00000100|49 13 00 00 12 0b 01 11  01 12 07 01 13 00 00 13|I...............|
	//  //00000110|13 01 0b 0b 3a 21 01 3b  05 39 0b 01 13 00 00 14|....:!.;.9......|
	//  //00000120|24 00 0b 0b 3e 0b 03 0e  00 00 15 28 00 03 0e 1c|$...>......(....|
	//  //00000130|05 00 00 16 13 01 03 0e  0b 0b 3a 21 01 3b 05 39|..........:!.;.9|
	//  //00000140|0b 01 13 00 00 17 2e 01  3f 19 03 0e 3a 0b 3b 05|........?...:.;.|
	//  //00000150|39 0b 27 19 49 13 3c 19  01 13 00 00 18 0b 01 55|9.'.I.<........U|
	//  //00000160|17 00 00 19 0d 00 03 0e  3a 21 04 3b 21 00 49 13|........:!.;!.I.|
	//  //00000170|38 0b 00 00 1a 37 00 49  13 00 00 1b 28 00 03 0e|8....7.I....(...|
	//  //00000180|1c 0b 00 00 1c 13 00 03  0e 3c 19 00 00 1d 34 00|.........<....4.|
	//  //00000190|03 0e 3a 21 01 3b 05 39  0b 49 13 3f 19 02 18 00|..:!.;.9.I.?....|
	//  //000001a0|00 1e 2e 01 3f 19 03 0e  3a 0b 3b 0b 39 21 0c 27|....?...:.;.9!.'|
	//  //000001b0|19 49 13 3c 19 01 13 00  00 1f 2e 00 3f 19 03 0e|.I.<........?...|
	//  //000001c0|3a 21 01 3b 05 39 21 06  11 01 12 07 40 18 7c 19|:!.;.9!.....@.|.|
	//  //000001d0|00 00 20 13 01 03 0e 0b  0b 3a 0b 3b 0b 39 21 08|.. ......:.;.9!.|
	//  //000001e0|01 13 00 00 21 0d 00 03  0e 3a 21 01 3b 05 39 21|....!....:!.;.9!|
	//  //000001f0|21 49 13 00 00 22 18 00  00 00 23 2e 01 3f 19 03|!I..."....#..?..|
	//  //00000200|0e 3a 21 01 3b 05 39 21  06 11 01 12 07 40 18 7c|.:!.;.9!.....@.||
	//  //00000210|19 01 13 00 00 24 2e 01  3f 19 03 0e 3a 21 01 3b|.....$..?...:!.;|
	//  //00000220|05 39 21 07 27 19 49 13  11 01 12 07 40 18 7a 19|.9!.'.I.....@.z.|
	//  //00000230|01 13 00 00 25 11 01 25  0e 13 0b 03 1f 1b 1f 11|....%..%........|
	//  //00000240|01 12 07 10 17 00 00 26  16 00 03 0e 49 13 00 00|.......&....I...|
	//  //00000250|27 13 01 03 0e 0b 0b 3a  0b 3b 0b 01 13 00 00 28|'......:.;.....(|
	//  //00000260|0f 00 0b 0b 00 00 29 24  00 0b 0b 3e 0b 03 08 00|......)$...>....|
	//  //00000270|00 2a 16 00 03 0e 3a 0b  3b 0b 39 0b 00 00 2b 26|.*....:.;.9...+&|
	//  //00000280|00 00 00 2c 04 01 3e 0b  0b 0b 49 13 3a 0b 3b 0b|...,..>...I.:.;.|
	//  //00000290|39 0b 01 13 00 00 2d 17  01 0b 0b 3a 0b 3b 05 39|9.....-....:.;.9|
	//  //000002a0|0b 01 13 00 00 2e 15 01  27 19 49 13 01 13 00 00|........'.I.....|
	//  //000002b0|2f 2e 01 3f 19 03 0e 3a  0b 3b 05 39 0b 27 19 3c|/..?...:.;.9.'.<|
	//  //000002c0|19 01 13 00 00 30 2e 00  3f 19 03 0e 3a 0b 3b 0b|.....0..?...:.;.|
	//  //000002d0|39 0b 27 19 49 13 3c 19  00 00 31 2e 01 3f 19 03|9.'.I.<...1..?..|
	//  //000002e0|0e 3a 0b 3b 0b 39 0b 27  19 87 01 19 3c 19 01 13|.:.;.9.'....<...|
	//  //000002f0|00 00 32 2e 01 3f 19 03  0e 3a 0b 3b 05 39 0b 27|..2..?...:.;.9.'|
	//  //00000300|19 49 13 11 01 12 07 40  18 7c 19 00 00 00      |.I.....@.|....  |
	//  //===========================================================================

	printf("        Contents of the .debug_abbrev section:\n");
	printf("        Number TAG (0x%lx)\n", (long)0);
	uint8_t* pTagEnt=pData;
	uint8_t* pEnd=pData+iLen;
	for(
			int i=0;
			pTagEnt<pEnd;
			i++)
	{
		int iOff_d=0;
		printf("\n");
		xhexdump(pTagEnt, 16*2);
		int          status     = 0;
		unsigned int bytes_read = 0;
		printf("        ");
		printf("%d   ", iOff_d);
		uleb_val_t number = read_leb128(pTagEnt+iOff_d, pEnd, false, &bytes_read, &status);
		printf("            bytes_read = %d, status = 0x%x;\n", bytes_read, status);
		iOff_d = iOff_d + bytes_read;
		printf("%d   ", iOff_d);
		uleb_val_t tab_nm = read_leb128(pTagEnt+iOff_d, pEnd, false, &bytes_read, &status);
		printf("            bytes_read = %d, status = 0x%x;\n", bytes_read, status);
		iOff_d = iOff_d + bytes_read;
		printf("%d   ", iOff_d);
		uleb_val_t has_su = read_leb128(pTagEnt+iOff_d, pEnd, false, &bytes_read, &status);
		printf("            bytes_read = %d, status = 0x%x;\n", bytes_read, status);
		iOff_d = iOff_d + bytes_read;
		//printf("%d   ", iOff_d);
		//printf("\n");

		printf("\e[31m");
		printf("        %04lx(%02ld)        %016ld    [%s]\n", number, number, tab_nm, has_su ? "has children":"no children");
		printf("\e[0m");
		uint8_t* pTagAT=pTagEnt+iOff_d;
		int iOff_e=0;
		for(int j=0 ;pTagAT<pEnd; j++)
		{
			uint32_t attr = read_leb128(pTagAT+iOff_e, pEnd, false, &bytes_read, &status);
			//printf("            bytes_read = %d, status = 0x%x;\n", bytes_read, status);
			iOff_e = iOff_e + bytes_read;
			//if(attr == 0)
			//	break;
			uint32_t form = read_leb128(pTagAT+iOff_e, pEnd, false, &bytes_read, &status);
			//printf("            bytes_read = %d, status = 0x%x;\n", bytes_read, status);
			if(attr == 0)
			{
				if(form != 0)
					break;
				else
				{
					iOff_e = iOff_e + bytes_read;
					printf("            0x%08x    0x%08x;\n", attr, form);
					break;
				}
			}
			iOff_e = iOff_e + bytes_read;
			printf("            0x%08x    0x%08x;\n", attr, form);
		}
		iOff_d = iOff_d + iOff_e;
		pTagEnt = pTagEnt+iOff_d;
	}


	printf(
		"        Contents of the .debug_abbrev section:          \n"
		"        Number TAG (0x0)                                \n"
		"        1      DW_TAG_formal_parameter    [no children] \n"
		"        DW_AT_name         DW_FORM_strp                 \n"
		"        DW_AT_decl_file    DW_FORM_implicit_const: 1    \n"
		"        DW_AT_decl_line    DW_FORM_data2                \n"
		"        DW_AT_decl_column  DW_FORM_data1                \n"
		"        DW_AT_type         DW_FORM_ref4                 \n"
		"        DW_AT_location     DW_FORM_exprloc              \n"
		"        DW_AT value: 0     DW_FORM value: 0             \n"
		"        2      DW_TAG_variable    [no children]         \n"
		"        DW_AT_name         DW_FORM_strp                 \n"
		"        DW_AT_type         DW_FORM_ref4                 \n"
		"        DW_AT_artificial   DW_FORM_flag_present         \n"
		"        DW_AT_location     DW_FORM_exprloc              \n"
		"        DW_AT value: 0     DW_FORM value: 0             \n"
		);
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", __func__, idx, name, pData, iLen, pSectHeader, __LINE__);

	return 0;
}

int parse_sect_debug_info(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", __func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	//typedef struct {
	//     Elf64_Word      sh_name      = 0x129;
	//     Elf64_Word      sh_type      = 0x1;
	//     Elf64_Xword     sh_flags     = 0x0;
	//     Elf64_Addr      sh_addr      = 0x0;
	//     Elf64_Off       sh_offset    = 0x1830b;
	//     Elf64_Xword     sh_size      = 0x3c9d;
	//     Elf64_Word      sh_link      = 0x0;
	//     Elf64_Word      sh_info      = 0x0;
	//     Elf64_Xword     sh_addralign = 0x1;
	//     Elf64_Xword     sh_entsize   = 0x0;
	//  } Elf64_Shdr* pShdr(0x7f4fc43c4588);

	//xhexdump(pData, iLen);
	xhexdump(pData, (iLen>16*30 ? 16*30 : iLen));

	//=================================================================================
	//0x7fd12cf4831b|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	      //---------------------------------------------------------------------------
	      //00000000|99 3c 00 00 05 00 01 08  00 00 00 00 25 33 0e 00|.<..........%3..|
	      //00000010|00 1d 20 00 00 00 00 00  00 00 29 23 00 00 00 00|.. .......)#....|
	      //00000020|00 00 f1 61 00 00 00 00  00 00 00 00 00 00 0d a9|...a............|
	      //00000030|0c 00 00 02 d1 17 3a 00  00 00 14 08 07 be 0d 00|......:.........|
	      //00000040|00 0d 51 05 00 00 03 28  1b 4d 00 00 00 26 a1 10|..Q....(.M...&..|
	      //00000050|00 00 56 00 00 00 0e 66  00 00 00 66 00 00 00 0f|..V....f...f....|
	      //00000060|3a 00 00 00 00 00 27 96  0c 00 00 18 04 00 9b 00|:.....'.........|
	      //00000070|00 00 19 94 00 00 00 9b  00 00 00 00 19 ed 0c 00|................|
	      //00000080|00 9b 00 00 00 04 19 01  04 00 00 a2 00 00 00 08|................|
	      //00000090|19 14 0e 00 00 a2 00 00  00 10 00 14 04 07 c3 0d|................|
	//=================================================================================

	//DW_UT_compile         0x01  <==>
	//DW_UT_type            0x02
	//DW_UT_partial         0x03
	//DW_UT_skeleton        0x04
	//DW_UT_split_compile   0x05
	//DW_UT_split_type      0x06
	//DW_UT_lo_user         0x80
	//DW_UT_hi_user         0xff

	//DWARF Debugging Information Format Version 5
	//7.5 Format of Debugging Information
	int iOff_c = 0;

	uint32_t dbg_info_Length = *(uint32_t*)(pData+iOff_c);
	iOff_c = iOff_c + sizeof(uint32_t);

	uint32_t dbg_info_Version = *(uint16_t*)(pData+iOff_c);
	iOff_c = iOff_c + sizeof(uint16_t);

	uint32_t dbg_info_UnitType = *(uint8_t*)(pData+iOff_c);
	iOff_c = iOff_c + sizeof(uint8_t);

	uint32_t dbg_info_addr_size = *(uint8_t*)(pData+iOff_c);
	iOff_c = iOff_c + sizeof(uint8_t);

	uint32_t dbg_info_abbrev_offset = *(uint32_t*)(pData+iOff_c);
	//uint64_t dbg_info_abbrev_offset1 = *(uint64_t*)(pData+iOff_c);
	iOff_c = iOff_c + sizeof(uint32_t);

	uint32_t dbg_info_1 = *(uint8_t*)(pData+iOff_c);
	iOff_c = iOff_c + sizeof(uint8_t);

	uint32_t dbg_info_2 = *(uint32_t*)(pData+iOff_c); //DW_AT_producer
	iOff_c = iOff_c + sizeof(uint32_t);

	uint32_t dbg_info_3 = *(uint8_t*)(pData+iOff_c);
	iOff_c = iOff_c + sizeof(uint8_t);

	uint32_t dbg_info_4 = *(uint32_t*)(pData+iOff_c); //
	iOff_c = iOff_c + sizeof(uint32_t);

	uint32_t dbg_info_5 = *(uint32_t*)(pData+iOff_c); //
	iOff_c = iOff_c + sizeof(uint32_t);

	uint64_t dbg_info_6 = *(uint64_t*)(pData+iOff_c); //
	iOff_c = iOff_c + sizeof(uint64_t);

	uint64_t dbg_info_7 = *(uint64_t*)(pData+iOff_c); //
	iOff_c = iOff_c + sizeof(uint64_t);

	uint32_t dbg_info_8 = *(uint32_t*)(pData+iOff_c); //
	iOff_c = iOff_c + sizeof(uint32_t);

	uint32_t dbg_info_11 = *(uint8_t*)(pData+iOff_c);
	iOff_c = iOff_c + sizeof(uint8_t);

	uint32_t dbg_info_12 = *(uint32_t*)(pData+iOff_c); //
	iOff_c = iOff_c + sizeof(uint32_t);

	uint32_t dbg_info_13 = *(uint8_t*)(pData+iOff_c);
	iOff_c = iOff_c + sizeof(uint8_t);

	uint32_t dbg_info_14 = *(uint8_t*)(pData+iOff_c);
	iOff_c = iOff_c + sizeof(uint8_t);

	uint32_t dbg_info_15 = *(uint8_t*)(pData+iOff_c);
	iOff_c = iOff_c + sizeof(uint8_t);

	uint32_t dbg_info_16 = *(uint32_t*)(pData+iOff_c); //
	iOff_c = iOff_c + sizeof(uint32_t);

	printf("\e[36m");
	printf("        >> dbg_info_Length               = 0x%x;\n", dbg_info_Length);
	printf("        >> dbg_info_Version              = 0x%x;\n", dbg_info_Version);
	printf("        >> dbg_info_UnitType             = 0x%x;\n", dbg_info_UnitType);
	printf("        >> dbg_info_addr_size            = 0x%x;\n", dbg_info_addr_size);
	printf("        >> dbg_info_abbrev_offset        = 0x%x;\n", dbg_info_abbrev_offset);
	printf("\n");
	printf("        >> dbg_info_1                    = 0x%x(%d);\n", dbg_info_1, dbg_info_1);
	printf("        >> dbg_info_2                    = 0x%08x;\n",   dbg_info_2);
	printf("        >> dbg_info_3                    = 0x%x(%d);\n", dbg_info_3, dbg_info_3);
	printf("        >> dbg_info_4                    = 0x%08x;\n",   dbg_info_4);
	printf("        >> dbg_info_5                    = 0x%08x;\n",   dbg_info_5);
	printf("        >> dbg_info_6                    = 0x%lx;\n",    dbg_info_6);
	printf("        >> dbg_info_7                    = 0x%lx;\n",    dbg_info_7);
	printf("        >> dbg_info_8                    = 0x%08x;\n",   dbg_info_8);
	printf("\n");
	printf("        >> dbg_info_11                   = 0x%x(%d);\n", dbg_info_11, dbg_info_11);
	printf("        >> dbg_info_12                   = 0x%08x;\n",   dbg_info_12);	
	printf("        >> dbg_info_13                   = 0x%x(%d);\n", dbg_info_13, dbg_info_13);
	printf("        >> dbg_info_14                   = 0x%x(%d);\n", dbg_info_14, dbg_info_14);
	printf("        >> dbg_info_15                   = 0x%x(%d);\n", dbg_info_15, dbg_info_15);
	printf("        >> dbg_info_16                   = 0x%08x;\n",   dbg_info_16);
	printf("\e[0m\n");

	//=>> func:xhexdump(0x7f6bb2bb131b, 480) is called. @line(29582)
	//=================================================================================
	//0x7f6bb2bb131b|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|d4 3d 00 00 05 00 01 08  00 00 00 00 25 9c 0e 00|.=..........%...|
	//    //00000010|00 1d 20 00 00 00 00 00  00 00 29 23 00 00 00 00|.. .......)#....|
	//    //00000020|00 00 28 67 00 00 00 00  00 00 00 00 00 00 0d 0c|..(g............|
	//    //00000030|0d 00 00 02 d1 17 3a 00  00 00 14 08 07 27 0e 00|......:......'..|
	//    //00000040|00 0d 7a 05 00 00 03 28  1b 4d 00 00 00 26 a5 11|..z....(.M...&..|
	//    //00000050|00 00 56 00 00 00 0e 66  00 00 00 66 00 00 00 0f|..V....f...f....|
	//    //00000060|3a 00 00 00 00 00 27 f9  0c 00 00 18 04 00 9b 00|:.....'.........|
	//    //00000070|00 00 19 94 00 00 00 9b  00 00 00 00 19 50 0d 00|.............P..|
	//    //00000080|00 9b 00 00 00 04 19 19  04 00 00 a2 00 00 00 08|................|
	//    //00000090|19 7d 0e 00 00 a2 00 00  00 10 00 14 04 07 2c 0e|.}............,.|
	//    //000000a0|00 00 28 08 1a a2 00 00  00 14 01 08 c4 0f 00 00|..(.............|
	//    //000000b0|14 02 07 72 11 00 00 0b  b0 00 00 00 14 01 06 c6|...r............|
	//    //000000c0|0f 00 00 0d 5a 0d 00 00  05 26 17 a9 00 00 00 14|....Z....&......|
	//    //000000d0|02 05 45 0c 00 00 0d 97  04 00 00 05 28 1c b0 00|..E.........(...|
	//    //000000e0|00 00 29 04 05 69 6e 74  00 0d e9 0f 00 00 05 2a|..)..int.......*|
	//    //000000f0|16 9b 00 00 00 0d 14 0b  00 00 05 2c 19 01 01 00|...........,....|
	//    //00000100|00 14 08 05 66 08 00 00  0d 3b 06 00 00 05 2d 1b|....f....;....-.|
	//    //00000110|3a 00 00 00 0d 9c 08 00  00 05 91 19 3a 00 00 00|:...........:...|
	//    //00000120|0d 07 11 00 00 05 92 19  9b 00 00 00 0d 56 0b 00|.............V..|
	//    //00000130|00 05 93 19 9b 00 00 00  0d cf 02 00 00 05 94 19|................|
	//    //00000140|3a 00 00 00 0d 9f 05 00  00 05 96 1a 9b 00 00 00|:...............|
	//    //00000150|0d 33 02 00 00 05 97 1b  3a 00 00 00 0d 4f 11 00|.3......:....O..|
	//    //00000160|00 05 98 19 01 01 00 00  0d cd 12 00 00 05 99 1b|................|
	//    //00000170|01 01 00 00 0d bc 10 00  00 05 a0 1a 01 01 00 00|................|
	//    //00000180|0d 07 0d 00 00 05 af 1d  01 01 00 00 0d fc 11 00|................|
	//    //00000190|00 05 b4 1c 01 01 00 00  0d 31 09 00 00 05 c5 21|.........1.....!|
	//    //000001a0|01 01 00 00 0d f8 0b 00  00 05 c7 21 3a 00 00 00|...........!:...|
	//    //000001b0|09 b5 01 00 00 14 01 06  cd 0f 00 00 0b b5 01 00|................|
	//    //000001c0|00 20 53 0e 00 00 d8 06  31 47 03 00 00 07 51 0a|. S.....1G....Q.|
	//    //000001d0|00 00 06 33 07 e2 00 00  00 00 07 7f 07 00 00 06|...3............|
	//    =============================================================================
	//    >> dbg_info_Length               = 0x3dd4;
	//    >> dbg_info_Version              = 0x5;
	//    >> dbg_info_UnitType             = 0x1;
	//    >> dbg_info_addr_size            = 0x8;
	//    >> dbg_info_abbrev_offset        = 0x0;
	//
	//    >> dbg_info_1                    = 0x25(37);
	//    >> dbg_info_2                    = 0x00000e9c;
	//    >> dbg_info_3                    = 0x1d(29);
	//    >> dbg_info_4                    = 0x00000020;
	//    >> dbg_info_5                    = 0x00000000;
	//    >> dbg_info_6                    = 0x2329;
	//    >> dbg_info_7                    = 0x6728;
	//    >> dbg_info_8                    = 0x00000000;
	//
	//    >> dbg_info_11                   = 0xd(13);
	//    >> dbg_info_12                   = 0x00000d0c;
	//    >> dbg_info_13                   = 0x2(2);
	//    >> dbg_info_14                   = 0xd1(209);
	//    >> dbg_info_15                   = 0x17(23);
	//    >> dbg_info_16                   = 0x0000003a;

	//Contents of the .debug_abbrev section:
	//37  DW_TAG_compile_unit    [has children]
		//DW_AT_producer     DW_FORM_strp
		//DW_AT_language     DW_FORM_data1
		//DW_AT_name         DW_FORM_line_strp
		//DW_AT_comp_dir     DW_FORM_line_strp
		//DW_AT_low_pc       DW_FORM_addr
		//DW_AT_high_pc      DW_FORM_data8
		//DW_AT_stmt_list    DW_FORM_sec_offset
		//DW_AT value: 0     DW_FORM value: 0

	//Contents of the .debug_info section:
	// Compilation Unit @ offset 0x0:
	//  Length:        0x3dd4 (32-bit)
	//  Version:       5
	//  Unit Type:     DW_UT_compile (1)
	//  Abbrev Offset: 0x0
	//  Pointer Size:  8
	//<0><c>: Abbrev Number: 37 (DW_TAG_compile_unit)
	//   <d>   DW_AT_producer    : (indirect string, offset: 0xe9c): GNU C11 11.3.0 -mtune=generic -march=x86-64 -g -O0 -std=c11 -fasynchronous-unwind-tables -fstack-protector-strong -fstack-clash-protection -fcf-protection
	//   <11>   DW_AT_language    : 29       (C11)
	//   <12>   DW_AT_name        : (indirect line string, offset: 0x20): sample_elf.c
	//   <1a>   DW_AT_low_pc      : 0x2329
	//   <22>   DW_AT_high_pc     : 0x6728
	//   <2a>   DW_AT_stmt_list   : 0x0

	//<1><2e>: Abbrev Number: 13 (DW_TAG_typedef)
	//   <2f>   DW_AT_name        : (indirect string, offset: 0xd0c): size_t
	//   <33>   DW_AT_decl_file   : 2
	//   <34>   DW_AT_decl_line   : 209
	//   <35>   DW_AT_decl_column : 23
	//   <36>   DW_AT_type        : <0x3a>

	//<1><3a>: Abbrev Number: 20 (DW_TAG_base_type)
	//   <3b>   DW_AT_byte_size   : 8
	//   <3c>   DW_AT_encoding    : 7        (unsigned)
	//   <3d>   DW_AT_name        : (indirect string, offset: 0xe27): long unsigned int

	//<1><41>: Abbrev Number: 13 (DW_TAG_typedef)

	printf(
		"        Contents of the .debug_info section:                                                                \n"
		"          Compilation Unit @ offset 0x0:                                                                    \n"
		"           Length:        0x3c99 (32-bit)                                                                   \n"
		"           Version:       5                                                                                 \n"
		"           Unit Type:     DW_UT_compile (1)                                                                 \n"
		"           Abbrev Offset: 0x0                                                                               \n"
		"           Pointer Size:  8                                                                                 \n"
		"         <0><c>: Abbrev Number: 37 (DW_TAG_compile_unit)                                                    \n"
		"            <d>   DW_AT_producer    : (indirect string, offset: 0xe33): GNU C11 11.3.0 -mtune=generic -march\n"
		"            <11>   DW_AT_language    : 29	(C11)                                                            \n"
		"            <12>   DW_AT_name        : (indirect line string, offset: 0x20): sample_elf.c               \n"
		"            <16>   DW_AT_comp_dir    : (indirect line string, offset: 0x0): /src/demo \n"
		"            <1a>   DW_AT_low_pc      : 0x2329                                                               \n"
		"            <22>   DW_AT_high_pc     : 0x61f1                                                               \n"
		"            <2a>   DW_AT_stmt_list   : 0x0                                                                  \n"
		"         <1><2e>: Abbrev Number: 13 (DW_TAG_typedef)                                                        \n"
		"            <2f>   DW_AT_name        : (indirect string, offset: 0xca9): size_t                             \n"
		"            <33>   DW_AT_decl_file   : 2                                                                    \n"
		"            <34>   DW_AT_decl_line   : 209                                                                  \n"
		"            <35>   DW_AT_decl_column : 23                                                                   \n"
		"            <36>   DW_AT_type        : <0x3a>                                                               \n"
		);

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", __func__, idx, name, pData, iLen, pSectHeader, __LINE__);

	return 0;
}


//调试行信息。源码的行对应到的目标程序的pc。
int parse_sect_debug_line(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);

	//typedef struct {
	//         Elf64_Word      sh_name      = 0x143;
	//         Elf64_Word      sh_type      = 0x1;
	//         Elf64_Xword     sh_flags     = 0x0;
	//         Elf64_Addr      sh_addr      = 0x0;
	//         Elf64_Off       sh_offset    = 0x1c3c1;
	//         Elf64_Xword     sh_size      = 0x1905;
	//         Elf64_Word      sh_link      = 0x0;
	//         Elf64_Word      sh_info      = 0x0;
	//         Elf64_Xword     sh_addralign = 0x1;
	//         Elf64_Xword     sh_entsize   = 0x0;
	//     } Elf64_Shdr* pShdr(0x7f169dd818d0);

	xhexdump(pData, iLen);
	//xhexdump(pData, (iLen>16*10 ? 16*10 : iLen));

		//9dd7c3d1|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
		//---------------------------------------------------------------------------
		//00000000|01 19 00 00 05 00 08 00  89 00 00 00 01 01 01 fb|................|
		//00000010|0e 0d 00 01 01 01 01 00  00 00 01 00 00 01 01 01|................|
		//00000020|1f 06 00 00 00 00 31 00  00 00 5a 00 00 00 7d 00|......1...Z...}.|
		//00000030|00 00 a6 00 00 00 b3 00  00 00 02 01 1f 02 0f 11|................|
		//00000040|20 00 00 00 00 20 00 00  00 00 d5 00 00 00 01 de| .... ..........|
		//00000050|00 00 00 01 e7 00 00 00  00 f2 00 00 00 02 fa 00|................|
		//00000060|00 00 03 01 01 00 00 03  08 01 00 00 02 16 01 00|................|
		//00000070|00 02 25 01 00 00 02 33  01 00 00 04 3c 01 00 00|..%....3....<...|
		//00000080|04 45 01 00 00 04 2c 01  00 00 05 4d 01 00 00 04|.E....,....M....|
		//00000090|56 01 00 00 04 05 01 00  09 02 29 23 00 00 00 00|V.........)#....|
		//000000a0|00 00 03 fe e6 01 01 02  5d 12 05 02 08 22 05 0d|........]...."..|
		//000000b0|02 2d 13 05 09 08 d8 05  01 67 08 89 05 02 08 2f|.-.......g...../|
		//000000c0|05 18 02 30 13 05 02 83  00 02 04 01 06 74 06 02|...0.........t..|
		//000000d0|28 15 08 3d 08 9f 08 3d  05 15 08 3e 05 26 66 00|(..=...=...>.&f.|
		//000000e0|02 04 01 06 4a 05 2d 00  02 04 02 06 f2 05 26 00|....J.-.......&.|
		//000000f0|02 04 02 d6 05 06 00 02  04 04 3c 05 0a 00 02 04|..........<.....|
		//00000100|04 3d 05 02 00 02 04 04  74 05 03 5a 08 ae 05 0b|.=......t..Z....|
		//00000110|08 3d 05 03 74 05 09 30  05 0c 82 05 06 58 05 05|.=..t..0.....X..|
		//00000120|59 02 35 14 05 16 00 02  04 02 08 37 05 11 00 02|Y.5........7....|
		//00000130|04 01 4a 05 0b 6e 05 03  74 05 09 30 05 0c 82 05|..J..n..t..0....|
		//00000140|06 58 05 05 59 02 35 14  05 17 00 02 04 02 08 37|.X..Y.5........7|
		//00000150|05 11 00 02 04 01 4a 05  03 6d 08 3e 05 0b 08 3d|......J..m.>...=|
		//00000160|05 03 74 05 09 5a 05 0c  82 05 06 58 05 21 92 05|..t..Z.....X.!..|

	printf(
		"        Raw dump of debug contents of section .debug_line: \n"
		"        Offset:                      0x0                   \n"
		"        Length:                      4135                  \n"
		"        DWARF Version:               5                     \n"
		"        Address size (bytes):        8                     \n"
		"        Segment selector (bytes):    0                     \n"
		"        Prologue Length:             137                   \n"
		"        Minimum Instruction Length:  1                     \n"
		"        Maximum Ops per Instruction: 1                     \n"
		"        Initial value of 'is_stmt':  1                     \n"
		"        Line Base:                   -5                    \n"
		"        Line Range:                  14                    \n"
		"        Opcode Base:                 13                    \n"
	);
	printf("\n"
		"        Contents of the .debug_line section:                        \n"
		"        sample_elf.c:                                           \n"
		"        File name         Line number  Starting address  View  Stmt \n"
		"        sample_elf.c        29567            0x2329           x \n"
		"        sample_elf.c        29567            0x2386           x \n"
		"        sample_elf.c        29569            0x2398           x \n"
		"        sample_elf.c        29570            0x23c5           x \n"
		"        sample_elf.c        29572            0x23e4           x \n"
		"        sample_elf.c        29573            0x23ea           x \n"
		"        sample_elf.c        29580            0x2403           x \n"
		"        sample_elf.c        29581            0x2416           x \n"
		"        sample_elf.c        29582            0x2446           x \n"
		"        sample_elf.c        29583            0x244e           x \n"
		"        sample_elf.c        29583            0x2455             \n"
		"        sample_elf.c        29586            0x247d           x \n"
		"        sample_elf.c        29587            0x2491           x \n"
		"        sample_elf.c        29588            0x24ac           x \n"
		"        sample_elf.c        29589            0x24c0           x \n"
		"        sample_elf.c        29591            0x24d4           x \n"
		"        sample_elf.c        29591            0x24da           x \n"
		"        sample_elf.c        29591            0x24de             \n"
		"        sample_elf.c        29591            0x24ee           x \n"
		"        sample_elf.c        29591            0x24fc           x \n"
		"\n");

	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}


int parse_sect_debug_rnglists(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
{
	xlog_info("    >>>> func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	printElf64SectHeader(pSectHeader);
	//typedef struct {
	//      Elf64_Word      sh_name      = 0x16a;
	//      Elf64_Word      sh_type      = 0x1;
	//      Elf64_Xword     sh_flags     = 0x0;
	//      Elf64_Addr      sh_addr      = 0x0;
	//      Elf64_Off       sh_offset    = 0x1ee08;
	//      Elf64_Xword     sh_size      = 0x57;
	//      Elf64_Word      sh_link      = 0x0;
	//      Elf64_Word      sh_info      = 0x0;
	//      Elf64_Xword     sh_addralign = 0x1;
	//      Elf64_Xword     sh_entsize   = 0x0;
	//    } Elf64_Shdr* pShdr(0x7fc18c9d86c8);

	xhexdump(pData, iLen);
	//xhexdump(pData, (iLen>16*10 ? 16*10 : iLen));

	//=================================================================================
	//0x7fe3d1a2de1a|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|
	//    -----------------------------------------------------------------------------
	//    //00000000|53 00 00 00 05 00 08 00  00 00 00 00 04 9c 80 01|S...............|
	//    //00000010|e4 80 01 04 f0 80 01 f1  80 01 00 04 da 83 01 a2|................|
	//    //00000020|84 01 04 ae 84 01 af 84  01 00 04 bf 84 01 87 85|................|
	//    //00000030|01 04 93 85 01 94 85 01  00 04 ae ae 01 91 b2 01|................|
	//    //00000040|04 93 b2 01 94 b2 01 00  04 aa af 01 a8 b1 01 04|................|
	//    //00000050|bd b1 01 be b1 01 00                            |.......         |
	//    =============================================================================

	if(1)
	{

	}

	printf(
		"        //Contents of the .debug_rnglists section:  \n"
		"        //Offset   Begin    End                     \n"
		"        //0000000c 0000000000003af7 0000000000003cda\n"
		"        //00000011 0000000000003cdc 0000000000003cdd\n"
		"        //00000016 <End of list>                    \n"
		"        //00000017 0000000000003b73 0000000000003c71\n"
		"        //0000001c 0000000000003c86 0000000000003c87\n"
		"        //00000021 <End of list>                    \n"
		);
	xlog_info("    <<<< func:\e[32m{%s(%d, \"%s\", %p, %d, %p)}\e[0m is call. @line(%05d)\n", 
			__func__, idx, name, pData, iLen, pSectHeader, __LINE__);
	return 0;
}

//===================================================================

//1.Elf Header
void printElf64Header(Elf64_Ehdr const * const pElf64Header)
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

void* parseElf64Header(uint8_t const * const pData, int iLen)
{
	xlog_info("    >>> func:%s(%p, %d) is called.\n", __func__, pData, iLen);
	xhexdump(pData, iLen);

	return (Elf64_Ehdr*)pData;
}

//2.ElfSectHeaders
void printElf64SectHeader(Elf64_Shdr const * const pShdr)
{
	xlog_info("          typedef struct {\n");
	xlog_info("              Elf64_Word      sh_name      = 0x%x;\n",  pShdr->sh_name     );
	xlog_info("              Elf64_Word      sh_type      = 0x%x;\n",  pShdr->sh_type     );
	xlog_info("              Elf64_Xword     sh_flags     = 0x%lx;\n", pShdr->sh_flags    );
	xlog_info("              Elf64_Addr      sh_addr      = 0x%lx;\n", pShdr->sh_addr     );
	xlog_info("              Elf64_Off       sh_offset    = 0x%lx;\n", pShdr->sh_offset   );
	xlog_info("              Elf64_Xword     sh_size      = 0x%lx;\n", pShdr->sh_size     );
	xlog_info("              Elf64_Word      sh_link      = 0x%x;\n",  pShdr->sh_link     );
	xlog_info("              Elf64_Word      sh_info      = 0x%x;\n",  pShdr->sh_info     );
	xlog_info("              Elf64_Xword     sh_addralign = 0x%lx;\n", pShdr->sh_addralign);
	xlog_info("              Elf64_Xword     sh_entsize   = 0x%lx;\n", pShdr->sh_entsize  );
	xlog_info("          } Elf64_Shdr* pShdr(%p);\n\n", pShdr);
}

void* parseElf64SectHeader(uint8_t const * const pData, uint32_t sectHdrSize)
{
	//xlog_info("      >>>>> func:%s(%p, %d) is called.\n", __func__, pData, sectHdrSize);
	//xhexdump(pData, sectHdrSize);
	//printElf64SectHeader((Elf64_Shdr*)pData);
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

void printElf64SectHeaders1()
{
	printf(	"    >> 官方readelf -S myrelf 参考例子>>\n"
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
			"        D (mbind), l (large), p (processor specific)\n\n"
			);

	return ;
}

void printElf64SectHeaders(Elf64_Shdr** ppElf64SectHeaders, uint64_t sectHdrCnt)
{
	xhexdump(ppElf64SectHeaders, sectHdrCnt*sizeof(ppElf64SectHeaders));
	printf("       There are 37 section headers, starting at offset 0x7f78:\n");
	printf("       Section Headers:\n");
	printf("        [id] sh_name sh_type     sh_flags    sh_addr     sh_offset    sh_size    sh_link     sh_info     sh_addralign sh_entsize\n");

	for(int i=0; i<sectHdrCnt; i++)
	{
		Elf64_Shdr* pShdr = ppElf64SectHeaders[i];
		printf("        [%2d] 0x%04x  0x%08x  0x%08lx  0x%08lx  0x%08lx  0x%08lx  0x%08x  0x%08x  0x%08lx   0x%08lx\n",
			i, pShdr->sh_name, pShdr->sh_type, pShdr->sh_flags, pShdr->sh_addr, pShdr->sh_offset, 
			pShdr->sh_size, pShdr->sh_link, pShdr->sh_info, pShdr->sh_addralign,pShdr->sh_entsize);
	}

	printf("\n");

	return ;
}

void parseElf64SectHeaders(const uint8_t* const pData, uint64_t sectHdrCnt, uint32_t sectHdrSize, Elf64_Shdr** ppElf64SectHeaders)
{
	//xlog_info("    >>> func:%s(%p, %d, %d, %p) is called.\n", __func__, pData, sectHdrCnt, sectHdrSize, ppElf64SectHeaders);
	//xhexdump(pData, 16*20);
	//xhexdump(ppElf64SectHeaders, 16*30);

	for(int i=0; i<sectHdrCnt; i++)
	{
		ppElf64SectHeaders[i] = parseElf64SectHeader(pData+sectHdrSize*i, sectHdrSize);
	}

	//xhexdump(ppElf64SectHeaders, 16*30);
	return ;
}

//3.ElfProgHeaders
void printElf64ProgHeader(Elf64_Phdr const * const pPhdr)
{
	xlog_info("          typedef struct              \n");
	xlog_info("          {                           \n");
	xlog_info("               xElf64_Word      p_type   = 0x%x;\n", pPhdr->p_type  );
	xlog_info("               xElf64_Word      p_flags  = 0x%x;\n", pPhdr->p_flags );
	xlog_info("               xElf64_Off       p_offset = 0x%x;\n", pPhdr->p_offset);
	xlog_info("               xElf64_Addr      p_vaddr  = 0x%x;\n", pPhdr->p_vaddr );
	xlog_info("               xElf64_Addr      p_paddr  = 0x%x;\n", pPhdr->p_paddr );
	xlog_info("               xElf64_Xword     p_filesz = 0x%x;\n", pPhdr->p_filesz);
	xlog_info("               xElf64_Xword     p_memsz  = 0x%x;\n", pPhdr->p_memsz );
	xlog_info("               xElf64_Xword     p_align  = 0x%x;\n", pPhdr->p_align );
	xlog_info("          } Elf64_Phdr(%p);\n", pPhdr);
}

void* parseElf64ProgHeader(const uint8_t* const pData, uint32_t progHdrSize)
{
	//xlog_info("      >>>>> func:%s(%p, %d) is called.\n", __func__, pData, progHdrSize);
	//xhexdump(pData, progHdrSize);
	//printElf64ProgHeader((Elf64_Phdr*)pData);

	return (Elf64_Phdr*)pData;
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

void printElf64ProgHeaders(Elf64_Phdr** ppElf64ProgHeaders, uint64_t progHdrCnt)
{
	xlog_info("        ============================================================================================================================================\n");
	xlog_info("        [id] p_type     p_flags    p_offset           p_vaddr            p_paddr            p_filesz           p_memsz            p_align \n");

	//%[flags][width][.precision][length]specifier
	for(int i=0; i<progHdrCnt; i++)
	{
		Elf64_Phdr* pElf64ProgHeader = ppElf64ProgHeaders[i];

		printf("        [%2d] 0x%08x 0x%08x 0x%016lx 0x%016lx 0x%016lx 0x%016lx 0x%016lx 0x%016lx\n", i,
				pElf64ProgHeader->p_type, pElf64ProgHeader->p_flags, pElf64ProgHeader->p_offset, pElf64ProgHeader->p_vaddr,
				pElf64ProgHeader->p_paddr, pElf64ProgHeader->p_filesz, pElf64ProgHeader->p_memsz, pElf64ProgHeader->p_align);
	}
	xlog_info("        ============================================================================================================================================\n\n");
}

void parseElf64ProgHeaders(const uint8_t* const pData, uint64_t progHdrCnt, uint32_t progHdrSize, Elf64_Phdr** ppElf64ProgHeaders)
{
	//xlog_info("    >>> func:%s() is called.\n", __func__);
	for(int i=0; i<progHdrCnt; i++)
	{
		ppElf64ProgHeaders[i] = parseElf64ProgHeader(pData+i*progHdrSize, progHdrSize);
	}
	return ;
}

//4.ElfSectBodys
//parseElf64SectBody(j, 
//							pSectNames+ppElf64SectHeaders[j]->sh_name, 
//							pElfData+ppElf64SectHeaders[j]->sh_offset, 
//							ppElf64SectHeaders[j]->sh_size, 
//							ppElf64SectHeaders[j]);
void parseElf64SectBody(int idx, char* pSectName, uint8_t* pSectData, uint32_t shBodySize, Elf64_Shdr* pElf64SectHeader)
{
	xlog_info("    >>> func:%s(idx=[%d], %p, %d, \"%s\", %p) is called.\n", __func__,idx, pSectData, shBodySize, pSectName, pElf64SectHeader);
	//xhexdump(pSectData, (shBodySize<16*3 ? shBodySize : 16*3));

	//基于不同的类型调用对应的节分析函数
	char* pName = (char*)pSectName;
	int (*pfunc_process)(int, char*, unsigned char*, int, Elf64_Shdr*);
	pfunc_process = parse_process;

	for(int i = 0;i<(sizeof(sect_funcs)/sizeof(struct S_Elf64_SectFunc_t)); i++)
	{
		if(pName==NULL || sect_funcs[i].pstr_name==NULL)
		{
			continue;
		}

		if(strcmp(pName, sect_funcs[i].pstr_name) == 0)
		{
			pfunc_process = sect_funcs[i].pfunc_process;
			break;
		}
	}
	//int parse_sect_shstrtab(int idx, char* name, unsigned char* pData, int iLen, Elf64_Shdr* pSectHeader)
	pfunc_process(idx, (char*)pName, pSectData, shBodySize, pElf64SectHeader);

	xlog_info("    <<< func:%s(idx=[%d], %p, %d, \"%s\", %p) is called.\n", __func__,idx, pSectData, shBodySize, pSectName, pElf64SectHeader);

	return ;
}

void parseElf64SectBodys(uint8_t* pElfData, char* pSectNames, uint64_t sectHdrCnt, Elf64_Shdr** ppElf64SectHeaders)
{
	xlog_info("    >>> func:%s(%p, %p) is called.\n", __func__, pElfData, ppElf64SectHeaders);
	for(int i=0; i<sectHdrCnt; i++)
	{
		Elf64_Shdr* pElf64SectHeader = ppElf64SectHeaders[i];
		//printf("    ====> section[%02d] name = \"%s\";  ===========>>\n", i, pSectNames+pElf64SectHeader->sh_name);
		//xhexdump(pElfData+pElf64SectHeader->sh_offset, (pElf64SectHeader->sh_size<16*2 ? pElf64SectHeader->sh_size : 16*2));

		parseElf64SectBody(i, pSectNames+pElf64SectHeader->sh_name, pElfData+pElf64SectHeader->sh_offset, pElf64SectHeader->sh_size, pElf64SectHeader);
		//void parseElf64SectBody(int idx, char* pSectName, uint8_t* pSectData, uint32_t shBodySize, Elf64_Shdr* pElf64SectHeader)
	}

	xlog_info("    <<< func:%s(%p, %p) is called.\n", __func__, pElfData, ppElf64SectHeaders);
	return ;
}
//parseElf64SectBodysEx(elfObject.pElfData, elfObject.pElf64SHName, elfObject.pElf64Header->e_shnum, elfObject.ppElf64SectHeaders);
void parseElf64SectBodysEx(uint8_t* pElfData, char* pSectNames, uint64_t sectHdrCnt, Elf64_Shdr** ppElf64SectHeaders)
{
	//sect_run_seqs 指定节数据的分析顺序
	//{"","",""}; ->节数据对应的名？-> sect_funcs-> 找到名字与函数的对应关系；
	for(int i=0; i<(sizeof(sect_run_seqs)/sizeof(struct S_Elf64_SectSeq_t)); i++)
	{
		if(sect_run_seqs[i].pstr_name==NULL)
		{
			break;
		}

		xlog_info("    >> func{%s:(%05d)} sect_run_seqs[%d]={\"%s\"}.\n", __func__, __LINE__, i, sect_run_seqs[i].pstr_name);
		for(int j=0; i<sectHdrCnt; j++) //查表；
		{
			if(ppElf64SectHeaders[j]==NULL)
				break;

			char* pSectName = pSectNames+ppElf64SectHeaders[j]->sh_name;
			//xlog_info("      >> func{%s:(%05d)} sect_run_seqs[%d]={\"%s\"}, pSectName={\"%-20s\"}.\n", 
			//				__func__, __LINE__, i, sect_run_seqs[i].pstr_name, pSectName);

			if(strcmp(sect_run_seqs[i].pstr_name, pSectName) == 0)
			{
				parseElf64SectBody(j, 
							pSectNames+ppElf64SectHeaders[j]->sh_name, 
							pElfData+ppElf64SectHeaders[j]->sh_offset, 
							ppElf64SectHeaders[j]->sh_size, 
							ppElf64SectHeaders[j]);
				break;
			}
		}

		xlog_info("    << func{%s:(%05d)} sect_run_seqs[%d]={\"%s\"}.\n\n", __func__, __LINE__, i, sect_run_seqs[i].pstr_name);
	}
}

//5.ElfProgBodys ///////////////////////////////////////////////////////////////////
void parseElf64ProgBody(int idx, const uint8_t* const pProgData, uint32_t pgBodySize, Elf64_Phdr* pElf64ProgHeader)
{
	xlog_info("        >>> func:%s(idx=[%02d], %p, %6d, %p) is called.\n", __func__, idx, pProgData, pgBodySize, pElf64ProgHeader);
	//printElf64ProgHeader(pElf64ProgHeader);
	//xhexdump(pProgData, (pgBodySize<16*20 ? pgBodySize : 16*20));

	return ;
}

void parseElf64ProgBodys(const uint8_t* const pElfData, uint64_t progHdrCnt, Elf64_Phdr** ppElf64ProgHeaders)
{
	xlog_info("    >>> func:%s(%p, %d, %p) is called.\n", __func__, pElfData, progHdrCnt, ppElf64ProgHeaders);

	for(int i=0; i<progHdrCnt; i++)
	{
		Elf64_Phdr* pElf64ProgHeader = ppElf64ProgHeaders[i];
		parseElf64ProgBody(i, pElfData+pElf64ProgHeader->p_offset, pElf64ProgHeader->p_filesz, pElf64ProgHeader);
	}

	return ;
}

void* parseElfData(uint8_t * pElfData, int iElfDataLen)
{
	xlog_info("    >>> func:%s(%p, %d) is called.\n", __func__, pElfData, iElfDataLen);

	elfObject.pElfData     = pElfData;
	elfObject.iElfDataLen  = iElfDataLen;

	//1.Elf Header
	elfObject.pElf64Header = parseElf64Header(pElfData, sizeof(Elf64_Ehdr));
	printElf64Header(elfObject.pElf64Header);

	//2.ElfSectHeaders
	elfObject.ppElf64SectHeaders = calloc((elfObject.pElf64Header->e_shnum+1), sizeof(Elf64_Shdr*));
	elfObject.ppElf64SHNames     = calloc((elfObject.pElf64Header->e_shnum+1), sizeof(char*)      );

	//?TBC
	parseElf64SectHeaders(pElfData+elfObject.pElf64Header->e_shoff, elfObject.pElf64Header->e_shnum, elfObject.pElf64Header->e_shentsize, elfObject.ppElf64SectHeaders);

	//===================================================================
	Elf64_Shdr* pElf64SectHeader_Name = elfObject.ppElf64SectHeaders[elfObject.pElf64Header->e_shstrndx];
	elfObject.pElf64SHName            = (char*)(pElfData+pElf64SectHeader_Name->sh_offset);

	for(int i=0; i<elfObject.pElf64Header->e_shnum; i++)
	{
		char* pshName = elfObject.pElf64SHName+elfObject.ppElf64SectHeaders[i]->sh_name;
		elfObject.ppElf64SHNames[i] = pshName;
	}
	//===================================================================

	xhexdump(elfObject.pElf64SHName, pElf64SectHeader_Name->sh_size);

	printf("          ========================================================\n");
	for(int i=0; i<elfObject.pElf64Header->e_shnum; i++)
	{
		printf("          ==> sh[%02d].name(off:0x%03x) = \"%s\".\n", i, elfObject.ppElf64SectHeaders[i]->sh_name, elfObject.ppElf64SHNames[i]);
	}
	printf("          ========================================================\n\n");

	//for(int i=0; i<elfObject.pElf64Header->e_shnum; i++)
	//{
	//	printf("          ==> sh[%02d].name = \"%s\".\n", i, elfObject.ppElf64SHNames[i]);
	//}
	//printf("          ========================================================\n\n");

	//printElf64SectHeaders0();
	//printElf64SectHeaders1();
	//printElf64SectHeaders(elfObject.ppElf64SectHeaders, elfObject.pElf64Header->e_shnum);
	//
	////3.ElfProgHeaders
	//elfObject.ppElf64ProgHeaders = calloc((elfObject.pElf64Header->e_phnum+1), sizeof(Elf64_Phdr*));
	//parseElf64ProgHeaders(
	//					pElfData+elfObject.pElf64Header->e_phoff, //
	//					elfObject.pElf64Header->e_phnum,
	//					elfObject.pElf64Header->e_phentsize,
	//					elfObject.ppElf64ProgHeaders
	//					);
	//printf("\n");
	//printElf64ProgHeaders0();
	//printElf64ProgHeaders(elfObject.ppElf64ProgHeaders, elfObject.pElf64Header->e_phnum);

	//4.ElfSectBodys
	//parseElf64SectBodys(elfObject.pElfData, elfObject.pElf64SHName, elfObject.pElf64Header->e_shnum, elfObject.ppElf64SectHeaders);
	parseElf64SectBodysEx(elfObject.pElfData, elfObject.pElf64SHName, elfObject.pElf64Header->e_shnum, elfObject.ppElf64SectHeaders);

	//5.ElfProgBodys
	//printElf64ProgHeaders(elfObject.ppElf64ProgHeaders, elfObject.pElf64Header->e_phnum);
	//parseElf64ProgBodys(elfObject.pElfData, elfObject.pElf64Header->e_phnum, elfObject.ppElf64ProgHeaders);

	return NULL;
}

void loadElf2Process()
{
	xlog_info("    >>> func:%s() is called.\n", __func__);
	return ;
}

void relResource() //TBC待完善;
{
	xlog_info("    >>> func:%s() is called.\n", __func__);
	free(elfObject.ppElf64ProgHeaders);
	free(elfObject.ppElf64SHNames    );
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
		char const* const pElfFileName = argv[0];
		xlog_info("    >>> pElfFileName = {\"%s\"};\n", pElfFileName);

		//1.从ELF文件中取得ELF数据;
		int iElfDataLen = 0;
		uint8_t* pElfData = getDataFromElfFile(pElfFileName, &iElfDataLen);
		//xhexdump(pElfData, 16*30+3);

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

void __attribute__((destructor))  after_main_func(void)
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

void my_fini01(void) __attribute__((destructor ));
void my_fini02(void) __attribute__((destructor ));
void my_fini03(void) __attribute__((destructor ));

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

int main_proc(int argc, const char* const argv[])
{
    xlog_info("\e[32m");
	xlog_info("   >>>> func:%s(%d, %p) entry. ==> >>\n", __func__, argc, argv);

	xlog_info("   >>>> func:%s() quit. <== <<\n", __func__);
	xlog_info("\e[0m");
	return 0;
}

//valgrind --tool=memcheck --leak-check=full --show-leak-kinds=all ./myrelf
//int main(int argc, const char* const argv[], const char* const * const penv)
int main(int argc, const char* const argv[])
{
	xlog_info("  >> the app starting ... ...\n\n");
	int iret = 0;
	do{
		//iret = parse_envs(penv);
		iret = parse_args(argc, argv);
		xlog_info("\n");

		iret = myrelf_main(argc, argv);
		xlog_info("\n");

		iret = main_proc  (argc, argv);

		xlog_info("\n");
	}while(0);


	xlog_info("  >> the app exit.(err=%d;ver=0.24.001)\n\n", iret);
	return 0;
}

#endif //#if STEPX==17
