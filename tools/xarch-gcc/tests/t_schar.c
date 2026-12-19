/* signed char / int8_t 语义回归：char 默认无符号，但 signed char 必须有符号 */
#include <stdint.h>

int main(void)
{
    signed char c = -1;
    unsigned char u = 255;
    char d = -1;
    int8_t i8 = -1;

    if (c >= 0) return 1;
    if (u != 255) return 2;
    if (d < 0) return 3;      /* 项目约定：char 默认无符号 */
    if (i8 >= 0) return 4;
    return 0;
}
