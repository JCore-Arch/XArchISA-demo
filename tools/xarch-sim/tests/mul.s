    .text
    .globl _start
_start:
    fac(0x0012) li t0, 7
    fac(0x0012) li t1, 6
    fac(0x0012) mul t2, t0, t1
    fac(0x0012) li a7, 93
    fac(0x0012) mv a0, t2
    fac(0x0012) ecall
