/* 反斜杠续行宏定义回归：宏体跨多个物理行 */
#define ADD(a, b) \
    ((a) +        \
     (b))

#define ACC(x) do { \
    total += (x);   \
} while (0)

int main(void)
{
    int total = 0;
    ACC(ADD(1, 2));
    ACC(4);
    return total == 7 ? 0 : 1;
}
