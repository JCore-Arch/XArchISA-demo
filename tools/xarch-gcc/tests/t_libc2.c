#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>

int main(void)
{
    char buf[128];
    char small[8];
    char *end;
    char *p;
    char *q;
    long v;
    unsigned long u;
    FILE *f;
    size_t n;
    int a, b;

    /* string */
    p = strdup("hello world");
    if (p == 0 || strcmp(p, "hello world") != 0)
        return 1;
    q = strndup("abcdef", 3);
    if (q == 0 || strcmp(q, "abc") != 0)
        return 2;
    if (strncmp("abcdef", "abcxyz", 3) != 0)
        return 3;
    if (strchr(p, 'w') == 0 || strrchr(p, 'l') != p + 9)
        return 4;
    if (strstr(p, "world") != p + 6)
        return 5;
    if (strspn("aaabbb", "a") != 3 || strcspn("aaabbb", "b") != 3)
        return 6;
    if (strpbrk(p, "xyzl") != p + 2)
        return 6;
    memmove(buf, "abcdef", 7);
    memmove(buf + 2, buf, 4);
    if (memcmp(buf, "ababcd", 6) != 0)
        return 7;
    if (strcasecmp("AbC", "aBc") != 0 || strncasecmp("XYZ", "xyq", 2) != 0)
        return 8;
    if (stpcpy(buf, "xy") != buf + 2)
        return 9;

    /* ctype */
    if (!isalpha('A') || !isdigit('7') || !isalnum('z') || !isspace('\n'))
        return 10;
    if (tolower('Q') != 'q' || toupper('m') != 'M')
        return 11;

    /* stdlib */
    if (atoi(" -42xyz") != -42 || abs(-7) != 7 || labs(-8L) != 8L)
        return 12;
    v = strtol("0x1f", &end, 0);
    if (v != 31 || *end != '\0')
        return 13;
    v = strtol("-101", &end, 2);
    if (v != -5 || *end != '\0')
        return 14;
    u = strtoul("ff", &end, 16);
    if (u != 255 || *end != '\0')
        return 15;

    p = calloc(8, 4);
    if (p == 0 || p[0] != 0 || p[31] != 0)
        return 16;
    p[0] = 7;
    p = realloc(p, 64);
    if (p == 0 || p[0] != 7)
        return 17;
    q = aligned_alloc(16, 32);
    if (q == 0 || ((unsigned long)q & 15UL) != 0)
        return 18;

    srand(1234);
    a = rand();
    srand(1234);
    b = rand();
    if (a != b || a == 0)
        return 19;

    p = getenv("XARCH_SIM");
    if (p == 0 || strcmp(p, "1") != 0)
        return 20;

    /* errno / strerror */
    f = fopen("/no/such/xarch/file", "r");
    if (f != 0 || errno != ENOENT)
        return 21;
    if (strcmp(strerror(ENOENT), "No such file or directory") != 0)
        return 22;

    /* snprintf / sprintf */
    n = 0;
    a = snprintf(buf, sizeof(buf), "%s:%d:%02x:%ld", "v", 7, 255, -9L);
    if (a != 9 || strcmp(buf, "v:7:ff:-9") != 0)
        return 23;
    a = snprintf(small, 4, "abcdef");
    if (a != 6 || strcmp(small, "abc") != 0)
        return 24;
    sprintf(buf, "%c%u", 'Z', 42U);
    if (strcmp(buf, "Z42") != 0)
        return 25;

    /* FILE I/O */
    f = fopen("/tmp/xarch-runtime-test.txt", "w");
    if (f == 0)
        return 26;
    fprintf(f, "line1\n");
    fputs("line2\n", f);
    fclose(f);

    f = fopen("/tmp/xarch-runtime-test.txt", "r");
    if (f == 0)
        return 27;
    if (fgets(buf, sizeof(buf), f) == 0 || strcmp(buf, "line1\n") != 0)
        return 28;
    n = fread(buf, 1, 5, f);
    if (n != 5 || memcmp(buf, "line2", 5) != 0)
        return 29;
    if (fseek(f, 0, SEEK_SET) != 0 || ftell(f) != 0)
        return 30;
    if (fgetc(f) != 'l')
        return 31;
    fclose(f);
    if (remove("/tmp/xarch-runtime-test.txt") != 0)
        return 32;

    printf("runtime ok\n");
    return 0;
}
