#include <stdio.h>
#include <dlfcn.h>

int main(void)
{
    void *h = dlopen("tests/no_such_module.so", RTLD_NOW);
    if (h == 0) {
        printf("missing module handled\n");
        return 0;
    }
    return 1;
}
