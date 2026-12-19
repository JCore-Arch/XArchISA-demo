#include <stdio.h>
#include <dlfcn.h>

int main(void)
{
    void *h = dlopen("tests/not_a_module.so", RTLD_NOW);
    if (h == 0) {
        printf("dlopen failed as expected\n");
        return 0;
    }
    return 1;
}
