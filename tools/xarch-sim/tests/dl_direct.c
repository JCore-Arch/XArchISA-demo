#include <stdio.h>

int plugin_add(int a, int b);
extern int plugin_value;

int main(void)
{
    printf("direct: plugin_value=%d add(2,3)=%d\n",
           plugin_value, plugin_add(2, 3));
    return 0;
}
