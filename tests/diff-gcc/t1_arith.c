#include <stdio.h>

int main(void)
{
    int a = -7, b = 3;
    unsigned u = 0xFFFFFFFFu;
    long l = -1234567890123L;
    long long q = 0x1122334455667788LL;

    printf("%d %d %d %d\n", a + b, a - b, a * b, a / b);
    printf("%d %d\n", a % b, (int)(u >> 28));
    printf("%ld %lld %llx\n", l, q, (unsigned long long)q);
    printf("%u %u %u\n", (unsigned)(1u << 31), (unsigned)(u >> 1),
           (unsigned)(u << 1));
    printf("%d %d\n", a < b, u > 0x12345678u);
    printf("%d %d %d\n", ~a, a ^ b, a & b);
    printf("%d %d\n", (int)(char)200, (int)(unsigned char)200);
    return 0;
}
