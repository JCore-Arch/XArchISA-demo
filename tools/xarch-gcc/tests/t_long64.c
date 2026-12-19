int main(void)
{
    long max = 9223372036854775807L;
    long min = (-9223372036854775807L - 1);
    unsigned long umax = (unsigned long)-1;

    if (!(max > 0 && min < 0))
        return 1;
    if (max + min != -1)
        return 2;
    if (umax + 1UL != 0)
        return 3;
    if ((max >> 62) != 1)
        return 4;
    if ((min >> 63) != -1)
        return 5;
    return 0;
}
