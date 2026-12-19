#include <stdio.h>
#include <string.h>

struct Node { int v; struct Node *next; };

static int ga[8];
static const char *gmsg = "global";
int gv = 7;

int main(void)
{
    int x = 3;
    char b[16];
    struct Node n2;
    struct Node n1;
    int s = 0;
    unsigned long long m = 0;
    int i;

    {
        int x = 7;
        printf("%d ", x);
    }
    printf("%d\n", x);

    memset(b, 'x', 5);
    b[5] = '\0';
    printf("%s %d\n", b, memcmp(b, "xxxxx", 5));

    n2.v = 2;
    n2.next = 0;
    n1.v = 1;
    n1.next = &n2;
    for (struct Node *p = &n1; p != 0; p = p->next)
        s += p->v;
    printf("%d\n", s);

    printf("%d %s %d %d\n", gv, gmsg, ga[0], ga[7]);

    for (i = 0; i < 64; i++)
        m |= (unsigned long long)1 << i;
    printf("%llx\n", m);
    return 0;
}
