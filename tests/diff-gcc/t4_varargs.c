#include <stdio.h>
#include <stdarg.h>

static int vsum(int n, ...)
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

static long lsum(int n, ...)
{
    va_list ap;
    long s = 0;
    int i;
    va_start(ap, n);
    for (i = 0; i < n; i++)
        s += va_arg(ap, long);
    va_end(ap);
    return s;
}

static int apply(int (*f)(int), int x)
{
    return f(x);
}

static int sq(int x) { return x * x; }

static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

int main(void)
{
    int x = 5;
    int y;
    int n = 0;
    int i;

    printf("%d %d\n", vsum(4, 1, 2, 3, 4), vsum(3, 10, 20, 30));
    printf("%ld\n", lsum(3, 10000000000L, 20000000000L, 30000000000L));
    printf("%d %d\n", apply(sq, 9), fib(10));

    y = (x > 3) ? x * 2 : x / 2;
    printf("%d\n", y);

    for (i = 0; i < 10; i++) {
        if (i == 3)
            continue;
        if (i == 7)
            break;
        printf("%d", i);
    }
    printf("\n");

    do {
        n++;
    } while (n < 5);
    printf("%d\n", n);
    return 0;
}
