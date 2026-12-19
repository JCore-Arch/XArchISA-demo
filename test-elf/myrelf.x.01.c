#ifndef STEPX
#define STEPX 1
#endif

//==================================================
#if STEPX == 1 // 验证程序执行时的参数
#include <stdio.h>

// gcc -std=c17 -g -Wall -O0 myrelf.x.01.c -o myrelf.x.01.exe

int parse_args(int argc, const char *const argv[])
{
    printf("  >> func:%s(%d, %p) entry. ==> >>\n", __func__, argc, argv);
    for (int i = 0; i < argc; i++)
    {
        printf("   ==> (%p)argv[%02d] = {\"%s\"};\n", argv[i], i, argv[i]);
    }

    printf("  >> func:%s() quit. <== <<\n", __func__);

    return 0;
}

int main(int argc, const char *const argv[])
{
    printf("  >> the app starting ... ...\n\n");

    int iret = 0;
    do
    {
        iret = parse_args(argc, argv);
    } while (0);

    printf("\n");
    printf("  >> the app exit.(err=%d;ver=x.%02d)\n\n", iret, STEPX);

    return 0;
}

#endif // #if STEPX == 1
