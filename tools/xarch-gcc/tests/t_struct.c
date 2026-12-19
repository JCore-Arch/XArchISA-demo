#include <stdio.h>
#include <unistd.h>

struct Point { int x; int y; };
union U { int i; char c[4]; };
enum Color { RED, GREEN = 5, BLUE };

int sum(struct Point *p) { return p->x + p->y; }

int main(void) {
    struct Point a;
    struct Point b;
    a.x = 3;
    a.y = 4;
    b = a;
    enum Color c = GREEN;
    union U u;
    u.i = 65;
    if (c == 5 && sum(&b) == 7)
        write(1, "ok\n", 3);
    return sum(&a) + c;
}
