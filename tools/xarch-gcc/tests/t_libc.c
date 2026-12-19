#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    char *p = malloc(16);
    strcpy(p, "hello");
    if (strcmp(p, "hello") == 0)
        puts(p);
    return strlen(p);
}
