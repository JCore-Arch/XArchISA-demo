#include <stdio.h>
#include <stdarg.h>

#define LOG(...) printf(__VA_ARGS__)

static int sum(int n, ...)
{
    va_list ap;
    int s = 0;
    int i;
    va_start(ap, n);
    for (i = 0; i < n; i++)
        s += va_arg(ap, int);
    va_end(ap);
    return s;
}

int main(void)
{
    LOG("%s %d %d\n", __func__, sum(3, 1, 2, 4), 7);
    return 0;
}
