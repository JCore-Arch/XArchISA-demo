    .text
    .globl _start
_start:
    fac(0x0012) li t0, 123
    fac(0x0012) li t1, 45
    fac(0x0012) add t2, t0, t1
    fac(0x0012) li a7, 93
    fac(0x0012) mv a0, t2
    fac(0x0012) ecall
