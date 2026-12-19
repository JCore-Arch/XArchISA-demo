#include <unistd.h>
char msg[] = "data ok\n";
int main(void) { write(1, msg, 8); return 0; }
