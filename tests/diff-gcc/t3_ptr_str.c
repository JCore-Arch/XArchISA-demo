#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    char buf[64];
    char s[32];
    int arr[5];
    int *p;
    int *m;
    char *d;
    char *e;
    long v;
    unsigned long u;
    int n;
    int i;

    strcpy(buf, "hello");
    strcat(buf, "-world");
    printf("%s %zu %d\n", buf, strlen(buf), strcmp(buf, "hello-world"));

    n = snprintf(s, 8, "%s:%d", "abcdef", 42);
    printf("%d [%s] %zu\n", n, s, strlen(s));

    for (i = 0; i < 5; i++)
        arr[i] = i * i;
    p = arr;
    printf("%d %d %d\n", *p, p[3], *(p + 4));

    d = strdup("dup");
    printf("%s %zu\n", d, strlen(d));

    e = NULL;
    v = strtol("-123", &e, 10);
    printf("%ld %d\n", v, *e == '\0');
    e = NULL;
    u = strtoul("ff", &e, 16);
    printf("%lu %d\n", u, *e == '\0');

    memmove(buf + 2, buf, 5);
    printf("%s\n", buf);

    m = malloc(4 * sizeof(int));
    for (i = 0; i < 4; i++)
        m[i] = i + 10;
    printf("%d %d\n", m[0], m[3]);
    m = realloc(m, 8 * sizeof(int));
    m[7] = 99;
    printf("%d\n", m[7]);
    free(m);
    return 0;
}
