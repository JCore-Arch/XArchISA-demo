int main(void) {
    int i = 0;
    int s = 0;
    while (1) {
        i++;
        if (i > 5) break;
        if (i == 3) continue;
        s += i;
    }
    return s;
}
