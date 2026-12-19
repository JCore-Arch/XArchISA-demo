#include <stdio.h>

struct A { char c; int i; long l; short s; };
struct B { int x; struct A a; char y; };
union U { int i; char c[4]; };
enum E { E0 = 1, E1, E2 = 10 };

int main(void)
{
    struct A a;
    struct B b;
    union U u;

    a.c = 'A';
    a.i = 0x11223344;
    a.l = 0x5566778899aabbccL;
    a.s = 0x1234;

    b.x = 7;
    b.a = a;
    b.y = 'Z';

    u.i = 0x41424344;

    printf("%zu %zu %zu %zu %zu\n", sizeof(struct A),
           (size_t)&a.c - (size_t)&a, (size_t)&a.i - (size_t)&a,
           (size_t)&a.l - (size_t)&a, (size_t)&a.s - (size_t)&a);
    printf("%zu %zu %zu %zu\n", sizeof(struct B),
           (size_t)&b.x - (size_t)&b, (size_t)&b.a - (size_t)&b,
           (size_t)&b.y - (size_t)&b);
    printf("%d %ld %d\n", b.a.i, b.a.l, b.a.s);
    printf("%x %c%c%c%c\n", (unsigned)u.i, u.c[3], u.c[2], u.c[1], u.c[0]);
    printf("%d %d %d\n", E0, E1, E2);
    return 0;
}
