#ifndef STEPX
#define STEPX 5
#endif

//==================================================
#if STEPX == 5 // 开始仿写readelf,读数据,函数占位//参考资源在文件头;
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <assert.h>
#include <ctype.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stdlib.h>

int my_printf(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    int iret = vprintf(format, args);
    va_end(args);
    return iret;
}

// 增加变长参数函数;
#define xlog_info(...)          \
    do                          \
    {                           \
        my_printf(__VA_ARGS__); \
    } while (0)
// #define xlog_info(...)  do{printf(__VA_ARGS__);}while(0)

void xhexdump(const void *const pData, int iNum)
{
    xlog_info("    =>> func:%s(%p, %d) is called. @line(%d)\n", __func__, pData, iNum, __LINE__);
    const uint8_t *const pHexData = pData;
    assert(pHexData != NULL);
    assert(iNum >= 0 && iNum < 16 * 100000);
    xlog_info("    =================================================================================\n");
    xlog_info("    0x%012x", pHexData);
    xlog_info("|00 01 02 03 04 05 06 07  08 09 0a 0b 0c 0d 0e 0f|0123456789abcdef|\n");
    xlog_info("        //---------------------------------------------------------------------------\n");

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
    xlog_info("        //===========================================================================\n");
    xlog_info("\n");
    return;
}

int parse_args(int argc, const char *const argv[])
{
    xlog_info("  >> func:%s(%d, %p) entry. ==> >>\n", __func__, argc, argv);
    for (int i = 0; i < argc; i++)
    {
        xlog_info("   ==> (%p)argv[%d] = {\"%s\"};\n", argv[i], i, argv[i]);
    }

    xlog_info("  >> func:%s() quit. <== <<\n", __func__);

    return 0;
}

int parse_envs(const char *const *const penv)
{
    xlog_info("  >> func:%s(%p) entry. ==> >>\n", __func__, penv);
    for (int i = 0; penv[i] != NULL && i < 5; i++)
    {
        xlog_info("   ==> (%p)penv[%d] = {\"%s\"};\n", *(penv + i), i, penv[i]);
    }

    xlog_info("  >> func:%s() quit. <== <<\n", __func__);

    return 0;
}

const uint8_t *const getDataFromElfFile(const char *pElfFileName, int *piElfFileLen)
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
            if (read_bytes_ok == *piElfFileLen)
            {
                return pElfData;
            }
        }
    }

    return NULL;
}

// 1.Elf Header
void parseElfHeader()
{
    xlog_info("    >>> func:%s() is called.\n", __func__);
    return;
}

// 2.ElfSectHeaders
void parseElfSectHeader()
{
    xlog_info("      >>>>> func:%s() is called.\n", __func__);
    return;
}

void parseElfSectHeaders()
{
    xlog_info("    >>> func:%s() is called.\n", __func__);
    for (int i = 0; i < 5; i++)
    {
        parseElfSectHeader();
    }
    return;
}

// 3.ElfProgHeaders
void parseElfProgHeader()
{
    xlog_info("      >>>>> func:%s() is called.\n", __func__);
    return;
}

void parseElfProgHeaders()
{
    xlog_info("    >>> func:%s() is called.\n", __func__);
    for (int i = 0; i < 5; i++)
    {
        parseElfProgHeader();
    }
    return;
}

// 4.ElfSectBodys
void parseElfSectBodys()
{
    xlog_info("    >>> func:%s() is called.\n", __func__);
    return;
}

// 5.ElfProgBodys
void parseElfProgBodys()
{
    xlog_info("    >>> func:%s() is called.\n", __func__);
    return;
}

//=================================//
struct S_ElfObj_t
{
    uint8_t *pElfData;
};
struct S_ElfObj_t elfObj = {0};
//=================================//

void parseElfData(const uint8_t *const pElfData, int iElfFileLen)
{
    xlog_info("    >>> func:%s(%p, %d) is called.\n", __func__, pElfData, iElfFileLen);

    // 1.Elf Header
    parseElfHeader();

    // 2.ElfSectHeaders
    parseElfSectHeaders();

    // 3.ElfProgHeaders
    parseElfProgHeaders();

    // 4.ElfSectBodys
    parseElfSectBodys();

    // 5.ElfProgBodys
    parseElfProgBodys();

    return;
}

void loadElf2Process()
{
    xlog_info("    >>> func:%s() is called.\n", __func__);
    return;
}

void relResource()
{
    xlog_info("    >>> func:%s() is called.\n", __func__);
    return;
}

int myrelf_main(int argc, const char *const argv[])
{
    xlog_info("   >>>> func:%s(%d, %p) entry. ==> >>\n", __func__, argc, argv);
    int iret = 0;
    do
    {
        // 0.确认目标ELF文件名和路径;
        const char *pElfFileName = argv[0];
        xlog_info("    >>> pElfFileName = {\"%s\"};\n", pElfFileName);

        // 1.从ELF文件中取得ELF数据;
        int iElfFileLen = 0;
        const uint8_t *const pElfData = getDataFromElfFile(pElfFileName, &iElfFileLen);
        xhexdump(pElfData, 16 * 30 + 3);

        // 2.分析ELF数据;
        parseElfData(pElfData, iElfFileLen);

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

// gcc -std=c17 -g -Wall -O0 myrelf.x.05.c -o myrelf.x.05.exe
int main(int argc, const char *const argv[], const char *const *const penv)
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

    xlog_info("  >> the app exit.(err=%d;ver=x.05)\n\n", iret);

    return 0;
}

#endif // #if STEPX==5
