int add(int a, int b);
int mul2(int v);
extern int g_base;

int main(void)
{
    return add(g_base, 3) + mul2(5);
}
