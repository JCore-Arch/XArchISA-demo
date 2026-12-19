static int bias(void) { return 1; }

int g_base = 7;

int add(int a, int b) { return a + b + bias(); }
