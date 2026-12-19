#include <string.h>
#include <unistd.h>

int main(void) {
    char a[8];
    char b[8];
    memset(a, 'A', 8);
    memcpy(b, a, 8);
    write(1, b, 8);
    return 0;
}
