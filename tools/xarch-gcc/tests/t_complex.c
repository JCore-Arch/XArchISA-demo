int fib(int n) {
    if (n < 2) return n;
    return fib(n - 1) + fib(n - 2);
}

unsigned int u = 4000000000u;
char c = 255;
short s = -2;

int main(void) {
    int a[4];
    int i;
    int *p;
    p = a;
    for (i = 0; i < 4; i++)
        *(p + i) = i;
    while (a[0] < a[3])
        a[0]++;
    do {
        a[1]--;
    } while (a[1] > 0);
    return sizeof(int) + fib(5) + (int)u + c + s;
}
