#include <stdio.h>
#include <dlfcn.h>

int main(void)
{
    void *h = dlopen("tests/libdlplugin.so", RTLD_NOW);
    int (*add)(int, int);
    int (*report)(void);
    int *value;

    if (h == 0) {
        printf("dlopen failed\n");
        return 1;
    }
    add = (int (*)(int, int))dlsym(h, "plugin_add");
    report = (int (*)(void))dlsym(h, "plugin_report");
    value = (int *)dlsym(h, "plugin_value");
    if (add == 0 || report == 0 || value == 0) {
        printf("dlsym failed\n");
        return 2;
    }
    printf("plugin_value=%d add(2,3)=%d report=%d\n",
           *value, add(2, 3), report());
    dlclose(h);
    return 0;
}
